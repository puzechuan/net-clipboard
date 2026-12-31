#pragma once

#include <mutex>
#include <string>
#include <vector>

#include "../core/config.h"
#include "../core/store.h"

namespace nc {

// Linux 本机剪切板后端：优先 Wayland (wl-paste/wl-copy)，其次 X11 (xclip/xsel)，
// 无图形会话（纯服务器环境）时回退到服务端持久化的内置剪切板缓冲区。
class LocalClipboard {
public:
	LocalClipboard(const Config& config, Store& store);

	std::string backend_name() const { return active_backend_; }
	std::string available_backends() const;
	bool read(std::string& out);
	bool write(const std::string& text);

	// 供轮询线程判断某次变化是否由本服务写入，避免重复记入历史
	bool is_recent_write(const std::string& text) const;
	void clear_recent_write();

private:
	enum class Kind { Wayland, X11, Internal };

	const Config& config_;
	Store& store_;
	Kind active_ = Kind::Internal;
	std::string active_backend_;
	mutable std::mutex recent_mu_;
	std::string last_written_;

	static bool command_exists(const std::string& name);
	static bool has_env(const char* name);
	static bool run_capture(const std::vector<std::string>& args, std::string& out, int timeout_ms);
	static bool run_feed(const std::vector<std::string>& args, const std::string& input,
						 int timeout_ms);
	static bool read_wayland(std::string& out);
	static bool write_wayland(const std::string& text);
	static bool read_x11(std::string& out);
	static bool write_x11(const std::string& text);
};

}  // namespace nc
