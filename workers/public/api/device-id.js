// 浏览器设备 ID：首次访问生成 UUID 并持久化在 localStorage，
// 用于服务端区分设备名相同（同浏览器同系统）的不同电脑；被其他账号占用时重新生成。

const STORAGE_KEY = "nc_device_id";
const UUID_PATTERN = /^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$/;

function createUuid() {
	if (typeof crypto !== "undefined" && typeof crypto.randomUUID === "function") {
		return crypto.randomUUID();
	}
	const bytes = new Uint8Array(16);
	if (typeof crypto !== "undefined" && crypto.getRandomValues) {
		crypto.getRandomValues(bytes);
	} else {
		for (let i = 0; i < 16; i += 1) bytes[i] = Math.floor(Math.random() * 256);
	}
	bytes[6] = (bytes[6] & 0x0f) | 0x40;
	bytes[8] = (bytes[8] & 0x3f) | 0x80;
	const hex = Array.from(bytes, (b) => b.toString(16).padStart(2, "0")).join("");
	return `${hex.slice(0, 8)}-${hex.slice(8, 12)}-${hex.slice(12, 16)}-${hex.slice(16, 20)}-${hex.slice(20)}`;
}

export function getDeviceId() {
	try {
		const saved = localStorage.getItem(STORAGE_KEY) || "";
		if (UUID_PATTERN.test(saved)) return saved;
	} catch {
		/* 无法访问 localStorage 时退化为内存值 */
	}
	const value = createUuid();
	regenerateDeviceId(value);
	return value;
}

export function regenerateDeviceId(value) {
	const id = UUID_PATTERN.test(value || "") ? value : createUuid();
	try {
		localStorage.setItem(STORAGE_KEY, id);
	} catch {
		/* ignore */
	}
	return id;
}

export function isDeviceConflict(error) {
	return error?.status === 409 && error?.data?.code === "DEVICE_ID_CONFLICT";
}
