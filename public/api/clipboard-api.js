import { request } from "./request.js";

// 剪贴板服务：已登录设备、最新/历史、推送、删除与清空

export function getDevices() {
	return request("/api/clipboard/devices");
}

export function getLatest(after) {
	const query = after ? `?after=${encodeURIComponent(after)}` : "";
	return request(`/api/clipboard${query}`);
}

export function getHistory({ limit = 20, before, device } = {}) {
	const params = new URLSearchParams({ limit: String(limit) });
	if (before) params.set("before", String(before));
	if (device) params.set("device", device);
	return request(`/api/clipboard/history?${params.toString()}`);
}

export function pushClipboard({ content, contentType = "text/plain", source = "web", device, clientId }) {
	return request("/api/clipboard", {
		method: "POST",
		body: { content, contentType, source, device, clientId },
	});
}

export function deleteClip(id) {
	return request(`/api/clipboard?id=${encodeURIComponent(id)}`, { method: "DELETE" });
}

// 传 device 时只清空该设备的记录；不传则清空当前账号全部记录
export function clearClips(device) {
	const query = device ? `?device=${encodeURIComponent(device)}` : "";
	return request(`/api/clipboard${query}`, { method: "DELETE" });
}

// 移除某个已登录会话（令其登录态失效，并在无同名活跃会话时清理剪贴板记录）
export function revokeDeviceSession(id) {
	return request(`/api/console/sessions/${encodeURIComponent(id)}`, { method: "DELETE" });
}
