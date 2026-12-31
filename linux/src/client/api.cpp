#include "api.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifndef _WIN32
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "../core/util.h"

namespace nc {
namespace {

std::string json_field(const Json& obj, const char* key) {
	const Json* v = obj.get(key);
	return v && v->is_string() ? v->as_string() : "";
}

#ifndef _WIN32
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
#endif

}  // namespace

ApiClient::ApiClient(std::string server, std::string token)
	: server_(std::move(server)), token_(std::move(token)) {
	set_server(server_);
}

void ApiClient::set_server(const std::string& server) {
	server_ = trim(server);
	while (!server_.empty() && server_.back() == '/') server_.pop_back();
}

void ApiClient::set_token(const std::string& token) { token_ = trim(token); }

ApiResult ApiClient::request(const std::string& method, const std::string& path,
							 const std::string& query, const Json* body) const {
	ApiResult res;
	if (server_.empty()) {
		res.error = "请先设置服务器地址";
		return res;
	}
#ifdef _WIN32
	(void)method; (void)path; (void)query; (void)body;
	res.error = "Windows 平台请使用 Qt 客户端";
	return res;
#else
	::signal(SIGPIPE, SIG_IGN);
	char tmp_template[] = "/tmp/nc-curl-XXXXXX";
	int tmp_fd = ::mkstemp(tmp_template);
	if (tmp_fd < 0) {
		res.error = "无法创建临时文件";
		return res;
	}
	::close(tmp_fd);
	std::string tmp_path = tmp_template;

	std::string url = server_ + path;
	if (!query.empty()) url += "?" + query;
	std::string payload = body ? body->dump() : "";

	std::vector<std::string> args{
		"curl", "-sS", "--max-time", "20", "--connect-timeout", "10",
		"-L", "--max-redirs", "3", "-o", tmp_path, "-w", "%{http_code}",
		"-X", method,
		"-H", "X-Client: desktop",
		"-H", "Accept: application/json",
		"-H", "User-Agent: net-clipboard-linux/1.1.0",
	};
	if (!token_.empty()) {
		args.push_back("-H");
		args.push_back("Authorization: Bearer " + token_);
	}
	if (body) {
		args.push_back("-H");
		args.push_back("Content-Type: application/json");
		args.push_back("--data-binary");
		args.push_back("@-");
	}
	args.push_back(url);

	int in_pipe[2] = {-1, -1};
	int out_pipe[2] = {-1, -1};
	if (::pipe(in_pipe) != 0) { ::unlink(tmp_path.c_str()); res.error = "管道创建失败"; return res; }
	if (::pipe(out_pipe) != 0) {
		::close(in_pipe[0]); ::close(in_pipe[1]); ::unlink(tmp_path.c_str());
		res.error = "管道创建失败"; return res;
	}
	pid_t pid = ::fork();
	if (pid < 0) {
		::close(in_pipe[0]); ::close(in_pipe[1]);
		::close(out_pipe[0]); ::close(out_pipe[1]);
		::unlink(tmp_path.c_str());
		res.error = "进程创建失败";
		return res;
	}
	if (pid == 0) {
		::signal(SIGPIPE, SIG_DFL);
		::close(in_pipe[1]);
		::close(out_pipe[0]);
		::dup2(in_pipe[0], STDIN_FILENO);
		::close(in_pipe[0]);
		::dup2(out_pipe[1], STDOUT_FILENO);
		::close(out_pipe[1]);
		int devnull = ::open("/dev/null", O_WRONLY);
		if (devnull >= 0) { ::dup2(devnull, STDERR_FILENO); ::close(devnull); }
		std::vector<char*> argv;
		for (const std::string& a : args) argv.push_back(const_cast<char*>(a.c_str()));
		argv.push_back(nullptr);
		::execvp("curl", argv.data());
		::_exit(127);
	}
	::close(in_pipe[0]);
	::close(out_pipe[1]);

	if (body) {
		set_nonblocking(in_pipe[1]);
		std::size_t written = 0;
		int elapsed = 0;
		while (written < payload.size() && elapsed < 10000) {
			struct pollfd pfd{in_pipe[1], POLLOUT, 0};
			int r = ::poll(&pfd, 1, 50);
			if (r > 0 && (pfd.revents & POLLOUT)) {
				ssize_t n = ::write(in_pipe[1], payload.data() + written, payload.size() - written);
				if (n > 0) written += std::size_t(n);
				else if (n < 0 && errno != EAGAIN && errno != EINTR) break;
			} else if (r > 0 && (pfd.revents & POLLERR)) {
				break;
			}
			elapsed += 50;
		}
	}
	::close(in_pipe[1]);

	std::string code_text;
	char buf[64];
	ssize_t n;
	while ((n = ::read(out_pipe[0], buf, sizeof(buf))) > 0) code_text.append(buf, std::size_t(n));
	::close(out_pipe[0]);
	bool child_ok = wait_child(pid, 25000);
	read_file(tmp_path, res.body);
	::unlink(tmp_path.c_str());

	if (!child_ok || code_text.empty()) {
		res.status = 0;
		res.error = "服务器地址无法访问";
		return res;
	}
	res.status = std::atoi(code_text.c_str());
	std::string err;
	if (Json::parse(res.body, res.data, &err)) {
		res.error = json_field(res.data, "error");
	}
	if (!res.ok() && res.error.empty()) {
		res.error = "请求失败（HTTP " + std::to_string(res.status) + "）";
	}
	return res;
#endif
}

ApiResult ApiClient::get_config() const { return request("GET", "/api/config"); }

ApiResult ApiClient::login(const std::string& username, const std::string& password,
						   const std::string& device, const std::string& device_id) const {
	Json body = Json::object();
	body.set("username", Json::string(username));
	body.set("password", Json::string(password));
	if (!device.empty()) body.set("device", Json::string(device));
	if (!device_id.empty()) body.set("deviceId", Json::string(device_id));
	return request("POST", "/api/login", "", &body);
}

ApiResult ApiClient::logout() const { return request("POST", "/api/logout"); }
ApiResult ApiClient::heartbeat() const { return request("POST", "/api/heartbeat"); }
ApiResult ApiClient::me() const { return request("GET", "/api/me"); }

ApiResult ApiClient::latest(int64_t after) const {
	return request("GET", "/api/clipboard", after > 0 ? "after=" + std::to_string(after) : "");
}

ApiResult ApiClient::push(const std::string& content, const std::string& device,
						  const std::string& device_id, const std::string& client_id) const {
	Json body = Json::object();
	body.set("content", Json::string(content));
	body.set("contentType", Json::string("text/plain"));
	body.set("source", Json::string("desktop"));
	if (!device.empty()) body.set("device", Json::string(device));
	if (!device_id.empty()) body.set("deviceId", Json::string(device_id));
	if (!client_id.empty()) body.set("clientId", Json::string(client_id));
	return request("POST", "/api/clipboard", "", &body);
}

ApiResult ApiClient::history(int limit, int64_t before, const std::string& q,
							 const std::string& device, const std::string& device_id) const {
	std::string query = "limit=" + std::to_string(limit > 0 ? (limit > 100 ? 100 : limit) : 20);
	if (before > 0) query += "&before=" + std::to_string(before);
	if (!q.empty()) query += "&q=" + url_encode(q);
	if (!device_id.empty()) query += "&deviceId=" + url_encode(device_id);
	else if (!device.empty()) query += "&device=" + url_encode(device);
	return request("GET", "/api/clipboard/history", query);
}

ApiResult ApiClient::delete_clips(int64_t id, const std::string& device,
								  const std::string& device_id) const {
	std::string query;
	if (id > 0) query = "id=" + std::to_string(id);
	else if (!device_id.empty()) query = "deviceId=" + url_encode(device_id);
	else if (!device.empty()) query = "device=" + url_encode(device);
	return request("DELETE", "/api/clipboard", query);
}

ApiResult ApiClient::devices() const { return request("GET", "/api/clipboard/devices"); }

}  // namespace nc
