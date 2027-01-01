import { resetPassword, sendEmailCode } from "../api/user-api.js";
import { showNotice, startCountdown, toast, validEmail } from "./auth-common.js";

const $ = (selector) => document.querySelector(selector);

const sendCodeBtn = $("#sendCodeBtn");
sendCodeBtn.addEventListener("click", async () => {
	const email = $("#email").value.trim();
	if (!validEmail(email)) {
		showNotice("请输入正确的邮箱地址");
		toast("请输入正确的邮箱地址", "error");
		return;
	}
	$("#authNotice").classList.add("hidden");
	sendCodeBtn.disabled = true;
	try {
		const result = await sendEmailCode({ email, purpose: "reset" });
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

$("#resetForm").addEventListener("submit", async (event) => {
	event.preventDefault();
	const button = $("#resetSubmit");
	$("#authNotice").classList.add("hidden");

	const email = $("#email").value.trim();
	const code = $("#code").value.trim();
	const password = $("#password").value;
	const confirmPassword = $("#confirmPassword").value;

	if (!validEmail(email)) {
		showNotice("请输入正确的邮箱地址");
		return;
	}
	if (!code) {
		showNotice("请填写邮箱验证码");
		return;
	}
	if (password.length < 8) {
		showNotice("新密码长度至少 8 位");
		return;
	}
	if (password !== confirmPassword) {
		showNotice("两次输入的密码不一致");
		toast("两次输入的密码不一致", "error");
		return;
	}

	button.disabled = true;
	try {
		await resetPassword({ email, code, newPassword: password });
		toast("密码已重置，请使用新密码登录", "success");
		setTimeout(() => location.replace("/login"), 1200);
	} catch (error) {
		showNotice(error.message);
		toast(error.message, "error");
		button.disabled = false;
	}
});