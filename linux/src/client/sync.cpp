#include "sync.h"

#include <chrono>

#include "../core/crypto.h"

namespace nc {
namespace {

constexpr int64_t ECHO_GUARD_MS = 3000;

int64_t now_ms() {
	return std::chrono::duration_cast<std::chrono::milliseconds>(
			   std::chrono::system_clock::now().time_since_epoch())
		.count();
}

const Json* object_field(const Json& obj, const char* key) {
	const Json* v = obj.get(key);
	return v && v->is_object() ? v : nullptr;
}

}  // namespace

SyncEngine::SyncEngine(Config& config, LocalClipboard& clipboard, ApiClient& api)
	: config_(config), clipboard_(clipboard), api_(api) {}

void SyncEngine::mark_remote_write(const std::string& text) {
	remote_write_text_ = text;
	remote_write_at_ms_ = now_ms();
	last_uploaded_ = text;
	clipboard_.clear_recent_write();
}

void SyncEngine::reset_state() {
	last_uploaded_.clear();
	remote_write_text_.clear();
	remote_write_at_ms_ = 0;
	has_baseline_ = false;
}

bool SyncEngine::in_echo_guard(const std::string& text) const {
	if (text.empty() || remote_write_text_.empty()) return false;
	return text == remote_write_text_ && remote_write_at_ms_ > 0 &&
		   now_ms() - remote_write_at_ms_ <= ECHO_GUARD_MS;
}

void SyncEngine::update_last_seen(int64_t id) {
	if (id <= config_.last_seen_id) return;
	config_.last_seen_id = id;
	config_.save_user();
}

bool SyncEngine::push_if_changed(std::string* status) {
	if (!config_.auto_upload) return true;
	std::string text;
	clipboard_.read(text);
	if (text.empty()) return true;
	if (text.size() > std::size_t(config_.max_content_length)) {
		if (status) *status = "内容超过上限，未上传";
		return true;
	}
	if (text == last_uploaded_ || in_echo_guard(text)) {
		return true;
	}
	ApiResult res = api_.push(text, config_.effective_device(), config_.device_id, uuid_v4());
	if (!res.ok()) {
		if (status) *status = "上传失败：" + res.error;
		return false;
	}
	last_uploaded_ = text;
	clipboard_.clear_recent_write();
	if (const Json* item = object_field(res.data, "item")) {
		if (const Json* id = item->get("id"); id && id->is_number()) update_last_seen(id->as_int());
	}
	const Json* dup = res.data.get("duplicate");
	if (status) *status = (dup && dup->as_bool()) ? "内容已存在，未重复上传" : "已上传本机剪贴板";
	return true;
}

bool SyncEngine::pull_latest(std::string* status) {
	if (!config_.auto_download) {
		has_baseline_ = true;
		return true;
	}
	ApiResult res = api_.latest(config_.last_seen_id);
	if (!res.ok()) {
		if (status) *status = "同步失败：" + res.error;
		return false;
	}
	const Json* item = object_field(res.data, "item");
	if (!item) {
		has_baseline_ = true;
		return true;
	}
	const Json* id_v = item->get("id");
	const Json* content_v = item->get("content");
	int64_t id = id_v && id_v->is_number() ? id_v->as_int() : 0;
	std::string content = content_v ? content_v->as_string() : "";
	bool is_new = id > config_.last_seen_id;
	if (is_new) update_last_seen(id);

	bool first = !has_baseline_;
	has_baseline_ = true;
	const Json* unchanged = res.data.get("unchanged");
	if (first || (unchanged && unchanged->as_bool())) return true;
	if (content.empty() || content == last_uploaded_) return true;
	std::string local;
	clipboard_.read(local);
	if (local == content) return true;

	if (!clipboard_.write(content)) {
		if (status) *status = "写入本机剪贴板失败";
		return false;
	}
	mark_remote_write(content);
	const Json* device = item->get("device");
	if (status) {
		*status = "已接收来自 " +
				  (device && device->is_string() && !device->as_string().empty()
					   ? device->as_string()
					   : std::string("其他设备")) +
				  " 的内容";
	}
	return true;
}

bool SyncEngine::tick(std::string* status) {
	if (config_.token.empty()) {
		if (status) *status = "未登录，等待终端登录";
		return true;
	}
	bool up = push_if_changed(status);
	bool down = pull_latest(status);
	return up && down;
}

}  // namespace nc
