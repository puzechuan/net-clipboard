// 后端统一入口：集中挂载服务路由、访问策略和错误处理。

import { Hono } from "hono";
import { cors } from "hono/cors";
import { fail } from "./http.js";
import { accessPolicy, assetPolicy } from "./security.js";
import { registerUserService } from "../service/user-service.js";
import { registerClipboardService } from "../service/clipboard-service.js";
import { registerDeviceService } from "../service/device-service.js";
import { registerConfigService } from "../service/config-service.js";
import { registerInitService } from "../service/init-service.js";
import { registerConsoleService } from "../service/console-service.js";
import { isInitialized } from "../service/init-state.js";

const api = new Hono();

// 允许跨域调用 API：H5 预览与混合 App 在浏览器环境访问线上接口时需要 CORS。
// 鉴权走 Bearer token（Cookie 仅同源网页使用，* 来源不带凭证），因此放开来源是安全的。
api.use(
	"*",
	cors({
		origin: "*",
		allowMethods: ["GET", "POST", "PUT", "PATCH", "DELETE", "OPTIONS"],
		allowHeaders: ["Content-Type", "Authorization", "X-Client"],
		maxAge: 86400,
	}),
);

// 所有 /api/* 请求先经过统一访问策略（白名单除外）
api.use("*", accessPolicy);

api.get("/health", async (c) =>
	c.json({
		ok: true,
		service: "net-clipboard",
		initialized: await isInitialized(c.env),
		time: new Date().toISOString(),
	}),
);
registerInitService(api);
registerUserService(api);
registerConsoleService(api);
registerDeviceService(api);
registerClipboardService(api);
registerConfigService(api);

api.notFound((c) => fail(c, 404, "接口不存在"));

const app = new Hono();

// 静态资源先经过白名单策略，命中后由 ASSETS 绑定直接返回
app.use("*", assetPolicy);
app.route("/api", api);

app.onError((error, c) => {
	console.error(error);
	return fail(c, 500, "服务器内部错误");
});

app.notFound((c) => c.text("Not Found", 404));

export default app;
