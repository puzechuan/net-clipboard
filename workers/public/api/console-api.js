import { request } from "./request.js";

// 控制台服务：用户管理、已登录设备管理、系统设置

function pageQuery({ page = 1, pageSize = 10 } = {}) {
	const params = new URLSearchParams({
		page: String(page),
		page_size: String(pageSize),
	});
	return `?${params.toString()}`;
}

export function getUsers(options) {
	return request(`/api/console/users${pageQuery(options)}`);
}

export function updateUser(id, body) {
	return request(`/api/console/users/${encodeURIComponent(id)}`, {
		method: "PATCH",
		body,
	});
}

export function deleteUser(id) {
	return request(`/api/console/users/${encodeURIComponent(id)}`, {
		method: "DELETE",
	});
}

export function getSessions(options) {
	return request(`/api/console/sessions${pageQuery(options)}`);
}

export function revokeSession(id) {
	return request(`/api/console/sessions/${encodeURIComponent(id)}`, {
		method: "DELETE",
	});
}

// 移除当前账号除当前设备外的全部设备（管理员为全局除当前设备外全部会话）
export function revokeOtherSessions() {
	return request("/api/console/sessions", { method: "DELETE" });
}

export function getConsoleSettings() {
	return request("/api/console/settings");
}

export function updateConsoleSettings(body) {
	return request("/api/console/settings", {
		method: "PUT",
		body,
	});
}
