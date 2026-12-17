// Auto-updater for the Electron app (macOS primary, with safe fallback elsewhere).
// Checks GitHub Releases, downloads with progress, verifies size, swaps the .app bundle on macOS,
// strips quarantine, and relaunches cleanly.

import { execFile } from "node:child_process";
import { createWriteStream, existsSync, mkdirSync, readdirSync, renameSync, rmSync, statSync } from "node:fs";
import { dirname, join } from "node:path";
import { promisify } from "node:util";
import { app, net, shell } from "electron";
import {
  isNewerVersion,
  selectReleaseAsset,
  type GitHubRelease,
  type UpdateState,
} from "../domain/updater";
import type { AppConfig } from "./config";

const execFileAsync = promisify(execFile);

export type UpdaterConfig = Pick<
  AppConfig,
  "updateApiUrl" | "releasesUrl" | "updateStartupDelayMs" | "updateCooldownMs"
>;

export class AppUpdater {
  private state: UpdateState;
  private etag: string | null = null;
  private cachedRelease: GitHubRelease | null = null;
  private busy = false;
  private notifiedVersion: string | null = null;
  private startupTimer: ReturnType<typeof setTimeout> | null = null;

  constructor(
    private readonly config: UpdaterConfig,
    private readonly onChange: (state: UpdateState) => void,
    private readonly onAvailable?: (version: string) => void,
  ) {
    this.state = {
      currentVersion: app.getVersion(),
      status: "idle",
    };
  }

  snapshot(): UpdateState {
    return { ...this.state };
  }

  /** Schedules a quiet startup check so launch stays instant. */
  scheduleStartupCheck(): void {
    if (this.startupTimer) clearTimeout(this.startupTimer);
    this.startupTimer = setTimeout(() => {
      this.startupTimer = null;
      void this.check(false);
    }, this.config.updateStartupDelayMs);
  }

  dispose(): void {
    if (this.startupTimer) {
      clearTimeout(this.startupTimer);
      this.startupTimer = null;
    }
  }

  async check(manual: boolean): Promise<void> {
    if (this.busy) return;
    const now = Date.now();
    if (!manual && this.state.lastCheckedAt && now - this.state.lastCheckedAt < this.config.updateCooldownMs) {
      return;
    }

    this.busy = true;
    this.emit({ status: "checking", error: undefined });

    try {
      const headers: Record<string, string> = {
        Accept: "application/vnd.github+json",
        "User-Agent": `GatoDeMesa/${this.state.currentVersion}`,
      };
      if (this.etag) headers["If-None-Match"] = this.etag;

      const res = await net.fetch(this.config.updateApiUrl, { headers });
      if (res.status === 304 && this.cachedRelease) {
        this.applyRelease(this.cachedRelease, now, manual);
        return;
      }
      if (!res.ok) {
        throw new Error(`GitHub respondeu ${res.status}`);
      }

      const nextEtag = res.headers.get("etag");
      if (nextEtag) this.etag = nextEtag;

      const release = (await res.json()) as GitHubRelease;
      if (!release?.tag_name || !Array.isArray(release.assets)) {
        throw new Error("Resposta de versão inválida");
      }
      this.cachedRelease = release;
      this.applyRelease(release, now, manual);
    } catch (err) {
      const message = err instanceof Error ? err.message : "Falha ao verificar";
      this.emit({
        status: manual ? "error" : "idle",
        error: manual ? `Não foi possível verificar (${message}).` : undefined,
        lastCheckedAt: now,
      });
    } finally {
      this.busy = false;
    }
  }

  private applyRelease(release: GitHubRelease, checkedAt: number, manual: boolean): void {
    const latest = release.tag_name.replace(/^v/i, "");
    if (!isNewerVersion(release.tag_name, this.state.currentVersion)) {
      this.emit({
        status: "up-to-date",
        latestVersion: latest,
        releaseUrl: release.html_url || this.config.releasesUrl,
        downloadUrl: undefined,
        assetName: undefined,
        assetSize: undefined,
        progress: undefined,
        error: undefined,
        lastCheckedAt: checkedAt,
      });
      return;
    }

    const asset = selectReleaseAsset(release.assets, process.platform, process.arch);
    this.emit({
      status: "available",
      latestVersion: latest,
      releaseUrl: release.html_url || this.config.releasesUrl,
      downloadUrl: asset?.browser_download_url,
      assetName: asset?.name,
      assetSize: asset?.size,
      progress: undefined,
      error: undefined,
      lastCheckedAt: checkedAt,
    });

    if (!manual && this.notifiedVersion !== latest) {
      this.notifiedVersion = latest;
      this.onAvailable?.(latest);
    }
  }

  async downloadAndInstall(): Promise<void> {
    if (this.busy) return;
    const { downloadUrl, assetName, assetSize, releaseUrl, latestVersion } = this.state;
    if (!downloadUrl || !assetName) {
      if (releaseUrl) await shell.openExternal(releaseUrl);
      return;
    }

    this.busy = true;
    this.emit({ status: "downloading", progress: 0, error: undefined });

    const dir = join(app.getPath("temp"), "gato-de-mesa-update");
    mkdirSync(dir, { recursive: true });
    const destPath = join(dir, assetName);

    try {
      const res = await net.fetch(downloadUrl, {
        headers: { "User-Agent": `GatoDeMesa/${this.state.currentVersion}` },
      });
      if (!res.ok || !res.body) {
        throw new Error(`Download falhou (${res.status})`);
      }

      const total = Number(res.headers.get("content-length")) || assetSize || 0;
      let received = 0;
      let lastReported = -1;

      const writer = createWriteStream(destPath);
      const reader = res.body.getReader();

      await new Promise<void>((resolve, reject) => {
        writer.on("error", (err) => {
          void reader.cancel().catch(() => {});
          reject(err);
        });
        const pump = async () => {
          try {
            while (true) {
              const { done, value } = await reader.read();
              if (done) {
                writer.end(() => resolve());
                return;
              }
              received += value.byteLength;
              if (!writer.write(value)) {
                await new Promise<void>((r) => writer.once("drain", r));
              }
              if (total > 0) {
                const pct = Math.min(100, Math.round((received / total) * 100));
                if (pct !== lastReported) {
                  lastReported = pct;
                  this.emit({ status: "downloading", progress: pct });
                }
              }
            }
          } catch (err) {
            writer.destroy();
            reject(err);
          } finally {
            reader.releaseLock();
          }
        };
        void pump();
      });

      const actualSize = statSync(destPath).size;
      if (actualSize === 0 || (assetSize && actualSize !== assetSize)) {
        throw new Error("Arquivo baixado incompleto");
      }

      this.emit({ status: "installing", progress: 100 });

      if (process.platform === "darwin" && destPath.endsWith(".dmg")) {
        const installed = await this.installMacDmg(destPath);
        if (installed) {
          app.relaunch();
          app.exit(0);
          return;
        }
      }

      // Fallback: open the downloaded installer/DMG for the user
      const openErr = await shell.openPath(destPath);
      if (openErr) throw new Error(openErr);
      this.emit({ status: "available", progress: undefined });
    } catch (err) {
      rmSync(destPath, { force: true });
      const msg = err instanceof Error ? err.message : "Erro ao atualizar";
      this.emit({
        status: "error",
        progress: undefined,
        error: `Falha ao atualizar para v${latestVersion ?? ""}: ${msg}`,
      });
    } finally {
      this.busy = false;
    }
  }

  openReleasePage(): void {
    void shell.openExternal(this.state.releaseUrl || this.config.releasesUrl);
  }

  /**
   * Mounts the downloaded DMG, replaces the running .app bundle in place if packaged and writable,
   * strips com.apple.quarantine, and unmounts. Returns true if ready to relaunch.
   */
  private async installMacDmg(dmgPath: string): Promise<boolean> {
    if (!app.isPackaged) return false;
    // process.execPath is .../Gato de Mesa.app/Contents/MacOS/Gato de Mesa
    const appBundle = dirname(dirname(dirname(process.execPath)));
    if (!appBundle.endsWith(".app") || !existsSync(appBundle)) return false;

    const parentDir = dirname(appBundle);
    let mountPoint: string | null = null;
    try {
      const { stdout } = await execFileAsync("hdiutil", [
        "attach",
        "-nobrowse",
        "-noverify",
        "-readonly",
        dmgPath,
      ]);
      for (const line of stdout.split("\n")) {
        const idx = line.indexOf("/Volumes/");
        if (idx !== -1) {
          mountPoint = line.slice(idx).trim();
          break;
        }
      }
      if (!mountPoint) return false;

      const entries = readdirSync(mountPoint);
      const appEntry = entries.find((e) => e.endsWith(".app"));
      if (!appEntry) return false;

      const sourceApp = join(mountPoint, appEntry);
      const stagingApp = join(parentDir, `.gato-update-${Date.now()}.app`);
      const backupApp = join(parentDir, `.gato-backup-${Date.now()}.app`);

      try {
        await execFileAsync("ditto", [sourceApp, stagingApp]);
        await execFileAsync("xattr", ["-dr", "com.apple.quarantine", stagingApp]).catch(() => {});
        renameSync(appBundle, backupApp);
        try {
          renameSync(stagingApp, appBundle);
        } catch (swapErr) {
          // Roll back if the final rename fails
          renameSync(backupApp, appBundle);
          throw swapErr;
        }
        rmSync(backupApp, { recursive: true, force: true });
        return true;
      } catch {
        rmSync(stagingApp, { recursive: true, force: true });
        return false;
      }
    } finally {
      if (mountPoint) {
        await execFileAsync("hdiutil", ["detach", mountPoint, "-quiet"]).catch(() => {});
      }
    }
  }

  private emit(patch: Partial<UpdateState>): void {
    this.state = { ...this.state, ...patch };
    this.onChange(this.snapshot());
  }
}
