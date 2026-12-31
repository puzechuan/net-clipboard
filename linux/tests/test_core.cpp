// 核心模块与 API 的独立单元测试（不依赖 Linux 系统调用，可在任意平台编译运行）
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#ifdef _WIN32
#include <direct.h>
#else
#include <unistd.h>
#endif

#include "../src/core/config.h"
#include "../src/core/crypto.h"
#include "../src/core/http.h"
#include "../src/core/json.h"
#include "../src/core/store.h"
#include "../src/core/util.h"
#include "../src/server/api.h"
#include "../src/server/clipboard.h"

using namespace nc;

namespace {

int g_checks = 0;
int g_failures = 0;

void check(bool ok, const std::string& label) {
	++g_checks;
	if (!ok) {
		++g_failures;
		std::fprintf(stderr, "FAIL: %s\n", label.c_str());
	}
}

std::string raw_request(const std::string& method, const std::string& path,
						const std::string& body = "", const std::string& headers = "") {
	std::string raw = method + " " + path + " HTTP/1.1\r\nHost: 127.0.0.1\r\n";
	if (!body.empty()) raw += "Content-Length: " + std::to_string(body.size()) + "\r\n";
	raw += headers;
	raw += "\r\n";
	raw += body;
	return raw;
}

HttpRequest make_request(const std::string& method, const std::string& path,
						 const std::string& body = "", const std::string& headers = "") {
	HttpRequest req;
	std::string err;
	if (!parse_http_request(raw_request(method, path, body, headers), req, &err)) {
		std::fprintf(stderr, "test request parse failed: %s\n", err.c_str());
		std::abort();
	}
	return req;
}

Json body_json(const HttpResponse& resp) {
	Json j;
	Json::parse(resp.body, j);
	return j;
}

void clean_test_dir(const std::string& dir) {
	const char* files[] = {"users.json", "sessions.json", "clipboard.json", "state.json", "init.key"};
	for (const char* f : files) std::remove((dir + "/" + f).c_str());
#ifdef _WIN32
	_rmdir(dir.c_str());
#else
	::rmdir(dir.c_str());
#endif
}

void test_crypto() {
	check(sha256_hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
		 "SHA-256 'abc'");
	check(sha256_hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
		 "SHA-256 empty");
	std::string key(20, '\x0b');
	check(base64url_encode(hmac_sha256(key, "Hi There")) ==
			  "sDRMYdjbOFNcqK_OrwvxK4gdwgDJgz2nJuk3bC4yz_c",
		 "HMAC-SHA256 RFC4231 vector");
	check(pbkdf2_hmac_sha256("password", "salt", 1, 32) ==
			  std::string("\x12\x0f\xb6\xcf\xfc\xf8\xb3\x2c\x43\xe7\x22\x52\x56\xc4\xf8\x37"
						  "\xa8\x65\x48\xc9\x2c\xcc\x35\x48\x08\x05\x98\x7c\xb7\x0b\xe1\x7b", 32),
		 "PBKDF2 RFC6070 vector");
	std::string hash = hash_password("correct-horse-battery", 1000);
	check(hash.rfind("pbkdf2$1000$", 0) == 0, "password hash format");
	check(verify_password("correct-horse-battery", hash), "verify correct password");
	check(!verify_password("wrong-password", hash), "reject wrong password");
	std::string raw = random_bytes(32);
	check(raw.size() == 32, "random bytes length");
	std::string token = random_token(24);
	check(base64url_decode(token).size() == 24, "base64url roundtrip");
	check(constant_time_equal("abc", "abc") && !constant_time_equal("abc", "abd"),
		 "constant time equal");
}

void test_json() {
	Json j;
	std::string err;
	check(Json::parse(R"({"a":1,"b":"中文\uD83D\uDE00","c":[true,null,-2.5],"esc":"a\nb\t\"\\"})", j, &err),
		 "JSON parse: " + err);
	check(j.get("a")->as_int() == 1, "JSON integer");
	check(j.get("b")->as_string() == "中文😀", "JSON UTF-16 surrogate pair");
	check(j.get("c")->as_array().size() == 3, "JSON array");
	check(j.get("c")->as_array()[0].as_bool() && j.get("c")->as_array()[1].is_null(), "JSON bool/null");
	check(j.get("esc")->as_string() == "a\nb\t\"\\", "JSON escapes");
	std::string dump = j.dump();
	Json again;
	check(Json::parse(dump, again, &err), "JSON dump/parse roundtrip: " + err);
	check(again.get("b")->as_string() == "中文😀", "JSON roundtrip unicode");
	check(!Json::parse("{bad", again), "JSON reject malformed");
	check(sanitize_utf8(std::string("a\xff\xfe") + "b") == "a\xef\xbf\xbd\xef\xbf\xbd" "b",
		 "sanitize invalid UTF-8");
}

void test_http() {
	HttpRequest req;
	std::string err;
	check(parse_http_request(raw_request("POST", "/api/clipboard?limit=20&q=%E4%B8%AD%E6%96%87",
										 R"({"content":"hello\nworld"})",
										 "Cookie: nc_session=abc123; other=x\r\nAuthorization: Bearer tok456\r\nX-Client: cli\r\n"),
							 req, &err), "parse HTTP: " + err);
	check(req.method == "POST" && req.path == "/api/clipboard", "method/path");
	check(req.query_param("q") == "中文", "query param decode");
	check(req.body == R"({"content":"hello\nworld"})", "body content");
	check(req.cookie("nc_session") == "abc123" && req.header("x-client") == "cli", "headers/cookie");
	check(req.wants_token(), "wants_token");
	check(url_decode(url_encode("a b&c=中文")) == "a b&c=中文", "url encode/decode");
	HttpResponse resp = HttpResponse::json(201, Json(Json::object().set("ok", Json::boolean(true))));
	check(resp.serialize().find("HTTP/1.1 201 Created\r\n") == 0, "response serialization");
	check(parse_http_request("GET / HTTP/1.1\r\n\r\nextra", req, &err), "ignore extra body on GET");
}

void test_store(const std::string& dir) {
	clean_test_dir(dir);
	Store store;
	std::string err;
	check(store.open(dir, &err), "store open: " + err);
	check(!store.initialized(), "store initially uninitialized");
	check(!store.verify_init_key("wrong"), "reject empty/wrong init key");
	std::string init_key = "unit-test-init-key";
	store.set_init_key_sha256(sha256_hex(init_key));
	check(store.verify_init_key(init_key), "verify init key");
	check(store.create_admin("admin", "password123", &err), "create admin: " + err);
	check(store.initialized(), "store initialized");
	check(!store.create_admin("admin2", "password123", &err), "reject second init");
	check(store.add_user("alice", "password123", false, &err), "add user: " + err);
	check(!store.add_user("alice", "password123", false, &err), "reject duplicate user");
	check(store.authenticate("admin", "password123") != nullptr, "authenticate admin");
	check(store.authenticate("admin", "bad-password") == nullptr, "reject bad password");
	check(store.authenticate("alice", "password123")->is_admin == false, "non-admin role");

	std::string token = store.create_session(1, "cli", "test-host", "unit-test");
	check(token.size() >= 32, "create session token");
	check(store.find_session(token) != nullptr, "find valid session");
	check(store.find_session("invalid-token") == nullptr, "reject invalid session");
	check(store.touch_session(sha256_hex(token)), "touch session");
	check(store.list_sessions(1).size() == 1, "list sessions");

	bool duplicate = false;
	ClipItem c1 = store.add_clip("first content", "cli", "test-host", &duplicate);
	check(!duplicate && c1.id == 1, "add clip");
	ClipItem c1_dup = store.add_clip("first content", "cli", "test-host", &duplicate);
	check(duplicate && c1_dup.id == c1.id, "dedup consecutive content");
	ClipItem c2 = store.add_clip("second 中文 content", "web", "test-host", &duplicate);
	check(!duplicate && c2.id == 2, "add second clip");
	ClipItem out;
	check(store.latest_clip(out) && out.id == c2.id, "latest clip");
	check(store.clip_by_id(c1.id, out) && out.content == "first content", "clip by id");
	auto page = store.history(1, 0, "");
	check(page.first.size() == 1 && page.first[0].id == c2.id && page.second, "history limit/hasMore");
	auto found = store.history(10, 0, "中文");
	check(found.first.size() == 1 && found.first[0].id == c2.id, "history search");
	check(store.delete_clip(c2.id) == 1, "delete clip");
	check(store.clear_clips() == 1, "clear clips");

	// 重新打开验证持久化
	Store reopened;
	check(reopened.open(dir, &err), "reopen store: " + err);
	check(reopened.initialized() && reopened.authenticate("admin", "password123") != nullptr,
		 "persisted admin");
	check(reopened.find_session(token) != nullptr, "persisted session");
	check(reopened.delete_session(token), "delete session");
	check(reopened.find_session(token) == nullptr, "session invalid after delete");
}

void test_api(const std::string& dir, const std::string& web_dir) {
	clean_test_dir(dir);
	Config cfg;
	cfg.data_dir = dir;
	cfg.web_dir = web_dir;
	cfg.host = "127.0.0.1";
	cfg.port = 8765;
	cfg.backend = "internal";
	cfg.device_name = "test-linux";
	Store store;
	check(store.open(dir), "api store open");
	store.set_init_key_sha256(sha256_hex("api-init-key"));
	LocalClipboard clipboard(cfg, store);
	ApiHandler api(store, clipboard, cfg);

	// 未初始化阶段
	auto health = api.handle(make_request("GET", "/api/health"));
	check(health.status == 200 && body_json(health).get("initialized")->as_bool() == false, "health before init");
	check(api.handle(make_request("GET", "/api/clipboard")).status == 403, "403 before init");
	check(api.handle(make_request("GET", "/")).headers["Location"] == "/init", "redirect to /init");
	auto init_page = api.handle(make_request("GET", "/init"));
	check(init_page.status == 200, "init page available");
	check(init_page.body.find("__DATA_DIR__") == std::string::npos &&
			  init_page.body.find(dir + "/init.key") != std::string::npos,
		 "init page data_dir placeholder replaced");

	// 初始化
	auto bad_init = api.handle(make_request("POST", "/api/init", R"({"username":"admin","password":"password123","initKey":"bad"})"));
	check(bad_init.status == 403, "wrong init key");
	auto init = api.handle(make_request("POST", "/api/init",
									   R"({"username":"admin","password":"password123","initKey":"api-init-key"})",
									   "X-Client: cli\r\n"));
	check(init.status == 201, "init success");
	Json init_body = body_json(init);
	check(init_body.get("user")->get("is_admin")->as_bool(), "admin created");
	std::string token = init_body.get("token")->as_string();
	check(!token.empty(), "init returns cli token");
	check(init.headers["Set-Cookie"].find("HttpOnly") != std::string::npos, "HttpOnly cookie");

	// 登录与鉴权
	check(api.handle(make_request("GET", "/")).headers["Location"] == "/login?next=%2F", "unauth redirect");
	check(api.handle(make_request("GET", "/api/me")).status == 401, "401 without session");
	std::string auth = "Authorization: Bearer " + token + "\r\n";
	check(api.handle(make_request("GET", "/api/me", "", auth)).status == 200, "bearer auth /api/me");
	std::string cookie = "Cookie: nc_session=" + token + "\r\n";
	check(api.handle(make_request("GET", "/", "", cookie)).status == 200, "cookie auth index page");
	auto bad_login = api.handle(make_request("POST", "/api/login", R"({"username":"admin","password":"nope"})"));
	check(bad_login.status == 401, "bad login");
	auto login = api.handle(make_request("POST", "/api/login", R"({"username":"admin","password":"password123"})", "X-Client: cli\r\n"));
	check(login.status == 200 && !body_json(login).get("token")->as_string().empty(), "login token");

	// 剪贴板读写与历史
	auto push = api.handle(make_request("POST", "/api/clipboard", R"({"content":"hello linux clipboard","source":"cli"})", auth));
	check(push.status == 201, "push clip: " + push.body);
	Json push_body = body_json(push);
	const Json* pushed = push_body.get("item");
	check(pushed->get("content")->as_string() == "hello linux clipboard", "pushed content");
	std::string actual_clip;
	clipboard.read(actual_clip);
	check(actual_clip == "hello linux clipboard", "internal clipboard updated");
	auto latest = api.handle(make_request("GET", "/api/clipboard?live=1", "", auth));
	check(body_json(latest).get("item")->get("id")->as_int() == pushed->get("id")->as_int(), "latest clip matches");
	auto unchanged = api.handle(make_request("GET", "/api/clipboard?after=" + std::to_string(pushed->get("id")->as_int()), "", auth));
	check(body_json(unchanged).get("unchanged")->as_bool(), "unchanged polling");
	auto hist = api.handle(make_request("GET", "/api/clipboard/history?q=linux", "", auth));
	check(body_json(hist).get("items")->as_array().size() == 1, "history search");
	auto del = api.handle(make_request("DELETE", "/api/clipboard?id=" + std::to_string(pushed->get("id")->as_int()), "", auth));
	check(body_json(del).get("deleted")->as_int() == 1, "delete one clip");

	// 用户管理
	auto add_user = api.handle(make_request("POST", "/api/admin/users",
										   R"({"username":"bob","password":"password123","isAdmin":false})", auth));
	check(add_user.status == 201, "admin add user");
	auto bob_login = api.handle(make_request("POST", "/api/login", R"({"username":"bob","password":"password123"})", "X-Client: cli\r\n"));
	std::string bob_token = body_json(bob_login).get("token")->as_string();
	check(api.handle(make_request("GET", "/api/admin/users", "", "Authorization: Bearer " + bob_token + "\r\n")).status == 403,
		 "non-admin forbidden");
	check(api.handle(make_request("DELETE", "/api/admin/users?username=bob", "", auth)).status == 200,
		 "admin delete user");
	check(api.handle(make_request("POST", "/api/me/password",
								 R"({"oldPassword":"password123","newPassword":"newpassword123"})", auth)).status == 200,
		 "change password");
	check(store.authenticate("admin", "newpassword123") != nullptr, "new password works");
	auto logout = api.handle(make_request("POST", "/api/logout", "", auth));
	check(logout.status == 200 && api.handle(make_request("GET", "/api/me", "", auth)).status == 401,
		 "logout invalidates session");
}

}  // namespace

int main(int argc, char** argv) {
	std::string base = argc > 1 ? argv[1] : "build/test";
	std::string web_dir = argc > 2 ? argv[2] : "web";
	make_dirs(base);
	test_crypto();
	test_json();
	test_http();
	test_store(base + "/store");
	test_api(base + "/api", web_dir);
	clean_test_dir(base + "/store");
	clean_test_dir(base + "/api");
#ifdef _WIN32
	_rmdir(base.c_str());
#else
	::rmdir(base.c_str());
#endif
	std::printf("单元测试: %d 项，失败 %d 项\n", g_checks, g_failures);
	return g_failures == 0 ? 0 : 1;
}
