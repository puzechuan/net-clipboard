(function () {
	"use strict";

	const $ = (sel) => document.querySelector(sel);

	const TOKEN_KEY = "nc_panel_token";
	const state = {
		status: null,
		userKey: "",
		history: { items: [], hasMore: false, loading: false },
		devices: [],
		configDirty: false,
		serverDirty: false,
		tokenRequired: false,
	};

	let memToken = "";
	function panelToken() {
		try {
			const stored = window.localStorage.getItem(TOKEN_KEY);
			if (stored) return stored;
		} catch (err) {
			/* 忽略存储不可用 */
		}
		return memToken;
	}

	function savePanelToken(token) {
		memToken = token || "";
		try {
			if (token) window.localStorage.setItem(TOKEN_KEY, token);
			else window.localStorage.removeItem(TOKEN_KEY);
		} catch (err) {
			/* 隐私模式下无法持久化时仅在本次会话内使用 */
		}
	}

	function showTokenGate(message) {
		const gate = $("#tokenView");
		const wasHidden = gate.classList.contains("hidden");
		state.tokenRequired = true;
		gate.classList.remove("hidden");
		$("#loginView").classList.add("hidden");
		$("#appView").classList.add("hidden");
		const msgEl = $("#tokenMsg");
		if (message !== undefined) msgEl.textContent = message;
		if (wasHidden) {
			const input = $("#tokenInput");
			if (input) input.focus();
		}
	}

	function hideTokenGate() {
		const gate = $("#tokenView");
		if (!gate) return;
		state.tokenRequired = false;
		gate.classList.add("hidden");
	}

	async function api(path, options) {
		const opts = options || {};
		const headers = { "X-NC-Panel": "1" };
		const token = panelToken();
		if (token) headers["X-NC-Panel-Token"] = token;
		const init = { method: opts.method || "GET", headers: headers, cache: "no-store" };
		if (opts.body !== undefined) {
			headers["Content-Type"] = "application/json";
			init.body = JSON.stringify(opts.body);
		}
		let res;
		try {
			res = await fetch(path, init);
		} catch (err) {
			throw new Error("无法连接本机客户端服务，请确认 net-clipboardd 正在运行");
		}
		const text = await res.text();
		let data = {};
		if (text) {
			try {
				data = JSON.parse(text);
			} catch (err) {
				data = { error: text };
			}
		}
		if (!res.ok) {
			if (res.status === 401 && data && data.code === "panel_token_required") {
				showTokenGate("请输入服务端配置的面板访问令牌");
				const err = new Error((data && data.error) || "需要面板访问令牌");
				err.panelToken = true;
				throw err;
			}
			throw new Error((data && data.error) || "请求失败（HTTP " + res.status + "）");
		}
		return data || {};
	}

	let toastTimer = null;
	function toast(message, isError) {
		const el = $("#toast");
		el.textContent = message;
		el.classList.toggle("error", Boolean(isError));
		el.classList.remove("hidden");
		clearTimeout(toastTimer);
		toastTimer = setTimeout(() => el.classList.add("hidden"), 3000);
	}

	function esc(value) {
		return String(value == null ? "" : value).replace(/[&<>"']/g, (c) => {
			return { "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c];
		});
	}

	function pad2(n) {
		return String(n).padStart(2, "0");
	}

	function formatTime(iso) {
		if (!iso) return "";
		const d = new Date(iso);
		if (isNaN(d.getTime())) return String(iso);
		return (
			d.getFullYear() + "-" + pad2(d.getMonth() + 1) + "-" + pad2(d.getDate()) +
			" " + pad2(d.getHours()) + ":" + pad2(d.getMinutes())
		);
	}

	function clientLabel(client) {
		if (client === "linux") return "Linux 客户端";
		if (client === "desktop") return "Windows 桌面端";
		if (client === "app") return "手机 App";
		return "网页端";
	}

	function setBusy(btn, busy) {
		if (btn) btn.disabled = Boolean(busy);
	}

	async function copyText(text) {
		if (navigator.clipboard && window.isSecureContext) {
			await navigator.clipboard.writeText(text);
			return;
		}
		const ta = document.createElement("textarea");
		ta.value = text;
		ta.style.position = "fixed";
		ta.style.opacity = "0";
		document.body.appendChild(ta);
		ta.select();
		document.execCommand("copy");
		document.body.removeChild(ta);
	}

	function renderHeader() {
		const st = state.status;
		if (!st) return;
		const pill = $("#connPill");
		pill.classList.remove("ok", "bad");
		if (st.server_ok === true) {
			pill.textContent = "服务器在线";
			pill.classList.add("ok");
		} else if (st.server_ok === false) {
			pill.textContent = "服务器不可达";
			pill.classList.add("bad");
			pill.title = st.server_error || "";
		} else {
			pill.textContent = st.logged_in ? "已连接 · " + st.server : "未登录";
		}
		if (st.server_ok !== false) pill.title = st.server || "";
		$("#devicePill").textContent = st.device || "Linux 客户端";
		$("#versionTag").textContent = st.version ? "v" + st.version : "";
	}

	function renderConfigForm() {
		const st = state.status;
		if (!st) return;
		if (!state.configDirty) {
			$("#cfgDevice").value = st.device || "";
			$("#cfgPoll").value = st.poll_interval;
			$("#cfgBackend").value = st.backend || "auto";
			$("#cfgMax").value = st.max_content_length;
			$("#cfgAutoUpload").checked = Boolean(st.auto_upload);
			$("#cfgAutoDownload").checked = Boolean(st.auto_download);
			$("#cfgHistorySync").checked = Boolean(st.history_sync_enabled);
			$("#cfgHistoryShells").value = st.history_sync_shells || "bash,zsh,fish";
		}
		if (!state.serverDirty) {
			$("#cfgServer").value = st.server || "";
		}
	}

	function renderLocalClipboard() {
		const st = state.status;
		if (!st) return;
		const content = st.clipboard || "";
		const pre = $("#localClip");
		pre.textContent = content || "（空）";
		pre.classList.toggle("empty", !content);
		$("#clipMeta").textContent =
			content ? content.length + " 字符 · 后端 " + st.clipboard_backend : "后端 " + st.clipboard_backend;
	}

	function render() {
		const st = state.status;
		if (!st) return;
		renderHeader();
		const loginView = $("#loginView");
		const appView = $("#appView");
		if (!st.logged_in) {
			loginView.classList.remove("hidden");
			appView.classList.add("hidden");
			const serverInput = $("#loginServer");
			if (!serverInput.dataset.touched) serverInput.value = st.server || "";
			$("#loginDevice").placeholder = st.device || "Linux · 主机名";
			return;
		}
		loginView.classList.add("hidden");
		appView.classList.remove("hidden");

		$("#sumUser").textContent = st.username || "—";
		$("#sumServer").textContent = st.server || "—";
		$("#sumBackend").textContent = (st.clipboard_backend || "—") + "（可用: " + (st.available_backends || "—") + "）";
		$("#sumDevice").textContent = st.device || "—";
		$("#pollHint").textContent = st.poll_interval;
		renderLocalClipboard();
		renderConfigForm();
	}

	function renderHistory() {
		const list = $("#historyList");
		const items = state.history.items;
		const wrap = $("#loadMoreWrap");
		if (!items.length) {
			list.innerHTML = '<div class="empty">暂无历史记录</div>';
			wrap.classList.add("hidden");
			return;
		}
		list.innerHTML = items
			.map((it) => {
				const id = esc(it.id);
				return (
					'<article class="item">' +
					'<div class="item-head">' +
					'<span class="tag">#' + id + "</span>" +
					'<span class="item-meta">' + esc(it.device || "未知设备") + " · " + esc(formatTime(it.created_at)) + "</span>" +
					"</div>" +
					'<pre class="item-content">' + esc(it.content || "") + "</pre>" +
					'<div class="item-actions">' +
					'<button class="btn small" type="button" data-action="local" data-id="' + id + '">复制到本机</button>' +
					'<button class="btn small" type="button" data-action="browser" data-id="' + id + '">复制文本</button>' +
					'<button class="btn small danger" type="button" data-action="delete" data-id="' + id + '">删除</button>' +
					"</div></article>"
				);
			})
			.join("");
		wrap.classList.toggle("hidden", !state.history.hasMore || state.history.loading);
	}

	function renderDevices() {
		const list = $("#deviceList");
		const devices = state.devices;
		$("#deviceCount").textContent = devices.length ? "共 " + devices.length + " 台设备" : "暂无设备";
		if (!devices.length) {
			list.innerHTML = '<div class="empty">暂无已登录设备</div>';
			return;
		}
		list.innerHTML = devices
			.map((d) => {
				const meta = [
					clientLabel(d.client),
					d.current ? "当前设备" : "",
					d.last_login_at ? "最近登录 " + formatTime(d.last_login_at) : "",
				]
					.filter(Boolean)
					.join(" · ");
				return (
					'<div class="device-item"><div class="device-main">' +
					'<span class="device-name">' + esc(d.device || "未知设备") + "</span>" +
					'<span class="device-meta">' + esc(meta) + "</span>" +
					"</div></div>"
				);
			})
			.join("");
	}

	async function loadStatus(probe) {
		const data = await api(probe ? "/api/status?probe=1" : "/api/status");
		hideTokenGate();
		state.status = data;
		render();
		return data;
	}

	async function loadHistory(reset) {
		const q = $("#searchInput").value.trim();
		const params = new URLSearchParams({ limit: "20" });
		if (q) params.set("q", q);
		if (!reset && state.history.items.length) {
			const last = state.history.items[state.history.items.length - 1];
			if (last && last.id) params.set("before", String(last.id));
		}
		state.history.loading = true;
		try {
			const data = await api("/api/history?" + params.toString());
			const incoming = Array.isArray(data.items) ? data.items : [];
			if (reset) {
				state.history.items = incoming;
			} else {
				const seen = new Set(state.history.items.map((it) => it.id));
				state.history.items = state.history.items.concat(incoming.filter((it) => !seen.has(it.id)));
			}
			state.history.hasMore = Boolean(data.hasMore);
		} finally {
			state.history.loading = false;
		}
		renderHistory();
	}

	async function loadDevices() {
		try {
			const data = await api("/api/devices");
			state.devices = Array.isArray(data.devices) ? data.devices : [];
		} catch (err) {
			state.devices = [];
		}
		renderDevices();
	}

	async function refreshAll(probe) {
		await loadStatus(probe);
		if (state.status && state.status.logged_in) {
			state.userKey = state.status.username + "@" + state.status.server;
			await Promise.all([loadHistory(true), loadDevices()]);
		} else {
			state.userKey = "";
		}
	}

	function findHistoryItem(id) {
		return state.history.items.find((it) => String(it.id) === String(id));
	}

	async function poll() {
		try {
			const prevLogged = Boolean(state.status && state.status.logged_in);
			const prevKey = state.userKey;
			const data = await loadStatus(false);
			if (data.logged_in) {
				const key = data.username + "@" + data.server;
				if (!prevLogged || key !== prevKey) {
					state.userKey = key;
					state.configDirty = false;
					state.serverDirty = false;
					await Promise.all([loadHistory(true), loadDevices()]);
				}
			} else if (prevLogged) {
				state.userKey = "";
				state.history.items = [];
				state.devices = [];
				renderHistory();
				renderDevices();
			}
		} catch (err) {
			/* 后台轮询失败时保持界面，等待下次重试 */
		}
	}

	function bindEvents() {
		$("#tokenForm").addEventListener("submit", async (e) => {
			e.preventDefault();
			const input = $("#tokenInput");
			const msg = $("#tokenMsg");
			msg.textContent = "";
			const token = input.value.trim();
			if (!token) {
				msg.textContent = "请输入访问令牌";
				return;
			}
			savePanelToken(token);
			try {
				await refreshAll(true);
				input.value = "";
				toast("验证通过");
			} catch (err) {
				if (err && err.panelToken) {
					msg.textContent = "访问令牌不正确，请重新输入";
				} else {
					msg.textContent = err.message;
				}
			}
		});

		$("#loginServer").addEventListener("input", (e) => {
			e.target.dataset.touched = "1";
		});

		$("#loginForm").addEventListener("submit", async (e) => {
			e.preventDefault();
			const btn = $("#loginBtn");
			const msg = $("#loginMsg");
			msg.textContent = "";
			const body = {
				server: $("#loginServer").value.trim(),
				username: $("#loginUsername").value.trim(),
				password: $("#loginPassword").value,
			};
			const device = $("#loginDevice").value.trim();
			if (device) body.device = device;
			setBusy(btn, true);
			try {
				const res = await api("/api/login", { method: "POST", body: body });
				$("#loginPassword").value = "";
				state.configDirty = false;
				state.serverDirty = false;
				state.userKey = "";
				toast("已登录：" + (res.username || body.username));
				await refreshAll(true);
			} catch (err) {
				msg.textContent = err.message;
				toast(err.message, true);
			} finally {
				setBusy(btn, false);
			}
		});

		$("#refreshClipBtn").addEventListener("click", async () => {
			try {
				await loadStatus(false);
				toast("已刷新本机剪切板");
			} catch (err) {
				toast(err.message, true);
			}
		});

		$("#syncNowBtn").addEventListener("click", async () => {
			const btn = $("#syncNowBtn");
			setBusy(btn, true);
			try {
				const res = await api("/api/clipboard/sync", { method: "POST" });
				toast(res.status || "同步完成", !res.ok);
				await loadStatus(false);
				await loadHistory(true);
			} catch (err) {
				toast(err.message, true);
			} finally {
				setBusy(btn, false);
			}
		});

		$("#pullLatestBtn").addEventListener("click", async () => {
			const btn = $("#pullLatestBtn");
			setBusy(btn, true);
			try {
				const res = await api("/api/clipboard/pull", { method: "POST" });
				toast(res.item ? "已拉取云端最新内容到本机" : "云端暂无记录");
				await loadStatus(false);
			} catch (err) {
				toast(err.message, true);
			} finally {
				setBusy(btn, false);
			}
		});

		$("#copyLocalBtn").addEventListener("click", async () => {
			const content = state.status ? state.status.clipboard || "" : "";
			if (!content) {
				toast("本机剪切板为空");
				return;
			}
			try {
				await copyText(content);
				toast("已复制到浏览器剪贴板");
			} catch (err) {
				toast("复制失败，请手动选择文本复制", true);
			}
		});

		$("#pushSyncBtn").addEventListener("click", async () => {
			const btn = $("#pushSyncBtn");
			const content = $("#pushInput").value;
			if (!content.trim()) {
				toast("请输入要写入的内容", true);
				return;
			}
			setBusy(btn, true);
			try {
				const res = await api("/api/clipboard", { method: "POST", body: { content: content } });
				toast(res.duplicate ? "内容已存在，已写入本机剪贴板" : "已写入本机并同步到云端");
				$("#pushInput").value = "";
				await loadStatus(false);
				await loadHistory(true);
			} catch (err) {
				toast(err.message, true);
			} finally {
				setBusy(btn, false);
			}
		});

		$("#pushLocalBtn").addEventListener("click", async () => {
			const btn = $("#pushLocalBtn");
			const content = $("#pushInput").value;
			if (!content.trim()) {
				toast("请输入要写入的内容", true);
				return;
			}
			setBusy(btn, true);
			try {
				await api("/api/clipboard/local", { method: "POST", body: { content: content } });
				toast("已写入本机剪贴板（不会上传）");
				$("#pushInput").value = "";
				await loadStatus(false);
			} catch (err) {
				toast(err.message, true);
			} finally {
				setBusy(btn, false);
			}
		});

		$("#searchForm").addEventListener("submit", async (e) => {
			e.preventDefault();
			try {
				await loadHistory(true);
			} catch (err) {
				toast(err.message, true);
			}
		});

		$("#loadMoreBtn").addEventListener("click", async () => {
			try {
				await loadHistory(false);
			} catch (err) {
				toast(err.message, true);
			}
		});

		$("#clearHistoryBtn").addEventListener("click", async () => {
			if (!window.confirm("确定清空云端全部历史记录吗？此操作不可恢复。")) return;
			try {
				const res = await api("/api/history?all=1", { method: "DELETE" });
				toast("已删除 " + (res.deleted || 0) + " 条记录");
				await loadHistory(true);
			} catch (err) {
				toast(err.message, true);
			}
		});

		$("#historyList").addEventListener("click", async (e) => {
			const btn = e.target.closest("button[data-action]");
			if (!btn) return;
			const action = btn.dataset.action;
			const item = findHistoryItem(btn.dataset.id);
			if (!item) return;
			try {
				if (action === "local") {
					await api("/api/clipboard/local", { method: "POST", body: { content: item.content || "" } });
					toast("已写入本机剪贴板");
					await loadStatus(false);
				} else if (action === "browser") {
					await copyText(item.content || "");
					toast("已复制到浏览器剪贴板");
				} else if (action === "delete") {
					await api("/api/history?id=" + encodeURIComponent(item.id), { method: "DELETE" });
					toast("已删除记录 #" + item.id);
					await loadHistory(true);
				}
			} catch (err) {
				toast(err.message, true);
			}
		});

		["#cfgDevice", "#cfgPoll", "#cfgBackend", "#cfgMax", "#cfgAutoUpload", "#cfgAutoDownload", "#cfgHistorySync", "#cfgHistoryShells"].forEach((sel) => {
			$(sel).addEventListener("input", () => {
				state.configDirty = true;
			});
			$(sel).addEventListener("change", () => {
				state.configDirty = true;
			});
		});
		$("#cfgServer").addEventListener("input", () => {
			state.serverDirty = true;
		});

		$("#configForm").addEventListener("submit", async (e) => {
			e.preventDefault();
			const body = {
				device: $("#cfgDevice").value.trim(),
				poll_interval: Number($("#cfgPoll").value) || 5,
				backend: $("#cfgBackend").value,
				max_content_length: Number($("#cfgMax").value) || 100000,
				auto_upload: $("#cfgAutoUpload").checked,
				auto_download: $("#cfgAutoDownload").checked,
				history_sync_enabled: $("#cfgHistorySync").checked,
				history_sync_shells: $("#cfgHistoryShells").value.trim() || "auto",
			};
			try {
				await api("/api/config", { method: "POST", body: body });
				state.configDirty = false;
				toast("设置已保存");
				await loadStatus(false);
			} catch (err) {
				toast(err.message, true);
			}
		});

		$("#regenDeviceBtn").addEventListener("click", async () => {
			if (!window.confirm("重置后将在云端登记为一台新设备，确定继续吗？")) return;
			try {
				await api("/api/config", { method: "POST", body: { regenerate_device_id: true } });
				state.configDirty = false;
				toast("设备 ID 已重置");
				await loadStatus(false);
			} catch (err) {
				toast(err.message, true);
			}
		});

		$("#serverForm").addEventListener("submit", async (e) => {
			e.preventDefault();
			const server = $("#cfgServer").value.trim();
			if (!server) {
				toast("请输入服务器地址", true);
				return;
			}
			const current = state.status ? state.status.server : "";
			if (server.replace(/\/+$/, "") === current) {
				state.serverDirty = false;
				toast("服务器地址未变化");
				return;
			}
			if (!window.confirm("切换服务器会清除当前登录状态，需要重新登录，确定继续吗？")) return;
			try {
				await api("/api/set-server", { method: "POST", body: { server: server } });
				state.serverDirty = false;
				state.configDirty = false;
				state.history.items = [];
				state.devices = [];
				toast("服务器地址已更新，请重新登录");
				await refreshAll(true);
			} catch (err) {
				toast(err.message, true);
			}
		});

		$("#logoutBtn").addEventListener("click", async () => {
			if (!window.confirm("确定退出登录吗？")) return;
			try {
				await api("/api/logout", { method: "POST" });
				state.userKey = "";
				state.configDirty = false;
				state.serverDirty = false;
				state.history.items = [];
				state.devices = [];
				toast("已退出登录");
				await refreshAll(true);
			} catch (err) {
				toast(err.message, true);
			}
		});
	}

	async function init() {
		bindEvents();
		try {
			await refreshAll(true);
		} catch (err) {
			if (!err || !err.panelToken) toast(err.message, true);
		}
		setInterval(poll, 6000);
	}

	document.addEventListener("DOMContentLoaded", init);
})();
