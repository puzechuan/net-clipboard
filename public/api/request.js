// 统一的 API 访问工具：所有前端 API 模块都通过这里发请求。
// 负责：拼接请求、统一 JSON 解析、统一错误对象。

export class ApiError extends Error {
	constructor(message, status, data = null) {
		super(message);
		this.name = "ApiError";
		this.status = status;
		this.data = data;
	}
}

function toApiError(response, data) {
	return new ApiError(
		data?.error || `请求失败 (${response.status})`,
		response.status,
		data,
	);
}

async function readJson(response) {
	if (response.status === 204) return null;
	return response.json().catch(() => ({}));
}

/**
 * 发送 JSON / 普通请求。
 * body 为普通对象时自动 JSON.stringify 并设置 content-type。
 */
export async function request(path, options = {}) {
	const { body, headers, ...rest } = options;
	const finalHeaders = { ...(headers ?? {}) };
	let payload = body;

	if (body !== undefined && body !== null && isPlainBody(body)) {
		if (!Object.keys(finalHeaders).some((key) => key.toLowerCase() === "content-type")) {
			finalHeaders["content-type"] = "application/json";
		}
		payload = JSON.stringify(body);
	}

	const response = await fetch(path, {
		credentials: "same-origin",
		...rest,
		headers: finalHeaders,
		body: payload,
	});
	const data = await readJson(response);
	if (!response.ok) throw toApiError(response, data);
	return data;
}

function isPlainBody(value) {
	return (
		typeof value === "object" &&
		!(value instanceof FormData) &&
		!(value instanceof Blob) &&
		!(value instanceof ArrayBuffer) &&
		!(value instanceof URLSearchParams)
	);
}
