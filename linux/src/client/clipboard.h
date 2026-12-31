#pragma once

#include <mutex>
#include <string>
#include <vector>

#include "../core/config.h"

namespace nc {

// Linux 本机剪切板后端：优先 Wayland (wl-paste/wl-copy)，其次 X11 (xclip/xsel)，
// 无图形会话时回退到客户端本地持久化的内置剪切板缓冲区。
class LocalClipboard {
public:
	explicit LocalClipboard(const Config& config);

	std::string backend_name() const { return active_backend_; }
	std::string available_backends() const;
	bool read(std::string& out);
	bool write(const std::string& text);

	// 供同步循环判断某次变化是否由本客户端写回，避免回环上传
	bool is_recent_write(const std::string& text) const;
	void clear_recent_write();

private:
	enum class Kind { Wayland, X11, Internal };

	const Config& config_;
	std::string fallback_path_;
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
