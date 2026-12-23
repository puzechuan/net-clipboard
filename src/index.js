// Worker 入口：具体的路由、访问策略和业务实现分别位于 honoApp/ 与 service/。
import app from "./honoApp/index.js";
import { cleanupExpiredData } from "./service/cleanup-service.js";

async function runScheduledCleanup(env, now) {
	try {
		const result = await cleanupExpiredData(env, now);
		console.log("scheduled cleanup done", result);
	} catch (error) {
		console.error("scheduled cleanup failed", error);
		throw error;
	}
}

export default {
	fetch(request, env, ctx) {
		return app.fetch(request, env, ctx);
	},
	// 定时任务入口（Cron Trigger 见 wrangler.jsonc triggers.crons）
	scheduled(controller, env, ctx) {
		const now =
			typeof controller?.scheduledTime === "number" ? controller.scheduledTime : Date.now();
		ctx.waitUntil(runScheduledCleanup(env, now));
	},
};
