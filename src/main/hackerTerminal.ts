import { BrowserWindow, screen } from "electron";
import { join } from "node:path";
import type { Target } from "../domain/focus";
import { hackerOs, hackerShow, type CloseMode } from "../domain/hacker";
import type { CatInput } from "../domain/types";

const TERMINAL = { width: 560, height: 230 };

/**
 * Runs the "hacker" show for a distracting site: the cat frowns, presses the
 * shortcut that opens this system's terminal, types a command and hits Enter.
 * The terminal is a window drawn by the app; nothing is executed. Returns
 * after how many ms the browser extension should close the tab.
 */
export class HackerTerminal {
  private busyUntil = 0;
  private timers: NodeJS.Timeout[] = [];
  private window: BrowserWindow | null = null;

  constructor(private readonly staticDir: string, private readonly send: (input: CatInput) => void) {}

  /** While the show runs the cat does only its own thing: the user's keys and mouse don't reach it */
  get busy(): boolean { return Date.now() < this.busyUntil; }

  /** `mode` decides what the terminal says; `onClose` runs when the tab should close */
  play(cat: BrowserWindow, site: Target, mode: CloseMode = "extension", onClose?: () => void): number {
    const now = Date.now();
    // a second site while the show runs: the same command "kills" it too
    if (now < this.busyUntil) return Math.max(0, this.busyUntil - now - 1500);
    const show = hackerShow(hackerOs(process.platform), site, mode);
    this.busyUntil = now + show.endAt;

    this.send({ type: "stern", ms: show.endAt + 400 });
    for (const k of show.keys) this.later(k.at, () => this.send({ type: "key", code: k.code, label: k.label, down: k.down }));
    this.later(show.openAt, () => this.open(cat, show));
    if (onClose) this.later(show.closeTabAt, onClose);
    this.later(show.endAt, () => {
      if (this.window && !this.window.isDestroyed()) this.window.close();
      this.window = null;
      this.timers = [];
      this.send({ type: "distraction", site: site.id, name: site.name });
    });
    return show.closeTabAt;
  }

  stop(): void {
    this.timers.forEach(clearTimeout);
    this.timers = [];
    if (this.window && !this.window.isDestroyed()) this.window.close();
    this.window = null;
    this.busyUntil = 0;
  }

  private later(ms: number, fn: () => void): void {
    this.timers.push(setTimeout(fn, ms));
  }

  /** Beside the cat, on the side with room, never off the screen */
  private open(cat: BrowserWindow, show: ReturnType<typeof hackerShow>): void {
    if (cat.isDestroyed()) return;
    if (this.window && !this.window.isDestroyed()) this.window.close();
    const c = cat.getBounds();
    const work = screen.getDisplayMatching(c).workArea;
    const { width, height } = TERMINAL;
    const left = c.x - width - 8;
    const x = left >= work.x ? left : Math.min(c.x + c.width + 8, work.x + work.width - width);
    const y = Math.max(work.y, Math.min(c.y + c.height - height - 20, work.y + work.height - height));
    this.window = new BrowserWindow({
      x, y, width, height, show: false,
      transparent: true, frame: false, resizable: false, movable: false, focusable: false,
      skipTaskbar: true, hasShadow: false, alwaysOnTop: true, backgroundColor: "#00000000",
      webPreferences: { sandbox: true, contextIsolation: true },
    });
    this.window.setAlwaysOnTop(true, "screen-saver");
    this.window.setIgnoreMouseEvents(true);
    this.window.once("ready-to-show", () => this.window?.showInactive());
    this.window.loadFile(join(this.staticDir, "terminal.html"), { hash: encodeURIComponent(JSON.stringify(show)) });
  }
}
