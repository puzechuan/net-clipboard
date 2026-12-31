(() => {
	const $ = (id) => document.getElementById(id);

	let toastTimer = null;
	function toast(message) {
		const el = $("toast");
		if (!el) return;
		el.textContent = message;
		el.classList.remove("hidden");
		clearTimeout(toastTimer);
		toastTimer = setTimeout(() => el.classList.add("hidden"), 2600);
	}

	function showNotice(message) {
		const el = $("notice");
		if (!el) return;
		el.textContent = message;
		el.classList.remove("hidden");
	}

	async function api(path, options = {}) {
		const opts = { credentials: "same-origin", ...options };
		if (opts.body !== undefined && typeof opts.body !== "string") {
			opts.body = JSON.stringify(opts.body);
			opts.headers = { "Content-Type": "application/json", ...(opts.headers || {}) };
		}
		const response = await fetch(path, opts);
		let data = {};
		try { data = await response.json(); } catch (_) {}
		if (!response.ok) {
			const err = new Error(data.error || `请求失败 (${response.status})`);
			err.status = response.status;
			throw err;
		}
		return data;
	}

	function formatTime(iso) {
		if (!iso) return "";
		const d = new Date(iso);
		if (Number.isNaN(d.getTime())) return iso;
		return d.toLocaleString("zh-CN", { hour12: false });
	}

	function shortPreview(text, max = 160) {
		const flat = String(text || "").replace(/\r/g, "\\r").replace(/\n/g, "\\n").replace(/\t/g, "\\t");
		return flat.length > max ? flat.slice(0, max) + "…" : flat;
	}

	// ---------------- 登录页 ----------------
	async function initLoginPage() {
		const status = await api("/api/init/status");
		if (!status.initialized) { location.href = "/init"; return; }
		$("loginForm").addEventListener("submit", async (e) => {
			e.preventDefault();
			const btn = $("submitBtn");
			btn.disabled = true;
			showNotice("");
			try {
				await api("/api/login", {
					method: "POST",
					body: { username: $("username").value.trim(), password: $("password").value },
				});
				const next = new URLSearchParams(location.search).get("next");
				location.href = next && next.startsWith("/") && !next.startsWith("//") ? next : "/";
			} catch (err) {
				showNotice(err.message);
				btn.disabled = false;
			}
		});
	}

	// ---------------- 初始化页 ----------------
	async function initSetupPage() {
		const status = await api("/api/init/status");
		if (status.initialized) { location.href = "/login"; return; }
		$("initForm").addEventListener("submit", async (e) => {
			e.preventDefault();
			const btn = $("submitBtn");
			btn.disabled = true;
			showNotice("");
			try {
				await api("/api/init", {
					method: "POST",
					body: {
						initKey: $("initKey").value.trim(),
						username: $("username").value.trim(),
						password: $("password").value,
					},
				});
				location.href = "/";
			} catch (err) {
				showNotice(err.message);
				btn.disabled = false;
			}
		});
	}

	// ---------------- 主面板 ----------------
	async function initDashboard() {
		let lastId = 0;
		let before = 0;
		let query = "";
		let searchTimer = null;
		let userEditing = false;

		const textarea = $("currentText");
		textarea.addEventListener("input", () => { userEditing = true; });

		try {
			const me = await api("/api/me");
			$("userName").textContent = me.user ? me.user.username : "-";
		} catch (err) {
			if (err.status === 401) { location.href = "/login"; return; }
		}

		api("/api/config").then((cfg) => {
			$("backendName").textContent = cfg.backend || "-";
			$("configInfo").textContent =
				`可用后端：${cfg.available_backends || "-"}\n` +
				`轮询间隔：${cfg.poll_interval} 秒\n` +
				`单条上限：${cfg.max_content_length} 字节\n` +
				`本机名称：${cfg.device_name || "默认"}`;
		}).catch(() => {});

		function updateCurrent(item) {
			if (!item) {
				$("clipMeta").textContent = "本机剪切板暂无内容";
				if (!userEditing) textarea.value = "";
				return;
			}
			lastId = Math.max(lastId, item.id || 0);
			$("clipMeta").textContent = `#${item.id} · ${formatTime(item.created_at)} · 来源 ${item.source || "local"}`;
			if (!userEditing) textarea.value = item.content || "";
		}

		async function refreshCurrent(live = true) {
			try {
				const data = await api(`/api/clipboard${live ? "?live=1" : ""}`);
				updateCurrent(data.item);
			} catch (err) {
				if (err.status === 401) location.href = "/login";
				else toast(err.message);
			}
		}

		async function loadHistory(reset = false) {
			if (reset) before = 0;
			const params = new URLSearchParams({ limit: "20" });
			if (before > 0) params.set("before", String(before));
			if (query) params.set("q", query);
			try {
				const data = await api(`/api/clipboard/history?${params.toString()}`);
				const list = $("historyList");
				if (reset) list.replaceChildren();
				for (const item of data.items || []) {
					const row = document.createElement("div");
					row.className = "history-item";

					const meta = document.createElement("div");
					meta.className = "history-meta";
					const left = document.createElement("span");
					left.textContent = `#${item.id} · ${formatTime(item.created_at)}`;
					const right = document.createElement("span");
					right.textContent = item.source || "local";
					meta.append(left, right);

					const preview = document.createElement("div");
					preview.className = "history-preview";
					preview.textContent = shortPreview(item.content);
					preview.title = "点击载入上方编辑框";
					preview.addEventListener("click", () => {
						textarea.value = item.content || "";
						userEditing = true;
						textarea.focus();
					});

					const actions = document.createElement("div");
					actions.className = "row history-actions";
					const applyBtn = document.createElement("button");
					applyBtn.className = "btn small";
					applyBtn.type = "button";
					applyBtn.textContent = "写入本机剪切板";
					applyBtn.addEventListener("click", async () => {
						try {
							await api("/api/clipboard", {
								method: "POST",
								body: { content: item.content, source: "web" },
							});
							userEditing = false;
							await refreshCurrent(false);
							await loadHistory(true);
							toast("已写入本机剪切板");
						} catch (err) { toast(err.message); }
					});
					const delBtn = document.createElement("button");
					delBtn.className = "btn small danger";
					delBtn.type = "button";
					delBtn.textContent = "删除";
					delBtn.addEventListener("click", async () => {
						try {
							await api(`/api/clipboard?id=${item.id}`, { method: "DELETE" });
							row.remove();
							toast("已删除");
						} catch (err) { toast(err.message); }
					});
					actions.append(applyBtn, delBtn);

					row.append(meta, preview, actions);
					list.append(row);
					before = item.id;
				}
				$("moreBtn").classList.toggle("hidden", !data.hasMore);
				$("historyMeta").textContent = data.items && data.items.length ? `已显示 ${list.children.length} 条` : "暂无匹配记录";
			} catch (err) {
				if (err.status === 401) location.href = "/login";
				else toast(err.message);
			}
		}

		$("refreshBtn").addEventListener("click", async () => {
			userEditing = false;
			await refreshCurrent(true);
			await loadHistory(true);
			toast("已刷新");
		});

		$("writeBtn").addEventListener("click", async () => {
			const content = textarea.value;
			if (!content) { toast("内容为空"); return; }
			try {
				const data = await api("/api/clipboard", {
					method: "POST",
					body: { content, source: "web" },
				});
				userEditing = false;
				updateCurrent(data.item);
				await loadHistory(true);
				toast(data.duplicate ? "内容与当前一致" : "已写入本机剪切板");
			} catch (err) { toast(err.message); }
		});

		$("copyBtn").addEventListener("click", async () => {
			try {
				await navigator.clipboard.writeText(textarea.value);
				toast("已复制到浏览器剪贴板");
			} catch (_) {
				textarea.select();
				document.execCommand("copy");
				toast("已复制");
			}
		});

		$("clearBtn").addEventListener("click", async () => {
			if (!confirm("确定清空全部剪切板历史？")) return;
			try {
				const data = await api("/api/clipboard", { method: "DELETE" });
				await refreshCurrent(false);
				await loadHistory(true);
				toast(`已清空 ${data.deleted} 条`);
			} catch (err) { toast(err.message); }
		});

		$("moreBtn").addEventListener("click", () => loadHistory(false));

		$("searchInput").addEventListener("input", (e) => {
			query = e.target.value.trim();
			clearTimeout(searchTimer);
			searchTimer = setTimeout(() => loadHistory(true), 300);
		});

		$("logoutBtn").addEventListener("click", async () => {
			try { await api("/api/logout", { method: "POST" }); } catch (_) {}
			location.href = "/login";
		});

		await refreshCurrent(true);
		await loadHistory(true);

		// 低成本轮询：仅当出现新记录且用户未编辑时更新
		setInterval(async () => {
			try {
				const data = await api(`/api/clipboard?after=${lastId}`);
				if (!data.unchanged && data.item) {
					updateCurrent(data.item);
					await loadHistory(true);
				}
			} catch (err) {
				if (err.status === 401) location.href = "/login";
			}
		}, 3000);
	}

	document.addEventListener("DOMContentLoaded", async () => {
		try {
			if ($("loginForm")) await initLoginPage();
			else if ($("initForm")) await initSetupPage();
			else if ($("currentText")) await initDashboard();
		} catch (err) {
			if ($("notice")) showNotice(err.message);
			else toast(err.message);
		}
	});
})();
