import { execFile } from "node:child_process";
import { existsSync } from "node:fs";
import { matchUrl, windowName, type Target } from "../domain/focus";
import { openTabUrls } from "../infrastructure/browserTabs";

/**
 * How this system lets the app close a tab, or null where it can't:
 * - macOS: AppleScript closes exactly the tabs on that site, in Chrome-like browsers and Safari;
 * - Windows: brings the window whose title names the site forward and presses Ctrl+W;
 * - Linux on X11 with xdotool: the same;
 * - Wayland (GNOME and others): apps may not touch other apps' windows, so no.
 * Domains come from the user's own list, normalized to [a-z0-9.-]: nothing else ever reaches a command.
 */
export function tabCloser(platform = process.platform, env = process.env): ((site: Target) => void) | null {
  if (platform === "darwin") {
    return (site) => {
      const d = site.domain;
      const lines = ["Google Chrome", "Brave Browser", "Microsoft Edge", "Chromium", "Vivaldi", "Safari"].map((app) =>
        `if application "${app}" is running then tell application "${app}" to close (every tab of every window whose URL contains "${d}")`);
      execFile("osascript", lines.flatMap((l) => ["-e", l]), () => {});
    };
  }
  if (platform === "win32") {
    return (site) => execFile("powershell.exe", ["-NoProfile", "-NonInteractive", "-Command",
      `$w = New-Object -ComObject WScript.Shell; if ($w.AppActivate('${windowName(site)}')) { Start-Sleep -Milliseconds 250; $w.SendKeys('^w') }`], () => {});
  }
  if (platform === "linux" && env.XDG_SESSION_TYPE === "x11" && ["/usr/bin/xdotool", "/usr/local/bin/xdotool"].some(existsSync)) {
    return (site) => execFile("xdotool", ["search", "--onlyvisible", "--name", windowName(site), "windowactivate", "--sync", "key", "--clearmodifiers", "ctrl+w"], () => {});
  }
  return null;
}

const CHECK_EVERY_MS = 2000;

/** Looks at the open tabs every few seconds while study mode is on */
export class StudyWatcher {
  private timer: NodeJS.Timeout | null = null;

  constructor(
    private readonly blocked: () => readonly string[],
    private readonly onFound: (sites: Target[]) => void,
    private readonly onExpired: () => void,
  ) {}

  sync(studyUntil: number | null): void {
    this.stop();
    if (studyUntil === null) return;
    this.timer = setInterval(() => {
      if (studyUntil > 0 && Date.now() > studyUntil) { this.stop(); this.onExpired(); return; }
      let urls: string[] = [];
      try { urls = openTabUrls(); } catch { return; }
      const list = this.blocked();
      const found = new Map<string, Target>();
      for (const url of urls) {
        const t = matchUrl(url, list);
        if (t) found.set(t.domain, t);
      }
      if (found.size) this.onFound([...found.values()]);
    }, CHECK_EVERY_MS);
  }

  stop(): void {
    if (this.timer) clearInterval(this.timer);
    this.timer = null;
  }
}
