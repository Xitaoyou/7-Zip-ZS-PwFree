# UnlockZip Community Password Vault (Cloudflare Workers + D1)

Privacy-preserving incremental archive password vault powering UnlockZip v3.2+.

## Endpoints
- `GET /api/v1/health` — Service status & vault counts
- `GET /api/v1/lookup?prefix=<6hex>&size=<bytes>` — k-Anonymity prefix lookup
- `GET /api/v1/dict/delta?since=<cursor>&limit=500` — Cursor-based incremental dictionary pull
- `POST /api/v1/contribute` — Opt-in community password contribution (`{ fullHash, fileSize, password }`)
