import { existsSync, readdirSync, readFileSync, statSync } from "node:fs";
import { homedir } from "node:os";
import { join } from "node:path";

/**
 * Open tabs, read from the files browsers keep their session in, so the cat
 * can see a distracting tab without any browser extension:
 * - Chromium family (Chrome, Brave, Edge, Chromium, Vivaldi, Opera): the
 *   newest Sessions/Session_* file, a log of "SNSS" commands to replay;
 * - Firefox: sessionstore-backups/recovery.jsonlz4, LZ4-compressed JSON.
 * Browsers write these a few seconds after a change, so this lags a little.
 */

// ---------- Chromium: replay the session command log ----------

const SET_TAB_WINDOW = 0, SET_TAB_INDEX_IN_WINDOW = 2, UPDATE_TAB_NAVIGATION = 6, SET_SELECTED_NAVIGATION_INDEX = 7,
  SET_SELECTED_TAB_IN_INDEX = 8, TAB_CLOSED = 16, WINDOW_CLOSED = 17, SET_ACTIVE_WINDOW = 20;

interface Tab { window: number; navs: Map<number, string>; selected: number | null; lastIndex: number; position: number }

/** What a browser has open: every tab's URL, and the one in front in its active window */
export interface BrowserSession { urls: string[]; front: string | null }

/** URLs of the tabs still open at the end of a Chromium session file */
export function chromiumOpenUrls(file: Buffer): string[] {
  return chromiumSession(file).urls;
}

/** Replays a Chromium session file: open tabs, and the tab in front of the last active window */
export function chromiumSession(file: Buffer): BrowserSession {
  if (file.length < 8 || file.toString("latin1", 0, 4) !== "SNSS") return { urls: [], front: null };
  const selectedIndex = new Map<number, number>();
  let activeWindow = -1;
  const tabs = new Map<number, Tab>();
  const tab = (id: number): Tab => {
    let t = tabs.get(id);
    if (!t) tabs.set(id, (t = { window: -1, navs: new Map(), selected: null, lastIndex: 0, position: -1 }));
    return t;
  };
  let at = 8;
  while (at + 3 <= file.length) {
    const size = file.readUInt16LE(at);
    if (size < 1 || at + 2 + size > file.length) break;
    const id = file.readUInt8(at + 2);
    const body = file.subarray(at + 3, at + 2 + size);
    at += 2 + size;
    try {
      if (id === SET_TAB_WINDOW && body.length >= 8) tab(body.readInt32LE(4)).window = body.readInt32LE(0);
      else if (id === SET_SELECTED_NAVIGATION_INDEX && body.length >= 8) tab(body.readInt32LE(0)).selected = body.readInt32LE(4);
      else if (id === SET_TAB_INDEX_IN_WINDOW && body.length >= 8) tab(body.readInt32LE(0)).position = body.readInt32LE(4);
      else if (id === SET_SELECTED_TAB_IN_INDEX && body.length >= 8) selectedIndex.set(body.readInt32LE(0), body.readInt32LE(4));
      else if (id === SET_ACTIVE_WINDOW && body.length >= 4) activeWindow = body.readInt32LE(0);
      else if (id === TAB_CLOSED && body.length >= 4) tabs.delete(body.readInt32LE(0));
      else if (id === WINDOW_CLOSED && body.length >= 4) {
        const w = body.readInt32LE(0);
        for (const [k, t] of tabs) if (t.window === w) tabs.delete(k);
      } else if (id === UPDATE_TAB_NAVIGATION && body.length >= 16) {
        // a pickle: payload size, tab id, navigation index, then the URL as length + bytes
        const tabId = body.readInt32LE(4), index = body.readInt32LE(8), len = body.readInt32LE(12);
        if (len > 0 && 16 + len <= body.length) {
          const t = tab(tabId);
          t.navs.set(index, body.toString("utf8", 16, 16 + len));
          t.lastIndex = index;
        }
      }
    } catch { /* a damaged command: skip it */ }
  }
  const urls: string[] = [];
  const current = (t: Tab) => t.navs.get(t.selected ?? t.lastIndex) ?? t.navs.get(t.lastIndex);
  for (const t of tabs.values()) {
    const url = current(t);
    if (url) urls.push(url);
  }
  const window = activeWindow !== -1 ? activeWindow : [...tabs.values()].at(-1)?.window ?? -1;
  const frontTab = [...tabs.values()].find((t) => t.window === window && t.position === selectedIndex.get(window));
  return { urls, front: frontTab ? current(frontTab) ?? null : null };
}

// ---------- Firefox: LZ4 block inside "mozLz40" ----------

function lz4Block(src: Buffer, size: number): Buffer {
  const out = Buffer.alloc(size);
  let i = 0, o = 0;
  while (i < src.length) {
    const token = src[i++];
    let lit = token >> 4;
    if (lit === 15) { let b; do { b = src[i++]; lit += b; } while (b === 255); }
    src.copy(out, o, i, i + lit); i += lit; o += lit;
    if (i >= src.length) break;
    const offset = src[i] | (src[i + 1] << 8); i += 2;
    let match = (token & 15) + 4;
    if ((token & 15) === 15) { let b; do { b = src[i++]; match += b; } while (b === 255); }
    for (let k = 0; k < match; k++, o++) out[o] = out[o - offset];
  }
  return out.subarray(0, o);
}

/** URLs of the tabs open in a Firefox recovery.jsonlz4 file */
export function firefoxOpenUrls(file: Buffer): string[] {
  return firefoxSession(file).urls;
}

export function firefoxSession(file: Buffer): BrowserSession {
  if (file.length < 12 || file.toString("latin1", 0, 8) !== "mozLz40\0") return { urls: [], front: null };
  const json = JSON.parse(lz4Block(file.subarray(12), file.readUInt32LE(8)).toString("utf8")) as {
    selectedWindow?: number;
    windows?: { selected?: number; tabs?: { entries?: { url?: string }[]; index?: number }[] }[];
  };
  const urls: string[] = [];
  const urlOf = (t: { entries?: { url?: string }[]; index?: number }) => { const e = t.entries ?? []; return e[(t.index ?? e.length) - 1]?.url; };
  for (const w of json.windows ?? []) for (const t of w.tabs ?? []) {
    const url = urlOf(t);
    if (url) urls.push(url);
  }
  const w = json.windows?.[(json.selectedWindow ?? 1) - 1];
  const t = w?.tabs?.[(w.selected ?? 1) - 1];
  return { urls, front: (t && urlOf(t)) ?? null };
}

// ---------- where the files are ----------

const CHROMIUM_DIRS: Record<string, string[]> = {
  linux: [".config/google-chrome", ".config/chromium", ".config/BraveSoftware/Brave-Browser", ".config/microsoft-edge", ".config/vivaldi", ".config/opera",
    ".var/app/com.brave.Browser/config/BraveSoftware/Brave-Browser", ".var/app/com.google.Chrome/config/google-chrome", ".var/app/org.chromium.Chromium/config/chromium", ".var/app/com.microsoft.Edge/config/microsoft-edge"],
  darwin: ["Library/Application Support/Google/Chrome", "Library/Application Support/BraveSoftware/Brave-Browser", "Library/Application Support/Microsoft Edge", "Library/Application Support/Chromium", "Library/Application Support/Vivaldi"],
  win32: ["AppData/Local/Google/Chrome/User Data", "AppData/Local/BraveSoftware/Brave-Browser/User Data", "AppData/Local/Microsoft/Edge/User Data", "AppData/Local/Chromium/User Data", "AppData/Local/Vivaldi/User Data"],
};
const FIREFOX_DIRS: Record<string, string[]> = {
  linux: [".mozilla/firefox", ".var/app/org.mozilla.firefox/.mozilla/firefox", "snap/firefox/common/.mozilla/firefox"],
  darwin: ["Library/Application Support/Firefox/Profiles"],
  win32: ["AppData/Roaming/Mozilla/Firefox/Profiles"],
};

/** Only a session written in the last day counts: older ones are browsers not running */
const FRESH_MS = 24 * 60 * 60 * 1000;

const dirs = (base: string) => { try { return readdirSync(base, { withFileTypes: true }).filter((d) => d.isDirectory()).map((d) => join(base, d.name)); } catch { return []; } };

/** A browser session found on disk, and when the browser last wrote it */
export interface FoundSession extends BrowserSession { writtenAt: number }

/** Parsed sessions by file: one is read again only once the browser rewrote it (they can be several MB) */
const parsed = new Map<string, { m: number; session: BrowserSession }>();
function cached(file: string, m: number, parse: (bytes: Buffer) => BrowserSession): BrowserSession {
  const hit = parsed.get(file);
  if (hit && hit.m === m) return hit.session;
  const session = parse(readFileSync(file));
  if (parsed.size >= 16) parsed.clear();
  parsed.set(file, { m, session });
  return session;
}

/** The sessions of the browsers found on this computer, written in the last day */
export function browserSessions(platform = process.platform, home = homedir(), now = Date.now()): FoundSession[] {
  const found: FoundSession[] = [];
  for (const rel of CHROMIUM_DIRS[platform] ?? []) {
    for (const profile of dirs(join(home, rel))) {
      const sessions = join(profile, "Sessions");
      if (!existsSync(sessions)) continue;
      const newest = readdirSync(sessions).filter((f) => f.startsWith("Session_"))
        .map((f) => ({ f: join(sessions, f), m: statSync(join(sessions, f)).mtimeMs }))
        .sort((a, b) => b.m - a.m)[0];
      if (newest && now - newest.m < FRESH_MS) try { found.push({ ...cached(newest.f, newest.m, chromiumSession), writtenAt: newest.m }); } catch { /* being written */ }
    }
  }
  for (const rel of FIREFOX_DIRS[platform] ?? []) {
    for (const profile of dirs(join(home, rel))) {
      const file = join(profile, "sessionstore-backups", "recovery.jsonlz4");
      try {
        const m = statSync(file).mtimeMs;
        if (now - m < FRESH_MS) found.push({ ...cached(file, m, firefoxSession), writtenAt: m });
      } catch { /* no such profile, or being written */ }
    }
  }
  return found;
}

/** Every URL open right now in the browsers found on this computer */
export function openTabUrls(platform = process.platform, home = homedir(), now = Date.now()): string[] {
  return browserSessions(platform, home, now).flatMap((s) => s.urls);
}
