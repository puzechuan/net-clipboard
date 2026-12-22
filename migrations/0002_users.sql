-- 用户账号：剪贴板数据改为按登录用户隔离
CREATE TABLE IF NOT EXISTS users (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  username TEXT NOT NULL UNIQUE,
  password_hash TEXT NOT NULL,
  created_at INTEGER NOT NULL,
  is_admin INTEGER NOT NULL DEFAULT 0
);

-- 历史遗留的剪贴板记录没有归属用户，登录后不可见（保留不删）
ALTER TABLE clipboard ADD COLUMN user_id INTEGER;

CREATE INDEX IF NOT EXISTS idx_clipboard_user_id ON clipboard(user_id, id DESC);
CREATE INDEX IF NOT EXISTS idx_clipboard_user_client ON clipboard(user_id, client_id, created_at DESC);
