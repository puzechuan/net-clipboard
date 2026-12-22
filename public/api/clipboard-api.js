import { request } from "./request.js";

// 剪贴板服务：读取最新/历史、推送、删除与清空

export function getLatest(after) {
	const query = after ? `?after=${encodeURIComponent(after)}` : "";
	return request(`/api/clipboard${query}`);
}

export function getHistory({ limit = 20, before } = {}) {
	const params = new URLSearchParams({ limit: String(limit) });
	if (before) params.set("before", String(before));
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

export function clearClips() {
	return request("/api/clipboard", { method: "DELETE" });
}
