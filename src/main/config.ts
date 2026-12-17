// Centralized application configuration.
// Precedence: runtime env / .env file -> build-time injected defaults -> hardcoded safe fallbacks.
import { existsSync, readFileSync } from "node:fs";
import { join } from "node:path";

export interface AppConfig {
  readonly updateApiUrl: string;
  readonly releasesUrl: string;
  readonly updateStartupDelayMs: number;
  readonly updateCooldownMs: number;
}

declare const __GATO_BUILD_ENV__: Partial<Record<string, string>> | undefined;

const DEFAULTS: AppConfig = {
  updateApiUrl: "https://api.github.com/repos/devrafaelsoares/gato-de-mesa/releases/latest",
  releasesUrl: "https://github.com/devrafaelsoares/gato-de-mesa/releases/latest",
  updateStartupDelayMs: 4500,
  updateCooldownMs: 6 * 60 * 60 * 1000,
};

/** Parses KEY=VALUE lines from a .env file, ignoring comments and stripping matching quotes. */
export function parseDotEnv(content: string): Record<string, string> {
  const out: Record<string, string> = {};
  for (const rawLine of content.split(/\r?\n/)) {
    const line = rawLine.trim();
    if (!line || line.startsWith("#")) continue;
    const eq = line.indexOf("=");
    if (eq <= 0) continue;
    const key = line.slice(0, eq).trim();
    if (!/^[A-Za-z_][A-Za-z0-9_]*$/.test(key)) continue;
    let val = line.slice(eq + 1).trim();
    if (
      (val.startsWith('"') && val.endsWith('"') && val.length >= 2) ||
      (val.startsWith("'") && val.endsWith("'") && val.length >= 2)
    ) {
      val = val.slice(1, -1);
    }
    out[key] = val;
  }
  return out;
}

function safeUrl(raw: string | undefined, fallback: string): string {
  if (!raw) return fallback;
  try {
    const u = new URL(raw.trim());
    return u.protocol === "https:" || u.protocol === "http:" ? u.toString() : fallback;
  } catch {
    return fallback;
  }
}

function safePositiveInt(raw: string | undefined, fallback: number, min = 1): number {
  if (!raw) return fallback;
  const n = Number(raw.trim());
  return Number.isFinite(n) && n >= min ? Math.floor(n) : fallback;
}

export function loadConfig(
  runtimeEnv: Record<string, string | undefined> = process.env,
  dotEnvPaths: readonly string[] = [join(process.cwd(), ".env")],
): AppConfig {
  const buildEnv = typeof __GATO_BUILD_ENV__ !== "undefined" && __GATO_BUILD_ENV__ ? __GATO_BUILD_ENV__ : {};
  const fileEnv: Record<string, string> = {};
  for (const p of dotEnvPaths) {
    if (existsSync(p)) {
      try {
        Object.assign(fileEnv, parseDotEnv(readFileSync(p, "utf8")));
      } catch {
        // ignore unreadable .env
      }
    }
  }

  const get = (key: string): string | undefined =>
    runtimeEnv[key] ?? fileEnv[key] ?? buildEnv[key];

  return {
    updateApiUrl: safeUrl(get("GATO_UPDATE_API_URL"), DEFAULTS.updateApiUrl),
    releasesUrl: safeUrl(get("GATO_RELEASES_URL"), DEFAULTS.releasesUrl),
    updateStartupDelayMs: safePositiveInt(get("GATO_UPDATE_STARTUP_DELAY_MS"), DEFAULTS.updateStartupDelayMs, 0),
    updateCooldownMs: safePositiveInt(get("GATO_UPDATE_COOLDOWN_MS"), DEFAULTS.updateCooldownMs, 0),
  };
}
