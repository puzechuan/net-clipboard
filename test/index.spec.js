import {
	SELF,
	env,
	createExecutionContext,
	createScheduledController,
	waitOnExecutionContext,
} from "cloudflare:test";
import { describe, expect, it } from "vitest";
import { hashSecret } from "../src/crypto.js";
import worker from "../src/index.js";

const TEST_CODE = "246810";
const TEST_INIT_KEY = "test-init-key";

function sessionCookie(response) {
	const raw = response.headers.get("set-cookie");
	if (!raw) throw new Error("响应缺少 set-cookie");
	return raw.split(";")[0];
}

async function postJson(path, body, headers = {}) {
	return SELF.fetch(`http://example.com${path}`, {
		method: "POST",
		headers: { "content-type": "application/json", ...headers },
		body: JSON.stringify(body),
	});
}

// 测试环境不真正发信：直接写入与生产相同哈希格式的验证码记录
async function issueCode(email, purpose = "register", code = TEST_CODE, expiresAt = null) {
	const now = Math.floor(Date.now() / 1000);
	await env.DB.prepare(
		"INSERT INTO email_codes (email, purpose, code_hash, expires_at, created_at) VALUES (?, ?, ?, ?, ?)",
	)
		.bind(email, purpose, await hashSecret(code), expiresAt ?? now + 600, now)
		.run();
	return code;
}

async function register(username, password = "correct-horse-battery", email = `${username}@example.com`) {
	const code = await issueCode(email);
	const response = await postJson("/api/register", { username, email, code, password });
	expect(response.status).toBe(201);
	return { cookie: sessionCookie(response), body: await response.json(), email, code };
}

async function push(cookie, content, extra = {}) {
	const response = await SELF.fetch("http://example.com/api/clipboard", {
		method: "POST",
		headers: { "content-type": "application/json", cookie },
		body: JSON.stringify({ content, ...extra }),
	});
	return { response, body: await response.json() };
}

// 初始化测试必须排在最前面：它把系统从「未初始化」推进到「已初始化」，后续用例依赖该状态
describe("系统初始化", () => {
	it("未初始化时只允许访问 /init 页面与初始化相关接口", async () => {
		const status = await (await SELF.fetch("http://example.com/api/init/status")).json();
		expect(status).toEqual({ initialized: false });

		const health = await (await SELF.fetch("http://example.com/api/health")).json();
		expect(health.ok).toBe(true);
		expect(health.initialized).toBe(false);

		for (const path of ["/", "/login", "/register", "/html/index.html", "/html/register.html"]) {
			const page = await SELF.fetch(`http://example.com${path}`, { redirect: "manual" });
			expect(page.status, path).toBe(302);
			expect(page.headers.get("location"), path).toBe("http://example.com/init");
		}

		const initPage = await SELF.fetch("http://example.com/init");
		expect(initPage.status).toBe(200);
		expect(await initPage.text()).toContain("初始化密钥");

		const initScript = await SELF.fetch("http://example.com/js/init.js");
		expect(initScript.status).toBe(200);

		const config = await SELF.fetch("http://example.com/api/config");
		expect(config.status).toBe(403);
		expect((await config.json()).code).toBe("NOT_INITIALIZED");

		const clipboard = await SELF.fetch("http://example.com/api/clipboard");
		expect(clipboard.status).toBe(403);

		const registerRes = await postJson("/api/register", {
			username: "early",
			email: "early@example.com",
			code: "123456",
			password: "another-password",
		});
		expect(registerRes.status).toBe(403);

		const loginRes = await postJson("/api/login", { username: "root", password: "root-password-123" });
		expect(loginRes.status).toBe(403);
	});

	it("初始化密钥错误或参数非法时拒绝创建管理员", async () => {
		const wrongKey = await postJson("/api/init", {
			username: "root",
			password: "root-password-123",
			initKey: "wrong-key",
		});
		expect(wrongKey.status).toBe(403);
		expect((await wrongKey.json()).error).toBe("初始化密钥不正确");

		const shortPassword = await postJson("/api/init", {
			username: "root",
			password: "short",
			initKey: TEST_INIT_KEY,
		});
		expect(shortPassword.status).toBe(400);

		const status = await (await SELF.fetch("http://example.com/api/init/status")).json();
		expect(status.initialized).toBe(false);
	});

	it("正确密钥创建管理员并自动登录，之后 /init 入口关闭", async () => {
		const response = await postJson("/api/init", {
			username: "root",
			password: "root-password-123",
			initKey: TEST_INIT_KEY,
		});
		expect(response.status).toBe(201);
		const cookie = sessionCookie(response);
		const body = await response.json();
		expect(body.user).toMatchObject({ username: "root", is_admin: true });
		expect(body.token).toBeUndefined();

		const me = await SELF.fetch("http://example.com/api/me", { headers: { cookie } });
		expect((await me.json()).user).toMatchObject({ username: "root", is_admin: true });

		const status = await (await SELF.fetch("http://example.com/api/init/status")).json();
		expect(status.initialized).toBe(true);

		const health = await (await SELF.fetch("http://example.com/api/health")).json();
		expect(health.initialized).toBe(true);

		// 已初始化后 /init 关闭：已登录回首页，未登录去登录页
		const initAuthed = await SELF.fetch("http://example.com/init", {
			headers: { cookie },
			redirect: "manual",
		});
		expect(initAuthed.status).toBe(302);
		expect(initAuthed.headers.get("location")).toBe("http://example.com/");

		const initAnon = await SELF.fetch("http://example.com/init", { redirect: "manual" });
		expect(initAnon.status).toBe(302);
		expect(initAnon.headers.get("location")).toBe("http://example.com/login");

		// 重复初始化被拒绝
		const repeat = await postJson("/api/init", {
			username: "root2",
			password: "root-password-123",
			initKey: TEST_INIT_KEY,
		});
		expect(repeat.status).toBe(409);

		const loginPage = await SELF.fetch("http://example.com/login");
		expect(loginPage.status).toBe(200);
	});
});

describe("公开接口与页面策略", () => {
	it("健康检查与公开配置无需登录", async () => {
		const health = await SELF.fetch("http://example.com/api/health");
		expect(health.status).toBe(200);
		const healthBody = await health.json();
		expect(healthBody).toMatchObject({ ok: true, service: "net-clipboard", initialized: true });

		const config = await SELF.fetch("http://example.com/api/config");
		expect(config.status).toBe(200);
		expect(await config.json()).toEqual({ max_content_length: 100000, allow_registration: true });
	});

	it("未登录访问首页跳转登录页，登录/注册页可匿名访问", async () => {
		const home = await SELF.fetch("http://example.com/", { redirect: "manual" });
		expect(home.status).toBe(302);
		expect(home.headers.get("location")).toBe("http://example.com/login?next=%2F");

		const consolePage = await SELF.fetch("http://example.com/console", { redirect: "manual" });
		expect(consolePage.status).toBe(302);
		expect(consolePage.headers.get("location")).toBe("http://example.com/login?next=%2Fconsole");

		const login = await SELF.fetch("http://example.com/login");
		expect(login.status).toBe(200);
		const loginHtml = await login.text();
		expect(loginHtml).toContain("登录");

		const registerPage = await SELF.fetch("http://example.com/register");
		expect(registerPage.status).toBe(200);

		const resetPage = await SELF.fetch("http://example.com/reset");
		expect(resetPage.status).toBe(200);
		expect(await resetPage.text()).toContain("找回密码");

		// 下载页无需登录即可访问，且包含各平台安装包链接
		const download = await SELF.fetch("http://example.com/download");
		expect(download.status).toBe(200);
		const downloadHtml = await download.text();
		for (const file of [
			"clipboard_arm64.apk",
			"clipboard_arm32.apk",
			"clipboard_x86.apk",
			"ZETAIClipboard-Setup.exe",
			"net-clipboard_1.0.0_amd64.deb",
		]) {
			expect(downloadHtml).toContain(`/releases/download/v1.0.0/${file}`);
		}
		// 下载页按地区选择下载源：国内 Gitee，海外 GitHub，且不再提示来源
		const cnDownload = await SELF.fetch("http://example.com/download", { cf: { country: "CN" } });
		const cnHtml = await cnDownload.text();
		expect(cnHtml).toContain("https://gitee.com/kiopu/net-clipboard/releases/download/v1.0.0/clipboard_arm64.apk");
		expect(cnHtml).toContain("https://gitee.com/kiopu/net-clipboard/releases/download/v1.0.0/net-clipboard_1.0.0_amd64.deb");
		expect(cnHtml).not.toContain("github.com/puzechuan/net-clipboard/releases");
		const usDownload = await SELF.fetch("http://example.com/download", { cf: { country: "US" } });
		const usHtml = await usDownload.text();
		expect(usHtml).toContain("https://github.com/puzechuan/net-clipboard/releases/download/v1.0.0/clipboard_arm64.apk");
		expect(usHtml).toContain("https://github.com/puzechuan/net-clipboard/releases/download/v1.0.0/ZETAIClipboard-Setup.exe");
		expect(usHtml).toContain("https://github.com/puzechuan/net-clipboard/releases/download/v1.0.0/net-clipboard_1.0.0_amd64.deb");
		expect(usHtml).not.toContain("gitee.com");

		// 登录页提供下载页入口
		expect(loginHtml).toContain('href="/download"');
	});

	it("静态资源白名单放行脚本样式，其余路径 404", async () => {
		const script = await SELF.fetch("http://example.com/js/index.js");
		expect(script.status).toBe(200);
		const css = await SELF.fetch("http://example.com/css/styles.css");
		expect(css.status).toBe(200);
		const consoleScript = await SELF.fetch("http://example.com/js/console.js");
		expect(consoleScript.status).toBe(200);
		const resetScript = await SELF.fetch("http://example.com/js/reset.js");
		expect(resetScript.status).toBe(200);
		const consoleCss = await SELF.fetch("http://example.com/css/console.css");
		expect(consoleCss.status).toBe(200);
		const image = await SELF.fetch("http://example.com/img/wallpaper.jpg");
		expect(image.status).toBe(200);
		const missing = await SELF.fetch("http://example.com/nope");
		expect(missing.status).toBe(404);
	});

	it("未登录调用剪贴板接口返回 401", async () => {
		const response = await SELF.fetch("http://example.com/api/clipboard");
		expect(response.status).toBe(401);
		expect((await response.json()).error).toBe("请先登录");
	});

	it("API 支持跨域预检，供 H5 预览与 App 使用", async () => {
		const preflight = await SELF.fetch("http://example.com/api/login", {
			method: "OPTIONS",
			headers: {
				Origin: "http://localhost:5173",
				"Access-Control-Request-Method": "POST",
				"Access-Control-Request-Headers": "content-type,x-client,authorization",
			},
		});
		expect(preflight.status).toBe(204);
		expect(preflight.headers.get("access-control-allow-origin")).toBe("*");
		expect(preflight.headers.get("access-control-allow-methods")).toContain("POST");
		const allowHeaders = (preflight.headers.get("access-control-allow-headers") ?? "").toLowerCase();
		expect(allowHeaders).toContain("authorization");
		expect(allowHeaders).toContain("x-client");

		const actual = await SELF.fetch("http://example.com/api/health", {
			headers: { Origin: "http://localhost:5173" },
		});
		expect(actual.status).toBe(200);
		expect(actual.headers.get("access-control-allow-origin")).toBe("*");
	});
});

describe("邮箱验证码", () => {
	it("校验邮箱格式、已注册邮箱，并在未配置发信服务时清理记录", async () => {
		expect((await postJson("/api/email-code", { email: "bad", purpose: "register" })).status).toBe(400);
		expect((await postJson("/api/email-code", { email: "x@example.com", purpose: "unknown" })).status).toBe(400);

		await register("ivy");
		const duplicate = await postJson("/api/email-code", { email: "ivy@example.com", purpose: "register" });
		expect(duplicate.status).toBe(409);
		expect((await duplicate.json()).error).toBe("该邮箱已注册，可直接登录");

		// 测试环境未配置 MAIL_* 凭证：发信失败返回 503，且刚插入的验证码记录被删除
		const fresh = "fresh@example.com";
		const response = await postJson("/api/email-code", { email: fresh, purpose: "register" });
		expect(response.status).toBe(503);
		expect((await response.json()).error).toContain("邮件服务未配置");
		const row = await env.DB.prepare("SELECT id FROM email_codes WHERE email = ?").bind(fresh).first();
		expect(row).toBeNull();
	});
});

describe("用户注册与登录", () => {
	it("注册后写入会话 Cookie，可查询当前用户", async () => {
		const { cookie, body } = await register("alice");
		expect(body.user.username).toBe("alice");
		expect(body.user.email).toBe("alice@example.com");
		expect(body.token).toBeUndefined();

		const me = await SELF.fetch("http://example.com/api/me", { headers: { cookie } });
		expect(me.status).toBe(200);
		const meBody = await me.json();
		expect(meBody.user.username).toBe("alice");
		expect(meBody.user.email).toBe("alice@example.com");

		// 已登录访问登录页会被送回首页
		const loginPage = await SELF.fetch("http://example.com/login", {
			headers: { cookie },
			redirect: "manual",
		});
		expect(loginPage.status).toBe(302);
		expect(loginPage.headers.get("location")).toBe("http://example.com/");
	});

	it("拒绝重复用户名/邮箱、非法参数、错误验证码与错误密码", async () => {
		await register("bob");

		const altEmail = "bob-alt@example.com";
		const altCode = await issueCode(altEmail);
		const dupUsername = await postJson("/api/register", {
			username: "bob",
			email: altEmail,
			code: altCode,
			password: "another-password",
		});
		expect(dupUsername.status).toBe(409);

		const dupCode = await issueCode("bob@example.com");
		const dupEmail = await postJson("/api/register", {
			username: "bob-alt",
			email: "bob@example.com",
			code: dupCode,
			password: "another-password",
		});
		expect(dupEmail.status).toBe(409);

		expect(
			(
				await postJson("/api/register", {
					username: "ab",
					email: "ab@example.com",
					code: "123456",
					password: "another-password",
				})
			).status,
		).toBe(400);
		expect(
			(
				await postJson("/api/register", {
					username: "bobby",
					email: "bobby@example.com",
					code: "123456",
					password: "short",
				})
			).status,
		).toBe(400);
		expect(
			(
				await postJson("/api/register", {
					username: "bobby2",
					email: "not-an-email",
					code: "123456",
					password: "another-password",
				})
			).status,
		).toBe(400);

		// 错误验证码、过期验证码
		const email = "bobby3@example.com";
		await issueCode(email, "register", "111111");
		expect(
			(
				await postJson("/api/register", {
					username: "bobby3",
					email,
					code: "222222",
					password: "another-password",
				})
			).status,
		).toBe(400);

		const expiredEmail = "expired@example.com";
		await issueCode(expiredEmail, "register", TEST_CODE, Math.floor(Date.now() / 1000) - 10);
		expect(
			(
				await postJson("/api/register", {
					username: "expired-user",
					email: expiredEmail,
					code: TEST_CODE,
					password: "another-password",
				})
			).status,
		).toBe(400);

		expect((await postJson("/api/login", { username: "bob", password: "wrong-password" })).status).toBe(401);
	});

	it("验证码一次性使用：注册成功后再次使用同一验证码失败", async () => {
		const email = "once@example.com";
		const code = await issueCode(email);
		const first = await postJson("/api/register", {
			username: "once-user",
			email,
			code,
			password: "another-password",
		});
		expect(first.status).toBe(201);

		const second = await postJson("/api/register", {
			username: "once-user-2",
			email,
			code,
			password: "another-password",
		});
		expect(second.status).toBe(409);
	});

	it("登录成功返回 Cookie，支持用户名或邮箱登录，退出后失效", async () => {
		await register("carol");
		const login = await postJson("/api/login", { username: "carol", password: "correct-horse-battery" });
		expect(login.status).toBe(200);
		const cookie = sessionCookie(login);
		expect(cookie).toContain("nc_session=");

		const loginByEmail = await postJson("/api/login", {
			username: "carol@example.com",
			password: "correct-horse-battery",
		});
		expect(loginByEmail.status).toBe(200);

		const logout = await postJson("/api/logout", {}, { cookie });
		expect(logout.status).toBe(200);
		expect(logout.headers.get("set-cookie")).toContain("Max-Age=0");
		// 退出后服务端会话已删除，旧 Cookie 重放也会 401
		const me = await SELF.fetch("http://example.com/api/me", { headers: { cookie } });
		expect(me.status).toBe(401);
	});

	it("App 客户端登录返回会话 token，可用 Bearer 访问", async () => {		await register("dave");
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

	it("心跳上报刷新最近登录时间并顺延会话，7 天未上报的会话失效", async () => {
		await register("heartbeat-user");
		const login = await postJson(
			"/api/login",
			{ username: "heartbeat-user", password: "correct-horse-battery" },
			{ "x-client": "app" },
		);
		expect(login.status).toBe(200);
		const { token } = await login.json();
		const auth = { authorization: `Bearer ${token}` };

		let devicesRes = await SELF.fetch("http://example.com/api/clipboard/devices", { headers: auth });
		expect(devicesRes.status).toBe(200);
		let devices = (await devicesRes.json()).devices;
		expect(devices.find((d) => d.current).last_login_at).toBeGreaterThan(0);

		// 模拟 2 小时前登录且此后未上报
		const nowSec = Math.floor(Date.now() / 1000);
		const twoHoursAgo = nowSec - 2 * 3600;
		await env.DB.prepare(
			`UPDATE sessions SET created_at = ?, last_active_at = ?, expires_at = ?
			 WHERE user_id = (SELECT id FROM users WHERE username = ?)`,
		)
			.bind(twoHoursAgo, twoHoursAgo, nowSec + 3600, "heartbeat-user")
			.run();

		const hb = await SELF.fetch("http://example.com/api/heartbeat", {
			method: "POST",
			headers: auth,
		});
		expect(hb.status).toBe(200);
		const hbBody = await hb.json();
		expect(hbBody.ok).toBe(true);
		expect(hbBody.last_active_at).toBeGreaterThanOrEqual(nowSec);
		expect(hbBody.expires_at - hbBody.last_active_at).toBe(7 * 24 * 60 * 60);

		// 设备列表的最近登录时间同步为心跳上报时间
		devicesRes = await SELF.fetch("http://example.com/api/clipboard/devices", { headers: auth });
		devices = (await devicesRes.json()).devices;
		expect(devices.find((d) => d.current).last_login_at).toBe(hbBody.last_active_at);

		// 未登录不能上报心跳
		const anon = await SELF.fetch("http://example.com/api/heartbeat", { method: "POST" });
		expect(anon.status).toBe(401);

		// 网页端 Cookie 会话心跳后也会顺延 Cookie 有效期
		const webLogin = await postJson("/api/login", {
			username: "heartbeat-user",
			password: "correct-horse-battery",
		});
		expect(webLogin.status).toBe(200);
		const cookie = sessionCookie(webLogin);
		const webHb = await SELF.fetch("http://example.com/api/heartbeat", {
			method: "POST",
			headers: { cookie },
		});
		expect(webHb.status).toBe(200);
		expect(webHb.headers.get("set-cookie")).toContain("Max-Age=604800");

		// 超过 7 天没有任何上报：即使 expires_at 尚未到期，会话也视为已注销
		const longAgo = nowSec - 8 * 24 * 3600;
		await env.DB.prepare(
			`UPDATE sessions SET last_active_at = ?, expires_at = ?
			 WHERE user_id = (SELECT id FROM users WHERE username = ?)`,
		)
			.bind(longAgo, nowSec + 3600, "heartbeat-user")
			.run();
		const me = await SELF.fetch("http://example.com/api/me", { headers: auth });
		expect(me.status).toBe(401);
		const stale = await SELF.fetch("http://example.com/api/heartbeat", {
			method: "POST",
			headers: auth,
		});
		expect(stale.status).toBe(401);
	});

	it("桌面客户端登录返回会话 token，设备身份标记为 Windows 桌面端", async () => {
		await register("desktop-user");
		const login = await postJson(
			"/api/login",
			{ username: "desktop-user", password: "correct-horse-battery" },
			{ "x-client": "desktop" },
		);
		expect(login.status).toBe(200);
		const { token } = await login.json();
		expect(typeof token).toBe("string");

		const devices = await SELF.fetch("http://example.com/api/clipboard/devices", {
			headers: { authorization: `Bearer ${token}` },
		});
		expect(devices.status).toBe(200);
		const { devices: list } = await devices.json();
		expect(
			list.some((d) => d.current && d.client === "desktop" && d.device === "Windows 桌面端"),
		).toBe(true);

		const me = await SELF.fetch("http://example.com/api/me", {
			headers: { authorization: `Bearer ${token}` },
		});
		expect(me.status).toBe(200);
	});

	it("Linux 客户端登录返回会话 token，设备身份标记为 Linux 客户端", async () => {
		await register("linux-user");
		const login = await postJson(
			"/api/login",
			{ username: "linux-user", password: "correct-horse-battery" },
			{ "x-client": "linux" },
		);
		expect(login.status).toBe(200);
		const { token } = await login.json();
		expect(typeof token).toBe("string");

		const devices = await SELF.fetch("http://example.com/api/clipboard/devices", {
			headers: { authorization: `Bearer ${token}` },
		});
		expect(devices.status).toBe(200);
		const { devices: list } = await devices.json();
		expect(
			list.some((d) => d.current && d.client === "linux" && d.device === "Linux 客户端"),
		).toBe(true);

		const me = await SELF.fetch("http://example.com/api/me", {
			headers: { authorization: `Bearer ${token}` },
		});
		expect(me.status).toBe(200);
	});

	it("修改密码需绑定邮箱验证码：通过后旧密码失效、当前会话保持", async () => {
		const { cookie, email } = await register("erin");

		// 缺验证码 / 错误验证码 / 非法新密码
		expect((await postJson("/api/me/password", { newPassword: "new-password-123" }, { cookie })).status).toBe(400);
		await issueCode(email, "change-password", "111111");
		expect((await postJson("/api/me/password", { code: "222222", newPassword: "new-password-123" }, { cookie })).status).toBe(400);
		expect((await postJson("/api/me/password", { code: "111111", newPassword: "short" }, { cookie })).status).toBe(400);

		const ok = await postJson("/api/me/password", { code: "111111", newPassword: "new-password-123" }, { cookie });
		expect(ok.status).toBe(200);

		expect((await postJson("/api/login", { username: "erin", password: "correct-horse-battery" })).status).toBe(401);
		expect((await postJson("/api/login", { username: "erin", password: "new-password-123" })).status).toBe(200);

		// 修改密码不影响当前会话；验证码一次性使用
		expect((await SELF.fetch("http://example.com/api/me", { headers: { cookie } })).status).toBe(200);
		expect((await postJson("/api/me/password", { code: "111111", newPassword: "another-password-1" }, { cookie })).status).toBe(400);
	});

	it("修改密码验证码接口需登录，测试环境未配发信返回 503", async () => {
		expect((await postJson("/api/me/password/code", {})).status).toBe(401);
		const { cookie, email } = await register("erin-code");
		const res = await postJson("/api/me/password/code", {}, { cookie });
		expect(res.status).toBe(503);
		const row = await env.DB.prepare(
			"SELECT id FROM email_codes WHERE email = ? AND purpose = 'change-password'",
		)
			.bind(email)
			.first();
		expect(row).toBeNull();
	});

	it("找回密码：邮箱验证码重置密码并撤销全部会话", async () => {
		const { cookie, email } = await register("frank-reset");

		// 未注册邮箱：发码与重置均 404
		expect((await postJson("/api/email-code", { email: "nobody@example.com", purpose: "reset" })).status).toBe(404);
		expect(
			(await postJson("/api/reset-password", { email: "nobody@example.com", code: "123456", newPassword: "new-password-123" })).status,
		).toBe(404);

		await issueCode(email, "reset", "111111");
		expect((await postJson("/api/reset-password", { email, code: "222222", newPassword: "new-password-123" })).status).toBe(400);
		expect((await postJson("/api/reset-password", { email, code: "111111", newPassword: "short" })).status).toBe(400);

		const ok = await postJson("/api/reset-password", { email, code: "111111", newPassword: "new-password-123" });
		expect(ok.status).toBe(200);

		// 旧会话全部撤销，旧密码失效，新密码可登录
		expect((await SELF.fetch("http://example.com/api/me", { headers: { cookie } })).status).toBe(401);
		expect((await postJson("/api/login", { username: "frank-reset", password: "correct-horse-battery" })).status).toBe(401);
		expect((await postJson("/api/login", { username: "frank-reset", password: "new-password-123" })).status).toBe(200);
	});

	it("换绑邮箱：登录密码 + 新邮箱验证码，未绑定邮箱也可绑定", async () => {
		const { cookie } = await register("grace-bind");
		const password = "correct-horse-battery";
		const newEmail = "grace-new@example.com";

		// 未登录 401；密码错误 / 邮箱格式错误 / 与当前绑定相同
		expect((await postJson("/api/me/email/code", { password, email: newEmail })).status).toBe(401);
		expect((await postJson("/api/me/email/code", { password: "wrong-password", email: newEmail }, { cookie })).status).toBe(401);
		expect((await postJson("/api/me/email/code", { password, email: "bad" }, { cookie })).status).toBe(400);
		expect((await postJson("/api/me/email/code", { password, email: "grace-bind@example.com" }, { cookie })).status).toBe(400);

		// 已被其他账号使用
		await register("heidi-bind");
		expect((await postJson("/api/me/email/code", { password, email: "heidi-bind@example.com" }, { cookie })).status).toBe(409);
		expect((await postJson("/api/me/email", { password, email: "heidi-bind@example.com", code: "111111" }, { cookie })).status).toBe(409);

		// 模拟收到新邮箱验证码（测试环境不真正发信）
		await issueCode(newEmail, "change-email", "111111");
		expect((await postJson("/api/me/email", { password: "wrong-password", email: newEmail, code: "111111" }, { cookie })).status).toBe(401);
		expect((await postJson("/api/me/email", { password, email: newEmail, code: "222222" }, { cookie })).status).toBe(400);

		const ok = await postJson("/api/me/email", { password, email: newEmail, code: "111111" }, { cookie });
		expect(ok.status).toBe(200);
		expect((await ok.json()).user.email).toBe(newEmail);

		// 会话保持；旧邮箱不再能用于找回密码；已消费验证码不可复用
		expect((await SELF.fetch("http://example.com/api/me", { headers: { cookie } })).status).toBe(200);
		expect((await postJson("/api/email-code", { email: "grace-bind@example.com", purpose: "reset" })).status).toBe(404);
		expect((await postJson("/api/me/email", { password, email: newEmail, code: "111111" }, { cookie })).status).toBe(400);

		// 管理员（/init 创建、未绑定邮箱）验证密码后可直接绑定
		const adminLogin = await postJson("/api/login", { username: "root", password: "root-password-123" });
		const adminCookie = sessionCookie(adminLogin);
		await issueCode("root-bind@example.com", "change-email", "111111");
		const bind = await postJson(
			"/api/me/email",
			{ password: "root-password-123", email: "root-bind@example.com", code: "111111" },
			{ cookie: adminCookie },
		);
		expect(bind.status).toBe(200);
		expect((await bind.json()).user.email).toBe("root-bind@example.com");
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

	it("相同内容跨设备/跨客户端不再重复上传", async () => {
		const { cookie } = await register("dedup-user");
		const first = await push(cookie, "shared clipboard text", {
			device: "Pixel",
			clientId: "dedup-1",
		});
		expect(first.response.status).toBe(201);
		expect(first.body.duplicate).toBe(false);

		const second = await push(cookie, "shared clipboard text", {
			device: "Windows",
			clientId: "dedup-2",
		});
		expect(second.response.status).toBe(200);
		expect(second.body.duplicate).toBe(true);
		expect(second.body.item.id).toBe(first.body.item.id);

		const third = await push(cookie, "shared clipboard text", { device: "浏览器" });
		expect(third.body.duplicate).toBe(true);
		expect(third.body.item.id).toBe(first.body.item.id);

		const history = await (
			await SELF.fetch("http://example.com/api/clipboard/history?limit=100", {
				headers: { cookie },
			})
		).json();
		expect(history.items.filter((i) => i.content === "shared clipboard text")).toHaveLength(1);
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

	it("按设备筛选剪贴板、返回设备列表与按设备清空", async () => {
		const { cookie } = await register("ivan");
		const appLogin = await postJson(
			"/api/login",
			{ username: "ivan", password: "correct-horse-battery", device: "Pixel 9" },
			{ "x-client": "app" },
		);
		const { token } = await appLogin.json();

		// App 推送未带 device 时沿用当前登录会话的设备名
		const appPush = await SELF.fetch("http://example.com/api/clipboard", {
			method: "POST",
			headers: { "content-type": "application/json", authorization: `Bearer ${token}` },
			body: JSON.stringify({ content: "from pixel" }),
		});
		expect(appPush.status).toBe(201);
		expect((await appPush.json()).item.device).toBe("Pixel 9");

		await push(cookie, "from laptop", { device: "Chrome · Test" });

		const devicesRes = await SELF.fetch("http://example.com/api/clipboard/devices", {
			headers: { cookie },
		});
		expect(devicesRes.status).toBe(200);
		const { devices, current_session_id } = await devicesRes.json();
		const names = devices.map((d) => d.device);
		expect(names).toEqual(expect.arrayContaining(["Pixel 9", "浏览器"]));
		expect(devices.find((d) => d.device === "浏览器").current).toBe(true);
		expect(devices.find((d) => d.device === "Pixel 9")).toMatchObject({
			client: "app",
			current: false,
		});
		// 设备列表需带会话 id，供网页端右键「移除设备」精确撤销
		expect(typeof current_session_id).toBe("string");
		expect(current_session_id.length).toBeGreaterThan(0);
		for (const device of devices) {
			expect(Array.isArray(device.session_ids)).toBe(true);
			expect(device.session_ids.length).toBeGreaterThan(0);
		}
		const browserDevice = devices.find((d) => d.device === "浏览器");
		expect(browserDevice.session_ids).toContain(current_session_id);

		const pixelHistory = await (
			await SELF.fetch(
				`http://example.com/api/clipboard/history?device=${encodeURIComponent("Pixel 9")}`,
				{ headers: { cookie } },
			)
		).json();
		expect(pixelHistory.items.map((i) => i.content)).toEqual(["from pixel"]);

		const laptopHistory = await (
			await SELF.fetch(
				`http://example.com/api/clipboard/history?device=${encodeURIComponent("Chrome · Test")}`,
				{ headers: { cookie } },
			)
		).json();
		expect(laptopHistory.items.map((i) => i.content)).toEqual(["from laptop"]);

		// 全局关键词搜索：跨设备匹配内容或设备名，通配符按字面量处理
		const searchContent = await (
			await SELF.fetch("http://example.com/api/clipboard/history?q=from", { headers: { cookie } })
		).json();
		expect(searchContent.items.map((i) => i.content).sort()).toEqual(["from laptop", "from pixel"]);
		const searchDevice = await (
			await SELF.fetch(`http://example.com/api/clipboard/history?q=${encodeURIComponent("Pixel")}`, {
				headers: { cookie },
			})
		).json();
		expect(searchDevice.items.map((i) => i.content)).toEqual(["from pixel"]);
		const searchWildcard = await (
			await SELF.fetch(`http://example.com/api/clipboard/history?q=${encodeURIComponent("%")}`, {
				headers: { cookie },
			})
		).json();
		expect(searchWildcard.items).toEqual([]);
		const searchTooLong = await SELF.fetch(
			`http://example.com/api/clipboard/history?q=${"x".repeat(101)}`,
			{ headers: { cookie } },
		);
		expect(searchTooLong.status).toBe(400);

		// 按设备清空不影响其他设备
		const cleared = await (
			await SELF.fetch(
				`http://example.com/api/clipboard?device=${encodeURIComponent("Pixel 9")}`,
				{ method: "DELETE", headers: { cookie } },
			)
		).json();
		expect(cleared.deleted).toBe(1);
		const remaining = await (
			await SELF.fetch("http://example.com/api/clipboard/history", { headers: { cookie } })
		).json();
		expect(remaining.items.map((i) => i.content)).toEqual(["from laptop"]);

		// 非法 device 参数
		expect(
			(
				await SELF.fetch(`http://example.com/api/clipboard/history?device=${"x".repeat(101)}`, {
					headers: { cookie },
				})
			).status,
		).toBe(400);
		expect(
			(
				await SELF.fetch(`http://example.com/api/clipboard?device=${"x".repeat(101)}`, {
					method: "DELETE",
					headers: { cookie },
				})
			).status,
		).toBe(400);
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

describe("控制台", () => {
	it("普通用户只能管理自己的已登录设备，无法访问用户管理与设置接口", async () => {
		const first = await register("console-user");
		const login = await postJson("/api/login", {
			username: "console-user",
			password: "correct-horse-battery",
		});
		expect(login.status).toBe(200);
		const cookie2 = sessionCookie(login);

		const page1Res = await SELF.fetch(
			"http://example.com/api/console/sessions?page=1&page_size=1",
			{ headers: { cookie: cookie2 } },
		);
		expect(page1Res.status).toBe(200);
		const page1 = await page1Res.json();
		expect(page1).toMatchObject({ total: 2, page: 1, page_size: 1, total_pages: 2 });
		expect(page1.sessions.length).toBe(1);
		// 当前设备置顶：即使分页大小为 1，第一条也必须是当前会话
		expect(page1.sessions[0].current).toBe(true);

		const page2 = await (
			await SELF.fetch("http://example.com/api/console/sessions?page=2&page_size=1", {
				headers: { cookie: cookie2 },
			})
		).json();
		expect(page2.sessions.length).toBe(1);

		const sessions = [...page1.sessions, ...page2.sessions];
		expect(sessions.filter((s) => s.current).length).toBe(1);
		// 普通用户看不到其他用户信息
		expect(sessions.every((s) => !("username" in s))).toBe(true);

		// 非法分页参数
		expect(
			(
				await SELF.fetch("http://example.com/api/console/sessions?page=0", {
					headers: { cookie: cookie2 },
				})
			).status,
		).toBe(400);
		expect(
			(
				await SELF.fetch("http://example.com/api/console/sessions?page_size=999", {
					headers: { cookie: cookie2 },
				})
			).status,
		).toBe(400);

		// 移除自己的另一台设备后，其 Cookie 立即失效
		const other = sessions.find((s) => !s.current);
		const removed = await SELF.fetch(
			`http://example.com/api/console/sessions/${other.id}`,
			{ method: "DELETE", headers: { cookie: cookie2 } },
		);
		expect(removed.status).toBe(200);
		expect((await SELF.fetch("http://example.com/api/me", { headers: { cookie: first.cookie } })).status).toBe(401);
		expect((await SELF.fetch("http://example.com/api/me", { headers: { cookie: cookie2 } })).status).toBe(200);

		// 管理员专属接口一律 403
		expect(
			(await SELF.fetch("http://example.com/api/console/users", { headers: { cookie: cookie2 } })).status,
		).toBe(403);
		expect(
			(await SELF.fetch("http://example.com/api/console/settings", { headers: { cookie: cookie2 } })).status,
		).toBe(403);
		const put = await SELF.fetch("http://example.com/api/console/settings", {
			method: "PUT",
			headers: { "content-type": "application/json", cookie: cookie2 },
			body: JSON.stringify({ allow_registration: false }),
		});
		expect(put.status).toBe(403);

		// 再次登录后，「移除其他设备」一次性清除其他会话，当前设备保留
		const login3 = await postJson("/api/login", {
			username: "console-user",
			password: "correct-horse-battery",
		});
		const cookie3 = sessionCookie(login3);
		const bulk = await SELF.fetch("http://example.com/api/console/sessions", {
			method: "DELETE",
			headers: { cookie: cookie3 },
		});
		expect(bulk.status).toBe(200);
		expect((await bulk.json()).deleted).toBe(1);
		expect((await SELF.fetch("http://example.com/api/me", { headers: { cookie: cookie2 } })).status).toBe(401);
		expect((await SELF.fetch("http://example.com/api/me", { headers: { cookie: cookie3 } })).status).toBe(200);

		// 未登录 401
		expect((await SELF.fetch("http://example.com/api/console/sessions")).status).toBe(401);
	});

	it("管理员可查看全部设备、管理用户并切换注册开关", async () => {
		const adminLogin = await postJson("/api/login", {
			username: "root",
			password: "root-password-123",
		});
		expect(adminLogin.status).toBe(200);
		const adminCookie = sessionCookie(adminLogin);

		// App 登录携带设备名
		const target = await register("console-target");
		const appLogin = await postJson(
			"/api/login",
			{ username: "console-target", password: "correct-horse-battery", device: "Pixel 9" },
			{ "x-client": "app" },
		);
		expect(appLogin.status).toBe(200);
		const { token: appToken } = await appLogin.json();
		expect(typeof appToken).toBe("string");

		const sessionsRes = await SELF.fetch("http://example.com/api/console/sessions?page=1&page_size=50", {
			headers: { cookie: adminCookie },
		});
		expect(sessionsRes.status).toBe(200);
		const { sessions } = await sessionsRes.json();
		const appSession = sessions.find(
			(s) => s.username === "console-target" && s.client === "app" && s.device === "Pixel 9",
		);
		expect(appSession).toBeTruthy();
		expect(appSession.username).toBe("console-target");
		expect(new Set(sessions.map((s) => s.username)).size).toBeGreaterThan(1);

		// 普通用户不能移除他人的会话
		const adminSession = sessions.find((s) => s.username === "root" && s.current);
		expect(adminSession).toBeTruthy();
		const cross = await SELF.fetch(`http://example.com/api/console/sessions/${adminSession.id}`, {
			method: "DELETE",
			headers: { authorization: `Bearer ${appToken}` },
		});
		expect(cross.status).toBe(404);

		// 控制台页面与资源
		const consolePage = await SELF.fetch("http://example.com/console", {
			headers: { cookie: adminCookie },
		});
		expect(consolePage.status).toBe(200);
		expect(await consolePage.text()).toContain("控制台");

		// 用户列表（分页）
		const usersRes = await SELF.fetch("http://example.com/api/console/users?page=1&page_size=50", {
			headers: { cookie: adminCookie },
		});
		expect(usersRes.status).toBe(200);
		const { users } = await usersRes.json();
		const pagedUsers = await (
			await SELF.fetch("http://example.com/api/console/users?page=1&page_size=2", {
				headers: { cookie: adminCookie },
			})
		).json();
		expect(pagedUsers.users.length).toBe(2);
		expect(pagedUsers.page).toBe(1);
		expect(pagedUsers.total).toBe(users.length);
		expect(pagedUsers.total_pages).toBe(Math.ceil(users.length / 2));
		const targetRow = users.find((u) => u.username === "console-target");
		expect(targetRow).toMatchObject({ is_admin: false, disabled: false });
		expect(targetRow.session_count).toBeGreaterThanOrEqual(2);

		// 禁用：全部会话失效且无法登录
		const disable = await SELF.fetch(`http://example.com/api/console/users/${targetRow.id}`, {
			method: "PATCH",
			headers: { "content-type": "application/json", cookie: adminCookie },
			body: JSON.stringify({ disabled: true }),
		});
		expect(disable.status).toBe(200);
		expect(
			(await SELF.fetch("http://example.com/api/me", { headers: { authorization: `Bearer ${appToken}` } })).status,
		).toBe(401);
		expect((await SELF.fetch("http://example.com/api/me", { headers: { cookie: target.cookie } })).status).toBe(401);
		const disabledLogin = await postJson("/api/login", {
			username: "console-target",
			password: "correct-horse-battery",
		});
		expect(disabledLogin.status).toBe(403);
		expect((await disabledLogin.json()).error).toBe("账号已被禁用，请联系管理员");

		// 启用后可重新登录
		const enable = await SELF.fetch(`http://example.com/api/console/users/${targetRow.id}`, {
			method: "PATCH",
			headers: { "content-type": "application/json", cookie: adminCookie },
			body: JSON.stringify({ disabled: false }),
		});
		expect(enable.status).toBe(200);
		expect(
			(
				await postJson("/api/login", {
					username: "console-target",
					password: "correct-horse-battery",
				})
			).status,
		).toBe(200);

		// 注册开关
		const off = await SELF.fetch("http://example.com/api/console/settings", {
			method: "PUT",
			headers: { "content-type": "application/json", cookie: adminCookie },
			body: JSON.stringify({ allow_registration: false }),
		});
		expect(off.status).toBe(200);
		expect((await off.json()).allow_registration).toBe(false);
		expect(
			(await (await SELF.fetch("http://example.com/api/config")).json()).allow_registration,
		).toBe(false);
		expect(
			(await postJson("/api/email-code", { email: "blocked@example.com", purpose: "register" })).status,
		).toBe(403);
		const blockedCode = await issueCode("blocked@example.com");
		const blockedRegister = await postJson("/api/register", {
			username: "blocked",
			email: "blocked@example.com",
			code: blockedCode,
			password: "another-password",
		});
		expect(blockedRegister.status).toBe(403);
		// 已有用户登录不受影响
		expect(
			(
				await postJson("/api/login", {
					username: "console-target",
					password: "correct-horse-battery",
				})
			).status,
		).toBe(200);
		const on = await SELF.fetch("http://example.com/api/console/settings", {
			method: "PUT",
			headers: { "content-type": "application/json", cookie: adminCookie },
			body: JSON.stringify({ allow_registration: true }),
		});
		expect((await on.json()).allow_registration).toBe(true);

		// 管理员不能修改/删除自己
		const adminRow = users.find((u) => u.username === "root");
		const selfPatch = await SELF.fetch(`http://example.com/api/console/users/${adminRow.id}`, {
			method: "PATCH",
			headers: { "content-type": "application/json", cookie: adminCookie },
			body: JSON.stringify({ disabled: true }),
		});
		expect(selfPatch.status).toBe(400);
		const selfDelete = await SELF.fetch(`http://example.com/api/console/users/${adminRow.id}`, {
			method: "DELETE",
			headers: { cookie: adminCookie },
		});
		expect(selfDelete.status).toBe(400);

		// 删除用户：账号与设备一并清理
		const del = await SELF.fetch(`http://example.com/api/console/users/${targetRow.id}`, {
			method: "DELETE",
			headers: { cookie: adminCookie },
		});
		expect(del.status).toBe(200);
		expect(
			(
				await postJson("/api/login", {
					username: "console-target",
					password: "correct-horse-battery",
				})
			).status,
		).toBe(401);
		const afterUsers = (
			await (
				await SELF.fetch("http://example.com/api/console/users?page=1&page_size=50", {
					headers: { cookie: adminCookie },
				})
			).json()
		).users;
		expect(afterUsers.some((u) => u.username === "console-target")).toBe(false);
	});

	it("移除设备连带删除其剪贴板记录，同名设备仍有活跃会话时保留", async () => {
		const { cookie } = await register("purge-user");
		const loginA = await postJson(
			"/api/login",
			{ username: "purge-user", password: "correct-horse-battery", device: "Pixel 9" },
			{ "x-client": "app" },
		);
		const { token: tokenA } = await loginA.json();
		const loginB = await postJson(
			"/api/login",
			{ username: "purge-user", password: "correct-horse-battery", device: "Pixel 9" },
			{ "x-client": "app" },
		);
		expect(loginB.status).toBe(200);

		// App 推送未带 device，沿用会话设备名 Pixel 9
		for (const content of ["pixel one", "pixel two"]) {
			const res = await SELF.fetch("http://example.com/api/clipboard", {
				method: "POST",
				headers: { "content-type": "application/json", authorization: `Bearer ${tokenA}` },
				body: JSON.stringify({ content }),
			});
			expect(res.status).toBe(201);
		}
		await push(cookie, "web note");

		const { sessions } = await (
			await SELF.fetch("http://example.com/api/console/sessions?page=1&page_size=50", {
				headers: { cookie },
			})
		).json();
		const pixels = sessions.filter((s) => s.device === "Pixel 9");
		expect(pixels.length).toBe(2);

		// 移除其中一个同名设备：另一个仍活跃，剪贴板记录保留
		const first = await SELF.fetch(`http://example.com/api/console/sessions/${pixels[0].id}`, {
			method: "DELETE",
			headers: { cookie },
		});
		expect(first.status).toBe(200);
		expect((await first.json()).clipboard_deleted).toBe(0);
		const kept = await (
			await SELF.fetch(
				`http://example.com/api/clipboard/history?device=${encodeURIComponent("Pixel 9")}`,
				{ headers: { cookie } },
			)
		).json();
		expect(kept.items.map((i) => i.content)).toEqual(["pixel two", "pixel one"]);

		// 移除最后一个同名设备：剪贴板记录一并删除
		const second = await SELF.fetch(`http://example.com/api/console/sessions/${pixels[1].id}`, {
			method: "DELETE",
			headers: { cookie },
		});
		expect(second.status).toBe(200);
		expect((await second.json()).clipboard_deleted).toBe(2);
		const gone = await (
			await SELF.fetch(
				`http://example.com/api/clipboard/history?device=${encodeURIComponent("Pixel 9")}`,
				{ headers: { cookie } },
			)
		).json();
		expect(gone.items).toEqual([]);

		// 其他设备的记录不受影响
		const remaining = await (
			await SELF.fetch("http://example.com/api/clipboard/history", { headers: { cookie } })
		).json();
		expect(remaining.items.map((i) => i.content)).toEqual(["web note"]);
	});

	it("移除其他全部设备连带清理其记录，当前设备与其他用户记录不受影响", async () => {
		const { cookie } = await register("purge-bulk");
		const appLogin = await postJson(
			"/api/login",
			{ username: "purge-bulk", password: "correct-horse-battery", device: "Old Phone" },
			{ "x-client": "app" },
		);
		const { token } = await appLogin.json();
		for (const content of ["old one", "old two"]) {
			const res = await SELF.fetch("http://example.com/api/clipboard", {
				method: "POST",
				headers: { "content-type": "application/json", authorization: `Bearer ${token}` },
				body: JSON.stringify({ content }),
			});
			expect(res.status).toBe(201);
		}
		await push(cookie, "keep me");

		// 其他用户的同名设备记录不受影响
		const bystander = await register("purge-bystander");
		await push(bystander.cookie, "bystander note", { device: "Old Phone" });

		const bulk = await SELF.fetch("http://example.com/api/console/sessions", {
			method: "DELETE",
			headers: { cookie },
		});
		expect(bulk.status).toBe(200);
		const body = await bulk.json();
		expect(body.deleted).toBe(1);
		expect(body.clipboard_deleted).toBe(2);

		const mine = await (
			await SELF.fetch("http://example.com/api/clipboard/history", { headers: { cookie } })
		).json();
		expect(mine.items.map((i) => i.content)).toEqual(["keep me"]);
		const theirs = await (
			await SELF.fetch("http://example.com/api/clipboard/history", {
				headers: { cookie: bystander.cookie },
			})
		).json();
		expect(theirs.items.map((i) => i.content)).toEqual(["bystander note"]);
		expect(
			(await SELF.fetch("http://example.com/api/me", { headers: { authorization: `Bearer ${token}` } })).status,
		).toBe(401);
	});
});

describe("设备 ID 认证", () => {
	const ID_A = "11111111-1111-4111-8111-111111111111";
	const ID_B = "22222222-2222-4222-8222-222222222222";
	const ID_C = "33333333-3333-4333-8333-333333333333";

	it("登录/注册携带 UUID 设备 ID：同账号重复视为同一设备，跨账号冲突返回 409", async () => {
		const first = await register("dev-user");
		// 初始化管理员已在前面登记，这里用新账号重新登录并登记设备 ID
		const loginA = await postJson(
			"/api/login",
			{ username: "dev-user", password: "correct-horse-battery", device: "同名电脑", deviceId: ID_A },
			{ "x-client": "desktop" },
		);
		expect(loginA.status).toBe(200);
		const { token: tokenA } = await loginA.json();

		// 同账号再次用同一设备 ID 登录：duplicate=true，可与已有会话并行
		const again = await postJson(
			"/api/login",
			{ username: "dev-user", password: "correct-horse-battery", device: "同名电脑", deviceId: ID_A },
			{ "x-client": "desktop" },
		);
		expect(again.status).toBe(200);

		// 另一台同名电脑使用不同设备 ID：登记成功，不应冲突
		const loginB = await postJson(
			"/api/login",
			{ username: "dev-user", password: "correct-horse-battery", device: "同名电脑", deviceId: ID_B },
			{ "x-client": "desktop" },
		);
		expect(loginB.status).toBe(200);
		const { token: tokenB } = await loginB.json();

		// 设备列表按设备 ID 拆分同名设备
		const devices = (
			await SELF.fetch("http://example.com/api/clipboard/devices", { headers: { cookie: first.cookie } })
		).json();
		const sameName = (await devices).devices.filter((d) => d.device === "同名电脑");
		expect(sameName.map((d) => d.device_id).sort()).toEqual([ID_A, ID_B]);
		expect(sameName.every((d) => d.session_ids.length >= 1)).toBe(true);

		// 设备 ID 已被 dev-user 占用：其他账号登录或注册均返回 409 冲突
		const conflictLogin = await postJson(
			"/api/login",
			{ username: "console-user", password: "correct-horse-battery", deviceId: ID_A },
			{ "x-client": "desktop" },
		);
		expect(conflictLogin.status).toBe(409);
		expect((await conflictLogin.json()).code).toBe("DEVICE_ID_CONFLICT");

		const email = "dev-clone@example.com";
		const code = await issueCode(email);
		const conflictRegister = await postJson("/api/register", {
			username: "dev-clone",
			email,
			code,
			password: "correct-horse-battery",
			deviceId: ID_A,
		});
		expect(conflictRegister.status).toBe(409);
		expect((await conflictRegister.json()).code).toBe("DEVICE_ID_CONFLICT");
		// 冲突时不留下半成品账号
		expect(
			(
				await env.DB.prepare("SELECT id FROM users WHERE username = ?").bind("dev-clone").first()
			)?.id,
		).toBeFalsy();

		// 非法 UUID 一律 400
		expect(
			(
				await postJson(
					"/api/login",
					{ username: "dev-user", password: "correct-horse-battery", deviceId: "not-a-uuid" },
					{ "x-client": "desktop" },
				)
			).status,
		).toBe(400);
		expect(
			(
				await SELF.fetch("http://example.com/api/device/register", {
					method: "POST",
					headers: { "content-type": "application/json", authorization: `Bearer ${tokenA}` },
					body: JSON.stringify({ deviceId: "bad" }),
				})
			).status,
		).toBe(400);

		// 推送携带设备 ID：同名设备的历史彼此隔离，清空也只影响对应设备
		const pushA = await SELF.fetch("http://example.com/api/clipboard", {
			method: "POST",
			headers: { "content-type": "application/json", authorization: `Bearer ${tokenA}` },
			body: JSON.stringify({ content: "from computer A", device: "同名电脑", deviceId: ID_A }),
		});
		expect(pushA.status).toBe(201);
		expect((await pushA.json()).item.device_id).toBe(ID_A);
		const pushB = await SELF.fetch("http://example.com/api/clipboard", {
			method: "POST",
			headers: { "content-type": "application/json", authorization: `Bearer ${tokenB}` },
			body: JSON.stringify({ content: "from computer B", device: "同名电脑", deviceId: ID_B }),
		});
		expect(pushB.status).toBe(201);

		const historyA = await (
			await SELF.fetch(`http://example.com/api/clipboard/history?deviceId=${ID_A}`, {
				headers: { cookie: first.cookie },
			})
		).json();
		expect(historyA.items.map((i) => i.content)).toEqual(["from computer A"]);
		const historyB = await (
			await SELF.fetch(`http://example.com/api/clipboard/history?deviceId=${ID_B}`, {
				headers: { cookie: first.cookie },
			})
		).json();
		expect(historyB.items.map((i) => i.content)).toEqual(["from computer B"]);
		// 非法 deviceId 查询参数
		expect(
			(
				await SELF.fetch("http://example.com/api/clipboard/history?deviceId=bad", {
					headers: { cookie: first.cookie },
				})
			).status,
		).toBe(400);

		const clearA = await (
			await SELF.fetch(`http://example.com/api/clipboard?deviceId=${ID_A}`, {
				method: "DELETE",
				headers: { cookie: first.cookie },
			})
		).json();
		expect(clearA.deleted).toBe(1);
		const remainB = await (
			await SELF.fetch(`http://example.com/api/clipboard/history?deviceId=${ID_B}`, {
				headers: { cookie: first.cookie },
			})
		).json();
		expect(remainB.items.map((i) => i.content)).toEqual(["from computer B"]);

		// 启动后上报设备 ID：把当前会话绑定到该设备并识别为同账号重复登记
		const bound = await SELF.fetch("http://example.com/api/device/register", {
			method: "POST",
			headers: { "content-type": "application/json", authorization: `Bearer ${tokenA}` },
			body: JSON.stringify({ deviceId: ID_B, device: "改名后的电脑" }),
		});
		expect(bound.status).toBe(200);
		expect((await bound.json()).duplicate).toBe(true);
		// 当前会话已绑定到 ID_B，且设备名同步更新
		const boundDevices = await (
			await SELF.fetch("http://example.com/api/clipboard/devices", {
				headers: { authorization: `Bearer ${tokenA}` },
			})
		).json();
		const currentDevice = boundDevices.devices.find((d) => d.current);
		expect(currentDevice.device_id).toBe(ID_B);
		expect(currentDevice.device).toBe("改名后的电脑");

		// 用户删除时一并清理设备登记，释放设备 ID
		const adminLogin = await postJson("/api/login", {
			username: "root",
			password: "root-password-123",
		});
		const adminCookie = sessionCookie(adminLogin);
		const userId = (
			await env.DB.prepare("SELECT id FROM users WHERE username = ?").bind("dev-user").first()
		).id;
		const deleted = await SELF.fetch(`http://example.com/api/console/users/${userId}`, {
			method: "DELETE",
			headers: { cookie: adminCookie },
		});
		expect(deleted.status).toBe(200);
		const leftover = await env.DB.prepare("SELECT COUNT(*) AS count FROM devices WHERE user_id = ?")
			.bind(userId)
			.first();
		expect(Number(leftover.count)).toBe(0);

		// 释放后其他账号可重新登记该设备 ID
		const reuse = await postJson(
			"/api/login",
			{ username: "console-user", password: "correct-horse-battery", deviceId: ID_A },
			{ "x-client": "desktop" },
		);
		expect(reuse.status).toBe(200);
	});

	it("移除设备按设备 ID 精确删除剪贴板，不影响同名另一台设备", async () => {
		const PURGE_A = "aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaaa";
		const PURGE_C = "cccccccc-cccc-4ccc-8ccc-cccccccccccc";
		const { cookie } = await register("dev-purge");
		const loginA = await postJson(
			"/api/login",
			{ username: "dev-purge", password: "correct-horse-battery", device: "办公室电脑", deviceId: PURGE_A },
			{ "x-client": "desktop" },
		);
		expect(loginA.status).toBe(200);
		const { token: tokenA } = await loginA.json();
		const loginB = await postJson(
			"/api/login",
			{ username: "dev-purge", password: "correct-horse-battery", device: "办公室电脑", deviceId: PURGE_C },
			{ "x-client": "desktop" },
		);
		expect(loginB.status).toBe(200);
		const { token: tokenB } = await loginB.json();

		for (const [token, content] of [
			[tokenA, "device A note"],
			[tokenB, "device C note"],
		]) {
			const res = await SELF.fetch("http://example.com/api/clipboard", {
				method: "POST",
				headers: { "content-type": "application/json", authorization: `Bearer ${token}` },
				body: JSON.stringify({ content, device: "办公室电脑" }),
			});
			expect(res.status).toBe(201);
			expect((await res.json()).item.device_id).toBe(token === tokenA ? PURGE_A : PURGE_C);
		}
		await push(cookie, "web note");

		const { sessions } = await (
			await SELF.fetch("http://example.com/api/console/sessions?page=1&page_size=50", {
				headers: { cookie },
			})
		).json();
		const target = sessions.find((s) => s.device_id === PURGE_A);
		expect(target).toBeTruthy();
		const removed = await SELF.fetch(`http://example.com/api/console/sessions/${target.id}`, {
			method: "DELETE",
			headers: { cookie },
		});
		expect(removed.status).toBe(200);
		expect((await removed.json()).clipboard_deleted).toBe(1);

		const remainC = await (
			await SELF.fetch(`http://example.com/api/clipboard/history?deviceId=${PURGE_C}`, {
				headers: { cookie },
			})
		).json();
		expect(remainC.items.map((i) => i.content)).toEqual(["device C note"]);
		const remainA = await (
			await SELF.fetch(`http://example.com/api/clipboard/history?deviceId=${PURGE_A}`, {
				headers: { cookie },
			})
		).json();
		expect(remainA.items).toEqual([]);
	});
});

describe("定时清理", () => {
	it("每周定时任务清理 7 天前的剪贴板记录、过期会话与验证码", async () => {
		const { cookie, body: userBody } = await register("cleanup-user");
		const { cookie: otherCookie } = await register("cleanup-other");
		const userId = userBody.user.id;

		const oldPush = await push(cookie, "eight days ago");
		const recentPush = await push(cookie, "six days ago");
		const otherOldPush = await push(otherCookie, "other eight days ago");
		expect(oldPush.response.status).toBe(201);
		expect(recentPush.response.status).toBe(201);
		expect(otherOldPush.response.status).toBe(201);

		const scheduledTime = Date.now();
		const dayMs = 24 * 60 * 60 * 1000;
		const nowSec = Math.floor(scheduledTime / 1000);
		const setCreatedAt = async (id, iso) => {
			await env.DB.prepare("UPDATE clipboard SET created_at = ? WHERE id = ?").bind(iso, id).run();
		};
		await setCreatedAt(oldPush.body.item.id, new Date(scheduledTime - 8 * dayMs).toISOString());
		await setCreatedAt(recentPush.body.item.id, new Date(scheduledTime - 6 * dayMs).toISOString());
		await setCreatedAt(otherOldPush.body.item.id, new Date(scheduledTime - 8 * dayMs).toISOString());

		// 过期、未过期但连续 8 天未上报心跳、正常的会话各造一条
		const insertSession = (hash, expiresAt, lastActiveAt = null) =>
			env.DB.prepare(
				"INSERT INTO sessions (token_hash, user_id, expires_at, created_at, last_active_at, client, device, user_agent, ip) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)",
			)
				.bind(hash, userId, expiresAt, nowSec, lastActiveAt, "web", null, "", "")
				.run();
		await insertSession("expired-session-hash", nowSec - 10, nowSec - 600);
		await insertSession("idle-session-hash", nowSec + 3600, nowSec - 8 * 86400);
		await insertSession("valid-session-hash", nowSec + 3600, nowSec);

		const expiredEmail = "cleanup-code-expired@example.com";
		const validEmail = "cleanup-code-valid@example.com";
		await issueCode(expiredEmail, "register", TEST_CODE, nowSec - 10);
		await issueCode(validEmail, "register", TEST_CODE, nowSec + 600);

		const controller = createScheduledController({ scheduledTime, cron: "0 18 * * SUN" });
		const ctx = createExecutionContext();
		await worker.scheduled(controller, env, ctx);
		await waitOnExecutionContext(ctx);

		// 8 天前的记录被清理，6 天前的保留；清理覆盖所有用户
		const mine = await (
			await SELF.fetch("http://example.com/api/clipboard/history", { headers: { cookie } })
		).json();
		expect(mine.items.map((i) => i.content)).toEqual(["six days ago"]);
		const theirs = await (
			await SELF.fetch("http://example.com/api/clipboard/history", { headers: { cookie: otherCookie } })
		).json();
		expect(theirs.items).toEqual([]);

		const expiredSession = await env.DB.prepare("SELECT token_hash FROM sessions WHERE token_hash = ?")
			.bind("expired-session-hash")
			.first();
		expect(expiredSession).toBeNull();
		const idleSession = await env.DB.prepare("SELECT token_hash FROM sessions WHERE token_hash = ?")
			.bind("idle-session-hash")
			.first();
		expect(idleSession).toBeNull();
		const validSession = await env.DB.prepare("SELECT token_hash FROM sessions WHERE token_hash = ?")
			.bind("valid-session-hash")
			.first();
		expect(validSession).not.toBeNull();

		const expiredCodeCount = await env.DB.prepare("SELECT COUNT(*) AS count FROM email_codes WHERE email = ?")
			.bind(expiredEmail)
			.first();
		expect(Number(expiredCodeCount.count)).toBe(0);
		const validCodeCount = await env.DB.prepare("SELECT COUNT(*) AS count FROM email_codes WHERE email = ?")
			.bind(validEmail)
			.first();
		expect(Number(validCodeCount.count)).toBe(1);

		// 再跑一次仍正常，且不再误删有效数据
		const secondCtx = createExecutionContext();
		await worker.scheduled(createScheduledController({ scheduledTime, cron: "0 18 * * SUN" }), env, secondCtx);
		await waitOnExecutionContext(secondCtx);
		const stillValidSession = await env.DB.prepare("SELECT token_hash FROM sessions WHERE token_hash = ?")
			.bind("valid-session-hash")
			.first();
		expect(stillValidSession).not.toBeNull();
	});
});
