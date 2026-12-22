import { request } from "./request.js";

// 用户服务：注册、登录、会话查询、退出、改密

export function register({ username, password }) {
	return request("/api/register", {
		method: "POST",
		body: { username, password },
	});
}

export function login({ username, password }) {
	return request("/api/login", {
		method: "POST",
		body: { username, password },
	});
}

export function getMe() {
	return request("/api/me");
}

export function logout() {
	return request("/api/logout", { method: "POST" });
}

export function changePassword({ currentPassword, newPassword }) {
	return request("/api/me/password", {
		method: "POST",
		body: { currentPassword, newPassword },
	});
}
