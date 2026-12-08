// UnlockZip Community Password Vault Worker (Cloudflare Workers + D1)
// Features: k-Anonymity 6-hex prefix lookup, cursor-based delta sync,
// privacy-preserving IP-hash rate limiting, zero filename/path storage.

const MAX_UPLOADS_PER_HOUR = 30;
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
      "Access-Control-Allow-Headers": "Content-Type",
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

    try {
      // 1. Health & Stats
      if (request.method === "GET" && (path === "/" || path === "/api/v1/health")) {
        const fpRow = await env.DB.prepare("SELECT COUNT(*) AS cnt FROM fingerprints").first();
        const wlRow = await env.DB.prepare("SELECT COUNT(*) AS cnt FROM wordlist").first();
        return json({
          ok: true,
          service: "unlockzip-pwvault",
          version: "1.0.0",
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

      // 4. Optional Community Contribution: POST /api/v1/contribute
      if (request.method === "POST" && path === "/api/v1/contribute") {
        let body = null;
        try {
          body = await request.json();
        } catch {
          return json({ ok: false, error: "Invalid JSON" }, 400);
        }

        const fullHash = String(body?.fullHash || "").toLowerCase();
        const fileSize = Number(body?.fileSize || 0);
        const password = body?.password;

        if (!HEX64_RE.test(fullHash) || !Number.isSafeInteger(fileSize) || fileSize <= 0 || !isValidPassword(password)) {
          return json({ ok: false, error: "Invalid contribution payload" }, 400);
        }

        const nowSec = Math.floor(Date.now() / 1000);
        const hourBucket = Math.floor(nowSec / 3600);
        const rawIp = request.headers.get("CF-Connecting-IP") || "0.0.0.0";
        const ipHash = (await sha256Hex(`uz-rl:${rawIp}`)).slice(0, 24);

        const rlRow = await env.DB.prepare(
          "SELECT count FROM rate_limits WHERE ip_hash = ? AND hour_bucket = ?"
        )
          .bind(ipHash, hourBucket)
          .first();

        if (rlRow && rlRow.count >= MAX_UPLOADS_PER_HOUR) {
          return json({ ok: false, error: "Rate limit exceeded" }, 429);
        }

        const prefix6 = fullHash.slice(0, 6);
        await env.DB.batch([
          env.DB.prepare(
            "INSERT INTO rate_limits (ip_hash, hour_bucket, count) VALUES (?, ?, 1) ON CONFLICT(ip_hash, hour_bucket) DO UPDATE SET count = count + 1"
          ).bind(ipHash, hourBucket),
          env.DB.prepare(
            "INSERT INTO fingerprints (prefix6, full_hash, file_size, password, confirm_count, created_at, updated_at) VALUES (?, ?, ?, ?, 1, ?, ?) ON CONFLICT(full_hash, file_size, password) DO UPDATE SET confirm_count = confirm_count + 1, updated_at = excluded.updated_at"
          ).bind(prefix6, fullHash, fileSize, password, nowSec, nowSec),
          env.DB.prepare(
            "INSERT INTO wordlist (password, hits, created_at) VALUES (?, 1, ?) ON CONFLICT(password) DO UPDATE SET hits = hits + 1"
          ).bind(password, nowSec),
        ]);

        return json({ ok: true, stored: true });
      }

      return json({ ok: false, error: "Not found" }, 404);
    } catch (err) {
      return json({ ok: false, error: String(err?.message || err) }, 500);
    }
  },
};
