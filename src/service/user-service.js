// 用户服务：邮箱验证码注册、登录、退出、会话查询、修改密码

import { DEFAULT_PBKDF2_ITERATIONS, hashSecret, verifySecret } from "../crypto.js";
import { fail, failFromError, nowSeconds, publicUser, readJson } from "../honoApp/http.js";
import { signIn, signOut } from "../honoApp/security.js";
import {
	EmailCodeError,
	consumeEmailCode,
	normalizeEmail,
	requestEmailCode,
	validEmail,
} from "./email-code-service.js";
import { allowRegistration } from "./config-service.js";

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
	// 发送注册邮箱验证码
	api.post("/email-code", async (c) => {
		const { env } = c;
		if (!(await allowRegistration(env))) return fail(c, 403, "当前暂未开放注册");
		const body = await readJson(c);
		if (!body) return fail(c, 400, "请求格式错误");

		const email = normalizeEmail(body.email);
		const purpose = String(body.purpose ?? "register");
		if (purpose !== "register") return fail(c, 400, "purpose 参数无效");
		if (!validEmail(email)) return fail(c, 400, "邮箱格式不正确");

		const existing = await env.DB.prepare("SELECT id FROM users WHERE email = ?")
			.bind(email)
			.first();
		if (existing) return fail(c, 409, "该邮箱已注册，可直接登录");

		try {
			const result = await requestEmailCode(env, email, "register");
			return c.json({ ok: true, message: "验证码已发送，请查看邮箱", ...result });
		} catch (error) {
			if (error instanceof EmailCodeError) {
				const payload = { error: error.message };
				if (error.retryAfter) payload.retryAfter = error.retryAfter;
				return c.json(payload, error.status);
			}
			return failFromError(c, error);
		}
	});

	api.post("/register", async (c) => {
		const { env } = c;
		if (!(await allowRegistration(env))) return fail(c, 403, "当前暂未开放注册");
		const body = await readJson(c);
		if (!body) return fail(c, 400, "请求格式错误");

		const username = String(body.username ?? "").trim();
		const email = normalizeEmail(body.email);
		const code = String(body.code ?? "").trim();
		const password = String(body.password ?? "");

		if (!validUsername(username)) {
			return fail(c, 400, "用户名需为 3-32 位字母、数字、下划线或短横线");
		}
		if (!validEmail(email)) return fail(c, 400, "邮箱格式不正确");
		if (!validPassword(password)) {
			return fail(c, 400, "密码长度需在 8-128 位之间");
		}

		const usernameTaken = await env.DB.prepare("SELECT id FROM users WHERE username = ?")
			.bind(username)
			.first();
		if (usernameTaken) return fail(c, 409, "用户名已存在");
		const emailTaken = await env.DB.prepare("SELECT id FROM users WHERE email = ?")
			.bind(email)
			.first();
		if (emailTaken) return fail(c, 409, "该邮箱已注册");

		try {
			await consumeEmailCode(env, email, "register", code);
		} catch (error) {
			return failFromError(c, error);
		}

		const passwordHash = await hashSecret(password, iterations(env));
		const createdAt = nowSeconds();
		let result;
		try {
			result = await env.DB.prepare(
				"INSERT INTO users (username, email, password_hash, created_at, is_admin) VALUES (?, ?, ?, ?, 0)",
			)
				.bind(username, email, passwordHash, createdAt)
				.run();
		} catch {
			return fail(c, 409, "用户名或邮箱已被使用");
		}

		const userId = Number(result.meta?.last_row_id);
		const token = await signIn(c, userId, { device: body.device });
		const user = { id: userId, username, email, created_at: createdAt, is_admin: false };
		return c.json(wantsToken(c) ? { user, token } : { user }, 201);
	});

	api.post("/login", async (c) => {
		const body = await readJson(c);
		if (!body) return fail(c, 400, "请求格式错误");
		const identifier = String(body.username ?? "").trim();
		const password = String(body.password ?? "");

		const user = await c.env.DB.prepare(
			"SELECT id, username, email, password_hash, created_at, is_admin, disabled FROM users WHERE username = ? OR email = ?",
		)
			.bind(identifier, normalizeEmail(identifier))
			.first();
		if (!user || !(await verifySecret(password, user.password_hash))) {
			return fail(c, 401, "用户名或密码错误");
		}
		if (user.disabled) return fail(c, 403, "账号已被禁用，请联系管理员");

		const token = await signIn(c, user.id, { device: body.device });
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
			"SELECT id, username, email, created_at, is_admin FROM users WHERE id = ?",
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

	// 修改用户名（会话按 user_id 关联，改名不影响已登录设备）
	api.post("/me/username", async (c) => {
		const userId = c.get("userId");
		const body = await readJson(c);
		if (!body) return fail(c, 400, "请求格式错误");
		const username = String(body.username ?? "").trim();
		if (!validUsername(username)) {
			return fail(c, 400, "用户名需为 3-32 位字母、数字、下划线或短横线");
		}

		const taken = await c.env.DB.prepare("SELECT id FROM users WHERE username = ? AND id != ?")
			.bind(username, userId)
			.first();
		if (taken) return fail(c, 409, "用户名已存在");

		try {
			await c.env.DB.prepare("UPDATE users SET username = ? WHERE id = ?")
				.bind(username, userId)
				.run();
		} catch {
			return fail(c, 409, "用户名已存在");
		}

		const user = await c.env.DB.prepare(
			"SELECT id, username, email, created_at, is_admin FROM users WHERE id = ?",
		)
			.bind(userId)
			.first();
		if (!user) {
			await signOut(c);
			return fail(c, 401, "登录已失效");
		}
		return c.json({ user: publicUser(user) });
	});
}
