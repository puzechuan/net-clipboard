-- 剪贴板记录补齐设备名，并按设备查询建立索引
-- 旧版 App 推送时未带设备名（device 为 NULL 且来源为 phone），按默认设备标签补齐
UPDATE clipboard SET device = 'Android 设备' WHERE device IS NULL AND source = 'phone';

CREATE INDEX IF NOT EXISTS idx_clipboard_user_device ON clipboard(user_id, device, id DESC);
