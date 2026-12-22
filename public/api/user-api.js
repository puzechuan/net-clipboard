import { request } from "./request.js";

// 用户服务：系统初始化、邮箱验证码、注册、登录、会话查询、退出、改密

export function getInitStatus() {
	return request("/api/init/status");
}

export function initAdmin({ username, password, initKey }) {
	return request("/api/init", {
		method: "POST",
		body: { username, password, initKey },
	});
}

export function sendEmailCode({ email, purpose = "register" }) {
	return request("/api/email-code", {
		method: "POST",
		body: { email, purpose },
	});
}

export function register({ username, email, code, password }) {
	return request("/api/register", {
		method: "POST",
		body: { username, email, code, password },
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
