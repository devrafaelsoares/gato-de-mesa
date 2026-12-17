import test from "node:test";
import assert from "node:assert/strict";
import { loadConfig, parseDotEnv } from "../src/main/config";

test("parseDotEnv parses key/value pairs, comments, and quoted values", () => {
  const parsed = parseDotEnv(`
    # comment
    GATO_UPDATE_API_URL="https://example.com/api"
    GATO_RELEASES_URL='https://example.com/releases'
    GATO_UPDATE_STARTUP_DELAY_MS=2000
    INVALID_LINE
  `);
  assert.equal(parsed.GATO_UPDATE_API_URL, "https://example.com/api");
  assert.equal(parsed.GATO_RELEASES_URL, "https://example.com/releases");
  assert.equal(parsed.GATO_UPDATE_STARTUP_DELAY_MS, "2000");
});

test("loadConfig validates URLs and numbers and falls back safely", () => {
  const cfg = loadConfig(
    {
      GATO_UPDATE_API_URL: "not-a-url",
      GATO_RELEASES_URL: "https://custom.example.com/releases",
      GATO_UPDATE_STARTUP_DELAY_MS: "-5",
    },
    [],
  );
  assert.equal(cfg.updateApiUrl, "https://api.github.com/repos/devrafaelsoares/gato-de-mesa/releases/latest");
  assert.equal(cfg.releasesUrl, "https://custom.example.com/releases");
  assert.equal(cfg.updateStartupDelayMs, 4500);
});
