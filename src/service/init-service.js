// 初始化服务：首次部署时通过网页端 /init 创建管理员账号。
// 注册密钥只以 SHA-256 摘要保存在环境变量 INIT_SECRET_SHA256 中，不保存原文。

import {
	DEFAULT_PBKDF2_ITERATIONS,
	constantTimeEqual,
	hashSecret,
	sha256Hex,
} from "../crypto.js";
import { fail, failFromError, nowSeconds, publicUser, readJson } from "../honoApp/http.js";
import { signIn } from "../honoApp/security.js";
import { isInitialized } from "./init-state.js";

const encoder = new TextEncoder();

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

// 把用户输入的密钥做 SHA-256 后与配置的摘要做恒定时间比较
async function verifyInitKey(env, input) {
	const expected = String(env.INIT_SECRET_SHA256 ?? "").trim().toLowerCase();
	if (!expected) return false;
	const actual = await sha256Hex(String(input ?? ""));
	return constantTimeEqual(encoder.encode(actual), encoder.encode(expected));
}

export function registerInitService(api) {
	api.get("/init/status", async (c) => {
		return c.json({ initialized: await isInitialized(c.env) });
	});

	api.post("/init", async (c) => {
		const { env } = c;
		if (await isInitialized(env)) return fail(c, 409, "系统已初始化，无法重复执行");
		if (!String(env.INIT_SECRET_SHA256 ?? "").trim()) {
			return fail(c, 503, "服务端未配置初始化密钥摘要");
		}

		const body = await readJson(c);
		if (!body) return fail(c, 400, "请求格式错误");

		const username = String(body.username ?? "").trim();
		const password = String(body.password ?? "");
		const initKey = String(body.initKey ?? "");

		if (!validUsername(username)) {
			return fail(c, 400, "用户名需为 3-32 位字母、数字、下划线或短横线");
		}
		if (!validPassword(password)) {
			return fail(c, 400, "密码长度需在 8-128 位之间");
		}
		if (!initKey) return fail(c, 400, "请填写初始化密钥");
		if (!(await verifyInitKey(env, initKey))) {
			return fail(c, 403, "初始化密钥不正确");
		}

		const passwordHash = await hashSecret(password, iterations(env));
		const createdAt = nowSeconds();
		let result;
		try {
			// 条件插入：并发情况下最多只有一个请求能创建出第一个管理员
			result = await env.DB.prepare(
				"INSERT INTO users (username, email, password_hash, created_at, is_admin) SELECT ?, NULL, ?, ?, 1 WHERE NOT EXISTS (SELECT 1 FROM users WHERE is_admin = 1)",
			)
				.bind(username, passwordHash, createdAt)
				.run();
		} catch {
			return fail(c, 409, "用户名已被使用");
		}
		if (!result.meta?.changes) {
			return fail(c, 409, "系统已初始化，无法重复执行");
		}

		const userId =
			Number(result.meta?.last_row_id) ||
			(await env.DB.prepare("SELECT id FROM users WHERE username = ?").bind(username).first())?.id;
		if (!userId) return fail(c, 500, "创建管理员失败");

		let token;
		try {
			token = await signIn(c, userId, { device: body.device, deviceId: body.deviceId });
		} catch (error) {
			return failFromError(c, error);
		}
		const user = { id: userId, username, email: null, created_at: createdAt, is_admin: true };
		const payload = { user: publicUser(user) };
		if ((c.req.header("x-client") ?? "").toLowerCase() === "app") payload.token = token;
		return c.json(payload, 201);
	});
}
