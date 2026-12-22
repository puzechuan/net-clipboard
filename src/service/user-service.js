// 用户服务：注册、登录、退出、会话查询、修改密码

import { DEFAULT_PBKDF2_ITERATIONS, hashSecret, verifySecret } from "../crypto.js";
import { fail, failFromError, nowSeconds, publicUser, readJson } from "../honoApp/http.js";
import { signIn, signOut } from "../honoApp/security.js";

function iterations(env) {
	const value = Number(env.PASSWORD_ITERATIONS);
	return Number.isInteger(value) && value >= 1000 && value <= 1000000
		? value
		: DEFAULT_PBKDF2_ITERATIONS;
}

function validUsername(value) {
	return /^[A-Za-z0-9_-]{3,32}$/.test(value);
}

function validPassword(value) {
	return typeof value === "string" && value.length >= 8 && value.length <= 128;
}

// 手机 App 登录时在请求头带 X-Client: app，响应体额外返回会话 token；
// 网页端只依赖 Set-Cookie，不在响应体暴露 token。
function wantsToken(c) {
	return (c.req.header("x-client") ?? "").toLowerCase() === "app";
}

export function registerUserService(api) {
	api.post("/register", async (c) => {
		const { env } = c;
		const body = await readJson(c);
		if (!body) return fail(c, 400, "请求格式错误");

		const username = String(body.username ?? "").trim();
		const password = String(body.password ?? "");
		if (!validUsername(username)) {
			return fail(c, 400, "用户名需为 3-32 位字母、数字、下划线或短横线");
		}
		if (!validPassword(password)) {
			return fail(c, 400, "密码长度需在 8-128 位之间");
		}

		const taken = await env.DB.prepare("SELECT id FROM users WHERE username = ?")
			.bind(username)
			.first();
		if (taken) return fail(c, 409, "用户名已存在");

		const passwordHash = await hashSecret(password, iterations(env));
		const createdAt = nowSeconds();
		let result;
		try {
			result = await env.DB.prepare(
				"INSERT INTO users (username, password_hash, created_at, is_admin) VALUES (?, ?, ?, 0)",
			)
				.bind(username, passwordHash, createdAt)
				.run();
		} catch {
			return fail(c, 409, "用户名已被使用");
		}

		const userId = Number(result.meta?.last_row_id);
		const token = await signIn(c, userId);
		const user = { id: userId, username, created_at: createdAt, is_admin: false };
		return c.json(wantsToken(c) ? { user, token } : { user }, 201);
	});

	api.post("/login", async (c) => {
		const body = await readJson(c);
		if (!body) return fail(c, 400, "请求格式错误");
		const username = String(body.username ?? "").trim();
		const password = String(body.password ?? "");

		const user = await c.env.DB.prepare(
			"SELECT id, username, password_hash, created_at, is_admin FROM users WHERE username = ?",
		)
			.bind(username)
			.first();
		if (!user || !(await verifySecret(password, user.password_hash))) {
			return fail(c, 401, "用户名或密码错误");
		}

		const token = await signIn(c, user.id);
		const payload = { user: publicUser(user) };
		if (wantsToken(c)) payload.token = token;
		return c.json(payload);
	});

	api.post("/logout", async (c) => {
		await signOut(c);
		return c.json({ ok: true });
	});

	api.get("/me", async (c) => {
		const userId = c.get("userId");
		const user = await c.env.DB.prepare(
			"SELECT id, username, created_at, is_admin FROM users WHERE id = ?",
		)
			.bind(userId)
			.first();
		if (!user) {
			await signOut(c);
			return fail(c, 401, "登录已失效");
		}
		return c.json({ user: publicUser(user) });
	});

	api.post("/me/password", async (c) => {
		const userId = c.get("userId");
		const body = await readJson(c);
		if (!body) return fail(c, 400, "请求格式错误");
		const currentPassword = String(body.currentPassword ?? "");
		const newPassword = String(body.newPassword ?? "");
		if (!validPassword(newPassword)) {
			return fail(c, 400, "新密码长度需在 8-128 位之间");
		}

		const user = await c.env.DB.prepare("SELECT password_hash FROM users WHERE id = ?")
			.bind(userId)
			.first();
		if (!user || !(await verifySecret(currentPassword, user.password_hash))) {
			return fail(c, 401, "当前密码错误");
		}

		const newHash = await hashSecret(newPassword, iterations(c.env));
		await c.env.DB.prepare("UPDATE users SET password_hash = ? WHERE id = ?")
			.bind(newHash, userId)
			.run();
		return c.json({ ok: true });
	});
}
