import { readD1Migrations } from "@cloudflare/vitest-plugin";
import {
	applyD1Migrations,
	createExecutionContext,
	env,
	waitOnExecutionContext,
} from "cloudflare:test";
import { beforeAll, beforeEach, describe, expect, it } from "vitest";
import worker from "../src";

const TOKEN = "test-token";
const testEnv = { ...env, CLIPBOARD_TOKEN: TOKEN };
const migrations = await readD1Migrations();

async function call(path, options = {}) {
	const request = new Request("http://example.com" + path, options);
	const ctx = createExecutionContext();
	const response = await worker.fetch(request, testEnv, ctx);
	await waitOnExecutionContext(ctx);
	return response;
}

function auth(headers = {}) {
	return { ...headers, Authorization: "Bearer " + TOKEN };
}

async function push(content, extra = {}) {
	const response = await call("/api/clipboard", {
		method: "POST",
		headers: auth({ "Content-Type": "application/json" }),
		body: JSON.stringify({ content, ...extra }),
	});
	return { response, data: await response.json() };
}

beforeAll(async () => {
	await applyD1Migrations(env.DB, migrations);
});

beforeEach(async () => {
	await env.DB.exec("DELETE FROM clipboard");
});

describe("public endpoints", () => {
	it("returns health without auth", async () => {
		const response = await call("/api/health");
		expect(response.status).toBe(200);
		const data = await response.json();
		expect(data).toMatchObject({ ok: true, service: "net-clipboard" });
		expect(data.version).toMatch(/^\d+\.\d+\.\d+$/);
	});

	it("exposes the API contract without auth", async () => {
		const response = await call("/api");
		expect(response.status).toBe(200);
		const data = await response.json();
		expect(data.auth.type).toBe("bearer");
		expect(data.endpoints.map((e) => e.path)).toContain("/api/clipboard");
	});

	it("handles CORS preflight", async () => {
		const response = await call("/api/clipboard", { method: "OPTIONS" });
		expect(response.status).toBe(204);
		expect(response.headers.get("Access-Control-Allow-Origin")).toBe("*");
	});

	it("returns 404 for unknown paths", async () => {
		expect((await call("/nope")).status).toBe(404);
		expect((await call("/api/nope")).status).toBe(404);
	});
});

describe("authentication", () => {
	it("rejects push without a token", async () => {
		const response = await call("/api/clipboard", {
			method: "POST",
			headers: { "Content-Type": "application/json" },
			body: JSON.stringify({ content: "hello" }),
		});
		expect(response.status).toBe(401);
		expect((await response.json()).error.code).toBe("UNAUTHORIZED");
	});

	it("rejects a wrong token", async () => {
		const response = await call("/api/clipboard", {
			headers: { Authorization: "Bearer wrong" },
		});
		expect(response.status).toBe(401);
	});

	it("fails closed when the server token is not configured", async () => {
		const ctx = createExecutionContext();
		const response = await worker.fetch(
			new Request("http://example.com/api/clipboard"),
			{ ...env, CLIPBOARD_TOKEN: undefined },
			ctx,
		);
		await waitOnExecutionContext(ctx);
		expect(response.status).toBe(503);
		expect((await response.json()).error.code).toBe("NOT_CONFIGURED");
	});
});

describe("push and read", () => {
	it("pushes an entry and reads it back as the latest", async () => {
		const { response, data } = await push("hello from phone", {
			device: "iPhone 15",
			contentType: "text/plain",
		});
		expect(response.status).toBe(201);
		expect(data.ok).toBe(true);
		expect(data.item).toMatchObject({
			content: "hello from phone",
			contentType: "text/plain",
			source: "phone",
			device: "iPhone 15",
		});
		expect(data.item.id).toBeGreaterThan(0);
		expect(data.item.createdAt).toMatch(/^\d{4}-\d{2}-\d{2}T/);

		const latest = await (await call("/api/clipboard", { headers: auth() })).json();
		expect(latest.item).toEqual(data.item);
		expect(latest.unchanged).toBe(false);
	});

	it("reports unchanged when polling with a current id", async () => {
		const { data } = await push("first");
		const latest = await (
			await call("/api/clipboard?after=" + data.item.id, { headers: auth() })
		).json();
		expect(latest.unchanged).toBe(true);
		expect(latest.item.content).toBe("first");
	});

	it("returns null when there is no entry yet", async () => {
		const data = await (await call("/api/clipboard", { headers: auth() })).json();
		expect(data).toEqual({ ok: true, item: null, unchanged: false });
	});

	it("deduplicates a retry with the same clientId", async () => {
		const first = await push("same content", { clientId: "phone-1" });
		const second = await push("same content", { clientId: "phone-1" });
		expect(first.response.status).toBe(201);
		expect(second.data.duplicate).toBe(true);
		expect(second.data.item.id).toBe(first.data.item.id);
	});

	it("allows a new entry after the idempotency window", async () => {
		const stale = new Date(Date.now() - 6 * 60 * 1000).toISOString();
		await env.DB.prepare(
			"INSERT INTO clipboard (content, content_type, source, client_id, created_at) VALUES (?, ?, ?, ?, ?)",
		)
			.bind("old", "text/plain", "phone", "phone-2", stale)
			.run();

		const second = await push("new", { clientId: "phone-2" });
		expect(second.data.duplicate).toBe(false);
		expect(second.data.item.content).toBe("new");
	});
});

describe("history and delete", () => {
	it("returns newest-first history with pagination", async () => {
		await push("one");
		await push("two");
		await push("three");

		const firstPage = await (
			await call("/api/clipboard/history?limit=2", { headers: auth() })
		).json();
		expect(firstPage.items.map((i) => i.content)).toEqual(["three", "two"]);
		expect(firstPage.hasMore).toBe(true);

		const secondPage = await (
			await call(
				"/api/clipboard/history?limit=2&before=" +
					firstPage.items[firstPage.items.length - 1].id,
				{ headers: auth() },
			)
		).json();
		expect(secondPage.items.map((i) => i.content)).toEqual(["one"]);
		expect(secondPage.hasMore).toBe(false);
	});

	it("deletes a single entry and clears the rest", async () => {
		const first = await push("one");
		const second = await push("two");

		const deleted = await (
			await call("/api/clipboard?id=" + first.data.item.id, {
				method: "DELETE",
				headers: auth(),
			})
		).json();
		expect(deleted).toEqual({ ok: true, deleted: 1 });

		const cleared = await (
			await call("/api/clipboard", { method: "DELETE", headers: auth() })
		).json();
		expect(cleared.deleted).toBe(1);

		const history = await (
			await call("/api/clipboard/history", { headers: auth() })
		).json();
		expect(history.items).toEqual([]);
		expect(second.data.item.id).toBeGreaterThan(0);
	});
});

describe("validation", () => {
	it("rejects invalid JSON and missing content", async () => {
		const badJson = await call("/api/clipboard", {
			method: "POST",
			headers: auth({ "Content-Type": "application/json" }),
			body: "not json",
		});
		expect(badJson.status).toBe(400);
		expect((await badJson.json()).error.code).toBe("VALIDATION_ERROR");

		const missing = await call("/api/clipboard", {
			method: "POST",
			headers: auth({ "Content-Type": "application/json" }),
			body: JSON.stringify({}),
		});
		expect(missing.status).toBe(400);
	});

	it("rejects oversized content and out-of-range limits", async () => {
		const oversized = await push("x".repeat(100_001));
		expect(oversized.response.status).toBe(400);

		const badLimit = await call("/api/clipboard/history?limit=999", {
			headers: auth(),
		});
		expect(badLimit.status).toBe(400);
	});

	it("rejects unsupported methods", async () => {
		const response = await call("/api/clipboard", { method: "PUT", headers: auth() });
		expect(response.status).toBe(405);
	});
});
