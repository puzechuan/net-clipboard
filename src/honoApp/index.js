// 后端统一入口：集中挂载服务路由、访问策略和错误处理。

import { Hono } from "hono";
import { fail } from "./http.js";
import { accessPolicy, assetPolicy } from "./security.js";
import { registerUserService } from "../service/user-service.js";
import { registerClipboardService } from "../service/clipboard-service.js";
import { registerConfigService } from "../service/config-service.js";
import { registerInitService } from "../service/init-service.js";
import { registerConsoleService } from "../service/console-service.js";
import { isInitialized } from "../service/init-state.js";

const api = new Hono();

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
