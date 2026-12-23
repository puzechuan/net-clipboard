-- 会话最近活跃/上报时间：客户端每小时心跳上报时更新，并把有效期顺延 7 天；
-- 连续 7 天没有上报的会话会过期失效（注销该设备登录状态）。
ALTER TABLE sessions ADD COLUMN last_active_at INTEGER;

UPDATE sessions SET last_active_at = created_at WHERE last_active_at IS NULL;

CREATE INDEX IF NOT EXISTS idx_sessions_last_active ON sessions(last_active_at);
