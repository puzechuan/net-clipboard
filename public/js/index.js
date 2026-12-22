import { getMe } from "../api/user-api.js";
import { getConfig } from "../api/config-api.js";
import { getDevices, getHistory, deleteClip, clearClips } from "../api/clipboard-api.js";
import { mountUserMenu } from "./user-menu.js";
import { escapeHtml, toast } from "./auth-common.js";

const $ = (selector) => document.querySelector(selector);
const REFRESH_MS = 5000;
const SELECTED_KEY = "nc_selected_device";

const state = {
	user: null,
	devices: [],
	selectedDevice: "",
	items: [],
	hasMore: false,
	loading: false,
	autoRefresh: true,
	timer: null,
	requestId: 0,
	maxContentLength: 100000,
};

function loginUrl() {
	return `/login?next=${encodeURIComponent(location.pathname)}`;
}

function goLogin() {
	location.replace(loginUrl());
}

function handleAuthError(error) {
	if (error && error.status === 401) {
		goLogin();
		return true;
	}
	return false;
}

function relativeTime(value) {
	const ms = typeof value === "number" ? value * 1000 : new Date(value).getTime();
	if (!Number.isFinite(ms)) return "";
	const diff = Date.now() - ms;
	if (diff < 60000) return "刚刚";
	if (diff < 3600000) return `${Math.floor(diff / 60000)} 分钟前`;
	if (diff < 86400000) return `${Math.floor(diff / 3600000)} 小时前`;
	return `${Math.floor(diff / 86400000)} 天前`;
}

function rememberDevice(device) {
	try {
		if (device) sessionStorage.setItem(SELECTED_KEY, device);
		else sessionStorage.removeItem(SELECTED_KEY);
	} catch {
		/* 无法访问 sessionStorage 时忽略 */
	}
}

function savedDevice() {
	try {
		return sessionStorage.getItem(SELECTED_KEY) || "";
	} catch {
		return "";
	}
}

function pickDefaultDevice() {
	const saved = savedDevice();
	if (saved && state.devices.some((d) => d.device === saved)) return saved;
	// 优先选择手机 App 设备，避免默认停在当前浏览器设备上看到空列表
	const appDevice = state.devices.find((d) => d.client === "app");
	if (appDevice) return appDevice.device;
	return state.devices[0]?.device || "";
}

function updateHistoryTitle() {
	$("#historyTitle").textContent = state.selectedDevice
		? `${state.selectedDevice} 的剪贴板`
		: "剪贴板";
	$("#clearBtn").disabled = !state.selectedDevice;
	$("#refreshBtn").disabled = !state.selectedDevice;
}

function renderDevices() {
	const list = $("#deviceList");
	if (state.devices.length === 0) {
		list.innerHTML = '<div class="empty">暂无已登录设备</div>';
		return;
	}

	list.innerHTML = state.devices
		.map((device) => {
			const active = device.device === state.selectedDevice;
			const tags = [
				device.client === "app" ? "App" : "网页端",
				device.current ? "当前设备" : "",
			]
				.filter(Boolean)
				.map((tag) => `<span class="device-tag">${escapeHtml(tag)}</span>`)
				.join("");
			return `
			<button type="button" class="device-item${active ? " active" : ""}" data-device="${escapeHtml(device.device)}" aria-pressed="${active ? "true" : "false"}">
				<span class="device-name">${escapeHtml(device.device || "未知设备")}</span>
				<span class="device-meta">
					<span class="device-dot"></span>
					${tags}
					<span>最近登录 ${escapeHtml(relativeTime(device.last_login_at))}</span>
				</span>
			</button>`;
		})
		.join("");
}

function renderHistory() {
	const list = $("#historyList");
	const loadMore = $("#loadMoreBtn");

	if (!state.selectedDevice) {
		list.innerHTML = `<div class="empty">${state.devices.length ? "请在左侧选择设备" : "暂无已登录设备"}</div>`;
		loadMore.classList.add("hidden");
		return;
	}

	if (state.items.length === 0 && !state.loading) {
		list.innerHTML = '<div class="empty">该设备暂无剪贴板内容</div>';
	} else {
		list.innerHTML = state.items
			.map(
				(item) => `
				<div class="history-item">
					<div class="history-head">
						<span class="clip-badge">${escapeHtml(item.content_type || "text/plain")}</span>
						<span>${escapeHtml([item.device || item.source, relativeTime(item.created_at)].filter(Boolean).join(" · "))}</span>
					</div>
					<div class="history-preview">${escapeHtml(item.content)}</div>
					<div class="history-actions">
						<button type="button" class="btn small" data-action="copy-item" data-id="${item.id}">复制</button>
						<button type="button" class="btn small danger" data-action="delete-item" data-id="${item.id}">删除</button>
					</div>
				</div>`,
			)
			.join("");
	}

	loadMore.classList.toggle("hidden", !state.hasMore);
	loadMore.disabled = state.loading;
	loadMore.textContent = state.loading ? "加载中…" : "加载更多";
}

async function fetchDevices() {
	try {
		const result = await getDevices();
		state.devices = result.devices || [];
		return true;
	} catch (error) {
		if (handleAuthError(error)) return false;
		toast(error.message || "加载设备失败", "error");
		return false;
	}
}

function ensureSelection() {
	let next = state.selectedDevice;
	if (!next || !state.devices.some((d) => d.device === next)) next = pickDefaultDevice();
	const changed = next !== state.selectedDevice;
	state.selectedDevice = next;
	if (changed) rememberDevice(next);
	return changed;
}

async function refreshHistory({ quiet = false } = {}) {
	const device = state.selectedDevice;
	if (!device) {
		state.items = [];
		state.hasMore = false;
		state.loading = false;
		renderHistory();
		return;
	}

	const requestId = ++state.requestId;
	try {
		const history = await getHistory({ limit: 20, device });
		if (requestId !== state.requestId || device !== state.selectedDevice) return;
		state.items = history.items;
		state.hasMore = history.hasMore;
		state.loading = false;
		renderHistory();
	} catch (error) {
		if (handleAuthError(error)) return;
		if (requestId !== state.requestId) return;
		state.loading = false;
		renderHistory();
		if (!quiet) toast(error.message || "加载失败", "error");
	}
}

async function reloadDevices() {
	if (!(await fetchDevices())) return;
	const changed = ensureSelection();
	renderDevices();
	updateHistoryTitle();
	if (changed) {
		state.requestId += 1;
		state.items = [];
		state.hasMore = false;
		state.loading = false;
		renderHistory();
	}
	if (state.selectedDevice) await refreshHistory({ quiet: true });
}

function switchDevice(device) {
	if (!device || device === state.selectedDevice) return;
	state.selectedDevice = device;
	state.requestId += 1;
	state.items = [];
	state.hasMore = false;
	state.loading = false;
	rememberDevice(device);
	renderDevices();
	updateHistoryTitle();
	renderHistory();
	refreshHistory({ quiet: true });
}

function startPolling() {
	stopPolling();
	if (state.autoRefresh) {
		state.timer = setInterval(() => {
			if (document.visibilityState === "visible") refreshHistory({ quiet: true });
		}, REFRESH_MS);
	}
}

function stopPolling() {
	if (state.timer) clearInterval(state.timer);
	state.timer = null;
}

async function copyText(text) {
	if (!text) return;
	try {
		await navigator.clipboard.writeText(text);
		toast("已复制到剪贴板", "success");
	} catch {
		const textarea = document.createElement("textarea");
		textarea.value = text;
		document.body.appendChild(textarea);
		textarea.select();
		document.execCommand("copy");
		textarea.remove();
		toast("已复制到剪贴板", "success");
	}
}

async function loadMore() {
	const device = state.selectedDevice;
	if (!device || state.loading || !state.hasMore || state.items.length === 0) return;
	state.loading = true;
	renderHistory();
	try {
		const before = state.items[state.items.length - 1].id;
		const result = await getHistory({ limit: 20, before, device });
		if (device !== state.selectedDevice) return;
		state.items = state.items.concat(result.items);
		state.hasMore = result.hasMore;
	} catch (error) {
		if (handleAuthError(error)) return;
		toast(error.message || "加载失败", "error");
	}
	if (device === state.selectedDevice) {
		state.loading = false;
		renderHistory();
	}
}

async function removeItem(id) {
	try {
		await deleteClip(id);
		toast("已删除", "success");
		await refreshHistory({ quiet: true });
	} catch (error) {
		if (handleAuthError(error)) return;
		toast(error.message || "删除失败", "error");
	}
}

async function clearAllItems() {
	const device = state.selectedDevice;
	if (!device) {
		toast("请先在左侧选择设备", "error");
		return;
	}
	if (!confirm(`确定清空设备「${device}」的全部剪贴板记录吗？此操作不可撤销。`)) return;
	try {
		const result = await clearClips(device);
		toast(`已清空 ${result.deleted} 条记录`, "success");
		await refreshHistory({ quiet: true });
	} catch (error) {
		if (handleAuthError(error)) return;
		toast(error.message || "清空失败", "error");
	}
}

async function loadConfig() {
	try {
		const config = await getConfig();
		if (Number.isInteger(config.max_content_length) && config.max_content_length > 0) {
			state.maxContentLength = config.max_content_length;
		}
	} catch {
		/* 取不到配置时使用默认值 */
	}
	$("#limitHint").textContent =
		`在左侧选择已登录的设备，查看该设备同步的剪贴板内容 · 单条上限 ${state.maxContentLength.toLocaleString()} 字符`;
}

document.addEventListener("click", (event) => {
	const deviceButton = event.target.closest(".device-item");
	if (deviceButton) {
		switchDevice(deviceButton.dataset.device || "");
		return;
	}

	const button = event.target.closest("[data-action]");
	if (!button) return;
	const action = button.dataset.action;
	if (action === "refresh-devices") {
		reloadDevices();
	} else if (action === "refresh") {
		refreshHistory();
	} else if (action === "clear") {
		clearAllItems();
	} else if (action === "load-more") {
		loadMore();
	} else if (action === "copy-item") {
		const item = state.items.find((i) => String(i.id) === button.dataset.id);
		if (item) copyText(item.content);
	} else if (action === "delete-item") {
		removeItem(Number(button.dataset.id));
	}
});

document.addEventListener("change", (event) => {
	if (event.target && event.target.id === "autoRefresh") {
		state.autoRefresh = event.target.checked;
		startPolling();
	}
});

async function boot() {
	try {
		const { user } = await getMe();
		state.user = user;
		mountUserMenu($("#account"), user, {
			items: [{ label: "控制台", href: "/console" }],
			redirect: "/login",
		});
	} catch (error) {
		if (error.status === 401) return goLogin();
		toast(error.message || "加载失败", "error");
		return;
	}

	loadConfig();
	if (await fetchDevices()) {
		ensureSelection();
		renderDevices();
		updateHistoryTitle();
		renderHistory();
		if (state.selectedDevice) await refreshHistory({ quiet: true });
		startPolling();
	}
}

boot();
