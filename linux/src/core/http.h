#pragma once

#include <cstddef>
#include <map>
#include <string>

#include "json.h"

namespace nc {

struct HttpRequest {
	std::string method;
	std::string path;
	std::string query;
	std::string body;
	std::map<std::string, std::string> headers;  // 键统一小写

	std::string header(const std::string& name) const;
	std::string query_param(const std::string& name) const;
	std::string cookie(const std::string& name) const;
	bool wants_token() const;  // X-Client: cli / desktop / app
};

struct HttpResponse {
	int status = 200;
	std::map<std::string, std::string> headers;
	std::string body;

	static HttpResponse json(int status, const Json& data);
	static HttpResponse text(int status, const std::string& body,
							 const std::string& content_type = "text/plain; charset=utf-8");
	static HttpResponse redirect(const std::string& location);
	void set_header(const std::string& name, const std::string& value);
	std::string serialize(bool head = false) const;
};

const char* status_text(int status);
std::string url_decode(const std::string& input);
std::string url_encode(const std::string& input);

// 解析完整 HTTP/1.x 请求（含已按 Content-Length 收齐的 Body）；max_body 为请求体上限
bool parse_http_request(const std::string& raw, HttpRequest& out, std::string* error = nullptr,
						std::size_t max_body = 2 * 1024 * 1024);

// 从已接收的字节中解析 Content-Length；返回是否收到完整头部
bool http_header_complete(const std::string& buffer, std::size_t& header_end,
						  std::size_t& content_length);

}  // namespace nc
