import { getMe } from "../api/user-api.js";
import { getConfig } from "../api/config-api.js";
import { getLatest, getHistory, deleteClip, clearClips } from "../api/clipboard-api.js";
import { mountUserMenu } from "./user-menu.js";
import { escapeHtml, toast } from "./auth-common.js";

const $ = (selector) => document.querySelector(selector);
const REFRESH_MS = 5000;

const state = {
	user: null,
	latest: null,
	items: [],
	hasMore: false,
	loading: false,
	autoRefresh: true,
	timer: null,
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

function relativeTime(iso) {
	const diff = Date.now() - new Date(iso).getTime();
	if (!Number.isFinite(diff)) return "";
	if (diff < 60000) return "刚刚";
	if (diff < 3600000) return `${Math.floor(diff / 60000)} 分钟前`;
	if (diff < 86400000) return `${Math.floor(diff / 3600000)} 小时前`;
	return `${Math.floor(diff / 86400000)} 天前`;
}

function isLink(item) {
	if (!item) return false;
	return (
		item.content_type === "text/uri-list" ||
		/^https?:\/\/\S+$/i.test(item.content.trim())
	);
}

function setStatus(kind, text) {
	const el = $("#status");
	el.className = "status" + (kind ? ` ${kind}` : "");
	$("#statusText").textContent = text;
}

function renderLatest(item) {
	const hasItem = Boolean(item);
	$("#latestEmpty").classList.toggle("hidden", hasItem);
	$("#latestContent").classList.toggle("hidden", !hasItem);
	$("#copyLatestBtn").disabled = !hasItem;
	$("#openLatestBtn").classList.toggle("hidden", !isLink(item));

	if (!hasItem) {
		$("#latestMeta").innerHTML = "";
		$("#latestContent").textContent = "";
		return;
	}

	$("#latestContent").textContent = item.content;
	const parts = [item.source || "phone", item.device, relativeTime(item.created_at)].filter(Boolean);
	$("#latestMeta").innerHTML =
		`<span class="clip-badge">${escapeHtml(item.content_type || "text/plain")}</span>` +
		parts.map(escapeHtml).join(" · ");
}

function renderHistory() {
	const list = $("#historyList");
	if (state.items.length === 0 && !state.loading) {
		list.innerHTML = '<div class="empty">还没有历史记录</div>';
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

	const loadMore = $("#loadMoreBtn");
	loadMore.classList.toggle("hidden", !state.hasMore);
	loadMore.disabled = state.loading;
	loadMore.textContent = state.loading ? "加载中…" : "加载更多";
}

async function refresh({ quiet = false } = {}) {
	try {
		const [latest, history] = await Promise.all([getLatest(), getHistory({ limit: 20 })]);
		state.latest = latest.item;
		state.items = history.items;
		state.hasMore = history.hasMore;
		renderLatest(state.latest);
		renderHistory();
		setStatus("ok", `已同步 · ${new Date().toLocaleTimeString()}`);
	} catch (error) {
		if (handleAuthError(error)) return;
		setStatus("error", "同步失败");
		if (!quiet) toast(error.message || "同步失败", "error");
	}
}

function startPolling() {
	stopPolling();
	if (state.autoRefresh) {
		state.timer = setInterval(() => {
			if (document.visibilityState === "visible") refresh({ quiet: true });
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
	renderHistory();
	try {
		const before = state.items[state.items.length - 1].id;
		const result = await getHistory({ limit: 20, before });
		state.items = state.items.concat(result.items);
		state.hasMore = result.hasMore;
	} catch (error) {
		if (handleAuthError(error)) return;
		toast(error.message || "加载失败", "error");
	}
	state.loading = false;
	renderHistory();
}

async function removeItem(id) {
	try {
		await deleteClip(id);
		toast("已删除", "success");
		await refresh({ quiet: true });
	} catch (error) {
		if (handleAuthError(error)) return;
		toast(error.message || "删除失败", "error");
	}
}

async function clearAllItems() {
	if (!confirm("确定清空所有剪贴板记录吗？此操作不可撤销。")) return;
	try {
		const result = await clearClips();
		toast(`已清空 ${result.deleted} 条记录`, "success");
		await refresh({ quiet: true });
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
		`手机端登录同一账号后推送的内容会出现在这里 · 单条上限 ${state.maxContentLength.toLocaleString()} 字符`;
}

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
	refresh({ quiet: true });
	startPolling();
}

document.addEventListener("click", (event) => {
	const button = event.target.closest("[data-action]");
	if (!button) return;
	const action = button.dataset.action;
	if (action === "copy-latest") {
		copyText(state.latest?.content ?? "");
	} else if (action === "open-latest") {
		const url = (state.latest?.content ?? "").trim();
		if (/^https?:\/\//i.test(url)) window.open(url, "_blank", "noopener");
	} else if (action === "refresh") {
		refresh();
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

boot();
