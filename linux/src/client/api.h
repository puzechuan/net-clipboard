#pragma once

#include <cstdint>
#include <string>

#include "../core/json.h"

namespace nc {

struct ApiResult {
	int status = 0;               // HTTP 状态码；0 表示网络层失败
	std::string body;             // 原始响应体
	Json data;                    // 解析后的 JSON（非 JSON 时为 null）
	std::string error;            // 错误信息
	bool ok() const { return status >= 200 && status < 300; }
};

// 通过系统 curl 访问 Cloudflare 服务端 API（HTTP / HTTPS）。
// 以 X-Client: linux 标识 Linux 客户端，登录后用 Authorization: Bearer <token> 鉴权。
class ApiClient {
public:
	ApiClient(std::string server, std::string token = "");

	void set_server(const std::string& server);
	void set_token(const std::string& token);
	const std::string& server() const { return server_; }

	ApiResult request(const std::string& method, const std::string& path,
					  const std::string& query = "", const Json* body = nullptr) const;

	ApiResult get_config() const;
	ApiResult login(const std::string& username, const std::string& password,
					const std::string& device, const std::string& device_id) const;
	ApiResult logout() const;
	ApiResult heartbeat() const;
	ApiResult me() const;
	ApiResult latest(int64_t after = 0) const;
	ApiResult push(const std::string& content, const std::string& device,
				   const std::string& device_id, const std::string& client_id) const;
	ApiResult history(int limit = 20, int64_t before = 0, const std::string& q = "",
					  const std::string& device = "", const std::string& device_id = "") const;
	ApiResult delete_clips(int64_t id = 0, const std::string& device = "",
						   const std::string& device_id = "") const;
	ApiResult devices() const;

private:
	std::string server_;
	std::string token_;
};

}  // namespace nc
