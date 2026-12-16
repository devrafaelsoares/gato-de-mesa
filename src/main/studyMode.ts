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

/** Browsers on macOS that let another app close their tabs through AppleScript */
export const MAC_BROWSERS = ["Google Chrome", "Brave Browser", "Microsoft Edge", "Chromium", "Vivaldi", "Safari"];

/** The test a tab's URL must pass to be closed: that host or a subdomain of it (see appleScriptTabFilter) */
const appleScriptUrlTest = (domain: string) => `u contains "://${domain}/" or u contains ".${domain}/"`;

/**
 * The AppleScript that closes a site's tabs in every running browser, one line per -e.
 * Tab by tab, from the last to the first so the indexes stay valid: this is the form tried by hand in
 * Chrome on macOS that closed the tab. "every tab of every window whose ..." binds the filter to the
 * windows, which have no URL, so it matched nothing and closed nothing, without any error.
 */
export const macCloseScript = (domain: string): string[] =>
  MAC_BROWSERS.flatMap((app) => [
    `if application "${app}" is running then`,
    `tell application "${app}"`,
    "repeat with w in windows",
    "repeat with i from (count tabs of w) to 1 by -1",
    "set u to URL of tab i of w",
    `if ${appleScriptUrlTest(domain)} then close tab i of w`,
    "end repeat",
    "end repeat",
    "end tell",
    "end if",
  ]);

/**
 * How this system lets the app close a tab, or null where it can't:
 * - macOS: AppleScript closes exactly the tabs on that site, in Chrome-like browsers and Safari;
 * - Windows and Linux on X11 (with xdotool): Ctrl+W, only when the window in front is a browser. The caller
 *   also checks that the blocked tab is the one in front of it: the keys never go to another app.
 * - Wayland (GNOME and others): apps may not touch other apps' windows, so no.
 * Domains come from the user's own list, normalized to [a-z0-9.-]: nothing else ever reaches a command.
 * notAllowed is called on macOS when the system refuses to let the cat control the browser (Automation).
 */
export function tabCloser(
  platform = process.platform,
  env = process.env,
  notAllowed: () => void = () => {},
): ((site: Target) => void) | null {
  if (platform === "darwin") {
    return (site) => {
      const lines = macCloseScript(site.domain);
      execFile("osascript", lines.flatMap((l) => ["-e", l]), (err, _out, stderr) => {
        if (err && automationRefused(String(stderr))) notAllowed();
      });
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

/** osascript's error when macOS does not let this app send Apple Events to the browser (-1743), or
 *  when the browser itself has "Allow JavaScript from Apple Events"-style control turned off (-1744) */
export const automationRefused = (stderr: string) => /-174[34]\b|not authori[sz]ed|não (tem )?autoriza/i.test(stderr);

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
