import { BrowserWindow, screen } from "electron";

/** Same as the cat's hold, plus a margin: the pointer is never kept longer than this, whatever happens */
const MAX_GRAB_MS = 4200;
const PAGE = "data:text/html;charset=utf-8," + encodeURIComponent(
  // almost transparent: fully clear windows let clicks fall through on some systems
  "<!doctype html><html><body style='margin:0;height:100vh;cursor:none;background:rgba(0,0,0,0.004)'></body></html>",
);

/**
 * While the cat holds the cursor, a clear layer over every screen hides the pointer and swallows clicks.
 * It never takes the keyboard: any key press lets go, and it always lets go on its own.
 */
export class PointerGrab {
  private layers: BrowserWindow[] = [];
  private timer: ReturnType<typeof setTimeout> | null = null;

  get active(): boolean { return this.layers.length > 0; }

  hold(): void {
    if (this.active) return;
    for (const d of screen.getAllDisplays()) {
      const layer = new BrowserWindow({
        ...d.bounds, frame: false, transparent: true, hasShadow: false, resizable: false, movable: false,
        minimizable: false, maximizable: false, fullscreenable: false, skipTaskbar: true, focusable: false,
        alwaysOnTop: true, show: false, enableLargerThanScreen: true,
        webPreferences: { sandbox: true, contextIsolation: true, nodeIntegration: false },
      });
      layer.setAlwaysOnTop(true, "screen-saver");
      layer.loadURL(PAGE);
      layer.once("ready-to-show", () => { if (!layer.isDestroyed()) layer.showInactive(); });
      this.layers.push(layer);
    }
    this.timer = setTimeout(() => this.release(), MAX_GRAB_MS);
  }

  release(): void {
    if (this.timer) clearTimeout(this.timer);
    this.timer = null;
    for (const layer of this.layers) if (!layer.isDestroyed()) layer.destroy();
    this.layers = [];
  }
}
