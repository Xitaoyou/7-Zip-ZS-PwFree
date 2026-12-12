// UnlockZip Community Password Vault Worker (Cloudflare Workers + D1)
// Features: k-Anonymity 6-hex prefix lookup, cursor-based delta sync,
// HMAC-SHA256 client proof, per-IP dedup anti-inflation, read/write rate limits.
//
// Security model (see README):
// * The shared client secret lives in the `CLIENT_HMAC_KEY` secret, never in this
//   file. Without it, writes fail closed.
// * Rate-limit buckets are per client address. Requests that reach the worker
//   without `CF-Connecting-IP` (i.e. not through Cloudflare's edge) are not
//   attributed: they get a per-fingerprint bucket for reads and are refused for
//   writes unless ALLOW_UNATTRIBUTED_WRITES=1 (local `wrangler dev` only).
// * CORS is closed by default. Browser origins must be listed in
//   ALLOWED_ORIGINS; the native C++ client sends no Origin and is unaffected.

const VERSION = "1.2.0";

const MAX_UPLOADS_PER_HOUR = 30;
const MAX_LOOKUPS_PER_HOUR = 180;
const MAX_DELTA_PER_HOUR = 30;
const MAX_BODY_BYTES = 2048;
const MAX_TS_SKEW_SEC = 600;
const GENERATED_PASSWORD_MIN_LENGTH = 16;
const GENERATED_PASSWORD_ENTROPY_BITS = 60;

// Anti-poisoning: how many distinct passwords a single client address may attach
// to one content fingerprint. A legitimate user contributes one or two.
const MAX_PASSWORDS_PER_HASH_PER_CLIENT = 3;

// How long rate-limit and dedup rows are retained.
const RETENTION_HOURS = 48;

const HEX6_RE = /^[0-9a-f]{6}$/;
const HEX64_RE = /^[0-9a-f]{64}$/;

// Rate-limit bucket types. The stored key is `hourBucket * 10 + type`, so a
// single integer column can discriminate buckets while staying ordered by hour.
const RL_UPLOAD = 1;
const RL_LOOKUP = 2;
const RL_DELTA = 3;

const bucketKey = (hourBucket, type) => hourBucket * 10 + type;
/**
 * Exclusive upper bound (in stored-key space) for rows belonging to hours older
 * than the retention window. Stored keys for hour H live in [H*10, H*10+9], so
 * `key < bucketKey(H - RETENTION_HOURS, 0)` is exactly "older than the window".
 */
const retentionCutoffKey = (hourBucket) => bucketKey(hourBucket - RETENTION_HOURS, 0);

function securityHeaders() {
  return {
    "X-Content-Type-Options": "nosniff",
    "X-Frame-Options": "DENY",
    "Referrer-Policy": "no-referrer",
    "Permissions-Policy": "geolocation=(), microphone=(), camera=()",
    "Strict-Transport-Security": "max-age=31536000; includeSubDomains",
  };
}

function allowedOrigin(request, env) {
  const origin = request.headers.get("Origin");
  if (!origin) return null;
  const list = String(env.ALLOWED_ORIGINS || "")
    .split(",")
    .map((s) => s.trim())
    .filter(Boolean);
  if (list.includes("*")) return "*";
  return list.includes(origin) ? origin : null;
}

function json(data, status, request, env) {
  const headers = {
    "Content-Type": "application/json; charset=utf-8",
    "Cache-Control": "no-store",
    ...securityHeaders(),
  };
  if (request) {
    const origin = allowedOrigin(request, env);
    if (origin) {
      headers["Access-Control-Allow-Origin"] = origin;
      headers["Access-Control-Allow-Methods"] = "GET, POST, OPTIONS";
      headers["Access-Control-Allow-Headers"] = "Content-Type, X-UZ-Ts, X-UZ-Sig";
      headers["Access-Control-Max-Age"] = "600";
      headers["Vary"] = "Origin";
    }
  }
  return new Response(JSON.stringify(data), { status, headers });
}

async function sha256Hex(input) {
  const bytes = new TextEncoder().encode(input);
  const digest = await crypto.subtle.digest("SHA-256", bytes);
  return [...new Uint8Array(digest)].map((b) => b.toString(16).padStart(2, "0")).join("");
}

async function hmacSha256Hex(secret, message) {
  const enc = new TextEncoder();
  const key = await crypto.subtle.importKey(
    "raw",
    enc.encode(secret),
    { name: "HMAC", hash: "SHA-256" },
    false,
    ["sign"]
  );
  const sig = await crypto.subtle.sign("HMAC", key, enc.encode(message));
  return [...new Uint8Array(sig)].map((b) => b.toString(16).padStart(2, "0")).join("");
}

function timingSafeEqualHex(a, b) {
  if (typeof a !== "string" || typeof b !== "string" || a.length !== b.length) return false;
  let diff = 0;
  for (let i = 0; i < a.length; i++) {
    diff |= a.charCodeAt(i) ^ b.charCodeAt(i);
  }
  return diff === 0;
}

/**
 * Atomically increment a bucket and report whether the caller is still inside
 * its budget. The counter is bumped with a single statement so two concurrent
 * requests can never both observe a stale count — the previous
 * SELECT-then-UPDATE pair was a TOCTOU hole.
 */
async function consumeRateLimit(env, clientHash, hourBucket, type, maxCount) {
  const row = await env.DB.prepare(
    "INSERT INTO rate_limits (ip_hash, hour_bucket, count) VALUES (?, ?, 1) " +
      "ON CONFLICT(ip_hash, hour_bucket) DO UPDATE SET count = count + 1 RETURNING count"
  )
    .bind(clientHash, bucketKey(hourBucket, type))
    .first();
  const count = Number(row?.count ?? 0);
  return count > 0 && count <= maxCount;
}

function isValidPassword(pw) {
  if (typeof pw !== "string") return false;
  // Length is measured in code points, matching what the client sent rather than
  // the UTF-16 code-unit count.
  const chars = Array.from(pw);
  if (chars.length < 1 || chars.length > 64) return false;
  for (const ch of chars) {
    const c = ch.codePointAt(0);
    if (c < 0x20 || c === 0x7f) return false;
  }
  return true;
}

// Estimate the total empirical Shannon entropy. The length floor keeps short
// archive codes eligible, and repeated characters reduce the estimate.
function isHighEntropyPassword(password) {
  const chars = Array.from(password);
  if (chars.length < GENERATED_PASSWORD_MIN_LENGTH) return false;
  const counts = new Map();
  for (const ch of chars) counts.set(ch, (counts.get(ch) ?? 0) + 1);
  let bits = 0;
  for (const count of counts.values()) {
    bits += count * Math.log2(chars.length / count);
  }
  return bits >= GENERATED_PASSWORD_ENTROPY_BITS;
}

function safeInt(value) {
  const n = Number(value);
  return Number.isSafeInteger(n) ? n : null;
}

/**
 * Derive the rate-limit identity of a request.
 *
 * `attributed` is false when Cloudflare did not supply the client address; the
 * caller must then decide whether the endpoint tolerates anonymous clients.
 */
async function clientIdentity(request) {
  const ip = request.headers.get("CF-Connecting-IP");
  if (ip) {
    return { hash: (await sha256Hex(`uz-rl:ip:${ip}`)).slice(0, 24), attributed: true };
  }
  // No address: never funnel every such request into one shared bucket, which
  // would let a single misbehaving (or spoofing) client exhaust everyone's quota.
  // A coarse header fingerprint keeps unrelated clients apart on a best-effort
  // basis; it is not a security boundary, hence writes are refused below.
  const ua = request.headers.get("User-Agent") || "";
  const lang = request.headers.get("Accept-Language") || "";
  const country = request.headers.get("CF-IPCountry") || "";
  const fp = await sha256Hex(`uz-rl:noclient:${country}|${lang}|${ua}`);
  return { hash: `nc${fp.slice(0, 22)}`, attributed: false };
}

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    const path = url.pathname;

    if (request.method === "OPTIONS") {
      const origin = allowedOrigin(request, env);
      if (!origin) {
        // Preflight from an origin the operator has not allowed.
        return json({ ok: false, error: "Origin not allowed" }, 403, request, env);
      }
      return new Response(null, { status: 204, headers: { ...securityHeaders(), "Access-Control-Allow-Origin": origin, "Access-Control-Allow-Methods": "GET, POST, OPTIONS", "Access-Control-Allow-Headers": "Content-Type, X-UZ-Ts, X-UZ-Sig", "Access-Control-Max-Age": "600", Vary: "Origin" } });
    }

    const nowSec = Math.floor(Date.now() / 1000);
    const hourBucket = Math.floor(nowSec / 3600);
    const client = await clientIdentity(request);

    try {
      // 1. Health & Stats
      if (request.method === "GET" && (path === "/" || path === "/api/v1/health")) {
        const fpRow = await env.DB.prepare("SELECT COUNT(*) AS cnt FROM fingerprints").first();
        const wlRow = await env.DB.prepare("SELECT COUNT(*) AS cnt FROM wordlist").first();
        return json(
          {
            ok: true,
            service: "unlockzip-pwvault",
            version: VERSION,
            stats: {
              fingerprints: fpRow?.cnt || 0,
              wordlist: wlRow?.cnt || 0,
            },
          },
          200,
          request,
          env
        );
      }

      // 2. k-Anonymity Prefix Lookup: GET /api/v1/lookup?prefix=a1b2c3&size=12345
      if (request.method === "GET" && path === "/api/v1/lookup") {
        const prefix = (url.searchParams.get("prefix") || "").toLowerCase();
        const size = safeInt(url.searchParams.get("size"));
        if (!HEX6_RE.test(prefix) || size === null || size <= 0) {
          return json({ ok: false, error: "Invalid prefix or size" }, 400, request, env);
        }

        if (!(await consumeRateLimit(env, client.hash, hourBucket, RL_LOOKUP, MAX_LOOKUPS_PER_HOUR))) {
          return json({ ok: false, error: "Lookup rate limit exceeded" }, 429, request, env);
        }

        // The client re-hashes locally and only accepts an item whose full_hash
        // matches, so `full_hash` has to stay in the response. Exposure is
        // limited by returning rows for one (prefix, size) pair only.
        const rows = await env.DB.prepare(
          "SELECT full_hash, password, confirm_count FROM fingerprints WHERE prefix6 = ? AND file_size = ? ORDER BY confirm_count DESC, updated_at DESC LIMIT 64"
        )
          .bind(prefix, size)
          .all();

        const items = (rows.results || []).map((r) => ({
          hash: r.full_hash,
          password: r.password,
          confirms: r.confirm_count,
        }));
        return json({ ok: true, items }, 200, request, env);
      }

      // 3. Cursor-based Delta Sync: GET /api/v1/dict/delta?since=0&limit=500
      if (request.method === "GET" && path === "/api/v1/dict/delta") {
        if (!(await consumeRateLimit(env, client.hash, hourBucket, RL_DELTA, MAX_DELTA_PER_HOUR))) {
          return json({ ok: false, error: "Delta rate limit exceeded" }, 429, request, env);
        }

        const since = Math.max(0, safeInt(url.searchParams.get("since")) ?? 0);
        const requested = safeInt(url.searchParams.get("limit")) ?? 500;
        const limit = Math.min(500, Math.max(1, requested));

        const rows = await env.DB.prepare(
          "SELECT id, password FROM wordlist WHERE id > ? ORDER BY id ASC LIMIT ?"
        )
          .bind(since, limit)
          .all();

        const results = rows.results || [];
        let nextCursor = since;
        if (results.length > 0) {
          nextCursor = results[results.length - 1].id;
        }
        // `id` and `hits` are deliberately not returned: the client only needs
        // the plaintext word and the cursor, and hit counts are usage metadata
        // that has no business leaving the vault.
        return json(
          {
            ok: true,
            nextCursor,
            items: results.map((r) => ({ password: r.password })),
          },
          200,
          request,
          env
        );
      }

      // 4. Hardened Community Contribution: POST /api/v1/contribute
      if (request.method === "POST" && path === "/api/v1/contribute") {
        if (!client.attributed && env.ALLOW_UNATTRIBUTED_WRITES !== "1") {
          // Cloudflare always sets CF-Connecting-IP, so this only happens for
          // traffic that bypassed the edge. Refuse rather than pool every such
          // writer into a single budget.
          return json({ ok: false, error: "Client address unavailable" }, 403, request, env);
        }

        const secret = env.CLIENT_HMAC_KEY;
        if (!secret) {
          // Fail closed: a missing secret must not silently downgrade auth.
          return json({ ok: false, error: "Service misconfigured" }, 503, request, env);
        }

        const declaredLength = safeInt(request.headers.get("Content-Length"));
        if (declaredLength !== null && declaredLength > MAX_BODY_BYTES) {
          return json({ ok: false, error: "Payload too large" }, 413, request, env);
        }

        const rawText = await request.text();
        if (rawText.length > MAX_BODY_BYTES) {
          return json({ ok: false, error: "Payload too large" }, 413, request, env);
        }

        let body = null;
        try {
          body = JSON.parse(rawText);
        } catch {
          return json({ ok: false, error: "Invalid JSON" }, 400, request, env);
        }

        const fullHash = String(body?.fullHash || "").toLowerCase();
        const fileSize = safeInt(body?.fileSize);
        const password = body?.password;

        if (
          !HEX64_RE.test(fullHash) ||
          fileSize === null ||
          fileSize <= 0 ||
          !isValidPassword(password)
        ) {
          return json({ ok: false, error: "Invalid contribution payload" }, 400, request, env);
        }

        // Verify HMAC-SHA256 client proof + timestamp window (anti-bot & anti-replay)
        const tsStr = request.headers.get("X-UZ-Ts") || "";
        const sigHex = (request.headers.get("X-UZ-Sig") || "").toLowerCase();
        const tsNum = safeInt(tsStr);
        if (tsNum === null || Math.abs(nowSec - tsNum) > MAX_TS_SKEW_SEC || !HEX64_RE.test(sigHex)) {
          return json({ ok: false, error: "Invalid or expired signature" }, 403, request, env);
        }
        const expectedSig = await hmacSha256Hex(
          secret,
          `${tsStr}:${fullHash}:${fileSize}:${password}`
        );
        if (!timingSafeEqualHex(sigHex, expectedSig)) {
          return json({ ok: false, error: "Signature mismatch" }, 403, request, env);
        }

        if (isHighEntropyPassword(password)) {
          return json({ ok: true, stored: false, skipped: "high_entropy" }, 200, request, env);
        }

        if (
          !(await consumeRateLimit(env, client.hash, hourBucket, RL_UPLOAD, MAX_UPLOADS_PER_HOUR))
        ) {
          return json({ ok: false, error: "Rate limit exceeded" }, 429, request, env);
        }

        // Anti-poisoning #1: the same client may not attach a growing pile of
        // different passwords to one fingerprint. Answer indistinguishably from
        // the duplicate case so the quota cannot be used as an oracle.
        const variantRow = await env.DB.prepare(
          "SELECT COUNT(*) AS cnt FROM contrib_dedup WHERE ip_hash = ? AND full_hash = ?"
        )
          .bind(client.hash, fullHash)
          .first();
        if (Number(variantRow?.cnt || 0) >= MAX_PASSWORDS_PER_HASH_PER_CLIENT) {
          return json({ ok: true, stored: false, duplicate: true }, 200, request, env);
        }

        // Anti-poisoning #2: an exact re-submission from the same client never
        // inflates confirm_count.
        const dupRow = await env.DB.prepare(
          "SELECT 1 AS seen FROM contrib_dedup WHERE ip_hash = ? AND full_hash = ? AND password = ?"
        )
          .bind(client.hash, fullHash, password)
          .first();
        if (dupRow) {
          return json({ ok: true, stored: false, duplicate: true }, 200, request, env);
        }

        const prefix6 = fullHash.slice(0, 6);
        await env.DB.batch([
          env.DB.prepare(
            "INSERT INTO contrib_dedup (ip_hash, full_hash, password, created_at) VALUES (?, ?, ?, ?)"
          ).bind(client.hash, fullHash, password, nowSec),
          env.DB.prepare(
            "INSERT INTO fingerprints (prefix6, full_hash, file_size, password, confirm_count, created_at, updated_at) VALUES (?, ?, ?, ?, 1, ?, ?) ON CONFLICT(full_hash, file_size, password) DO UPDATE SET confirm_count = confirm_count + 1, updated_at = excluded.updated_at"
          ).bind(prefix6, fullHash, fileSize, password, nowSec, nowSec),
          env.DB.prepare(
            "INSERT INTO wordlist (password, hits, created_at) VALUES (?, 1, ?) ON CONFLICT(password) DO UPDATE SET hits = hits + 1"
          ).bind(password, nowSec),
          // Retention sweep. The cutoff is expressed in stored-key space so it
          // keeps exactly RETENTION_HOURS of hourly buckets.
          env.DB.prepare("DELETE FROM rate_limits WHERE hour_bucket < ?").bind(
            retentionCutoffKey(hourBucket)
          ),
          env.DB.prepare("DELETE FROM contrib_dedup WHERE created_at < ?").bind(
            nowSec - RETENTION_HOURS * 3600
          ),
        ]);

        return json({ ok: true, stored: true }, 200, request, env);
      }

      return json({ ok: false, error: "Not found" }, 404, request, env);
    } catch (err) {
      // Never surface SQL text, D1 error codes or stack frames to the caller.
      console.error("pwvault request failed", {
        path,
        method: request.method,
        message: err?.message,
        stack: err?.stack,
      });
      return json({ ok: false, error: "Internal error" }, 500, request, env);
    }
  },
};
