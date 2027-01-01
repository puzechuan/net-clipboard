import { getInitStatus, initAdmin } from "../api/user-api.js";
import { showNotice, toast } from "./auth-common.js";

const $ = (selector) => document.querySelector(selector);

// 系统已完成初始化时不再停留在此页
(async () => {
	try {
		const status = await getInitStatus();
		if (status?.initialized) location.replace("/login");
	} catch {
		/* 查询失败时保留当前页，提交时由服务端再次校验 */
	}
})();

$("#initForm").addEventListener("submit", async (event) => {
	event.preventDefault();
	const button = $("#initSubmit");
	$("#authNotice").classList.add("hidden");

	const username = $("#username").value.trim();
	const password = $("#password").value;
	const confirmPassword = $("#confirmPassword").value;
	const initKey = $("#initKey").value;

	if (!$("#username").checkValidity()) {
		showNotice("用户名需为 3-32 位字母、数字、下划线或短横线");
		return;
	}
	if (password.length < 8 || password.length > 128) {
		showNotice("密码长度需在 8-128 位之间");
		return;
	}
	if (password !== confirmPassword) {
		showNotice("两次输入的密码不一致");
		toast("两次输入的密码不一致", "error");
		return;
	}
	if (!initKey) {
		showNotice("请填写初始化密钥");
		return;
	}

	button.disabled = true;
	try {
		await initAdmin({ username, password, initKey });
		location.replace("/");
	} catch (error) {
		showNotice(error.message);
		toast(error.message, "error");
		button.disabled = false;
	}
});
