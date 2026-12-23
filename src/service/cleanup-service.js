// 定时清理：由 Cron Trigger 每周触发一次（配置见 wrangler.jsonc 的 triggers.crons）。
// - 剪贴板历史：只保留最近 7 天
// - 登录会话：删除已过期或连续 7 天未上报心跳的会话
// - 邮箱验证码：删除已过期

export const RETENTION_DAYS = 7;
const DAY_MS = 24 * 60 * 60 * 1000;
// 会话连续未上报心跳的最长天数（与 security.js 的 SESSION_MAX_AGE 一致）
const SESSION_IDLE_SECONDS = RETENTION_DAYS * 24 * 60 * 60;

// now 为触发时刻的毫秒时间戳；测试或定时入口可显式传入
export async function cleanupExpiredData(env, now = Date.now()) {
	const nowSec = Math.floor(now / 1000);
	const cutoffIso = new Date(now - RETENTION_DAYS * DAY_MS).toISOString();

	const clipboard = await env.DB.prepare("DELETE FROM clipboard WHERE created_at < ?")
		.bind(cutoffIso)
		.run();
	const sessions = await env.DB.prepare(
		"DELETE FROM sessions WHERE expires_at <= ? OR COALESCE(last_active_at, created_at) <= ?",
	)
		.bind(nowSec, nowSec - SESSION_IDLE_SECONDS)
		.run();
	const emailCodes = await env.DB.prepare("DELETE FROM email_codes WHERE expires_at <= ?")
		.bind(nowSec)
		.run();

	return {
		cutoff: cutoffIso,
		clipboard: Number(clipboard.meta?.changes ?? 0),
		sessions: Number(sessions.meta?.changes ?? 0),
		emailCodes: Number(emailCodes.meta?.changes ?? 0),
	};
}
