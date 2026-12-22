import { getMe } from "../api/user-api.js";
import {
	getUsers,
	updateUser,
	deleteUser,
	getSessions,
	revokeSession,
	getConsoleSettings,
	updateConsoleSettings,
} from "../api/console-api.js";
import { escapeHtml, toast } from "./auth-common.js";
import { mountUserMenu } from "./user-menu.js";

const $ = (selector) => document.querySelector(selector);

const state = {
	user: null,
	sessions: [],
	users: [],
	allowRegistration: true,
};

function goLogin() {
	location.replace(`/login?next=${encodeURIComponent(location.pathname)}`);
}

function handleAuthError(error) {
	if (error && error.status === 401) {
		goLogin();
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

function renderSessions() {
	const list = $("#sessionsList");
	const sessions = state.sessions;
	const isAdmin = Boolean(state.user && state.user.is_admin);
	$("#sessionCount").textContent = String(sessions.length);

	const others = sessions.filter((session) => !session.current).length;
	$("#revokeOthersBtn").classList.toggle("hidden", others === 0);

	if (sessions.length === 0) {
		list.innerHTML = '<div class="empty">暂无已登录设备</div>';
		return;
	}

	list.innerHTML = sessions
		.map((session) => {
			const clientLabel = session.client === "app" ? "App" : "网页端";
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
						<span>登录于 ${escapeHtml(formatTime(session.created_at))}</span>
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

function renderUsers() {
	const list = $("#usersList");
	const users = state.users;
	$("#userCount").textContent = String(users.length);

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

function renderSettings() {
	const input = $("#allowRegistration");
	input.checked = state.allowRegistration;
	$("#registrationHint").textContent = state.allowRegistration
		? "当前允许新用户注册。关闭后新用户无法发送验证码或注册账号，已注册用户登录不受影响。"
		: "当前已关闭注册，新用户无法发送验证码或注册账号，已注册用户登录不受影响。";
}

async function loadSessions({ quiet = false } = {}) {
	try {
		const result = await getSessions();
		state.sessions = result.sessions || [];
		renderSessions();
	} catch (error) {
		if (handleAuthError(error)) return;
		if (!quiet) toast(error.message || "加载设备失败", "error");
	}
}

async function loadUsers({ quiet = false } = {}) {
	try {
		const result = await getUsers();
		state.users = result.users || [];
		renderUsers();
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
	try {
		const result = await revokeSession(id);
		if (result.current) {
			toast("当前设备已退出登录", "success");
			setTimeout(goLogin, 600);
			return;
		}
		toast("已移除该设备", "success");
		await loadSessions({ quiet: true });
		if (state.user.is_admin) await loadUsers({ quiet: true });
	} catch (error) {
		if (handleAuthError(error)) return;
		toast(error.message || "移除失败", "error");
	}
}

async function revokeOthers() {
	const targets = state.sessions.filter((session) => !session.current);
	if (targets.length === 0) return;
	const tip = state.user.is_admin
		? `确定移除除当前设备外的全部 ${targets.length} 个已登录设备吗？`
		: `确定移除除当前设备外的其他 ${targets.length} 个已登录设备吗？`;
	if (!confirm(tip)) return;
	try {
		for (const session of targets) {
			await revokeSession(session.id);
		}
		toast(`已移除 ${targets.length} 个设备`, "success");
	} catch (error) {
		if (handleAuthError(error)) return;
		toast(error.message || "移除失败", "error");
	}
	await loadSessions({ quiet: true });
	if (state.user.is_admin) await loadUsers({ quiet: true });
}

async function toggleUser(id, disabled) {
	const next = !disabled;
	if (next && !confirm("确定禁用该用户吗？禁用后其所有已登录设备会立即退出。")) return;
	try {
		await updateUser(id, { disabled: next });
		toast(next ? "已禁用该用户" : "已启用该用户", "success");
		await loadUsers({ quiet: true });
		await loadSessions({ quiet: true });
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
		await loadUsers({ quiet: true });
		await loadSessions({ quiet: true });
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
	const button = event.target.closest("[data-action]");
	if (!button) return;
	const action = button.dataset.action;
	if (action === "refresh-sessions") {
		loadSessions();
	} else if (action === "refresh-users") {
		loadUsers();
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
	} catch (error) {
		if (error.status === 401) return goLogin();
		toast(error.message || "加载失败", "error");
		return;
	}

	const isAdmin = Boolean(state.user.is_admin);
	document.querySelectorAll(".admin-only").forEach((el) => {
		el.classList.toggle("hidden", !isAdmin);
	});
	$("#consoleHint").textContent = isAdmin
		? "管理注册用户、已登录设备和系统设置。"
		: "管理当前账号已登录的设备。";

	await loadSessions({ quiet: true });
	if (isAdmin) {
		await Promise.all([loadUsers({ quiet: true }), loadSettings()]);
	}
}

boot();
