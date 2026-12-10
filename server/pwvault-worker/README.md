# UnlockZip Community Password Vault (Cloudflare Workers + D1)

Privacy-preserving incremental archive password vault powering UnlockZip v3.2+.

The vault never stores filenames, archive contents or paths. A fingerprint is a
SHA-256 over the archive's size and a bounded sample of its bytes, and clients
query it by a 6-hex-character prefix (k-anonymity), re-checking the full hash
locally before trusting any password they receive.

## Endpoints

| Method | Path | Purpose |
| --- | --- | --- |
| `GET` | `/` or `/api/v1/health` | Service status & vault counts |
| `GET` | `/api/v1/lookup?prefix=<6hex>&size=<bytes>` | k-Anonymity prefix lookup — returns candidate `{ hash, password, confirms }` rows |
| `GET` | `/api/v1/dict/delta?since=<cursor>&limit=500` | Cursor-based incremental dictionary pull — returns `{ nextCursor, items: [{ password }] }` |
| `POST` | `/api/v1/contribute` | Opt-in community password contribution (`{ fullHash, fileSize, password }`) |

`full_hash` is part of the lookup response because the native client re-hashes
the archive locally and only accepts a candidate whose hash matches its own.
Removing the field would break the client; exposure is instead bounded by
returning at most 64 rows for a single `(prefix, size)` pair.

## Required configuration

### `CLIENT_HMAC_KEY` (secret)

Contributions are authenticated with an HMAC-SHA256 over
`<ts>:<fullHash>:<fileSize>:<password>`, sent as `X-UZ-Sig` with the matching
`X-UZ-Ts`. The key is **not** in the source. Set it once per environment to the
value the shipping client was built with, otherwise every contribution is
rejected with `Signature mismatch`:

```sh
cd server/pwvault-worker
wrangler secret put CLIENT_HMAC_KEY
```

When the secret is absent the worker fails closed (`503 Service misconfigured`)
rather than silently accepting unsigned writes.

### `ALLOWED_ORIGINS` (var, optional)

Comma-separated browser origins permitted to call the API cross-origin, e.g.
`https://app.unlockzip.local`. The native client does not send an `Origin`
header, so an empty value leaves it fully functional while keeping the API
closed to web pages. Wildcards are not enabled by default; a literal `*` in the
list disables origin checking and should only be used for a throwaway test.

### `ALLOW_UNATTRIBUTED_WRITES` (var, development only)

Cloudflare always populates `CF-Connecting-IP`. Traffic that reaches the worker
without it bypassed the edge, so contributions from such requests are refused
unless this is set to `1`. Use it only for `wrangler dev`.

## Deploy

```sh
cd server/pwvault-worker
wrangler d1 execute unlockzip-pwvault-db --remote --file=schema.sql
wrangler secret put CLIENT_HMAC_KEY
wrangler deploy
```

`schema.sql` is idempotent: re-running it is safe and it only adds missing
indexes.

## Abuse controls

* **Atomic rate limiting.** Buckets are bumped with a single
  `INSERT … ON CONFLICT DO UPDATE … RETURNING count`, so concurrent requests
  cannot both read a stale count. Budgets: 30 contributions/hour, 180
  lookups/hour, 30 delta pulls/hour per client address.
* **No shared fallback bucket.** Requests without a client address are keyed by
  a coarse header fingerprint instead of collapsing into one global bucket, and
  they cannot write at all outside development.
* **Anti-poisoning.** A single client address may attach at most 3 distinct
  passwords to one content fingerprint, and an exact re-submission never
  increments `confirm_count`. Both cases answer with the same
  `{ ok: true, stored: false, duplicate: true }` shape so the quota is not an
  oracle.
* **Retention.** Rate-limit and dedup rows older than 48 hours are swept during
  contribution. The cutoff is computed in the same key space the rows are
  stored in (`hour * 10 + type`), so the sweep is exact.
* **No internal leakage.** Unexpected failures log server-side and return a
  generic `500 Internal error`; SQL text, D1 codes and stack frames never reach
  the client.

## Security headers

Every response carries `X-Content-Type-Options: nosniff`, `X-Frame-Options:
DENY`, `Referrer-Policy: no-referrer`, `Permissions-Policy`, and HSTS.
