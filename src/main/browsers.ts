import { spawn } from "node:child_process";
import { existsSync } from "node:fs";
import { homedir } from "node:os";
import { delimiter, join } from "node:path";

export type BrowserId = "chrome" | "chromium" | "brave" | "edge" | "vivaldi" | "firefox";

/** A browser on this computer, and how to open its extensions page */
export interface Browser {
  id: BrowserId;
  name: string;
  /** The page where an unpacked extension is loaded */
  page: string;
  /** Firefox loads the manifest file, temporarily; the others load the folder */
  firefox: boolean;
  /** Program and arguments that open a URL in it */
  run: string[];
}

const PAGES: Record<BrowserId, string> = {
  chrome: "chrome://extensions", chromium: "chrome://extensions", brave: "brave://extensions",
  edge: "edge://extensions", vivaldi: "vivaldi://extensions", firefox: "about:debugging#/runtime/this-firefox",
};
const NAMES: Record<BrowserId, string> = {
  chrome: "Chrome", chromium: "Chromium", brave: "Brave", edge: "Edge", vivaldi: "Vivaldi", firefox: "Firefox",
};

/** Linux: programs on the PATH, then flatpaks (user and system) */
const LINUX: Record<BrowserId, { bins: string[]; flatpak: string }> = {
  brave: { bins: ["brave-browser", "brave"], flatpak: "com.brave.Browser" },
  chrome: { bins: ["google-chrome", "google-chrome-stable"], flatpak: "com.google.Chrome" },
  chromium: { bins: ["chromium", "chromium-browser"], flatpak: "org.chromium.Chromium" },
  edge: { bins: ["microsoft-edge", "microsoft-edge-stable"], flatpak: "com.microsoft.Edge" },
  vivaldi: { bins: ["vivaldi", "vivaldi-stable"], flatpak: "com.vivaldi.Vivaldi" },
  firefox: { bins: ["firefox"], flatpak: "org.mozilla.firefox" },
};
const MAC: Record<BrowserId, string> = {
  brave: "Brave Browser", chrome: "Google Chrome", chromium: "Chromium", edge: "Microsoft Edge", vivaldi: "Vivaldi", firefox: "Firefox",
};
const WIN: Record<BrowserId, string> = {
  brave: "BraveSoftware\\Brave-Browser\\Application\\brave.exe", chrome: "Google\\Chrome\\Application\\chrome.exe",
  chromium: "Chromium\\Application\\chrome.exe", edge: "Microsoft\\Edge\\Application\\msedge.exe",
  vivaldi: "Vivaldi\\Application\\vivaldi.exe", firefox: "Mozilla Firefox\\firefox.exe",
};

const onPath = (bin: string) => (process.env.PATH ?? "").split(delimiter).some((dir) => dir && existsSync(join(dir, bin)));
const make = (id: BrowserId, run: string[]): Browser => ({ id, name: NAMES[id], page: PAGES[id], firefox: id === "firefox", run });

/** The browsers installed here, the ones that can run the extension */
export function installedBrowsers(platform = process.platform): Browser[] {
  const ids = Object.keys(NAMES) as BrowserId[];
  const found: Browser[] = [];
  for (const id of ids) {
    if (platform === "linux") {
      const { bins, flatpak } = LINUX[id];
      const bin = bins.find(onPath);
      if (bin) found.push(make(id, [bin]));
      else if ([join(homedir(), ".local/share/flatpak/app", flatpak), join("/var/lib/flatpak/app", flatpak)].some(existsSync)) {
        found.push(make(id, ["flatpak", "run", flatpak]));
      }
    } else if (platform === "darwin") {
      const app = MAC[id];
      if ([join("/Applications", `${app}.app`), join(homedir(), "Applications", `${app}.app`)].some(existsSync)) found.push(make(id, ["open", "-a", app]));
    } else if (platform === "win32") {
      const roots = [process.env.PROGRAMFILES, process.env["PROGRAMFILES(X86)"], process.env.LOCALAPPDATA].filter((r): r is string => !!r);
      const exe = roots.map((r) => join(r, WIN[id])).find(existsSync);
      if (exe) found.push(make(id, [exe]));
    }
  }
  return found;
}

/** Opens the browser on its extensions page; resolves false when it could not be started */
export function openExtensionsPage(browser: Browser): Promise<boolean> {
  return new Promise((resolve) => {
    const [cmd, ...args] = browser.run;
    try {
      const child = spawn(cmd, [...args, browser.page], { detached: true, stdio: "ignore" });
      child.once("error", () => resolve(false));
      child.once("spawn", () => { child.unref(); resolve(true); });
    } catch {
      resolve(false);
    }
  });
}
