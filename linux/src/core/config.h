#pragma once

#include <cstdint>
#include <string>

namespace nc {

// Linux 客户端配置：系统默认值 + 用户级设置 + 环境变量覆盖。
// 用户配置以 JSON 保存于 ~/.config/net-clipboard/config.json（0600），
// 与 Windows 桌面端一样支持自定义服务器地址、设备名与会话令牌。
struct Config {
	std::string server = "https://clipboard.zetai.site";
	std::string system_config_path = "/etc/net-clipboard.conf";
	std::string user_config_path;
	std::string token;
	std::string username;
	std::string device;
	std::string device_id;
	std::string fallback_clipboard;
	std::string backend = "auto";  // auto | wayland | x11 | internal
	int poll_interval = 5;
	bool auto_upload = true;
	bool auto_download = true;
	int max_content_length = 100000;
	int64_t last_seen_id = 0;
	// 本地 Web 面板（修改监听地址或端口后需重启 net-clipboardd）
	// panel_bind 默认仅监听本机回环 127.0.0.1；设为 0.0.0.0 可开放给局域网访问，
	// 此时必须提供 panel_token 才能调用面板接口。
	bool panel_enabled = true;
	int panel_port = 8765;
	std::string panel_bind = "127.0.0.1";
	std::string panel_token;
	// Shell 历史命令自动同步（默认关闭，仅上传开启后新增的命令）
	bool history_sync_enabled = false;
	std::string history_sync_shells = "bash,zsh,fish";

	Config();

	// 依次载入系统配置、用户配置与 NC_SERVER / NC_TOKEN 环境变量
	void load();
	// 将用户级配置原子写入 user_config_path，权限 0600
	bool save_user() const;

	std::string server_url() const;
	std::string effective_device() const;
	static std::string default_device_name();

private:
	static std::string default_user_config_path();
};

}  // namespace nc
