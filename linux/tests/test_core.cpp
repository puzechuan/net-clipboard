#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "../src/client/api.h"
#include "../src/client/clipboard.h"
#include "../src/client/history_sync.h"
#include "../src/client/panel.h"
#include "../src/client/sync.h"
#include "../src/core/config.h"
#include "../src/core/crypto.h"
#include "../src/core/http.h"
#include "../src/core/json.h"
#include "../src/core/shell_history.h"
#include "../src/core/util.h"

namespace {

int g_checks = 0;
int g_failures = 0;

void check(bool ok, const std::string& name) {
	++g_checks;
	if (!ok) {
		++g_failures;
		std::printf("  [FAIL] %s\n", name.c_str());
	}
}

void clean_dir(const std::string& dir) {
	std::string cmd = "rm -rf \"" + dir + "\"";
	if (std::system(cmd.c_str()) != 0) {}
}

void test_crypto() {
	unsigned char b[32] = {};
	check(nc::random_bytes(b, sizeof(b)), "random_bytes succeeds");
	bool nonzero = false;
	for (unsigned char v : b) if (v) nonzero = true;
	check(nonzero, "random_bytes produces entropy");
	std::string t1 = nc::random_token(24);
	std::string t2 = nc::random_token(24);
	check(t1.size() == 32 && t2.size() == 32, "random_token length");
	check(t1 != t2, "random_token unique");
	for (char c : t1) {
		check(std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_', "base64url charset");
	}
	std::string u1 = nc::uuid_v4(), u2 = nc::uuid_v4();
	check(u1.size() == 36 && u1[8] == '-' && u1[13] == '-' && u1[18] == '-' && u1[23] == '-', "uuid_v4 format");
	check(u1[14] == '4', "uuid_v4 version nibble");
	check(u1 != u2, "uuid_v4 unique");
}

void test_json() {
	nc::Json obj = nc::Json::object();
	obj.set("name", nc::Json::string("中文\n\"测试\""));
	obj.set("count", nc::Json::integer(42));
	obj.set("ok", nc::Json::boolean(true));
	nc::Json list = nc::Json::array();
	list.push_back(nc::Json::integer(1));
	obj.set("list", list);
	std::string dumped = obj.dump();
	nc::Json parsed;
	std::string err;
	check(nc::Json::parse(dumped, parsed, &err), "json parse: " + err);
	check(parsed.get("name") && parsed.get("name")->as_string() == "中文\n\"测试\"", "json unicode/escape");
	check(parsed.get("count")->as_int() == 42, "json integer");
	check(parsed.get("ok")->as_bool(), "json bool");
	check(parsed.get("list")->as_array().size() == 1, "json array");
	const char* surrogate = "{\"emoji\":\"\\uD83D\\uDE00\"}";
	check(nc::Json::parse(surrogate, parsed, &err) && parsed.get("emoji")->as_string() == "\xF0\x9F\x98\x80",
		  "json surrogate pair");
	check(!nc::Json::parse("{\"broken\":", parsed, &err), "json reject malformed");
	check(nc::sanitize_utf8("a\xFF" "b") == "a\xEF\xBF\xBD" "b", "sanitize utf8");
}

void test_http() {
	nc::HttpRequest req;
	std::string err;
	std::string raw =
		"POST /api/history?limit=5&q=%E4%B8%AD%E6%96%87&empty= HTTP/1.1\r\n"
		"Host: 127.0.0.1:8765\r\nContent-Length: 11\r\nX-Test: a\r\n\r\nhello world";
	check(nc::parse_http_request(raw, req, &err), "http parse: " + err);
	check(req.method == "POST" && req.path == "/api/history", "http request line");
	check(req.query_param("limit") == "5" && req.query_param("q") == "中文", "http query decode");
	check(req.header("x-test") == "a" && req.header("X-TEST") == "a", "http header case-insensitive");
	check(req.body == "hello world", "http body content-length");
	check(!nc::parse_http_request("GET / HTTP/1.1\r\nBadHeader\r\n\r\n", req, &err),
		  "http reject malformed header");
	nc::Json obj = nc::Json::object();
	obj.set("ok", nc::Json::boolean(true));
	std::string resp = nc::HttpResponse::json(201, obj).serialize();
	check(resp.rfind("HTTP/1.1 201 Created\r\n", 0) == 0, "http response status line");
	check(resp.find("Content-Type: application/json") != std::string::npos, "http response json header");
	check(resp.find("\r\n\r\n{\"ok\":true}") != std::string::npos, "http response body");
	check(nc::url_decode("a%20b+c%2F") == "a b c/", "url_decode");
}

void test_util() {
	check(nc::trim("  hello \t\r\n") == "hello", "trim");
	check(nc::url_encode("中文 a/b&c") == "%E4%B8%AD%E6%96%87%20a%2Fb%26c", "url_encode UTF-8");
	check(nc::valid_username("admin_01"), "valid_username accepts");
	check(!nc::valid_username("a"), "valid_username rejects short");
	check(nc::valid_password("12345678") && !nc::valid_password("short"), "valid_password");
	check(nc::iso8601(0) == "1970-01-01T00:00:00Z", "iso8601 epoch");
	std::string base = "build/test/util";
	clean_dir(base);
	check(nc::make_dirs(base + "/a/b/c"), "make_dirs absolute path keeps leading slash");
	{
		std::ifstream f(base + "/a/b/c/marker");
		check(!f.good(), "absolute path did not create relative dir");
	}
	check(nc::write_file_atomic(base + "/a/b/c/file.txt", "你好\nworld"), "write_file_atomic");
	std::string content;
	check(nc::read_file(base + "/a/b/c/file.txt", content) && content == "你好\nworld", "read_file");
	clean_dir("build/test/util");
	// make_dirs 再次验证根路径与已存在路径
	check(nc::make_dirs("/tmp") && nc::make_dirs(base + "/a/b"), "make_dirs idempotent");
	clean_dir(base);
}

void test_config(const std::string& dir) {
	clean_dir(dir);
	nc::make_dirs(dir);
	nc::Config cfg;
	cfg.system_config_path = dir + "/system.conf";
	cfg.user_config_path = dir + "/user.json";
	check(nc::write_file_atomic(cfg.system_config_path,
							   "server=https://example.org/\npoll_interval=9\nauto_upload=false\n"),
		  "write system config");
	std::string out;
	nc::Config loaded;
	loaded.system_config_path = cfg.system_config_path;
	loaded.user_config_path = cfg.user_config_path;
	loaded.load();
	check(loaded.server_url() == "https://example.org", "system server loaded & trailing slash stripped");
	check(loaded.poll_interval == 9 && !loaded.auto_upload, "system options loaded");
	check(!loaded.device_id.empty(), "device_id generated");

	nc::Json user = nc::Json::object();
	user.set("server", nc::Json::string("https://custom.example.com"));
	user.set("token", nc::Json::string("tok-abcdef1234567890"));
	user.set("username", nc::Json::string("admin"));
	user.set("device", nc::Json::string("Linux · test"));
	user.set("device_id", nc::Json::string("11111111-2222-4333-8444-555555555555"));
	user.set("last_seen_id", nc::Json::integer(77));
	check(nc::write_file_atomic(cfg.user_config_path, user.dump()), "write user config");
	nc::Config merged;
	merged.system_config_path = cfg.system_config_path;
	merged.user_config_path = cfg.user_config_path;
	merged.load();
	check(merged.server_url() == "https://custom.example.com", "user config overrides system");
	check(merged.token == "tok-abcdef1234567890" && merged.username == "admin", "user session loaded");
	check(merged.device_id == "11111111-2222-4333-8444-555555555555", "device_id loaded");
	check(merged.last_seen_id == 77, "last_seen_id loaded");

	merged.poll_interval = 3;
	merged.fallback_clipboard = "中文内容\n第二行";
	check(merged.save_user(), "save_user");
	nc::Config reopened;
	reopened.system_config_path = cfg.system_config_path;
	reopened.user_config_path = cfg.user_config_path;
	reopened.load();
	check(reopened.poll_interval == 3 && reopened.fallback_clipboard == "中文内容\n第二行",
		  "save_user persisted unicode & options");
#ifndef _WIN32
	struct stat st{};
	check(::stat(cfg.user_config_path.c_str(), &st) == 0 && (st.st_mode & 0777) == 0600,
		  "user config mode 0600");
#endif
}

void test_clipboard(const std::string& dir) {
	clean_dir(dir);
	nc::Config cfg;
	cfg.user_config_path = dir + "/user.json";
	cfg.backend = "internal";
	cfg.max_content_length = 100000;
	nc::LocalClipboard clip(cfg);
	check(clip.backend_name() == "internal", "internal clipboard backend");
	std::string value;
	check(clip.read(value) && value.empty(), "empty clipboard initially");
	check(clip.write("hello 本机剪贴板"), "internal clipboard write");
	check(clip.read(value) && value == "hello 本机剪贴板", "internal clipboard read");
	check(clip.is_recent_write("hello 本机剪贴板"), "recent write tracked");
	clip.clear_recent_write();
	check(!clip.is_recent_write("hello 本机剪贴板"), "recent write cleared");
	nc::LocalClipboard reopened(cfg);
	check(reopened.read(value) && value == "hello 本机剪贴板", "fallback persisted to disk");
	clean_dir(dir);
}

#ifndef _WIN32
// 本地模拟 Cloudflare 服务端，覆盖客户端 API 与同步引擎的全部关键路径。
class MockServer {
public:
	MockServer() : server_fd_(-1) {
		server_fd_ = ::socket(AF_INET, SOCK_STREAM, 0);
		int yes = 1;
		::setsockopt(server_fd_, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
		sockaddr_in addr{};
		addr.sin_family = AF_INET;
		addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		addr.sin_port = 0;
		::bind(server_fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
		socklen_t len = sizeof(addr);
		::getsockname(server_fd_, reinterpret_cast<sockaddr*>(&addr), &len);
		port_ = ntohs(addr.sin_port);
		::listen(server_fd_, 8);
		thread_ = pthread_t{};
		pthread_create(&thread_, nullptr, &MockServer::run, this);
	}
	~MockServer() {
		stop_ = true;
		::shutdown(server_fd_, SHUT_RDWR);
		::close(server_fd_);
		pthread_join(thread_, nullptr);
	}
	std::string url() const { return "http://127.0.0.1:" + std::to_string(port_); }
	int push_count() const {
		std::lock_guard<std::mutex> lock(mu_);
		return push_count_;
	}
	// 模拟另一台设备上传了一条记录
	void inject_remote(const std::string& content) {
		std::lock_guard<std::mutex> lock(mu_);
		next_id_++;
		items_[next_id_] = content;
	}
	int64_t latest_id() const {
		std::lock_guard<std::mutex> lock(mu_);
		return next_id_;
	}

private:
	static void* run(void* self) {
		static_cast<MockServer*>(self)->loop();
		return nullptr;
	}
	void loop() {
		while (!stop_) {
			int fd = ::accept(server_fd_, nullptr, nullptr);
			if (fd < 0) break;
			handle(fd);
			::close(fd);
		}
	}
	static std::string read_request(int fd) {
		std::string out;
		char buf[4096];
		std::size_t header_end = std::string::npos;
		while (header_end == std::string::npos) {
			ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
			if (n <= 0) return {};
			out.append(buf, std::size_t(n));
			header_end = out.find("\r\n\r\n");
			if (out.size() > 65536) return {};
		}
		std::size_t body_len = 0;
		std::istringstream lines(out.substr(0, header_end));
		std::string line;
		while (std::getline(lines, line)) {
			if (!line.empty() && line.back() == '\r') line.pop_back();
			std::string lower = line;
			for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			if (lower.rfind("content-length:", 0) == 0) {
				body_len = static_cast<std::size_t>(std::atoll(line.c_str() + 15));
			}
		}
		std::size_t total = header_end + 4 + body_len;
		while (out.size() < total) {
			ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
			if (n <= 0) return {};
			out.append(buf, std::size_t(n));
		}
		return out;
	}
	nc::Json make_item(int64_t id, const std::string& content, const std::string& device) {
		nc::Json it = nc::Json::object();
		it.set("id", nc::Json::integer(id));
		it.set("content", nc::Json::string(content));
		it.set("content_type", nc::Json::string("text/plain"));
		it.set("device", nc::Json::string(device));
		return it;
	}
	void handle(int fd) {
		std::string raw = read_request(fd);
		std::size_t header_end = raw.find("\r\n\r\n");
		if (header_end == std::string::npos) return;
		std::string head = raw.substr(0, header_end);
		std::string body = raw.substr(header_end + 4);
		std::istringstream first_line(head.substr(0, head.find("\r\n")));
		std::string method, path, proto;
		first_line >> method >> path >> proto;
		std::string query;
		std::size_t q = path.find('?');
		if (q != std::string::npos) {
			query = path.substr(q + 1);
			path = path.substr(0, q);
		}
		nc::Json resp = nc::Json::object();
		int status = 200;
		std::lock_guard<std::mutex> lock(mu_);
		if (method == "GET" && path == "/api/config") {
			resp.set("max_content_length", nc::Json::integer(100000));
		} else if (method == "POST" && path == "/api/login") {
			if (head.find("X-Client: linux") == std::string::npos) {
				status = 400;
				resp.set("error", nc::Json::string("missing X-Client: linux"));
			} else {
				resp.set("token", nc::Json::string("mock-token-1234567890"));
				resp.set("user", nc::Json::object().set("username", nc::Json::string("admin")));
			}
		} else if (method == "GET" && path == "/api/me") {
			resp.set("user", nc::Json::object().set("username", nc::Json::string("admin")));
		} else if (method == "POST" && path == "/api/heartbeat") {
			resp.set("ok", nc::Json::boolean(true));
		} else if (method == "POST" && path == "/api/logout") {
			resp.set("ok", nc::Json::boolean(true));
		} else if (method == "POST" && path == "/api/clipboard") {
			nc::Json req;
			if (!nc::Json::parse(body, req)) { status = 400; resp.set("error", nc::Json::string("bad json")); }
			else {
				std::string content = req.get("content") ? req.get("content")->as_string() : "";
				const nc::Json* src = req.get("source");
				if (!src || !src->is_string() || src->as_string() != "linux") {
					status = 400;
					resp.set("error", nc::Json::string("source must be linux"));
				} else {
					++push_count_;
					++next_id_;
					items_[next_id_] = content;
					resp.set("duplicate", nc::Json::boolean(false));
					resp.set("item", make_item(next_id_, content, "Linux · mock"));
					status = 201;
				}
			}
		} else if (method == "GET" && path == "/api/clipboard") {
			int64_t after = 0;
			if (query.rfind("after=", 0) == 0) after = std::atoll(query.c_str() + 6);
			if (next_id_ > 0) {
				resp.set("item", make_item(next_id_, items_[next_id_], "Linux · mock"));
				resp.set("unchanged", nc::Json::boolean(next_id_ <= after));
			} else {
				resp.set("item", nc::Json::null());
				resp.set("unchanged", nc::Json::boolean(false));
			}
		} else if (method == "GET" && path == "/api/clipboard/history") {
			std::string q;
			std::size_t pos = query.find("q=");
			if (pos != std::string::npos) {
				std::string enc = query.substr(pos + 2);
				std::size_t amp = enc.find('&');
				if (amp != std::string::npos) enc = enc.substr(0, amp);
				// 仅解码 UTF-8 百分号转义
				for (std::size_t i = 0; i < enc.size(); ++i) {
					if (enc[i] == '%' && i + 2 < enc.size()) {
						char hex[3] = {enc[i + 1], enc[i + 2], '\0'};
						q.push_back(static_cast<char>(std::strtol(hex, nullptr, 16)));
						i += 2;
					} else q.push_back(enc[i]);
				}
			}
			nc::Json arr = nc::Json::array();
			for (auto it = items_.rbegin(); it != items_.rend(); ++it) {
				if (!q.empty() && it->second.find(q) == std::string::npos) continue;
				arr.push_back(make_item(it->first, it->second, "Linux · mock"));
			}
			resp.set("items", arr);
			resp.set("hasMore", nc::Json::boolean(false));
		} else if (method == "DELETE" && path == "/api/clipboard") {
			int64_t deleted = 0;
			if (query.rfind("id=", 0) == 0) {
				int64_t id = std::atoll(query.c_str() + 3);
				deleted = static_cast<int64_t>(items_.erase(id));
			} else {
				deleted = static_cast<int64_t>(items_.size());
				items_.clear();
			}
			resp.set("deleted", nc::Json::integer(deleted));
		} else if (method == "GET" && path == "/api/clipboard/devices") {
			nc::Json arr = nc::Json::array();
			nc::Json d = nc::Json::object();
			d.set("device", nc::Json::string("Linux · mock"));
			d.set("client", nc::Json::string("linux"));
			d.set("device_id", nc::Json::string("11111111-2222-4333-8444-555555555555"));
			d.set("current", nc::Json::boolean(true));
			arr.push_back(d);
			resp.set("devices", arr);
		} else {
			status = 404;
			resp.set("error", nc::Json::string("not found"));
		}
		std::string payload = resp.dump();
		const char* text = status == 200 ? "OK" : (status == 201 ? "Created" : "Error");
		std::string out = "HTTP/1.1 " + std::to_string(status) + " " + text +
						  "\r\nContent-Type: application/json\r\nContent-Length: " +
						  std::to_string(payload.size()) + "\r\nConnection: close\r\n\r\n" + payload;
		ssize_t sent = 0;
		while (static_cast<std::size_t>(sent) < out.size()) {
			ssize_t n = ::send(fd, out.data() + sent, out.size() - static_cast<std::size_t>(sent), MSG_NOSIGNAL);
			if (n <= 0) break;
			sent += n;
		}
	}

	int server_fd_;
	int port_ = 0;
	pthread_t thread_;
	std::atomic<bool> stop_{false};
	mutable std::mutex mu_;
	int push_count_ = 0;
	int64_t next_id_ = 0;
	std::map<int64_t, std::string> items_;
};

void test_client_flow(const std::string& dir) {
	clean_dir(dir);
	nc::make_dirs(dir);
	MockServer server;
	nc::Config cfg;
	cfg.system_config_path = dir + "/system.conf";
	cfg.user_config_path = dir + "/user.json";
	cfg.backend = "internal";
	cfg.server = server.url();

	nc::ApiClient api(cfg.server_url(), cfg.token);
	nc::ApiResult cfg_res = api.get_config();
	check(cfg_res.ok() && cfg_res.data.get("max_content_length")->as_int() == 100000, "api /api/config");

	nc::ApiResult bad = nc::ApiClient("http://127.0.0.1:1").get_config();
	check(!bad.ok() && bad.status == 0 && bad.error == "服务器地址无法访问", "api unreachable message");

	nc::ApiResult login = api.login("admin", "password123", cfg.effective_device(), cfg.device_id);
	check(login.ok() && login.data.get("token")->as_string() == "mock-token-1234567890", "api login returns token");
	cfg.token = login.data.get("token")->as_string();
	cfg.username = "admin";
	api.set_token(cfg.token);
	check(api.me().ok(), "api /api/me authenticated");
	check(api.heartbeat().ok(), "api heartbeat");

	nc::LocalClipboard clip(cfg);
	nc::SyncEngine sync(cfg, clip, api);
	check(clip.write("本机新内容 中文"), "write local clipboard");
	std::string status;
	check(sync.tick(&status), "sync tick after login");
	check(server.push_count() == 1, "local clipboard pushed once");
	check(cfg.last_seen_id == 1, "last_seen_id updated after push");
	check(sync.tick(&status), "second sync tick");
	check(server.push_count() == 1, "no duplicate upload for unchanged clipboard");

	server.inject_remote("来自手机的内容");
	check(sync.tick(&status), "sync tick receives remote");
	std::string current;
	check(clip.read(current) && current == "来自手机的内容", "remote content applied to local clipboard");
	check(server.push_count() == 1, "echo guard prevents re-upload");
	check(cfg.last_seen_id == server.latest_id(), "last_seen_id advanced for remote item");

	nc::ApiResult history = api.history(10, 0, "手机");
	check(history.ok() && history.data.get("items")->as_array().size() == 1, "api history");
	nc::ApiResult del = api.delete_clips(1);
	check(del.ok() && del.data.get("deleted")->as_int() == 1, "api delete single clip");
	check(api.devices().ok() && api.devices().data.get("devices")->as_array().size() == 1,
		  "api devices lists linux client");
	check(api.request("GET", "/api/unknown").status == 404, "api 404 propagated");
	check(api.logout().ok(), "api logout");
	clean_dir(dir);
}

// 通过原始 socket 访问本地面板，验证 HTTP 层与全部面板接口
struct TestReply {
	int status = 0;
	std::string body;
	std::string raw;
};

TestReply test_http_call(int port, const std::string& method, const std::string& path,
						 const std::string& body = "", bool panel_header = true,
						 const std::string& host = "", const std::string& token = "") {
	TestReply reply;
	int fd = ::socket(AF_INET, SOCK_STREAM, 0);
	if (fd < 0) return reply;
	sockaddr_in addr{};
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	addr.sin_port = htons(static_cast<uint16_t>(port));
	if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
		::close(fd);
		return reply;
	}
	std::string req = method + " " + path + " HTTP/1.1\r\n";
	req += "Host: " + (host.empty() ? "127.0.0.1:" + std::to_string(port) : host) + "\r\n";
	if (panel_header) req += "X-NC-Panel: 1\r\n";
	if (!token.empty()) req += "X-NC-Panel-Token: " + token + "\r\n";
	if (!body.empty()) {
		req += "Content-Type: application/json\r\nContent-Length: " + std::to_string(body.size()) + "\r\n";
	}
	req += "\r\n" + body;
	std::size_t sent = 0;
	while (sent < req.size()) {
		ssize_t n = ::send(fd, req.data() + sent, req.size() - sent, MSG_NOSIGNAL);
		if (n <= 0) break;
		sent += static_cast<std::size_t>(n);
	}
	char buf[4096];
	while (true) {
		ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
		if (n <= 0) break;
		reply.raw.append(buf, static_cast<std::size_t>(n));
	}
	::close(fd);
	std::size_t header_end = reply.raw.find("\r\n\r\n");
	if (header_end != std::string::npos) {
		std::string line = reply.raw.substr(0, reply.raw.find("\r\n"));
		std::size_t sp = line.find(' ');
		reply.status = sp == std::string::npos ? 0 : std::atoi(line.c_str() + sp + 1);
		reply.body = reply.raw.substr(header_end + 4);
	}
	return reply;
}

void test_panel(const std::string& dir) {
	clean_dir(dir);
	nc::make_dirs(dir + "/web");
	MockServer server;
	nc::Config cfg;
	cfg.system_config_path = dir + "/system.conf";
	cfg.user_config_path = dir + "/user.json";
	cfg.backend = "internal";
	cfg.server = server.url();
	check(nc::write_file_atomic(dir + "/web/index.html", "<!doctype html><title>ZETAI Panel</title>"),
		  "write panel index");
	check(nc::write_file_atomic(dir + "/web/app.css", "body{}"), "write panel css");
	check(nc::write_file_atomic(dir + "/web/app.js", "console.log('ok');"), "write panel js");

	nc::ApiClient api(cfg.server_url(), cfg.token);
	nc::LocalClipboard clip(cfg);
	nc::SyncEngine sync(cfg, clip, api);
	std::mutex mu;
	nc::PanelServer panel(cfg, clip, api, sync, mu, dir + "/web");
	std::string err;
	check(panel.start(0, &err), "panel start: " + err);
	int port = panel.port();
	check(port > 0, "panel ephemeral port");

	TestReply page = test_http_call(port, "GET", "/", "", false);
	check(page.status == 200 && page.body.find("ZETAI Panel") != std::string::npos,
		  "panel serves index.html");
	TestReply css = test_http_call(port, "GET", "/app.css", "", false);
	check(css.status == 200 && css.raw.find("text/css") != std::string::npos, "panel serves app.css");
	TestReply no_header = test_http_call(port, "GET", "/api/status", "", false);
	check(no_header.status == 403, "panel api requires X-NC-Panel header");
	TestReply bad_host = test_http_call(port, "GET", "/api/status", "", true, "evil.example.com");
	check(bad_host.status == 403, "panel rejects non-loopback Host");

	nc::Json st_json;
	TestReply st = test_http_call(port, "GET", "/api/status?probe=1");
	check(st.status == 200 && nc::Json::parse(st.body, st_json), "panel status json");
	check(!st_json.get("logged_in")->as_bool(), "panel status logged out initially");
	check(st_json.get("server_ok") && st_json.get("server_ok")->as_bool(), "panel probe server ok");
	check(st_json.get("clipboard_backend")->as_string() == "internal", "panel clipboard backend");

	nc::Json login_body = nc::Json::object();
	login_body.set("server", nc::Json::string(server.url()));
	login_body.set("username", nc::Json::string("admin"));
	login_body.set("password", nc::Json::string("password123"));
	login_body.set("device", nc::Json::string("Linux · panel"));
	TestReply login = test_http_call(port, "POST", "/api/login", login_body.dump());
	check(login.status == 200, "panel login ok");
	check(!cfg.token.empty() && cfg.username == "admin" && cfg.effective_device() == "Linux · panel",
		  "panel login saves session & device");
	check(api.me().ok(), "panel login token valid");

	nc::Json push_body = nc::Json::object();
	push_body.set("content", nc::Json::string("来自面板的内容 中文"));
	TestReply push = test_http_call(port, "POST", "/api/clipboard", push_body.dump());
	check(push.status == 200 && server.push_count() == 1, "panel push syncs to cloud");
	std::string local;
	check(clip.read(local) && local == "来自面板的内容 中文", "panel push writes local clipboard");
	check(cfg.last_seen_id == 1, "panel push advances last_seen_id");

	nc::Json local_body = nc::Json::object();
	local_body.set("content", nc::Json::string("仅本机历史内容"));
	TestReply local_res = test_http_call(port, "POST", "/api/clipboard/local", local_body.dump());
	check(local_res.status == 200, "panel local clipboard write");
	std::string status_text;
	check(sync.tick(&status_text) && server.push_count() == 1, "panel local write not re-uploaded");

	server.inject_remote("云端最新来自手机");
	TestReply pull = test_http_call(port, "POST", "/api/clipboard/pull");
	check(pull.status == 200 && clip.read(local) && local == "云端最新来自手机",
		  "panel pull latest to local");

	nc::Json hist_json;
	TestReply hist = test_http_call(port, "GET", "/api/history?limit=10");
	check(hist.status == 200 && nc::Json::parse(hist.body, hist_json) && hist_json.get("items") &&
			  hist_json.get("items")->as_array().size() >= 2,
		  "panel history lists records");

	nc::Json dev_json;
	TestReply devs = test_http_call(port, "GET", "/api/devices");
	check(devs.status == 200 && nc::Json::parse(devs.body, dev_json) && dev_json.get("devices") &&
			  dev_json.get("devices")->as_array().size() == 1 &&
			  dev_json.get("devices")->as_array().front().get("client")->as_string() == "linux",
		  "panel devices shows linux client");

	nc::Json del_json;
	TestReply del = test_http_call(port, "DELETE", "/api/history?id=1");
	check(del.status == 200 && nc::Json::parse(del.body, del_json) &&
			  del_json.get("deleted")->as_int() == 1,
		  "panel delete history record");

	nc::Json cfg_body = nc::Json::object();
	cfg_body.set("device", nc::Json::string("Linux · panel-2"));
	cfg_body.set("poll_interval", nc::Json::integer(7));
	cfg_body.set("auto_upload", nc::Json::boolean(false));
	TestReply cfg_res = test_http_call(port, "POST", "/api/config", cfg_body.dump());
	check(cfg_res.status == 200 && cfg.device == "Linux · panel-2" && cfg.poll_interval == 7 &&
			  !cfg.auto_upload,
		  "panel config update");
	nc::Config reopened;
	reopened.system_config_path = cfg.system_config_path;
	reopened.user_config_path = cfg.user_config_path;
	reopened.load();
	check(reopened.device == "Linux · panel-2" && reopened.poll_interval == 7 && !reopened.auto_upload &&
			  reopened.panel_port == cfg.panel_port && reopened.panel_bind == "127.0.0.1",
		  "panel config persisted");

	nc::Json bad_cfg = nc::Json::object();
	bad_cfg.set("backend", nc::Json::string("bogus"));
	check(test_http_call(port, "POST", "/api/config", bad_cfg.dump()).status == 400,
		  "panel rejects invalid backend");

	TestReply logout = test_http_call(port, "POST", "/api/logout");
	check(logout.status == 200 && cfg.token.empty(), "panel logout clears token");
	check(test_http_call(port, "GET", "/api/history").status == 401, "panel history requires login");

	nc::Json srv_body = nc::Json::object();
	srv_body.set("server", nc::Json::string("https://other.example.com/"));
	TestReply srv = test_http_call(port, "POST", "/api/set-server", srv_body.dump());
	check(srv.status == 200 && cfg.server_url() == "https://other.example.com",
		  "panel set server normalized");

	nc::Json back = nc::Json::object();
	back.set("server", nc::Json::string(server.url()));
	test_http_call(port, "POST", "/api/set-server", back.dump());
	TestReply probe = test_http_call(port, "GET", "/api/status?probe=1");
	check(probe.status == 200 && nc::Json::parse(probe.body, st_json) &&
			  st_json.get("server_ok")->as_bool(),
		  "panel probe after restoring server");

	panel.stop();

	// 对外监听：Host 仅允许回环与字面 IP，所有 /api/* 需要访问令牌
	cfg.panel_token = "panel-secret-token";
	nc::PanelServer exposed(cfg, clip, api, sync, mu, dir + "/web");
	check(exposed.start(0, &err, "0.0.0.0"), "panel start on 0.0.0.0: " + err);
	int eport = exposed.port();
	check(exposed.exposed(), "panel reports exposed mode");
	std::string lan_host = "192.168.26.103:" + std::to_string(eport);
	TestReply e_page = test_http_call(eport, "GET", "/", "", false, lan_host);
	check(e_page.status == 200, "exposed panel serves index without token");
	TestReply no_token = test_http_call(eport, "GET", "/api/status", "", true, lan_host);
	nc::Json token_json;
	check(no_token.status == 401 && nc::Json::parse(no_token.body, token_json) &&
			  token_json.get("code") && token_json.get("code")->as_string() == "panel_token_required",
		  "exposed panel api requires token");
	TestReply wrong_token = test_http_call(eport, "GET", "/api/status", "", true, lan_host, "wrong");
	check(wrong_token.status == 401, "exposed panel rejects wrong token");
	TestReply good_token = test_http_call(eport, "GET", "/api/status", "", true, lan_host, "panel-secret-token");
	check(good_token.status == 200, "exposed panel accepts valid token");
	TestReply loop_no_token = test_http_call(eport, "GET", "/api/status", "", true, "", "");
	check(loop_no_token.status == 401, "exposed panel requires token on loopback Host too");
	TestReply rebind = test_http_call(eport, "GET", "/api/status", "", true, "evil.example.com",
									  "panel-secret-token");
	check(rebind.status == 403, "exposed panel rejects domain Host");
	exposed.stop();
	nc::PanelServer invalid(cfg, clip, api, sync, mu, dir + "/web");
	check(!invalid.start(0, &err, "not-an-ip"), "panel rejects invalid bind address");

	clean_dir(dir);
}

void test_shell_history() {
	std::vector<nc::ShellHistoryEntry> bash =
		nc::parse_bash_history("#1700000001\necho one\nls -la\n#1700000002\necho multi \\\nline\n");
	check(bash.size() == 3, "bash history entry count");
	check(bash[0].command == "echo one" && bash[0].timestamp == 1700000001, "bash plain command + timestamp");
	check(bash[1].command == "ls -la" && bash[1].timestamp == 0, "bash command without timestamp");
	check(bash[2].command == "echo multi \nline", "bash continuation line joined");

	std::vector<nc::ShellHistoryEntry> zsh =
		nc::parse_zsh_history(": 1700000010:5;git status\nplain-command\n: 1700000011:0;echo hi \\\nthere\n");
	check(zsh.size() == 3 && zsh[0].command == "git status" && zsh[0].timestamp == 1700000010,
		  "zsh extended history format");
	check(zsh[1].command == "plain-command" && zsh[1].timestamp == 0, "zsh plain line");
	check(zsh[2].command == "echo hi \nthere", "zsh continuation line joined");

	std::vector<nc::ShellHistoryEntry> fish =
		nc::parse_fish_history("- cmd: echo hello\\nworld\n  when: 1700000020\n- cmd: ls\\\\dir\n  when: 1700000021\n");
	check(fish.size() == 2 && fish[0].command == "echo hello\nworld" && fish[0].timestamp == 1700000020,
		  "fish cmd escape");
	check(fish[1].command == "ls\\dir" && fish[1].timestamp == 1700000021, "fish backslash escape");

	check(nc::normalize_shell_list(" ZSH, bash,zsh ") == "bash,zsh", "normalize shell list");
	check(nc::normalize_shell_list("auto") == "bash,zsh,fish", "normalize auto shells");
	check(nc::normalize_shell_list("bogus") == "bash,zsh,fish", "normalize invalid falls back to all");
	check(nc::command_fingerprint("ls -la") == nc::command_fingerprint("ls -la") &&
			  nc::command_fingerprint("ls -la") != nc::command_fingerprint("ls -l"),
		  "command fingerprint stable and distinct");

	// 发现历史文件：遵循 HOME、~/.zshrc HISTFILE、XDG_DATA_HOME 与 shell 过滤
	const char* old_home = std::getenv("HOME");
	std::string saved_home = old_home ? old_home : "";
	std::string base = "build/test/shell_history";
	clean_dir(base);
	nc::make_dirs(base + "/home");
	nc::write_file_atomic(base + "/home/.zshrc", "HISTFILE=~/custom_zsh_hist\n");
	::setenv("HOME", (base + "/home").c_str(), 1);
	::unsetenv("HISTFILE");
	::unsetenv("XDG_DATA_HOME");
	std::vector<nc::ShellHistorySource> all = nc::discover_shell_history("auto");
	check(all.size() == 3 && all[0].shell == "bash" && all[0].path == base + "/home/.bash_history",
		  "discover bash history path");
	check(all[1].shell == "zsh" && all[1].path == base + "/home/custom_zsh_hist",
		  "discover zsh history respects HISTFILE in .zshrc");
	check(all[2].shell == "fish" && all[2].path == base + "/home/.local/share/fish/fish_history",
		  "discover fish history path");
	std::vector<nc::ShellHistorySource> only_zsh = nc::discover_shell_history("zsh");
	check(only_zsh.size() == 1 && only_zsh[0].shell == "zsh", "discover shell filter");
	if (saved_home.empty()) ::unsetenv("HOME");
	else ::setenv("HOME", saved_home.c_str(), 1);
	clean_dir(base);
}

void test_history_sync(const std::string& dir) {
	clean_dir(dir);
	nc::make_dirs(dir + "/home");
	MockServer server;
	nc::Config cfg;
	cfg.system_config_path = dir + "/system.conf";
	cfg.user_config_path = dir + "/user.json";
	cfg.backend = "internal";
	cfg.server = server.url();
	cfg.token = "mock-token-1234567890";
	cfg.history_sync_enabled = false;
	cfg.history_sync_shells = "bash";

	const char* old_home = std::getenv("HOME");
	std::string saved_home = old_home ? old_home : "";
	::setenv("HOME", (dir + "/home").c_str(), 1);
	::unsetenv("HISTFILE");
	::unsetenv("XDG_DATA_HOME");

	std::string hist_path = dir + "/home/.bash_history";
	check(nc::write_file_atomic(hist_path, "old command 1\nold command 2\n"), "write fake bash history");
	nc::ApiClient api(cfg.server_url(), cfg.token);
	nc::HistorySync hs(cfg, api);
	std::string status;

	// 默认关闭：不读取也不上传
	check(hs.tick(&status) && server.push_count() == 0, "history sync disabled uploads nothing");

	// 首次开启建立基线：已有历史不上传
	cfg.history_sync_enabled = true;
	check(hs.tick(&status) && server.push_count() == 0, "history baseline does not upload existing commands");
	check(hs.tick(&status) && server.push_count() == 0, "history baseline idempotent");

	// 追加新命令后自动上传，并推进 last_seen_id 防止剪贴板回环
	{
		std::ofstream out(hist_path, std::ios::app);
		out << "echo new one\necho new two\n";
	}
	check(hs.tick(&status) && server.push_count() == 2, "new history commands uploaded");
	check(cfg.last_seen_id == 2, "history upload advances last_seen_id");
	check(status.find("2") != std::string::npos, "history status mentions uploaded count");
	check(hs.tick(&status) && server.push_count() == 2, "next tick uploads nothing new");

	// 重复命令按指纹去重，新命令照常上传
	{
		std::ofstream out(hist_path, std::ios::app);
		out << "echo new two\necho new three\n";
	}
	check(hs.tick(&status) && server.push_count() == 3, "duplicate command skipped, new command uploaded");

	// 文件被截断/轮转后从头读取新内容
	check(nc::write_file_atomic(hist_path, "after rotate\n"), "rotate bash history");
	check(hs.tick(&status) && server.push_count() == 4, "truncated history file read from start");

	// shell 钩子暂存命令
	check(nc::HistorySync::append_hook_command(cfg, "hook cmd alpha"), "append hook command");
	check(nc::HistorySync::append_hook_command(cfg, "net-clipboard-cli hook -- self"), "hook ignores self command");
	check(hs.tick(&status) && server.push_count() == 5, "hook spool command uploaded");
	std::string spool_text;
	check(!nc::read_file(nc::HistorySync::default_spool_path(cfg), spool_text) || spool_text.empty(),
		  "hook spool cleared after consumption");

	// 手动导入最近 N 条
	{
		std::ofstream out(hist_path, std::ios::app);
		out << "imp1\nimp2\nimp3\n";
	}
	nc::HistorySync hs2(cfg, api);
	std::string err;
	int imported = hs2.import_recent(2, &err);
	check(imported == 2 && server.push_count() == 7, "history-import uploads last N commands");
	check(hs2.tick(&status) && server.push_count() == 7, "import advances offsets so tick skips them");

	// 关闭期间不读取；重新开启重新建立基线，不补传关闭期间积累的命令
	cfg.history_sync_enabled = false;
	check(hs.tick(&status), "disabled tick resets baseline");
	{
		std::ofstream out(hist_path, std::ios::app);
		out << "while disabled\n";
	}
	cfg.history_sync_enabled = true;
	check(hs.tick(&status) && server.push_count() == 7, "re-enable baseline skips commands from disabled period");
	{
		std::ofstream out(hist_path, std::ios::app);
		out << "after re-enable\n";
	}
	check(hs.tick(&status) && server.push_count() == 8, "commands after re-enable uploaded");

	// 未登录不上传
	cfg.token.clear();
	api.set_token("");
	{
		std::ofstream out(hist_path, std::ios::app);
		out << "while logged out\n";
	}
	check(hs.tick(&status) && server.push_count() == 8, "history sync waits for login");
	check(status.find("等待登录") != std::string::npos, "history status waits for login");

	if (saved_home.empty()) ::unsetenv("HOME");
	else ::setenv("HOME", saved_home.c_str(), 1);
	clean_dir(dir);
}
#endif

}  // namespace

int main(int argc, char** argv) {
	std::string base = argc > 1 ? argv[1] : "build/test";
	nc::make_dirs(base);
	test_crypto();
	test_json();
	test_http();
	test_util();
	test_config(base + "/config");
	test_clipboard(base + "/clipboard");
#ifndef _WIN32
	test_client_flow(base + "/client");
	test_panel(base + "/panel");
	test_shell_history();
	test_history_sync(base + "/history_sync");
#endif
	clean_dir(base);
	std::printf("单元测试: %d 项，失败 %d 项\n", g_checks, g_failures);
	return g_failures == 0 ? 0 : 1;
}
