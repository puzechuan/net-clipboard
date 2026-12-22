// 发信服务：通过 email-sender 的 HTTP 接口投递邮件。
// 凭证放在 Worker Secrets / 本地 .dev.vars（不进仓库）：
//   MAIL_KEY / MAIL_USERNAME / MAIL_PASSWORD / MAIL_HOST / MAIL_PORT / MAIL_SSL / MAIL_NICKNAME

const DEFAULT_ENDPOINT = "https://esend.zetai.site/email/send";

export class MailError extends Error {
	constructor(message, status = 502) {
		super(message);
		this.name = "MailError";
		this.status = status;
	}
}

function readMailCredentials(env) {
	const credentials = {
		key: env.MAIL_KEY,
		username: env.MAIL_USERNAME,
		password: env.MAIL_PASSWORD,
		host: env.MAIL_HOST,
		port: String(env.MAIL_PORT ?? "465"),
		ssl: String(env.MAIL_SSL ?? "true") !== "false",
		nickname: env.MAIL_NICKNAME || undefined,
	};
	if (!credentials.key || !credentials.username || !credentials.password || !credentials.host) {
		throw new MailError("邮件服务未配置，请联系管理员", 503);
	}
	return credentials;
}

export async function sendMail(env, { to, subject, html }) {
	const credentials = readMailCredentials(env);
	const endpoint = env.MAIL_API_URL || DEFAULT_ENDPOINT;

	const payload = {
		key: credentials.key,
		username: credentials.username,
		password: credentials.password,
		host: credentials.host,
		port: credentials.port,
		ssl: credentials.ssl,
		nickname: credentials.nickname,
		to: Array.isArray(to) ? to : [to],
		subject,
		content: html,
		html: true,
	};

	let response;
	try {
		response = await fetch(endpoint, {
			method: "POST",
			headers: { "content-type": "application/json" },
			body: JSON.stringify(payload),
			signal: AbortSignal.timeout(15000),
		});
	} catch (error) {
		console.error("mail request failed", error);
		throw new MailError("邮件服务连接失败，请稍后重试", 502);
	}

	const data = await response.json().catch(() => ({}));
	if (!response.ok || data.success === false) {
		console.error("mail rejected", response.status, data);
		throw new MailError("邮件发送失败，请稍后重试", 502);
	}
	return data;
}

// 与网页端一致的黑白风格验证码邮件正文；标题/引导/提示按用途传入
export function verificationEmailHtml({ code, ttlMinutes, title = "注册验证码", intro, footer }) {
	const introText = intro || `请在注册页面输入下面的验证码完成注册，验证码 ${ttlMinutes} 分钟内有效。`;
	const footerText = footer || "如果你没有注册过剪贴板同步，请忽略这封邮件。";
	return `<!doctype html>
<html lang="zh-CN">
	<body style="margin:0;padding:32px 16px;background:#f4f4f4;font-family:-apple-system,BlinkMacSystemFont,'Segoe UI','PingFang SC','Microsoft YaHei',sans-serif;color:#0b0b0b;">
		<div style="max-width:480px;margin:0 auto;background:#ffffff;border:1px solid #e3e3e3;border-radius:24px;padding:32px;">
			<div style="font-size:13px;letter-spacing:0.18em;text-transform:uppercase;color:#757575;">剪贴板同步 · Net Clipboard</div>
			<h2 style="margin:14px 0 6px;font-size:22px;font-weight:700;">${title}</h2>
			<p style="margin:0 0 22px;font-size:14px;line-height:1.7;color:#404040;">${introText}</p>
			<div style="background:#111111;color:#ffffff;border-radius:18px;padding:20px;text-align:center;font-size:32px;font-weight:700;letter-spacing:10px;font-variant-numeric:tabular-nums;">${code}</div>
			<p style="margin:22px 0 0;font-size:13px;line-height:1.7;color:#757575;">${footerText}<br />为保障账号安全，请勿把验证码转发给他人。</p>
		</div>
		<p style="max-width:480px;margin:16px auto 0;text-align:center;font-size:12px;color:#9a9a9a;">此邮件由系统自动发送，请勿直接回复。</p>
	</body>
</html>`;
}
