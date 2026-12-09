// UnlockZip Community Password Vault Worker (Cloudflare Workers + D1)
// Features: k-Anonymity 6-hex prefix lookup, cursor-based delta sync,
// HMAC-SHA256 client proof, per-IP dedup anti-inflation, read/write rate limits.

const MAX_UPLOADS_PER_HOUR = 30;
const MAX_LOOKUPS_PER_HOUR = 180;
const MAX_DELTA_PER_HOUR = 30;
const MAX_BODY_BYTES = 2048;
const MAX_TS_SKEW_SEC = 600;
const CLIENT_HMAC_KEY = "uz-pwvault-v1-9f3c7a2e8b41d065e2c9a1b7";
const HEX6_RE = /^[0-9a-f]{6}$/;
const HEX64_RE = /^[0-9a-f]{64}$/;

function json(data, status = 200) {
  return new Response(JSON.stringify(data), {
    status,
    headers: {
      "Content-Type": "application/json; charset=utf-8",
      "Cache-Control": "no-store",
      "Access-Control-Allow-Origin": "*",
      "Access-Control-Allow-Methods": "GET, POST, OPTIONS",
      "Access-Control-Allow-Headers": "Content-Type, X-UZ-Ts, X-UZ-Sig",
    },
  });
}

async function sha256Hex(input) {
  const bytes = new TextEncoder().encode(input);
  const digest = await crypto.subtle.digest("SHA-256", bytes);
  return [...new Uint8Array(digest)]
    .map((b) => b.toString(16).padStart(2, "0"))
    .join("");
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
  return [...new Uint8Array(sig)]
    .map((b) => b.toString(16).padStart(2, "0"))
    .join("");
}

function timingSafeEqualHex(a, b) {
  if (typeof a !== "string" || typeof b !== "string" || a.length !== b.length) return false;
  let diff = 0;
  for (let i = 0; i < a.length; i++) {
    diff |= a.charCodeAt(i) ^ b.charCodeAt(i);
  }
  return diff === 0;
}

async function checkAndBumpRateLimit(env, ipHash, bucketKey, maxCount) {
  const rlRow = await env.DB.prepare(
    "SELECT count FROM rate_limits WHERE ip_hash = ? AND hour_bucket = ?"
  )
    .bind(ipHash, bucketKey)
    .first();
  if (rlRow && rlRow.count >= maxCount) return false;
  await env.DB.prepare(
    "INSERT INTO rate_limits (ip_hash, hour_bucket, count) VALUES (?, ?, 1) ON CONFLICT(ip_hash, hour_bucket) DO UPDATE SET count = count + 1"
  )
    .bind(ipHash, bucketKey)
    .run();
  return true;
}

function isValidPassword(pw) {
  if (typeof pw !== "string") return false;
  if (pw.length < 1 || pw.length > 64) return false;
  for (let i = 0; i < pw.length; i++) {
    const c = pw.charCodeAt(i);
    if (c < 0x20 || c === 0x7f) return false;
  }
  return true;
}

export default {
  async fetch(request, env) {
    if (request.method === "OPTIONS") {
      return json({ ok: true }, 204);
    }

    const url = new URL(request.url);
    const path = url.pathname;
    const nowSec = Math.floor(Date.now() / 1000);
    const hourBucket = Math.floor(nowSec / 3600);
    const rawIp = request.headers.get("CF-Connecting-IP") || "0.0.0.0";
    const ipHash = (await sha256Hex(`uz-rl:${rawIp}`)).slice(0, 24);

    try {
      // 1. Health & Stats
      if (request.method === "GET" && (path === "/" || path === "/api/v1/health")) {
        const fpRow = await env.DB.prepare("SELECT COUNT(*) AS cnt FROM fingerprints").first();
        const wlRow = await env.DB.prepare("SELECT COUNT(*) AS cnt FROM wordlist").first();
        return json({
          ok: true,
          service: "unlockzip-pwvault",
          version: "1.1.0",
          stats: {
            fingerprints: fpRow?.cnt || 0,
            wordlist: wlRow?.cnt || 0,
          },
        });
      }

      // 2. k-Anonymity Prefix Lookup: GET /api/v1/lookup?prefix=a1b2c3&size=12345
      if (request.method === "GET" && path === "/api/v1/lookup") {
        const prefix = (url.searchParams.get("prefix") || "").toLowerCase();
        const size = Number(url.searchParams.get("size") || "0");
        if (!HEX6_RE.test(prefix) || !Number.isSafeInteger(size) || size <= 0) {
          return json({ ok: false, error: "Invalid prefix or size" }, 400);
        }

        if (!(await checkAndBumpRateLimit(env, ipHash, hourBucket * 10 + 2, MAX_LOOKUPS_PER_HOUR))) {
          return json({ ok: false, error: "Lookup rate limit exceeded" }, 429);
        }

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
        return json({ ok: true, items });
      }

      // 3. Cursor-based Delta Sync: GET /api/v1/dict/delta?since=0&limit=500
      if (request.method === "GET" && path === "/api/v1/dict/delta") {
        if (!(await checkAndBumpRateLimit(env, ipHash, hourBucket * 10 + 3, MAX_DELTA_PER_HOUR))) {
          return json({ ok: false, error: "Delta rate limit exceeded" }, 429);
        }

        const since = Math.max(0, Number(url.searchParams.get("since") || "0") || 0);
        const limit = Math.min(500, Math.max(1, Number(url.searchParams.get("limit") || "500") || 500));

        const rows = await env.DB.prepare(
          "SELECT id, password, hits FROM wordlist WHERE id > ? ORDER BY id ASC LIMIT ?"
        )
          .bind(since, limit)
          .all();

        const results = rows.results || [];
        let nextCursor = since;
        if (results.length > 0) {
          nextCursor = results[results.length - 1].id;
        }
        return json({
          ok: true,
          nextCursor,
          items: results.map((r) => ({
            id: r.id,
            password: r.password,
            hits: r.hits,
          })),
        });
      }

      // 4. Hardened Community Contribution: POST /api/v1/contribute
      if (request.method === "POST" && path === "/api/v1/contribute") {
        const rawText = await request.text();
        if (rawText.length > MAX_BODY_BYTES) {
          return json({ ok: false, error: "Payload too large" }, 413);
        }

        let body = null;
        try {
          body = JSON.parse(rawText);
        } catch {
          return json({ ok: false, error: "Invalid JSON" }, 400);
        }

        const fullHash = String(body?.fullHash || "").toLowerCase();
        const fileSize = Number(body?.fileSize || 0);
        const password = body?.password;

        if (!HEX64_RE.test(fullHash) || !Number.isSafeInteger(fileSize) || fileSize <= 0 || !isValidPassword(password)) {
          return json({ ok: false, error: "Invalid contribution payload" }, 400);
        }

        // Verify HMAC-SHA256 client proof + timestamp window (anti-bot & anti-replay)
        const tsStr = request.headers.get("X-UZ-Ts") || "";
        const sigHex = (request.headers.get("X-UZ-Sig") || "").toLowerCase();
        const tsNum = Number(tsStr);
        if (!Number.isSafeInteger(tsNum) || Math.abs(nowSec - tsNum) > MAX_TS_SKEW_SEC || !HEX64_RE.test(sigHex)) {
          return json({ ok: false, error: "Invalid or expired signature" }, 403);
        }
        const expectedSig = await hmacSha256Hex(CLIENT_HMAC_KEY, `${tsStr}:${fullHash}:${fileSize}:${password}`);
        if (!timingSafeEqualHex(sigHex, expectedSig)) {
          return json({ ok: false, error: "Signature mismatch" }, 403);
        }

        const rlKey = hourBucket * 10 + 1;
        const rlRow = await env.DB.prepare(
          "SELECT count FROM rate_limits WHERE ip_hash = ? AND hour_bucket = ?"
        )
          .bind(ipHash, rlKey)
          .first();
        if (rlRow && rlRow.count >= MAX_UPLOADS_PER_HOUR) {
          return json({ ok: false, error: "Rate limit exceeded" }, 429);
        }

        // Prevent single-IP confirm_count inflation / poisoning
        const dupRow = await env.DB.prepare(
          "SELECT 1 AS seen FROM contrib_dedup WHERE ip_hash = ? AND full_hash = ? AND password = ?"
        )
          .bind(ipHash, fullHash, password)
          .first();
        if (dupRow) {
          return json({ ok: true, stored: false, duplicate: true });
        }

        const prefix6 = fullHash.slice(0, 6);
        const oldBucketCutoff = (hourBucket - 48) * 10;
        await env.DB.batch([
          env.DB.prepare(
            "INSERT INTO rate_limits (ip_hash, hour_bucket, count) VALUES (?, ?, 1) ON CONFLICT(ip_hash, hour_bucket) DO UPDATE SET count = count + 1"
          ).bind(ipHash, rlKey),
          env.DB.prepare(
            "INSERT INTO contrib_dedup (ip_hash, full_hash, password, created_at) VALUES (?, ?, ?, ?)"
          ).bind(ipHash, fullHash, password, nowSec),
          env.DB.prepare(
            "INSERT INTO fingerprints (prefix6, full_hash, file_size, password, confirm_count, created_at, updated_at) VALUES (?, ?, ?, ?, 1, ?, ?) ON CONFLICT(full_hash, file_size, password) DO UPDATE SET confirm_count = confirm_count + 1, updated_at = excluded.updated_at"
          ).bind(prefix6, fullHash, fileSize, password, nowSec, nowSec),
          env.DB.prepare(
            "INSERT INTO wordlist (password, hits, created_at) VALUES (?, 1, ?) ON CONFLICT(password) DO UPDATE SET hits = hits + 1"
          ).bind(password, nowSec),
          env.DB.prepare("DELETE FROM rate_limits WHERE hour_bucket < ?").bind(oldBucketCutoff),
        ]);

        return json({ ok: true, stored: true });
      }

      return json({ ok: false, error: "Not found" }, 404);
    } catch (err) {
      return json({ ok: false, error: String(err?.message || err) }, 500);
    }
  },
};
