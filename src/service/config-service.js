// 配置服务：服务端可调参数与系统设置（是否允许注册）
// /api/config 为公开接口，只暴露客户端展示需要的字段。

import { nowSeconds } from "../honoApp/http.js";

const DEFAULT_MAX_CONTENT_LENGTH = 100_000;
const SETTING_ALLOW_REGISTRATION = "allow_registration";

export function maxContentLength(env) {
	const configured = Number(env.MAX_CONTENT_LENGTH);
	return Number.isSafeInteger(configured) && configured > 0
		? configured
		: DEFAULT_MAX_CONTENT_LENGTH;
}

export async function getSetting(env, key) {
	const row = await env.DB.prepare("SELECT value FROM settings WHERE key = ?").bind(key).first();
	return row ? row.value : null;
}

export async function setSetting(env, key, value) {
	await env.DB.prepare(
		"INSERT INTO settings (key, value, updated_at) VALUES (?, ?, ?) ON CONFLICT(key) DO UPDATE SET value = excluded.value, updated_at = excluded.updated_at",
	)
		.bind(key, value, nowSeconds())
		.run();
}

// 未配置时默认允许注册
export async function allowRegistration(env) {
	return (await getSetting(env, SETTING_ALLOW_REGISTRATION)) !== "0";
}

export function registerConfigService(api) {
	api.get("/config", async (c) => {
		return c.json({
			max_content_length: maxContentLength(c.env),
			allow_registration: await allowRegistration(c.env),
		});
	});
}
