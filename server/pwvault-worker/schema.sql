-- UnlockZip Community Password Vault Schema (Cloudflare D1 / SQLite)

CREATE TABLE IF NOT EXISTS fingerprints (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  prefix6 TEXT NOT NULL,
  full_hash TEXT NOT NULL,
  file_size INTEGER NOT NULL,
  password TEXT NOT NULL,
  confirm_count INTEGER NOT NULL DEFAULT 1,
  created_at INTEGER NOT NULL,
  updated_at INTEGER NOT NULL,
  UNIQUE(full_hash, file_size, password)
);

CREATE INDEX IF NOT EXISTS idx_fp_prefix_size
  ON fingerprints(prefix6, file_size);

CREATE TABLE IF NOT EXISTS wordlist (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  password TEXT NOT NULL UNIQUE,
  hits INTEGER NOT NULL DEFAULT 1,
  created_at INTEGER NOT NULL
);

CREATE TABLE IF NOT EXISTS rate_limits (
  ip_hash TEXT NOT NULL,
  hour_bucket INTEGER NOT NULL,
  count INTEGER NOT NULL DEFAULT 0,
  PRIMARY KEY(ip_hash, hour_bucket)
);

CREATE TABLE IF NOT EXISTS contrib_dedup (
  ip_hash TEXT NOT NULL,
  full_hash TEXT NOT NULL,
  password TEXT NOT NULL,
  created_at INTEGER NOT NULL,
  PRIMARY KEY(ip_hash, full_hash, password)
);
