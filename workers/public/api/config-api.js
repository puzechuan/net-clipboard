import { request } from "./request.js";

// 公开配置：客户端可展示的参数，读取失败时由调用方做默认值兜底
export function getConfig() {
	return request("/api/config");
}
