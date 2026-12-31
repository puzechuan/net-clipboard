#pragma once

#include "../core/config.h"
#include "../core/http.h"
#include "../core/store.h"
#include "clipboard.h"

namespace nc {

// 业务路由层：登录鉴权、本机剪贴板读写与历史、用户管理、静态页面放行策略。
class ApiHandler {
public:
	ApiHandler(Store& store, LocalClipboard& clipboard, const Config& config);

	HttpResponse handle(const HttpRequest& req);

private:
	Store& store_;
	LocalClipboard& clipboard_;
	const Config& config_;

	HttpResponse handle_api(const HttpRequest& req, const std::string& path);
	HttpResponse handle_page(const HttpRequest& req, const std::string& path, bool logged_in);
	HttpResponse serve_static(const std::string& asset_path, bool head);

	static Json public_user(const User& u);
	static Json public_clip(const ClipItem& c);
	static HttpResponse error(int status, const std::string& message);
	static bool parse_json_body(const HttpRequest& req, Json& out);
	std::string cookie_header(const std::string& token, int max_age, const HttpRequest& req) const;
};

}  // namespace nc
