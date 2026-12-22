import { request } from "./request.js";

// 控制台服务：用户管理、已登录设备管理、系统设置

export function getUsers() {
	return request("/api/console/users");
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

export function getSessions() {
	return request("/api/console/sessions");
}

export function revokeSession(id) {
	return request(`/api/console/sessions/${encodeURIComponent(id)}`, {
		method: "DELETE",
	});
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
