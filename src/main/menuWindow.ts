import { BrowserWindow, screen } from "electron";
import { join } from "node:path";

const WIDTH = 330;
const GAP = 8;

/** The cat's settings menu: a small window beside the cat that closes when you click elsewhere */
export class MenuWindow {
    private win: BrowserWindow | null = null;

    constructor(
        private readonly staticDir: string,
        private readonly preload: string,
    ) {}

    get window(): BrowserWindow | null {
        return this.win && !this.win.isDestroyed() ? this.win : null;
    }

    toggle(beside: Electron.Rectangle): void {
        if (this.window) return this.close();
        const work = screen.getDisplayMatching(beside).workArea;
        const height = 420;
        // beside the cat, on whichever side has room, bottom-aligned with it
        const left = beside.x - WIDTH - GAP >= work.x;
        const x = left
            ? beside.x - WIDTH - GAP
            : Math.min(beside.x + beside.width + GAP, work.x + work.width - WIDTH);
        const y = Math.max(
            work.y,
            Math.min(beside.y + beside.height - height, work.y + work.height - height),
        );
        const win = new BrowserWindow({
            x,
            y,
            width: WIDTH,
            height,
            frame: false,
            transparent: true,
            resizable: false,
            maximizable: false,
            minimizable: false,
            fullscreenable: false,
            skipTaskbar: true,
            hasShadow: false,
            alwaysOnTop: true,
            show: false,
            backgroundColor: "#00000000",
            title: "Gato de Mesa",
            webPreferences: { preload: this.preload, sandbox: false },
        });
        win.setAlwaysOnTop(true, "pop-up-menu");
        win.loadFile(join(this.staticDir, "menu.html"));
        let shownAt = Infinity;
        win.once("ready-to-show", () => {
            win.show();
            win.focus();
            shownAt = Date.now();
        });
        // like a native menu: clicking anywhere else closes it (some desktops blur a window right as it
        // appears; that first blur is ignored)
        win.on("blur", () => {
            if (Date.now() - shownAt > 400) this.close();
        });
        win.on("closed", () => {
            if (this.win === win) this.win = null;
        });
        this.win = win;
    }

    /** The panel tells its height; the window grows or shrinks to it, keeping its bottom edge */
    fit(height: number): void {
        const win = this.window;
        if (!win) return;
        const b = win.getBounds();
        const work = screen.getDisplayMatching(b).workArea;
        const maxH = Math.max(240, work.height - 16);
        const h = Math.min(Math.max(160, Math.round(height)), maxH);
        const y = Math.max(work.y + 8, Math.min(b.y + b.height - h, work.y + work.height - h - 8));
        if (h === b.height && y === b.y) return;
        // Non-resizable windows refuse programmatic resizes on Linux/XWayland window managers
        win.setResizable(true);
        win.setBounds({ x: b.x, y, width: b.width, height: h });
        win.setResizable(false);
    }

    send(channel: string, payload: unknown): void {
        this.window?.webContents.send(channel, payload);
    }

    close(): void {
        const win = this.window;
        this.win = null;
        if (win) win.close();
    }
}
