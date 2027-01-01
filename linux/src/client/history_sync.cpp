#include "history_sync.h"

#include <algorithm>
#include <cstdio>
#include <fstream>

#include "../core/crypto.h"
#include "../core/json.h"
#include "../core/shell_history.h"
#include "../core/util.h"

namespace nc {
namespace {

constexpr std::size_t kMaxHashes = 200;

std::string dirname_of(const std::string& path) {
	std::size_t slash = path.rfind('/');
	if (slash == std::string::npos) return ".";
	if (slash == 0) return "/";
	return path.substr(0, slash);
}

int64_t file_size_of(const std::string& path) {
	std::ifstream in(path, std::ios::binary | std::ios::ate);
	if (!in) return 0;
	std::streamoff size = in.tellg();
	return size > 0 ? static_cast<int64_t>(size) : 0;
}

// 从 offset 读取文件新增字节，只返回到最后一个换行符为止的完整内容
bool read_new_chunk(const std::string& path, int64_t offset, std::string& chunk, int64_t& new_offset,
					int64_t& size) {
	std::ifstream in(path, std::ios::binary);
	if (!in) return false;
	in.seekg(0, std::ios::end);
	std::streamoff end = in.tellg();
	size = end > 0 ? static_cast<int64_t>(end) : 0;
	if (size < offset) offset = 0;  // 文件被截断或轮转
	if (size == offset) {
		new_offset = offset;
		return false;
	}
	in.seekg(offset, std::ios::beg);
	std::string data;
	data.resize(static_cast<std::size_t>(size - offset));
	in.read(&data[0], static_cast<std::streamsize>(data.size()));
	data.resize(static_cast<std::size_t>(in.gcount()));
	std::size_t last_nl = data.rfind('\n');
	if (last_nl == std::string::npos) {
		new_offset = offset;
		return false;  // 等待完整一行
	}
	chunk = data.substr(0, last_nl + 1);
	new_offset = offset + static_cast<int64_t>(chunk.size());
	return true;
}

std::string json_field_string(const Json& obj, const char* key) {
	const Json* v = obj.get(key);
	return v && v->is_string() ? v->as_string() : "";
}

}  // namespace

HistorySync::HistorySync(Config& config, ApiClient& api, std::string state_path, std::string spool_path)
	: config_(config), api_(api), state_path_(std::move(state_path)), spool_path_(std::move(spool_path)) {
	if (state_path_.empty()) state_path_ = default_state_path(config_);
	if (spool_path_.empty()) spool_path_ = default_spool_path(config_);
}

std::string HistorySync::default_state_path(const Config& config) {
	if (!config.user_config_path.empty()) return dirname_of(config.user_config_path) + "/history_state.json";
	return ".config/net-clipboard/history_state.json";
}

std::string HistorySync::default_spool_path(const Config& config) {
	if (!config.user_config_path.empty()) return dirname_of(config.user_config_path) + "/hook_spool.jsonl";
	return ".config/net-clipboard/hook_spool.jsonl";
}

bool HistorySync::append_hook_command(const Config& config, const std::string& command, std::string* error) {
	std::string cmd = trim(command);
	if (cmd.empty()) return true;
	if (cmd.find("net-clipboard-cli hook") != std::string::npos) return true;
	std::string path = default_spool_path(config);
	std::string dir = dirname_of(path);
	if (!dir.empty() && dir != "." && !make_dirs(dir)) {
		if (error) *error = "无法创建目录: " + dir;
		return false;
	}
	Json line = Json::object();
	line.set("cmd", Json::string(cmd));
	line.set("ts", Json::integer(now_seconds()));
	std::ofstream out(path, std::ios::binary | std::ios::app);
	if (!out) {
		if (error) *error = "无法写入 " + path;
		return false;
	}
	out << line.dump() << "\n";
	return out.good();
}

void HistorySync::load_state(SyncState& state) const {
	state = SyncState();
	std::string text;
	Json doc;
	if (!read_file(state_path_, text) || !Json::parse(text, doc) || !doc.is_object()) return;
	const Json* active = doc.get("active");
	state.active = active && active->is_bool() && active->as_bool();
	state.last_cmd = json_field_string(doc, "last_cmd");
	if (const Json* files = doc.get("files"); files && files->is_object()) {
		for (const auto& kv : files->as_object()) {
			const Json* off = kv.second.get("offset");
			if (off && off->is_number()) state.offsets[kv.first] = off->as_int();
		}
	}
	if (const Json* hashes = doc.get("hashes"); hashes && hashes->is_array()) {
		for (const Json& h : hashes->as_array()) {
			if (h.is_string()) state.hashes.push_back(h.as_string());
		}
	}
}

bool HistorySync::save_state(const SyncState& state) const {
	std::string dir = dirname_of(state_path_);
	if (!dir.empty() && dir != "." && !make_dirs(dir)) return false;
	Json doc = Json::object();
	doc.set("version", Json::integer(1));
	doc.set("active", Json::boolean(state.active));
	doc.set("last_cmd", Json::string(state.last_cmd));
	Json files = Json::object();
	for (const auto& kv : state.offsets) {
		Json f = Json::object();
		f.set("offset", Json::integer(kv.second));
		files.set(kv.first, f);
	}
	doc.set("files", files);
	Json hashes = Json::array();
	for (const std::string& h : state.hashes) hashes.push_back(Json::string(h));
	doc.set("hashes", hashes);
	return write_file_atomic(state_path_, doc.dump());
}

bool HistorySync::push_command(const std::string& raw_command, SyncState& state) {
	std::string cmd = trim(raw_command);
	if (cmd.empty()) return true;
	if (cmd.size() > static_cast<std::size_t>(config_.max_content_length)) return true;
	if (cmd.find("net-clipboard-cli hook") != std::string::npos) return true;
	if (cmd == state.last_cmd) return true;
	std::string fp = command_fingerprint(cmd);
	if (std::find(state.hashes.begin(), state.hashes.end(), fp) != state.hashes.end()) return true;

	std::string device = config_.effective_device() + " · Shell";
	ApiResult res = api_.push(cmd, device, config_.device_id, uuid_v4());
	if (!res.ok()) return false;

	state.last_cmd = cmd;
	state.hashes.push_back(fp);
	if (state.hashes.size() > kMaxHashes) {
		state.hashes.erase(state.hashes.begin(), state.hashes.begin() + (state.hashes.size() - kMaxHashes));
	}
	if (const Json* item = res.data.get("item"); item && item->is_object()) {
		const Json* id = item->get("id");
		if (id && id->is_number() && id->as_int() > config_.last_seen_id) {
			config_.last_seen_id = id->as_int();
			config_.save_user();
		}
	}
	++uploaded_this_tick_;
	return true;
}

bool HistorySync::consume_file(const std::string& shell, const std::string& path, SyncState& state) {
	auto it = state.offsets.find(path);
	int64_t offset = it == state.offsets.end() ? 0 : it->second;
	std::string chunk;
	int64_t new_offset = offset, size = 0;
	if (!read_new_chunk(path, offset, chunk, new_offset, size)) {
		if (size < offset) state.offsets[path] = 0;
		return true;
	}
	if (size < offset) offset = 0;
	for (const ShellHistoryEntry& entry : parse_shell_history(shell, chunk)) {
		if (!push_command(entry.command, state)) {
			// 保留上传失败条目之前的偏移，下次重试（已成功的条目由指纹去重）
			state.offsets[path] = offset;
			save_state(state);
			return false;
		}
	}
	state.offsets[path] = new_offset;
	return true;
}

bool HistorySync::consume_spool(SyncState& state) {
	if (spool_path_.empty()) return true;
	auto it = state.offsets.find(spool_path_);
	int64_t offset = it == state.offsets.end() ? 0 : it->second;
	std::string chunk;
	int64_t new_offset = offset, size = 0;
	if (!read_new_chunk(spool_path_, offset, chunk, new_offset, size)) {
		if (size < offset) state.offsets[spool_path_] = 0;
		return true;
	}
	if (size < offset) offset = 0;
	std::size_t start = 0;
	while (start < chunk.size()) {
		std::size_t nl = chunk.find('\n', start);
		if (nl == std::string::npos) break;
		std::string line = trim(chunk.substr(start, nl - start));
		start = nl + 1;
		if (line.empty()) continue;
		Json doc;
		if (!Json::parse(line, doc) || !doc.is_object()) continue;
		std::string cmd = json_field_string(doc, "cmd");
		if (cmd.empty()) continue;
		if (!push_command(cmd, state)) {
			state.offsets[spool_path_] = offset;
			save_state(state);
			return false;
		}
	}
	// 已消费全部暂存内容：清空文件并回到偏移 0，避免 spool 无限增长
	if (new_offset == size) {
		write_file_atomic(spool_path_, "");
		state.offsets[spool_path_] = 0;
	} else {
		state.offsets[spool_path_] = offset;
	}
	return true;
}

bool HistorySync::tick(std::string* status) {
	if (!config_.history_sync_enabled) {
		SyncState state;
		load_state(state);
		if (state.active) {
			// 关闭后清除基线，下次开启时重新从当前文件末尾开始，避免补传关闭期间的历史
			SyncState cleared;
			save_state(cleared);
		}
		return true;
	}
	if (config_.token.empty()) {
		if (status) *status = "Shell 历史同步等待登录";
		return true;
	}
	uploaded_this_tick_ = 0;
	SyncState state;
	load_state(state);
	std::vector<ShellHistorySource> sources = discover_shell_history(config_.history_sync_shells);
	if (!state.active) {
		// 首次启用：只记录当前各文件偏移作为基线，不上传已有历史
		SyncState fresh;
		fresh.active = true;
		for (const ShellHistorySource& src : sources) {
			fresh.offsets[src.path] = file_size_of(src.path);
		}
		if (!spool_path_.empty()) fresh.offsets[spool_path_] = file_size_of(spool_path_);
		save_state(fresh);
		if (status) *status = "Shell 历史同步已开启，将只同步之后新增的命令";
		return true;
	}
	for (const ShellHistorySource& src : sources) {
		if (!consume_file(src.shell, src.path, state)) {
			if (status) *status = "Shell 历史命令上传失败，稍后重试";
			return false;
		}
	}
	if (!consume_spool(state)) {
		if (status) *status = "Shell 历史命令上传失败，稍后重试";
		return false;
	}
	save_state(state);
	if (uploaded_this_tick_ > 0 && status) {
		*status = "已同步 " + std::to_string(uploaded_this_tick_) + " 条 Shell 历史命令";
	}
	return true;
}

int HistorySync::import_recent(int limit, std::string* error) {
	if (limit <= 0) limit = 20;
	if (limit > 1000) limit = 1000;
	if (config_.token.empty()) {
		if (error) *error = "尚未登录，请先执行 net-clipboard-cli login <用户名>";
		return -1;
	}
	uploaded_this_tick_ = 0;
	SyncState state;
	load_state(state);
	std::vector<ShellHistorySource> sources = discover_shell_history(config_.history_sync_shells);
	if (!state.active) {
		// 先建立基线，再对指定文件尾部做导入
		state = SyncState();
		state.active = true;
		for (const ShellHistorySource& src : sources) state.offsets[src.path] = file_size_of(src.path);
		if (!spool_path_.empty()) state.offsets[spool_path_] = file_size_of(spool_path_);
	}
	for (const ShellHistorySource& src : sources) {
		std::string content;
		if (!read_file(src.path, content)) continue;
		std::vector<ShellHistoryEntry> entries = parse_shell_history(src.shell, content);
		std::size_t begin = entries.size() > static_cast<std::size_t>(limit) ? entries.size() - limit : 0;
		for (std::size_t i = begin; i < entries.size(); ++i) {
			if (!push_command(entries[i].command, state)) {
				save_state(state);
				if (error) *error = "上传 Shell 历史命令失败（网络或服务器错误）";
				return -1;
			}
		}
		state.offsets[src.path] = file_size_of(src.path);
	}
	save_state(state);
	return uploaded_this_tick_;
}

}  // namespace nc
