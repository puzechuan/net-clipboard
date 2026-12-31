#include "http.h"

#include <cctype>
#include <cstdlib>
#include <sstream>

namespace nc {
namespace {

std::string lower_copy(const std::string& s) {
	std::string out;
	out.reserve(s.size());
	for (unsigned char c : s) out.push_back(static_cast<char>(std::tolower(c)));
	return out;
}

std::string trim_spaces(const std::string& s) {
	std::size_t a = 0, b = s.size();
	while (a < b && (s[a] == ' ' || s[a] == '\t')) ++a;
	while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t')) --b;
	return s.substr(a, b - a);
}

std::string query_raw_param(const std::string& query, const std::string& name) {
	std::size_t start = 0;
	while (start <= query.size()) {
		std::size_t amp = query.find('&', start);
		std::string part = query.substr(start, amp == std::string::npos ? std::string::npos : amp - start);
		std::size_t eq = part.find('=');
		std::string key = eq == std::string::npos ? part : part.substr(0, eq);
		if (key == name) return eq == std::string::npos ? "" : part.substr(eq + 1);
		if (amp == std::string::npos) break;
		start = amp + 1;
	}
	return "";
}

}  // namespace

std::string url_decode(const std::string& value) {
	std::string out;
	out.reserve(value.size());
	for (std::size_t i = 0; i < value.size(); ++i) {
		char c = value[i];
		if (c == '+') {
			out.push_back(' ');
		} else if (c == '%' && i + 2 < value.size() &&
				   std::isxdigit(static_cast<unsigned char>(value[i + 1])) &&
				   std::isxdigit(static_cast<unsigned char>(value[i + 2]))) {
			char hex[3] = {value[i + 1], value[i + 2], '\0'};
			out.push_back(static_cast<char>(std::strtol(hex, nullptr, 16)));
			i += 2;
		} else {
			out.push_back(c);
		}
	}
	return out;
}

std::string http_status_text(int status) {
	switch (status) {
		case 200: return "OK";
		case 201: return "Created";
		case 204: return "No Content";
		case 400: return "Bad Request";
		case 401: return "Unauthorized";
		case 403: return "Forbidden";
		case 404: return "Not Found";
		case 405: return "Method Not Allowed";
		case 409: return "Conflict";
		case 413: return "Payload Too Large";
		case 500: return "Internal Server Error";
		case 502: return "Bad Gateway";
		case 503: return "Service Unavailable";
		default: return "OK";
	}
}

std::string HttpRequest::header(const std::string& name) const {
	const std::string key = lower_copy(name);
	for (const auto& kv : headers) {
		if (kv.first == key) return kv.second;
	}
	return "";
}

std::string HttpRequest::query_param(const std::string& name) const {
	return url_decode(query_raw_param(query, name));
}

HttpResponse HttpResponse::json(int status, const Json& data) {
	return text(status, data.dump(), "application/json; charset=utf-8");
}

HttpResponse HttpResponse::text(int status, const std::string& body, const std::string& content_type) {
	HttpResponse res;
	res.status = status;
	res.body = body;
	res.set_header("Content-Type", content_type);
	return res;
}

HttpResponse HttpResponse::empty(int status) {
	HttpResponse res;
	res.status = status;
	return res;
}

void HttpResponse::set_header(const std::string& name, const std::string& value) {
	for (auto& kv : headers) {
		if (lower_copy(kv.first) == lower_copy(name)) {
			kv.second = value;
			return;
		}
	}
	headers.emplace_back(name, value);
}

std::string HttpResponse::serialize() const {
	std::ostringstream ss;
	ss << "HTTP/1.1 " << status << " " << http_status_text(status) << "\r\n";
	for (const auto& kv : headers) ss << kv.first << ": " << kv.second << "\r\n";
	ss << "Content-Length: " << body.size() << "\r\n";
	ss << "Connection: close\r\n\r\n";
	ss << body;
	return ss.str();
}

bool parse_http_request(const std::string& raw, HttpRequest& out, std::string* error) {
	out = HttpRequest{};
	std::size_t header_end = raw.find("\r\n\r\n");
	if (header_end == std::string::npos) {
		if (error) *error = "请求头不完整";
		return false;
	}
	std::string head = raw.substr(0, header_end);
	std::string body = raw.substr(header_end + 4);
	std::size_t line_end = head.find("\r\n");
	std::string request_line = line_end == std::string::npos ? head : head.substr(0, line_end);
	{
		std::istringstream ls(request_line);
		std::string target;
		if (!(ls >> out.method >> target >> out.version)) {
			if (error) *error = "请求行格式错误";
			return false;
		}
		if (out.version.rfind("HTTP/1.", 0) != 0) {
			if (error) *error = "不支持的 HTTP 版本";
			return false;
		}
		std::size_t q = target.find('?');
		if (q == std::string::npos) {
			out.path = target;
		} else {
			out.path = target.substr(0, q);
			out.query = target.substr(q + 1);
		}
	}
	std::size_t pos = line_end == std::string::npos ? head.size() : line_end + 2;
	while (pos < head.size()) {
		std::size_t next = head.find("\r\n", pos);
		std::string line = head.substr(pos, next == std::string::npos ? std::string::npos : next - pos);
		if (!line.empty()) {
			std::size_t colon = line.find(':');
			if (colon == std::string::npos) {
				if (error) *error = "请求头格式错误";
				return false;
			}
			std::string key = lower_copy(trim_spaces(line.substr(0, colon)));
			std::string value = trim_spaces(line.substr(colon + 1));
			out.headers.emplace_back(std::move(key), std::move(value));
		}
		if (next == std::string::npos) break;
		pos = next + 2;
	}
	// 只保留 Content-Length 指定的长度，避免多余字节进入正文
	std::size_t content_length = 0;
	std::string cl = out.header("content-length");
	if (!cl.empty()) {
		char* end = nullptr;
		long parsed = std::strtol(cl.c_str(), &end, 10);
		if (end == cl.c_str() || parsed < 0 || parsed > 4 * 1024 * 1024) {
			if (error) *error = "Content-Length 非法";
			return false;
		}
		content_length = static_cast<std::size_t>(parsed);
	}
	if (body.size() < content_length) {
		if (error) *error = "请求体不完整";
		return false;
	}
	out.body = body.substr(0, content_length);
	return true;
}

}  // namespace nc
