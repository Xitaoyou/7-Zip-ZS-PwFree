-- UnlockZip Community Password Vault Schema (Cloudflare D1 / SQLite)
--
-- Apply with: wrangler d1 execute unlockzip-pwvault-db --remote --file=schema.sql
-- Every statement is idempotent so the file can be re-run on an existing vault.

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

-- Lookup is always `WHERE prefix6 = ? AND file_size = ?`, ordered by
-- confirm_count/updated_at, so the index carries the sort columns too and the
-- database can answer without a temp b-tree.
CREATE INDEX IF NOT EXISTS idx_fp_prefix_size
  ON fingerprints(prefix6, file_size, confirm_count DESC, updated_at DESC);

CREATE TABLE IF NOT EXISTS wordlist (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  password TEXT NOT NULL UNIQUE,
  hits INTEGER NOT NULL DEFAULT 1,
  created_at INTEGER NOT NULL
);

-- Delta sync pages by ascending id; the primary key already serves this, and the
-- unique index on password serves the upsert.

-- Rate-limit buckets. `hour_bucket` stores `floor(unixHour) * 10 + type`
-- (1 = upload, 2 = lookup, 3 = delta), which keeps rows ordered by hour while
-- discriminating endpoint classes inside one integer column.
CREATE TABLE IF NOT EXISTS rate_limits (
  ip_hash TEXT NOT NULL,
  hour_bucket INTEGER NOT NULL,
  count INTEGER NOT NULL DEFAULT 0,
  PRIMARY KEY(ip_hash, hour_bucket)
);

-- Supports the retention sweep `DELETE FROM rate_limits WHERE hour_bucket < ?`.
CREATE INDEX IF NOT EXISTS idx_rate_limits_bucket
  ON rate_limits(hour_bucket);

-- Per-client contribution receipts. Two jobs:
--   1. an exact re-submission never increments confirm_count again,
--   2. a client may only attach a bounded number of distinct passwords to one
--      content fingerprint, which blocks single-IP poisoning of the cloud vault.
CREATE TABLE IF NOT EXISTS contrib_dedup (
  ip_hash TEXT NOT NULL,
  full_hash TEXT NOT NULL,
  password TEXT NOT NULL,
  created_at INTEGER NOT NULL,
  PRIMARY KEY(ip_hash, full_hash, password)
);

-- Anti-poisoning lookups are `WHERE ip_hash = ? AND full_hash = ?` (variant
-- count) and the retention sweep is `WHERE created_at < ?`.
CREATE INDEX IF NOT EXISTS idx_contrib_dedup_hash
  ON contrib_dedup(ip_hash, full_hash);

CREATE INDEX IF NOT EXISTS idx_contrib_dedup_created
  ON contrib_dedup(created_at);
