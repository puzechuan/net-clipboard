// 手机端 API 封装：用户登录 + 剪贴板数据同步（uni-app x 蒸汽模式，使用 JS）
// 登录后后端返回会话 token，本机保存后通过 Authorization: Bearer 发送。
// 所有请求带 X-Client: app，后端据此在登录响应里返回 token（网页端只走 Cookie）。

// Android 原生采集插件（仅 App-Android 编译；H5/iOS 下函数返回安全默认值）
// #ifdef APP-ANDROID
import * as ClipboardCapture from "@/uni_modules/uts-clipboard-capture";
// #endif

export function configureCapture(enabled) {
	// #ifdef APP-ANDROID
	try { ClipboardCapture.configure(!!enabled); } catch (e) {}
	// #endif
}

export function isAccessibilityEnabled() {
	// #ifdef APP-ANDROID
	try { return !!ClipboardCapture.isAccessibilityEnabled(); } catch (e) { return false; }
	// #endif
	// #ifndef APP-ANDROID
	return false;
	// #endif
}

export function openAccessibilitySettings() {
	// #ifdef APP-ANDROID
	try { ClipboardCapture.openAccessibilitySettings(); } catch (e) {}
	// #endif
}

// 把服务地址、会话 token、设备名与长度上限同步给原生侧，供无障碍服务在后台直接上传
export function setSyncConfig(server, token, device, maxLength) {
	// #ifdef APP-ANDROID
	try {
		ClipboardCapture.setSyncConfig(
			String(server || ""),
			String(token || ""),
			String(device || ""),
			String(maxLength || "")
		);
	} catch (e) {}
	// #endif
}

export function markLocalWrite(text) {
	// #ifdef APP-ANDROID
	try { ClipboardCapture.markLocalWrite(text || ""); } catch (e) {}
	// #endif
}

// 跨设备自动写入开关：开启后常驻服务把其他设备的新记录写进本机剪贴板
export function setRemoteWrite(enabled) {
	// #ifdef APP-ANDROID
	try { ClipboardCapture.setRemoteWrite(!!enabled); } catch (e) {}
	// #endif
}

// 回到前台时立即写入暂存的远程剪贴板内容（后台被系统拦截时用）
export function flushRemoteWrite() {
	// #ifdef APP-ANDROID
	try { return !!ClipboardCapture.flushRemoteWrite(); } catch (e) { return false; }
	// #endif
	// #ifndef APP-ANDROID
	return false;
	// #endif
}

// ===== 后台保活：常驻前台通知与电池优化白名单（仅 Android） =====

export function startKeepAlive() {
	// #ifdef APP-ANDROID
	try { ClipboardCapture.startKeepAlive(); } catch (e) {}
	// #endif
}

export function stopKeepAlive() {
	// #ifdef APP-ANDROID
	try { ClipboardCapture.stopKeepAlive(); } catch (e) {}
	// #endif
}

export function isKeepAliveRunning() {
	// #ifdef APP-ANDROID
	try { return !!ClipboardCapture.isKeepAliveRunning(); } catch (e) { return false; }
	// #endif
	// #ifndef APP-ANDROID
	return false;
	// #endif
}

export function isIgnoringBatteryOptimizations() {
	// #ifdef APP-ANDROID
	try { return !!ClipboardCapture.isIgnoringBatteryOptimizations(); } catch (e) { return false; }
	// #endif
	// #ifndef APP-ANDROID
	return true;
	// #endif
}

export function requestIgnoreBatteryOptimization() {
	// #ifdef APP-ANDROID
	try { ClipboardCapture.requestIgnoreBatteryOptimization(); } catch (e) {}
	// #endif
}

export function requestNotificationPermission() {
	// #ifdef APP-ANDROID
	try { ClipboardCapture.requestNotificationPermission(); } catch (e) {}
	// #endif
}

// 控制中心（快捷设置）同步按钮：仅登录后可添加；Android 13+ 弹系统确认框，结果由原生 Toast 提示
export function requestAddSyncTile() {
	// #ifdef APP-ANDROID
	try { return !!ClipboardCapture.requestAddSyncTile(); } catch (e) { return false; }
	// #endif
	// #ifndef APP-ANDROID
	return false;
	// #endif
}

// 取走原生侧待上传队列（选中文本菜单 / 无障碍服务捕获的内容）
export function drainPending() {
	// #ifdef APP-ANDROID
	try { return ClipboardCapture.drainPending() || []; } catch (e) { return []; }
	// #endif
	// #ifndef APP-ANDROID
	return [];
	// #endif
}

// 上传失败时把文本退回原生队列，下次回到前台重试
export function requeuePending(text) {
	// #ifdef APP-ANDROID
	try { ClipboardCapture.requeuePending(text || ""); } catch (e) {}
	// #endif
}

const SETTINGS_KEY = "net_clipboard_settings";

// 读取手机厂商定义的设备名称（品牌 + 型号，如 "Xiaomi 23127PN0CC" / "Pixel 9"）
// 获取失败时回退为通用名称
export function getDeviceName() {
	try {
		const info = uni.getDeviceInfo();
		const brand = String(info.deviceBrand || info.brand || "").trim();
		const model = String(info.deviceModel || info.model || "").trim();
		if (brand && model) {
			// 型号本身已含品牌前缀时不重复拼接
			if (model.toLowerCase().indexOf(brand.toLowerCase()) === 0) return model;
			return brand + " " + model;
		}
		if (model) return model;
		if (brand) return brand;
	} catch (e) {
		console.warn("获取设备信息失败", e);
	}
	return "Android 设备";
}

function defaultSettings() {
	return { server: "", device: getDeviceName(), token: "", username: "", autoCapture: true, backgroundCapture: false, backgroundCaptureExplicitOff: false, keepAlive: true, remoteWrite: true };
}

export function getSettings() {
	try {
		const raw = uni.getStorageSync(SETTINGS_KEY);
		if (raw) {
			const parsed = JSON.parse(raw);
			return {
				server: String(parsed.server || "").replace(/\/+$/, ""),
				device: String(parsed.device || "") || getDeviceName(),
				token: String(parsed.token || ""),
				username: String(parsed.username || ""),
				autoCapture: parsed.autoCapture !== false,
				backgroundCapture: parsed.backgroundCapture === true,
				backgroundCaptureExplicitOff: parsed.backgroundCaptureExplicitOff === true,
				keepAlive: parsed.keepAlive !== false,
				remoteWrite: parsed.remoteWrite !== false,
			};
		}
	} catch (e) {
		console.warn("读取设置失败", e);
	}
	return defaultSettings();
}

export function updateSettings(patch) {
	const next = { ...getSettings(), ...patch };
	next.server = String(next.server || "").trim().replace(/\/+$/, "");
	uni.setStorageSync(SETTINGS_KEY, JSON.stringify(next));
	return next;
}

export function clearSession() {
	return updateSettings({ token: "", username: "" });
}

export function isLoggedIn() {
	const s = getSettings();
	return s.server.length > 0 && s.token.length > 0;
}

// uni-app x 的 uni.request 在 App 端可能把 data 作为字符串返回，需兼容解析
function parseBody(data) {
	if (data == null) return null;
	if (typeof data === "object") return data;
	try {
		return JSON.parse(data);
	} catch (e) {
		return null;
	}
}

// 会话被其他端移除或过期：统一提示并跳回登录页（防重复触发）
let sessionExpiredHandled = false;
function notifySessionExpired() {
	if (sessionExpiredHandled) return;
	sessionExpiredHandled = true;
	uni.showToast({ title: "登录已过期，请重新登录", icon: "none", duration: 2000 });
	setTimeout(() => {
		sessionExpiredHandled = false;
		uni.reLaunch({ url: "/pages/login/login" });
	}, 1800);
}

function request(path, options) {
	const opts = options || {};
	return new Promise((resolve) => {
		const settings = getSettings();
		if (!settings.server) {
			resolve({ ok: false, error: "请先填写服务器地址", status: 0, unauthorized: false });
			return;
		}
		const header = {
			"Content-Type": "application/json",
			"X-Client": "app",
		};
		if (settings.token) header.Authorization = "Bearer " + settings.token;

		uni.request({
			url: settings.server + path,
			method: opts.method || "GET",
			data: opts.data,
			header: header,
			timeout: 15000,
			success: (res) => {
				const body = parseBody(res.data);
				if (res.statusCode >= 200 && res.statusCode < 300) {
					resolve({ ok: true, data: body });
					return;
				}
				const message = body && typeof body.error === "string"
					? body.error
					: "请求失败 (" + res.statusCode + ")";
				const unauthorized = res.statusCode === 401;
				if (unauthorized && settings.token) {
					clearSession();
					// 主动退出登录不提示过期；其余 401 视为会话被移除/过期
					if (path !== "/api/logout") notifySessionExpired();
				}
				resolve({ ok: false, error: message, status: res.statusCode, unauthorized: unauthorized, data: body });
			},
			fail: (err) => {
				resolve({ ok: false, error: (err && err.errMsg) || "网络请求失败", status: 0, unauthorized: false });
			},
		});
	});
}

export function login(username, password) {
	const settings = getSettings();
	return request("/api/login", {
		method: "POST",
		data: { username: username, password: password, device: settings.device || getDeviceName() },
	});
}

export function register(username, email, code, password) {
	const settings = getSettings();
	return request("/api/register", {
		method: "POST",
		data: {
			username: username,
			email: email,
			code: code,
			password: password,
			device: settings.device || getDeviceName(),
		},
	});
}

export function sendEmailCode(email) {
	return request("/api/email-code", {
		method: "POST",
		data: { email: email, purpose: "register" },
	});
}

export function logout() {
	return request("/api/logout", { method: "POST" });
}

// 登录状态心跳：每小时上报一次，服务端刷新最近登录时间并顺延会话有效期
export function heartbeat() {
	return request("/api/heartbeat", { method: "POST" });
}

export function getMe() {
	return request("/api/me");
}

// 向当前账号绑定邮箱发送修改密码验证码
export function sendChangePasswordCode() {
	return request("/api/me/password/code", { method: "POST" });
}

// 修改密码：邮箱验证码 + 新密码（当前设备保持登录）
export function changePassword(code, newPassword) {
	return request("/api/me/password", { method: "POST", data: { code: code, newPassword: newPassword } });
}

// 换绑邮箱第一步：验证登录密码后向新邮箱发送验证码
export function sendChangeEmailCode(password, email) {
	return request("/api/me/email/code", { method: "POST", data: { password: password, email: email } });
}

// 换绑邮箱第二步：登录密码 + 新邮箱 + 验证码（当前设备保持登录）
export function changeEmail(password, email, code) {
	return request("/api/me/email", { method: "POST", data: { password: password, email: email, code: code } });
}

// 找回密码：向注册邮箱发送验证码（公开接口）
export function sendResetCode(email) {
	return request("/api/email-code", { method: "POST", data: { email: email, purpose: "reset" } });
}

// 找回密码：邮箱 + 验证码 + 新密码（成功后该账号全部会话失效）
export function resetPassword(email, code, newPassword) {
	return request("/api/reset-password", {
		method: "POST",
		data: { email: email, code: code, newPassword: newPassword },
	});
}

// 当前账号的已登录设备（分页）；current 标记当前设备
export function getSessions(page, pageSize) {
	const p = page || 1;
	const size = pageSize || 50;
	return request("/api/console/sessions?page=" + p + "&page_size=" + size);
}

// 移除某个已登录设备（id 为会话标识前 16 位）
export function deleteSession(id) {
	return request("/api/console/sessions/" + id, { method: "DELETE" });
}

// 移除当前账号除本机外的全部已登录设备
export function deleteOtherSessions() {
	return request("/api/console/sessions", { method: "DELETE" });
}

export function getConfig() {
	return request("/api/config");
}

// 测试服务器连通性（公开接口，不需要登录）
// 返回 { ok: true } 表示服务器可用且已完成初始化；
// 返回 { ok: false, notInitialized: true } 表示服务器未初始化（需要在网页端 /init 完成初始化）
export function checkServer(server) {
	const base = String(server || "").trim().replace(/\/+$/, "");
	return new Promise((resolve) => {
		if (!base) {
			resolve({ ok: false, error: "请填写服务器地址" });
			return;
		}
		uni.request({
			url: base + "/api/health",
			method: "GET",
			timeout: 10000,
			success: (res) => {
				const body = parseBody(res.data);
				if (res.statusCode >= 200 && res.statusCode < 300 && body && body.ok) {
					if (body.initialized === false) {
						resolve({ ok: false, notInitialized: true, error: "服务器尚未初始化" });
					} else {
						resolve({ ok: true });
					}
				} else {
					resolve({ ok: false, error: "服务器响应异常 (" + res.statusCode + ")" });
				}
			},
			fail: (err) => {
				resolve({ ok: false, error: (err && err.errMsg) || "连接失败" });
			},
		});
	});
}

// 按当前保存的服务器地址探测连通性（未设置地址直接视为断开）
export function probeServer() {
	const settings = getSettings();
	if (!settings.server) {
		return Promise.resolve({ ok: false, error: "未设置服务器地址" });
	}
	return checkServer(settings.server);
}

// 推送剪贴板内容；clientId 用于 5 分钟内幂等去重
export function pushClipboard(content, contentType, clientId) {
	const settings = getSettings();
	return request("/api/clipboard", {
		method: "POST",
		data: {
			content: content,
			contentType: contentType || "text/plain",
			source: "phone",
			device: settings.device || getDeviceName(),
			clientId: clientId || undefined,
		},
	});
}

export function getLatest(after) {
	const query = after ? "?after=" + after : "";
	return request("/api/clipboard" + query);
}

export function getHistory(limit, before, device) {
	const size = limit || 20;
	let query = "?limit=" + size + (before ? "&before=" + before : "");
	if (device) query += "&device=" + encodeURIComponent(device);
	return request("/api/clipboard/history" + query);
}

// 当前账号的已登录设备（按设备名聚合，current 标记当前设备）
export function getDevices() {
	return request("/api/clipboard/devices");
}

export function deleteItem(id) {
	return request("/api/clipboard?id=" + id, { method: "DELETE" });
}

// 传 device 时只清空该设备的记录；不传则清空当前账号全部记录
export function clearAll(device) {
	const query = device ? "?device=" + encodeURIComponent(device) : "";
	return request("/api/clipboard" + query, { method: "DELETE" });
}

export function readLocalClipboard() {
	return new Promise((resolve) => {
		uni.getClipboardData({
			success: (res) => resolve(res.data || ""),
			fail: () => resolve(""),
		});
	});
}

export function writeLocalClipboard(content) {
	return new Promise((resolve) => {
		uni.setClipboardData({
			data: content,
			showToast: false,
			success: () => resolve(true),
			fail: () => resolve(false),
		});
	});
}
