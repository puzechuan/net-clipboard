import { getMe, register } from "../api/user-api.js";
import { nextTarget, showNotice, toast } from "./auth-common.js";

const $ = (selector) => document.querySelector(selector);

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

$("#registerForm").addEventListener("submit", async (event) => {
	event.preventDefault();
	const button = $("#registerSubmit");
	$("#authNotice").classList.add("hidden");

	const username = $("#username").value.trim();
	const password = $("#password").value;
	const confirmPassword = $("#confirmPassword").value;

	if (!$("#username").checkValidity()) {
		showNotice("请输入符合要求的用户名");
		return;
	}
	if (password !== confirmPassword) {
		showNotice("两次输入的密码不一致");
		toast("两次输入的密码不一致", "error");
		return;
	}

	button.disabled = true;
	try {
		await register({ username, password });
		location.replace(nextTarget());
	} catch (error) {
		showNotice(error.message);
		toast(error.message, "error");
		button.disabled = false;
	}
});
