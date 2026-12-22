import { SELF } from "cloudflare:test";
import { describe, expect, it } from "vitest";

function sessionCookie(response) {
	const raw = response.headers.get("set-cookie");
	if (!raw) throw new Error("响应缺少 set-cookie");
	return raw.split(";")[0];
}

async function postJson(path, body, headers = {}) {
	const response = await SELF.fetch(`http://example.com${path}`, {
		method: "POST",
		headers: { "content-type": "application/json", ...headers },
		body: JSON.stringify(body),
	});
	return response;
}

async function register(username, password = "correct-horse-battery") {
	const response = await postJson("/api/register", { username, password });
	expect(response.status).toBe(201);
	return { cookie: sessionCookie(response), body: await response.json() };
}

async function push(cookie, content, extra = {}) {
	const response = await SELF.fetch("http://example.com/api/clipboard", {
		method: "POST",
		headers: { "content-type": "application/json", cookie },
		body: JSON.stringify({ content, ...extra }),
	});
	return { response, body: await response.json() };
}

describe("公开接口与页面策略", () => {
	it("健康检查与公开配置无需登录", async () => {
		const health = await SELF.fetch("http://example.com/api/health");
		expect(health.status).toBe(200);
		const healthBody = await health.json();
		expect(healthBody).toMatchObject({ ok: true, service: "net-clipboard" });

		const config = await SELF.fetch("http://example.com/api/config");
		expect(config.status).toBe(200);
		expect(await config.json()).toEqual({ max_content_length: 100000 });
	});

	it("未登录访问首页跳转登录页，登录/注册页可匿名访问", async () => {
		const home = await SELF.fetch("http://example.com/", { redirect: "manual" });
		expect(home.status).toBe(302);
		expect(home.headers.get("location")).toBe("http://example.com/login?next=%2F");

		const login = await SELF.fetch("http://example.com/login");
		expect(login.status).toBe(200);
		expect(await login.text()).toContain("登录");

		const registerPage = await SELF.fetch("http://example.com/register");
		expect(registerPage.status).toBe(200);
	});

	it("静态资源白名单放行脚本样式，其余路径 404", async () => {
		const script = await SELF.fetch("http://example.com/js/index.js");
		expect(script.status).toBe(200);
		const css = await SELF.fetch("http://example.com/css/styles.css");
		expect(css.status).toBe(200);
		const missing = await SELF.fetch("http://example.com/nope");
		expect(missing.status).toBe(404);
	});

	it("未登录调用剪贴板接口返回 401", async () => {
		const response = await SELF.fetch("http://example.com/api/clipboard");
		expect(response.status).toBe(401);
		expect((await response.json()).error).toBe("请先登录");
	});
});

describe("用户注册与登录", () => {
	it("注册后写入会话 Cookie，可查询当前用户", async () => {
		const { cookie, body } = await register("alice");
		expect(body.user.username).toBe("alice");
		expect(body.token).toBeUndefined();

		const me = await SELF.fetch("http://example.com/api/me", { headers: { cookie } });
		expect(me.status).toBe(200);
		expect((await me.json()).user.username).toBe("alice");

		// 已登录访问登录页会被送回首页
		const loginPage = await SELF.fetch("http://example.com/login", {
			headers: { cookie },
			redirect: "manual",
		});
		expect(loginPage.status).toBe(302);
		expect(loginPage.headers.get("location")).toBe("http://example.com/");
	});

	it("拒绝重复用户名、非法参数与错误密码", async () => {
		await register("bob");
		expect((await postJson("/api/register", { username: "bob", password: "another-password" })).status).toBe(409);
		expect((await postJson("/api/register", { username: "ab", password: "another-password" })).status).toBe(400);
		expect((await postJson("/api/register", { username: "bobby", password: "short" })).status).toBe(400);
		expect((await postJson("/api/login", { username: "bob", password: "wrong-password" })).status).toBe(401);
	});

	it("登录成功返回 Cookie，退出清空 Cookie", async () => {
		await register("carol");
		const login = await postJson("/api/login", { username: "carol", password: "correct-horse-battery" });
		expect(login.status).toBe(200);
		const cookie = sessionCookie(login);
		expect(cookie).toContain("nc_session=");

		const logout = await postJson("/api/logout", {}, { cookie });
		expect(logout.status).toBe(200);
		expect(logout.headers.get("set-cookie")).toContain("Max-Age=0");
		// 退出后服务端会话已删除，旧 Cookie 重放也会 401
		const me = await SELF.fetch("http://example.com/api/me", { headers: { cookie } });
		expect(me.status).toBe(401);
	});

	it("App 客户端登录返回会话 token，可用 Bearer 访问", async () => {
		await register("dave");
		const login = await postJson(
			"/api/login",
			{ username: "dave", password: "correct-horse-battery" },
			{ "x-client": "app" },
		);
		expect(login.status).toBe(200);
		const { token } = await login.json();
		expect(typeof token).toBe("string");

		const me = await SELF.fetch("http://example.com/api/me", {
			headers: { authorization: `Bearer ${token}` },
		});
		expect(me.status).toBe(200);
		expect((await me.json()).user.username).toBe("dave");

		// App 退出登录后旧 Bearer token 立即失效
		const logout = await SELF.fetch("http://example.com/api/logout", {
			method: "POST",
			headers: { authorization: `Bearer ${token}` },
		});
		expect(logout.status).toBe(200);
		const afterLogout = await SELF.fetch("http://example.com/api/me", {
			headers: { authorization: `Bearer ${token}` },
		});
		expect(afterLogout.status).toBe(401);

		const bad = await SELF.fetch("http://example.com/api/me", {
			headers: { authorization: "Bearer not-a-real-token" },
		});
		expect(bad.status).toBe(401);
	});

	it("修改密码后旧密码失效", async () => {
		const { cookie } = await register("erin");
		const wrong = await postJson(
			"/api/me/password",
			{ currentPassword: "wrong-password", newPassword: "new-password-123" },
			{ cookie },
		);
		expect(wrong.status).toBe(401);

		const ok = await postJson(
			"/api/me/password",
			{ currentPassword: "correct-horse-battery", newPassword: "new-password-123" },
			{ cookie },
		);
		expect(ok.status).toBe(200);

		expect((await postJson("/api/login", { username: "erin", password: "correct-horse-battery" })).status).toBe(401);
		expect((await postJson("/api/login", { username: "erin", password: "new-password-123" })).status).toBe(200);
	});
});

describe("剪贴板接口", () => {
	it("推送、读取最新、轮询未变化与幂等去重", async () => {
		const { cookie } = await register("frank");
		const first = await push(cookie, "hello from phone", { device: "Pixel", clientId: "req-1" });
		expect(first.response.status).toBe(201);
		expect(first.body.item).toMatchObject({
			content: "hello from phone",
			content_type: "text/plain",
			source: "phone",
			device: "Pixel",
		});
		expect(first.body.duplicate).toBe(false);

		const duplicate = await push(cookie, "hello from phone", { clientId: "req-1" });
		expect(duplicate.response.status).toBe(200);
		expect(duplicate.body.duplicate).toBe(true);
		expect(duplicate.body.item.id).toBe(first.body.item.id);

		const latest = await (await SELF.fetch("http://example.com/api/clipboard", { headers: { cookie } })).json();
		expect(latest.item.content).toBe("hello from phone");
		expect(latest.unchanged).toBe(false);

		const polled = await (
			await SELF.fetch(`http://example.com/api/clipboard?after=${first.body.item.id}`, {
				headers: { cookie },
			})
		).json();
		expect(polled.unchanged).toBe(true);
	});

	it("历史分页与删除单条/清空", async () => {
		const { cookie } = await register("grace");
		await push(cookie, "one");
		await push(cookie, "two");
		await push(cookie, "three");

		const page1 = await (
			await SELF.fetch("http://example.com/api/clipboard/history?limit=2", { headers: { cookie } })
		).json();
		expect(page1.items.map((i) => i.content)).toEqual(["three", "two"]);
		expect(page1.hasMore).toBe(true);

		const page2 = await (
			await SELF.fetch(
				`http://example.com/api/clipboard/history?limit=2&before=${page1.items[1].id}`,
				{ headers: { cookie } },
			)
		).json();
		expect(page2.items.map((i) => i.content)).toEqual(["one"]);
		expect(page2.hasMore).toBe(false);

		const removed = await (
			await SELF.fetch(`http://example.com/api/clipboard?id=${page1.items[0].id}`, {
				method: "DELETE",
				headers: { cookie },
			})
		).json();
		expect(removed.deleted).toBe(1);

		const cleared = await (
			await SELF.fetch("http://example.com/api/clipboard", {
				method: "DELETE",
				headers: { cookie },
			})
		).json();
		expect(cleared.deleted).toBe(2);
	});

	it("不同用户的剪贴板数据相互隔离", async () => {
		const alice = await register("alice-iso");
		const bob = await register("bob-iso");
		const pushed = await push(alice.cookie, "alice secret");

		const bobLatest = await (
			await SELF.fetch("http://example.com/api/clipboard", { headers: { cookie: bob.cookie } })
		).json();
		expect(bobLatest.item).toBeNull();

		const bobDelete = await (
			await SELF.fetch(`http://example.com/api/clipboard?id=${pushed.body.item.id}`, {
				method: "DELETE",
				headers: { cookie: bob.cookie },
			})
		).json();
		expect(bobDelete.deleted).toBe(0);

		const aliceLatest = await (
			await SELF.fetch("http://example.com/api/clipboard", { headers: { cookie: alice.cookie } })
		).json();
		expect(aliceLatest.item.content).toBe("alice secret");
	});

	it("校验非法请求体与非法查询参数", async () => {
		const { cookie } = await register("heidi");
		expect((await push(cookie, "")).response.status).toBe(400);
		expect((await push(cookie, "x".repeat(100001))).response.status).toBe(400);
		expect(
			(await SELF.fetch("http://example.com/api/clipboard?after=abc", { headers: { cookie } })).status,
		).toBe(400);
		expect(
			(await SELF.fetch("http://example.com/api/clipboard/history?limit=999", { headers: { cookie } })).status,
		).toBe(400);
	});
});
