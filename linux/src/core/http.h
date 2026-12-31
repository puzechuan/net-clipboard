#pragma once

#include <string>
#include <utility>
#include <vector>

#include "json.h"

namespace nc {

// 轻量 HTTP/1.x 请求与响应：供 Linux 客户端本地 Web 面板使用。
struct HttpRequest {
	std::string method;
	std::string path;   // 路径部分，不含查询串，例如 /api/history
	std::string query;  // 原始查询串，例如 limit=10&q=%E4%B8%AD
	std::string version;
	std::vector<std::pair<std::string, std::string>> headers;  // 键统一转为小写
	std::string body;

	// 大小写不敏感读取请求头，返回空串表示不存在
	std::string header(const std::string& name) const;
	// 读取查询参数并按 URL 规则解码，返回空串表示不存在
	std::string query_param(const std::string& name) const;
};

struct HttpResponse {
	int status = 200;
	std::vector<std::pair<std::string, std::string>> headers;
	std::string body;

	static HttpResponse json(int status, const Json& data);
	static HttpResponse text(int status, const std::string& body, const std::string& content_type);
	static HttpResponse empty(int status);

	void set_header(const std::string& name, const std::string& value);
	std::string serialize() const;
};

std::string url_decode(const std::string& value);
std::string http_status_text(int status);

// 解析完整的 HTTP/1.x 请求文本（请求行 + 头部 + 已读全的正文）
bool parse_http_request(const std::string& raw, HttpRequest& out, std::string* error = nullptr);

}  // namespace nc
