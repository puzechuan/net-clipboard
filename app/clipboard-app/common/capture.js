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

// 把设置里的后台采集开关同步给原生插件，并刷新服务端长度上限
export function syncNativeConfig() {
	configureCapture(getSettings().backgroundCapture === true);
	getConfig().then((res) => {
		if (res.ok && res.data) setMaxContentLength(res.data.max_content_length);
	}).catch(() => {});
}
