#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace nc {

// 一条 Shell 历史命令
struct ShellHistoryEntry {
	std::string command;
	int64_t timestamp = 0;
};

// 一个待监听的历史文件及对应的 Shell 类型
struct ShellHistorySource {
	std::string shell;  // bash | zsh | fish
	std::string path;
};

// 解析各类 Shell 历史文件内容（均支持多行命令与时间戳）
std::vector<ShellHistoryEntry> parse_bash_history(const std::string& content);
std::vector<ShellHistoryEntry> parse_zsh_history(const std::string& content);
std::vector<ShellHistoryEntry> parse_fish_history(const std::string& content);
std::vector<ShellHistoryEntry> parse_shell_history(const std::string& shell, const std::string& content);

// 按配置的 Shell 列表（如 "bash,zsh,fish"，空或 "auto" 表示全部）发现本机历史文件路径。
// 返回的路径不一定已存在，调用方需自行处理文件缺失。
std::vector<ShellHistorySource> discover_shell_history(const std::string& shells);

// 归一化 Shell 列表（小写、去空白、去重），无效项被忽略；结果为空时回退为全部
std::string normalize_shell_list(const std::string& shells);

// FNV-1a 64 位指纹（十六进制），用于命令去重
std::string command_fingerprint(const std::string& command);

}  // namespace nc
