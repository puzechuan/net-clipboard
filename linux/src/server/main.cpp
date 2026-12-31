#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>

#include "../core/config.h"
#include "../core/http.h"
#include "../core/store.h"
#include "../core/util.h"
#include "api.h"
#include "clipboard.h"

namespace {

std::atomic<bool> g_running{true};
std::mutex g_clients_mu;
std::condition_variable g_clients_cv;
int g_active_clients = 0;
constexpr const char* kVersion = "1.0.0";

struct ClientGuard {
	ClientGuard() {
		std::lock_guard<std::mutex> lock(g_clients_mu);
		++g_active_clients;
	}
	~ClientGuard() {
		{
			std::lock_guard<std::mutex> lock(g_clients_mu);
			--g_active_clients;
		}
		g_clients_cv.notify_all();
	}
};

void on_signal(int) { g_running.store(false); }

void log_line(const char* level, const std::string& message) {
	std::fprintf(stderr, "[%s] [%s] %s\n", nc::iso8601(nc::now_seconds()).c_str(), level, message.c_str());
	std::fflush(stderr);
}

void print_help() {
	std::cout << "net-clipboardd - ZETAI 剪切板 Linux 本机服务 v" << kVersion << "\n\n"
			  << "用法:\n"
			  << "  net-clipboardd [选项]\n\n"
			  << "选项:\n"
			  << "  --config <路径>    配置文件路径（默认 /etc/net-clipboard.conf）\n"
			  << "  --foreground       前台运行（systemd 使用）\n"
			  << "  --check-config     校验配置与数据目录后退出\n"
			  << "  -v, --version      显示版本\n"
			  << "  -h, --help         显示帮助\n\n"
			  << "环境变量: NC_HOST, NC_PORT, NC_DATA_DIR, NC_WEB_DIR, NC_BACKEND,\n"
			  << "          NC_POLL_INTERVAL, NC_MAX_CONTENT_LENGTH, NC_INIT_KEY_SHA256,\n"
			  << "          NC_DEVICE_NAME\n";
}

bool send_all(int fd, const std::string& data) {
	std::size_t sent = 0;
	while (sent < data.size()) {
		ssize_t n = ::send(fd, data.data() + sent, data.size() - sent, MSG_NOSIGNAL);
		if (n < 0) {
			if (errno == EINTR) continue;
			return false;
		}
		if (n == 0) return false;
		sent += std::size_t(n);
	}
	return true;
}

void handle_client(int fd, nc::ApiHandler* handler) {
	ClientGuard guard;
	constexpr std::size_t kMaxHeader = 16 * 1024;
	constexpr std::size_t kMaxRequest = 2 * 1024 * 1024;
	std::string buffer;
	char chunk[8192];
	while (g_running.load()) {
		std::size_t header_end = 0, content_length = 0;
		if (!nc::http_header_complete(buffer, header_end, content_length)) {
			if (buffer.size() > kMaxHeader) {
				send_all(fd, nc::HttpResponse::text(431, "请求头过大").serialize());
				break;
			}
			ssize_t n = ::recv(fd, chunk, sizeof(chunk), 0);
			if (n < 0) {
				if (errno == EINTR) continue;
				break;
			}
			if (n == 0) break;
			buffer.append(chunk, std::size_t(n));
			continue;
		}
		if (header_end + content_length > kMaxRequest) {
			send_all(fd, nc::HttpResponse::json(413, nc::Json(nc::Json::object().set("error", nc::Json::string("请求体过大")))).serialize());
			break;
		}
		while (buffer.size() < header_end + content_length) {
			ssize_t n = ::recv(fd, chunk, sizeof(chunk), 0);
			if (n < 0) {
				if (errno == EINTR) continue;
				return;
			}
			if (n == 0) return;
			buffer.append(chunk, std::size_t(n));
		}
		std::string raw = buffer.substr(0, header_end + content_length);
		buffer.erase(0, header_end + content_length);

		nc::HttpRequest req;
		std::string parse_error;
		if (!nc::parse_http_request(raw, req, &parse_error, kMaxRequest)) {
			send_all(fd, nc::HttpResponse::text(400, "Bad Request").serialize());
			break;
		}
		nc::HttpResponse resp = handler->handle(req);
		if (!send_all(fd, resp.serialize(req.method == "HEAD"))) break;
	}
	::close(fd);
}

int create_listener(const std::string& host, int port) {
	addrinfo hints{};
	hints.ai_family = AF_UNSPEC;
	hints.ai_socktype = SOCK_STREAM;
	hints.ai_flags = AI_PASSIVE;
	addrinfo* result = nullptr;
	std::string service = std::to_string(port);
	int rc = ::getaddrinfo(host.c_str(), service.c_str(), &hints, &result);
	if (rc != 0) {
		log_line("ERROR", std::string("地址解析失败: ") + gai_strerror(rc));
		return -1;
	}
	int fd = -1;
	for (addrinfo* ai = result; ai; ai = ai->ai_next) {
		fd = ::socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
		if (fd < 0) continue;
		int yes = 1;
		::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
		if (::bind(fd, ai->ai_addr, ai->ai_addrlen) == 0 && ::listen(fd, 64) == 0) break;
		::close(fd);
		fd = -1;
	}
	::freeaddrinfo(result);
	return fd;
}

void watcher_loop(nc::Store& store, nc::LocalClipboard& clipboard, const nc::Config& config,
				  const std::string& device_name) {
	while (g_running.load()) {
		std::string current;
		clipboard.read(current);
		if (!current.empty() && !clipboard.is_recent_write(current)) {
			nc::ClipItem latest;
			if (!store.latest_clip(latest) || latest.content != current) {
				store.add_clip(current, "system", device_name);
			}
		}
		clipboard.clear_recent_write();
		for (int i = 0; i < config.poll_interval * 10 && g_running.load(); ++i) {
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
		}
	}
}

}  // namespace

int main(int argc, char** argv) {
	std::string config_path = "/etc/net-clipboard.conf";
	bool check_only = false;
	for (int i = 1; i < argc; ++i) {
		std::string arg = argv[i];
		if (arg == "--help" || arg == "-h") {
			print_help();
			return 0;
		}
		if (arg == "--version" || arg == "-v") {
			std::cout << "net-clipboardd " << kVersion << "\n";
			return 0;
		}
		if (arg == "--foreground") continue;
		if (arg == "--check-config") { check_only = true; continue; }
		if (arg == "--config" && i + 1 < argc) { config_path = argv[++i]; continue; }
		std::fprintf(stderr, "未知参数: %s（使用 --help 查看用法）\n", arg.c_str());
		return 2;
	}

	nc::Config config;
	std::string error;
	if (!config.load(config_path, &error)) {
		log_line("ERROR", error);
		return 1;
	}
	if (config.device_name.empty()) {
		char host[256] = {};
		if (::gethostname(host, sizeof(host) - 1) == 0) config.device_name = host;
		if (config.device_name.empty()) config.device_name = "Linux 主机";
	}
	nc::Store store;
	if (!store.open(config.data_dir, &error, config.init_key_sha256.empty())) {
		log_line("ERROR", error);
		return 1;
	}
	if (!config.init_key_sha256.empty()) {
		store.set_init_key_sha256(config.init_key_sha256);
	}
	nc::LocalClipboard clipboard(config, store);

	if (check_only) {
		std::cout << "配置正常\n"
				  << "  监听地址: " << config.server_url() << "\n"
				  << "  数据目录: " << config.data_dir << "\n"
				  << "  静态目录: " << config.web_dir << "\n"
				  << "  剪切板后端: " << clipboard.backend_name() << " (" << clipboard.available_backends() << ")\n"
				  << "  已初始化: " << (store.initialized() ? "是" : "否") << "\n"
				  << "  初始化密钥文件: " << config.data_dir << "/init.key\n";
		return 0;
	}

	struct sigaction sa{};
	sa.sa_handler = on_signal;
	sigemptyset(&sa.sa_mask);
	::sigaction(SIGTERM, &sa, nullptr);
	::sigaction(SIGINT, &sa, nullptr);
	::signal(SIGPIPE, SIG_IGN);

	int listen_fd = create_listener(config.host, config.port);
	if (listen_fd < 0) return 1;

	log_line("INFO", "net-clipboardd " + std::string(kVersion) + " 启动，监听 " + config.server_url());
	log_line("INFO", "剪切板后端: " + clipboard.backend_name() + "（可用: " + clipboard.available_backends() + "）");
	if (!store.initialized()) {
		log_line("INFO", "尚未初始化：初始化密钥位于 " + config.data_dir +
							 "/init.key（0600），可在 /init 页面或执行 net-clipboard-cli init 创建管理员");
	}

	std::thread watcher(watcher_loop, std::ref(store), std::ref(clipboard), std::ref(config),
						std::cref(config.device_name));
	nc::ApiHandler handler(store, clipboard, config);

	while (g_running.load()) {
		struct pollfd pfd{listen_fd, POLLIN, 0};
		int r = ::poll(&pfd, 1, 200);
		if (r < 0) {
			if (errno == EINTR) continue;
			log_line("ERROR", "poll 失败");
			break;
		}
		if (r == 0) continue;
		int client_fd = ::accept(listen_fd, nullptr, nullptr);
		if (client_fd < 0) {
			if (errno == EINTR || errno == EAGAIN) continue;
			continue;
		}
		struct timeval tv{15, 0};
		::setsockopt(client_fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
		::setsockopt(client_fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
		int nodelay = 1;
		::setsockopt(client_fd, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));
		{
			std::lock_guard<std::mutex> lock(g_clients_mu);
			++g_active_clients;
		}
		std::thread(handle_client, client_fd, &handler).detach();
	}
	::close(listen_fd);
	g_running.store(false);
	{
		std::unique_lock<std::mutex> lock(g_clients_mu);
		g_clients_cv.wait_for(lock, std::chrono::seconds(3),
							  [] { return g_active_clients == 0; });
	}
	watcher.join();
	log_line("INFO", "服务已停止");
	return 0;
}
