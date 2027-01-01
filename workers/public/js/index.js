import { getMe, registerDevice } from "../api/user-api.js";
import { getConfig } from "../api/config-api.js";
import {
	getDevices,
	getHistory,
	pushClipboard,
	deleteClip,
	clearClips,
	revokeDeviceSession,
} from "../api/clipboard-api.js";
import { mountUserMenu } from "./user-menu.js";
import { startHeartbeat } from "./heartbeat.js";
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
	currentSessionId: "", // 当前会话 id，移除设备时用于排除自己
	menuDevice: "", // 右键菜单当前针对的设备（设备 key）
};

// 设备唯一键：优先 device_id，旧会话无 device_id 时回退设备名
function deviceKey(device) {
	return device?.device_id ? `id:${device.device_id}` : `name:${device?.device || ""}`;
}

function selectedDevice() {
	return state.devices.find((d) => deviceKey(d) === state.selectedDevice) || null;
}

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
	return !!cur && state.selectedDevice === deviceKey(cur);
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
	if (saved && state.devices.some((d) => deviceKey(d) === saved)) return saved;
	// 默认选中当前登录设备：只有当前设备可以添加内容
	const cur = currentDevice();
	if (cur) return deviceKey(cur);
	const appDevice = state.devices.find((d) => d.client === "app");
	if (appDevice) return deviceKey(appDevice);
	return state.devices[0] ? deviceKey(state.devices[0]) : "";
}

function ensureSelection() {
	let next = state.selectedDevice;
	if (!next || !state.devices.some((d) => deviceKey(d) === next)) next = pickDefaultDevice();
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
			const key = deviceKey(device);
			const active = key === state.selectedDevice;
			const meta = [
				device.client === "app"
					? "手机 App"
					: device.client === "desktop"
						? "Windows 桌面端"
						: device.client === "linux"
							? "Linux 客户端"
							: "网页端",
				device.current ? "当前设备" : "",
				`最近登录 ${relativeTime(device.last_login_at)}`,
			]
				.filter(Boolean)
				.join(" · ");
			return `
			<button type="button" class="device-item${active ? " active" : ""}" data-device="${escapeHtml(key)}" aria-pressed="${active ? "true" : "false"}">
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

	// 添加类入口（新建 / 读取剪贴板）仅在选中当前登录设备时显示
	const canAdd = isCurrentSelected();
	const newBtn = $("#newBtn");
	const readBtn = $("#readClipBtn");
	newBtn.classList.toggle("hidden", !canAdd);
	readBtn.classList.toggle("hidden", !canAdd);
	readBtn.title = "读取本机剪贴板并同步（也可按 Ctrl+V 粘贴）";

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

	const selected = selectedDevice();
	title.textContent = selected ? `${selected.device} 的剪贴板` : "剪贴板";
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
		state.currentSessionId = result.current_session_id || "";
		return true;
	} catch (error) {
		if (handleAuthError(error)) return false;
		toast(error.message || "加载设备失败", "error");
		return false;
	}
}

async function refreshHistory({ quiet = false } = {}) {
	const device = state.selectedDevice;
	const selected = selectedDevice();
	if (!device || !selected) {
		state.items = [];
		state.hasMore = false;
		state.loading = false;
		renderHistory();
		return;
	}

	const requestId = ++state.requestId;
	state.loading = true;
	try {
		const history = await getHistory({
			limit: 20,
			device: selected.device,
			deviceId: selected.device_id,
		});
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

// 设备右键菜单：列出该设备名下除当前会话外的所有会话 id
function removableSessions(device) {
	const ids = Array.isArray(device?.session_ids) ? device.session_ids : [];
	return ids.filter((id) => id !== state.currentSessionId);
}

function closeDeviceMenu() {
	$("#deviceMenu").classList.add("hidden");
	state.menuDevice = "";
}

function openDeviceMenu(event, deviceButton) {
	event.preventDefault();
	const key = deviceButton.dataset.device || "";
	const device = state.devices.find((d) => deviceKey(d) === key);
	if (!device) return;
	state.menuDevice = key;

	const menu = $("#deviceMenu");
	const removeBtn = menu.querySelector('[data-menu-action="remove-device"]');
	const targets = removableSessions(device);
	$("#deviceMenuTitle").textContent = device.device;
	removeBtn.disabled = targets.length === 0;
	removeBtn.title = targets.length === 0 ? "当前设备无法移除，请在账户菜单退出登录" : "";

	menu.classList.remove("hidden");
	// 先显示再测量，确保 getBoundingClientRect 拿到尺寸
	const rect = menu.getBoundingClientRect();
	const x = Math.min(event.clientX, window.innerWidth - rect.width - 8);
	const y = Math.min(event.clientY, window.innerHeight - rect.height - 8);
	menu.style.left = `${Math.max(8, x)}px`;
	menu.style.top = `${Math.max(8, y)}px`;
}

async function removeCurrentDevice() {
	const device = state.devices.find((d) => deviceKey(d) === state.menuDevice);
	closeDeviceMenu();
	if (!device) return;
	const targets = removableSessions(device);
	if (targets.length === 0) {
		toast("当前设备无法移除，请在账户菜单退出登录", "error");
		return;
	}
	const tip =
		targets.length > 1
			? `设备「${device.device}」有 ${targets.length} 个登录会话，确定全部移除吗？其登录状态会立即失效，剪贴板记录也会一并删除。`
			: `确定移除设备「${device.device}」吗？其登录状态会立即失效，剪贴板记录也会一并删除。`;
	if (!confirm(tip)) return;

	let removed = 0;
	let clipboardDeleted = 0;
	try {
		for (const id of targets) {
			const result = await revokeDeviceSession(id);
			removed += Number(result.deleted) || 0;
			clipboardDeleted += Number(result.clipboard_deleted) || 0;
		}
		toast(
			clipboardDeleted > 0
				? `已移除 ${removed} 个会话，清除 ${clipboardDeleted} 条记录`
				: `已移除 ${removed} 个会话`,
			"success",
		);
		// 若移除的是当前查看的设备，重置选择避免停在已删除设备上
		if (state.selectedDevice === deviceKey(device)) {
			state.selectedDevice = "";
			rememberDevice("");
			state.items = [];
			state.hasMore = false;
			state.loading = false;
			state.requestId += 1;
		}
		await reloadAll();
	} catch (error) {
		if (handleAuthError(error)) return;
		toast(error.message || "移除设备失败", "error");
		await reloadAll();
	}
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
	const selected = selectedDevice();
	if (!device || !selected || state.loading || !state.hasMore || state.items.length === 0) return;
	state.loading = true;
	renderHistory();
	try {
		const before = state.items[state.items.length - 1].id;
		const result = await getHistory({
			limit: 20,
			before,
			device: selected.device,
			deviceId: selected.device_id,
		});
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
	const selected = selectedDevice();
	if (!selected) {
		toast("请先在左侧选择设备", "error");
		return;
	}
	if (!confirm(`确定清空设备「${selected.device}」的全部剪贴板记录吗？此操作不可撤销。`)) return;
	try {
		const result = await clearClips(selected.device, selected.device_id);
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
	const cur = currentDevice();
	const device = currentDeviceName();
	const result = await pushClipboard({
		content,
		source: "web",
		device,
		deviceId: cur?.device_id || undefined,
	});
	// 内容重复时定位到已有记录所属设备，而不是当前设备
	const targetItem = result.duplicate ? result.item : null;
	await fetchDevices();
	let targetKey = "";
	if (targetItem) {
		if (targetItem.device_id) {
			const matched = state.devices.find((d) => d.device_id === targetItem.device_id);
			if (matched) targetKey = deviceKey(matched);
		} else {
			const matched = state.devices.find((d) => d.device === targetItem.device);
			if (matched) targetKey = deviceKey(matched);
		}
	}
	if (targetKey && targetKey !== state.selectedDevice) {
		state.selectedDevice = targetKey;
		state.requestId += 1;
		state.items = [];
		state.hasMore = false;
		rememberDevice(targetKey);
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

// 设备右键菜单事件
document.addEventListener("contextmenu", (event) => {
	const deviceButton = event.target.closest(".device-item");
	if (deviceButton) {
		openDeviceMenu(event, deviceButton);
		return;
	}
	closeDeviceMenu();
});

document.addEventListener("click", (event) => {
	const menuAction = event.target.closest("[data-menu-action]");
	if (menuAction) {
		if (menuAction.dataset.menuAction === "remove-device" && !menuAction.disabled) {
			removeCurrentDevice();
		}
		return;
	}
	if (!event.target.closest("#deviceMenu")) closeDeviceMenu();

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

window.addEventListener("scroll", closeDeviceMenu, true);
window.addEventListener("resize", closeDeviceMenu);
document.addEventListener("keydown", (event) => {
	if (event.key === "Escape") closeDeviceMenu();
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
		startHeartbeat(() => {
			reloadAll();
		});
	} catch (error) {
		if (error.status === 401) return expireSession();
		toast(error.message || "加载失败", "error");
		return;
	}

	loadConfig();
	// 进入页面后向服务端认证本机设备 ID，确保当前会话绑定到该设备
	try {
		await registerDevice();
	} catch {
		/* 失败不阻塞页面加载，后续设备列表仍可用 */
	}
	if (await fetchDevices()) {
		ensureSelection();
		render();
		await refreshHistory({ quiet: true });
		startPolling();
	}
}

boot();