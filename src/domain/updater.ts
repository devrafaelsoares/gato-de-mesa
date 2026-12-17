// Pure update logic: semver comparison, release asset selection, and state types.

export type UpdateStatus =
  | "idle"
  | "checking"
  | "up-to-date"
  | "available"
  | "downloading"
  | "installing"
  | "error";

export interface UpdateState {
  currentVersion: string;
  status: UpdateStatus;
  latestVersion?: string;
  releaseUrl?: string;
  downloadUrl?: string;
  assetName?: string;
  assetSize?: number;
  /** Download progress from 0 to 100 */
  progress?: number;
  error?: string;
  lastCheckedAt?: number;
}

export interface ReleaseAsset {
  name: string;
  browser_download_url: string;
  size: number;
}

export interface GitHubRelease {
  tag_name: string;
  html_url: string;
  assets: ReleaseAsset[];
}

export type Semver = readonly [number, number, number];

/** Parses "v1.2.3" or "1.2.3-beta.1" into [major, minor, patch], or null if invalid. */
export function parseSemver(version: string): Semver | null {
  const m = /^v?(\d+)\.(\d+)\.(\d+)(?:[-+].*)?$/i.exec(version.trim());
  if (!m) return null;
  return [Number(m[1]), Number(m[2]), Number(m[3])];
}

/** True when remote is strictly newer than current (ignoring pre-release suffixes on equal base). */
export function isNewerVersion(remote: string, current: string): boolean {
  const r = parseSemver(remote);
  const c = parseSemver(current);
  if (!r || !c) return false;
  for (let i = 0; i < 3; i++) {
    if (r[i] !== c[i]) return r[i] > c[i];
  }
  return false;
}

/** Picks the matching installer/archive asset from a GitHub release for this OS and arch. */
export function selectReleaseAsset(
  assets: readonly ReleaseAsset[],
  platform: NodeJS.Platform,
  arch: string,
): ReleaseAsset | null {
  let targetName: string | null = null;
  if (platform === "darwin") {
    targetName = arch === "arm64" ? "GatoDeMesa-macOS-arm64.dmg" : "GatoDeMesa-macOS-x64.dmg";
  } else if (platform === "win32") {
    targetName = "GatoDeMesa-Setup.exe";
  } else if (platform === "linux") {
    targetName = "gato-de-mesa-linux-x64.tar.gz";
  }
  if (!targetName) return null;
  return assets.find((a) => a.name === targetName) ?? null;
}
