#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#endif

#include "../core/config.h"
#include "../core/crypto.h"
#include "../core/util.h"
#include "api.h"
#include "clipboard.h"
#include "history_sync.h"
#include "panel.h"
#include "sync.h"

namespace {

std::atomic<bool> g_running{true};
constexpr const char* kVersion = "1.1.0";

void on_signal(int) { g_running.store(false); }

void log_info(const std::string& message) {
	std::fprintf(stderr, "[%s] [INFO] %s\n", nc::iso8601(nc::now_seconds()).c_str(), message.c_str());
	std::fflush(stderr);
}

void sleep_seconds(int seconds) {
	for (int i = 0; i < seconds && g_running.load(); ++i) {
		std::this_thread::sleep_for(std::chrono::seconds(1));
	}
}

// 依次尝试环境变量、deb 安装目录与源码目录中的面板静态资源
std::string resolve_web_root() {
	std::vector<std::string> candidates;
	if (const char* env = std::getenv("NC_WEB_ROOT"); env && *env) candidates.emplace_back(env);
	candidates.emplace_back("/usr/share/net-clipboard/web");
	candidates.emplace_back("web");
	candidates.emplace_back("linux/web");
	for (const std::string& dir : candidates) {
		std::string content;
		if (nc::read_file(dir + "/index.html", content)) return dir;
	}
	return candidates.empty() ? std::string() : candidates.front();
}

}  // namespace

int main(int argc, char** argv) {
	bool once = false;
	std::string system_config;
	for (int i = 1; i < argc; ++i) {
		std::string a = argv[i];
		if (a == "--once") once = true;
		else if (a == "--config" && i + 1 < argc) system_config = argv[++i];
		else if (a == "--help" || a == "-h") {
			std::printf("net-clipboardd %s - Linux 客户端后台同步服务\n\n"
						"用法: net-clipboardd [--config <系统配置路径>] [--once]\n\n"
						"本地 Web 面板默认监听 http://127.0.0.1:8765/\n"
						"（可用 panel_enabled / panel_port 调整；panel_bind=0.0.0.0 可开放局域网访问，\n"
						" 对外监听时需 net-clipboard-cli config panel_token auto 设置访问令牌）\n",
						kVersion);
			return 0;
		} else if (a == "--version" || a == "-v") {
			std::printf("net-clipboardd %s\n", kVersion);
			return 0;
		}
	}
#ifndef _WIN32
	::signal(SIGINT, on_signal);
	::signal(SIGTERM, on_signal);
	::signal(SIGPIPE, SIG_IGN);
#endif

	nc::Config config;
	if (!system_config.empty()) config.system_config_path = system_config;
	config.load();
	nc::LocalClipboard clipboard(config);
	nc::ApiClient api(config.server_url(), config.token);
	nc::SyncEngine sync(config, clipboard, api);
	nc::HistorySync history_sync(config, api);

	log_info("net-clipboardd " + std::string(kVersion) + " 启动，服务器: " + config.server_url());
	log_info("本机剪贴板后端: " + clipboard.backend_name() + "（可用: " +
			 clipboard.available_backends() + "），设备: " + config.effective_device());

	// 后台同步循环与本地 Web 面板共享同一组客户端对象，统一由 state_mu 保护
	std::mutex state_mu;
	std::unique_ptr<nc::PanelServer> panel;
	if (config.panel_enabled) {
		bool exposed = config.panel_bind != "127.0.0.1" && config.panel_bind != "localhost";
		if (exposed && config.panel_token.empty()) {
			config.panel_token = nc::random_token(24);
			if (config.save_user()) {
				log_info("面板监听非回环地址，已自动生成访问令牌（net-clipboard-cli config panel_token 查看）");
			} else {
				log_info("面板访问令牌保存失败，请执行 net-clipboard-cli config panel_token auto");
			}
		}
		panel.reset(new nc::PanelServer(config, clipboard, api, sync, state_mu, resolve_web_root()));
		std::string panel_error;
		if (!panel->start(config.panel_port, &panel_error, config.panel_bind)) {
			log_info("本地 Web 面板启动失败: " + panel_error);
			panel.reset();
		} else {
			log_info("本地 Web 面板: http://" + config.panel_bind + ":" + std::to_string(panel->port()) + "/" +
					 (panel->exposed() ? "（已对外开放，需输入面板访问令牌）" : "（仅本机可访问）"));
		}
	}

	if (config.token.empty()) {
		std::string hint = "尚未登录：请执行 net-clipboard-cli login <用户名> 或 net-clipboard-cli set-server <地址>";
		if (panel) hint += "，或打开 Web 面板 http://127.0.0.1:" + std::to_string(panel->port()) + "/ 登录";
		log_info(hint);
	}

	int heartbeat_every = 6;
	int heartbeat_counter = 0;
	std::string last_status;
	std::string last_history_status;

	while (g_running.load()) {
		int interval = config.poll_interval;
		{
			std::lock_guard<std::mutex> lock(state_mu);
			// 允许 CLI 或 Web 面板修改配置、登录后无需重启服务
			nc::Config fresh;
			if (!system_config.empty()) fresh.system_config_path = system_config;
			fresh.load();
			if (fresh.server_url() != config.server_url()) {
				config.server = fresh.server_url();
				api.set_server(config.server);
				sync.reset_state();
				log_info("服务器地址已变更: " + config.server);
			}
			if (fresh.token != config.token) {
				config.token = fresh.token;
				config.username = fresh.username;
				api.set_token(config.token);
				sync.reset_state();
				log_info(config.token.empty() ? "会话已注销" : "检测到新会话，开始同步");
			}
			config.device = fresh.device;
			config.device_id = fresh.device_id;
			config.poll_interval = fresh.poll_interval;
			config.auto_upload = fresh.auto_upload;
			config.auto_download = fresh.auto_download;
			config.max_content_length = fresh.max_content_length;
			config.backend = fresh.backend;
			config.last_seen_id = fresh.last_seen_id;
			config.history_sync_enabled = fresh.history_sync_enabled;
			config.history_sync_shells = fresh.history_sync_shells;
			interval = config.poll_interval;

			if (!config.token.empty()) {
				++heartbeat_counter;
				if (heartbeat_counter >= heartbeat_every) {
					heartbeat_counter = 0;
					api.heartbeat();
				}
			}
			std::string status;
			sync.tick(&status);
			if (!status.empty() && status != last_status) {
				log_info(status);
				last_status = status;
			}

			// Shell 历史命令自动读取（默认关闭，开启后仅同步新增命令）
			std::string history_status;
			history_sync.tick(&history_status);
			if (!history_status.empty() && history_status != last_history_status) {
				log_info(history_status);
				last_history_status = history_status;
			}
		}
		if (once) break;
		sleep_seconds(interval);
	}
	if (panel) panel->stop();
	log_info("服务已停止");
	return 0;
}
