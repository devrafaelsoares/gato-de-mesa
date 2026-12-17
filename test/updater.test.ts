import test from "node:test";
import assert from "node:assert/strict";
import { isNewerVersion, parseSemver, selectReleaseAsset, type ReleaseAsset } from "../src/domain/updater";

test("parseSemver handles v-prefix, plain versions, and pre-releases", () => {
  assert.deepEqual(parseSemver("v1.2.3"), [1, 2, 3]);
  assert.deepEqual(parseSemver("0.1.0"), [0, 1, 0]);
  assert.deepEqual(parseSemver("v2.10.4-rc.1"), [2, 10, 4]);
  assert.equal(parseSemver("invalid"), null);
  assert.equal(parseSemver("1.2"), null);
});

test("isNewerVersion compares major, minor, patch without false positives", () => {
  assert.equal(isNewerVersion("v0.2.0", "0.1.0"), true);
  assert.equal(isNewerVersion("v1.0.0", "0.9.9"), true);
  assert.equal(isNewerVersion("v0.1.1", "0.1.0"), true);
  assert.equal(isNewerVersion("v0.1.0", "0.1.0"), false);
  assert.equal(isNewerVersion("v0.0.9", "0.1.0"), false);
  assert.equal(isNewerVersion("bad", "0.1.0"), false);
});

test("selectReleaseAsset picks the right artifact per platform and arch", () => {
  const assets: ReleaseAsset[] = [
    { name: "GatoDeMesa-Setup.exe", browser_download_url: "https://example.com/win", size: 100 },
    { name: "gato-de-mesa-linux-x64.tar.gz", browser_download_url: "https://example.com/linux", size: 200 },
    { name: "GatoDeMesa-macOS-arm64.dmg", browser_download_url: "https://example.com/mac-arm", size: 300 },
    { name: "GatoDeMesa-macOS-x64.dmg", browser_download_url: "https://example.com/mac-x64", size: 400 },
  ];
  assert.equal(selectReleaseAsset(assets, "darwin", "arm64")?.name, "GatoDeMesa-macOS-arm64.dmg");
  assert.equal(selectReleaseAsset(assets, "darwin", "x64")?.name, "GatoDeMesa-macOS-x64.dmg");
  assert.equal(selectReleaseAsset(assets, "win32", "x64")?.name, "GatoDeMesa-Setup.exe");
  assert.equal(selectReleaseAsset(assets, "linux", "x64")?.name, "gato-de-mesa-linux-x64.tar.gz");
});
