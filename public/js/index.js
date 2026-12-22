import { getMe } from "../api/user-api.js";
import { getConfig } from "../api/config-api.js";
import { getDevices, getHistory, pushClipboard, deleteClip, clearClips } from "../api/clipboard-api.js";
import { mountUserMenu } from "./user-menu.js";
import { escapeHtml, toast } from "./auth-common.js";

const $ = (selector) => document.querySelector(selector);
const REFRESH_MS = 5000;
const FILTER_KEY = "nc_device_filter";

const state = {
	user: null,
	devices: [],
	deviceFilter: "",
	items: [],
	hasMore: false,
	loading: false,
	autoRefresh: true,
	timer: null,
	requestId: 0,
	maxContentLength: 100000,
	selectedItem: null,
	mode: "view", // view | compose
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

function pad(n) {
	return String(n).padStart(2, "0");
}

// 与参考版式一致的本地时间：2026/12/22 14:53:39
function fmtDate(value) {
	const ms = typeof value === "number" ? value * 1000 : new Date(value).getTime();
	if (!Number.isFinite(ms)) return "";
	const d = new Date(ms);
	return `${d.getFullYear()}/${d.getMonth() + 1}/${d.getDate()} ${pad(d.getHours())}:${pad(d.getMinutes())}:${pad(d.getSeconds())}`;
}

function firstLine(content) {
	const line = String(content || "")
		.split(/\r?\n/)
		.map((s) => s.trim())
		.find(Boolean);
	return line || "（空内容）";
}

function charLabel(content) {
	return `${String(content || "").length} 字`;
}

function currentDeviceName() {
	const current = state.devices.find((d) => d.current);
	return current?.device || "网页端";
}

function savedFilter() {
	try {
		return sessionStorage.getItem(FILTER_KEY) || "";
	} catch {
		return "";
	}
}

function rememberFilter(value) {
	try {
		if (value) sessionStorage.setItem(FILTER_KEY, value);
		else sessionStorage.removeItem(FILTER_KEY);
	} catch {
		/* 无法访问 sessionStorage 时忽略 */
	}
}

function renderFilter() {
	const select = $("#deviceFilter");
	const saved = savedFilter();
	if (saved && !state.devices.some((d) => d.device === saved)) {
		state.deviceFilter = "";
		rememberFilter("");
	}
	select.innerHTML =
		'<option value="">全部设备</option>' +
		state.devices
			.map(
				(d) =>
					`<option value="${escapeHtml(d.device)}"${d.device === state.deviceFilter ? " selected" : ""}>${escapeHtml(d.device)}${d.current ? "（当前）" : ""}</option>`,
			)
			.join("");
}

function renderList() {
	const list = $("#entryList");
	$("#totalCount").textContent = state.hasMore ? `已加载 ${state.items.length} 条` : `共 ${state.items.length} 条`;

	if (state.items.length === 0) {
		const message = state.loading
			? "加载中…"
			: state.devices.length
				? "暂无剪贴板内容"
				: "暂无已登录设备";
		list.innerHTML = `<div class="empty">${message}</div>`;
		return;
	}

	const rows = state.items
		.map((item) => {
			const active = state.mode === "view" && state.selectedItem && item.id === state.selectedItem.id;
			const meta = state.deviceFilter
				? `${fmtDate(item.created_at)} · ${charLabel(item.content)}`
				: `${item.device || item.source || "未知设备"} · ${fmtDate(item.created_at)} · ${charLabel(item.content)}`;
			return `
			<button type="button" class="entry-item${active ? " active" : ""}" data-id="${item.id}" aria-pressed="${active ? "true" : "false"}">
				<span class="entry-title">${escapeHtml(firstLine(item.content))}</span>
				<span class="entry-meta">${escapeHtml(meta)}</span>
			</button>`;
		})
		.join("");

	const more = state.hasMore
		? `<button type="button" class="load-more" data-action="load-more"${state.loading ? " disabled" : ""}>${state.loading ? "加载中…" : "加载更多"}</button>`
		: "";
	list.innerHTML = rows + more;
}

function renderDetail() {
	const title = $("#detailTitle");
	const meta = $("#detailMeta");
	const content = $("#detailContent");
	const compose = $("#composeInput");
	const empty = $("#detailEmpty");
	const pill = $("#countPill");
	const exportBtn = $("#exportBtn");
	const hint = $("#composeHint");
	const deleteBtn = $("#deleteBtn");
	const cancelBtn = $("#cancelBtn");
	const copyBtn = $("#copyBtn");
	const saveBtn = $("#saveBtn");

	if (state.mode === "compose") {
		title.textContent = "新建剪贴板";
		meta.textContent = `来源：网页端 · ${currentDeviceName()}`;
		content.classList.add("hidden");
		empty.classList.add("hidden");
		compose.classList.remove("hidden");
		pill.classList.remove("hidden");
		pill.textContent = charLabel(compose.value);
		exportBtn.classList.add("hidden");
		hint.classList.remove("hidden");
		deleteBtn.classList.add("hidden");
		cancelBtn.classList.remove("hidden");
		copyBtn.classList.add("hidden");
		saveBtn.classList.remove("hidden");
		return;
	}

	compose.classList.add("hidden");
	hint.classList.add("hidden");
	cancelBtn.classList.add("hidden");
	saveBtn.classList.add("hidden");

	const item = state.selectedItem;
	if (!item) {
		title.textContent = "剪贴板";
		meta.textContent = "";
		content.classList.add("hidden");
		pill.classList.add("hidden");
		empty.classList.remove("hidden");
		empty.textContent = state.items.length ? "选择左侧条目查看内容" : "暂无剪贴板内容，点击左上角「新建」添加";
		exportBtn.classList.add("hidden");
		deleteBtn.classList.add("hidden");
		copyBtn.classList.add("hidden");
		return;
	}

	title.textContent = firstLine(item.content);
	meta.textContent = `${item.device || item.source || "未知设备"} · ${fmtDate(item.created_at)}`;
	empty.classList.add("hidden");
	content.classList.remove("hidden");
	content.textContent = item.content;
	pill.classList.remove("hidden");
	pill.textContent = charLabel(item.content);
	exportBtn.classList.remove("hidden");
	deleteBtn.classList.remove("hidden");
	copyBtn.classList.remove("hidden");
}

function render() {
	renderList();
	renderDetail();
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

async function refreshHistory({ quiet = false, selectFirst = false } = {}) {
	const requestId = ++state.requestId;
	const filter = state.deviceFilter;
	state.loading = true;
	try {
		const history = await getHistory({ limit: 20, device: filter || undefined });
		if (requestId !== state.requestId || filter !== state.deviceFilter) return;
		state.items = history.items;
		state.hasMore = history.hasMore;
		state.loading = false;

		if (state.mode === "view") {
			const kept = state.selectedItem && state.items.find((i) => i.id === state.selectedItem.id);
			if (kept) state.selectedItem = kept;
			else if (selectFirst || !state.selectedItem) state.selectedItem = state.items[0] || null;
			// 轮询时若选中条目不在第一页，保留缓存对象继续展示详情
			if (state.items.length === 0) state.selectedItem = null;
		}
		render();
	} catch (error) {
		if (handleAuthError(error)) return;
		if (requestId !== state.requestId) return;
		state.loading = false;
		render();
		if (!quiet) toast(error.message || "加载失败", "error");
	}
}

async function reloadAll() {
	if (!(await fetchDevices())) return;
	renderFilter();
	await refreshHistory({ quiet: true });
}

function switchFilter(value) {
	if (value === state.deviceFilter) return;
	state.deviceFilter = value;
	state.requestId += 1;
	state.items = [];
	state.hasMore = false;
	state.loading = false;
	state.selectedItem = null;
	rememberFilter(value);
	render();
	refreshHistory({ quiet: true, selectFirst: true });
}

function selectItem(id) {
	const item = state.items.find((i) => String(i.id) === String(id));
	if (!item) return;
	state.mode = "view";
	state.selectedItem = item;
	render();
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
	if (state.loading || !state.hasMore || state.items.length === 0) return;
	state.loading = true;
	renderList();
	const filter = state.deviceFilter;
	try {
		const before = state.items[state.items.length - 1].id;
		const result = await getHistory({ limit: 20, before, device: filter || undefined });
		if (filter !== state.deviceFilter) return;
		state.items = state.items.concat(result.items);
		state.hasMore = result.hasMore;
	} catch (error) {
		if (handleAuthError(error)) return;
		toast(error.message || "加载失败", "error");
	}
	if (filter === state.deviceFilter) {
		state.loading = false;
		render();
	}
}

async function removeSelected() {
	const item = state.selectedItem;
	if (!item) return;
	try {
		await deleteClip(item.id);
		toast("已删除", "success");
		state.selectedItem = null;
		await refreshHistory({ quiet: true, selectFirst: true });
	} catch (error) {
		if (handleAuthError(error)) return;
		toast(error.message || "删除失败", "error");
	}
}

async function clearAllItems() {
	const scope = state.deviceFilter;
	const message = scope
		? `确定清空设备「${scope}」的全部剪贴板记录吗？此操作不可撤销。`
		: "确定清空当前账号的全部剪贴板记录吗？此操作不可撤销。";
	if (!confirm(message)) return;
	try {
		const result = await clearClips(scope || undefined);
		toast(`已清空 ${result.deleted} 条记录`, "success");
		state.selectedItem = null;
		await refreshHistory({ quiet: true, selectFirst: true });
	} catch (error) {
		if (handleAuthError(error)) return;
		toast(error.message || "清空失败", "error");
	}
}

function exportSelected() {
	const item = state.selectedItem;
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
	state.mode = "compose";
	$("#composeInput").value = "";
	render();
	$("#composeInput").focus();
}

function exitCompose() {
	state.mode = "view";
	render();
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
		const result = await pushClipboard({ content, source: "web", device: currentDeviceName() });
		state.mode = "view";
		await refreshHistory({ quiet: true });
		state.selectedItem = result.item || state.items[0] || null;
		render();
		toast(result.duplicate ? "内容已存在，已为你定位" : "已保存并同步", "success");
	} catch (error) {
		if (handleAuthError(error)) return;
		toast(error.message || "保存失败", "error");
	} finally {
		saveBtn.disabled = false;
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
	const entry = event.target.closest(".entry-item");
	if (entry) {
		selectItem(entry.dataset.id);
		return;
	}

	const button = event.target.closest("[data-action]");
	if (!button) return;
	const action = button.dataset.action;
	if (action === "refresh") {
		reloadAll();
	} else if (action === "new") {
		enterCompose();
	} else if (action === "clear") {
		clearAllItems();
	} else if (action === "load-more") {
		loadMore();
	} else if (action === "copy-item") {
		if (state.selectedItem) copyText(state.selectedItem.content);
	} else if (action === "delete-item") {
		removeSelected();
	} else if (action === "export") {
		exportSelected();
	} else if (action === "cancel-compose") {
		exitCompose();
	} else if (action === "save-compose") {
		saveCompose();
	}
});

document.addEventListener("change", (event) => {
	if (!event.target) return;
	if (event.target.id === "autoRefresh") {
		state.autoRefresh = event.target.checked;
		startPolling();
	} else if (event.target.id === "deviceFilter") {
		switchFilter(event.target.value);
	}
});

document.addEventListener("input", (event) => {
	if (event.target && event.target.id === "composeInput" && state.mode === "compose") {
		$("#countPill").textContent = charLabel(event.target.value);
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
		const saved = savedFilter();
		state.deviceFilter = saved && state.devices.some((d) => d.device === saved) ? saved : "";
		renderFilter();
		render();
		await refreshHistory({ quiet: true, selectFirst: true });
		startPolling();
	}
}

boot();