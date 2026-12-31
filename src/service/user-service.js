// 用户服务：邮箱验证码注册、登录、退出、会话查询、修改密码

import { DEFAULT_PBKDF2_ITERATIONS, hashSecret, verifySecret } from "../crypto.js";
import { fail, failFromError, nowSeconds, publicUser, readJson } from "../honoApp/http.js";
import { renewSessionCookie, signIn, signOut, touchSession } from "../honoApp/security.js";
import {
	EmailCodeError,
	consumeEmailCode,
	normalizeEmail,
	requestEmailCode,
	validEmail,
} from "./email-code-service.js";
import { allowRegistration } from "./config-service.js";
import { ensureDeviceAvailable, normalizeDeviceId } from "./device-service.js";

function hasInvalidDeviceId(body) {
	if (body.deviceId === undefined || body.deviceId === null || body.deviceId === "") return false;
	return !normalizeDeviceId(body.deviceId);
}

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

// 手机 App / Windows 桌面端 / Linux 客户端登录时在请求头带 X-Client: app、desktop 或 linux，
// 响应体额外返回会话 token；网页端只依赖 Set-Cookie，不在响应体暴露 token。
function wantsToken(c) {
	const client = (c.req.header("x-client") ?? "").toLowerCase();
	return client === "app" || client === "desktop" || client === "linux";
}

export function registerUserService(api) {
	// 发送邮箱验证码：register 注册（需开放注册且邮箱未注册）；reset 找回密码（邮箱须已注册）
	api.post("/email-code", async (c) => {
		const { env } = c;
		const body = await readJson(c);
		if (!body) return fail(c, 400, "请求格式错误");

		const email = normalizeEmail(body.email);
		const purpose = String(body.purpose ?? "register");
		if (purpose !== "register" && purpose !== "reset") return fail(c, 400, "purpose 参数无效");
		if (!validEmail(email)) return fail(c, 400, "邮箱格式不正确");

		const existing = await env.DB.prepare("SELECT id FROM users WHERE email = ?")
			.bind(email)
			.first();
		if (purpose === "register") {
			if (!(await allowRegistration(env))) return fail(c, 403, "当前暂未开放注册");
			if (existing) return fail(c, 409, "该邮箱已注册，可直接登录");
		} else if (!existing) {
			return fail(c, 404, "该邮箱未注册");
		}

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
		if (hasInvalidDeviceId(body)) return fail(c, 400, "deviceId 必须为合法的 UUID");
		// 注册前先校验设备 ID 是否被其他账号占用，避免建号后又因冲突失败
		if (body.deviceId) {
			try {
				await ensureDeviceAvailable(env.DB, normalizeDeviceId(body.deviceId));
			} catch (error) {
				return failFromError(c, error);
			}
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
		let token;
		try {
			token = await signIn(c, userId, { device: body.device, deviceId: body.deviceId });
		} catch (error) {
			return failFromError(c, error);
		}
		const user = { id: userId, username, email, created_at: createdAt, is_admin: false };
		return c.json(wantsToken(c) ? { user, token } : { user }, 201);
	});

	api.post("/login", async (c) => {
		const body = await readJson(c);
		if (!body) return fail(c, 400, "请求格式错误");
		const identifier = String(body.username ?? "").trim();
		const password = String(body.password ?? "");
		if (hasInvalidDeviceId(body)) return fail(c, 400, "deviceId 必须为合法的 UUID");

		const user = await c.env.DB.prepare(
			"SELECT id, username, email, password_hash, created_at, is_admin, disabled FROM users WHERE username = ? OR email = ?",
		)
			.bind(identifier, normalizeEmail(identifier))
			.first();
		if (!user || !(await verifySecret(password, user.password_hash))) {
			return fail(c, 401, "用户名或密码错误");
		}
		if (user.disabled) return fail(c, 403, "账号已被禁用，请联系管理员");

		let token;
		try {
			token = await signIn(c, user.id, { device: body.device, deviceId: body.deviceId });
		} catch (error) {
			return failFromError(c, error);
		}
		const payload = { user: publicUser(user) };
		if (wantsToken(c)) payload.token = token;
		return c.json(payload);
	});

	api.post("/logout", async (c) => {
		await signOut(c);
		return c.json({ ok: true });
	});

	// 登录状态心跳：各端每小时上报一次，刷新最近登录时间并顺延会话有效期；
	// 连续 7 天没有上报过的设备会话会失效并被清理
	api.post("/heartbeat", async (c) => {
		const result = await touchSession(c);
		if (!result) {
			await signOut(c);
			return fail(c, 401, "登录已失效");
		}
		renewSessionCookie(c);
		return c.json({
			ok: true,
			last_active_at: result.last_active_at,
			expires_at: result.expires_at,
			server_time: result.last_active_at,
		});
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

	// 修改密码：先校验发送到绑定邮箱的验证码（purpose change-password），当前会话保持登录
	api.post("/me/password", async (c) => {
		const userId = c.get("userId");
		const body = await readJson(c);
		if (!body) return fail(c, 400, "请求格式错误");
		const code = String(body.code ?? "").trim();
		const newPassword = String(body.newPassword ?? "");
		if (!validPassword(newPassword)) {
			return fail(c, 400, "新密码长度需在 8-128 位之间");
		}

		const user = await c.env.DB.prepare("SELECT email FROM users WHERE id = ?")
			.bind(userId)
			.first();
		if (!user) {
			await signOut(c);
			return fail(c, 401, "登录已失效");
		}
		if (!user.email) return fail(c, 400, "当前账号未绑定邮箱，请先换绑邮箱");

		try {
			await consumeEmailCode(c.env, user.email, "change-password", code);
		} catch (error) {
			return failFromError(c, error);
		}

		const newHash = await hashSecret(newPassword, iterations(c.env));
		await c.env.DB.prepare("UPDATE users SET password_hash = ? WHERE id = ?")
			.bind(newHash, userId)
			.run();
		return c.json({ ok: true });
	});

	// 向当前账号绑定邮箱发送修改密码验证码
	api.post("/me/password/code", async (c) => {
		const userId = c.get("userId");
		const user = await c.env.DB.prepare("SELECT email FROM users WHERE id = ?")
			.bind(userId)
			.first();
		if (!user) {
			await signOut(c);
			return fail(c, 401, "登录已失效");
		}
		if (!user.email) return fail(c, 400, "当前账号未绑定邮箱，请先换绑邮箱");

		try {
			const result = await requestEmailCode(c.env, user.email, "change-password");
			return c.json({ ok: true, message: "验证码已发送至绑定邮箱", ...result });
		} catch (error) {
			if (error instanceof EmailCodeError) {
				const payload = { error: error.message };
				if (error.retryAfter) payload.retryAfter = error.retryAfter;
				return c.json(payload, error.status);
			}
			return failFromError(c, error);
		}
	});

	// 换绑邮箱第一步：验证登录密码后，向新邮箱发送验证码（purpose change-email）
	// 适用于未绑定邮箱（如初始化管理员）或原邮箱已弃用的情况
	api.post("/me/email/code", async (c) => {
		const userId = c.get("userId");
		const body = await readJson(c);
		if (!body) return fail(c, 400, "请求格式错误");
		const password = String(body.password ?? "");
		const email = normalizeEmail(body.email);

		const user = await c.env.DB.prepare("SELECT email, password_hash FROM users WHERE id = ?")
			.bind(userId)
			.first();
		if (!user) {
			await signOut(c);
			return fail(c, 401, "登录已失效");
		}
		if (!(await verifySecret(password, user.password_hash))) {
			return fail(c, 401, "登录密码错误");
		}
		if (!validEmail(email)) return fail(c, 400, "邮箱格式不正确");
		if (user.email && email === user.email) {
			return fail(c, 400, "新邮箱与当前绑定邮箱相同");
		}
		const taken = await c.env.DB.prepare("SELECT id FROM users WHERE email = ? AND id != ?")
			.bind(email, userId)
			.first();
		if (taken) return fail(c, 409, "该邮箱已被其他账号使用");

		try {
			const result = await requestEmailCode(c.env, email, "change-email");
			return c.json({ ok: true, message: "验证码已发送至新邮箱", ...result });
		} catch (error) {
			if (error instanceof EmailCodeError) {
				const payload = { error: error.message };
				if (error.retryAfter) payload.retryAfter = error.retryAfter;
				return c.json(payload, error.status);
			}
			return failFromError(c, error);
		}
	});

	// 换绑邮箱第二步：登录密码 + 新邮箱 + 验证码，成功后会话保持登录
	api.post("/me/email", async (c) => {
		const userId = c.get("userId");
		const body = await readJson(c);
		if (!body) return fail(c, 400, "请求格式错误");
		const password = String(body.password ?? "");
		const email = normalizeEmail(body.email);
		const code = String(body.code ?? "").trim();

		const user = await c.env.DB.prepare("SELECT email, password_hash FROM users WHERE id = ?")
			.bind(userId)
			.first();
		if (!user) {
			await signOut(c);
			return fail(c, 401, "登录已失效");
		}
		if (!(await verifySecret(password, user.password_hash))) {
			return fail(c, 401, "登录密码错误");
		}
		if (!validEmail(email)) return fail(c, 400, "邮箱格式不正确");
		if (user.email && email === user.email) {
			return fail(c, 400, "新邮箱与当前绑定邮箱相同");
		}
		const taken = await c.env.DB.prepare("SELECT id FROM users WHERE email = ? AND id != ?")
			.bind(email, userId)
			.first();
		if (taken) return fail(c, 409, "该邮箱已被其他账号使用");

		try {
			await consumeEmailCode(c.env, email, "change-email", code);
		} catch (error) {
			return failFromError(c, error);
		}

		try {
			await c.env.DB.prepare("UPDATE users SET email = ? WHERE id = ?")
				.bind(email, userId)
				.run();
		} catch {
			return fail(c, 409, "该邮箱已被其他账号使用");
		}

		const updated = await c.env.DB.prepare(
			"SELECT id, username, email, created_at, is_admin FROM users WHERE id = ?",
		)
			.bind(userId)
			.first();
		return c.json({ ok: true, user: publicUser(updated) });
	});

	// 找回密码（公开）：邮箱 + 验证码重置密码，并撤销该账号全部登录会话
	api.post("/reset-password", async (c) => {
		const body = await readJson(c);
		if (!body) return fail(c, 400, "请求格式错误");
		const email = normalizeEmail(body.email);
		const code = String(body.code ?? "").trim();
		const newPassword = String(body.newPassword ?? "");
		if (!validEmail(email)) return fail(c, 400, "邮箱格式不正确");
		if (!validPassword(newPassword)) {
			return fail(c, 400, "新密码长度需在 8-128 位之间");
		}

		const user = await c.env.DB.prepare("SELECT id FROM users WHERE email = ?")
			.bind(email)
			.first();
		if (!user) return fail(c, 404, "该邮箱未注册");

		try {
			await consumeEmailCode(c.env, email, "reset", code);
		} catch (error) {
			return failFromError(c, error);
		}

		const newHash = await hashSecret(newPassword, iterations(c.env));
		await c.env.DB.batch([
			c.env.DB.prepare("UPDATE users SET password_hash = ? WHERE id = ?").bind(newHash, user.id),
			c.env.DB.prepare("DELETE FROM sessions WHERE user_id = ?").bind(user.id),
		]);
		return c.json({ ok: true });
	});
}
