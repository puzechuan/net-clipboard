#pragma once

#include <cstdint>
#include <string>

#include "api.h"
#include "clipboard.h"
#include "../core/config.h"

namespace nc {

// 本机剪贴板与 Cloudflare 服务之间的双向同步引擎。
// 逻辑对齐 Windows 桌面端：lastSeenId 基线、clientId / deviceId、回环保护。
class SyncEngine {
public:
	SyncEngine(Config& config, LocalClipboard& clipboard, ApiClient& api);

	// 执行一次完整同步周期（上行 + 下行），status 返回简短状态描述
	bool tick(std::string* status = nullptr);
	// 云端内容写回本机后调用，短时间内不再把同一内容上传
	void mark_remote_write(const std::string& text);
	// 切换账号 / 服务器 / 登出后重置同步基线，下一次同步重新拉取
	void reset_state();

private:
	bool push_if_changed(std::string* status);
	bool pull_latest(std::string* status);
	bool in_echo_guard(const std::string& text) const;
	void update_last_seen(int64_t id);

	Config& config_;
	LocalClipboard& clipboard_;
	ApiClient& api_;
	std::string last_uploaded_;
	std::string remote_write_text_;
	int64_t remote_write_at_ms_ = 0;
	bool has_baseline_ = false;
};

}  // namespace nc
