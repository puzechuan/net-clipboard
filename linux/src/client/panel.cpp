#include "panel.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string>

#ifndef _WIN32
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

#include "../core/crypto.h"
#include "../core/shell_history.h"
#include "../core/util.h"

namespace nc {
namespace {

constexpr const char* kPanelVersion = "1.2.0";

std::string lower_copy(const std::string& s) {
	std::string out;
	out.reserve(s.size());
	for (unsigned char c : s) out.push_back(static_cast<char>(std::tolower(c)));
	return out;
}

HttpResponse error_json(int status, const std::string& message) {
	Json obj = Json::object();
	obj.set("error", Json::string(message));
	return HttpResponse::json(status, obj);
}

std::string json_string(const Json& obj, const char* key) {
	const Json* v = obj.get(key);
	return v && v->is_string() ? v->as_string() : "";
}

std::string normalize_server_url(const std::string& raw) {
	std::string url = trim(raw);
	while (!url.empty() && url.back() == '/') url.pop_back();
	if (url.empty()) return "";
	if (url.rfind("http://", 0) != 0 && url.rfind("https://", 0) != 0) return "";
	std::string rest = url.substr(url.find("://") + 3);
	if (rest.empty() || rest.find('/') == 0) return "";
	return url;
}

bool parse_json_body(const HttpRequest& req, Json& out, std::string* error) {
	if (trim(req.body).empty()) {
		out = Json::object();
		return true;
	}
	std::string err;
	if (!Json::parse(req.body, out, &err) || !out.is_object()) {
		if (error) *error = "请求体必须是 JSON 对象";
		return false;
	}
	return true;
}

Json config_to_json(const Config& cfg) {
	Json obj = Json::object();
	obj.set("server", Json::string(cfg.server_url()));
	obj.set("logged_in", Json::boolean(!cfg.token.empty()));
	obj.set("username", Json::string(cfg.username));
	obj.set("device", Json::string(cfg.effective_device()));
	obj.set("device_id", Json::string(cfg.device_id));
	obj.set("backend", Json::string(cfg.backend));
	obj.set("poll_interval", Json::integer(cfg.poll_interval));
	obj.set("auto_upload", Json::boolean(cfg.auto_upload));
	obj.set("auto_download", Json::boolean(cfg.auto_download));
	obj.set("max_content_length", Json::integer(cfg.max_content_length));
	obj.set("last_seen_id", Json::integer(cfg.last_seen_id));
	obj.set("panel_enabled", Json::boolean(cfg.panel_enabled));
	obj.set("panel_port", Json::integer(cfg.panel_port));
	obj.set("panel_bind", Json::string(cfg.panel_bind));
	obj.set("panel_token_set", Json::boolean(!cfg.panel_token.empty()));
	obj.set("history_sync_enabled", Json::boolean(cfg.history_sync_enabled));
	obj.set("history_sync_shells", Json::string(cfg.history_sync_shells));
	return obj;
}

bool is_loopback_host(const std::string& host) {
	return host == "127.0.0.1" || host == "localhost" || host == "[::1]";
}

// 只接受字面 IPv4 / IPv6 地址，拒绝域名，避免 DNS 重绑定网页借浏览器访问面板
bool is_ip_literal_host(const std::string& host) {
	if (host.empty()) return false;
	if (host.front() == '[') {
		for (char c : host) {
			if (!std::isxdigit(static_cast<unsigned char>(c)) && c != '[' && c != ']' && c != ':') return false;
		}
		return true;
	}
	bool dot = false;
	for (char c : host) {
		if (c == '.') {
			dot = true;
			continue;
		}
		if (!std::isdigit(static_cast<unsigned char>(c))) return false;
	}
	return dot;
}

bool secure_equal(const std::string& a, const std::string& b) {
	if (a.size() != b.size()) return false;
	unsigned char diff = 0;
	for (std::size_t i = 0; i < a.size(); ++i) {
		diff |= static_cast<unsigned char>(a[i] ^ b[i]);
	}
	return diff == 0;
}

const char* mime_for(const std::string& file) {
	if (file == "index.html") return "text/html; charset=utf-8";
	if (file == "app.css") return "text/css; charset=utf-8";
	if (file == "app.js") return "application/javascript; charset=utf-8";
	return "application/octet-stream";
}

}  // namespace

PanelServer::PanelServer(Config& config, LocalClipboard& clipboard, ApiClient& api, SyncEngine& sync,
						 std::mutex& mutex, std::string web_root)
	: config_(config),
	  clipboard_(clipboard),
	  api_(api),
	  sync_(sync),
	  mu_(mutex),
	  web_root_(std::move(web_root)) {}

PanelServer::~PanelServer() { stop(); }

bool PanelServer::start(int port, std::string* error, const std::string& bind_addr) {
#ifdef _WIN32
	(void)port;
	(void)bind_addr;
	if (error) *error = "本地 Web 面板仅支持 Linux 平台";
	return false;
#else
	if (running_.load()) return true;
	if (port < 0 || port > 65535) port = 0;
	std::string bind = trim(bind_addr);
	if (bind.empty()) bind = "127.0.0.1";
	in_addr_t bind_ip = 0;
	if (bind == "localhost") bind = "127.0.0.1";
	if (::inet_pton(AF_INET, bind.c_str(), &bind_ip) != 1) {
		if (error) *error = "面板监听地址无效（仅支持 IPv4，如 127.0.0.1 或 0.0.0.0）: " + bind;
		return false;
	}
	int fd = ::socket(AF_INET, SOCK_STREAM, 0);
	if (fd < 0) {
		if (error) *error = "创建面板监听套接字失败";
		return false;
	}
	// 防止 fork/exec 的 curl 子进程继承面板监听套接字
	::fcntl(fd, F_SETFD, FD_CLOEXEC);
	int yes = 1;
	::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
	sockaddr_in addr{};
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = bind_ip;
	addr.sin_port = htons(static_cast<uint16_t>(port));
	if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
		::close(fd);
		if (error) *error = "无法绑定 " + bind + ":" + std::to_string(port) + "（端口可能被占用）";
		return false;
	}
	if (::listen(fd, 16) != 0) {
		::close(fd);
		if (error) *error = "监听面板端口失败";
		return false;
	}
	socklen_t len = sizeof(addr);
	if (::getsockname(fd, reinterpret_cast<sockaddr*>(&addr), &len) == 0) {
		port_ = ntohs(addr.sin_port);
	} else {
		port_ = port;
	}
	bind_addr_ = bind;
	exposed_ = bind != "127.0.0.1";
	listen_fd_ = fd;
	running_.store(true);
	thread_ = std::thread([this]() { serve_loop(); });
	return true;
#endif
}

void PanelServer::stop() {
#ifndef _WIN32
	if (!running_.exchange(false)) return;
	if (thread_.joinable()) thread_.join();
	if (listen_fd_ >= 0) {
		::close(listen_fd_);
		listen_fd_ = -1;
	}
#endif
}

#ifndef _WIN32
namespace {

std::size_t peek_content_length(const std::string& head) {
	std::string lower = lower_copy(head);
	std::size_t pos = lower.find("\r\ncontent-length:");
	if (pos == std::string::npos) return 0;
	pos += 17;
	std::size_t end = lower.find("\r\n", pos);
	std::string value = trim(head.substr(pos, end == std::string::npos ? std::string::npos : end - pos));
	char* tail = nullptr;
	long parsed = std::strtol(value.c_str(), &tail, 10);
	if (tail == value.c_str() || parsed < 0 || parsed > 4 * 1024 * 1024) return 0;
	return static_cast<std::size_t>(parsed);
}

bool send_all(int fd, const std::string& data) {
	std::size_t sent = 0;
	while (sent < data.size()) {
		ssize_t n = ::send(fd, data.data() + sent, data.size() - sent, MSG_NOSIGNAL);
		if (n < 0 && errno == EINTR) continue;
		if (n <= 0) return false;
		sent += static_cast<std::size_t>(n);
	}
	return true;
}

}  // namespace

void PanelServer::serve_loop() {
	while (running_.load()) {
		struct pollfd pfd{listen_fd_, POLLIN, 0};
		int ready = ::poll(&pfd, 1, 200);
		if (ready < 0) {
			if (errno == EINTR) continue;
			break;
		}
		if (ready == 0) continue;
		if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) break;
		if (!(pfd.revents & POLLIN)) continue;
		int cfd = ::accept(listen_fd_, nullptr, nullptr);
		if (cfd < 0) continue;
		::fcntl(cfd, F_SETFD, FD_CLOEXEC);
		handle_client(cfd);
		::close(cfd);
	}
}

void PanelServer::handle_client(int fd) {
	struct timeval tv{};
	tv.tv_sec = 5;
	::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

	std::string raw;
	char buf[4096];
	std::size_t header_end = std::string::npos;
	while (header_end == std::string::npos) {
		ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
		if (n <= 0) return;
		raw.append(buf, static_cast<std::size_t>(n));
		header_end = raw.find("\r\n\r\n");
		if (header_end == std::string::npos && raw.size() > 65536) return;
	}
	std::size_t content_length = peek_content_length(raw.substr(0, header_end));
	std::size_t total = header_end + 4 + content_length;
	while (raw.size() < total) {
		ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
		if (n <= 0) return;
		raw.append(buf, static_cast<std::size_t>(n));
	}
	HttpRequest req;
	std::string err;
	if (!parse_http_request(raw, req, &err)) {
		send_all(fd, error_json(400, err).serialize());
		return;
	}
	send_all(fd, handle(req).serialize());
}
#endif

// 回环监听只允许回环 Host；对外监听额外放行监听 IP 与字面 IP，仍拒绝域名（防 DNS 重绑定）
bool PanelServer::host_allowed(const HttpRequest& req) const {
	std::string host = lower_copy(trim(req.header("host")));
	if (host.empty()) return !exposed_;
	std::size_t colon = std::string::npos;
	if (host[0] == '[') {
		std::size_t close = host.find(']');
		if (close != std::string::npos) host = host.substr(0, close + 1);
	} else if ((colon = host.rfind(':')) != std::string::npos) {
		host = host.substr(0, colon);
	}
	if (is_loopback_host(host)) return true;
	if (!exposed_) return false;
	if (host == bind_addr_) return true;
	return is_ip_literal_host(host);
}

HttpResponse PanelServer::handle(const HttpRequest& req) {
	if (!host_allowed(req)) return error_json(403, "面板仅允许通过本机或已配置的监听地址访问");
	if (req.path.rfind("/api/", 0) == 0) {
		if (req.header("x-nc-panel") != "1") return error_json(403, "缺少面板请求标识");
		if (exposed_) {
			std::string expected;
			{
				std::lock_guard<std::mutex> lock(mu_);
				expected = config_.panel_token;
			}
			if (expected.empty()) {
				return error_json(503, "面板已对外开放但未设置访问令牌，请在服务端执行 "
									   "net-clipboard-cli config panel_token auto 后重启 net-clipboardd");
			}
			if (!secure_equal(req.header("x-nc-panel-token"), expected)) {
				Json obj = Json::object();
				obj.set("error", Json::string("需要面板访问令牌"));
				obj.set("code", Json::string("panel_token_required"));
				return HttpResponse::json(401, obj);
			}
		}
		return route_api(req);
	}
	if (req.method != "GET") return error_json(405, "仅支持 GET 请求");
	return route_static(req);
}

HttpResponse PanelServer::route_static(const HttpRequest& req) {
	std::string file;
	if (req.path == "/" || req.path == "/index.html") file = "index.html";
	else if (req.path == "/app.css") file = "app.css";
	else if (req.path == "/app.js") file = "app.js";
	else if (req.path == "/favicon.ico") return HttpResponse::empty(204);
	else return error_json(404, "页面不存在");

	std::string content;
	if (!read_file(web_root_ + "/" + file, content)) {
		return error_json(500, "面板资源缺失：" + web_root_ + "/" + file);
	}
	HttpResponse res = HttpResponse::text(200, content, mime_for(file));
	res.set_header("Cache-Control", "no-cache");
	return res;
}

HttpResponse PanelServer::route_api(const HttpRequest& req) {
	const std::string& m = req.method;
	const std::string& p = req.path;
	if (p == "/api/status" && m == "GET") return api_status(req);
	if (p == "/api/login" && m == "POST") return api_login(req);
	if (p == "/api/logout" && m == "POST") return api_logout();
	if (p == "/api/set-server" && m == "POST") return api_set_server(req);
	if (p == "/api/config" && m == "GET") return api_config_get();
	if (p == "/api/config" && m == "POST") return api_config_set(req);
	if (p == "/api/clipboard" && m == "GET") return api_clipboard_get();
	if (p == "/api/clipboard" && m == "POST") return api_clipboard_push(req);
	if (p == "/api/clipboard/local" && m == "POST") return api_clipboard_local(req);
	if (p == "/api/clipboard/sync" && m == "POST") return api_clipboard_sync();
	if (p == "/api/clipboard/pull" && m == "POST") return api_clipboard_pull();
	if (p == "/api/history" && m == "GET") return api_history_get(req);
	if (p == "/api/history" && m == "DELETE") return api_history_delete(req);
	if (p == "/api/devices" && m == "GET") return api_devices();
	return error_json(404, "接口不存在");
}

HttpResponse PanelServer::api_status(const HttpRequest& req) {
	Config snapshot;
	std::string content, backend, available;
	{
		std::lock_guard<std::mutex> lock(mu_);
		snapshot = config_;
		clipboard_.read(content);
		backend = clipboard_.backend_name();
		available = clipboard_.available_backends();
	}
	Json out = config_to_json(snapshot);
	out.set("version", Json::string(kPanelVersion));
	out.set("clipboard", Json::string(content));
	out.set("clipboard_backend", Json::string(backend));
	out.set("available_backends", Json::string(available));
	if (req.query_param("probe") == "1") {
		ApiClient probe(snapshot.server_url(), snapshot.token);
		ApiResult res = probe.get_config();
		out.set("server_ok", Json::boolean(res.ok()));
		out.set("server_error", Json::string(res.ok() ? "" : res.error));
	} else {
		out.set("server_ok", Json::null());
		out.set("server_error", Json::string(""));
	}
	return HttpResponse::json(200, out);
}

HttpResponse PanelServer::api_login(const HttpRequest& req) {
	Json body;
	std::string err;
	if (!parse_json_body(req, body, &err)) return error_json(400, err);
	std::string username = trim(json_string(body, "username"));
	std::string password = json_string(body, "password");
	if (username.empty()) return error_json(400, "请输入用户名");
	if (password.empty()) return error_json(400, "请输入密码");

	std::string server, device, device_id;
	{
		std::lock_guard<std::mutex> lock(mu_);
		server = config_.server_url();
		device = config_.effective_device();
		device_id = config_.device_id;
	}
	std::string server_input = trim(json_string(body, "server"));
	if (!server_input.empty()) {
		server = normalize_server_url(server_input);
		if (server.empty()) return error_json(400, "服务器地址需以 http:// 或 https:// 开头");
	}
	std::string device_input = trim(json_string(body, "device"));
	if (!device_input.empty()) device = device_input.substr(0, 80);

	// 网络请求不持锁，避免阻塞后台同步循环
	ApiClient temp(server);
	ApiResult res = temp.login(username, password, device, device_id);
	if (!res.ok()) {
		int status = res.status >= 400 && res.status < 500 ? res.status : 502;
		return error_json(status, res.error.empty() ? "登录失败" : res.error);
	}
	std::string token = json_string(res.data, "token");
	if (token.empty()) return error_json(502, "服务器未返回会话令牌，请确认服务器支持 Linux 客户端登录");

	std::lock_guard<std::mutex> lock(mu_);
	config_.server = server;
	config_.token = token;
	config_.username = username;
	config_.device = device;
	config_.last_seen_id = 0;
	api_.set_server(server);
	api_.set_token(token);
	sync_.reset_state();
	config_.save_user();

	Json out = Json::object();
	out.set("ok", Json::boolean(true));
	out.set("username", Json::string(username));
	out.set("device", Json::string(device));
	out.set("server", Json::string(server));
	out.set("config", config_to_json(config_));
	return HttpResponse::json(200, out);
}

HttpResponse PanelServer::api_logout() {
	std::string server, token;
	{
		std::lock_guard<std::mutex> lock(mu_);
		server = config_.server_url();
		token = config_.token;
	}
	if (!token.empty()) {
		ApiClient temp(server, token);
		temp.logout();
	}
	std::lock_guard<std::mutex> lock(mu_);
	config_.token.clear();
	config_.username.clear();
	config_.last_seen_id = 0;
	api_.set_token("");
	sync_.reset_state();
	config_.save_user();
	Json out = Json::object();
	out.set("ok", Json::boolean(true));
	out.set("config", config_to_json(config_));
	return HttpResponse::json(200, out);
}

HttpResponse PanelServer::api_set_server(const HttpRequest& req) {
	Json body;
	std::string err;
	if (!parse_json_body(req, body, &err)) return error_json(400, err);
	std::string server = normalize_server_url(json_string(body, "server"));
	if (server.empty()) return error_json(400, "服务器地址需以 http:// 或 https:// 开头");

	std::lock_guard<std::mutex> lock(mu_);
	if (server != config_.server_url()) {
		config_.server = server;
		config_.token.clear();
		config_.username.clear();
		config_.last_seen_id = 0;
		api_.set_server(server);
		api_.set_token("");
		sync_.reset_state();
		config_.save_user();
	}
	Json out = Json::object();
	out.set("ok", Json::boolean(true));
	out.set("config", config_to_json(config_));
	return HttpResponse::json(200, out);
}

HttpResponse PanelServer::api_config_get() {
	std::lock_guard<std::mutex> lock(mu_);
	return HttpResponse::json(200, config_to_json(config_));
}

HttpResponse PanelServer::api_config_set(const HttpRequest& req) {
	Json body;
	std::string err;
	if (!parse_json_body(req, body, &err)) return error_json(400, err);

	std::lock_guard<std::mutex> lock(mu_);
	if (const Json* v = body.get("device"); v && v->is_string()) {
		config_.device = trim(v->as_string()).substr(0, 80);
	}
	if (const Json* v = body.get("poll_interval"); v && v->is_number()) {
		config_.poll_interval = std::max(1, std::min(300, static_cast<int>(v->as_int())));
	}
	if (const Json* v = body.get("max_content_length"); v && v->is_number()) {
		config_.max_content_length =
			std::max(1, std::min(1000000, static_cast<int>(v->as_int())));
	}
	if (const Json* v = body.get("auto_upload"); v && v->is_bool()) {
		config_.auto_upload = v->as_bool();
	}
	if (const Json* v = body.get("auto_download"); v && v->is_bool()) {
		config_.auto_download = v->as_bool();
	}
	if (const Json* v = body.get("backend"); v && v->is_string()) {
		std::string backend = trim(v->as_string());
		if (backend != "auto" && backend != "wayland" && backend != "x11" && backend != "internal") {
			return error_json(400, "剪贴板后端必须是 auto / wayland / x11 / internal");
		}
		config_.backend = backend;
	}
	if (const Json* v = body.get("history_sync_enabled"); v && v->is_bool()) {
		config_.history_sync_enabled = v->as_bool();
	}
	if (const Json* v = body.get("history_sync_shells"); v && v->is_string()) {
		config_.history_sync_shells = normalize_shell_list(v->as_string());
	}
	if (const Json* v = body.get("regenerate_device_id"); v && v->is_bool() && v->as_bool()) {
		config_.device_id = uuid_v4();
	}
	if (!config_.save_user()) return error_json(500, "保存配置失败");

	Json out = Json::object();
	out.set("ok", Json::boolean(true));
	out.set("config", config_to_json(config_));
	return HttpResponse::json(200, out);
}

HttpResponse PanelServer::api_clipboard_get() {
	std::lock_guard<std::mutex> lock(mu_);
	std::string content;
	clipboard_.read(content);
	Json out = Json::object();
	out.set("content", Json::string(content));
	out.set("backend", Json::string(clipboard_.backend_name()));
	return HttpResponse::json(200, out);
}

HttpResponse PanelServer::api_clipboard_push(const HttpRequest& req) {
	Json body;
	std::string err;
	if (!parse_json_body(req, body, &err)) return error_json(400, err);
	std::string content = json_string(body, "content");
	if (content.empty()) return error_json(400, "内容不能为空");

	std::lock_guard<std::mutex> lock(mu_);
	if (config_.token.empty()) return error_json(401, "尚未登录，请先登录后再同步");
	if (content.size() > static_cast<std::size_t>(config_.max_content_length)) {
		return error_json(400, "内容超过上限（" + std::to_string(config_.max_content_length) + " 字节）");
	}
	if (!clipboard_.write(content)) return error_json(500, "写入本机剪贴板失败");
	sync_.mark_remote_write(content);
	ApiResult res = api_.push(content, config_.effective_device(), config_.device_id, uuid_v4());
	if (!res.ok()) {
		return error_json(502, "已写入本机剪贴板，但同步失败：" + res.error);
	}
	const Json* item = res.data.get("item");
	if (item && item->is_object()) {
		const Json* id = item->get("id");
		if (id && id->is_number() && id->as_int() > config_.last_seen_id) {
			config_.last_seen_id = id->as_int();
			config_.save_user();
		}
	}
	Json out = Json::object();
	out.set("ok", Json::boolean(true));
	if (item) out.set("item", *item);
	const Json* dup = res.data.get("duplicate");
	out.set("duplicate", Json::boolean(dup && dup->as_bool()));
	return HttpResponse::json(200, out);
}

HttpResponse PanelServer::api_clipboard_local(const HttpRequest& req) {
	Json body;
	std::string err;
	if (!parse_json_body(req, body, &err)) return error_json(400, err);
	std::string content = json_string(body, "content");
	if (content.empty()) return error_json(400, "内容不能为空");

	std::lock_guard<std::mutex> lock(mu_);
	if (content.size() > static_cast<std::size_t>(config_.max_content_length)) {
		return error_json(400, "内容超过上限（" + std::to_string(config_.max_content_length) + " 字节）");
	}
	if (!clipboard_.write(content)) return error_json(500, "写入本机剪贴板失败");
	// 标记为远程写回，避免后台同步把这条本机复制再次上传
	sync_.mark_remote_write(content);
	Json out = Json::object();
	out.set("ok", Json::boolean(true));
	return HttpResponse::json(200, out);
}

HttpResponse PanelServer::api_clipboard_sync() {
	std::lock_guard<std::mutex> lock(mu_);
	if (config_.token.empty()) return error_json(401, "尚未登录，请先登录");
	std::string status;
	bool ok = sync_.tick(&status);
	Json out = Json::object();
	out.set("ok", Json::boolean(ok));
	out.set("status", Json::string(status.empty() ? "同步完成" : status));
	return HttpResponse::json(200, out);
}

HttpResponse PanelServer::api_clipboard_pull() {
	std::lock_guard<std::mutex> lock(mu_);
	if (config_.token.empty()) return error_json(401, "尚未登录，请先登录");
	ApiResult res = api_.history(1, 0);
	if (!res.ok()) {
		int status = res.status >= 400 && res.status < 500 ? res.status : 502;
		return error_json(status, res.error.empty() ? "获取云端最新记录失败" : res.error);
	}
	const Json* items = res.data.get("items");
	if (!items || !items->is_array() || items->as_array().empty()) {
		Json out = Json::object();
		out.set("ok", Json::boolean(true));
		out.set("item", Json::null());
		return HttpResponse::json(200, out);
	}
	Json item = items->as_array().front();
	std::string content = json_string(item, "content");
	if (content.empty()) return error_json(404, "云端记录内容为空");
	if (!clipboard_.write(content)) return error_json(500, "写入本机剪贴板失败");
	sync_.mark_remote_write(content);
	const Json* id = item.get("id");
	if (id && id->is_number() && id->as_int() > config_.last_seen_id) {
		config_.last_seen_id = id->as_int();
		config_.save_user();
	}
	Json out = Json::object();
	out.set("ok", Json::boolean(true));
	out.set("item", item);
	return HttpResponse::json(200, out);
}

HttpResponse PanelServer::api_history_get(const HttpRequest& req) {
	std::string server, token;
	{
		std::lock_guard<std::mutex> lock(mu_);
		server = config_.server_url();
		token = config_.token;
	}
	if (token.empty()) return error_json(401, "尚未登录，请先登录");

	int limit = std::atoi(req.query_param("limit").c_str());
	if (limit <= 0) limit = 20;
	if (limit > 100) limit = 100;
	int64_t before = std::atoll(req.query_param("before").c_str());
	ApiClient temp(server, token);
	ApiResult res = temp.history(limit, before, req.query_param("q"), req.query_param("device"),
								 req.query_param("deviceId"));
	if (!res.ok()) {
		int status = res.status >= 400 && res.status < 500 ? res.status : 502;
		return error_json(status, res.error.empty() ? "获取历史记录失败" : res.error);
	}
	if (!res.data.is_object()) return HttpResponse::json(200, Json::object());
	return HttpResponse::json(200, res.data);
}

HttpResponse PanelServer::api_history_delete(const HttpRequest& req) {
	std::string server, token;
	{
		std::lock_guard<std::mutex> lock(mu_);
		server = config_.server_url();
		token = config_.token;
	}
	if (token.empty()) return error_json(401, "尚未登录，请先登录");

	int64_t id = std::atoll(req.query_param("id").c_str());
	std::string device = req.query_param("device");
	ApiClient temp(server, token);
	ApiResult res = id > 0 ? temp.delete_clips(id) : temp.delete_clips(0, device);
	if (!res.ok()) {
		int status = res.status >= 400 && res.status < 500 ? res.status : 502;
		return error_json(status, res.error.empty() ? "删除失败" : res.error);
	}
	Json out = Json::object();
	out.set("ok", Json::boolean(true));
	const Json* deleted = res.data.get("deleted");
	out.set("deleted", Json::integer(deleted && deleted->is_number() ? deleted->as_int() : 0));
	return HttpResponse::json(200, out);
}

HttpResponse PanelServer::api_devices() {
	std::string server, token;
	{
		std::lock_guard<std::mutex> lock(mu_);
		server = config_.server_url();
		token = config_.token;
	}
	if (token.empty()) return error_json(401, "尚未登录，请先登录");
	ApiClient temp(server, token);
	ApiResult res = temp.devices();
	if (!res.ok()) {
		int status = res.status >= 400 && res.status < 500 ? res.status : 502;
		return error_json(status, res.error.empty() ? "获取设备列表失败" : res.error);
	}
	if (!res.data.is_object()) return HttpResponse::json(200, Json::object());
	return HttpResponse::json(200, res.data);
}

}  // namespace nc
