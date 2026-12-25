// 设备标识服务：校验客户端生成的 UUID 设备 ID，登记并保证全局唯一。
// device_id 归属首次登记的账号；同账号重复上报视为同一设备，跨账号冲突返回 409。

import { fail, nowSeconds, readJson } from "../honoApp/http.js";

const UUID_PATTERN = /^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$/;

export const DEVICE_ID_CONFLICT = "DEVICE_ID_CONFLICT";

function conflictError() {
	const error = new Error("设备 ID 已被其他账号占用");
	error.status = 409;
	error.code = DEVICE_ID_CONFLICT;
	return error;
}

// 规范化并校验设备 ID（标准 36 位 UUID，不区分大小写）；非法返回 null
export function normalizeDeviceId(value) {
	if (typeof value !== "string") return null;
	const id = value.trim().toLowerCase();
	return UUID_PATTERN.test(id) ? id : null;
}

// 新账号注册前校验设备 ID 未被任何账号登记；已存在一律视为冲突
export async function ensureDeviceAvailable(db, deviceId) {
	const row = await db
		.prepare("SELECT user_id FROM devices WHERE device_id = ?")
		.bind(deviceId)
		.first();
	if (row) throw conflictError();
}

export function cleanDeviceName(value, maxLength = 80) {
	return String(value ?? "")
		.replace(/[\r\n\t]/g, " ")
		.trim()
		.slice(0, maxLength);
}

// 登记设备：不存在则插入；同账号已存在则刷新名称与最近活跃时间并标记 duplicate。
// 首次登记时顺带认领该账号下同名且尚未绑定设备 ID 的历史会话与剪贴板记录，兼容旧版本数据。
export async function claimDevice(db, userId, deviceId, deviceName) {
	const name = cleanDeviceName(deviceName) || null;
	const now = nowSeconds();
	const existing = await db
		.prepare("SELECT user_id, name FROM devices WHERE device_id = ?")
		.bind(deviceId)
		.first();
	if (existing) {
		if (Number(existing.user_id) !== Number(userId)) throw conflictError();
		await db
			.prepare("UPDATE devices SET name = COALESCE(?, name), last_seen_at = ? WHERE device_id = ?")
			.bind(name, now, deviceId)
			.run();
		return { duplicate: true, name: name || existing.name || null };
	}

	try {
		await db
			.prepare(
				"INSERT INTO devices (device_id, user_id, name, created_at, last_seen_at) VALUES (?, ?, ?, ?, ?)",
			)
			.bind(deviceId, userId, name, now, now)
			.run();
	} catch (error) {
		// 并发登记时唯一键冲突：按已存在记录重新判定归属
		const row = await db
			.prepare("SELECT user_id, name FROM devices WHERE device_id = ?")
			.bind(deviceId)
			.first();
		if (!row) throw error;
		if (Number(row.user_id) !== Number(userId)) throw conflictError();
		await db
			.prepare("UPDATE devices SET name = COALESCE(?, name), last_seen_at = ? WHERE device_id = ?")
			.bind(name, now, deviceId)
			.run();
		return { duplicate: true, name: name || row.name || null };
	}

	if (name) {
		await db.batch([
			db
				.prepare(
					"UPDATE sessions SET device_id = ? WHERE user_id = ? AND device_id IS NULL AND device = ?",
				)
				.bind(deviceId, userId, name),
			db
				.prepare(
					"UPDATE clipboard SET device_id = ? WHERE user_id = ? AND device_id IS NULL AND device = ?",
				)
				.bind(deviceId, userId, name),
		]);
	}
	return { duplicate: false, name };
}

export function registerDeviceService(api) {
	// 客户端启动/登录后上报本机设备 ID，由服务端认证是否重复：
	// 同账号已登记返回 duplicate=true；其他账号占用返回 409 DEVICE_ID_CONFLICT。
	// 同时把当前会话绑定到该设备 ID，并用最新设备名更新设备记录。
	api.post("/device/register", async (c) => {
		const body = await readJson(c);
		if (!body) return fail(c, 400, "请求格式错误");
		const deviceId = normalizeDeviceId(body.deviceId);
		if (!deviceId) return fail(c, 400, "deviceId 必须为合法的 UUID");
		const name = cleanDeviceName(body.device) || null;
		const userId = c.get("userId");
		try {
			const result = await claimDevice(c.env.DB, userId, deviceId, name);
			await c.env.DB.prepare(
				"UPDATE sessions SET device_id = ?, device = COALESCE(?, device) WHERE token_hash = ? AND user_id = ?",
			)
				.bind(deviceId, name, c.get("sessionHash"), userId)
				.run();
			return c.json({ ok: true, device_id: deviceId, duplicate: result.duplicate });
		} catch (error) {
			if (error.code === DEVICE_ID_CONFLICT) {
				return c.json({ error: error.message, code: error.code }, 409);
			}
			if (Number(error?.status) >= 400 && Number(error?.status) <= 599) {
				return fail(c, error.status, error.message);
			}
			throw error;
		}
	});
}
