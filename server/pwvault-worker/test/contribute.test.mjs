import { createHmac } from "node:crypto";
import assert from "node:assert/strict";
import test from "node:test";
import worker from "../src/worker.js";

const secret = "test-key";
const hash = "a".repeat(64);

function contribution(password, signingKey = secret) {
  const timestamp = String(Math.floor(Date.now() / 1000));
  const proof = createHmac("sha256", signingKey)
    .update(`${timestamp}:${hash}:42:${password}`)
    .digest("hex");
  return new Request("https://example.test/api/v1/contribute", {
    method: "POST",
    headers: {
      "CF-Connecting-IP": "192.0.2.1",
      "X-UZ-Ts": timestamp,
      "X-UZ-Sig": proof,
    },
    body: JSON.stringify({ fullHash: hash, fileSize: 42, password }),
  });
}

for (const password of ["fJ8!v2zB#7qM4%xN", "4fc094eb87af4d6ca53baf7917c1ed26"]) {
  test(`skips generated password of length ${password.length} without using D1`, async () => {
    const response = await worker.fetch(contribution(password), {
      CLIENT_HMAC_KEY: secret,
      DB: { prepare: () => assert.fail("skipped contribution reached D1") },
    });
    assert.equal(response.status, 200);
    assert.deepEqual(await response.json(), {
      ok: true, stored: false, skipped: "high_entropy",
    });
  });
}

test("validates the original HMAC before skipping generated passwords", async () => {
  const response = await worker.fetch(contribution("fJ8!v2zB#7qM4%xN", "invalid"), {
    CLIENT_HMAC_KEY: secret,
  });
  assert.equal(response.status, 403);
});

test("an ordinary archive password still uses its upload quota and storage", async () => {
  const calls = [];
  const response = await worker.fetch(contribution("archive2026"), {
    CLIENT_HMAC_KEY: secret,
    DB: {
      prepare(sql) {
        return {
          bind() {
            return { first: async () => {
              calls.push(sql);
              return sql.startsWith("INSERT INTO rate_limits") ? { count: 1 } : null;
            } };
          },
        };
      },
      async batch(statements) {
        assert.equal(statements.length, 5);
        calls.push("batch");
      },
    },
  });
  assert.equal(response.status, 200);
  assert.equal((await response.json()).stored, true);
  assert.match(calls[0], /^INSERT INTO rate_limits/);
  assert.equal(calls.at(-1), "batch");
});
