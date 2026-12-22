// 登录/注册页共用的小工具：提示、跳转目标、错误展示与 HTML 转义

const $ = (selector) => document.querySelector(selector);

let toastTimer;
export function toast(message, type = "info") {
	const el = $("#toast");
	if (!el) return;
	el.textContent = message;
	el.className = `toast ${type}`;
	clearTimeout(toastTimer);
	toastTimer = setTimeout(() => el.classList.add("hidden"), 3000);
}

// 会话被其他端移除或过期：统一提示后跳回登录页（防重复触发）
let sessionExpiring = false;
export function expireSession() {
	if (sessionExpiring) return;
	sessionExpiring = true;
	toast("登录已过期，请重新登录", "error");
	setTimeout(() => {
		location.replace(`/login?next=${encodeURIComponent(location.pathname)}`);
	}, 1600);
}

// 只接受站内相对路径，避免登录后被带到外部地址
export function nextTarget() {
	const raw = new URLSearchParams(location.search).get("next");
	if (!raw || !raw.startsWith("/") || raw.startsWith("//")) return "/";
	return raw;
}

export function showNotice(message) {
	const el = $("#authNotice");
	if (!el) return;
	el.textContent = message;
	el.classList.remove("hidden");
}

export function escapeHtml(value) {
	return String(value ?? "")
		.replace(/&/g, "&amp;")
		.replace(/</g, "&lt;")
		.replace(/>/g, "&gt;")
		.replace(/"/g, "&quot;")
		.replace(/'/g, "&#39;");
}

export function validEmail(value) {
	return /^[^\s@]+@[^\s@]+\.[^\s@]{2,}$/.test(String(value ?? "").trim());
}

// 验证码按钮倒计时：seconds <= 0 时直接恢复可用
export function startCountdown(button, seconds = 60, idleText = "获取验证码") {
	if (!button) return;
	clearInterval(button._countdownTimer);
	if (seconds <= 0) {
		button.disabled = false;
		button.textContent = idleText;
		return;
	}

	let remaining = seconds;
	button.disabled = true;
	button.textContent = `${remaining} 秒后重发`;
	button._countdownTimer = setInterval(() => {
		remaining -= 1;
		if (remaining <= 0) {
			clearInterval(button._countdownTimer);
			button.disabled = false;
			button.textContent = idleText;
			return;
		}
		button.textContent = `${remaining} 秒后重发`;
	}, 1000);
}
