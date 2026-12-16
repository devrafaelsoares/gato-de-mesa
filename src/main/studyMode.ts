import { execFile } from "node:child_process";
import { existsSync } from "node:fs";
import { matchUrl, type Target } from "../domain/focus";
import { openTabUrls } from "../infrastructure/browserTabs";

/** Window classes (Linux) and process names (Windows) of the browsers the cat may press Ctrl+W in */
export const BROWSER_NAMES = ["chrome", "chromium", "brave", "msedge", "microsoft-edge", "firefox", "vivaldi", "opera", "librewolf", "waterfox", "floorp", "zen"];
export const isBrowser = (name: string) => {
  const n = name.trim().toLowerCase();
  return n !== "" && BROWSER_NAMES.some((b) => n.includes(b));
};

/** The AppleScript filter for the tabs on a site: that host or a subdomain of it, never a host that only ends the same way
 *  (x.com must not take netflix.com or dropbox.com with it) */
export const appleScriptTabFilter = (domain: string) => `(URL contains "://${domain}/" or URL contains ".${domain}/")`;

/**
 * How this system lets the app close a tab, or null where it can't:
 * - macOS: AppleScript closes exactly the tabs on that site, in Chrome-like browsers and Safari;
 * - Windows and Linux on X11 (with xdotool): Ctrl+W, only when the window in front is a browser. The caller
 *   also checks that the blocked tab is the one in front of it: the keys never go to another app.
 * - Wayland (GNOME and others): apps may not touch other apps' windows, so no.
 * Domains come from the user's own list, normalized to [a-z0-9.-]: nothing else ever reaches a command.
 */
export function tabCloser(platform = process.platform, env = process.env): ((site: Target) => void) | null {
  if (platform === "darwin") {
    return (site) => {
      const lines = ["Google Chrome", "Brave Browser", "Microsoft Edge", "Chromium", "Vivaldi", "Safari"].map((app) =>
        `if application "${app}" is running then tell application "${app}" to close (every tab of every window whose ${appleScriptTabFilter(site.domain)})`);
      execFile("osascript", lines.flatMap((l) => ["-e", l]), () => {});
    };
  }
  if (platform === "win32") {
    // the foreground window's process must be a browser; nothing is brought forward, so no one else loses the keyboard
    const script = [
      `Add-Type -Namespace Gato -Name Win -MemberDefinition '[DllImport("user32.dll")] public static extern System.IntPtr GetForegroundWindow(); [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(System.IntPtr h, out uint p);'`,
      `$id = 0; [void][Gato.Win]::GetWindowThreadProcessId([Gato.Win]::GetForegroundWindow(), [ref]$id)`,
      `$name = (Get-Process -Id $id -ErrorAction SilentlyContinue).ProcessName`,
      `if ($name -and (@(${BROWSER_NAMES.map((b) => `'${b}'`).join(",")}) | Where-Object { $name.ToLower().Contains($_) })) { (New-Object -ComObject WScript.Shell).SendKeys('^w') }`,
    ].join("; ");
    return () => execFile("powershell.exe", ["-NoProfile", "-NonInteractive", "-Command", script], () => {});
  }
  if (platform === "linux" && env.XDG_SESSION_TYPE === "x11" && ["/usr/bin/xdotool", "/usr/local/bin/xdotool"].some(existsSync)) {
    // the active window, not one searched by title (a title regex like "X" matches almost any window)
    return () => execFile("xdotool", ["getactivewindow", "getwindowclassname"], (err, out) => {
      if (!err && isBrowser(String(out))) execFile("xdotool", ["key", "--clearmodifiers", "ctrl+w"], () => {});
    });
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
