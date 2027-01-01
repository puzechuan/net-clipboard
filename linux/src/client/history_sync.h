#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "../core/config.h"
#include "api.h"

namespace nc {

// Shell 历史命令增量同步：默认关闭（history_sync_enabled=false）。
// 启用后首次扫描只记录各历史文件当前偏移作为基线，之后只上传新增命令；
// 命令通过 /api/clipboard 上传到云端剪贴板历史（设备名为 "<设备> · Shell"），
// 并推进 last_seen_id，避免被剪贴板同步回环写入本机剪贴板。
class HistorySync {
public:
	HistorySync(Config& config, ApiClient& api, std::string state_path = "",
				std::string spool_path = "");

	// 状态文件默认位于用户配置同目录：history_state.json
	static std::string default_state_path(const Config& config);
	// shell 钩子命令暂存文件：hook_spool.jsonl
	static std::string default_spool_path(const Config& config);

	// 供 shell 钩子调用：把命令追加到暂存文件（不访问网络）
	static bool append_hook_command(const Config& config, const std::string& command,
									std::string* error = nullptr);

	// 执行一次增量扫描；返回 false 表示上传失败（下次重试）
	bool tick(std::string* status = nullptr);

	// 手动导入：把各历史文件最近 limit 条命令上传并推进偏移；
	// 返回上传条数，失败返回 -1 并在 error 中给出原因
	int import_recent(int limit, std::string* error = nullptr);

private:
	struct SyncState {
		bool active = false;
		std::string last_cmd;
		std::map<std::string, int64_t> offsets;
		std::vector<std::string> hashes;
	};

	void load_state(SyncState& state) const;
	bool save_state(const SyncState& state) const;
	bool push_command(const std::string& raw_command, SyncState& state);
	bool consume_file(const std::string& shell, const std::string& path, SyncState& state);
	bool consume_spool(SyncState& state);

	Config& config_;
	ApiClient& api_;
	std::string state_path_;
	std::string spool_path_;
	int uploaded_this_tick_ = 0;
};

}  // namespace nc
