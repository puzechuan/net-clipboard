#include "store.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <sstream>

#ifndef _WIN32
#include <sys/stat.h>
#endif

#include "crypto.h"
#include "util.h"

namespace nc {
namespace {

std::string lower_copy(std::string s) {
	for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
	return s;
}

bool contains_ci(const std::string& haystack, const std::string& needle) {
	return lower_copy(haystack).find(lower_copy(needle)) != std::string::npos;
}

bool has_admin_user(const std::map<int64_t, User>& users) {
	for (const auto& kv : users) {
		if (kv.second.is_admin) return true;
	}
	return false;
}

Json user_to_json(const User& u) {
	Json j = Json::object();
	j.set("id", Json::integer(u.id));
	j.set("username", Json::string(u.username));
	j.set("password_hash", Json::string(u.password_hash));
	j.set("created_at", Json::integer(u.created_at));
	j.set("is_admin", Json::boolean(u.is_admin));
	j.set("disabled", Json::boolean(u.disabled));
	return j;
}

Json session_to_json(const Session& s) {
	Json j = Json::object();
	j.set("token_hash", Json::string(s.token_hash));
	j.set("user_id", Json::integer(s.user_id));
	j.set("expires_at", Json::integer(s.expires_at));
	j.set("created_at", Json::integer(s.created_at));
	j.set("last_active_at", Json::integer(s.last_active_at));
	j.set("client", Json::string(s.client));
	j.set("device", Json::string(s.device));
	j.set("user_agent", Json::string(s.user_agent));
	return j;
}

Json clip_to_json(const ClipItem& c) {
	Json j = Json::object();
	j.set("id", Json::integer(c.id));
	j.set("content", Json::string(c.content));
	j.set("content_type", Json::string(c.content_type));
	j.set("source", Json::string(c.source));
	j.set("device", Json::string(c.device));
	j.set("created_at", Json::integer(c.created_at));
	return j;
}

bool load_json_file(const std::string& path, Json& out) {
	std::string text;
	if (!read_file(path, text)) return false;
	std::string err;
	return Json::parse(text, out, &err);
}

}  // namespace

bool Store::open(const std::string& data_dir, std::string* error, bool generate_init_key) {
	std::lock_guard<std::mutex> lock(mu_);
	if (!make_dirs(data_dir)) {
		if (error) *error = "无法创建数据目录: " + data_dir;
		return false;
	}
	data_dir_ = data_dir;
	load_all();
	if (generate_init_key && init_key_hash_.empty()) {
		// 首次启动自动生成随机初始化密钥，仅保存 SHA-256 摘要；明文写入仅服务用户可读的 init.key
		std::string key = random_token(24);
		if (key.empty()) {
			if (error) *error = "无法生成随机初始化密钥";
			return false;
		}
		init_key_hash_ = sha256_hex(key);
		std::string key_file = data_dir_ + "/init.key";
		if (write_file_atomic(key_file, key + "\n")) {
#ifndef _WIN32
			::chmod(key_file.c_str(), 0600);
#endif
		}
		save_state_locked();
	}
	return true;
}

void Store::load_all() {
	Json users_doc;
	if (load_json_file(data_dir_ + "/users.json", users_doc)) {
		next_user_id_ = users_doc.get("next_id") ? users_doc.get("next_id")->as_int(1) : 1;
		if (const Json* arr = users_doc.get("users"); arr && arr->is_array()) {
			for (const Json& j : arr->as_array()) {
				User u;
				u.id = j.get("id") ? j.get("id")->as_int() : 0;
				u.username = j.get("username") ? j.get("username")->as_string() : "";
				u.password_hash = j.get("password_hash") ? j.get("password_hash")->as_string() : "";
				u.created_at = j.get("created_at") ? j.get("created_at")->as_int() : 0;
				u.is_admin = j.get("is_admin") ? j.get("is_admin")->as_bool() : false;
				u.disabled = j.get("disabled") ? j.get("disabled")->as_bool() : false;
				if (u.id > 0 && !u.username.empty()) users_[u.id] = u;
				if (u.id >= next_user_id_) next_user_id_ = u.id + 1;
			}
		}
	}
	Json sessions_doc;
	if (load_json_file(data_dir_ + "/sessions.json", sessions_doc)) {
		if (const Json* arr = sessions_doc.get("sessions"); arr && arr->is_array()) {
			for (const Json& j : arr->as_array()) {
				Session s;
				s.token_hash = j.get("token_hash") ? j.get("token_hash")->as_string() : "";
				s.user_id = j.get("user_id") ? j.get("user_id")->as_int() : 0;
				s.expires_at = j.get("expires_at") ? j.get("expires_at")->as_int() : 0;
				s.created_at = j.get("created_at") ? j.get("created_at")->as_int() : 0;
				s.last_active_at = j.get("last_active_at") ? j.get("last_active_at")->as_int() : s.created_at;
				s.client = j.get("client") ? j.get("client")->as_string() : "web";
				s.device = j.get("device") ? j.get("device")->as_string() : "";
				s.user_agent = j.get("user_agent") ? j.get("user_agent")->as_string() : "";
				if (!s.token_hash.empty()) sessions_[s.token_hash] = s;
			}
		}
	}
	Json clips_doc;
	if (load_json_file(data_dir_ + "/clipboard.json", clips_doc)) {
		next_clip_id_ = clips_doc.get("next_id") ? clips_doc.get("next_id")->as_int(1) : 1;
		if (const Json* arr = clips_doc.get("items"); arr && arr->is_array()) {
			for (const Json& j : arr->as_array()) {
				ClipItem c;
				c.id = j.get("id") ? j.get("id")->as_int() : 0;
				c.content = j.get("content") ? j.get("content")->as_string() : "";
				c.content_type = j.get("content_type") ? j.get("content_type")->as_string() : "text/plain";
				c.source = j.get("source") ? j.get("source")->as_string() : "local";
				c.device = j.get("device") ? j.get("device")->as_string() : "";
				c.created_at = j.get("created_at") ? j.get("created_at")->as_int() : 0;
				if (c.id > 0) clips_.push_back(c);
				if (c.id >= next_clip_id_) next_clip_id_ = c.id + 1;
			}
		}
		std::sort(clips_.begin(), clips_.end(),
				  [](const ClipItem& a, const ClipItem& b) { return a.id < b.id; });
	}
	Json state_doc;
	if (load_json_file(data_dir_ + "/state.json", state_doc)) {
		init_key_hash_ = state_doc.get("init_key_sha256")
							 ? state_doc.get("init_key_sha256")->as_string()
							 : "";
		fallback_clipboard_ = state_doc.get("fallback_clipboard")
								  ? state_doc.get("fallback_clipboard")->as_string()
								  : "";
	}
}

void Store::save_users_locked() {
	Json doc = Json::object();
	doc.set("next_id", Json::integer(next_user_id_));
	Json arr = Json::array();
	for (const auto& kv : users_) arr.push_back(user_to_json(kv.second));
	doc.set("users", arr);
	write_file_atomic(data_dir_ + "/users.json", doc.dump());
}

void Store::save_sessions_locked() {
	Json doc = Json::object();
	Json arr = Json::array();
	for (const auto& kv : sessions_) arr.push_back(session_to_json(kv.second));
	doc.set("sessions", arr);
	write_file_atomic(data_dir_ + "/sessions.json", doc.dump());
}

void Store::save_clips_locked() {
	Json doc = Json::object();
	doc.set("next_id", Json::integer(next_clip_id_));
	Json arr = Json::array();
	for (const ClipItem& c : clips_) arr.push_back(clip_to_json(c));
	doc.set("items", arr);
	write_file_atomic(data_dir_ + "/clipboard.json", doc.dump());
}

void Store::save_state_locked() {
	Json doc = Json::object();
	doc.set("init_key_sha256", Json::string(init_key_hash_));
	doc.set("fallback_clipboard", Json::string(fallback_clipboard_));
	write_file_atomic(data_dir_ + "/state.json", doc.dump());
}

bool Store::initialized() const {
	std::lock_guard<std::mutex> lock(mu_);
	return has_admin_user(users_);
}

std::string Store::init_key_sha256() const {
	std::lock_guard<std::mutex> lock(mu_);
	return init_key_hash_;
}

void Store::set_init_key_sha256(const std::string& hash) {
	std::lock_guard<std::mutex> lock(mu_);
	init_key_hash_ = hash;
	save_state_locked();
}

bool Store::verify_init_key(const std::string& init_key) const {
	std::lock_guard<std::mutex> lock(mu_);
	if (init_key_hash_.empty() || init_key.empty()) return false;
	return constant_time_equal(sha256_hex(init_key), init_key_hash_);
}

std::string Store::fallback_clipboard() const {
	std::lock_guard<std::mutex> lock(mu_);
	return fallback_clipboard_;
}

bool Store::set_fallback_clipboard(const std::string& text) {
	std::lock_guard<std::mutex> lock(mu_);
	fallback_clipboard_ = text;
	save_state_locked();
	return true;
}

bool Store::create_admin(const std::string& username, const std::string& password,
						 std::string* error) {
	std::lock_guard<std::mutex> lock(mu_);
	if (has_admin_user(users_)) {
		if (error) *error = "系统已初始化，无法重复执行";
		return false;
	}
	if (!valid_username(username)) {
		if (error) *error = "用户名需为 3-32 位字母、数字、下划线或短横线";
		return false;
	}
	if (!valid_password(password)) {
		if (error) *error = "密码长度需在 8-128 位之间";
		return false;
	}
	for (const auto& kv : users_) {
		if (kv.second.username == username) {
			if (error) *error = "用户名已存在";
			return false;
		}
	}
	User u;
	u.id = next_user_id_++;
	u.username = username;
	u.password_hash = hash_password(password, PASSWORD_ITERATIONS);
	if (u.password_hash.empty()) {
		if (error) *error = "密码哈希生成失败";
		return false;
	}
	u.created_at = now_seconds();
	u.is_admin = true;
	users_[u.id] = u;
	save_users_locked();
	return true;
}

bool Store::add_user(const std::string& username, const std::string& password, bool admin,
					 std::string* error) {
	std::lock_guard<std::mutex> lock(mu_);
	if (!valid_username(username)) {
		if (error) *error = "用户名需为 3-32 位字母、数字、下划线或短横线";
		return false;
	}
	if (!valid_password(password)) {
		if (error) *error = "密码长度需在 8-128 位之间";
		return false;
	}
	for (const auto& kv : users_) {
		if (kv.second.username == username) {
			if (error) *error = "用户名已存在";
			return false;
		}
	}
	User u;
	u.id = next_user_id_++;
	u.username = username;
	u.password_hash = hash_password(password, PASSWORD_ITERATIONS);
	if (u.password_hash.empty()) {
		if (error) *error = "密码哈希生成失败";
		return false;
	}
	u.created_at = now_seconds();
	u.is_admin = admin;
	users_[u.id] = u;
	save_users_locked();
	return true;
}

bool Store::delete_user(const std::string& username, std::string* error) {
	std::lock_guard<std::mutex> lock(mu_);
	int64_t target = 0;
	for (const auto& kv : users_) {
		if (kv.second.username == username) {
			target = kv.first;
			break;
		}
	}
	if (!target) {
		if (error) *error = "用户不存在";
		return false;
	}
	users_.erase(target);
	for (auto it = sessions_.begin(); it != sessions_.end();) {
		if (it->second.user_id == target) it = sessions_.erase(it);
		else ++it;
	}
	save_users_locked();
	save_sessions_locked();
	return true;
}

bool Store::change_password(int64_t user_id, const std::string& old_password,
							const std::string& new_password, std::string* error) {
	std::lock_guard<std::mutex> lock(mu_);
	auto it = users_.find(user_id);
	if (it == users_.end()) {
		if (error) *error = "用户不存在";
		return false;
	}
	if (!verify_password(old_password, it->second.password_hash)) {
		if (error) *error = "原密码错误";
		return false;
	}
	if (!valid_password(new_password)) {
		if (error) *error = "新密码长度需在 8-128 位之间";
		return false;
	}
	it->second.password_hash = hash_password(new_password, PASSWORD_ITERATIONS);
	save_users_locked();
	return true;
}

std::shared_ptr<User> Store::authenticate(const std::string& identifier,
										  const std::string& password) const {
	std::lock_guard<std::mutex> lock(mu_);
	for (const auto& kv : users_) {
		const User& u = kv.second;
		if (u.username == identifier && !u.disabled &&
			verify_password(password, u.password_hash)) {
			return std::make_shared<User>(u);
		}
	}
	return nullptr;
}

std::shared_ptr<User> Store::find_user(int64_t id) const {
	std::lock_guard<std::mutex> lock(mu_);
	auto it = users_.find(id);
	if (it == users_.end()) return nullptr;
	return std::make_shared<User>(it->second);
}

std::vector<User> Store::list_users() const {
	std::lock_guard<std::mutex> lock(mu_);
	std::vector<User> out;
	for (const auto& kv : users_) out.push_back(kv.second);
	return out;
}

std::string Store::create_session(int64_t user_id, const std::string& client,
								  const std::string& device, const std::string& user_agent) {
	std::lock_guard<std::mutex> lock(mu_);
	std::string token = random_token(32);
	if (token.empty()) return {};
	int64_t now = now_seconds();
	// 顺手清理过期会话
	for (auto it = sessions_.begin(); it != sessions_.end();) {
		if (it->second.expires_at <= now ||
			std::max(it->second.last_active_at, it->second.created_at) <= now - SESSION_TTL) {
			it = sessions_.erase(it);
		} else {
			++it;
		}
	}
	Session s;
	s.token_hash = sha256_hex(token);
	s.user_id = user_id;
	s.created_at = now;
	s.last_active_at = now;
	s.expires_at = now + SESSION_TTL;
	s.client = client.empty() ? "web" : client;
	s.device = device;
	s.user_agent = user_agent;
	sessions_[s.token_hash] = s;
	save_sessions_locked();
	return token;
}

std::shared_ptr<Session> Store::find_session(const std::string& token) const {
	if (token.empty()) return nullptr;
	std::lock_guard<std::mutex> lock(mu_);
	auto it = sessions_.find(sha256_hex(token));
	if (it == sessions_.end()) return nullptr;
	int64_t now = now_seconds();
	if (it->second.expires_at <= now ||
		std::max(it->second.last_active_at, it->second.created_at) <= now - SESSION_TTL) {
		return nullptr;
	}
	auto u = users_.find(it->second.user_id);
	if (u == users_.end() || u->second.disabled) return nullptr;
	return std::make_shared<Session>(it->second);
}

bool Store::touch_session(const std::string& token_hash) {
	std::lock_guard<std::mutex> lock(mu_);
	auto it = sessions_.find(token_hash);
	if (it == sessions_.end()) return false;
	int64_t now = now_seconds();
	if (it->second.expires_at <= now) return false;
	it->second.last_active_at = now;
	it->second.expires_at = now + SESSION_TTL;
	save_sessions_locked();
	return true;
}

bool Store::delete_session(const std::string& token) {
	if (token.empty()) return false;
	std::lock_guard<std::mutex> lock(mu_);
	std::size_t erased = sessions_.erase(sha256_hex(token));
	if (erased) save_sessions_locked();
	return erased > 0;
}

void Store::delete_user_sessions(int64_t user_id) {
	std::lock_guard<std::mutex> lock(mu_);
	for (auto it = sessions_.begin(); it != sessions_.end();) {
		if (it->second.user_id == user_id) it = sessions_.erase(it);
		else ++it;
	}
	save_sessions_locked();
}

std::vector<Session> Store::list_sessions(int64_t user_id) const {
	std::lock_guard<std::mutex> lock(mu_);
	int64_t now = now_seconds();
	std::vector<Session> out;
	for (const auto& kv : sessions_) {
		const Session& s = kv.second;
		if (s.user_id == user_id && s.expires_at > now &&
			std::max(s.last_active_at, s.created_at) > now - SESSION_TTL) {
			out.push_back(s);
		}
	}
	return out;
}

ClipItem Store::add_clip(const std::string& content, const std::string& source,
						 const std::string& device, bool* duplicate) {
	std::lock_guard<std::mutex> lock(mu_);
	if (!clips_.empty() && clips_.back().content == content) {
		if (duplicate) *duplicate = true;
		return clips_.back();
	}
	ClipItem item;
	item.id = next_clip_id_++;
	item.content = content;
	item.content_type = "text/plain";
	item.source = source;
	item.device = device;
	item.created_at = now_seconds();
	clips_.push_back(item);
	if (clips_.size() > max_items_) {
		clips_.erase(clips_.begin(), clips_.end() - std::ptrdiff_t(max_items_));
	}
	save_clips_locked();
	if (duplicate) *duplicate = false;
	return item;
}

bool Store::latest_clip(ClipItem& out) const {
	std::lock_guard<std::mutex> lock(mu_);
	if (clips_.empty()) return false;
	out = clips_.back();
	return true;
}

bool Store::clip_by_id(int64_t id, ClipItem& out) const {
	std::lock_guard<std::mutex> lock(mu_);
	// clips_ 按 id 升序，二分查找
	auto it = std::lower_bound(clips_.begin(), clips_.end(), id,
							   [](const ClipItem& c, int64_t v) { return c.id < v; });
	if (it == clips_.end() || it->id != id) return false;
	out = *it;
	return true;
}

std::pair<std::vector<ClipItem>, bool> Store::history(int limit, int64_t before,
													  const std::string& query) const {
	std::lock_guard<std::mutex> lock(mu_);
	std::vector<ClipItem> out;
	for (auto it = clips_.rbegin(); it != clips_.rend(); ++it) {
		if (before > 0 && it->id >= before) continue;
		if (!query.empty() && !contains_ci(it->content, query) && !contains_ci(it->device, query)) {
			continue;
		}
		out.push_back(*it);
		if (static_cast<int>(out.size()) > limit) break;
	}
	bool has_more = static_cast<int>(out.size()) > limit;
	if (has_more) out.pop_back();
	return {out, has_more};
}

int64_t Store::delete_clip(int64_t id) {
	std::lock_guard<std::mutex> lock(mu_);
	auto it = std::find_if(clips_.begin(), clips_.end(),
						   [id](const ClipItem& c) { return c.id == id; });
	if (it == clips_.end()) return 0;
	clips_.erase(it);
	save_clips_locked();
	return 1;
}

int64_t Store::clear_clips() {
	std::lock_guard<std::mutex> lock(mu_);
	int64_t count = static_cast<int64_t>(clips_.size());
	clips_.clear();
	save_clips_locked();
	return count;
}

void Store::set_max_items(std::size_t n) {
	std::lock_guard<std::mutex> lock(mu_);
	max_items_ = std::max<std::size_t>(1, n);
	if (clips_.size() > max_items_) {
		clips_.erase(clips_.begin(), clips_.end() - std::ptrdiff_t(max_items_));
		save_clips_locked();
	}
}

}  // namespace nc
