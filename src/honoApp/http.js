// honoApp 内部共用的 HTTP 与数据格式化工具

export function nowSeconds() {
	return Math.floor(Date.now() / 1000);
}

export function fail(c, status, message) {
	return c.json({ error: message }, status);
}

export async function readJson(c) {
	try {
		return await c.req.json();
	} catch {
		return null;
	}
}

// 服务层抛出的带 status 的业务错误直接映射为响应，其余按 500 处理
export function failFromError(c, error) {
	const status = Number(error?.status);
	if (Number.isInteger(status) && status >= 400 && status <= 599) {
		const payload = { error: error.message || "请求失败" };
		if (error.code) payload.code = error.code;
		return c.json(payload, status);
	}
	console.error(error);
	return fail(c, 500, "服务器内部错误");
}

export function publicUser(row) {
	return {
		id: row.id,
		username: row.username,
		email: row.email ?? null,
		created_at: row.created_at,
		is_admin: Boolean(row.is_admin),
	};
}

export function publicClip(row) {
	return {
		id: row.id,
		content: row.content,
		content_type: row.content_type ?? "text/plain",
		source: row.source ?? "phone",
		device: row.device ?? null,
		device_id: row.device_id ?? null,
		client_id: row.client_id ?? null,
		created_at: row.created_at,
	};
}

// 解析正整数查询参数：空值返回 null，非法值返回 undefined
export function parsePositiveInt(value) {
	if (value === null || value === undefined || value === "") return null;
	const number = Number(value);
	return Number.isSafeInteger(number) && number > 0 ? number : undefined;
}
