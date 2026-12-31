#include "api.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <ctime>

#include "../core/crypto.h"
#include "../core/util.h"

namespace nc {
namespace {

std::string to_lower(std::string s) {
	for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
	return s;
}

std::string trim(const std::string& s) {
	std::size_t a = 0, b = s.size();
	while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
	while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
	return s.substr(a, b - a);
}

std::string extract_token(const HttpRequest& req) {
	std::string auth = trim(req.header("authorization"));
	if (auth.size() > 7 && to_lower(auth.substr(0, 7)) == "bearer ") {
		return trim(auth.substr(7));
	}
	return req.cookie("nc_session");
}

int parse_positive_int(const std::string& s, int fallback, int max_value = 1000000) {
	if (s.empty()) return fallback;
	try {
		int v = std::stoi(s);
		return (v > 0 && v <= max_value) ? v : -1;
	} catch (...) {
		return -1;
	}
}

std::string mime_type(const std::string& path) {
	std::size_t dot = path.rfind('.');
	if (dot == std::string::npos) return "application/octet-stream";
	std::string ext = to_lower(path.substr(dot));
	if (ext == ".html") return "text/html; charset=utf-8";
	if (ext == ".css") return "text/css; charset=utf-8";
	if (ext == ".js") return "application/javascript; charset=utf-8";
	if (ext == ".json") return "application/json; charset=utf-8";
	if (ext == ".svg") return "image/svg+xml";
	if (ext == ".png") return "image/png";
	if (ext == ".jpg" || ext == ".jpeg") return "image/jpeg";
	if (ext == ".ico") return "image/x-icon";
	return "application/octet-stream";
}

bool safe_asset_name(const std::string& name) {
	if (name.empty() || name.size() > 120 || name.find("..") != std::string::npos) return false;
	for (unsigned char c : name) {
		if (!std::isalnum(c) && c != '_' && c != '-' && c != '.') return false;
	}
	return true;
}

}  // namespace

ApiHandler::ApiHandler(Store& store, LocalClipboard& clipboard, const Config& config)
	: store_(store), clipboard_(clipboard), config_(config) {}

HttpResponse ApiHandler::error(int status, const std::string& message) {
	Json j = Json::object();
	j.set("error", Json::string(message));
	return HttpResponse::json(status, j);
}

bool ApiHandler::parse_json_body(const HttpRequest& req, Json& out) {
	if (req.body.empty()) return false;
	std::string err;
	return Json::parse(req.body, out, &err);
}

Json ApiHandler::public_user(const User& u) {
	Json j = Json::object();
	j.set("id", Json::integer(u.id));
	j.set("username", Json::string(u.username));
	j.set("created_at", Json::integer(u.created_at));
	j.set("is_admin", Json::boolean(u.is_admin));
	return j;
}

Json ApiHandler::public_clip(const ClipItem& c) {
	Json j = Json::object();
	j.set("id", Json::integer(c.id));
	j.set("content", Json::string(c.content));
	j.set("content_type", Json::string(c.content_type));
	j.set("source", Json::string(c.source));
	j.set("device", Json::string(c.device));
	j.set("created_at", Json::string(iso8601(c.created_at)));
	return j;
}

std::string ApiHandler::cookie_header(const std::string& token, int max_age,
									  const HttpRequest& req) const {
	std::string secure;
	std::string proto = to_lower(req.header("x-forwarded-proto"));
	if (proto == "https") secure = "; Secure";
	return "nc_session=" + token + "; Path=/; HttpOnly; SameSite=Lax" + secure +
		   "; Max-Age=" + std::to_string(max_age);
}

HttpResponse ApiHandler::handle(const HttpRequest& req) {
	if (req.path.rfind("/api/", 0) == 0) return handle_api(req, req.path);
	std::string token = extract_token(req);
	bool logged_in = !token.empty() && store_.find_session(token) != nullptr;
	return handle_page(req, req.path, logged_in);
}

HttpResponse ApiHandler::handle_api(const HttpRequest& req, const std::string& path) {
	const std::string method = req.method;
	bool initialized = store_.initialized();

	// 未初始化时仅放行健康检查、初始化状态与初始化提交
	if (!initialized) {
		if (method == "GET" && (path == "/api/health" || path == "/api/init/status")) {
			// fall through
		} else if (method == "POST" && path == "/api/init") {
			// fall through
		} else if (method == "GET" && path == "/api/config") {
			// fall through
		} else {
			Json j = Json::object();
			j.set("error", Json::string("系统尚未初始化，请先在网页端完成管理员初始化"));
			j.set("code", Json::string("NOT_INITIALIZED"));
			j.set("initialized", Json::boolean(false));
			return HttpResponse::json(403, j);
		}
	}

	if (method == "GET" && path == "/api/health") {
		Json j = Json::object();
		j.set("ok", Json::boolean(true));
		j.set("service", Json::string("net-clipboard-linux"));
		j.set("initialized", Json::boolean(initialized));
		j.set("backend", Json::string(clipboard_.backend_name()));
		j.set("time", Json::string(iso8601(now_seconds())));
		return HttpResponse::json(200, j);
	}

	if (method == "GET" && path == "/api/init/status") {
		Json j = Json::object();
		j.set("initialized", Json::boolean(initialized));
		return HttpResponse::json(200, j);
	}

	if (method == "GET" && path == "/api/config") {
		Json j = Json::object();
		j.set("max_content_length", Json::integer(config_.max_content_length));
		j.set("poll_interval", Json::integer(config_.poll_interval));
		j.set("backend", Json::string(clipboard_.backend_name()));
		j.set("available_backends", Json::string(clipboard_.available_backends()));
		j.set("device_name", Json::string(config_.device_name));
		j.set("initialized", Json::boolean(initialized));
		return HttpResponse::json(200, j);
	}

	if (method == "POST" && path == "/api/init") {
		if (initialized) return error(409, "系统已初始化，无法重复执行");
		Json body;
		if (!parse_json_body(req, body)) return error(400, "请求格式错误");
		std::string username = body.get("username") ? body.get("username")->as_string() : "";
		std::string password = body.get("password") ? body.get("password")->as_string() : "";
		std::string init_key = body.get("initKey") ? body.get("initKey")->as_string() : "";
		if (!valid_username(username)) return error(400, "用户名需为 3-32 位字母、数字、下划线或短横线");
		if (!valid_password(password)) return error(400, "密码长度需在 8-128 位之间");
		if (init_key.empty()) return error(400, "请填写初始化密钥");
		if (!store_.verify_init_key(init_key)) return error(403, "初始化密钥不正确");
		std::string err;
		if (!store_.create_admin(username, password, &err)) return error(409, err);
		auto user = store_.authenticate(username, password);
		if (!user) return error(500, "创建管理员失败");
		std::string client = to_lower(req.header("x-client"));
		std::string device = body.get("device") ? body.get("device")->as_string() : "";
		if (device.empty()) device = config_.device_name.empty() ? "本机 Linux 服务" : config_.device_name;
		std::string token = store_.create_session(user->id, client, device, req.header("user-agent"));
		Json out = Json::object();
		out.set("user", public_user(*user));
		if (req.wants_token()) out.set("token", Json::string(token));
		HttpResponse resp = HttpResponse::json(201, out);
		resp.set_header("Set-Cookie", cookie_header(token, int(Store::SESSION_TTL), req));
		return resp;
	}

	if (method == "POST" && path == "/api/login") {
		Json body;
		if (!parse_json_body(req, body)) return error(400, "请求格式错误");
		std::string username = body.get("username") ? body.get("username")->as_string() : "";
		std::string password = body.get("password") ? body.get("password")->as_string() : "";
		auto user = store_.authenticate(username, password);
		if (!user) return error(401, "用户名或密码错误");
		std::string client = to_lower(req.header("x-client"));
		std::string device = body.get("device") ? body.get("device")->as_string() : "";
		if (device.empty()) device = config_.device_name.empty() ? "本机 Linux 服务" : config_.device_name;
		std::string token = store_.create_session(user->id, client, device, req.header("user-agent"));
		Json out = Json::object();
		out.set("user", public_user(*user));
		if (req.wants_token()) out.set("token", Json::string(token));
		HttpResponse resp = HttpResponse::json(200, out);
		resp.set_header("Set-Cookie", cookie_header(token, int(Store::SESSION_TTL), req));
		return resp;
	}

	if (method == "POST" && path == "/api/logout") {
		store_.delete_session(extract_token(req));
		HttpResponse resp = HttpResponse::json(200, Json(Json::object().set("ok", Json::boolean(true))));
		resp.set_header("Set-Cookie", cookie_header("", 0, req));
		return resp;
	}

	std::string token = extract_token(req);
	auto session = token.empty() ? nullptr : store_.find_session(token);
	if (!session) return error(401, "请先登录");
	auto user = store_.find_user(session->user_id);
	if (!user) return error(401, "登录已失效");

	if (method == "POST" && path == "/api/heartbeat") {
		store_.touch_session(sha256_hex(token));
		Json out = Json::object();
		out.set("ok", Json::boolean(true));
		out.set("server_time", Json::integer(now_seconds()));
		HttpResponse resp = HttpResponse::json(200, out);
		if (req.cookie("nc_session") == token) {
			resp.set_header("Set-Cookie", cookie_header(token, int(Store::SESSION_TTL), req));
		}
		return resp;
	}

	if (method == "GET" && path == "/api/me") {
		return HttpResponse::json(200, Json(Json::object().set("user", public_user(*user))));
	}

	if (method == "POST" && path == "/api/me/password") {
		Json body;
		if (!parse_json_body(req, body)) return error(400, "请求格式错误");
		std::string old_pw = body.get("oldPassword") ? body.get("oldPassword")->as_string() : "";
		std::string new_pw = body.get("newPassword") ? body.get("newPassword")->as_string() : "";
		std::string err;
		if (!store_.change_password(user->id, old_pw, new_pw, &err)) return error(400, err);
		return HttpResponse::json(200, Json(Json::object().set("ok", Json::boolean(true))));
	}

	if (method == "GET" && path == "/api/clipboard") {
		int after = parse_positive_int(req.query_param("after"), 0);
		if (after < 0) return error(400, "查询参数 after 必须为正整数");
		if (req.query_param("live") == "1") {
			// 主动从本机系统剪切板读取一次，若有变化则记入历史
			std::string current;
			clipboard_.read(current);
			if (!current.empty() && !clipboard_.is_recent_write(current)) {
				ClipItem latest;
				if (!store_.latest_clip(latest) || latest.content != current) {
					store_.add_clip(current, "system", config_.device_name);
				}
			}
			clipboard_.clear_recent_write();
		}
		ClipItem item;
		bool has = store_.latest_clip(item);
		bool unchanged = after > 0 && has && item.id <= after;
		Json out = Json::object();
		out.set("item", has ? public_clip(item) : Json::null());
		out.set("unchanged", Json::boolean(unchanged));
		return HttpResponse::json(200, out);
	}

	if (method == "GET" && path == "/api/clipboard/item") {
		int id = parse_positive_int(req.query_param("id"), 0);
		if (id <= 0) return error(400, "查询参数 id 必须为正整数");
		ClipItem item;
		if (!store_.clip_by_id(id, item)) return error(404, "记录不存在");
		return HttpResponse::json(200, Json(Json::object().set("item", public_clip(item))));
	}

	if (method == "GET" && path == "/api/clipboard/history") {
		int limit = parse_positive_int(req.query_param("limit"), 20, 100);
		if (limit < 0) return error(400, "查询参数 limit 必须为 1-100 的整数");
		int before = parse_positive_int(req.query_param("before"), 0);
		if (before < 0) return error(400, "查询参数 before 必须为正整数");
		std::string query = req.query_param("q");
		if (query.size() > 100) return error(400, "查询参数 q 长度不能超过 100");
		auto result = store_.history(limit, before, query);
		Json arr = Json::array();
		for (const ClipItem& c : result.first) arr.push_back(public_clip(c));
		Json out = Json::object();
		out.set("items", arr);
		out.set("hasMore", Json::boolean(result.second));
		return HttpResponse::json(200, out);
	}

	if (method == "POST" && path == "/api/clipboard") {
		if (req.body.size() > std::size_t(config_.max_content_length) + 4096) {
			return error(413, "请求体超过上限");
		}
		Json body;
		if (!parse_json_body(req, body) || !body.is_object()) return error(400, "请求体必须是 JSON 对象");
		const Json* content_field = body.get("content");
		if (!content_field || !content_field->is_string() || content_field->as_string().empty()) {
			return error(400, "字段 content 必填且必须是非空字符串");
		}
		std::string content = sanitize_utf8(content_field->as_string());
		if (static_cast<int>(content.size()) > config_.max_content_length) {
			return error(400, "字段 content 超过 " + std::to_string(config_.max_content_length) + " 字节上限");
		}
		std::string source = body.get("source") ? body.get("source")->as_string() : "web";
		if (source.size() > 50) source.resize(50);
		bool ok = clipboard_.write(content);
		bool duplicate = false;
		ClipItem item = store_.add_clip(content, source, config_.device_name, &duplicate);
		Json out = Json::object();
		out.set("item", public_clip(item));
		out.set("duplicate", Json::boolean(duplicate));
		if (!ok) out.set("warning", Json::string("系统剪贴板不可用，已写入内置缓冲区"));
		return HttpResponse::json(duplicate ? 200 : 201, out);
	}

	if (method == "DELETE" && path == "/api/clipboard") {
		int id = parse_positive_int(req.query_param("id"), 0);
		if (id < 0) return error(400, "查询参数 id 必须为正整数");
		int64_t deleted = id > 0 ? store_.delete_clip(id) : store_.clear_clips();
		return HttpResponse::json(200, Json(Json::object().set("deleted", Json::integer(deleted))));
	}

	if (method == "GET" && path == "/api/clipboard/devices") {
		auto sessions = store_.list_sessions(user->id);
		Json arr = Json::array();
		for (const Session& s : sessions) {
			Json d = Json::object();
			d.set("id", Json::string(s.token_hash.substr(0, 16)));
			d.set("client", Json::string(s.client));
			d.set("device", Json::string(s.device));
			d.set("last_active_at", Json::integer(std::max(s.last_active_at, s.created_at)));
			d.set("current", Json::boolean(sha256_hex(token).compare(0, 16, s.token_hash.substr(0, 16)) == 0));
			arr.push_back(d);
		}
		Json out = Json::object();
		out.set("devices", arr);
		out.set("current_session_id", Json::string(sha256_hex(token).substr(0, 16)));
		return HttpResponse::json(200, out);
	}

	if (path.rfind("/api/admin/", 0) == 0 && !user->is_admin) {
		return error(403, "需要管理员权限");
	}

	if (method == "GET" && path == "/api/admin/users") {
		Json arr = Json::array();
		for (const User& u : store_.list_users()) arr.push_back(public_user(u));
		return HttpResponse::json(200, Json(Json::object().set("users", arr)));
	}

	if (method == "POST" && path == "/api/admin/users") {
		Json body;
		if (!parse_json_body(req, body)) return error(400, "请求格式错误");
		std::string username = body.get("username") ? body.get("username")->as_string() : "";
		std::string password = body.get("password") ? body.get("password")->as_string() : "";
		bool admin = body.get("isAdmin") ? body.get("isAdmin")->as_bool() : false;
		std::string err;
		if (!store_.add_user(username, password, admin, &err)) return error(400, err);
		auto created = store_.authenticate(username, password);
		return HttpResponse::json(201, Json(Json::object().set("user", public_user(*created))));
	}

	if (method == "DELETE" && path == "/api/admin/users") {
		std::string username = req.query_param("username");
		if (username.empty()) return error(400, "查询参数 username 必填");
		if (username == user->username) return error(400, "不能删除当前登录的账号");
		std::string err;
		if (!store_.delete_user(username, &err)) return error(404, err);
		return HttpResponse::json(200, Json(Json::object().set("ok", Json::boolean(true))));
	}

	return error(404, "接口不存在");
}

HttpResponse ApiHandler::handle_page(const HttpRequest& req, const std::string& path,
									 bool logged_in) {
	const std::string method = req.method;
	if (method != "GET" && method != "HEAD") return error(405, "不支持的请求方法");
	bool head = method == "HEAD";
	bool initialized = store_.initialized();

	// 友好路径映射到实际静态文件
	std::string asset;
	if (path == "/" || path == "/index.html") asset = "/html/index.html";
	else if (path == "/login" || path == "/login.html") asset = "/html/login.html";
	else if (path == "/init" || path == "/init.html") asset = "/html/init.html";
	else if (path == "/favicon.ico") return HttpResponse::text(204, "");
	else {
		// 静态白名单：/css/*.css、/js/*.js、/html/*.html、/img/*.(png|svg|jpg|webp)
		bool ok = false;
		if (path.rfind("/css/", 0) == 0 && path.size() > 5 && path.substr(path.size() - 4) == ".css") ok = true;
		else if (path.rfind("/js/", 0) == 0 && path.size() > 4 && path.substr(path.size() - 3) == ".js") ok = true;
		else if (path.rfind("/html/", 0) == 0 && path.size() > 6 && path.substr(path.size() - 5) == ".html") ok = true;
		else if (path.rfind("/img/", 0) == 0) {
			std::string ext = path.substr(path.size() >= 4 ? path.size() - 4 : 0);
			ok = ext == ".png" || ext == ".svg" || ext == ".jpg" || ext == ".webp";
		}
		if (!ok) return HttpResponse::text(404, "Not Found", "text/plain; charset=utf-8");
		std::string filename = path.substr(path.find('/', 1) + 1);
		if (!safe_asset_name(filename)) return HttpResponse::text(404, "Not Found");
		asset = path;
	}

	if (!initialized) {
		if (asset == "/html/index.html" || asset == "/html/login.html") {
			return HttpResponse::redirect("/init");
		}
		return serve_static(asset, head);
	}

	if (asset == "/html/init.html") {
		return HttpResponse::redirect(logged_in ? "/" : "/login");
	}
	if (asset == "/html/login.html") {
		if (logged_in) return HttpResponse::redirect("/");
		return serve_static(asset, head);
	}
	if (asset == "/html/index.html" && !logged_in) {
		return HttpResponse::redirect("/login?next=" + url_encode(path));
	}
	return serve_static(asset, head);
}

HttpResponse ApiHandler::serve_static(const std::string& asset_path, bool head) {
	std::string full = config_.web_dir + asset_path;
	std::string content;
	if (!read_file(full, content)) {
		return HttpResponse::text(404, "Not Found", "text/plain; charset=utf-8");
	}
	if (asset_path == "/html/init.html") {
		const std::string placeholder = "__DATA_DIR__";
		std::size_t pos = content.find(placeholder);
		if (pos != std::string::npos) {
			// 转义 HTML 特殊字符，避免配置路径破坏页面结构
			std::string safe_dir;
			for (char c : config_.data_dir) {
				if (c == '<') safe_dir.append("&lt;");
				else if (c == '>') safe_dir.append("&gt;");
				else if (c == '&') safe_dir.append("&amp;");
				else safe_dir.push_back(c);
			}
			while (pos != std::string::npos) {
				content.replace(pos, placeholder.size(), safe_dir);
				pos = content.find(placeholder, pos + safe_dir.size());
			}
		}
	}
	HttpResponse resp = HttpResponse::text(200, content, mime_type(asset_path));
	resp.set_header("Cache-Control", "no-cache");
	if (head) resp.body.clear();
	return resp;
}

}  // namespace nc
