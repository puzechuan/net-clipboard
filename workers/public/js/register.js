import { getMe, register, sendEmailCode } from "../api/user-api.js";
import { getConfig } from "../api/config-api.js";
import { nextTarget, showNotice, startCountdown, toast, validEmail } from "./auth-common.js";

const $ = (selector) => document.querySelector(selector);
let registrationOpen = true;

// 管理后台关闭注册时，禁用表单并给出提示
(async () => {
	try {
		const config = await getConfig();
		if (config && config.allow_registration === false) {
			registrationOpen = false;
			showNotice("当前暂未开放注册，请联系管理员。");
			$("#registerForm")
				.querySelectorAll("input, button")
				.forEach((el) => {
					el.disabled = true;
				});
		}
	} catch {
		/* 取不到配置时保持默认，提交时由服务端校验 */
	}
})();

// 把 next 参数带到登录入口
const next = new URLSearchParams(location.search).get("next");
if (next) {
	const link = $("#loginLink");
	if (link) link.href = `/login?next=${encodeURIComponent(next)}`;
}

// 已经登录的用户不需要停留在注册页
(async () => {
	try {
		await getMe();
		location.replace(nextTarget());
	} catch {
		/* 未登录，停留在当前页 */
	}
})();

const sendCodeBtn = $("#sendCodeBtn");
sendCodeBtn.addEventListener("click", async () => {
	if (!registrationOpen) {
		showNotice("当前暂未开放注册，请联系管理员。");
		return;
	}
	const email = $("#email").value.trim();
	if (!validEmail(email)) {
		showNotice("请输入正确的邮箱地址");
		toast("请输入正确的邮箱地址", "error");
		return;
	}
	$("#authNotice").classList.add("hidden");
	sendCodeBtn.disabled = true;
	try {
		const result = await sendEmailCode({ email, purpose: "register" });
		toast(result.message || "验证码已发送，请查看邮箱", "success");
		startCountdown(sendCodeBtn, 60);
	} catch (error) {
		sendCodeBtn.disabled = false;
		showNotice(error.message);
		toast(error.message, "error");
		const retryAfter = Number(error.data?.retryAfter);
		if (Number.isFinite(retryAfter) && retryAfter > 0) startCountdown(sendCodeBtn, retryAfter);
	}
});

$("#registerForm").addEventListener("submit", async (event) => {
	event.preventDefault();
	if (!registrationOpen) {
		showNotice("当前暂未开放注册，请联系管理员。");
		return;
	}
	const button = $("#registerSubmit");
	$("#authNotice").classList.add("hidden");

	const username = $("#username").value.trim();
	const email = $("#email").value.trim();
	const code = $("#code").value.trim();
	const password = $("#password").value;
	const confirmPassword = $("#confirmPassword").value;

	if (!$("#username").checkValidity()) {
		showNotice("请输入符合要求的用户名");
		return;
	}
	if (!validEmail(email)) {
		showNotice("请输入正确的邮箱地址");
		return;
	}
	if (!code) {
		showNotice("请填写邮箱验证码");
		return;
	}
	if (password !== confirmPassword) {
		showNotice("两次输入的密码不一致");
		toast("两次输入的密码不一致", "error");
		return;
	}

	button.disabled = true;
	try {
		await register({ username, email, code, password });
		location.replace(nextTarget());
	} catch (error) {
		showNotice(error.message);
		toast(error.message, "error");
		button.disabled = false;
	}
});
