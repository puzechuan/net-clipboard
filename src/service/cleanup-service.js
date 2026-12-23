// 定时清理：由 Cron Trigger 每周触发一次（配置见 wrangler.jsonc 的 triggers.crons）。
// - 剪贴板历史：只保留最近 7 天
// - 登录会话：删除已过期
// - 邮箱验证码：删除已过期

export const RETENTION_DAYS = 7;
const DAY_MS = 24 * 60 * 60 * 1000;

// now 为触发时刻的毫秒时间戳；测试或定时入口可显式传入
export async function cleanupExpiredData(env, now = Date.now()) {
	const nowSec = Math.floor(now / 1000);
	const cutoffIso = new Date(now - RETENTION_DAYS * DAY_MS).toISOString();

	const clipboard = await env.DB.prepare("DELETE FROM clipboard WHERE created_at < ?")
		.bind(cutoffIso)
		.run();
	const sessions = await env.DB.prepare("DELETE FROM sessions WHERE expires_at <= ?")
		.bind(nowSec)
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
