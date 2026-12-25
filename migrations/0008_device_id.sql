-- 设备唯一标识：客户端首次启动生成 UUID 并持久化，服务端登记并校验重复；
-- 设备历史与剪贴板改为优先按 device_id 关联，device 仅作为展示名称。
CREATE TABLE IF NOT EXISTS devices (
  device_id TEXT PRIMARY KEY,
  user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
  name TEXT,
  created_at INTEGER NOT NULL,
  last_seen_at INTEGER NOT NULL
);

CREATE INDEX IF NOT EXISTS idx_devices_user ON devices(user_id);

ALTER TABLE sessions ADD COLUMN device_id TEXT;
ALTER TABLE clipboard ADD COLUMN device_id TEXT;

CREATE INDEX IF NOT EXISTS idx_sessions_user_device_id ON sessions(user_id, device_id);
CREATE INDEX IF NOT EXISTS idx_clipboard_user_device_id ON clipboard(user_id, device_id, id DESC);
