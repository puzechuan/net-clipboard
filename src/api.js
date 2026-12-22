/**
 * net-clipboard HTTP API — shared contract for the web UI and the (separate) phone client.
 *
 * Base URL: deploy URL of this Worker, e.g. https://<worker>.<account>.workers.dev
 *
 * Authentication
 *   All /api/clipboard* endpoints require: Authorization: Bearer <CLIPBOARD_TOKEN>
 *   The token is a Worker secret (set with `wrangler secret put CLIPBOARD_TOKEN`).
 *   /api and /api/health are public so clients can discover the contract.
 *
 * Endpoints
 *   GET    /api/health                  -> { ok, service, version, time }
 *   GET    /api                         -> machine-readable contract (this document as JSON)
 *   POST   /api/clipboard               -> push a new clipboard entry
 *   GET    /api/clipboard               -> latest entry (use ?after=<id> for cheap polling)
 *   GET    /api/clipboard/history       -> ?limit=1..100&before=<id>
 *   DELETE /api/clipboard?id=<id>       -> delete one entry (omit id to clear all)
 *
 * Entry shape
 *   { id, content, contentType, source, device, clientId, createdAt }
 *
 * Errors
 *   { ok: false, error: { code, message } } with a matching HTTP status.
 */

export const API_VERSION = "1.0.0";

export const LIMITS = {
	maxContentLength: 100_000,
	defaultHistoryLimit: 20,
	maxHistoryLimit: 100,
	clientIdLength: 100,
	deviceLength: 100,
	sourceLength: 50,
	contentTypeLength: 100,
	/** Phone retries within this window with the same clientId are deduplicated. */
	idempotencyWindowMs: 5 * 60 * 1000,
};

const CORS_HEADERS = {
	"Access-Control-Allow-Origin": "*",
	"Access-Control-Allow-Methods": "GET, POST, DELETE, OPTIONS",
	"Access-Control-Allow-Headers": "Authorization, Content-Type",
	"Access-Control-Max-Age": "86400",
};

const JSON_HEADERS = { "Content-Type": "application/json; charset=utf-8" };

export function json(data, status = 200, extraHeaders = {}) {
	return new Response(JSON.stringify(data), {
		status,
		headers: { ...JSON_HEADERS, ...CORS_HEADERS, ...extraHeaders },
	});
}

export function apiError(status, code, message) {
	return json({ ok: false, error: { code, message } }, status);
}

export function preflight() {
	return new Response(null, { status: 204, headers: CORS_HEADERS });
}

/** Returns { ok: true } or { ok: false, response } — fail closed when token is not configured. */
export function authenticate(request, env) {
	if (!env.CLIPBOARD_TOKEN) {
		return {
			ok: false,
			response: apiError(
				503,
				"NOT_CONFIGURED",
				"Server has no CLIPBOARD_TOKEN configured.",
			),
		};
	}
	const header = request.headers.get("Authorization") ?? "";
	const match = /^Bearer\s+(.+)$/i.exec(header.trim());
	const token = match?.[1]?.trim();
	if (!token || token !== env.CLIPBOARD_TOKEN) {
		return {
			ok: false,
			response: apiError(401, "UNAUTHORIZED", "Missing or invalid bearer token."),
		};
	}
	return { ok: true };
}

/** Validate + normalize a push payload. Returns { value } or { error }. */
export function parsePushPayload(body) {
	if (!body || typeof body !== "object" || Array.isArray(body)) {
		return { error: "Request body must be a JSON object." };
	}
	if (typeof body.content !== "string" || body.content.length === 0) {
		return { error: "Field 'content' is required and must be a non-empty string." };
	}
	if (body.content.length > LIMITS.maxContentLength) {
		return {
			error: `Field 'content' exceeds the ${LIMITS.maxContentLength} character limit.`,
		};
	}

	const optional = (value, maxLength, fallback = null) => {
		if (value === undefined || value === null || value === "") return fallback;
		if (typeof value !== "string") return undefined;
		if (value.length > maxLength) return undefined;
		return value;
	};

	const contentType = optional(body.contentType, LIMITS.contentTypeLength, "text/plain");
	const source = optional(body.source, LIMITS.sourceLength, "phone");
	const device = optional(body.device, LIMITS.deviceLength);
	const clientId = optional(body.clientId, LIMITS.clientIdLength);

	if (
		contentType === undefined ||
		source === undefined ||
		device === undefined ||
		clientId === undefined
	) {
		return { error: "Optional string fields are too long or of the wrong type." };
	}

	return {
		value: { content: body.content, contentType, source, device, clientId },
	};
}

export function contract() {
	return {
		service: "net-clipboard",
		version: API_VERSION,
		auth: {
			type: "bearer",
			header: "Authorization: Bearer <CLIPBOARD_TOKEN>",
			serverSecret: "CLIPBOARD_TOKEN",
			publicEndpoints: ["/api", "/api/health"],
		},
		entry: {
			id: "integer",
			content: "string",
			contentType: "string (default: text/plain)",
			source: "string (default: phone)",
			device: "string | null",
			clientId: "string | null",
			createdAt: "ISO 8601 timestamp",
		},
		limits: LIMITS,
		endpoints: [
			{
				method: "GET",
				path: "/api/health",
				auth: false,
				response: { ok: true, service: "net-clipboard", version: API_VERSION, time: "ISO 8601" },
			},
			{
				method: "GET",
				path: "/api",
				auth: false,
				response: "This contract object.",
			},
			{
				method: "POST",
				path: "/api/clipboard",
				auth: true,
				body: {
					content: "string, required, 1..100000 chars",
					contentType: "string, optional, e.g. text/plain | text/uri-list",
					source: "string, optional, default 'phone'",
					device: "string, optional, e.g. 'iPhone 15'",
					clientId: "string, optional; retries within 5 minutes are deduplicated",
				},
				response: { ok: true, item: "entry", duplicate: "boolean, optional" },
			},
			{
				method: "GET",
				path: "/api/clipboard",
				auth: true,
				query: { after: "integer id; when unchanged, response.unchanged = true" },
				response: { ok: true, item: "entry | null", unchanged: "boolean, optional" },
			},
			{
				method: "GET",
				path: "/api/clipboard/history",
				auth: true,
				query: { limit: "1..100 (default 20)", before: "integer id cursor" },
				response: { ok: true, items: "entry[]", hasMore: "boolean" },
			},
			{
				method: "DELETE",
				path: "/api/clipboard",
				auth: true,
				query: { id: "integer id; omit to delete all entries" },
				response: { ok: true, deleted: "integer" },
			},
		],
	};
}
