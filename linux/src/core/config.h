#pragma once

#include <string>

namespace nc {

struct Config {
	std::string host = "127.0.0.1";
	int port = 8765;
	std::string data_dir = "/var/lib/net-clipboard";
	std::string web_dir = "/usr/share/net-clipboard/web";
	std::string backend = "auto";  // auto | wayland | x11 | internal
	int poll_interval = 2;         // 本机剪切板轮询间隔（秒）
	int max_content_length = 100000;
	std::string init_key_sha256;   // 可选：配置初始化密钥的 SHA-256 摘要
	std::string device_name;       // 可选：本机展示名，默认取主机名
	std::string config_path = "/etc/net-clipboard.conf";
	bool foreground = false;

	// 读取 key=value 配置文件（不存在时视为默认配置），随后应用 NC_* 环境变量覆盖
	bool load(const std::string& path, std::string* error = nullptr);
	void apply_env();
	std::string server_url() const;
};

}  // namespace nc
