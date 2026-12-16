import assert from "node:assert/strict";
import { test } from "node:test";
import { chromiumSession, firefoxSession } from "../src/infrastructure/browserTabs";

/** One SNSS command: u16 size (id + body), u8 id, body */
const command = (id: number, body: Buffer) => {
  const head = Buffer.alloc(3);
  head.writeUInt16LE(body.length + 1, 0);
  head.writeUInt8(id, 2);
  return Buffer.concat([head, body]);
};
const ints = (...v: number[]) => {
  const b = Buffer.alloc(v.length * 4);
  v.forEach((n, i) => b.writeInt32LE(n, i * 4));
  return b;
};
const navigation = (tab: number, index: number, url: string) => {
  const u = Buffer.from(url, "utf8");
  return Buffer.concat([ints(0, tab, index, u.length), u, Buffer.alloc((4 - (u.length % 4)) % 4)]);
};
const snss = (...commands: Buffer[]) => Buffer.concat([Buffer.from("SNSS"), ints(3), ...commands]);

test("a Chromium session replays to its open tabs and the one in front", () => {
  const file = snss(
    command(0, ints(1, 10)), // tab 10 in window 1
    command(2, ints(10, 0)), // at position 0
    command(6, navigation(10, 0, "https://docs.example.com/")),
    command(0, ints(1, 11)),
    command(2, ints(11, 1)),
    command(6, navigation(11, 0, "https://www.instagram.com/")),
    command(0, ints(1, 12)),
    command(6, navigation(12, 0, "https://x.com/")),
    command(16, ints(12)), // tab 12 closed
    command(8, ints(1, 1)), // window 1 shows position 1
    command(20, ints(1)), // window 1 is active
  );
  const s = chromiumSession(file);
  assert.deepEqual(s.urls.sort(), ["https://docs.example.com/", "https://www.instagram.com/"]);
  assert.equal(s.front, "https://www.instagram.com/");
});

test("a damaged or foreign file reads as nothing open", () => {
  assert.deepEqual(chromiumSession(Buffer.from("nope")), { urls: [], front: null });
  assert.deepEqual(chromiumSession(Buffer.concat([snss(), Buffer.from([0xff, 0xff, 0x06])])), { urls: [], front: null });
  assert.deepEqual(firefoxSession(Buffer.from("mozLz40\0")), { urls: [], front: null });
});

/** LZ4 block with only literals (valid LZ4, no back-references), inside Firefox's mozLz40 header */
const mozLz40 = (text: string) => {
  const data = Buffer.from(text, "utf8");
  const parts: number[] = [];
  let n = data.length;
  parts.push(n >= 15 ? 0xf0 : n << 4);
  if (n >= 15) { n -= 15; while (n >= 255) { parts.push(255); n -= 255; } parts.push(n); }
  const size = Buffer.alloc(4);
  size.writeUInt32LE(data.length, 0);
  return Buffer.concat([Buffer.from("mozLz40\0", "latin1"), size, Buffer.from(parts), data]);
};

test("a Firefox recovery file decompresses to its tabs and the selected one", () => {
  const json = JSON.stringify({
    selectedWindow: 1,
    windows: [{ selected: 2, tabs: [
      { entries: [{ url: "https://old.example.com/" }, { url: "https://example.com/" }], index: 2 },
      { entries: [{ url: "https://www.reddit.com/r/all" }], index: 1 },
    ] }],
  });
  const s = firefoxSession(mozLz40(json));
  assert.deepEqual(s.urls, ["https://example.com/", "https://www.reddit.com/r/all"]);
  assert.equal(s.front, "https://www.reddit.com/r/all");
});
