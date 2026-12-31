#include "clipboard.h"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>

#ifndef _WIN32
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "../core/util.h"

namespace nc {

LocalClipboard::LocalClipboard(const Config& config) : config_(config) {
	std::size_t slash = config.user_config_path.rfind('/');
	std::string dir = slash == std::string::npos ? ".config/net-clipboard"
												: config.user_config_path.substr(0, slash);
	fallback_path_ = dir + "/fallback.txt";
	const std::string& mode = config.backend;
	bool wayland_ready = has_env("WAYLAND_DISPLAY") && command_exists("wl-paste");
	bool x11_ready = has_env("DISPLAY") && (command_exists("xclip") || command_exists("xsel"));

	if (mode == "wayland" && wayland_ready) {
		active_ = Kind::Wayland;
	} else if (mode == "x11" && x11_ready) {
		active_ = Kind::X11;
	} else if (mode == "internal") {
		active_ = Kind::Internal;
	} else if (mode == "wayland" || mode == "auto") {
		if (wayland_ready) active_ = Kind::Wayland;
		else if (x11_ready) active_ = Kind::X11;
		else active_ = Kind::Internal;
	} else if (mode == "x11") {
		active_ = x11_ready ? Kind::X11 : Kind::Internal;
	} else {
		active_ = Kind::Internal;
	}

	switch (active_) {
		case Kind::Wayland: active_backend_ = "wayland"; break;
		case Kind::X11: active_backend_ = "x11"; break;
		case Kind::Internal: active_backend_ = "internal"; break;
	}
}

bool LocalClipboard::has_env(const char* name) {
	const char* v = std::getenv(name);
	return v && *v;
}

bool LocalClipboard::command_exists(const std::string& name) {
#ifdef _WIN32
	(void)name;
	return false;
#else
	if (name.find('/') != std::string::npos) return ::access(name.c_str(), X_OK) == 0;
	const char* path_env = std::getenv("PATH");
	if (!path_env) return false;
	std::string path(path_env);
	std::size_t start = 0;
	while (start <= path.size()) {
		std::size_t colon = path.find(':', start);
		std::string dir = path.substr(start, colon == std::string::npos ? std::string::npos : colon - start);
		if (dir.empty()) dir = ".";
		std::string full = dir + "/" + name;
		if (::access(full.c_str(), X_OK) == 0) return true;
		if (colon == std::string::npos) break;
		start = colon + 1;
	}
	return false;
#endif
}

#ifndef _WIN32
namespace {

void set_nonblocking(int fd) {
	int flags = ::fcntl(fd, F_GETFL, 0);
	if (flags >= 0) ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

bool wait_child(pid_t pid, int timeout_ms) {
	int elapsed = 0;
	while (elapsed < timeout_ms) {
		int status = 0;
		pid_t r = ::waitpid(pid, &status, WNOHANG);
		if (r == pid) return WIFEXITED(status) && WEXITSTATUS(status) == 0;
		if (r < 0 && errno == EINTR) continue;
		if (r < 0) return false;
		::poll(nullptr, 0, 50);
		elapsed += 50;
	}
	::kill(pid, SIGKILL);
	::waitpid(pid, nullptr, 0);
	return false;
}

}  // namespace
#endif

bool LocalClipboard::run_capture(const std::vector<std::string>& args, std::string& out,
								 int timeout_ms) {
#ifdef _WIN32
	(void)args; (void)out; (void)timeout_ms;
	return false;
#else
	if (args.empty()) return false;
	int pipefd[2];
	if (::pipe(pipefd) != 0) return false;
	pid_t pid = ::fork();
	if (pid < 0) {
		::close(pipefd[0]);
		::close(pipefd[1]);
		return false;
	}
	if (pid == 0) {
		::signal(SIGPIPE, SIG_DFL);
		::close(pipefd[0]);
		::dup2(pipefd[1], STDOUT_FILENO);
		::close(pipefd[1]);
		int devnull = ::open("/dev/null", O_WRONLY);
		if (devnull >= 0) {
			::dup2(devnull, STDERR_FILENO);
			::close(devnull);
		}
		std::vector<char*> argv;
		for (const std::string& a : args) argv.push_back(const_cast<char*>(a.c_str()));
		argv.push_back(nullptr);
		::execvp(argv[0], argv.data());
		::_exit(127);
	}
	::close(pipefd[1]);
	set_nonblocking(pipefd[0]);
	out.clear();
	char buf[4096];
	int elapsed = 0;
	bool eof = false;
	while (elapsed < timeout_ms) {
		struct pollfd pfd{pipefd[0], POLLIN, 0};
		int r = ::poll(&pfd, 1, 50);
		if (r > 0 && (pfd.revents & (POLLIN | POLLHUP))) {
			ssize_t n = ::read(pipefd[0], buf, sizeof(buf));
			if (n > 0) out.append(buf, std::size_t(n));
			else if (n == 0) { eof = true; break; }
			else if (errno != EAGAIN && errno != EINTR) break;
		} else if (r < 0 && errno != EINTR) {
			break;
		}
		elapsed += 50;
	}
	::close(pipefd[0]);
	if (!eof) {
		::kill(pid, SIGKILL);
		::waitpid(pid, nullptr, 0);
		return false;
	}
	return wait_child(pid, 1000);
#endif
}

bool LocalClipboard::run_feed(const std::vector<std::string>& args, const std::string& input,
							  int timeout_ms) {
#ifdef _WIN32
	(void)args; (void)input; (void)timeout_ms;
	return false;
#else
	if (args.empty()) return false;
	int in_pipe[2];
	if (::pipe(in_pipe) != 0) return false;
	pid_t pid = ::fork();
	if (pid < 0) {
		::close(in_pipe[0]);
		::close(in_pipe[1]);
		return false;
	}
	if (pid == 0) {
		::signal(SIGPIPE, SIG_DFL);
		::close(in_pipe[1]);
		::dup2(in_pipe[0], STDIN_FILENO);
		::close(in_pipe[0]);
		int devnull = ::open("/dev/null", O_WRONLY);
		if (devnull >= 0) {
			::dup2(devnull, STDOUT_FILENO);
			::dup2(devnull, STDERR_FILENO);
			::close(devnull);
		}
		std::vector<char*> argv;
		for (const std::string& a : args) argv.push_back(const_cast<char*>(a.c_str()));
		argv.push_back(nullptr);
		::execvp(argv[0], argv.data());
		::_exit(127);
	}
	::close(in_pipe[0]);
	set_nonblocking(in_pipe[1]);
	std::size_t written = 0;
	int elapsed = 0;
	while (written < input.size() && elapsed < timeout_ms) {
		struct pollfd pfd{in_pipe[1], POLLOUT, 0};
		int r = ::poll(&pfd, 1, 50);
		if (r > 0 && (pfd.revents & POLLOUT)) {
			ssize_t n = ::write(in_pipe[1], input.data() + written, input.size() - written);
			if (n > 0) written += std::size_t(n);
			else if (n < 0 && errno != EAGAIN && errno != EINTR) break;
		} else if (r < 0 && errno != EINTR) {
			break;
		}
		elapsed += 50;
	}
	::close(in_pipe[1]);
	bool ok = wait_child(pid, 1000);
	return ok && written == input.size();
#endif
}

bool LocalClipboard::read_wayland(std::string& out) {
	return run_capture({"wl-paste", "--no-newline"}, out, 2000);
}

bool LocalClipboard::write_wayland(const std::string& text) {
	return run_feed({"wl-copy"}, text, 3000);
}

bool LocalClipboard::read_x11(std::string& out) {
	if (command_exists("xclip")) {
		if (run_capture({"xclip", "-selection", "clipboard", "-o"}, out, 2000)) return true;
	}
	if (command_exists("xsel")) {
		return run_capture({"xsel", "--clipboard", "--output"}, out, 2000);
	}
	return false;
}

bool LocalClipboard::write_x11(const std::string& text) {
	if (command_exists("xclip")) {
		if (run_feed({"xclip", "-selection", "clipboard", "-i"}, text, 3000)) return true;
	}
	if (command_exists("xsel")) {
		return run_feed({"xsel", "--clipboard", "--input"}, text, 3000);
	}
	return false;
}

std::string LocalClipboard::available_backends() const {
	std::string list;
	if (has_env("WAYLAND_DISPLAY") && command_exists("wl-paste")) list += "wayland,";
	if (has_env("DISPLAY") && (command_exists("xclip") || command_exists("xsel"))) list += "x11,";
	list += "internal";
	return list;
}

bool LocalClipboard::read(std::string& out) {
	std::string value;
	bool ok = false;
	switch (active_) {
		case Kind::Wayland: ok = read_wayland(value); break;
		case Kind::X11: ok = read_x11(value); break;
		case Kind::Internal: ok = true; break;
	}
	if (!ok || value.empty()) {
		// 外部剪贴板为空或读取失败时返回客户端内置缓冲区
		if (!read_file(fallback_path_, out)) out.clear();
	} else {
		out = value;
	}
	if (out.size() > std::size_t(config_.max_content_length)) {
		out.resize(std::size_t(config_.max_content_length));
	}
	return true;
}

bool LocalClipboard::write(const std::string& text) {
	bool ok = false;
	switch (active_) {
		case Kind::Wayland: ok = write_wayland(text); break;
		case Kind::X11: ok = write_x11(text); break;
		case Kind::Internal: ok = true; break;
	}
	std::size_t slash = fallback_path_.rfind('/');
	if (slash != std::string::npos) make_dirs(fallback_path_.substr(0, slash));
	if (!write_file_atomic(fallback_path_, text)) return false;
#ifndef _WIN32
	::chmod(fallback_path_.c_str(), 0600);
#endif
	if (!ok && active_ != Kind::Internal) {
		// 图形剪贴板写入失败（如会话断开）时至少更新内置缓冲区
		return false;
	}
	{
		std::lock_guard<std::mutex> lock(recent_mu_);
		last_written_ = text;
	}
	return true;
}

bool LocalClipboard::is_recent_write(const std::string& text) const {
	std::lock_guard<std::mutex> lock(recent_mu_);
	return !last_written_.empty() && last_written_ == text;
}

void LocalClipboard::clear_recent_write() {
	std::lock_guard<std::mutex> lock(recent_mu_);
	last_written_.clear();
}

}  // namespace nc
