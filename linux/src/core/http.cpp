#include "http.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <ctime>
#include <sstream>

namespace nc {
namespace {

std::string trim(const std::string& s) {
	std::size_t a = 0, b = s.size();
	while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
	while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
	return s.substr(a, b - a);
}

std::string to_lower(std::string s) {
	for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
	return s;
}

int hex_value(char c) {
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	return -1;
}

}  // namespace

std::string url_decode(const std::string& input) {
	std::string out;
	out.reserve(input.size());
	for (std::size_t i = 0; i < input.size(); ++i) {
		if (input[i] == '+') {
			out.push_back(' ');
		} else if (input[i] == '%' && i + 2 < input.size()) {
			int hi = hex_value(input[i + 1]);
			int lo = hex_value(input[i + 2]);
			if (hi >= 0 && lo >= 0) {
				out.push_back(char((hi << 4) | lo));
				i += 2;
			} else {
				out.push_back('%');
			}
		} else {
			out.push_back(input[i]);
		}
	}
	return out;
}

std::string url_encode(const std::string& input) {
	static const char* hex = "0123456789ABCDEF";
	std::string out;
	out.reserve(input.size());
	for (unsigned char c : input) {
		if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
			c == '-' || c == '_' || c == '.' || c == '~') {
			out.push_back(char(c));
		} else {
			out.push_back('%');
			out.push_back(hex[c >> 4]);
			out.push_back(hex[c & 0x0f]);
		}
	}
	return out;
}

std::string HttpRequest::header(const std::string& name) const {
	auto it = headers.find(to_lower(name));
	return it == headers.end() ? "" : it->second;
}

std::string HttpRequest::query_param(const std::string& name) const {
	if (query.empty()) return "";
	std::size_t pos = 0;
	while (pos <= query.size()) {
		std::size_t amp = query.find('&', pos);
		std::string part = query.substr(pos, amp == std::string::npos ? std::string::npos : amp - pos);
		std::size_t eq = part.find('=');
		std::string key = url_decode(eq == std::string::npos ? part : part.substr(0, eq));
		if (key == name) return eq == std::string::npos ? "" : url_decode(part.substr(eq + 1));
		if (amp == std::string::npos) break;
		pos = amp + 1;
	}
	return "";
}

std::string HttpRequest::cookie(const std::string& name) const {
	std::string raw = header("cookie");
	std::size_t pos = 0;
	while (pos <= raw.size()) {
		std::size_t semi = raw.find(';', pos);
		std::string part = trim(raw.substr(pos, semi == std::string::npos ? std::string::npos : semi - pos));
		std::size_t eq = part.find('=');
		if (eq != std::string::npos && trim(part.substr(0, eq)) == name) {
			return url_decode(trim(part.substr(eq + 1)));
		}
		if (semi == std::string::npos) break;
		pos = semi + 1;
	}
	return "";
}

bool HttpRequest::wants_token() const {
	std::string client = to_lower(header("x-client"));
	return client == "cli" || client == "desktop" || client == "app";
}

const char* status_text(int status) {
	switch (status) {
		case 200: return "OK";
		case 201: return "Created";
		case 204: return "No Content";
		case 301: return "Moved Permanently";
		case 302: return "Found";
		case 304: return "Not Modified";
		case 400: return "Bad Request";
		case 401: return "Unauthorized";
		case 403: return "Forbidden";
		case 404: return "Not Found";
		case 405: return "Method Not Allowed";
		case 409: return "Conflict";
		case 413: return "Payload Too Large";
		case 429: return "Too Many Requests";
		case 500: return "Internal Server Error";
		case 503: return "Service Unavailable";
		default: return "Unknown";
	}
}

HttpResponse HttpResponse::json(int status, const Json& data) {
	HttpResponse r;
	r.status = status;
	r.body = data.dump();
	r.set_header("Content-Type", "application/json; charset=utf-8");
	r.set_header("Cache-Control", "no-store");
	return r;
}

HttpResponse HttpResponse::text(int status, const std::string& body,
								const std::string& content_type) {
	HttpResponse r;
	r.status = status;
	r.body = body;
	r.set_header("Content-Type", content_type);
	return r;
}

HttpResponse HttpResponse::redirect(const std::string& location) {
	HttpResponse r;
	r.status = 302;
	r.set_header("Location", location);
	r.set_header("Cache-Control", "no-store");
	r.body = "Found";
	return r;
}

void HttpResponse::set_header(const std::string& name, const std::string& value) {
	headers[name] = value;
}

std::string HttpResponse::serialize(bool head) const {
	std::ostringstream oss;
	oss << "HTTP/1.1 " << status << ' ' << status_text(status) << "\r\n";
	bool has_length = false;
	for (const auto& kv : headers) {
		if (to_lower(kv.first) == "content-length") has_length = true;
		oss << kv.first << ": " << kv.second << "\r\n";
	}
	if (!has_length) oss << "Content-Length: " << body.size() << "\r\n";
	oss << "Connection: close\r\n";
	// 安全的默认响应头
	if (!headers.count("X-Content-Type-Options")) oss << "X-Content-Type-Options: nosniff\r\n";
	oss << "\r\n";
	if (!head) oss << body;
	return oss.str();
}

bool http_header_complete(const std::string& buffer, std::size_t& header_end,
						  std::size_t& content_length) {
	std::size_t pos = buffer.find("\r\n\r\n");
	std::size_t sep = 4;
	if (pos == std::string::npos) {
		pos = buffer.find("\n\n");
		sep = 2;
	}
	if (pos == std::string::npos) return false;
	header_end = pos + sep;
	content_length = 0;
	std::size_t line_start = 0;
	while (line_start < pos) {
		std::size_t line_end = buffer.find('\n', line_start);
		if (line_end == std::string::npos || line_end > pos) line_end = pos;
		std::string line = buffer.substr(line_start, line_end - line_start);
		if (!line.empty() && line.back() == '\r') line.pop_back();
		std::size_t colon = line.find(':');
		if (colon != std::string::npos) {
			std::string key = to_lower(trim(line.substr(0, colon)));
			if (key == "content-length") {
				std::string value = trim(line.substr(colon + 1));
				long long n = -1;
				try {
					n = std::stoll(value);
				} catch (...) {
					return false;
				}
				if (n < 0) return false;
				content_length = std::size_t(n);
			}
		}
		line_start = line_end + 1;
	}
	return true;
}

bool parse_http_request(const std::string& raw, HttpRequest& out, std::string* error,
						std::size_t max_body) {
	std::size_t header_end = 0, content_length = 0;
	if (!http_header_complete(raw, header_end, content_length)) {
		if (error) *error = "HTTP 头部不完整";
		return false;
	}
	if (content_length > max_body) {
		if (error) *error = "请求体超过上限";
		return false;
	}
	if (raw.size() - header_end < content_length) {
		if (error) *error = "请求体不完整";
		return false;
	}
	out = HttpRequest();
	out.body = raw.substr(header_end, content_length);

	std::size_t line_start = 0;
	std::size_t first_end = raw.find('\n');
	if (first_end == std::string::npos || first_end > header_end) {
		if (error) *error = "请求行缺失";
		return false;
	}
	std::string request_line = raw.substr(0, first_end);
	if (!request_line.empty() && request_line.back() == '\r') request_line.pop_back();
	{
		std::istringstream iss(request_line);
		std::string version;
		if (!(iss >> out.method >> out.path >> version) ||
			(version != "HTTP/1.1" && version != "HTTP/1.0")) {
			if (error) *error = "非法请求行";
			return false;
		}
	}
	// 绝对 URI（代理场景）取 path 部分
	if (out.path.rfind("http://", 0) == 0 || out.path.rfind("https://", 0) == 0) {
		std::size_t scheme_end = out.path.find("://") + 3;
		std::size_t slash = out.path.find('/', scheme_end);
		out.path = slash == std::string::npos ? "/" : out.path.substr(slash);
	}
	std::size_t qmark = out.path.find('?');
	if (qmark != std::string::npos) {
		out.query = out.path.substr(qmark + 1);
		out.path = out.path.substr(0, qmark);
	}
	if (out.path.empty()) out.path = "/";

	line_start = first_end + 1;
	while (line_start < header_end) {
		std::size_t line_end = raw.find('\n', line_start);
		if (line_end == std::string::npos || line_end > header_end) line_end = header_end;
		std::string line = raw.substr(line_start, line_end - line_start);
		if (!line.empty() && line.back() == '\r') line.pop_back();
		std::size_t colon = line.find(':');
		if (colon != std::string::npos) {
			std::string key = to_lower(trim(line.substr(0, colon)));
			std::string value = trim(line.substr(colon + 1));
			auto it = out.headers.find(key);
			if (it == out.headers.end()) out.headers[key] = value;
			else it->second += ", " + value;
		}
		line_start = line_end + 1;
	}
	return true;
}

}  // namespace nc
