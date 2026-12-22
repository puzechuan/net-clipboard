// 配置服务：把服务端可调参数（如单条剪贴板长度上限）暴露给前端展示

const DEFAULT_MAX_CONTENT_LENGTH = 100_000;

export function maxContentLength(env) {
	const configured = Number(env.MAX_CONTENT_LENGTH);
	return Number.isSafeInteger(configured) && configured > 0
		? configured
		: DEFAULT_MAX_CONTENT_LENGTH;
}

export function registerConfigService(api) {
	api.get("/config", (c) => {
		return c.json({
			max_content_length: maxContentLength(c.env),
		});
	});
}
