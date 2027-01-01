#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#ifndef _WIN32
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <sys/stat.h>
#include <termios.h>
#include <unistd.h>
#endif

#include "../core/config.h"
#include "../core/crypto.h"
#include "../core/shell_history.h"
#include "../core/util.h"
#include "../client/api.h"
#include "../client/clipboard.h"
#include "../client/history_sync.h"
#include "../client/sync.h"

namespace {

constexpr const char* kVersion = "1.1.0";

void print_help() {
	std::printf(
		"net-clipboard-cli %s - ZETAI剪切板 Linux 客户端\n\n"
		"用法: net-clipboard-cli [全局选项] <命令> [参数]\n\n"
		"全局选项:\n"
		"  --server <URL>       本次命令临时覆盖服务器地址（持久化请用 set-server）\n"
		"  --config <路径>      指定系统默认配置（默认 /etc/net-clipboard.conf）\n"
		"  --user-config <路径> 指定用户配置文件（默认 ~/.config/net-clipboard/config.json）\n"
		"  --token <TOKEN>      直接指定会话令牌（也可设 NC_TOKEN）\n"
		"  -h, --help           显示帮助\n"
		"  -v, --version        显示版本\n\n"
		"命令:\n"
		"  set-server <URL>           设置并保存服务器地址（切换后需重新登录）\n"
		"  config [键] [值]           查看或修改客户端配置（server/device/poll_interval/auto_upload/auto_download/max_content_length/backend/panel_enabled/panel_port/panel_bind/panel_token/history_sync_enabled/history_sync_shells）\n"
		"  login <用户名> [--password <密码>] [--device <名称>]\n"
		"                             登录 Cloudflare 服务并保存会话令牌\n"
		"  logout                     退出登录并清除本地令牌\n"
		"  whoami                     查看当前登录账号\n"
		"  status                     查看服务器连通性、登录状态与本机剪贴板后端\n"
		"  panel [--open]             显示本地 Web 面板地址与访问令牌（--open 调用浏览器打开）\n"
		"  print [--id N]             打印本机剪切板原文（--id 打印云端指定记录）\n"
		"  set [文本]                 将文本或标准输入写入本机剪贴板并同步到服务器\n"
		"  sync                       立即执行一次双向同步\n"
		"  history [--limit N] [--q 关键词] [--device 名称] [--full]\n"
		"                             查看云端剪贴板历史\n"
		"  delete --id N              删除指定历史记录\n"
		"  clear [--device 名称]      清空历史（默认清空全部）\n"
		"  devices                    查看当前账号的已登录设备\n"
		"  hook [--] <命令>           供 Shell 钩子调用：把命令写入本地暂存（不访问网络）\n"
		"  install-hooks [shell...]   向 bash/zsh/fish 启动脚本写入历史命令钩子（默认按 history_sync_shells）\n"
		"  uninstall-hooks            移除已写入的 Shell 历史命令钩子\n"
		"  history-import [--limit N] 手动把最近 N 条 Shell 历史命令同步到云端（默认 20）\n\n"
		"示例:\n"
		"  net-clipboard-cli set-server https://clipboard.zetai.site\n"
		"  net-clipboard-cli login admin\n"
		"  net-clipboard-cli panel --open\n"
		"  net-clipboard-cli print\n"
		"  echo 'hello' | net-clipboard-cli set\n"
		"  net-clipboard-cli config history_sync_enabled true && net-clipboard-cli install-hooks\n",
		kVersion);
}

std::string trim(const std::string& s) {
	std::size_t a = 0, b = s.size();
	while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
	while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
	return s.substr(a, b - a);
}

std::string flag_value(const std::vector<std::string>& args, const std::string& name) {
	for (std::size_t i = 0; i < args.size(); ++i) {
		if (args[i] == name && i + 1 < args.size()) return args[i + 1];
	}
	return "";
}

bool has_flag(const std::vector<std::string>& args, const std::string& name) {
	return std::find(args.begin(), args.end(), name) != args.end();
}

std::string read_password(const std::string& prompt) {
	std::fputs(prompt.c_str(), stderr);
#ifndef _WIN32
	if (::isatty(STDIN_FILENO)) {
		termios old{};
		if (::tcgetattr(STDIN_FILENO, &old) == 0) {
			termios noecho = old;
			noecho.c_lflag &= ~static_cast<tcflag_t>(ECHO);
			::tcsetattr(STDIN_FILENO, TCSANOW, &noecho);
			std::string line;
			std::getline(std::cin, line);
			::tcsetattr(STDIN_FILENO, TCSANOW, &old);
			std::fputc('\n', stderr);
			return trim(line);
		}
	}
#endif
	std::string line;
	std::getline(std::cin, line);
	return trim(line);
}

std::string json_str(const nc::Json& obj, const char* key) {
	const nc::Json* v = obj.get(key);
	return v && v->is_string() ? v->as_string() : "";
}

std::string short_content(const std::string& s, bool full) {
	if (full) return s;
	std::string one_line;
	for (char c : s) one_line.push_back(c == '\n' || c == '\r' ? ' ' : c);
	if (one_line.size() <= 100) return one_line;
	return one_line.substr(0, 100) + "…";
}

bool require_login(const nc::Config& cfg) {
	if (!cfg.token.empty()) return true;
	std::cerr << "尚未登录，请先执行: net-clipboard-cli login <用户名>\n";
	return false;
}

bool valid_ipv4(const std::string& s) {
	int parts = 0;
	std::size_t start = 0;
	while (start <= s.size()) {
		std::size_t dot = s.find('.', start);
		std::string seg = s.substr(start, dot == std::string::npos ? std::string::npos : dot - start);
		if (seg.empty() || seg.size() > 3) return false;
		for (char c : seg) {
			if (!std::isdigit(static_cast<unsigned char>(c))) return false;
		}
		if (std::atoi(seg.c_str()) > 255) return false;
		++parts;
		if (dot == std::string::npos) break;
		start = dot + 1;
	}
	return parts == 4;
}

bool panel_bind_is_loopback(const std::string& bind) { return bind == "127.0.0.1" || bind == "localhost"; }

// 枚举本机非回环 IPv4 地址，用于展示局域网面板地址（0.0.0.0 监听时）
std::vector<std::string> local_ipv4_addresses() {
	std::vector<std::string> out;
#ifndef _WIN32
	struct ifaddrs* ifs = nullptr;
	if (::getifaddrs(&ifs) != 0 || !ifs) return out;
	for (struct ifaddrs* it = ifs; it; it = it->ifa_next) {
		if (!it->ifa_addr || it->ifa_addr->sa_family != AF_INET) continue;
		const auto* addr = reinterpret_cast<const sockaddr_in*>(it->ifa_addr);
		char buf[INET_ADDRSTRLEN] = {};
		if (!::inet_ntop(AF_INET, &addr->sin_addr, buf, sizeof(buf))) continue;
		std::string ip = buf;
		if (ip == "127.0.0.1" || ip.rfind("127.", 0) == 0 || ip == "0.0.0.0") continue;
		if (std::find(out.begin(), out.end(), ip) == out.end()) out.push_back(ip);
	}
	::freeifaddrs(ifs);
#endif
	return out;
}

void print_panel_addresses(const nc::Config& cfg, const std::string& prefix) {
	std::string bind = cfg.panel_bind.empty() ? "127.0.0.1" : cfg.panel_bind;
	std::string port = std::to_string(cfg.panel_port);
	if (panel_bind_is_loopback(bind)) {
		std::printf("%shttp://127.0.0.1:%s/\n", prefix.c_str(), port.c_str());
		return;
	}
	if (bind == "0.0.0.0") {
		std::vector<std::string> ips = local_ipv4_addresses();
		if (ips.empty()) {
			std::printf("%shttp://<本机IP>:%s/\n", prefix.c_str(), port.c_str());
		} else {
			for (const std::string& ip : ips) std::printf("%shttp://%s:%s/\n", prefix.c_str(), ip.c_str(), port.c_str());
		}
		return;
	}
	std::printf("%shttp://%s:%s/\n", prefix.c_str(), bind.c_str(), port.c_str());
}

const char* kHookBeginMarker = "# >>> net-clipboard shell history hook >>>";
const char* kHookEndMarker = "# <<< net-clipboard shell history hook <<<";

std::string cli_home_dir() {
	const char* home = std::getenv("HOME");
	return home && *home ? std::string(home) : std::string(".");
}

std::string hook_rc_path(const std::string& shell) {
	std::string home = cli_home_dir();
	if (shell == "bash") return home + "/.bashrc";
	if (shell == "zsh") return home + "/.zshrc";
	if (shell == "fish") {
		const char* xdg = std::getenv("XDG_CONFIG_HOME");
		std::string base = (xdg && *xdg && *xdg == '/') ? std::string(xdg) : home + "/.config";
		return base + "/fish/config.fish";
	}
	return "";
}

std::string hook_block_for(const std::string& shell) {
	if (shell == "bash") {
		return std::string(kHookBeginMarker) + "\n"
			"__nc_history_hook() {\n"
			"\tlocal __nc_cmd\n"
			"\t__nc_cmd=\"$(HISTTIMEFORMAT= builtin history 1 2>/dev/null)\"\n"
			"\t__nc_cmd=\"${__nc_cmd#\"${__nc_cmd%%[![:space:]]*}\"}\"\n"
			"\t__nc_cmd=\"${__nc_cmd#* }\"\n"
			"\t__nc_cmd=\"${__nc_cmd#\"${__nc_cmd%%[![:space:]]*}\"}\"\n"
			"\tif [ -n \"$__nc_cmd\" ]; then\n"
			"\t\tcommand net-clipboard-cli hook -- \"$__nc_cmd\" >/dev/null 2>&1\n"
			"\tfi\n"
			"}\n"
			"case \";${PROMPT_COMMAND:-};\" in\n"
			"\t*\";__nc_history_hook;\"*) ;;\n"
			"\t*) PROMPT_COMMAND=\"__nc_history_hook${PROMPT_COMMAND:+;$PROMPT_COMMAND}\" ;;\n"
			"esac\n" +
			std::string(kHookEndMarker) + "\n";
	}
	if (shell == "zsh") {
		return std::string(kHookBeginMarker) + "\n"
			"__nc_history_hook() {\n"
			"\tlocal __nc_cmd\n"
			"\t__nc_cmd=\"$(fc -ln -1 2>/dev/null)\"\n"
			"\t__nc_cmd=\"${__nc_cmd#\"${__nc_cmd%%[![:space:]]*}\"}\"\n"
			"\tif [ -n \"$__nc_cmd\" ]; then\n"
			"\t\tcommand net-clipboard-cli hook -- \"$__nc_cmd\" >/dev/null 2>&1\n"
			"\tfi\n"
			"}\n"
			"autoload -Uz add-zsh-hook 2>/dev/null && add-zsh-hook precmd __nc_history_hook\n" +
			std::string(kHookEndMarker) + "\n";
	}
	if (shell == "fish") {
		return std::string(kHookBeginMarker) + "\n"
			"function __nc_history_hook --on-event fish_postexec\n"
			"    if set -q __nc_in_history_hook\n"
			"        return\n"
			"    end\n"
			"    set -l __nc_cmd $argv[1]\n"
			"    if test -z \"$__nc_cmd\"\n"
			"        return\n"
			"    end\n"
			"    if string match -q 'net-clipboard-cli *' -- \"$__nc_cmd\"\n"
			"        return\n"
			"    end\n"
			"    set -g __nc_in_history_hook 1\n"
			"    net-clipboard-cli hook -- \"$__nc_cmd\" >/dev/null 2>&1\n"
			"    set -e __nc_in_history_hook\n"
			"end\n" +
			std::string(kHookEndMarker) + "\n";
	}
	return "";
}

bool update_hook_file(const std::string& path, const std::string& block, bool install, std::string* error) {
	std::string content;
	nc::read_file(path, content);
	for (;;) {
		std::size_t b = content.find(kHookBeginMarker);
		if (b == std::string::npos) break;
		std::size_t e = content.find(kHookEndMarker, b);
		if (e == std::string::npos) {
			content.erase(b);
			break;
		}
		e += std::strlen(kHookEndMarker);
		if (e < content.size() && content[e] == '\n') ++e;
		content.erase(b, e - b);
	}
	while (!content.empty() && (content.back() == '\n' || content.back() == '\r')) content.pop_back();
	if (!content.empty()) content.push_back('\n');
	if (install && !block.empty()) {
		if (!content.empty()) content.push_back('\n');
		content += block;
	} 
	std::size_t slash = path.rfind('/');
	if (slash != std::string::npos && slash > 0) nc::make_dirs(path.substr(0, slash));
	if (!nc::write_file_atomic(path, content)) {
		if (error) *error = "无法写入 " + path;
		return false;
	}
#ifndef _WIN32
	::chmod(path.c_str(), 0644);
#endif
	return true;
}

void show_config(const nc::Config& cfg, const std::string& key) {
	std::string masked_token;
	if (!cfg.token.empty()) {
		masked_token = cfg.token.substr(0, 6) + "****" + cfg.token.substr(cfg.token.size() > 10 ? cfg.token.size() - 4 : 0);
	}
	if (key.empty()) {
		std::string bind = cfg.panel_bind.empty() ? "127.0.0.1" : cfg.panel_bind;
		std::printf("服务器地址: %s\n登录账号:   %s\n会话令牌:   %s\n设备名称:   %s\n设备 ID:    %s\n剪贴板后端: %s\n轮询间隔:   %d 秒\n自动上传:   %s\n自动下载:   %s\n内容上限:   %d\n最后记录:   %lld\nWeb 面板:   %s（监听 %s:%d，访问令牌: %s）\nShell 历史: %s（Shell: %s）\n",
					cfg.server_url().c_str(), cfg.username.empty() ? "(未登录)" : cfg.username.c_str(),
					masked_token.empty() ? "(未登录)" : masked_token.c_str(),
					cfg.effective_device().c_str(), cfg.device_id.c_str(), cfg.backend.c_str(),
					cfg.poll_interval, cfg.auto_upload ? "是" : "否", cfg.auto_download ? "是" : "否",
					cfg.max_content_length, static_cast<long long>(cfg.last_seen_id),
					cfg.panel_enabled ? "已启用" : "已停用", bind.c_str(), cfg.panel_port,
					cfg.panel_token.empty() ? "未设置" : "已设置",
					cfg.history_sync_enabled ? "自动同步已开启" : "未开启", cfg.history_sync_shells.c_str());
		if (cfg.panel_enabled) print_panel_addresses(cfg, "            地址: ");
		return;
	}
	if (key == "server") std::printf("%s\n", cfg.server_url().c_str());
	else if (key == "device") std::printf("%s\n", cfg.effective_device().c_str());
	else if (key == "device_id") std::printf("%s\n", cfg.device_id.c_str());
	else if (key == "token") std::printf("%s\n", masked_token.c_str());
	else if (key == "username") std::printf("%s\n", cfg.username.c_str());
	else if (key == "backend") std::printf("%s\n", cfg.backend.c_str());
	else if (key == "poll_interval") std::printf("%d\n", cfg.poll_interval);
	else if (key == "auto_upload") std::printf("%s\n", cfg.auto_upload ? "true" : "false");
	else if (key == "auto_download") std::printf("%s\n", cfg.auto_download ? "true" : "false");
	else if (key == "max_content_length") std::printf("%d\n", cfg.max_content_length);
	else if (key == "panel_enabled") std::printf("%s\n", cfg.panel_enabled ? "true" : "false");
	else if (key == "panel_port") std::printf("%d\n", cfg.panel_port);
	else if (key == "panel_bind") std::printf("%s\n", cfg.panel_bind.c_str());
	else if (key == "panel_token") std::printf("%s\n", cfg.panel_token.c_str());
	else if (key == "history_sync_enabled") std::printf("%s\n", cfg.history_sync_enabled ? "true" : "false");
	else if (key == "history_sync_shells") std::printf("%s\n", cfg.history_sync_shells.c_str());
	else {
		std::cerr << "未知配置项: " << key << "\n";
		std::exit(2);
	}
}

bool set_config_value(nc::Config& cfg, const std::string& key, const std::string& value) {
	if (key == "server") {
		std::string url = trim(value);
		while (!url.empty() && url.back() == '/') url.pop_back();
		if (url.rfind("http://", 0) != 0 && url.rfind("https://", 0) != 0) {
			std::cerr << "服务器地址需以 http:// 或 https:// 开头\n";
			return false;
		}
		if (url != cfg.server_url()) {
			cfg.server = url;
			cfg.token.clear();
			cfg.username.clear();
			cfg.last_seen_id = 0;
		}
	} else if (key == "device") cfg.device = trim(value);
	else if (key == "backend") cfg.backend = trim(value);
	else if (key == "poll_interval") cfg.poll_interval = std::max(1, std::min(300, std::atoi(value.c_str())));
	else if (key == "auto_upload") cfg.auto_upload = (value == "1" || value == "true" || value == "yes");
	else if (key == "auto_download") cfg.auto_download = (value == "1" || value == "true" || value == "yes");
	else if (key == "max_content_length") cfg.max_content_length = std::max(1, std::atoi(value.c_str()));
	else if (key == "panel_enabled") cfg.panel_enabled = (value == "1" || value == "true" || value == "yes");
	else if (key == "panel_port") cfg.panel_port = std::max(1, std::min(65535, std::atoi(value.c_str())));
	else if (key == "panel_bind") {
		std::string bind = trim(value);
		if (bind == "localhost") bind = "127.0.0.1";
		if (!valid_ipv4(bind)) {
			std::cerr << "面板监听地址必须是 IPv4 地址，例如 127.0.0.1（仅本机）或 0.0.0.0（局域网）\n";
			return false;
		}
		cfg.panel_bind = bind;
	} else if (key == "panel_token") {
		std::string token = trim(value);
		if (token == "auto" || token == "random" || token == "generate") token = nc::random_token(24);
		cfg.panel_token = token;
	} else if (key == "history_sync_enabled") {
		cfg.history_sync_enabled = (value == "1" || value == "true" || value == "yes" || value == "on");
	} else if (key == "history_sync_shells") {
		cfg.history_sync_shells = nc::normalize_shell_list(value);
	} else if (key == "regenerate_device_id") cfg.device_id = nc::uuid_v4();
	else {
		std::cerr << "不支持修改的配置项: " << key << "\n";
		return false;
	}
	return cfg.save_user();
}

}  // namespace

int main(int argc, char** argv) {
	std::vector<std::string> args;
	std::string server_override, config_path, user_config_path, token_override;
	for (int i = 1; i < argc; ++i) {
		std::string a = argv[i];
		if (a == "-h" || a == "--help") { print_help(); return 0; }
		if (a == "-v" || a == "--version") { std::printf("net-clipboard-cli %s\n", kVersion); return 0; }
		if (a == "--server" && i + 1 < argc) { server_override = argv[++i]; continue; }
		if (a == "--config" && i + 1 < argc) { config_path = argv[++i]; continue; }
		if (a == "--user-config" && i + 1 < argc) { user_config_path = argv[++i]; continue; }
		if (a == "--token" && i + 1 < argc) { token_override = argv[++i]; continue; }
		args.push_back(a);
	}
	if (args.empty()) { print_help(); return 2; }

	nc::Config cfg;
	if (!config_path.empty()) cfg.system_config_path = config_path;
	if (!user_config_path.empty()) cfg.user_config_path = user_config_path;
	cfg.load();
	if (!server_override.empty()) cfg.server = server_override;
	if (!token_override.empty()) cfg.token = token_override;

	std::string cmd = args[0];
	std::vector<std::string> rest(args.begin() + 1, args.end());
	nc::ApiClient api(cfg.server_url(), cfg.token);

	if (cmd == "set-server" || cmd == "server") {
		if (rest.empty()) { show_config(cfg, "server"); return 0; }
		if (!set_config_value(cfg, "server", rest[0])) {
			std::cerr << "保存服务器地址失败\n";
			return 1;
		}
		std::printf("服务器地址已设置为: %s\n", cfg.server_url().c_str());
		std::printf("请执行 net-clipboard-cli login <用户名> 登录新服务器\n");
		return 0;
	}

	if (cmd == "config") {
		if (rest.empty()) { show_config(cfg, ""); return 0; }
		if (rest.size() == 1) { show_config(cfg, rest[0]); return 0; }
		if (!set_config_value(cfg, rest[0], rest[1])) {
			std::cerr << "保存配置失败\n";
			return 1;
		}
		std::printf("已更新配置: %s\n", rest[0].c_str());
		if (rest[0] == "history_sync_enabled" && cfg.history_sync_enabled) {
			std::printf("开启后仅同步之后新增的 Shell 历史命令；bash 实时捕获需执行 net-clipboard-cli install-hooks\n");
		}
		return 0;
	}

	if (cmd == "hook") {
		// 由 shell 钩子调用：仅在开启历史同步时写入本地暂存，快速返回且不访问网络
		if (!cfg.history_sync_enabled) return 0;
		std::string command_text;
		for (const auto& a : rest) {
			if (a == "--") continue;
			if (!command_text.empty()) command_text += " ";
			command_text += a;
		}
		if (trim(command_text).empty()) {
			std::ostringstream buffer;
			buffer << std::cin.rdbuf();
			command_text = buffer.str();
		}
		nc::HistorySync::append_hook_command(cfg, command_text);
		return 0;
	}

	if (cmd == "install-hooks" || cmd == "uninstall-hooks") {
		bool install = cmd == "install-hooks";
		std::vector<std::string> selected;
		for (const auto& a : rest) {
			if (a.rfind("--", 0) == 0) continue;
			selected.push_back(a);
		}
		std::string shell_list;
		if (selected.empty()) {
			shell_list = nc::normalize_shell_list(cfg.history_sync_shells);
		} else {
			for (std::size_t i = 0; i < selected.size(); ++i) {
				if (i) shell_list += ",";
				shell_list += selected[i];
			}
			shell_list = nc::normalize_shell_list(shell_list);
		}
		std::vector<std::string> shells;
		std::size_t pos = 0;
		while (pos <= shell_list.size()) {
			std::size_t comma = shell_list.find(',', pos);
			shells.push_back(shell_list.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos));
			if (comma == std::string::npos) break;
			pos = comma + 1;
		}
		int changed = 0;
		for (const std::string& shell : shells) {
			std::string path = hook_rc_path(shell);
			if (path.empty()) continue;
			std::string block = install ? hook_block_for(shell) : "";
			std::string err;
			if (!update_hook_file(path, block, install, &err)) {
				std::cerr << "失败: " << err << "\n";
				return 1;
			}
			std::printf("%s %s 钩子: %s\n", install ? "已写入" : "已移除", shell.c_str(), path.c_str());
			++changed;
		}
		if (changed == 0) {
			std::cerr << "未匹配到可用的 Shell（支持 bash / zsh / fish）\n";
			return 1;
		}
		std::printf("重新打开终端或执行 source 对应启动脚本后生效；需先 net-clipboard-cli config history_sync_enabled true\n");
		return 0;
	}

	if (cmd == "history-import") {
		if (!require_login(cfg)) return 1;
		int limit = 20;
		std::string limit_str = flag_value(rest, "--limit");
		if (!limit_str.empty()) {
			int parsed = std::atoi(limit_str.c_str());
			if (parsed > 0) limit = parsed;
		}
		nc::HistorySync hs(cfg, api);
		std::string err;
		int uploaded = hs.import_recent(limit, &err);
		if (uploaded < 0) {
			std::cerr << "导入失败: " << err << "\n";
			return 1;
		}
		std::printf("已同步 %d 条 Shell 历史命令到云端剪贴板历史（设备: %s · Shell）\n", uploaded,
					cfg.effective_device().c_str());
		return 0;
	}

	if (cmd == "login") {
		std::string username;
		for (const auto& a : rest) {
			if (a.rfind("--", 0) != 0) { username = a; break; }
		}
		if (username.empty()) {
			std::fputs("用户名: ", stderr);
			std::getline(std::cin, username);
			username = trim(username);
		}
		if (username.empty()) { std::cerr << "用户名不能为空\n"; return 1; }
		std::string password = flag_value(rest, "--password");
		if (password.empty()) password = read_password("密码: ");
		std::string device = flag_value(rest, "--device");
		if (device.empty()) device = cfg.effective_device();
		nc::ApiResult res = api.login(username, password, device, cfg.device_id);
		if (!res.ok()) { std::cerr << "登录失败: " << res.error << "\n"; return 1; }
		std::string token = json_str(res.data, "token");
		if (token.empty()) { std::cerr << "服务器未返回会话令牌，请确认使用桌面客户端协议\n"; return 1; }
		cfg.token = token;
		cfg.username = username;
		cfg.device = device;
		cfg.last_seen_id = 0;
		if (!cfg.save_user()) { std::cerr << "保存登录令牌失败\n"; return 1; }
		std::printf("已登录: %s · %s · %s\n", username.c_str(), device.c_str(), cfg.server_url().c_str());
		return 0;
	}

	if (cmd == "panel" || cmd == "web") {
		if (!cfg.panel_enabled) {
			std::cerr << "本地 Web 面板未启用，可执行 net-clipboard-cli config panel_enabled true 后重启服务\n";
			return 1;
		}
		std::string bind = cfg.panel_bind.empty() ? "127.0.0.1" : cfg.panel_bind;
		std::printf("Web 面板地址:\n");
		print_panel_addresses(cfg, "  ");
		if (panel_bind_is_loopback(bind)) {
			std::printf("面板仅监听本机回环地址，远程访问可用 SSH 隧道: ssh -L %d:127.0.0.1:%d <用户>@<主机>\n",
						cfg.panel_port, cfg.panel_port);
			std::printf("如需直接开放局域网访问: net-clipboard-cli config panel_bind 0.0.0.0 "
						"&& net-clipboard-cli config panel_token auto 后重启 net-clipboardd\n");
		} else {
			if (cfg.panel_token.empty()) {
				std::printf("警告: 面板已对外开放但未设置访问令牌，请执行 net-clipboard-cli config panel_token auto 后重启服务\n");
			} else {
				std::printf("面板访问令牌: %s\n", cfg.panel_token.c_str());
				std::printf("对外开放时浏览器打开面板需输入上述访问令牌，请勿泄露给不可信网络\n");
			}
		}
		std::printf("修改 panel_bind / panel_port / panel_enabled 后需重启 net-clipboardd 生效\n");
		if (has_flag(rest, "--open")) {
			std::string open_url = panel_bind_is_loopback(bind)
									   ? "http://127.0.0.1:" + std::to_string(cfg.panel_port) + "/"
									   : (bind == "0.0.0.0" ? "http://127.0.0.1:" + std::to_string(cfg.panel_port) + "/"
															: "http://" + bind + ":" + std::to_string(cfg.panel_port) + "/");
			std::string command = "xdg-open '" + open_url + "' >/dev/null 2>&1 &";
			if (std::system(command.c_str()) != 0) {
				std::cerr << "调用 xdg-open 失败，请手动在浏览器打开上述地址\n";
			}
		}
		return 0;
	}

	if (cmd == "status") {
		nc::ApiResult res = api.get_config();
		nc::LocalClipboard clipboard(cfg);
		std::printf("服务器地址: %s\n", cfg.server_url().c_str());
		if (!res.ok()) {
			std::printf("服务器状态: 不可达（%s）\n", res.error.c_str());
		} else {
			std::printf("服务器状态: 正常\n");
		}
		std::printf("登录账号:   %s\n", cfg.token.empty() ? "(未登录)" : cfg.username.c_str());
		std::printf("本机剪贴板: %s（可用: %s）\n", clipboard.backend_name().c_str(),
					clipboard.available_backends().c_str());
		std::printf("设备名称:   %s\n", cfg.effective_device().c_str());
		std::printf("轮询间隔:   %d 秒\n", cfg.poll_interval);
		return res.ok() ? 0 : 1;
	}

	if (cmd == "logout") {
		if (!cfg.token.empty()) api.logout();
		cfg.token.clear();
		cfg.username.clear();
		cfg.last_seen_id = 0;
		cfg.save_user();
		std::printf("已退出登录\n");
		return 0;
	}

	if (!require_login(cfg)) return 1;
	nc::LocalClipboard clipboard(cfg);
	nc::SyncEngine sync(cfg, clipboard, api);

	if (cmd == "whoami") {
		nc::ApiResult res = api.me();
		if (!res.ok()) { std::cerr << "错误: " << res.error << "\n"; return 1; }
		const nc::Json* user = res.data.get("user");
		std::string name = user ? json_str(*user, "username") : cfg.username;
		std::printf("当前用户: %s (%s)\n", name.c_str(), cfg.server_url().c_str());
		return 0;
	}

	if (cmd == "print") {
		std::string id = flag_value(rest, "--id");
		if (!id.empty()) {
			nc::ApiResult res = api.history(1, std::atoll(id.c_str()) + 1);
			if (!res.ok()) { std::cerr << "错误: " << res.error << "\n"; return 1; }
			const nc::Json* items = res.data.get("items");
			if (items && items->is_array()) {
				for (const nc::Json& it : items->as_array()) {
					const nc::Json* item_id = it.get("id");
					if (item_id && item_id->as_int() == std::atoll(id.c_str())) {
						std::string content = json_str(it, "content");
						std::cout.write(content.data(), static_cast<std::streamsize>(content.size()));
						std::cout.flush();
						return 0;
					}
				}
			}
			std::cerr << "记录不存在: " << id << "\n";
			return 1;
		}
		std::string content;
		clipboard.read(content);
		if (content.empty()) {
			// 本机为空时尝试从服务器拉取一次
			std::string status;
			sync.tick(&status);
			clipboard.read(content);
		}
		if (content.empty()) {
			std::cerr << "本机剪切板暂无内容\n";
			return 1;
		}
		std::cout.write(content.data(), static_cast<std::streamsize>(content.size()));
		if (::isatty(STDOUT_FILENO) && content.back() != '\n') std::cout << '\n';
		std::cout.flush();
		return 0;
	}

	if (cmd == "set" || cmd == "push") {
		std::string text;
		if (!rest.empty() && rest[0].rfind("--", 0) != 0) {
			for (std::size_t i = 0; i < rest.size(); ++i) {
				if (i) text += ' ';
				text += rest[i];
			}
		} else {
			std::ostringstream ss;
			ss << std::cin.rdbuf();
			text = trim(ss.str());
		}
		if (text.empty()) { std::cerr << "内容为空\n"; return 1; }
		if (text.size() > std::size_t(cfg.max_content_length)) {
			std::cerr << "内容超过 " << cfg.max_content_length << " 字节，未写入\n";
			return 1;
		}
		if (!clipboard.write(text)) {
			std::cerr << "写入本机剪贴板失败\n";
			return 1;
		}
		sync.mark_remote_write(text);
		nc::ApiResult res = api.push(text, cfg.effective_device(), cfg.device_id, nc::uuid_v4());
		if (!res.ok()) {
			std::cerr << "已写入本机剪贴板，但同步失败: " << res.error << "\n";
			return 1;
		}
		const nc::Json* item = res.data.get("item");
		int64_t id = (item && item->get("id")) ? item->get("id")->as_int() : 0;
		if (id > cfg.last_seen_id) {
			cfg.last_seen_id = id;
			cfg.save_user();
		}
		std::printf("已写入本机剪贴板并同步 (id: %lld)\n", static_cast<long long>(id));
		return 0;
	}

	if (cmd == "sync") {
		std::string status;
		if (!sync.tick(&status)) { std::cerr << status << "\n"; return 1; }
		std::printf("%s\n", status.empty() ? "同步完成" : status.c_str());
		return 0;
	}

	if (cmd == "history") {
		int limit = 20;
		std::string l = flag_value(rest, "--limit");
		if (!l.empty()) limit = std::atoi(l.c_str());
		nc::ApiResult res = api.history(limit, 0, flag_value(rest, "--q"), flag_value(rest, "--device"));
		if (!res.ok()) { std::cerr << "错误: " << res.error << "\n"; return 1; }
		const nc::Json* items = res.data.get("items");
		bool full = has_flag(rest, "--full");
		if (!items || items->as_array().empty()) {
			std::printf("暂无历史记录\n");
			return 0;
		}
		for (const nc::Json& it : items->as_array()) {
			int64_t id = it.get("id") ? it.get("id")->as_int() : 0;
			std::printf("%lld  %s  %s  %s\n", static_cast<long long>(id),
						json_str(it, "created_at").c_str(), json_str(it, "device").c_str(),
						short_content(json_str(it, "content"), full).c_str());
		}
		return 0;
	}

	if (cmd == "delete" || cmd == "del") {
		std::string id = flag_value(rest, "--id");
		if (id.empty()) { std::cerr << "用法: net-clipboard-cli delete --id <记录ID>\n"; return 2; }
		nc::ApiResult res = api.delete_clips(std::atoll(id.c_str()));
		if (!res.ok()) { std::cerr << "错误: " << res.error << "\n"; return 1; }
		std::printf("已删除 %lld 条记录\n",
					static_cast<long long>(res.data.get("deleted") ? res.data.get("deleted")->as_int() : 0));
		return 0;
	}

	if (cmd == "clear") {
		nc::ApiResult res = api.delete_clips(0, flag_value(rest, "--device"));
		if (!res.ok()) { std::cerr << "错误: " << res.error << "\n"; return 1; }
		std::printf("已删除 %lld 条记录\n",
					static_cast<long long>(res.data.get("deleted") ? res.data.get("deleted")->as_int() : 0));
		return 0;
	}

	if (cmd == "devices") {
		nc::ApiResult res = api.devices();
		if (!res.ok()) { std::cerr << "错误: " << res.error << "\n"; return 1; }
		const nc::Json* list = res.data.get("devices");
		if (!list || list->as_array().empty()) { std::printf("暂无设备\n"); return 0; }
		for (const nc::Json& d : list->as_array()) {
			std::printf("%s  %s  %s%s\n", json_str(d, "device").c_str(), json_str(d, "client").c_str(),
						json_str(d, "device_id").c_str(),
						(d.get("current") && d.get("current")->as_bool()) ? "  (当前)" : "");
		}
		return 0;
	}

	std::cerr << "未知命令: " << cmd << "（使用 --help 查看用法）\n";
	return 2;
}
