// 剪贴板服务：手机端推送、网页端读取最新/历史、删除与清空（按登录用户隔离）

import { fail, failFromError, parsePositiveInt, publicClip, readJson } from "../honoApp/http.js";
import { SESSION_MAX_AGE } from "../honoApp/security.js";
import { maxContentLength } from "./config-service.js";
import { claimDevice, normalizeDeviceId } from "./device-service.js";

const DEFAULT_HISTORY_LIMIT = 20;
const MAX_HISTORY_LIMIT = 100;
const IDEMPOTENCY_WINDOW_MS = 5 * 60 * 1000;
const CONTENT_TYPE_LENGTH = 100;
const SOURCE_LENGTH = 50;
const DEVICE_LENGTH = 100;
const QUERY_LENGTH = 100;
const CLIENT_ID_LENGTH = 100;
const SESSION_ID_LENGTH = 16;

const SELECT_COLUMNS = `
	id,
	content,
	content_type,
	source,
	device,
	device_id,
	client_id,
	created_at
`;

function businessError(status, message) {
	const error = new Error(message);
	error.status = status;
	return error;
}

function parsePushPayload(body, maxLength) {
	if (!body || typeof body !== "object" || Array.isArray(body)) {
		throw businessError(400, "请求体必须是 JSON 对象");
	}
	if (typeof body.content !== "string" || body.content.length === 0) {
		throw businessError(400, "字段 content 必填且必须是非空字符串");
	}
	if (body.content.length > maxLength) {
		throw businessError(400, `字段 content 超过 ${maxLength} 字符上限`);
	}

	const optional = (value, max) => {
		if (value === undefined || value === null || value === "") return null;
		if (typeof value !== "string" || value.length > max) return undefined;
		return value;
	};

	const contentType = optional(body.contentType, CONTENT_TYPE_LENGTH) ?? "text/plain";
	const source = optional(body.source, SOURCE_LENGTH) ?? "phone";
	const device = optional(body.device, DEVICE_LENGTH);
	const clientId = optional(body.clientId, CLIENT_ID_LENGTH);
	if (device === undefined || clientId === undefined) {
		throw businessError(400, "可选字段类型错误或长度超出上限");
	}
	let deviceId = null;
	if (body.deviceId !== undefined && body.deviceId !== null && body.deviceId !== "") {
		deviceId = normalizeDeviceId(body.deviceId);
		if (!deviceId) throw businessError(400, "字段 deviceId 必须为合法的 UUID");
	}

	return { content: body.content, contentType, source, device, deviceId, clientId };
}

async function getLatest(db, userId) {
	const { results } = await db
		.prepare(`SELECT ${SELECT_COLUMNS} FROM clipboard WHERE user_id = ? ORDER BY id DESC LIMIT 1`)
		.bind(userId)
		.all();
	return results[0] ?? null;
}

// 解析可选的 deviceId 查询参数：未传或空串表示不筛选，非法返回 undefined
function parseDeviceIdQuery(value) {
	if (value === undefined || value === null || value === "") return null;
	return normalizeDeviceId(value) ?? undefined;
}

// 解析可选的 device 查询参数：未传或空串表示不筛选，超长返回 undefined 表示非法
function parseDeviceQuery(value) {
	if (value === undefined || value === null || value === "") return null;
	if (typeof value !== "string" || value.length > DEVICE_LENGTH) return undefined;
	return value;
}

// 同一账号下按内容精确去重：已有相同内容时直接返回旧记录，不再新增
async function findByContent(db, userId, content) {
	const row = await db
		.prepare(`SELECT ${SELECT_COLUMNS} FROM clipboard WHERE user_id = ? AND content = ? ORDER BY id DESC LIMIT 1`)
		.bind(userId, content)
		.first();
	return row ?? null;
}

// 全局关键词搜索：跨设备匹配 content 与 device，字面量中的 %/_ 需转义避免被当作通配符
function parseQueryKeyword(value) {
	if (value === undefined || value === null || value === "") return null;
	if (typeof value !== "string" || value.length > QUERY_LENGTH) return undefined;
	return value.trim() || null;
}

function likePattern(value) {
	return `%${value.replace(/[\\%_]/g, (ch) => `\\${ch}`)}%`;
}

async function getHistory(db, userId, limit, before, device = null, query = null, deviceId = null) {
	const conditions = ["user_id = ?"];
	const params = [userId];
	if (deviceId !== null) {
		conditions.push("device_id = ?");
		params.push(deviceId);
	} else if (device !== null) {
		conditions.push("device = ?");
		params.push(device);
	}
	if (query !== null) {
		const pattern = likePattern(query);
		conditions.push("(content LIKE ? ESCAPE '\\' OR device LIKE ? ESCAPE '\\')");
		params.push(pattern, pattern);
	}
	if (before !== null) {
		conditions.push("id < ?");
		params.push(before);
	}
	const { results } = await db
		.prepare(
			`SELECT ${SELECT_COLUMNS} FROM clipboard WHERE ${conditions.join(" AND ")} ORDER BY id DESC LIMIT ?`,
		)
		.bind(...params, limit + 1)
		.all();
	return {
		items: results.slice(0, limit),
		hasMore: results.length > limit,
	};
}

async function pushEntry(db, userId, payload) {
	if (payload.clientId) {
		const since = new Date(Date.now() - IDEMPOTENCY_WINDOW_MS).toISOString();
		const existing = await db
			.prepare(
				`SELECT ${SELECT_COLUMNS} FROM clipboard
				 WHERE user_id = ? AND client_id = ? AND created_at >= ?
				 ORDER BY id DESC LIMIT 1`,
			)
			.bind(userId, payload.clientId, since)
			.first();
		if (existing) return { item: existing, duplicate: true };
	}

	// 跨端去重：相同内容无论来自哪个设备/客户端都不再重复上传
	const sameContent = await findByContent(db, userId, payload.content);
	if (sameContent) return { item: sameContent, duplicate: true };

	const createdAt = new Date().toISOString();
	const { meta } = await db
		.prepare(
			`INSERT INTO clipboard (user_id, content, content_type, source, device, device_id, client_id, created_at)
			 VALUES (?, ?, ?, ?, ?, ?, ?, ?)`,
		)
		.bind(
			userId,
			payload.content,
			payload.contentType,
			payload.source,
			payload.device,
			payload.deviceId ?? null,
			payload.clientId,
			createdAt,
		)
		.run();

	const item = await db
		.prepare(`SELECT ${SELECT_COLUMNS} FROM clipboard WHERE id = ? AND user_id = ?`)
		.bind(meta?.last_row_id, userId)
		.first();
	return { item, duplicate: false };
}

async function deleteEntries(db, userId, id, device = null, deviceId = null) {
	if (id !== null) {
		const info = await db
			.prepare("DELETE FROM clipboard WHERE id = ? AND user_id = ?")
			.bind(id, userId)
			.run();
		return info.meta?.changes ?? 0;
	}
	if (deviceId !== null) {
		const info = await db
			.prepare("DELETE FROM clipboard WHERE user_id = ? AND device_id = ?")
			.bind(userId, deviceId)
			.run();
		return info.meta?.changes ?? 0;
	}
	if (device !== null) {
		const info = await db
			.prepare("DELETE FROM clipboard WHERE user_id = ? AND device = ?")
			.bind(userId, device)
			.run();
		return info.meta?.changes ?? 0;
	}
	const info = await db.prepare("DELETE FROM clipboard WHERE user_id = ?").bind(userId).run();
	return info.meta?.changes ?? 0;
}

export function registerClipboardService(api) {
	// 推送一条剪贴板内容（手机端调用）
	api.post("/clipboard", async (c) => {
		try {
			const body = await readJson(c);
			const payload = parsePushPayload(body, maxContentLength(c.env));
			const userId = c.get("userId");
			if (payload.deviceId) {
				// 显式携带设备 ID：校验归属并登记（跨账号占用返回 409，同账号重复视为同一设备）
				await claimDevice(c.env.DB, userId, payload.deviceId, payload.device);
			}
			// 未显式带设备 ID/设备名时，沿用当前登录会话的绑定，保证能按设备归类查看
			if (!payload.deviceId || !payload.device) {
				const session = await c.env.DB.prepare(
					"SELECT device, device_id FROM sessions WHERE token_hash = ?",
				)
					.bind(c.get("sessionHash"))
					.first();
				if (!payload.deviceId && session?.device_id) payload.deviceId = session.device_id;
				if (!payload.device && session?.device) payload.device = session.device;
			}
			const { item, duplicate } = await pushEntry(c.env.DB, userId, payload);
			return c.json({ item: publicClip(item), duplicate }, duplicate ? 200 : 201);
		} catch (error) {
			return failFromError(c, error);
		}
	});

	// 当前账号的已登录设备：优先按 device_id 聚合多次登录，旧会话无 device_id 时按设备名回退聚合
	// 不同设备 ID 即使设备名相同也会作为两台独立设备展示；last_login_at 取该设备最近一次心跳/活跃时间
	api.get("/clipboard/devices", async (c) => {
		const userId = c.get("userId");
		const currentId = String(c.get("sessionHash") || "").slice(0, SESSION_ID_LENGTH);
		const now = Math.floor(Date.now() / 1000);
		const { results } = await c.env.DB.prepare(
			`SELECT substr(token_hash, 1, ${SESSION_ID_LENGTH}) AS id, client, device, device_id, created_at, last_active_at
			 FROM sessions
			 WHERE user_id = ? AND expires_at > ?
			   AND COALESCE(last_active_at, created_at) > ?
			 ORDER BY created_at DESC`,
		)
			.bind(userId, now, now - SESSION_MAX_AGE)
			.all();

		const grouped = new Map();
		for (const row of results || []) {
			const deviceId = row.device_id || null;
			const device =
				(row.device ||
					(row.client === "app"
						? "手机 App"
						: row.client === "desktop"
							? "Windows 桌面端"
							: row.client === "linux"
								? "Linux 客户端"
								: "浏览器"));
			const key = deviceId ? `id:${deviceId}` : `name:${device}`;
			const activeAt = Number(row.last_active_at ?? row.created_at) || 0;
			const existing = grouped.get(key);
			if (!existing) {
				grouped.set(key, {
					device,
					device_id: deviceId,
					client: row.client,
					current: row.id === currentId,
					last_login_at: activeAt,
					last_active_at: activeAt,
					session_ids: [row.id],
				});
			} else {
				if (row.id === currentId) existing.current = true;
				existing.session_ids.push(row.id);
				if (activeAt > existing.last_login_at) {
					existing.last_login_at = activeAt;
					existing.last_active_at = activeAt;
				}
			}
		}
		// session_ids 供前端右键「移除设备」精确撤销该设备名下全部会话；
		// current_session_id 让前端排除当前会话，避免移除自己导致掉线。
		return c.json({ devices: Array.from(grouped.values()), current_session_id: currentId });
	});

	// 读取最新一条；?after=<id> 用于低成本轮询
	api.get("/clipboard", async (c) => {
		const after = parsePositiveInt(c.req.query("after"));
		if (after === undefined) return fail(c, 400, "查询参数 after 必须为正整数");
		const item = await getLatest(c.env.DB, c.get("userId"));
		const unchanged = after !== null && item !== null && item.id <= after;
		return c.json({ item: item ? publicClip(item) : null, unchanged });
	});

	// 历史记录：?limit=1..100&before=<id>&device=<设备名>&q=<关键词>
	// q 为跨设备全局搜索（content / device），与 device 筛选可叠加
	api.get("/clipboard/history", async (c) => {
		const rawLimit = c.req.query("limit");
		const limit = rawLimit === undefined ? DEFAULT_HISTORY_LIMIT : Number(rawLimit);
		if (!Number.isInteger(limit) || limit < 1 || limit > MAX_HISTORY_LIMIT) {
			return fail(c, 400, `查询参数 limit 必须为 1-${MAX_HISTORY_LIMIT} 的整数`);
		}
		const before = parsePositiveInt(c.req.query("before"));
		if (before === undefined) return fail(c, 400, "查询参数 before 必须为正整数");
		const device = parseDeviceQuery(c.req.query("device"));
		if (device === undefined) return fail(c, 400, `查询参数 device 长度不能超过 ${DEVICE_LENGTH}`);
		const deviceId = parseDeviceIdQuery(c.req.query("deviceId"));
		if (deviceId === undefined) return fail(c, 400, "查询参数 deviceId 必须为合法的 UUID");
		const query = parseQueryKeyword(c.req.query("q"));
		if (query === undefined) return fail(c, 400, `查询参数 q 长度不能超过 ${QUERY_LENGTH}`);
		const { items, hasMore } = await getHistory(
			c.env.DB,
			c.get("userId"),
			limit,
			before,
			device,
			query,
			deviceId,
		);
		return c.json({ items: items.map(publicClip), hasMore });
	});

	// 删除单条（?id=）、清空指定设备（?device=）或清空全部
	api.delete("/clipboard", async (c) => {
		const id = parsePositiveInt(c.req.query("id"));
		if (id === undefined) return fail(c, 400, "查询参数 id 必须为正整数");
		const device = parseDeviceQuery(c.req.query("device"));
		if (device === undefined) return fail(c, 400, `查询参数 device 长度不能超过 ${DEVICE_LENGTH}`);
		const deviceId = parseDeviceIdQuery(c.req.query("deviceId"));
		if (deviceId === undefined) return fail(c, 400, "查询参数 deviceId 必须为合法的 UUID");
		const deleted = await deleteEntries(c.env.DB, c.get("userId"), id, device, deviceId);
		return c.json({ deleted });
	});
}
