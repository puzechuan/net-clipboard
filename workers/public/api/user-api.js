import { request } from "./request.js";
import { getDeviceId, isDeviceConflict, regenerateDeviceId } from "./device-id.js";

// 用户服务：系统初始化、邮箱验证码、注册、登录、会话查询、退出、改密

export function getInitStatus() {
	return request("/api/init/status");
}

// 请求携带本机设备 ID；若该 ID 已被其他账号占用（409），重新生成后重试一次
async function withDeviceId(buildRequest) {
	try {
		return await buildRequest(getDeviceId());
	} catch (error) {
		if (!isDeviceConflict(error)) throw error;
		return buildRequest(regenerateDeviceId());
	}
}

export function initAdmin({ username, password, initKey }) {
	return withDeviceId((deviceId) =>
		request("/api/init", {
			method: "POST",
			body: { username, password, initKey, deviceId },
		}),
	);
}

export function sendEmailCode({ email, purpose = "register" }) {
	return request("/api/email-code", {
		method: "POST",
		body: { email, purpose },
	});
}

export function register({ username, email, code, password }) {
	return withDeviceId((deviceId) =>
		request("/api/register", {
			method: "POST",
			body: { username, email, code, password, deviceId },
		}),
	);
}

export function login({ username, password }) {
	return withDeviceId((deviceId) =>
		request("/api/login", {
			method: "POST",
			body: { username, password, deviceId },
		}),
	);
}

// 启动/进入页面后向服务端认证本机设备 ID，并绑定当前会话
export function registerDevice() {
	return withDeviceId((deviceId) =>
		request("/api/device/register", {
			method: "POST",
			body: { deviceId },
		}),
	);
}

export function getMe() {
	return request("/api/me");
}

export function logout() {
	return request("/api/logout", { method: "POST" });
}

// 登录状态心跳：每小时上报一次，服务端刷新最近登录时间并顺延会话有效期
export function heartbeat() {
	return request("/api/heartbeat", { method: "POST" });
}

export function changePassword({ code, newPassword }) {
	return request("/api/me/password", {
		method: "POST",
		body: { code, newPassword },
	});
}

// 向当前账号绑定邮箱发送修改密码验证码
export function sendChangePasswordCode() {
	return request("/api/me/password/code", { method: "POST" });
}

// 找回密码：邮箱 + 验证码重置（会撤销该账号全部登录会话）
export function resetPassword({ email, code, newPassword }) {
	return request("/api/reset-password", {
		method: "POST",
		body: { email, code, newPassword },
	});
}
