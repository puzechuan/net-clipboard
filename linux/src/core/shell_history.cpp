#include "shell_history.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstdio>

#include "util.h"

namespace nc {
namespace {

std::string lower_copy(const std::string& s) {
	std::string out;
	out.reserve(s.size());
	for (unsigned char c : s) out.push_back(static_cast<char>(std::tolower(c)));
	return out;
}

bool ends_with_backslash(const std::string& s) {
	return !s.empty() && s.back() == '\\';
}

// 以 "\n" 切分，去掉行尾的 "\r"（Windows 换行兼容）
std::vector<std::string> split_lines(const std::string& content) {
	std::vector<std::string> lines;
	std::size_t start = 0;
	while (start <= content.size()) {
		std::size_t nl = content.find('\n', start);
		std::string line =
			nl == std::string::npos ? content.substr(start) : content.substr(start, nl - start);
		if (!line.empty() && line.back() == '\r') line.pop_back();
		lines.push_back(line);
		if (nl == std::string::npos) break;
		start = nl + 1;
	}
	return lines;
}

std::string env_or_empty(const char* name) {
	const char* v = std::getenv(name);
	return v && *v ? std::string(v) : std::string();
}

std::string home_dir() {
	std::string home = env_or_empty("HOME");
	return home.empty() ? std::string(".") : home;
}

// 展开 ~/ 与 $HOME/ 前缀
std::string expand_home(std::string path, const std::string& home) {
	if (path == "~") return home;
	if (path.rfind("~/", 0) == 0) return home + path.substr(1);
	if (path.rfind("$HOME/", 0) == 0) return home + path.substr(5);
	if (path.rfind("${HOME}/", 0) == 0) return home + path.substr(7);
	return path;
}

// 从 ~/.zshrc 中简单提取 HISTFILE=... 设置
std::string zsh_histfile_from_rc(const std::string& home) {
	std::string rc;
	if (!read_file(home + "/.zshrc", rc)) return "";
	for (const std::string& raw : split_lines(rc)) {
		std::string line = trim(raw);
		if (line.rfind("HISTFILE=", 0) != 0) continue;
		std::string value = trim(line.substr(9));
		if (!value.empty() && value.front() == '"' && value.back() == '"' && value.size() >= 2) {
			value = value.substr(1, value.size() - 2);
		} else if (!value.empty() && value.front() == '\'' && value.back() == '\'' && value.size() >= 2) {
			value = value.substr(1, value.size() - 2);
		}
		if (value.empty()) continue;
		return expand_home(value, home);
	}
	return "";
}

}  // namespace

std::vector<ShellHistoryEntry> parse_bash_history(const std::string& content) {
	std::vector<ShellHistoryEntry> out;
	std::string pending;
	int64_t pending_ts = 0;
	bool has_pending = false;
	for (const std::string& line : split_lines(content)) {
		std::string body = line;
		if (!has_pending) {
			// HISTTIMEFORMAT 记录的时间戳行：`#1699999999`
			if (body.size() > 1 && body[0] == '#') {
				bool digits = true;
				for (std::size_t i = 1; i < body.size(); ++i) {
					if (!std::isdigit(static_cast<unsigned char>(body[i]))) {
						digits = false;
						break;
					}
				}
				if (digits) {
					pending_ts = std::atoll(body.c_str() + 1);
					continue;
				}
			}
			if (trim(body).empty()) continue;
			pending = body;
			has_pending = true;
		} else {
			pending += "\n" + body;
		}
		// 行尾反斜杠表示命令跨行
		if (ends_with_backslash(pending)) {
			pending.pop_back();
			continue;
		}
		std::string cmd = trim(pending);
		if (!cmd.empty()) out.push_back({cmd, pending_ts});
		pending.clear();
		pending_ts = 0;
		has_pending = false;
	}
	if (has_pending) {
		std::string cmd = trim(pending);
		if (!cmd.empty()) out.push_back({cmd, pending_ts});
	}
	return out;
}

std::vector<ShellHistoryEntry> parse_zsh_history(const std::string& content) {
	std::vector<ShellHistoryEntry> out;
	std::vector<std::string> lines = split_lines(content);
	for (std::size_t i = 0; i < lines.size(); ++i) {
		std::string line = lines[i];
		if (trim(line).empty()) continue;
		int64_t ts = 0;
		std::string cmd = line;
		// zsh 扩展历史格式：`: <开始时间>:<耗时>;<命令>`（命令内部换行以 "\<换行>" 转义）
		if (line.size() > 2 && line[0] == ':' && line[1] == ' ') {
			std::size_t colon = line.find(':', 2);
			std::size_t semi = line.find(';', 2);
			if (colon != std::string::npos && semi != std::string::npos && semi > colon) {
				std::string begin = line.substr(2, colon - 2);
				bool digits = !begin.empty();
				for (char c : begin) {
					if (!std::isdigit(static_cast<unsigned char>(c))) {
						digits = false;
						break;
					}
				}
				if (digits) {
					ts = std::atoll(begin.c_str());
					cmd = line.substr(semi + 1);
					// 行内可能包含续行转义，先去掉元数据前缀，再拼接后续物理行
					std::size_t cursor = i + 1;
					while (ends_with_backslash(cmd) && cursor < lines.size()) {
						cmd.pop_back();
						cmd += "\n" + lines[cursor];
						++cursor;
					}
					i = cursor - 1;
					std::string trimmed = trim(cmd);
					if (!trimmed.empty()) out.push_back({trimmed, ts});
					continue;
				}
			}
		}
		// 无扩展格式：纯命令文本，同样处理续行
		std::size_t cursor = i + 1;
		while (ends_with_backslash(cmd) && cursor < lines.size()) {
			cmd.pop_back();
			cmd += "\n" + lines[cursor];
			++cursor;
		}
		i = cursor - 1;
		std::string trimmed = trim(cmd);
		if (!trimmed.empty()) out.push_back({trimmed, 0});
	}
	return out;
}

namespace {

// fish 历史转义：\\ -> \，\n -> 换行
std::string unescape_fish(const std::string& s) {
	std::string out;
	out.reserve(s.size());
	for (std::size_t i = 0; i < s.size(); ++i) {
		if (s[i] == '\\' && i + 1 < s.size()) {
			char n = s[i + 1];
			if (n == 'n') {
				out.push_back('\n');
				++i;
				continue;
			}
			if (n == '\\') {
				out.push_back('\\');
				++i;
				continue;
			}
		}
		out.push_back(s[i]);
	}
	return out;
}

}  // namespace

std::vector<ShellHistoryEntry> parse_fish_history(const std::string& content) {
	std::vector<ShellHistoryEntry> out;
	bool has_pending = false;
	ShellHistoryEntry pending;
	for (const std::string& raw : split_lines(content)) {
		std::string line = raw;
		if (line.rfind("- cmd: ", 0) == 0) {
			if (has_pending) {
				std::string cmd = trim(pending.command);
				if (!cmd.empty()) out.push_back({cmd, pending.timestamp});
			}
			pending.command = unescape_fish(line.substr(7));
			pending.timestamp = 0;
			has_pending = true;
			continue;
		}
		if (!has_pending) continue;
		std::string trimmed = trim(line);
		if (trimmed.rfind("when:", 0) == 0) {
			pending.timestamp = std::atoll(trim(trimmed.substr(5)).c_str());
		}
	}
	if (has_pending) {
		std::string cmd = trim(pending.command);
		if (!cmd.empty()) out.push_back({cmd, pending.timestamp});
	}
	return out;
}

std::vector<ShellHistoryEntry> parse_shell_history(const std::string& shell, const std::string& content) {
	if (shell == "bash") return parse_bash_history(content);
	if (shell == "zsh") return parse_zsh_history(content);
	if (shell == "fish") return parse_fish_history(content);
	return {};
}

std::string normalize_shell_list(const std::string& shells) {
	std::string lowered = lower_copy(trim(shells));
	if (lowered.empty() || lowered == "auto" || lowered == "all") return "bash,zsh,fish";
	bool has_bash = false, has_zsh = false, has_fish = false;
	std::size_t start = 0;
	while (start <= lowered.size()) {
		std::size_t comma = lowered.find(',', start);
		std::string item = trim(lowered.substr(start, comma == std::string::npos ? std::string::npos : comma - start));
		if (item == "auto" || item == "all") return "bash,zsh,fish";
		if (item == "bash") has_bash = true;
		else if (item == "zsh") has_zsh = true;
		else if (item == "fish") has_fish = true;
		if (comma == std::string::npos) break;
		start = comma + 1;
	}
	// 统一按 bash,zsh,fish 的固定顺序输出
	std::string out;
	if (has_bash) out += "bash";
	if (has_zsh) out += (out.empty() ? "" : ","), out += "zsh";
	if (has_fish) out += (out.empty() ? "" : ","), out += "fish";
	if (out.empty()) return "bash,zsh,fish";
	return out;
}

std::vector<ShellHistorySource> discover_shell_history(const std::string& shells) {
	std::string list = normalize_shell_list(shells);
	std::string home = home_dir();
	std::string histfile_env = env_or_empty("HISTFILE");
	std::string xdg_data = env_or_empty("XDG_DATA_HOME");
	std::vector<ShellHistorySource> out;
	auto enabled = [&list](const std::string& name) {
		return ("," + list + ",").find("," + name + ",") != std::string::npos;
	};
	if (enabled("bash")) {
		std::string path = !histfile_env.empty() ? histfile_env : home + "/.bash_history";
		out.push_back({"bash", expand_home(path, home)});
	}
	if (enabled("zsh")) {
		std::string path = !histfile_env.empty() ? histfile_env : zsh_histfile_from_rc(home);
		if (path.empty()) path = home + "/.zsh_history";
		out.push_back({"zsh", expand_home(path, home)});
	}
	if (enabled("fish")) {
		std::string base = !xdg_data.empty() ? xdg_data : home + "/.local/share";
		while (!base.empty() && base.back() == '/') base.pop_back();
		out.push_back({"fish", base + "/fish/fish_history"});
	}
	return out;
}

std::string command_fingerprint(const std::string& command) {
	std::uint64_t hash = 1469598103934665603ULL;
	for (unsigned char c : command) {
		hash ^= c;
		hash *= 1099511628211ULL;
	}
	char buf[17] = {};
	std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(hash));
	return std::string(buf);
}

}  // namespace nc
