import assert from "node:assert/strict";
import { test } from "node:test";
import { DEFAULT_BLOCKED, matchUrl, normalizeDomain } from "../src/domain/focus";

test("a blocked site matches its own host and subdomains only", () => {
  const cases: [string, string | null][] = [
    ["https://x.com/home", "x.com"],
    ["https://mobile.x.com/", "x.com"],
    ["https://www.netflix.com/browse", null],
    ["https://www.dropbox.com/home", null],
    ["https://box.com/", null],
    ["https://www.instagram.com/reels/", "instagram.com"],
    ["https://notinstagram.com/", null],
    ["https://example.com/?next=https://x.com/", null],
    ["chrome://newtab/", null],
  ];
  for (const [url, domain] of cases) assert.equal(matchUrl(url, DEFAULT_BLOCKED)?.domain ?? null, domain, url);
});

test("a typed address becomes a clean domain, or nothing", () => {
  const cases: [string, string | null][] = [
    ["YouTube.com", "youtube.com"],
    ["https://www.netflix.com/browse?x=1", "netflix.com"],
    ["  m.youtube.com  ", "m.youtube.com"],
    ["localhost", null],
    ["not a site", null],
    ["x.com\"; rm -rf ~", null],
    ["", null],
  ];
  for (const [input, out] of cases) assert.equal(normalizeDomain(input), out, input);
});
