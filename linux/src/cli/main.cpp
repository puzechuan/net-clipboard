#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>

#ifndef _WIN32
#include <sys/stat.h>
#include <termios.h>
#endif

#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "../core/config.h"
#include "../core/http.h"
#include "../core/json.h"
#include "../core/util.h"

namespace {

constexpr const char* kVersion = "1.0.0";

struct ClientResponse {
	int status = 0;
	std::string body;
	std::map<std::string, std::string> headers;
};

std::string trim(const std::string& s) {
	std::size_t a = 0, b = s.size();
	while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
	while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
	return s.substr(a, b - a);
}

std::string to_lower(std::string s) {
	for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
	return s;
}

std::string config_home() {
	if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) return xdg;
	if (const char* home = std::getenv("HOME"); home && *home) return std::string(home) + "/.config";
	return ".config";
}

std::string token_file() { return config_home() + "/net-clipboard/token"; }

std::string load_token() {
	if (const char* env = std::getenv("NC_TOKEN"); env && *env) return trim(env);
	std::string content;
	if (!nc::read_file(token_file(), content)) return "";
	return trim(content);
}

bool save_token(const std::string& token) {
	std::string path = token_file();
	if (!nc::make_dirs(path.substr(0, path.rfind('/')))) return false;
	if (!nc::write_file_atomic(path, token + "\n")) return false;
#ifndef _WIN32
	::chmod(path.c_str(), 0600);
#endif
	return true;
}

void remove_token() { std::remove(token_file().c_str()); }

std::string read_password(const std::string& prompt) {
	std::fputs(prompt.c_str(), stderr);
	std::fflush(stderr);
	std::string line;
#ifndef _WIN32
	bool tty = ::isatty(STDIN_FILENO) != 0;
	struct termios old{};
	if (tty && ::tcgetattr(STDIN_FILENO, &old) == 0) {
		struct termios noecho = old;
		noecho.c_lflag &= ~static_cast<tcflag_t>(ECHO);
		::tcsetattr(STDIN_FILENO, TCSANOW, &noecho);
	}
	std::getline(std::cin, line);
	if (tty) ::tcsetattr(STDIN_FILENO, TCSANOW, &old);
	std::fputc('\n', stderr);
#else
	(void)prompt;
	std::getline(std::cin, line);
#endif
	return trim(line);
}

std::string read_line(const std::string& prompt) {
	std::cout << prompt << std::flush;
	std::string line;
	std::getline(std::cin, line);
	return trim(line);
}

bool http_request(const std::string& base_url, const std::string& method,
				  const std::string& path, const nc::Json* body, const std::string& token,
				  ClientResponse& out, std::string* error) {
	if (base_url.rfind("http://", 0) != 0) {
		if (error) *error = "仅支持 http:// 本地服务地址（如需远程访问请配置反向代理 TLS）";
		return false;
	}
	std::string rest = base_url.substr(7);
	while (!rest.empty() && rest.back() == '/') rest.pop_back();
	std::size_t slash = rest.find('/');
	std::string hostport = slash == std::string::npos ? rest : rest.substr(0, slash);
	std::string prefix = slash == std::string::npos ? "" : rest.substr(slash);
	std::string host = hostport, port = "80";
	if (std::size_t colon = hostport.rfind(':'); colon != std::string::npos) {
		host = hostport.substr(0, colon);
		port = hostport.substr(colon + 1);
	}

	addrinfo hints{};
	hints.ai_family = AF_UNSPEC;
	hints.ai_socktype = SOCK_STREAM;
	addrinfo* result = nullptr;
	if (::getaddrinfo(host.c_str(), port.c_str(), &hints, &result) != 0) {
		if (error) *error = "无法解析服务地址: " + hostport;
		return false;
	}
	int fd = -1;
	for (addrinfo* ai = result; ai; ai = ai->ai_next) {
		fd = ::socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
		if (fd < 0) continue;
		if (::connect(fd, ai->ai_addr, ai->ai_addrlen) == 0) break;
		::close(fd);
		fd = -1;
	}
	::freeaddrinfo(result);
	if (fd < 0) {
		if (error) *error = "无法连接到服务 " + base_url + "，请确认 net-clipboardd 已启动";
		return false;
	}
	struct timeval tv{10, 0};
	::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

	std::string payload = body ? body->dump() : "";
	std::ostringstream req;
	req << method << ' ' << prefix << path << " HTTP/1.1\r\n"
		<< "Host: " << hostport << "\r\n"
		<< "User-Agent: net-clipboard-cli/" << kVersion << "\r\n"
		<< "X-Client: cli\r\n"
		<< "Accept: application/json\r\n"
		<< "Connection: close\r\n";
	if (!token.empty()) req << "Authorization: Bearer " << token << "\r\n";
	if (body) req << "Content-Type: application/json\r\n";
	req << "Content-Length: " << payload.size() << "\r\n\r\n" << payload;
	std::string raw_req = req.str();

	std::size_t sent = 0;
	while (sent < raw_req.size()) {
		ssize_t n = ::send(fd, raw_req.data() + sent, raw_req.size() - sent, MSG_NOSIGNAL);
		if (n < 0) {
			if (errno == EINTR) continue;
			::close(fd);
			if (error) *error = "发送请求失败";
			return false;
		}
		if (n == 0) break;
		sent += std::size_t(n);
	}

	std::string raw_resp;
	char buf[8192];
	while (true) {
		ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
		if (n < 0) {
			if (errno == EINTR) continue;
			break;
		}
		if (n == 0) break;
		raw_resp.append(buf, std::size_t(n));
	}
	::close(fd);

	std::size_t header_end = raw_resp.find("\r\n\r\n");
	if (header_end == std::string::npos) {
		if (error) *error = "服务响应异常";
		return false;
	}
	std::string header_part = raw_resp.substr(0, header_end);
	std::string body_part = raw_resp.substr(header_end + 4);
	std::size_t first_line_end = header_part.find("\r\n");
	std::string status_line = header_part.substr(0, first_line_end);
	{
		std::istringstream iss(status_line);
		std::string version;
		iss >> version >> out.status;
	}
	std::size_t pos = first_line_end == std::string::npos ? header_part.size() : first_line_end + 2;
	while (pos < header_part.size()) {
		std::size_t end = header_part.find("\r\n", pos);
		if (end == std::string::npos) end = header_part.size();
		std::string line = header_part.substr(pos, end - pos);
		std::size_t colon = line.find(':');
		if (colon != std::string::npos) {
			out.headers[to_lower(trim(line.substr(0, colon)))] = trim(line.substr(colon + 1));
		}
		pos = end + 2;
	}
	// 兼容分块编码
	if (to_lower(out.headers["transfer-encoding"]).find("chunked") != std::string::npos) {
		std::string decoded;
		std::size_t i = 0;
		while (i < body_part.size()) {
			std::size_t crlf = body_part.find("\r\n", i);
			if (crlf == std::string::npos) break;
			int chunk_size = 0;
			try {
				chunk_size = static_cast<int>(std::stoul(body_part.substr(i, crlf - i), nullptr, 16));
			} catch (...) {
				break;
			}
			i = crlf + 2;
			if (chunk_size == 0) break;
			if (i + std::size_t(chunk_size) > body_part.size()) break;
			decoded.append(body_part, i, std::size_t(chunk_size));
			i += std::size_t(chunk_size) + 2;
		}
		body_part = decoded;
	} else if (out.headers.count("content-length")) {
		try {
			std::size_t len = std::stoul(out.headers["content-length"]);
			if (body_part.size() > len) body_part.resize(len);
		} catch (...) {}
	}
	out.body = body_part;
	return true;
}

bool api_call(const std::string& server, const std::string& method, const std::string& path,
			  const nc::Json* body, const std::string& token, nc::Json& out,
			  std::string* error = nullptr) {
	ClientResponse resp;
	if (!http_request(server, method, path, body, token, resp, error)) return false;
	nc::Json parsed;
	if (!resp.body.empty()) nc::Json::parse(resp.body, parsed);
	if (resp.status < 200 || resp.status >= 300) {
		std::string msg = parsed.get("error") ? parsed.get("error")->as_string() : "";
		if (msg.empty()) msg = "请求失败 (" + std::to_string(resp.status) + ")";
		if (error) *error = msg;
		return false;
	}
	out = parsed;
	return true;
}

std::string preview(const std::string& text, std::size_t max_len = 120) {
	std::string one_line;
	for (char c : text) {
		if (c == '\n') one_line.append("\\n");
		else if (c == '\r') one_line.append("\\r");
		else if (c == '\t') one_line.append("\\t");
		else one_line.push_back(c);
		if (one_line.size() >= max_len) break;
	}
	return one_line;
}

void print_help() {
	std::cout << "net-clipboard-cli - ZETAI 剪切板 Linux 终端工具 v" << kVersion << "\n\n"
			  << "用法: net-clipboard-cli [全局选项] <命令> [参数]\n\n"
			  << "全局选项:\n"
			  << "  --server <URL>       服务地址（默认读取配置或 http://127.0.0.1:8765）\n"
			  << "  --config <路径>      配置文件路径（默认 /etc/net-clipboard.conf）\n"
			  << "  --token <TOKEN>      直接指定会话令牌（也可设 NC_TOKEN）\n"
			  << "  -h, --help           显示帮助\n\n"
			  << "命令:\n"
			  << "  init                 初始化管理员（首次安装，需初始化密钥）\n"
			  << "  login [用户名]        终端登录，令牌保存到 ~/.config/net-clipboard/token\n"
			  << "  logout               退出登录并删除本地令牌\n"
			  << "  whoami               查看当前登录用户\n"
			  << "  print [--id N]       打印本机剪切板内容到终端（默认实时读取）\n"
			  << "  set [文本]           将文本或标准输入写入本机剪切板\n"
			  << "  history [--limit N] [--q 关键词]  查看历史记录\n"
			  << "  clear [--id N]       删除单条或清空历史\n"
			  << "  status               查看服务与剪切板后端状态\n"
			  << "  passwd               修改当前账号密码\n"
			  << "  user add <用户名> [--admin]   新增用户（管理员）\n"
			  << "  user del <用户名>             删除用户（管理员）\n\n"
			  << "示例:\n"
			  << "  net-clipboard-cli login admin\n"
			  << "  net-clipboard-cli print\n"
			  << "  echo 'hello' | net-clipboard-cli set\n";
}

bool read_stdin_all(std::string& out) {
	std::ostringstream ss;
	ss << std::cin.rdbuf();
	out = ss.str();
	return !out.empty();
}

bool has_flag(const std::vector<std::string>& args, const std::string& flag) {
	for (const auto& a : args) if (a == flag) return true;
	return false;
}

std::string flag_value(const std::vector<std::string>& args, const std::string& flag) {
	for (std::size_t i = 0; i < args.size(); ++i) {
		if (args[i] == flag && i + 1 < args.size()) return args[i + 1];
	}
	return "";
}

int run(int argc, char** argv) {
	std::vector<std::string> args;
	std::string server_override, config_path = "/etc/net-clipboard.conf", token_override;
	for (int i = 1; i < argc; ++i) {
		std::string a = argv[i];
		if (a == "--help" || a == "-h") { print_help(); return 0; }
		if (a == "--version" || a == "-v") { std::cout << "net-clipboard-cli " << kVersion << "\n"; return 0; }
		if (a == "--server" && i + 1 < argc) { server_override = argv[++i]; continue; }
		if (a == "--config" && i + 1 < argc) { config_path = argv[++i]; continue; }
		if (a == "--token" && i + 1 < argc) { token_override = argv[++i]; continue; }
		args.push_back(a);
	}
	if (args.empty()) { print_help(); return 2; }

	nc::Config config;
	config.load(config_path);
	std::string server = server_override.empty() ? config.server_url() : server_override;
	if (const char* env = std::getenv("NC_SERVER"); env && *env && server_override.empty()) server = env;
	std::string token = token_override.empty() ? load_token() : token_override;
	std::string cmd = args[0];
	std::vector<std::string> rest(args.begin() + 1, args.end());
	std::string error;
	nc::Json result;

	if (cmd == "status") {
		if (!api_call(server, "GET", "/api/health", nullptr, "", result, &error)) {
			std::cerr << "错误: " << error << "\n";
			return 1;
		}
		nc::Json cfg;
		api_call(server, "GET", "/api/config", nullptr, "", cfg);
		std::cout << "服务状态: " << (result.get("ok") && result.get("ok")->as_bool() ? "正常" : "异常") << "\n"
				  << "地址: " << server << "\n"
				  << "已初始化: " << (result.get("initialized") && result.get("initialized")->as_bool() ? "是" : "否") << "\n"
				  << "后端: " << (cfg.get("backend") ? cfg.get("backend")->as_string() : "未知") << "\n"
				  << "可用后端: " << (cfg.get("available_backends") ? cfg.get("available_backends")->as_string() : "") << "\n";
		return 0;
	}

	if (cmd == "init") {
		std::string key = flag_value(rest, "--init-key");
		std::string key_file = flag_value(rest, "--init-key-file");
		if (key.empty()) {
			std::string path = key_file.empty() ? config.data_dir + "/init.key" : key_file;
			std::string content;
			if (nc::read_file(path, content)) key = trim(content);
		}
		if (key.empty()) key = read_password("初始化密钥: ");
		std::string username = flag_value(rest, "--username");
		if (username.empty()) username = read_line("管理员用户名 [admin]: ");
		if (username.empty()) username = "admin";
		std::string password = flag_value(rest, "--password");
		if (password.empty()) password = read_password("密码（至少 8 位）: ");
		nc::Json body = nc::Json::object();
		body.set("username", nc::Json::string(username));
		body.set("password", nc::Json::string(password));
		body.set("initKey", nc::Json::string(key));
		body.set("device", nc::Json::string(config.device_name.empty() ? "Linux 终端" : config.device_name));
		if (!api_call(server, "POST", "/api/init", &body, "", result, &error)) {
			std::cerr << "初始化失败: " << error << "\n";
			return 1;
		}
		if (result.get("token")) save_token(result.get("token")->as_string());
		std::cout << "初始化成功，已登录: " << username << "\n";
		return 0;
	}

	if (cmd == "login") {
		std::string username;
		for (const auto& a : rest) {
			if (a.rfind("--", 0) != 0) { username = a; break; }
		}
		if (username.empty()) username = read_line("用户名: ");
		std::string password = flag_value(rest, "--password");
		if (password.empty()) password = read_password("密码: ");
		nc::Json body = nc::Json::object();
		body.set("username", nc::Json::string(username));
		body.set("password", nc::Json::string(password));
		body.set("device", nc::Json::string(flag_value(rest, "--device").empty()
												? (config.device_name.empty() ? "Linux 终端" : config.device_name)
												: flag_value(rest, "--device")));
		if (!api_call(server, "POST", "/api/login", &body, "", result, &error)) {
			std::cerr << "登录失败: " << error << "\n";
			return 1;
		}
		std::string new_token = result.get("token") ? result.get("token")->as_string() : "";
		if (new_token.empty() || !save_token(new_token)) {
			std::cerr << "保存登录令牌失败\n";
			return 1;
		}
		std::cout << "已登录: " << username << "\n";
		return 0;
	}

	if (cmd == "logout") {
		api_call(server, "POST", "/api/logout", nullptr, token, result);
		remove_token();
		std::cout << "已退出登录\n";
		return 0;
	}

	if (token.empty()) {
		std::cerr << "尚未登录，请先执行: net-clipboard-cli login\n";
		return 1;
	}

	if (cmd == "whoami") {
		if (!api_call(server, "GET", "/api/me", nullptr, token, result, &error)) {
			std::cerr << "错误: " << error << "\n";
			return 1;
		}
		const nc::Json* user = result.get("user");
		std::cout << "当前用户: " << (user && user->get("username") ? user->get("username")->as_string() : "")
				  << (user && user->get("is_admin") && user->get("is_admin")->as_bool() ? " (管理员)" : "")
				  << "\n";
		return 0;
	}

	if (cmd == "print" || cmd == "cat" || cmd == "show") {
		std::string id = flag_value(rest, "--id");
		std::string path = "/api/clipboard?live=1";
		if (!id.empty()) path = "/api/clipboard/item?id=" + nc::url_encode(id);
		if (!api_call(server, "GET", path, nullptr, token, result, &error)) {
			std::cerr << "错误: " << error << "\n";
			return 1;
		}
		const nc::Json* item = result.get("item");
		if (!item || !item->get("content")) {
			std::cerr << "本机剪切板暂无内容\n";
			return 1;
		}
		std::string content = item->get("content")->as_string();
		std::cout.write(content.data(), static_cast<std::streamsize>(content.size()));
		if (::isatty(STDOUT_FILENO) && (content.empty() || content.back() != '\n')) std::cout << '\n';
		std::cout.flush();
		return 0;
	}

	if (cmd == "set" || cmd == "push") {
		std::string content;
		bool from_arg = false;
		for (const auto& a : rest) {
			if (a.rfind("--", 0) != 0) { content = a; from_arg = true; break; }
		}
		if (!from_arg) {
			if (!read_stdin_all(content) || content.empty()) {
				std::cerr << "错误: 请输入要写入的内容（参数或标准输入）\n";
				return 1;
			}
			while (!content.empty() && (content.back() == '\n' || content.back() == '\r')) content.pop_back();
		}
		nc::Json body = nc::Json::object();
		body.set("content", nc::Json::string(content));
		body.set("source", nc::Json::string("cli"));
		if (!api_call(server, "POST", "/api/clipboard", &body, token, result, &error)) {
			std::cerr << "错误: " << error << "\n";
			return 1;
		}
		const nc::Json* item = result.get("item");
		std::cout << "已写入本机剪切板" << (item && item->get("id") ? " (id: " + std::to_string(item->get("id")->as_int()) + ")" : "") << "\n";
		return 0;
	}

	if (cmd == "history") {
		std::string limit = flag_value(rest, "--limit");
		std::string q = flag_value(rest, "--q");
		std::string path = "/api/clipboard/history?limit=" + (limit.empty() ? "20" : nc::url_encode(limit));
		if (!q.empty()) path += "&q=" + nc::url_encode(q);
		if (!api_call(server, "GET", path, nullptr, token, result, &error)) {
			std::cerr << "错误: " << error << "\n";
			return 1;
		}
		const nc::Json* items = result.get("items");
		if (!items || items->as_array().empty()) {
			std::cout << "暂无历史记录\n";
			return 0;
		}
		for (const nc::Json& item : items->as_array()) {
			std::cout << item.get("id")->as_int() << "  "
					  << item.get("created_at")->as_string() << "  "
					  << item.get("source")->as_string() << "  "
					  << preview(item.get("content")->as_string()) << "\n";
		}
		return 0;
	}

	if (cmd == "clear") {
		std::string id = flag_value(rest, "--id");
		std::string path = "/api/clipboard";
		if (!id.empty()) {
			if (id.find_first_not_of("0123456789") != std::string::npos) {
				std::cerr << "错误: --id 必须为正整数\n";
				return 1;
			}
			path += "?id=" + id;
		}
		if (!api_call(server, "DELETE", path, nullptr, token, result, &error)) {
			std::cerr << "错误: " << error << "\n";
			return 1;
		}
		std::cout << "已删除 " << (result.get("deleted") ? result.get("deleted")->as_int() : 0) << " 条记录\n";
		return 0;
	}

	if (cmd == "passwd") {
		std::string old_pw = read_password("原密码: ");
		std::string new_pw = read_password("新密码: ");
		nc::Json body = nc::Json::object();
		body.set("oldPassword", nc::Json::string(old_pw));
		body.set("newPassword", nc::Json::string(new_pw));
		if (!api_call(server, "POST", "/api/me/password", &body, token, result, &error)) {
			std::cerr << "错误: " << error << "\n";
			return 1;
		}
		std::cout << "密码已修改\n";
		return 0;
	}

	if (cmd == "user" && !rest.empty()) {
		std::string sub = rest[0];
		if (sub == "add" && rest.size() >= 2) {
			std::string username = rest[1];
			std::string password = flag_value(rest, "--password");
			if (password.empty()) password = read_password("密码（至少 8 位）: ");
			nc::Json body = nc::Json::object();
			body.set("username", nc::Json::string(username));
			body.set("password", nc::Json::string(password));
			body.set("isAdmin", nc::Json::boolean(has_flag(rest, "--admin")));
			if (!api_call(server, "POST", "/api/admin/users", &body, token, result, &error)) {
				std::cerr << "错误: " << error << "\n";
				return 1;
			}
			std::cout << "已创建用户: " << username << "\n";
			return 0;
		}
		if (sub == "del" && rest.size() >= 2) {
			if (!api_call(server, "DELETE", "/api/admin/users?username=" + nc::url_encode(rest[1]),
						  nullptr, token, result, &error)) {
				std::cerr << "错误: " << error << "\n";
				return 1;
			}
			std::cout << "已删除用户: " << rest[1] << "\n";
			return 0;
		}
	}

	std::cerr << "未知命令: " << cmd << "（使用 --help 查看用法）\n";
	return 2;
}

}  // namespace

int main(int argc, char** argv) { return run(argc, argv); }
