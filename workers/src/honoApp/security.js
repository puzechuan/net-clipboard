// 统一访问策略：会话 Cookie/令牌、公开路由白名单、登录校验中间件与页面放行
// 会话存放在 D1 的 sessions 表（随机 token 只存 SHA-256 摘要），不依赖全局签名密钥。

import { randomToken, sha256Hex } from "../crypto.js";
import { fail, nowSeconds } from "./http.js";
import { isInitialized } from "../service/init-state.js";
import { claimDevice, normalizeDeviceId } from "../service/device-service.js";

const COOKIE_NAME = "nc_session";
// 会话有效期 7 天：每次心跳上报会把有效期从当前时刻顺延 7 天；连续 7 天未上报即失效
export const SESSION_MAX_AGE = 7 * 24 * 60 * 60;

// 白名单中的接口无需登录即可访问；其他 /api/* 接口统一要求登录。
export const PUBLIC_ROUTES = [
	{ method: "GET", pattern: /^\/api\/init\/status$/ },
	{ method: "POST", pattern: /^\/api\/init$/ },
	{ method: "POST", pattern: /^\/api\/email-code$/ },
	{ method: "POST", pattern: /^\/api\/register$/ },
	{ method: "POST", pattern: /^\/api\/reset-password$/ },
	{ method: "POST", pattern: /^\/api\/login$/ },
	{ method: "POST", pattern: /^\/api\/logout$/ },
	{ method: "GET", pattern: /^\/api\/config$/ },
	{ method: "GET", pattern: /^\/api\/health$/ },
];

// 系统尚未初始化时仅允许访问的接口：健康检查、初始化状态查询、提交初始化
export function isInitPhaseRoute(method, pathname) {
	return (
		(method === "GET" && (pathname === "/api/health" || pathname === "/api/init/status")) ||
		(method === "POST" && pathname === "/api/init")
	);
}

// 网页用户端静态资源位于 workers/public，按类型分目录存放：
//   workers/public/html/*.html、workers/public/js/*.js、workers/public/css/*.css、workers/public/api/*.js（前端 API 模块）
// 页面路径保持友好别名（/、/login、/register、/init），内部映射到 html/ 下的实际文件。
export const PAGE_ASSETS = new Map([
	["/", "/html/index.html"],
	["/index.html", "/html/index.html"],
	["/console", "/html/console.html"],
	["/console.html", "/html/console.html"],
	["/login", "/html/login.html"],
	["/login.html", "/html/login.html"],
	["/register", "/html/register.html"],
	["/register.html", "/html/register.html"],
	["/reset", "/html/reset.html"],
	["/reset.html", "/html/reset.html"],
	["/init", "/html/init.html"],
	["/init.html", "/html/init.html"],
	// 客户端下载页：无需登录即可访问
	["/download", "/html/download.html"],
	["/download.html", "/html/download.html"],
]);

const INDEX_PAGE_ASSET = "/html/index.html";
const CONSOLE_PAGE_ASSET = "/html/console.html";
const INIT_PAGE_ASSET = "/html/init.html";
const DOWNLOAD_PAGE_ASSET = "/html/download.html";
// 下载页的安装包来源：国内用 Gitee，海外用 GitHub；模板内用占位符，由 Worker 按访问地区替换
const DOWNLOAD_BASE_PLACEHOLDER = "__DOWNLOAD_BASE__";
const DOWNLOAD_BASE_GITEE = "https://gitee.com/kiopu/net-clipboard/releases/download/v1.0.0";
const DOWNLOAD_BASE_GITHUB = "https://github.com/puzechuan/net-clipboard/releases/download/v1.0.0";
// 需要登录才能访问的页面
const PROTECTED_PAGES = new Set([INDEX_PAGE_ASSET, CONSOLE_PAGE_ASSET]);

// 登录后才能访问会跳走的页面：已登录用户不必再看登录/注册页
const AUTH_PAGES = new Set(["/html/login.html", "/html/register.html", "/html/reset.html"]);

// 允许匿名访问的静态资源白名单。
// /api/*.js 是前端 API 模块，与后端 /api/* JSON 接口通过 .js 后缀区分。
export const PUBLIC_ASSET_ROUTES = [
	/^\/html\/[A-Za-z0-9_-]+\.html$/,
	/^\/js\/[A-Za-z0-9_-]+\.js$/,
	/^\/api\/[A-Za-z0-9_-]+\.js$/,
	/^\/css\/[A-Za-z0-9_-]+\.css$/,
	/^\/img\/[A-Za-z0-9_-]+\.(?:jpg|jpeg|png|webp|gif|svg)$/,
];

export function isPublicAsset(pathname) {
	return PUBLIC_ASSET_ROUTES.some((pattern) => pattern.test(pathname));
}

// 解析请求路径对应的静态资源路径；非白名单资源返回 null。
export function resolveAssetPath(pathname) {
	const page = PAGE_ASSETS.get(pathname);
	if (page) return page;
	return isPublicAsset(pathname) ? pathname : null;
}

function getCookie(request, name) {
	const raw = request.headers.get("cookie");
	if (!raw) return null;
	for (const segment of raw.split(";")) {
		const index = segment.indexOf("=");
		if (index < 0) continue;
		if (segment.slice(0, index).trim() === name) {
			try {
				return decodeURIComponent(segment.slice(index + 1).trim());
			} catch {
				return null;
			}
		}
	}
	return null;
}

function cookieOptions(request, maxAge) {
	const secure = new URL(request.url).protocol === "https:" ? "Secure; " : "";
	return `Path=/; HttpOnly; SameSite=Lax; ${secure}Max-Age=${maxAge}`;
}

// 会话凭证：浏览器走 HttpOnly Cookie；手机 App / 桌面端走 Authorization: Bearer <token>
function getSessionToken(request) {
	const cookie = getCookie(request, COOKIE_NAME);
	if (cookie) return { token: cookie, source: "cookie" };
	const header = request.headers.get("authorization");
	const match = /^Bearer\s+(.+)$/i.exec((header ?? "").trim());
	if (match) return { token: match[1].trim(), source: "bearer" };
	return { token: null, source: null };
}

// 当前请求的会话信息（已校验过期与被禁用用户）；无有效会话返回 null
export async function getSession(c) {
	const { token } = getSessionToken(c.req.raw);
	if (!token) return null;
	const tokenHash = await sha256Hex(token);
	const now = nowSeconds();
	// 同时校验过期时间与最近上报时间：即使 expires_at 未及时顺延，
	// 连续 7 天没有心跳上报的会话也一律视为已注销
	const row = await c.env.DB.prepare(
		`SELECT s.user_id FROM sessions s JOIN users u ON u.id = s.user_id
		 WHERE s.token_hash = ? AND s.expires_at > ?
		   AND COALESCE(s.last_active_at, s.created_at) > ?
		   AND u.disabled = 0`,
	)
		.bind(tokenHash, now, now - SESSION_MAX_AGE)
		.first();
	return row ? { userId: row.user_id, tokenHash } : null;
}

// 心跳上报：刷新最近登录/活跃时间并把会话有效期顺延 7 天；会话已失效返回 null
export async function touchSession(c) {
	const now = nowSeconds();
	const expiresAt = now + SESSION_MAX_AGE;
	const info = await c.env.DB.prepare(
		`UPDATE sessions SET last_active_at = ?, expires_at = ?
		 WHERE token_hash = ? AND user_id = ?
		   AND expires_at > ? AND COALESCE(last_active_at, created_at) > ?`,
	)
		.bind(now, expiresAt, c.get("sessionHash"), c.get("userId"), now, now - SESSION_MAX_AGE)
		.run();
	if (!info.meta?.changes) return null;
	return { last_active_at: now, expires_at: expiresAt };
}

export async function getSessionUserId(c) {
	const session = await getSession(c);
	return session ? session.userId : null;
}

function detectClient(request) {
	const client = (request.headers.get("x-client") ?? "").toLowerCase();
	if (client === "app") return "app";
	if (client === "desktop") return "desktop";
	if (client === "linux") return "linux";
	return "web";
}

// 把 User-Agent 归纳成简短可读的设备描述，例如 "Chrome · Windows"
function summarizeUserAgent(ua) {
	if (!ua) return "";
	const browser = /Edg\//.test(ua)
		? "Edge"
		: /Chrome\//.test(ua)
			? "Chrome"
			: /Firefox\//.test(ua)
				? "Firefox"
				: /Safari\//.test(ua)
					? "Safari"
					: "浏览器";
	const os = /Windows/.test(ua)
		? "Windows"
		: /Android/.test(ua)
			? "Android"
			: /iPhone|iPad|iOS/.test(ua)
				? "iOS"
				: /Mac OS X|Macintosh/.test(ua)
					? "macOS"
					: /Linux/.test(ua)
						? "Linux"
						: "";
	return os ? `${browser} · ${os}` : browser;
}

function cleanLabel(value, maxLength) {
	return String(value ?? "")
		.replace(/[\r\n\t]/g, " ")
		.trim()
		.slice(0, maxLength);
}

// 登录并写入会话 Cookie；返回原始 token 供 App / 桌面端使用
// options.device 可传入设备名（App / 桌面端传设备设置，网页端不传则由 UA 推断）
// options.deviceId 为客户端生成的 UUID 设备标识，由服务端登记并校验是否重复
export async function signIn(c, userId, options = {}) {
	const token = randomToken(32);
	const tokenHash = await sha256Hex(token);
	const now = nowSeconds();
	const request = c.req.raw;
	const client = detectClient(request);
	const userAgent = cleanLabel(request.headers.get("user-agent"), 240);
	const device =
		cleanLabel(options.device, 80) ||
		(client === "app"
			? "手机 App"
			: client === "desktop"
				? "Windows 桌面端"
				: client === "linux"
					? "Linux 客户端"
					: summarizeUserAgent(userAgent) || "浏览器");

	let deviceId = null;
	if (options.deviceId !== undefined && options.deviceId !== null && options.deviceId !== "") {
		deviceId = normalizeDeviceId(options.deviceId);
		if (!deviceId) {
			const error = new Error("deviceId 必须为合法的 UUID");
			error.status = 400;
			throw error;
		}
		await claimDevice(c.env.DB, userId, deviceId, device);
	}

	const forwarded = request.headers.get("x-forwarded-for") ?? "";
	const ip =
		cleanLabel(request.headers.get("cf-connecting-ip") || forwarded.split(",")[0], 64) || null;

	// 顺手清理过期或连续 7 天未上报心跳的会话，避免表无限增长
	await c.env.DB.prepare(
		"DELETE FROM sessions WHERE expires_at <= ? OR COALESCE(last_active_at, created_at) <= ?",
	)
		.bind(now, now - SESSION_MAX_AGE)
		.run();
	await c.env.DB.prepare(
		"INSERT INTO sessions (token_hash, user_id, expires_at, created_at, last_active_at, client, device, device_id, user_agent, ip) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
	)
		.bind(tokenHash, userId, now + SESSION_MAX_AGE, now, now, client, device, deviceId, userAgent, ip)
		.run();
	c.header(
		"set-cookie",
		`${COOKIE_NAME}=${token}; ${cookieOptions(c.req.raw, SESSION_MAX_AGE)}`,
	);
	return token;
}

// 退出登录：删除服务端会话并清空 Cookie（旧 token 立即失效）
export async function signOut(c) {
	const { token } = getSessionToken(c.req.raw);
	if (token) {
		const tokenHash = await sha256Hex(token);
		await c.env.DB.prepare("DELETE FROM sessions WHERE token_hash = ?")
			.bind(tokenHash)
			.run();
	}
	c.header("set-cookie", `${COOKIE_NAME}=; ${cookieOptions(c.req.raw, 0)}`);
}

// 心跳上报成功后顺延浏览器会话 Cookie 的过期时间，避免服务端会话续期了但 Cookie 先过期
export function renewSessionCookie(c) {
	const { token, source } = getSessionToken(c.req.raw);
	if (source !== "cookie" || !token) return;
	c.header("set-cookie", `${COOKIE_NAME}=${token}; ${cookieOptions(c.req.raw, SESSION_MAX_AGE)}`);
}

export function isPublicRoute(method, pathname) {
	return PUBLIC_ROUTES.some(
		(rule) => rule.method === method && rule.pattern.test(pathname),
	);
}

export async function accessPolicy(c, next) {
	const pathname = new URL(c.req.url).pathname;
	// 未初始化时只放行初始化相关接口，其余业务接口统一拒绝
	if (!(await isInitialized(c.env))) {
		if (isInitPhaseRoute(c.req.method, pathname)) return next();
		return c.json(
			{
				error: "系统尚未初始化，请先在网页端完成管理员初始化",
				code: "NOT_INITIALIZED",
				initialized: false,
			},
			403,
		);
	}
	if (isPublicRoute(c.req.method, pathname)) return next();

	const session = await getSession(c);
	if (!session) return fail(c, 401, "请先登录");
	c.set("userId", session.userId);
	c.set("sessionHash", session.tokenHash);
	await next();
}

// 静态资源放行策略：命中白名单的 GET/HEAD 请求直接交给 ASSETS 绑定处理。
export async function assetPolicy(c, next) {
	const method = c.req.method;
	if (method !== "GET" && method !== "HEAD") return next();
	const pathname = new URL(c.req.url).pathname;
	const assetPath = resolveAssetPath(pathname);
	if (!assetPath) return next();

	const initialized = await isInitialized(c.env);
	const isInitPage = assetPath === INIT_PAGE_ASSET;

	// 未初始化：只允许进入 /init 页面，其他页面统一跳转到 /init
	if (!initialized) {
		if (assetPath.endsWith(".html") && !isInitPage) {
			return redirectTo(c, "/init");
		}
		return serveAsset(c, assetPath);
	}

	// 已初始化：/init 页面关闭，已登录回首页，未登录去登录页
	if (isInitPage) {
		const userId = await getSessionUserId(c);
		return redirectTo(c, userId ? "/" : "/login");
	}

	if (assetPath.endsWith(".html")) {
		const userId = await getSessionUserId(c);
		// 已登录用户访问登录/注册页时直接回到首页
		if (AUTH_PAGES.has(assetPath)) {
			if (userId) return redirectTo(c, "/");
			return serveAsset(c, assetPath);
		}
		// 首页与控制台需要登录，未登录时跳转登录页并带上返回路径
		if (PROTECTED_PAGES.has(assetPath) && !userId) {
			return redirectTo(c, `/login?next=${encodeURIComponent(pathname)}`);
		}
	}

	return serveAsset(c, assetPath);
}

function redirectTo(c, pathname) {
	return Response.redirect(new URL(pathname, c.req.url).toString(), 302);
}

// 把请求重写到实际静态资源路径后交给 ASSETS 绑定。
function serveAsset(c, assetPath) {
	const url = new URL(c.req.url);
	url.pathname = assetPath;
	url.search = "";
	const assetRequest = new Request(url.toString(), {
		method: c.req.method,
		headers: c.req.raw.headers,
	});
	// 下载页按访问地区替换下载源：中国大陆走 Gitee，其他地区走 GitHub；无法判断时回退 Gitee
	if (assetPath === DOWNLOAD_PAGE_ASSET) {
		return c.env.ASSETS.fetch(assetRequest).then(async (assetResponse) => {
			const html = await assetResponse.text();
			const country = c.req.raw.cf?.country;
			const base = country && country !== "CN" ? DOWNLOAD_BASE_GITHUB : DOWNLOAD_BASE_GITEE;
			const body = html.split(DOWNLOAD_BASE_PLACEHOLDER).join(base);
			return new Response(c.req.method === "HEAD" ? null : body, {
				status: assetResponse.status,
				headers: {
					"content-type": "text/html; charset=utf-8",
					"cache-control": "no-store",
				},
			});
		});
	}
	return c.env.ASSETS.fetch(assetRequest);
}
