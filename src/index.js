import {
	API_VERSION,
	LIMITS,
	apiError,
	authenticate,
	contract,
	json,
	parsePushPayload,
	preflight,
} from "./api.js";

const SELECT_COLUMNS = `
	id,
	content,
	content_type AS contentType,
	source,
	device,
	client_id AS clientId,
	created_at AS createdAt
`;

function parseId(value) {
	if (value === null || value === undefined || value === "") return null;
	const id = Number(value);
	return Number.isSafeInteger(id) && id > 0 ? id : undefined;
}

async function getLatest(db) {
	const { results } = await db
		.prepare(`SELECT ${SELECT_COLUMNS} FROM clipboard ORDER BY id DESC LIMIT 1`)
		.all();
	return results[0] ?? null;
}

async function getHistory(db, limit, before) {
	const sql = before
		? `SELECT ${SELECT_COLUMNS} FROM clipboard WHERE id < ? ORDER BY id DESC LIMIT ?`
		: `SELECT ${SELECT_COLUMNS} FROM clipboard ORDER BY id DESC LIMIT ?`;
	const statement = before
		? db.prepare(sql).bind(before, limit + 1)
		: db.prepare(sql).bind(limit + 1);
	const { results } = await statement.all();
	return {
		items: results.slice(0, limit),
		hasMore: results.length > limit,
	};
}

async function pushEntry(db, payload) {
	if (payload.clientId) {
		const since = new Date(Date.now() - LIMITS.idempotencyWindowMs).toISOString();
		const existing = await db
			.prepare(
				`SELECT ${SELECT_COLUMNS} FROM clipboard
				 WHERE client_id = ? AND created_at >= ?
				 ORDER BY id DESC LIMIT 1`,
			)
			.bind(payload.clientId, since)
			.first();
		if (existing) return { item: existing, duplicate: true };
	}

	const createdAt = new Date().toISOString();
	const { meta } = await db
		.prepare(
			`INSERT INTO clipboard (content, content_type, source, device, client_id, created_at)
			 VALUES (?, ?, ?, ?, ?, ?)`,
		)
		.bind(
			payload.content,
			payload.contentType,
			payload.source,
			payload.device,
			payload.clientId,
			createdAt,
		)
		.run();

	const id = meta?.last_row_id;
	const item = await db
		.prepare(`SELECT ${SELECT_COLUMNS} FROM clipboard WHERE id = ?`)
		.bind(id)
		.first();
	return { item, duplicate: false };
}

async function deleteEntries(db, id) {
	if (id !== null) {
		const info = await db.prepare("DELETE FROM clipboard WHERE id = ?").bind(id).run();
		return info.meta?.changes ?? 0;
	}
	const info = await db.prepare("DELETE FROM clipboard").run();
	return info.meta?.changes ?? 0;
}

async function handleApi(request, env, url) {
	const { pathname, searchParams } = url;
	const method = request.method;

	if (pathname === "/api/health" && method === "GET") {
		return json({
			ok: true,
			service: "net-clipboard",
			version: API_VERSION,
			time: new Date().toISOString(),
		});
	}

	if (pathname === "/api" && method === "GET") {
		return json(contract());
	}

	if (pathname !== "/api/clipboard" && pathname !== "/api/clipboard/history") {
		return apiError(404, "NOT_FOUND", "Unknown endpoint.");
	}

	const auth = authenticate(request, env);
	if (!auth.ok) return auth.response;

	if (pathname === "/api/clipboard" && method === "POST") {
		let body;
		try {
			body = await request.json();
		} catch {
			return apiError(400, "VALIDATION_ERROR", "Request body is not valid JSON.");
		}
		const parsed = parsePushPayload(body);
		if (parsed.error) return apiError(400, "VALIDATION_ERROR", parsed.error);
		const { item, duplicate } = await pushEntry(env.DB, parsed.value);
		return json({ ok: true, item, duplicate }, 201);
	}

	if (pathname === "/api/clipboard" && method === "GET") {
		const after = parseId(searchParams.get("after"));
		if (after === undefined) {
			return apiError(400, "VALIDATION_ERROR", "Query 'after' must be a positive integer.");
		}
		const item = await getLatest(env.DB);
		const unchanged = after !== null && item !== null && item.id <= after;
		return json({ ok: true, item, unchanged });
	}

	if (pathname === "/api/clipboard/history" && method === "GET") {
		const rawLimit = searchParams.get("limit");
		const limit = rawLimit === null ? LIMITS.defaultHistoryLimit : Number(rawLimit);
		if (!Number.isInteger(limit) || limit < 1 || limit > LIMITS.maxHistoryLimit) {
			return apiError(
				400,
				"VALIDATION_ERROR",
				`Query 'limit' must be an integer between 1 and ${LIMITS.maxHistoryLimit}.`,
			);
		}
		const before = parseId(searchParams.get("before"));
		if (before === undefined) {
			return apiError(400, "VALIDATION_ERROR", "Query 'before' must be a positive integer.");
		}
		const { items, hasMore } = await getHistory(env.DB, limit, before);
		return json({ ok: true, items, hasMore });
	}

	if (pathname === "/api/clipboard" && method === "DELETE") {
		const id = parseId(searchParams.get("id"));
		if (id === undefined) {
			return apiError(400, "VALIDATION_ERROR", "Query 'id' must be a positive integer.");
		}
		return json({ ok: true, deleted: await deleteEntries(env.DB, id) });
	}

	return apiError(405, "METHOD_NOT_ALLOWED", "Method not allowed for this endpoint.");
}

export default {
	async fetch(request, env, ctx) {
		const url = new URL(request.url);
		if (request.method === "OPTIONS") return preflight();

		if (url.pathname.startsWith("/api")) {
			try {
				return await handleApi(request, env, url);
			} catch (error) {
				console.error("API error", error);
				return apiError(500, "INTERNAL_ERROR", "Internal server error.");
			}
		}

		return new Response("Not Found", { status: 404 });
	},
};
