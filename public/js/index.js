import { getMe } from "../api/user-api.js";
import { getConfig } from "../api/config-api.js";
import { getDevices, getHistory, pushClipboard, deleteClip, clearClips } from "../api/clipboard-api.js";
import { mountUserMenu } from "./user-menu.js";
import { escapeHtml, toast, expireSession } from "./auth-common.js";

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
	mode: "view", // view | compose
	syncing: false, // 读取剪贴板 / 粘贴同步进行中，防止重复推送
};

function handleAuthError(error) {
	if (error && error.status === 401) {
		expireSession();
		return true;
	}
	return false;
}

function pad(n) {
	return String(n).padStart(2, "0");
}

// 本地时间：2026/12/22 14:53:39
function fmtDate(value) {
	const ms = typeof value === "number" ? value * 1000 : new Date(value).getTime();
	if (!Number.isFinite(ms)) return "";
	const d = new Date(ms);
	return `${d.getFullYear()}/${d.getMonth() + 1}/${d.getDate()} ${pad(d.getHours())}:${pad(d.getMinutes())}:${pad(d.getSeconds())}`;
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

function charLabel(content) {
	return `${String(content || "").length} 字`;
}

function currentDevice() {
	return state.devices.find((d) => d.current) || null;
}

function currentDeviceName() {
	return currentDevice()?.device || "网页端";
}

// 只有选中当前登录设备时才允许添加内容，其他设备仅供查看
function isCurrentSelected() {
	const cur = currentDevice();
	return !!cur && state.selectedDevice === cur.device;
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
	// 默认选中当前登录设备：只有当前设备可以添加内容
	const cur = currentDevice();
	if (cur) return cur.device;
	const appDevice = state.devices.find((d) => d.client === "app");
	if (appDevice) return appDevice.device;
	return state.devices[0]?.device || "";
}

function ensureSelection() {
	let next = state.selectedDevice;
	if (!next || !state.devices.some((d) => d.device === next)) next = pickDefaultDevice();
	const changed = next !== state.selectedDevice;
	state.selectedDevice = next;
	if (changed) rememberDevice(next);
	return changed;
}

function renderDevices() {
	$("#deviceCount").textContent = `共 ${state.devices.length} 台设备`;
	const list = $("#deviceList");
	if (state.devices.length === 0) {
		list.innerHTML = '<div class="empty">暂无已登录设备</div>';
		return;
	}
	list.innerHTML = state.devices
		.map((device) => {
			const active = device.device === state.selectedDevice;
			const meta = [
				device.client === "app"
					? "手机 App"
					: device.client === "desktop"
						? "Windows 桌面端"
						: "网页端",
				device.current ? "当前设备" : "",
				`最近登录 ${relativeTime(device.last_login_at)}`,
			]
				.filter(Boolean)
				.join(" · ");
			return `
			<button type="button" class="device-item${active ? " active" : ""}" data-device="${escapeHtml(device.device)}" aria-pressed="${active ? "true" : "false"}">
				<span class="device-name">${escapeHtml(device.device || "未知设备")}</span>
				<span class="device-meta">${escapeHtml(meta)}</span>
			</button>`;
		})
		.join("");
}

function renderHistory() {
	const title = $("#histTitle");
	const meta = $("#histMeta");
	const list = $("#histList");
	const compose = $("#composeInput");
	const pill = $("#countPill");
	const histFoot = $("#histFoot");
	const composeFoot = $("#composeFoot");

	// 添加类入口（新建 / 读取剪贴板）仅对当前登录设备开放
	const canAdd = isCurrentSelected();
	const newBtn = $("#newBtn");
	const readBtn = $("#readClipBtn");
	newBtn.disabled = !canAdd;
	readBtn.disabled = !canAdd;
	newBtn.title = canAdd ? "" : "只能向当前登录设备添加内容";
	readBtn.title = canAdd ? "读取本机剪贴板并同步（也可按 Ctrl+V 粘贴）" : "只能向当前登录设备添加内容";

	if (state.mode === "compose") {
		title.textContent = "新建剪贴板";
		meta.textContent = `来源：网页端 · ${currentDeviceName()}`;
		list.classList.add("hidden");
		compose.classList.remove("hidden");
		pill.classList.remove("hidden");
		pill.textContent = charLabel(compose.value);
		histFoot.classList.add("hidden");
		composeFoot.classList.remove("hidden");
		return;
	}

	compose.classList.add("hidden");
	pill.classList.add("hidden");
	list.classList.remove("hidden");
	histFoot.classList.remove("hidden");
	composeFoot.classList.add("hidden");

	title.textContent = state.selectedDevice ? `${state.selectedDevice} 的剪贴板` : "剪贴板";
	const countLabel = state.hasMore ? `已加载 ${state.items.length} 条记录` : `共 ${state.items.length} 条记录`;
	meta.textContent = state.selectedDevice ? (canAdd ? countLabel : `${countLabel} · 仅查看`) : "";
	$("#clearBtn").disabled = !state.selectedDevice;

	if (!state.selectedDevice) {
		list.innerHTML = `<div class="empty">${state.devices.length ? "请在左侧选择设备" : "暂无已登录设备"}</div>`;
		return;
	}
	if (state.items.length === 0) {
		list.innerHTML = `<div class="empty">${state.loading ? "加载中…" : "该设备暂无剪贴板内容"}</div>`;
		return;
	}

	const cards = state.items
		.map(
			(item) => `
			<div class="hist-card">
				<div class="hist-meta">${escapeHtml(fmtDate(item.created_at))} · ${escapeHtml(charLabel(item.content))}</div>
				<div class="hist-preview">${escapeHtml(item.content)}</div>
				<div class="hist-actions">
					<button type="button" class="text-btn" data-action="copy-item" data-id="${item.id}">复制</button>
					<button type="button" class="text-btn" data-action="export-item" data-id="${item.id}">导出</button>
					<button type="button" class="text-btn danger-text" data-action="delete-item" data-id="${item.id}">删除</button>
				</div>
			</div>`,
		)
		.join("");
	const more = state.hasMore
		? `<button type="button" class="load-more" data-action="load-more"${state.loading ? " disabled" : ""}>${state.loading ? "加载中…" : "加载更多"}</button>`
		: "";
	list.innerHTML = cards + more;
}

function render() {
	renderDevices();
	renderHistory();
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
	state.loading = true;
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

async function reloadAll() {
	if (!(await fetchDevices())) return;
	const changed = ensureSelection();
	renderDevices();
	if (changed) {
		state.requestId += 1;
		state.items = [];
		state.hasMore = false;
		state.loading = false;
		renderHistory();
	}
	await refreshHistory({ quiet: true });
}

function switchDevice(device) {
	if (!device || device === state.selectedDevice) return;
	state.selectedDevice = device;
	state.requestId += 1;
	state.items = [];
	state.hasMore = false;
	state.loading = false;
	rememberDevice(device);
	render();
	refreshHistory({ quiet: true });
}

function startPolling() {
	stopPolling();
	if (state.autoRefresh) {
		state.timer = setInterval(() => {
			if (document.visibilityState === "visible" && state.mode === "view") refreshHistory({ quiet: true });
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

function findItem(id) {
	return state.items.find((i) => String(i.id) === String(id));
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

function exportItem(item) {
	if (!item) return;
	const blob = new Blob([item.content], { type: "text/plain;charset=utf-8" });
	const url = URL.createObjectURL(blob);
	const a = document.createElement("a");
	a.href = url;
	a.download = `ZETAI剪切板-${item.id}.txt`;
	document.body.appendChild(a);
	a.click();
	a.remove();
	URL.revokeObjectURL(url);
	toast("已导出为文本文件", "success");
}

function enterCompose() {
	if (!isCurrentSelected()) {
		toast("只能向当前登录设备添加内容，请先在左侧选择当前设备", "error");
		return;
	}
	state.mode = "compose";
	$("#composeInput").value = "";
	renderHistory();
	$("#composeInput").focus();
}

function exitCompose() {
	state.mode = "view";
	renderHistory();
}

// 推送本机内容（新建保存 / 读取剪贴板 / Ctrl+V 粘贴共用）：
// 推送后刷新设备列表并切到网页端设备，立即看到新记录
async function pushLocalContent(content) {
	const device = currentDeviceName();
	const result = await pushClipboard({ content, source: "web", device });
	// 内容重复时定位到已有记录所属设备，而不是当前设备
	const targetDevice = result.duplicate && result.item?.device ? result.item.device : device;
	await fetchDevices();
	if (state.devices.some((d) => d.device === targetDevice) && targetDevice !== state.selectedDevice) {
		state.selectedDevice = targetDevice;
		state.requestId += 1;
		state.items = [];
		state.hasMore = false;
		rememberDevice(targetDevice);
	}
	await refreshHistory({ quiet: true });
	renderDevices();
	return result;
}

async function saveCompose() {
	const input = $("#composeInput");
	const content = input.value;
	if (!content.trim()) {
		toast("内容不能为空", "error");
		return;
	}
	if (content.length > state.maxContentLength) {
		toast(`内容超过上限 ${state.maxContentLength.toLocaleString()} 字符`, "error");
		return;
	}
	const saveBtn = $("#saveBtn");
	saveBtn.disabled = true;
	try {
		const result = await pushLocalContent(content);
		state.mode = "view";
		renderHistory();
		toast(result.duplicate ? "内容已存在，已为你定位" : "已保存并同步", "success");
	} catch (error) {
		if (handleAuthError(error)) return;
		toast(error.message || "保存失败", "error");
	} finally {
		saveBtn.disabled = false;
	}
}

// 按钮读取本机剪贴板：需要 HTTPS + 用户手势 + 浏览器授权
async function readLocalClipboard() {
	if (state.syncing) return;
	if (!isCurrentSelected()) {
		toast("只能向当前登录设备添加内容，请先在左侧选择当前设备", "error");
		return;
	}
	if (!window.isSecureContext || !navigator.clipboard || typeof navigator.clipboard.readText !== "function") {
		toast("当前环境不支持读取剪贴板，请直接按 Ctrl+V 粘贴", "error");
		return;
	}
	const btn = $("#readClipBtn");
	btn.disabled = true;
	state.syncing = true;
	try {
		const text = await navigator.clipboard.readText();
		if (!text || !text.trim()) {
			toast("剪贴板为空", "error");
			return;
		}
		if (text.length > state.maxContentLength) {
			toast(`内容超过上限 ${state.maxContentLength.toLocaleString()} 字符`, "error");
			return;
		}
		const result = await pushLocalContent(text);
		toast(result.duplicate ? "内容已存在，已为你定位" : "已读取剪贴板并同步", "success");
	} catch (error) {
		if (handleAuthError(error)) return;
		if (error && (error.name === "NotAllowedError" || error.name === "SecurityError")) {
			toast("浏览器拒绝了读取，请允许剪贴板权限，或按 Ctrl+V 粘贴", "error");
		} else {
			toast(error.message || "读取剪贴板失败", "error");
		}
	} finally {
		state.syncing = false;
		btn.disabled = false;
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
	if (action === "refresh") {
		reloadAll();
	} else if (action === "read-clipboard") {
		readLocalClipboard();
	} else if (action === "new") {
		enterCompose();
	} else if (action === "clear") {
		clearAllItems();
	} else if (action === "load-more") {
		loadMore();
	} else if (action === "copy-item") {
		const item = findItem(button.dataset.id);
		if (item) copyText(item.content);
	} else if (action === "export-item") {
		exportItem(findItem(button.dataset.id));
	} else if (action === "delete-item") {
		removeItem(Number(button.dataset.id));
	} else if (action === "cancel-compose") {
		exitCompose();
	} else if (action === "save-compose") {
		saveCompose();
	}
});

document.addEventListener("change", (event) => {
	if (event.target && event.target.id === "autoRefresh") {
		state.autoRefresh = event.target.checked;
		startPolling();
	}
});

document.addEventListener("input", (event) => {
	if (event.target && event.target.id === "composeInput" && state.mode === "compose") {
		$("#countPill").textContent = charLabel(event.target.value);
	}
});

// Ctrl+V 粘贴捕获：视图态下把粘贴内容直接同步上云；
// 输入框 / 编辑态内的粘贴走原生行为，不拦截
document.addEventListener("paste", (event) => {
	if (state.mode !== "view" || state.syncing) return;
	const target = event.target;
	if (target && (target.tagName === "INPUT" || target.tagName === "TEXTAREA" || target.isContentEditable)) return;
	const text = event.clipboardData ? event.clipboardData.getData("text/plain") : "";
	if (!text || !text.trim()) return;
	if (!isCurrentSelected()) {
		toast("只能向当前登录设备添加内容，请先在左侧选择当前设备", "error");
		return;
	}
	event.preventDefault();
	if (text.length > state.maxContentLength) {
		toast(`内容超过上限 ${state.maxContentLength.toLocaleString()} 字符`, "error");
		return;
	}
	state.syncing = true;
	pushLocalContent(text)
		.then((result) => {
			toast(result.duplicate ? "内容已存在，已为你定位" : "已粘贴并同步", "success");
		})
		.catch((error) => {
			if (handleAuthError(error)) return;
			toast(error.message || "同步失败", "error");
		})
		.finally(() => {
			state.syncing = false;
		});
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
		if (error.status === 401) return expireSession();
		toast(error.message || "加载失败", "error");
		return;
	}

	loadConfig();
	if (await fetchDevices()) {
		ensureSelection();
		render();
		await refreshHistory({ quiet: true });
		startPolling();
	}
}

boot();