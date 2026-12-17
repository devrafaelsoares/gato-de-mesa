import { existsSync, readFileSync } from "node:fs";
import { build } from "esbuild";

function readBuildEnv() {
  const keys = [
    "GATO_UPDATE_API_URL",
    "GATO_RELEASES_URL",
    "GATO_UPDATE_STARTUP_DELAY_MS",
    "GATO_UPDATE_COOLDOWN_MS",
  ];
  const fileVals = {};
  if (existsSync(".env")) {
    for (const raw of readFileSync(".env", "utf8").split(/\r?\n/)) {
      const line = raw.trim();
      if (!line || line.startsWith("#")) continue;
      const eq = line.indexOf("=");
      if (eq <= 0) continue;
      const k = line.slice(0, eq).trim();
      let v = line.slice(eq + 1).trim();
      if ((v.startsWith('"') && v.endsWith('"')) || (v.startsWith("'") && v.endsWith("'"))) v = v.slice(1, -1);
      fileVals[k] = v;
    }
  }
  const out = {};
  for (const k of keys) {
    const v = process.env[k] ?? fileVals[k];
    if (v !== undefined) out[k] = v;
  }
  return out;
}

const common = { bundle: true, sourcemap: true, logLevel: "info", target: "es2022" };

await Promise.all([
  build({
    ...common,
    entryPoints: ["src/main/main.ts", "src/main/preload.ts"],
    outdir: "dist",
    platform: "node",
    format: "cjs",
    external: ["electron", "uiohook-napi", "dbus-next"],
    define: { __GATO_BUILD_ENV__: JSON.stringify(readBuildEnv()) },
  }),
  build({
    ...common,
    entryPoints: [
      "src/renderer/app.ts",
      "src/renderer/editor.ts",
      "src/renderer/terminal.ts",
      "src/renderer/menu.ts",
      "src/renderer/install.ts",
    ],
    outdir: "dist",
    platform: "browser",
    format: "iife",
  }),
]);
