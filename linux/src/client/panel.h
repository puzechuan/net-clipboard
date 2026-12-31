#pragma once

#include <atomic>
#include <mutex>
#include <string>
#include <thread>

#include "../core/config.h"
#include "../core/http.h"
#include "api.h"
#include "clipboard.h"
#include "sync.h"

namespace nc {

// Linux 客户端本地 Web 面板：默认仅监听 127.0.0.1，也可通过配置 panel_bind
// 开放到局域网/指定网卡（此时所有 /api/* 均需额外的 X-NC-Panel-Token 访问令牌）。
// 提供登录、本机剪贴板读写、云端历史、已登录设备与客户端配置管理页面；
// 发起云端的请求仍使用 X-Client: linux 标识，与终端命令共享同一份配置和同步引擎。
class PanelServer {
public:
	PanelServer(Config& config, LocalClipboard& clipboard, ApiClient& api, SyncEngine& sync,
				std::mutex& mutex, std::string web_root);
	~PanelServer();

	PanelServer(const PanelServer&) = delete;
	PanelServer& operator=(const PanelServer&) = delete;

	// 绑定 bind_addr:port 并启动后台线程；port 为 0 时由系统分配端口。
	// bind_addr 为 127.0.0.1 时仅本机可访问；其他 IPv4 地址视为对外暴露，需要访问令牌。
	bool start(int port, std::string* error = nullptr, const std::string& bind_addr = "127.0.0.1");
	void stop();
	int port() const { return port_; }
	bool exposed() const { return exposed_; }
	const std::string& bind_addr() const { return bind_addr_; }

	// 处理单个 HTTP 请求（供服务循环与单元测试直接调用）
	HttpResponse handle(const HttpRequest& req);

private:
	void serve_loop();
	void handle_client(int fd);
	bool host_allowed(const HttpRequest& req) const;
	HttpResponse route_static(const HttpRequest& req);
	HttpResponse route_api(const HttpRequest& req);

	HttpResponse api_status(const HttpRequest& req);
	HttpResponse api_login(const HttpRequest& req);
	HttpResponse api_logout();
	HttpResponse api_set_server(const HttpRequest& req);
	HttpResponse api_config_get();
	HttpResponse api_config_set(const HttpRequest& req);
	HttpResponse api_clipboard_get();
	HttpResponse api_clipboard_push(const HttpRequest& req);
	HttpResponse api_clipboard_local(const HttpRequest& req);
	HttpResponse api_clipboard_sync();
	HttpResponse api_clipboard_pull();
	HttpResponse api_history_get(const HttpRequest& req);
	HttpResponse api_history_delete(const HttpRequest& req);
	HttpResponse api_devices();

	Config& config_;
	LocalClipboard& clipboard_;
	ApiClient& api_;
	SyncEngine& sync_;
	std::mutex& mu_;
	std::string web_root_;

	int listen_fd_ = -1;
	int port_ = 0;
	std::string bind_addr_ = "127.0.0.1";
	bool exposed_ = false;
	std::atomic<bool> running_{false};
	std::thread thread_;
};

}  // namespace nc
