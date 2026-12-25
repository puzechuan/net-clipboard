// 前台自动采集：App 每次切回前台时读取系统剪贴板，内容变化则自动上传。
// 与桌面端一致，用「内容 + 时间戳」打断「写回系统剪贴板又触发采集」的回环。
// 首次进入只建立基线，不把开机时残留的旧剪贴板内容误传上去。
import {
	getSettings,
	isLoggedIn,
	readLocalClipboard,
	pushClipboard,
	configureCapture,
	drainPending,
	markLocalWrite,
	requeuePending,
	getConfig,
	isAccessibilityEnabled,
	openAccessibilitySettings,
	setSyncConfig,
	updateSettings,
	startKeepAlive,
	stopKeepAlive,
	isKeepAliveRunning,
	isIgnoringBatteryOptimizations,
	requestIgnoreBatteryOptimization,
	requestNotificationPermission,
	setRemoteWrite,
	flushRemoteWrite,
	heartbeat,
	registerDevice,
} from "./api.js";

function foregroundCaptureEnabled() {
	return getSettings().autoCapture !== false;
}

const CAPTURE_KEY = "net_clipboard_capture_state";
const SELF_WRITE_WINDOW_MS = 3000;
const DEFAULT_MAX_LENGTH = 100000;

function getState() {
	try {
		const raw = uni.getStorageSync(CAPTURE_KEY);
		if (raw) {
			const parsed = JSON.parse(raw);
			if (parsed && typeof parsed === "object") return parsed;
		}
	} catch (e) {
		// 忽略解析失败，返回空状态
	}
	return {};
}

function setState(patch) {
	const next = { ...getState(), ...patch };
	uni.setStorageSync(CAPTURE_KEY, JSON.stringify(next));
	return next;
}

// 由本 App 写回系统剪贴板时调用：时间窗内相同内容直接吞掉，避免回环上传
export function markSelfWrite(text) {
	if (!text) return;
	setState({ selfWriteText: text, selfWriteAt: Date.now() });
	// 同步给原生层，避免无障碍服务把本 App 写回的内容又入队
	markLocalWrite(text);
}

// 任意上传成功后调用，更新基线，避免同内容重复触发
export function markUploaded(text) {
	if (!text) return;
	setState({ lastUploadedText: text, lastUploadedAt: Date.now(), initialized: true });
}

// 由 App.uvue 的 onAppShow 调用
export async function captureOnForeground() {
	if (!isLoggedIn() || !foregroundCaptureEnabled()) return;
	const text = await readLocalClipboard();
	if (!text) return;

	const state = getState();
	const now = Date.now();

	// 1) 本 App 写回的回环
	if (state.selfWriteText === text && now - (state.selfWriteAt || 0) < SELF_WRITE_WINDOW_MS) {
		setState({ lastUploadedText: text, lastUploadedAt: now, initialized: true });
		return;
	}

	// 2) 首次运行只建立基线，不上传开机残留内容
	if (!state.initialized) {
		setState({ lastUploadedText: text, lastUploadedAt: now, initialized: true });
		return;
	}

	// 3) 内容未变化，跳过
	if (state.lastUploadedText === text) return;

	// 4) 长度上限（与服务端 /api/config 保持一致；配置在设置页刷新时写入）
	const maxLength = Number(state.maxContentLength) > 0 ? Number(state.maxContentLength) : DEFAULT_MAX_LENGTH;
	if (text.length > maxLength) return;

	const clientId = now.toString(36) + Math.random().toString(36).slice(2, 8);
	const res = await pushClipboard(text, "text/plain", clientId);
	if (res.ok) {
		markUploaded(text);
	}
}

// 记录服务端下发的单条长度上限
export function setMaxContentLength(value) {
	const n = Number(value);
	if (n > 0) setState({ maxContentLength: n });
}

// 把 Android 原生组件（选中文本菜单 / 无障碍服务）捕获的内容统一上传。
// 复用登录态与 pushClipboard，上传成功后进入常规去重基线。
export async function flushPendingUploads() {
	if (!isLoggedIn()) return;
	const pending = drainPending();
	if (!Array.isArray(pending) || pending.length === 0) return;
	const maxLength = Number(getState().maxContentLength) > 0
		? Number(getState().maxContentLength)
		: DEFAULT_MAX_LENGTH;
	for (const text of pending) {
		if (!text || text.length > maxLength) continue;
		const now = Date.now();
		const clientId = now.toString(36) + Math.random().toString(36).slice(2, 8);
		const res = await pushClipboard(text, "text/plain", clientId);
		if (res.ok) {
			markUploaded(text);
		} else {
			requeuePending(text); // 网络失败时退回队列，下次再试
		}
	}
}

// ===== 登录状态心跳 =====
// 每个小时向服务端上报一次在线状态，服务端据此刷新最近登录时间并顺延会话有效期；
// 连续 7 天没有上报过的设备会话会失效（原生常驻服务存活时也会独立上报一次/小时）。
const HEARTBEAT_KEY = "net_clipboard_heartbeat_at";
const HEARTBEAT_INTERVAL_MS = 60 * 60 * 1000;
let heartbeatTimer = null;
let heartbeatStarted = false;

function lastHeartbeatAt() {
	try {
		const value = Number(uni.getStorageSync(HEARTBEAT_KEY) || 0);
		return Number.isFinite(value) ? value : 0;
	} catch (e) {
		return 0;
	}
}

async function reportHeartbeat() {
	if (!isLoggedIn()) return;
	const res = await heartbeat();
	if (res && res.ok) {
		try {
			uni.setStorageSync(HEARTBEAT_KEY, Date.now());
		} catch (e) {}
	} else if (res && res.unauthorized) {
		try {
			uni.removeStorageSync(HEARTBEAT_KEY);
		} catch (e) {}
	}
}

// 应用启动/回到前台（syncNativeConfig 内调用）及登录后触发：
// 距上次成功上报已满 1 小时才补报；进程存活期间由定时器每小时上报。
let deviceBoundToken = "";

// 启动/切换账号后向服务端认证本机设备 ID，确保当前会话绑定到该设备；
// 若设备 ID 冲突已重新生成，则把新设备 ID 同步给原生侧
export function ensureDeviceBinding() {
	if (!isLoggedIn()) return;
	const settings = getSettings();
	const key = settings.server + "|" + settings.token + "|" + settings.deviceId + "|" + settings.device;
	if (deviceBoundToken === key) return;
	deviceBoundToken = key;
	registerDevice().then((res) => {
		if (!res || !res.ok) {
			// 失败时允许下次重试，避免永久卡在失败态
			if (deviceBoundToken === key) deviceBoundToken = "";
			return;
		}
		const latest = getSettings();
		if (latest.deviceId !== settings.deviceId) {
			const fallbackMax = Number(getState().maxContentLength) > 0
				? Number(getState().maxContentLength)
				: DEFAULT_MAX_LENGTH;
			setSyncConfig(latest.server, latest.token, latest.device, String(fallbackMax), latest.deviceId);
		}
	}).catch(() => {
		if (deviceBoundToken === key) deviceBoundToken = "";
	});
}

export function ensureHeartbeat() {
	if (!isLoggedIn()) return;
	if (!heartbeatStarted) {
		heartbeatStarted = true;
		heartbeatTimer = setInterval(() => {
			if (isLoggedIn()) reportHeartbeat();
		}, HEARTBEAT_INTERVAL_MS);
	}
	if (Date.now() - lastHeartbeatAt() >= HEARTBEAT_INTERVAL_MS) {
		reportHeartbeat();
	}
}

// 把设置里的后台采集开关同步给原生插件，并刷新服务端长度上限；
// 同时把登录凭据同步给原生，让无障碍服务捕获后可在后台直接上传（Android 10+ 无法后台读剪贴板）。
export function syncNativeConfig() {
	const settings = getSettings();
	configureCapture(settings.backgroundCapture === true);
	const fallbackMax = Number(getState().maxContentLength) > 0
		? Number(getState().maxContentLength)
		: DEFAULT_MAX_LENGTH;
	setSyncConfig(settings.server, settings.token, settings.device, String(fallbackMax), settings.deviceId);
	// 跨设备自动写入：把开关同步给常驻服务（开启时由常驻服务拉取其他设备的新记录并写剪贴板）
	setRemoteWrite(settings.remoteWrite !== false);
	// 向服务端认证本机设备 ID 并绑定当前会话
	ensureDeviceBinding();
	// 原生常驻服务/前台时每小时上报登录状态（节流：距上次成功上报不足 1 小时不发请求）
	ensureHeartbeat();
	// 若之前因系统限制（后台禁止写剪贴板）暂存了远程内容，回到前台立即补写
	flushRemoteWrite();
	// 常驻前台通知：登录后且未手动关闭保活，并满足以下任一条件时运行：
	// 1) 已开启无障碍后台监听且系统已授权；2) 开启了跨设备自动写入（不依赖无障碍，仅需前台服务存活）。
	// 只提升进程存活率，不能绕过 Android 10+ 后台读剪贴板的限制。
	// #ifdef APP-ANDROID
	const keepAliveWanted = isLoggedIn() && settings.keepAlive !== false && (
		(settings.backgroundCapture === true && isAccessibilityEnabled())
		|| settings.remoteWrite !== false
	);
	if (keepAliveWanted) {
		// 每次都调用：服务已运行时等价于刷新通知（例如刚授予 Android 13+ 通知权限后重新展示）
		startKeepAlive();
	} else if (isKeepAliveRunning()) {
		stopKeepAlive();
	}
	// #endif
	getConfig().then((res) => {
		if (res.ok && res.data) {
			const limit = Number(res.data.max_content_length);
			setMaxContentLength(res.data.max_content_length);
			const latest = getSettings();
			setSyncConfig(
				latest.server,
				latest.token,
				latest.device,
				String(limit > 0 ? limit : fallbackMax),
				latest.deviceId
			);
		}
	}).catch(() => {});
}

// ===== Android 无障碍权限引导 =====
// 无障碍服务无法用系统运行时弹窗直接授予，只能弹窗说明后跳转系统设置由用户手动开启。
const ACCESSIBILITY_PROMPT_KEY = "net_clipboard_accessibility_prompt_at";
const ACCESSIBILITY_PROMPT_INTERVAL_MS = 12 * 60 * 60 * 1000;

// 仅 Android 需要无障碍授权；其他平台返回 false
export function androidAccessibilitySupported() {
	// #ifdef APP-ANDROID
	return true;
	// #endif
	// #ifndef APP-ANDROID
	return false;
	// #endif
}

// 用户确认开启后的统一动作：先打开后台采集开关（授权返回后即可直接工作），再跳系统无障碍设置
export function requestAccessibilityPermission() {
	updateSettings({ backgroundCapture: true, backgroundCaptureExplicitOff: false });
	syncNativeConfig();
	openAccessibilitySettings();
	// 后台监听开启后会有常驻通知，顺手请求 Android 13+ 通知权限
	requestNotificationPermission();
}

// 弹出无障碍权限请求（用户主动点击入口时调用，不节流）
export function showAccessibilityRequest() {
	if (!androidAccessibilitySupported()) return;
	if (isAccessibilityEnabled()) {
		uni.showToast({ title: "无障碍服务已开启", icon: "none" });
		return;
	}
	uni.showModal({
		title: "请求无障碍权限",
		content: "开启后，在其他应用复制的文字会自动同步到剪贴板。接下来会打开系统设置，请在「已下载的服务 / 已安装的服务」中开启「ZETAI 剪贴板监听」。",
		confirmText: "去开启",
		cancelText: "暂不",
		success: (res) => { if (res.confirm) requestAccessibilityPermission(); },
	});
}

// 登录后进入主界面/切回前台时调用：未授权且 12 小时内没主动弹过，就请求一次
export function requestAccessibilityOnLaunch() {
	if (!androidAccessibilitySupported() || !isLoggedIn()) return;
	if (isAccessibilityEnabled()) return;
	const last = Number(uni.getStorageSync(ACCESSIBILITY_PROMPT_KEY) || 0);
	if (last > 0 && Date.now() - last < ACCESSIBILITY_PROMPT_INTERVAL_MS) return;
	uni.setStorageSync(ACCESSIBILITY_PROMPT_KEY, Date.now());
	showAccessibilityRequest();
}

// 同步系统授权状态：若系统刚授权且用户没手动关闭过后台监听，则把开关一并置为开启，让服务立即生效。
// 返回当前是否已授权（非 Android 端恒为 true）。
export function syncAccessibilityState() {
	if (!androidAccessibilitySupported()) return true;
	const granted = isAccessibilityEnabled();
	const settings = getSettings();
	if (granted && settings.backgroundCapture !== true && settings.backgroundCaptureExplicitOff !== true) {
		updateSettings({ backgroundCapture: true });
		configureCapture(true);
	}
	return granted;
}

// ===== 后台保活状态与引导（仅 Android） =====

export function androidKeepAliveSupported() {
	// #ifdef APP-ANDROID
	return true;
	// #endif
	// #ifndef APP-ANDROID
	return false;
	// #endif
}

// 是否已加入电池优化白名单（允许后台运行）
export function batteryOptimizationIgnored() {
	if (!androidKeepAliveSupported()) return true;
	return isIgnoringBatteryOptimizations();
}

// 弹系统「允许始终在后台运行」确认框，失败自动退回电池优化列表
export function openBatteryOptimizationRequest() {
	if (!androidKeepAliveSupported()) return;
	requestIgnoreBatteryOptimization();
}

// 常驻通知原生是否存在（服务运行中）
export function keepAliveRunning() {
	if (!androidKeepAliveSupported()) return false;
	return isKeepAliveRunning();
}

// 用户显式开启保活时请求通知权限（Android 13+）
export function requestKeepAliveNotificationPermission() {
	if (!androidKeepAliveSupported()) return;
	requestNotificationPermission();
}
