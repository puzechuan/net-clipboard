import { getMe, login } from "../api/user-api.js";
import { getConfig } from "../api/config-api.js";
import { nextTarget, showNotice, toast } from "./auth-common.js";

const $ = (selector) => document.querySelector(selector);

// 管理后台关闭注册时隐藏注册入口
getConfig()
	.then((config) => {
		if (config && config.allow_registration === false) {
			const alt = $("#authAlt");
			if (alt) alt.classList.add("hidden");
		}
	})
	.catch(() => {
		/* 取不到配置时不处理 */
	});

// 把 next 参数带到注册/找回密码入口，完成后能回到原页面
const next = new URLSearchParams(location.search).get("next");
if (next) {
	const link = $("#registerLink");
	if (link) link.href = `/register?next=${encodeURIComponent(next)}`;
	const forgot = $("#forgotLink");
	if (forgot) forgot.href = `/reset?next=${encodeURIComponent(next)}`;
}

// 已经登录的用户不需要停留在登录页
(async () => {
	try {
		await getMe();
		location.replace(nextTarget());
	} catch {
		/* 未登录，停留在当前页 */
	}
})();

$("#loginForm").addEventListener("submit", async (event) => {
	event.preventDefault();
	const button = $("#loginSubmit");
	$("#authNotice").classList.add("hidden");
	button.disabled = true;
	try {
		await login({
			username: $("#username").value.trim(),
			password: $("#password").value,
		});
		location.replace(nextTarget());
	} catch (error) {
		showNotice(error.message);
		toast(error.message, "error");
		button.disabled = false;
	}
});
