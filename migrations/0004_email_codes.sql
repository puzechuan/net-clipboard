-- 注册邮箱验证码：用户邮箱 + 一次性验证码（只存 PBKDF2 哈希，不存明文）

ALTER TABLE users ADD COLUMN email TEXT;

-- SQLite 唯一索引允许多个 NULL，老账号没有邮箱时不受影响
CREATE UNIQUE INDEX IF NOT EXISTS idx_users_email ON users(email);

CREATE TABLE IF NOT EXISTS email_codes (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  email TEXT NOT NULL,
  purpose TEXT NOT NULL,
  code_hash TEXT NOT NULL,
  attempts INTEGER NOT NULL DEFAULT 0,
  expires_at INTEGER NOT NULL,
  consumed_at INTEGER,
  created_at INTEGER NOT NULL
);

CREATE INDEX IF NOT EXISTS idx_email_codes_lookup ON email_codes(email, purpose, created_at DESC);
CREATE INDEX IF NOT EXISTS idx_email_codes_created ON email_codes(created_at);
