// 控制台服务：管理员管理注册用户与注册开关，管理员和普通用户管理已登录设备。

import { fail, nowSeconds, parsePositiveInt, readJson } from "../honoApp/http.js";
import { SESSION_MAX_AGE } from "../honoApp/security.js";
import { allowRegistration, setSetting } from "./config-service.js";

const SESSION_ID_LENGTH = 16;
const DEFAULT_PAGE_SIZE = 10;
const MAX_PAGE_SIZE = 50;

// 解析 page / page_size 查询参数；非法值返回 null
function parsePaging(c) {
	const url = new URL(c.req.url);
	const rawPage = url.searchParams.get("page");
	const rawSize = url.searchParams.get("page_size");
	const page = rawPage === null || rawPage === "" ? 1 : parsePositiveInt(rawPage);
	const pageSize = rawSize === null || rawSize === "" ? DEFAULT_PAGE_SIZE : parsePositiveInt(rawSize);
	if (page === null || page === undefined) return null;
	if (pageSize === null || pageSize === undefined || pageSize > MAX_PAGE_SIZE) return null;
	return { page, pageSize, offset: (page - 1) * pageSize };
}

function pagingMeta(total, page, pageSize) {
	return {
		total,
		page,
		page_size: pageSize,
		total_pages: Math.max(1, Math.ceil(total / pageSize)),
	};
}

async function currentUser(c) {
	return c.env.DB.prepare(
		"SELECT id, username, email, is_admin, disabled FROM users WHERE id = ?",
	)
		.bind(c.get("userId"))
		.first();
}

async function requireAdmin(c) {
	const user = await currentUser(c);
	if (!user || !user.is_admin) return null;
	return user;
}

function parseId(value) {
	const id = Number(value);
	return Number.isSafeInteger(id) && id > 0 ? id : null;
}

// 移除设备后连带清理其剪贴板记录：仅当该设备已无活跃会话时才删除。
// 有 device_id 的设备按 device_id 精确清理（同名不同设备互不影响）；旧会话无 device_id 时回退按设备名。
// 须与删除会话的语句放在同一 batch 中、排在其后执行。
function purgeDeviceClipboard(db, userId, device, deviceId = null) {
	const now = nowSeconds();
	if (deviceId) {
		return db
			.prepare(
				`DELETE FROM clipboard WHERE user_id = ? AND device_id = ?
				 AND NOT EXISTS (
				   SELECT 1 FROM sessions s
				   WHERE s.user_id = ? AND s.device_id = ? AND s.expires_at > ?
				     AND COALESCE(s.last_active_at, s.created_at) > ?
				 )`,
			)
			.bind(userId, deviceId, userId, deviceId, now, now - SESSION_MAX_AGE);
	}
	return db
		.prepare(
			`DELETE FROM clipboard WHERE user_id = ? AND device IS ? AND device_id IS NULL
			 AND NOT EXISTS (
			   SELECT 1 FROM sessions s
			   WHERE s.user_id = ? AND s.device IS ? AND s.device_id IS NULL AND s.expires_at > ?
			     AND COALESCE(s.last_active_at, s.created_at) > ?
			 )`,
		)
		.bind(userId, device, userId, device, now, now - SESSION_MAX_AGE);
}

export function registerConsoleService(api) {
	// 已登录设备列表（分页）：管理员看全部（带用户名），普通用户只看自己的
	api.get("/console/sessions", async (c) => {
		const me = await currentUser(c);
		if (!me) return fail(c, 401, "登录已失效");
		const paging = parsePaging(c);
		if (!paging) return fail(c, 400, "分页参数无效");

		const now = nowSeconds();
		const cutoff = now - SESSION_MAX_AGE;
		const currentId = String(c.get("sessionHash") || "").slice(0, SESSION_ID_LENGTH);
		const where = me.is_admin
			? "WHERE s.expires_at > ? AND COALESCE(s.last_active_at, s.created_at) > ?"
			: "WHERE s.expires_at > ? AND COALESCE(s.last_active_at, s.created_at) > ? AND s.user_id = ?";
		const scopeParams = me.is_admin ? [now, cutoff] : [now, cutoff, me.id];

		const countRow = await c.env.DB.prepare(
			`SELECT COUNT(*) AS count FROM sessions s JOIN users u ON u.id = s.user_id ${where}`,
		)
			.bind(...scopeParams)
			.first();
		const total = Number(countRow?.count) || 0;

		const { results } = await c.env.DB.prepare(
			`SELECT substr(s.token_hash, 1, ${SESSION_ID_LENGTH}) AS id,
			        s.user_id, u.username, s.client, s.device, s.device_id, s.ip,
			        s.created_at, s.expires_at, s.last_active_at
			 FROM sessions s JOIN users u ON u.id = s.user_id
			 ${where}
			 ORDER BY (substr(s.token_hash, 1, ${SESSION_ID_LENGTH}) = ?) DESC, s.created_at DESC, s.token_hash ASC
			 LIMIT ? OFFSET ?`,
		)
			.bind(...scopeParams, currentId, paging.pageSize, paging.offset)
			.all();

		const sessions = (results || []).map((row) => ({
			id: row.id,
			user_id: row.user_id,
			...(me.is_admin ? { username: row.username } : {}),
			client: row.client,
			device:
				row.device ||
				(row.client === "app"
					? "手机 App"
					: row.client === "desktop"
						? "Windows 桌面端"
						: row.client === "linux"
							? "Linux 客户端"
							: "浏览器"),
			device_id: row.device_id ?? null,
			ip: row.ip ?? null,
			created_at: row.created_at,
			expires_at: row.expires_at,
			last_active_at: row.last_active_at ?? row.created_at,
			current: row.id === currentId,
		}));
		return c.json({ sessions, ...pagingMeta(total, paging.page, paging.pageSize) });
	});

	// 移除当前账号的其他全部已登录设备（管理员则移除全局除当前设备外的所有会话），
	// 被移除设备若已无活跃会话，其剪贴板记录一并删除
	api.delete("/console/sessions", async (c) => {
		const me = await currentUser(c);
		if (!me) return fail(c, 401, "登录已失效");

		const currentHash = String(c.get("sessionHash") || "");
		const scope = me.is_admin ? "token_hash != ?" : "user_id = ? AND token_hash != ?";
		const scopeParams = me.is_admin ? [currentHash] : [me.id, currentHash];

		// 先记下将被移除的（用户, 设备/设备ID）组合，删会话后逐设备清理剪贴板记录
		const { results: targets } = await c.env.DB.prepare(
			`SELECT DISTINCT user_id, device, device_id FROM sessions WHERE ${scope}`,
		)
			.bind(...scopeParams)
			.all();
		const results = await c.env.DB.batch([
			c.env.DB.prepare(`DELETE FROM sessions WHERE ${scope}`).bind(...scopeParams),
			...(targets || []).map((t) =>
				purgeDeviceClipboard(c.env.DB, t.user_id, t.device, t.device_id ?? null),
			),
		]);
		const clipboardDeleted = results
			.slice(1)
			.reduce((sum, r) => sum + (r.meta?.changes || 0), 0);
		return c.json({
			ok: true,
			deleted: results[0].meta?.changes || 0,
			clipboard_deleted: clipboardDeleted,
		});
	});

	// 移除某个已登录设备（删除对应会话，令其登录态立即失效）；
	// 该设备名下已无其他活跃会话时，其剪贴板记录一并删除
	api.delete("/console/sessions/:id", async (c) => {
		const me = await currentUser(c);
		if (!me) return fail(c, 401, "登录已失效");

		const sessionId = String(c.req.param("id") || "").toLowerCase();
		if (!/^[0-9a-f]{16}$/.test(sessionId)) return fail(c, 400, "设备标识无效");

		const target = me.is_admin
			? await c.env.DB.prepare(
					"SELECT user_id, device, device_id FROM sessions WHERE substr(token_hash, 1, ?) = ?",
				)
					.bind(SESSION_ID_LENGTH, sessionId)
					.first()
			: await c.env.DB.prepare(
					"SELECT user_id, device, device_id FROM sessions WHERE user_id = ? AND substr(token_hash, 1, ?) = ?",
				)
					.bind(me.id, SESSION_ID_LENGTH, sessionId)
					.first();
		if (!target) return fail(c, 404, "设备不存在或已退出");

		const deleteSession = me.is_admin
			? c.env.DB.prepare("DELETE FROM sessions WHERE substr(token_hash, 1, ?) = ?")
					.bind(SESSION_ID_LENGTH, sessionId)
			: c.env.DB.prepare(
					"DELETE FROM sessions WHERE user_id = ? AND substr(token_hash, 1, ?) = ?",
				)
					.bind(me.id, SESSION_ID_LENGTH, sessionId);
		const [result, purged] = await c.env.DB.batch([
			deleteSession,
			purgeDeviceClipboard(c.env.DB, target.user_id, target.device, target.device_id ?? null),
		]);

		const current = String(c.get("sessionHash") || "").slice(0, SESSION_ID_LENGTH) === sessionId;
		return c.json({
			ok: true,
			deleted: result.meta?.changes || 0,
			clipboard_deleted: purged.meta?.changes || 0,
			current,
		});
	});

	// 管理员：注册用户列表（分页）
	api.get("/console/users", async (c) => {
		const admin = await requireAdmin(c);
		if (!admin) return fail(c, 403, "仅管理员可操作");
		const paging = parsePaging(c);
		if (!paging) return fail(c, 400, "分页参数无效");

		const now = nowSeconds();
		const cutoff = now - SESSION_MAX_AGE;
		const countRow = await c.env.DB.prepare("SELECT COUNT(*) AS count FROM users").first();
		const total = Number(countRow?.count) || 0;

		const { results } = await c.env.DB.prepare(
			`SELECT u.id, u.username, u.email, u.is_admin, u.disabled, u.created_at,
			        (SELECT COUNT(*) FROM sessions s WHERE s.user_id = u.id AND s.expires_at > ?
			           AND COALESCE(s.last_active_at, s.created_at) > ?) AS session_count
			 FROM users u
			 ORDER BY u.is_admin DESC, u.id ASC
			 LIMIT ? OFFSET ?`,
		)
			.bind(now, cutoff, paging.pageSize, paging.offset)
			.all();

		const users = (results || []).map((row) => ({
			id: row.id,
			username: row.username,
			email: row.email ?? null,
			is_admin: Boolean(row.is_admin),
			disabled: Boolean(row.disabled),
			created_at: row.created_at,
			session_count: Number(row.session_count) || 0,
		}));
		return c.json({ users, ...pagingMeta(total, paging.page, paging.pageSize) });
	});

	// 管理员：禁用 / 启用普通用户（禁用时同时撤销该用户所有登录设备）
	api.patch("/console/users/:id", async (c) => {
		const admin = await requireAdmin(c);
		if (!admin) return fail(c, 403, "仅管理员可操作");

		const id = parseId(c.req.param("id"));
		if (!id) return fail(c, 400, "用户标识无效");
		const body = await readJson(c);
		if (!body || typeof body.disabled !== "boolean") return fail(c, 400, "请求格式错误");

		const target = await c.env.DB.prepare("SELECT id, username, is_admin FROM users WHERE id = ?")
			.bind(id)
			.first();
		if (!target) return fail(c, 404, "用户不存在");
		if (target.id === admin.id) return fail(c, 400, "不能修改当前登录账号");
		if (target.is_admin) return fail(c, 400, "不能修改管理员账号");

		if (body.disabled) {
			await c.env.DB.batch([
				c.env.DB.prepare("UPDATE users SET disabled = 1 WHERE id = ?").bind(id),
				c.env.DB.prepare("DELETE FROM sessions WHERE user_id = ?").bind(id),
			]);
		} else {
			await c.env.DB.prepare("UPDATE users SET disabled = 0 WHERE id = ?").bind(id).run();
		}
		return c.json({
			ok: true,
			user: { id: target.id, username: target.username, disabled: body.disabled },
		});
	});

	// 管理员：删除普通用户及其剪贴板、登录设备
	api.delete("/console/users/:id", async (c) => {
		const admin = await requireAdmin(c);
		if (!admin) return fail(c, 403, "仅管理员可操作");

		const id = parseId(c.req.param("id"));
		if (!id) return fail(c, 400, "用户标识无效");

		const target = await c.env.DB.prepare(
			"SELECT id, username, email, is_admin FROM users WHERE id = ?",
		)
			.bind(id)
			.first();
		if (!target) return fail(c, 404, "用户不存在");
		if (target.id === admin.id) return fail(c, 400, "不能删除当前登录账号");
		if (target.is_admin) return fail(c, 400, "不能删除管理员账号");

		const statements = [
			c.env.DB.prepare("DELETE FROM clipboard WHERE user_id = ?").bind(id),
			c.env.DB.prepare("DELETE FROM sessions WHERE user_id = ?").bind(id),
			c.env.DB.prepare("DELETE FROM devices WHERE user_id = ?").bind(id),
			c.env.DB.prepare("DELETE FROM users WHERE id = ?").bind(id),
		];
		if (target.email) {
			statements.push(
				c.env.DB.prepare("DELETE FROM email_codes WHERE email = ?").bind(target.email),
			);
		}
		await c.env.DB.batch(statements);
		return c.json({ ok: true, deleted: 1 });
	});

	// 管理员：读取系统设置
	api.get("/console/settings", async (c) => {
		const admin = await requireAdmin(c);
		if (!admin) return fail(c, 403, "仅管理员可操作");
		return c.json({ allow_registration: await allowRegistration(c.env) });
	});

	// 管理员：更新系统设置（目前仅是否允许注册）
	api.put("/console/settings", async (c) => {
		const admin = await requireAdmin(c);
		if (!admin) return fail(c, 403, "仅管理员可操作");

		const body = await readJson(c);
		if (!body || typeof body.allow_registration !== "boolean") {
			return fail(c, 400, "请求格式错误");
		}
		await setSetting(c.env, "allow_registration", body.allow_registration ? "1" : "0");
		return c.json({ allow_registration: await allowRegistration(c.env) });
	});
}
