#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

#ifndef _WIN32
#include <unistd.h>
#endif

#include "../core/config.h"
#include "../core/util.h"
#include "api.h"
#include "clipboard.h"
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
						"用法: net-clipboardd [--config <系统配置路径>] [--once]\n",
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

	log_info("net-clipboardd " + std::string(kVersion) + " 启动，服务器: " + config.server_url());
	log_info("本机剪贴板后端: " + clipboard.backend_name() + "（可用: " +
			 clipboard.available_backends() + "），设备: " + config.effective_device());
	if (config.token.empty()) {
		log_info("尚未登录：请执行 net-clipboard-cli login <用户名> 或 net-clipboard-cli set-server <地址>");
	}

	int heartbeat_every = 6;
	int heartbeat_counter = 0;
	std::string last_status;

	while (g_running.load()) {
		// 允许 CLI 修改配置或登录后无需重启服务
		nc::Config fresh;
		if (!system_config.empty()) fresh.system_config_path = system_config;
		fresh.load();
		if (fresh.server_url() != config.server_url()) {
			config.server = fresh.server_url();
			api.set_server(config.server);
			log_info("服务器地址已变更: " + config.server);
		}
		if (fresh.token != config.token) {
			config.token = fresh.token;
			config.username = fresh.username;
			api.set_token(config.token);
			log_info(config.token.empty() ? "会话已注销" : "检测到新会话，开始同步");
		}
		config.device = fresh.device;
		config.device_id = fresh.device_id;
		config.poll_interval = fresh.poll_interval;
		config.auto_upload = fresh.auto_upload;
		config.auto_download = fresh.auto_download;
		config.max_content_length = fresh.max_content_length;
		config.backend = fresh.backend;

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
		if (once) break;
		sleep_seconds(config.poll_interval);
	}
	log_info("服务已停止");
	return 0;
}
