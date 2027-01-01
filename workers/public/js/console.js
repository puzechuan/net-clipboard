import { getMe } from "../api/user-api.js";
import {
	getUsers,
	updateUser,
	deleteUser,
	getSessions,
	revokeSession,
	revokeOtherSessions,
	getConsoleSettings,
	updateConsoleSettings,
} from "../api/console-api.js";
import { escapeHtml, toast, expireSession } from "./auth-common.js";
import { mountUserMenu } from "./user-menu.js";
import { startHeartbeat } from "./heartbeat.js";

const $ = (selector) => document.querySelector(selector);
const PAGE_SIZE = 10;

const state = {
	user: null,
	activeTab: "sessions",
	sessions: [],
	sessionsPage: 1,
	sessionsTotalPages: 1,
	sessionsTotal: 0,
	users: [],
	usersPage: 1,
	usersTotalPages: 1,
	usersTotal: 0,
	allowRegistration: true,
};

function goLogin() {
	location.replace(`/login?next=${encodeURIComponent(location.pathname)}`);
}

function handleAuthError(error) {
	if (error && error.status === 401) {
		expireSession();
		return true;
	}
	return false;
}

function pad(value) {
	return String(value).padStart(2, "0");
}

function formatTime(seconds) {
	const date = new Date(Number(seconds) * 1000);
	if (Number.isNaN(date.getTime())) return "";
	return `${date.getFullYear()}-${pad(date.getMonth() + 1)}-${pad(date.getDate())} ${pad(date.getHours())}:${pad(date.getMinutes())}`;
}

function selectTab(tab) {
	const isAdmin = Boolean(state.user && state.user.is_admin);
	const next = tab === "users" || tab === "settings" ? tab : "sessions";
	state.activeTab = next === "sessions" || isAdmin ? next : "sessions";

	document.querySelectorAll(".console-tabs .tab").forEach((button) => {
		button.classList.toggle("active", button.dataset.tab === state.activeTab);
		button.setAttribute("aria-selected", button.dataset.tab === state.activeTab ? "true" : "false");
	});
	document.querySelectorAll(".tab-panel").forEach((panel) => {
		panel.classList.toggle("hidden", panel.dataset.panel !== state.activeTab);
	});
}

function renderSessions() {
	const list = $("#sessionsList");
	const sessions = state.sessions;
	const isAdmin = Boolean(state.user && state.user.is_admin);
	$("#sessionCount").textContent = String(state.sessionsTotal);
	$("#revokeOthersBtn").classList.toggle("hidden", state.sessionsTotal <= 1);

	if (sessions.length === 0) {
		list.innerHTML = '<div class="empty">暂无已登录设备</div>';
		return;
	}

	list.innerHTML = sessions
		.map((session) => {
			const clientLabel =
				session.client === "app"
					? "App"
					: session.client === "desktop"
						? "Windows 桌面端"
						: session.client === "linux"
							? "Linux 客户端"
							: "网页端";
			const tags = [
				isAdmin && session.username
					? `<span class="tag">${escapeHtml(session.username)}</span>`
					: "",
				session.current ? '<span class="tag strong">当前设备</span>' : "",
			]
				.filter(Boolean)
				.join("");
			return `
			<div class="device-row">
				<div class="row-main">
					<div class="row-title">
						<span>${escapeHtml(session.device || "未知设备")}</span>
						${tags}
					</div>
					<div class="row-meta">
						<span class="tag">${escapeHtml(clientLabel)}</span>
						<span>最近登录 ${escapeHtml(formatTime(session.last_active_at || session.created_at))}</span>
						<span>有效至 ${escapeHtml(formatTime(session.expires_at))}</span>
					</div>
				</div>
				<div class="row-actions">
					${
						session.current
							? ""
							: `<button type="button" class="btn small" data-action="revoke-session" data-id="${escapeHtml(session.id)}">移除</button>`
					}
				</div>
			</div>`;
		})
		.join("");
}

function updatePager(prefix, { total, page, totalPages }) {
	$(`#${prefix}Pager`).classList.toggle("hidden", total === 0);
	$(`#${prefix}PagerInfo`).textContent = `共 ${total} 条`;
	$(`#${prefix}PageText`).textContent = `${page} / ${totalPages}`;
	$(`#${prefix}Prev`).disabled = page <= 1;
	$(`#${prefix}Next`).disabled = page >= totalPages;
}

function renderSessionsPager() {
	updatePager("sessions", {
		total: state.sessionsTotal,
		page: state.sessionsPage,
		totalPages: state.sessionsTotalPages,
	});
}

function renderUsers() {
	const list = $("#usersList");
	const users = state.users;
	$("#userCount").textContent = String(state.usersTotal);

	if (users.length === 0) {
		list.innerHTML = '<div class="empty">暂无注册用户</div>';
		return;
	}

	list.innerHTML = users
		.map((user) => {
			const self = state.user && user.id === state.user.id;
			const tags = [
				user.is_admin ? '<span class="tag strong">管理员</span>' : '<span class="tag">普通用户</span>',
				user.disabled ? '<span class="tag">已禁用</span>' : "",
				self ? '<span class="tag">当前账号</span>' : "",
			]
				.filter(Boolean)
				.join("");
			const canManage = !self && !user.is_admin;
			const actions = canManage
				? `
				<button type="button" class="btn small" data-action="toggle-user" data-id="${user.id}" data-disabled="${user.disabled ? "1" : "0"}">${user.disabled ? "启用" : "禁用"}</button>
				<button type="button" class="btn small danger" data-action="delete-user" data-id="${user.id}" data-name="${escapeHtml(user.username)}">删除</button>`
				: "";
			return `
			<div class="user-row">
				<div class="row-main">
					<div class="row-title">
						<span>${escapeHtml(user.username)}</span>
						${tags}
					</div>
					<div class="row-meta">
						<span>${escapeHtml(user.email || "未绑定邮箱")}</span>
						<span>注册于 ${escapeHtml(formatTime(user.created_at))}</span>
						<span>在线设备 ${user.session_count}</span>
					</div>
				</div>
				<div class="row-actions">${actions}</div>
			</div>`;
		})
		.join("");
}

function renderUsersPager() {
	updatePager("users", {
		total: state.usersTotal,
		page: state.usersPage,
		totalPages: state.usersTotalPages,
	});
}

function renderSettings() {
	const input = $("#allowRegistration");
	input.checked = state.allowRegistration;
	$("#registrationHint").textContent = state.allowRegistration
		? "当前允许新用户注册。关闭后新用户无法发送验证码或注册账号，已注册用户登录不受影响。"
		: "当前已关闭注册，新用户无法发送验证码或注册账号，已注册用户登录不受影响。";
}

async function loadSessions(page = state.sessionsPage, { quiet = false } = {}) {
	try {
		const result = await getSessions({ page, pageSize: PAGE_SIZE });
		const totalPages = Math.max(1, Number(result.total_pages) || 1);
		// 当前页超出总页数（如删除了最后一页的唯一记录）时回退到最后一页
		if (page > totalPages) return loadSessions(totalPages, { quiet });

		state.sessions = result.sessions || [];
		state.sessionsTotal = Number(result.total) || 0;
		state.sessionsPage = Number(result.page) || page;
		state.sessionsTotalPages = totalPages;
		renderSessions();
		renderSessionsPager();
	} catch (error) {
		if (handleAuthError(error)) return;
		if (!quiet) toast(error.message || "加载设备失败", "error");
	}
}

async function loadUsers(page = state.usersPage, { quiet = false } = {}) {
	try {
		const result = await getUsers({ page, pageSize: PAGE_SIZE });
		const totalPages = Math.max(1, Number(result.total_pages) || 1);
		if (page > totalPages) return loadUsers(totalPages, { quiet });

		state.users = result.users || [];
		state.usersTotal = Number(result.total) || 0;
		state.usersPage = Number(result.page) || page;
		state.usersTotalPages = totalPages;
		renderUsers();
		renderUsersPager();
	} catch (error) {
		if (handleAuthError(error)) return;
		if (!quiet) toast(error.message || "加载用户失败", "error");
	}
}

async function loadSettings() {
	try {
		const result = await getConsoleSettings();
		state.allowRegistration = Boolean(result.allow_registration);
		renderSettings();
	} catch (error) {
		if (handleAuthError(error)) return;
		toast(error.message || "加载设置失败", "error");
	}
}

async function revokeOne(id) {
	const session = state.sessions.find((s) => s.id === id);
	const name = session ? session.device : "该设备";
	if (!confirm(`确定移除「${name}」吗？其登录状态会立即失效，剪贴板记录也会一并删除。`)) return;
	try {
		const result = await revokeSession(id);
		if (result.current) {
			toast("当前设备已退出登录", "success");
			setTimeout(goLogin, 600);
			return;
		}
		toast(result.clipboard_deleted > 0 ? "已移除该设备及其剪贴板记录" : "已移除该设备", "success");
		await loadSessions(state.sessionsPage, { quiet: true });
		if (state.user.is_admin) await loadUsers(state.usersPage, { quiet: true });
	} catch (error) {
		if (handleAuthError(error)) return;
		toast(error.message || "移除失败", "error");
	}
}

async function revokeOthers() {
	const others = Math.max(0, state.sessionsTotal - 1);
	if (others === 0) return;
	const tip = state.user.is_admin
		? `确定移除除当前设备外的全部 ${others} 个已登录设备吗？它们的登录状态会立即失效，剪贴板记录也会一并删除。`
		: `确定移除除当前设备外的其他 ${others} 个已登录设备吗？它们的登录状态会立即失效，剪贴板记录也会一并删除。`;
	if (!confirm(tip)) return;
	try {
		const result = await revokeOtherSessions();
		const cleared = result.clipboard_deleted > 0 ? `，清除 ${result.clipboard_deleted} 条剪贴板记录` : "";
		toast(`已移除 ${result.deleted} 个设备${cleared}`, "success");
		state.sessionsPage = 1;
		await loadSessions(1, { quiet: true });
		if (state.user.is_admin) await loadUsers(state.usersPage, { quiet: true });
	} catch (error) {
		if (handleAuthError(error)) return;
		toast(error.message || "移除失败", "error");
	}
}

async function toggleUser(id, disabled) {
	const next = !disabled;
	if (next && !confirm("确定禁用该用户吗？禁用后其所有已登录设备会立即退出。")) return;
	try {
		await updateUser(id, { disabled: next });
		toast(next ? "已禁用该用户" : "已启用该用户", "success");
		await Promise.all([
			loadUsers(state.usersPage, { quiet: true }),
			loadSessions(state.sessionsPage, { quiet: true }),
		]);
	} catch (error) {
		if (handleAuthError(error)) return;
		toast(error.message || "操作失败", "error");
	}
}

async function removeUser(id, name) {
	if (!confirm(`确定删除用户 ${name} 吗？其剪贴板记录与已登录设备会一并清除。`)) return;
	try {
		await deleteUser(id);
		toast("已删除该用户", "success");
		await Promise.all([
			loadUsers(state.usersPage, { quiet: true }),
			loadSessions(state.sessionsPage, { quiet: true }),
		]);
	} catch (error) {
		if (handleAuthError(error)) return;
		toast(error.message || "删除失败", "error");
	}
}

async function changeRegistration(enabled) {
	const input = $("#allowRegistration");
	input.disabled = true;
	try {
		const result = await updateConsoleSettings({ allow_registration: enabled });
		state.allowRegistration = Boolean(result.allow_registration);
		renderSettings();
		toast(state.allowRegistration ? "已允许新用户注册" : "已关闭新用户注册", "success");
	} catch (error) {
		if (handleAuthError(error)) return;
		input.checked = !enabled;
		toast(error.message || "保存失败", "error");
	} finally {
		input.disabled = false;
	}
}

document.addEventListener("click", (event) => {
	const tabButton = event.target.closest("[data-tab]");
	if (tabButton) {
		selectTab(tabButton.dataset.tab);
		return;
	}

	const button = event.target.closest("[data-action]");
	if (!button) return;
	const action = button.dataset.action;
	if (action === "refresh-sessions") {
		loadSessions(state.sessionsPage);
	} else if (action === "refresh-users") {
		loadUsers(state.usersPage);
	} else if (action === "sessions-prev") {
		if (state.sessionsPage > 1) loadSessions(state.sessionsPage - 1);
	} else if (action === "sessions-next") {
		if (state.sessionsPage < state.sessionsTotalPages) loadSessions(state.sessionsPage + 1);
	} else if (action === "users-prev") {
		if (state.usersPage > 1) loadUsers(state.usersPage - 1);
	} else if (action === "users-next") {
		if (state.usersPage < state.usersTotalPages) loadUsers(state.usersPage + 1);
	} else if (action === "revoke-session") {
		revokeOne(button.dataset.id);
	} else if (action === "revoke-others") {
		revokeOthers();
	} else if (action === "toggle-user") {
		toggleUser(Number(button.dataset.id), button.dataset.disabled === "1");
	} else if (action === "delete-user") {
		removeUser(Number(button.dataset.id), button.dataset.name || "");
	}
});

document.addEventListener("change", (event) => {
	if (event.target && event.target.id === "allowRegistration") {
		changeRegistration(event.target.checked);
	}
});

async function boot() {
	try {
		const { user } = await getMe();
		state.user = user;
		mountUserMenu($("#account"), user, {
			items: [{ label: "返回剪贴板", href: "/" }],
			redirect: "/login",
		});
		startHeartbeat(() => {
			loadSessions(state.sessionsPage, { quiet: true });
		});
	} catch (error) {
		if (error.status === 401) return expireSession();
		toast(error.message || "加载失败", "error");
		return;
	}

	const isAdmin = Boolean(state.user.is_admin);
	document.querySelectorAll(".admin-only").forEach((el) => {
		el.classList.toggle("hidden", !isAdmin);
	});
	selectTab("sessions");
	$("#consoleHint").textContent = isAdmin
		? "分页管理注册用户、已登录设备和系统设置。"
		: "分页管理当前账号已登录的设备。";

	await loadSessions(1, { quiet: true });
	if (isAdmin) {
		await Promise.all([loadUsers(1, { quiet: true }), loadSettings()]);
	}
}

boot();
