// 登录状态心跳：已登录页面每小时向服务端上报一次在线状态。
// 服务端据此刷新「最近登录时间」并把会话有效期顺延 7 天；
// 连续 7 天没有上报过的设备会话会失效，需要重新登录。
import { heartbeat } from "../api/user-api.js";
import { expireSession } from "./auth-common.js";

const HEARTBEAT_INTERVAL_MS = 60 * 60 * 1000;

let started = false;
let lastReportAt = 0;
let timer = null;
let onReported = null;

async function report() {
	lastReportAt = Date.now();
	try {
		await heartbeat();
		// 上报成功后通知页面刷新设备/会话列表，让「最近登录」时间立即更新
		if (typeof onReported === "function") onReported();
	} catch (error) {
		if (error && error.status === 401) expireSession();
	}
}

export function startHeartbeat(callback) {
	if (started) return;
	started = true;
	onReported = typeof callback === "function" ? callback : null;
	report();
	timer = setInterval(report, HEARTBEAT_INTERVAL_MS);
	// 后台标签页的定时器可能被浏览器节流，回到前台时补报
	document.addEventListener("visibilitychange", () => {
		if (document.visibilityState === "visible" && Date.now() - lastReportAt >= HEARTBEAT_INTERVAL_MS) {
			report();
		}
	});
}
