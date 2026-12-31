#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "json.h"

namespace nc {

struct User {
	int64_t id = 0;
	std::string username;
	std::string password_hash;
	int64_t created_at = 0;
	bool is_admin = false;
	bool disabled = false;
};

struct Session {
	std::string token_hash;
	int64_t user_id = 0;
	int64_t expires_at = 0;
	int64_t created_at = 0;
	int64_t last_active_at = 0;
	std::string client;
	std::string device;
	std::string user_agent;
	// 当前进程内对应的原始 token 不落盘；会话仅保存 SHA-256 摘要
};

struct ClipItem {
	int64_t id = 0;
	std::string content;
	std::string content_type = "text/plain";
	std::string source = "local";
	std::string device;
	int64_t created_at = 0;
};

// 线程安全的本地持久化存储：users.json / sessions.json / clipboard.json / state.json
// 写入采用临时文件 + 原子重命名，避免异常中断造成数据损坏。
class Store {
public:
	static constexpr int64_t SESSION_TTL = 7 * 24 * 60 * 60;
	static constexpr int64_t PASSWORD_ITERATIONS = 60000;

	bool open(const std::string& data_dir, std::string* error = nullptr,
			  bool generate_init_key = true);
	const std::string& data_dir() const { return data_dir_; }

	bool initialized() const;
	std::string init_key_sha256() const;
	void set_init_key_sha256(const std::string& hash);
	bool verify_init_key(const std::string& init_key) const;
	std::string fallback_clipboard() const;
	bool set_fallback_clipboard(const std::string& text);

	bool create_admin(const std::string& username, const std::string& password,
					  std::string* error = nullptr);
	bool add_user(const std::string& username, const std::string& password, bool admin,
				  std::string* error = nullptr);
	bool delete_user(const std::string& username, std::string* error = nullptr);
	bool change_password(int64_t user_id, const std::string& old_password,
						 const std::string& new_password, std::string* error = nullptr);
	std::shared_ptr<User> authenticate(const std::string& identifier,
									   const std::string& password) const;
	std::shared_ptr<User> find_user(int64_t id) const;
	std::vector<User> list_users() const;

	std::string create_session(int64_t user_id, const std::string& client,
							   const std::string& device, const std::string& user_agent);
	std::shared_ptr<Session> find_session(const std::string& token) const;
	bool touch_session(const std::string& token_hash);
	bool delete_session(const std::string& token);
	void delete_user_sessions(int64_t user_id);
	std::vector<Session> list_sessions(int64_t user_id) const;

	ClipItem add_clip(const std::string& content, const std::string& source,
					  const std::string& device, bool* duplicate = nullptr);
	bool latest_clip(ClipItem& out) const;
	bool clip_by_id(int64_t id, ClipItem& out) const;
	std::pair<std::vector<ClipItem>, bool> history(int limit, int64_t before,
												   const std::string& query) const;
	int64_t delete_clip(int64_t id);
	int64_t clear_clips();
	void set_max_items(std::size_t n);

private:
	mutable std::mutex mu_;
	std::string data_dir_;
	std::string init_key_hash_;
	std::string fallback_clipboard_;
	std::map<int64_t, User> users_;
	std::map<std::string, Session> sessions_;  // key = token_hash
	std::vector<ClipItem> clips_;              // 按 id 升序
	int64_t next_user_id_ = 1;
	int64_t next_clip_id_ = 1;
	std::size_t max_items_ = 500;

	void load_all();
	void save_users_locked();
	void save_sessions_locked();
	void save_clips_locked();
	void save_state_locked();
};

}  // namespace nc
