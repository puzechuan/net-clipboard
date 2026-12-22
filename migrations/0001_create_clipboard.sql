CREATE TABLE IF NOT EXISTS clipboard (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  content TEXT NOT NULL,
  content_type TEXT NOT NULL DEFAULT 'text/plain',
  source TEXT NOT NULL DEFAULT 'phone',
  device TEXT,
  client_id TEXT,
  created_at TEXT NOT NULL
);

CREATE INDEX IF NOT EXISTS idx_clipboard_created_at ON clipboard(created_at DESC);
CREATE INDEX IF NOT EXISTS idx_clipboard_client_id ON clipboard(client_id, created_at DESC);
