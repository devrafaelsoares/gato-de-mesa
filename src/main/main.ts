import { app, BrowserWindow, clipboard, dialog, ipcMain, Menu, screen, shell, systemPreferences } from "electron";
import { execFile } from "node:child_process";
import { cpSync, existsSync } from "node:fs";
import { join } from "node:path";
import { InputRelay } from "../application/inputRelay";
import type { InputSource, Rect } from "../application/ports";
import { allSkins, ASPECT, DEFAULT_DEVICES, DEFAULT_SETTINGS, resolveSkin, SIZES } from "../domain/catalog";
import type { CatInput, CatView, Devices, Settings, Skin } from "../domain/types";
import { FocusBridge } from "../infrastructure/focusBridge";
import { HackerTerminal } from "./hackerTerminal";
import { PointerGrab } from "./pointerGrab";
import { StudyWatcher, tabCloser } from "./studyMode";
import { KeyboardPortal } from "../infrastructure/keyboardPortal";
import {
    DEFAULT_BLOCKED,
    matchUrl,
    MAX_BLOCKED,
    normalizeDomain,
    targetOf,
    type Distraction,
    type Target,
} from "../domain/focus";
import { DOMAINS } from "../domain/hacker";
import { browserSessions } from "../infrastructure/browserTabs";
import { HookInput } from "../infrastructure/hookInput";
import { JsonSettingsStore } from "../infrastructure/jsonSettingsStore";
import { LinuxEvdevInput } from "../infrastructure/linuxEvdevInput";
import { MenuWindow } from "./menuWindow";
import { installedBrowsers, openExtensionsPage } from "./browsers";
import type { PanelAction, PanelModel } from "../ui/panel";
import { loadConfig } from "./config";
import { AppUpdater } from "./updater";

// GNOME/Wayland ignores "always on top" for native Wayland windows; under
// XWayland it is honoured, and transparency needs ARGB visuals.
if (process.platform === "linux") {
    app.commandLine.appendSwitch("ozone-platform", "x11");
    app.commandLine.appendSwitch("enable-transparent-visuals");
}

// One cat at a time: a second launch calls the running cat back to the monitor the pointer is on
if (!app.requestSingleInstanceLock()) app.quit();
app.on("second-instance", () => {
    if (!cat || cat.isDestroyed()) return;
    const at = homeSpot();
    cat.setPosition(at.x, at.y);
    cat.showInactive();
    update({ position: at });
});

const STATIC = join(__dirname, "..", "static");
const store = new JsonSettingsStore(join(app.getPath("userData"), "settings.json"));
let settings: Settings = sanitize(store.load());

/** The settings file can be edited by hand: domains go into commands, so only clean ones are kept */
function sanitize(loaded: Settings): Settings {
    const raw: unknown = loaded.blockedSites;
    const list = Array.isArray(raw)
        ? raw
              .map((d) => (typeof d === "string" ? normalizeDomain(d) : null))
              .filter((d): d is string => d !== null)
        : [...DEFAULT_BLOCKED];
    // a value typed by hand that the app does not know falls back to the default instead of breaking the start
    const size = typeof loaded.size === "string" && Object.hasOwn(SIZES, loaded.size) ? loaded.size : DEFAULT_SETTINGS.size;
    const position =
        loaded.position && Number.isFinite(loaded.position.x) && Number.isFinite(loaded.position.y) ? loaded.position : undefined;
    return { ...loaded, size, position, blockedSites: [...new Set(list)].slice(0, MAX_BLOCKED) };
}
let cat: BrowserWindow;
let editor: BrowserWindow | null = null;
let relay: InputRelay;
let devices: Devices = DEFAULT_DEVICES;
// The browser extension tells the cat when it closed a distracting site
const tellCat = (input: CatInput) => {
    if (cat && !cat.isDestroyed()) cat.webContents.send("input", input);
};
const hacker = new HackerTerminal(STATIC, tellCat);
const grab = new PointerGrab();
const menu = new MenuWindow(STATIC, join(__dirname, "preload.js"));
// a distracting tab: the cat "hacks" it closed from a terminal; in privacy mode it only scolds
const focusBridge = new FocusBridge(
    (site, domain) => {
        const target = reported(site, domain);
        if (!cat || cat.isDestroyed() || settings.privacy) {
            tellCat({ type: "distraction", site: target.id, name: target.name });
            return 0;
        }
        countClosed();
        return hacker.play(cat, target);
    },
    () => {
        const was = extensionConnected();
        extensionSeen = Date.now();
        if (!was) extensionChanged();
        return studyActive();
    },
    () => settings.blockedSites,
);
/**
 * What the extension reported, as the cat will name it. A domain is only trusted when it is on the
 * user's own list; otherwise the known site's name, or just "Site": text from the network is never shown.
 */
function reported(site: Distraction, domain?: string): Target {
    const d = domain ? normalizeDomain(domain) : null;
    if (d && matchUrl(`https://${d}/`, settings.blockedSites)) return targetOf(d);
    const listed = settings.blockedSites
        .map(targetOf)
        .find((t) => t.id === site && site !== "other");
    return (
        listed ??
        (site === "other" ? { id: "other", domain: "site", name: "Site" } : targetOf(DOMAINS[site]))
    );
}
/** The extension asks every 30 s; a minute and a half of silence means it is gone (or the browser closed) */
const extensionConnected = () => Date.now() - extensionSeen < 90_000;
let extensionWasConnected = false;
function extensionChanged(): void {
    extensionWasConnected = extensionConnected();
    installer?.webContents.send("install:status", extensionWasConnected);
    menu.send("menu:model", menuModel());
}
setInterval(() => {
    if (extensionConnected() !== extensionWasConnected) extensionChanged();
}, 15_000);
/** The extension asks about study mode every 30 s: when it is around, it is the one that closes tabs */
let extensionSeen = 0;
const studyActive = () =>
    settings.studyUntil !== null && (settings.studyUntil === 0 || settings.studyUntil > Date.now());
// study mode without the extension: the app reads the browsers' open tabs itself
const closeTab = tabCloser(process.platform, process.env, () => void tellAutomation());
/** macOS asks only once whether the cat may control the browser; after a "no" it stays quiet */
let toldAutomation = 0;
async function tellAutomation(): Promise<void> {
    if (Date.now() - toldAutomation < 10 * 60_000) return;
    toldAutomation = Date.now();
    app.focus({ steal: true });
    const { response } = await dialog.showMessageBox({
        type: "info",
        message: "O Mac não deixou o gato fechar a aba",
        detail:
            "Para o modo estudo fechar as abas, o gato precisa de permissão para controlar o navegador.\n\n" +
            "Clique em Perguntar de novo: na próxima aba bloqueada o Mac mostra o pedido, e aí é só clicar em OK. " +
            "Ou ligue o navegador embaixo do Gato de Mesa em Ajustes do Sistema, Privacidade e Segurança, Automação.",
        buttons: ["Perguntar de novo", "Abrir Automação", "Depois"],
        defaultId: 0,
        cancelId: 2,
    });
    if (response === 0) {
        // forgets the earlier "no" for this app only, so the system asks again next time
        execFile("tccutil", ["reset", "AppleEvents", "dev.soares.gatodemesa"], () => {});
        toldAutomation = 0;
    }
    if (response === 1) void shell.openExternal("x-apple.systempreferences:com.apple.preference.security?Privacy_Automation");
}
const NAG_EVERY_MS = 25_000;
let lastNag = 0;
// on Wayland, with the user's permission, the cat presses Ctrl+W itself through the system
const usePortal = process.platform === "linux" && process.env.XDG_SESSION_TYPE === "wayland";
const portal = new KeyboardPortal();
/** The tab in front of a browser the user touched in the last seconds, if it is on that site */
const FRONT_FRESH_MS = 30_000;
/** One of the cat's own windows has the keyboard: a Ctrl+W now would land on the cat, not the browser */
const catHasFocus = () => BrowserWindow.getFocusedWindow() !== null;
/** A blocked site on the tab in front of a browser the user touched in the last seconds */
const blockedInFront = (): Target | undefined => {
    try {
        for (const s of browserSessions()) {
            if (s.front === null || Date.now() - s.writtenAt >= FRONT_FRESH_MS) continue;
            const t = matchUrl(s.front, settings.blockedSites);
            if (t) return t;
        }
    } catch { /* being written */ }
    return undefined;
};
const siteInFront = (site: Target) => blockedInFront()?.domain === site.domain;
/**
 * The browser writes a closed tab down a few seconds late: until it has, the tab just closed still
 * reads as open (and in front), and the cat would start a show for a tab that is gone
 */
const CLOSE_SETTLES_MS = 8000;
let pressedAt = 0;
const browserCaughtUp = () => {
    try {
        return browserSessions().some((s) => s.writtenAt > pressedAt);
    } catch {
        return false;
    }
};
/** Right before pressing: whatever blocked site is in front now (the user may have switched to another blocked tab) */
const pressCtrlW = (press: () => void) => {
    if (!blockedInFront() || catHasFocus()) return;
    press();
    pressedAt = Date.now();
    countClosed();
};
const study = new StudyWatcher(
    () => settings.blockedSites,
    (sites) => {
        if (!cat || cat.isDestroyed() || settings.privacy || hacker.busy) return;
        // the extension is installed: it closes the tab itself and starts the show through the bridge
        if (Date.now() - extensionSeen < 75_000) return;
        if (Date.now() - pressedAt < CLOSE_SETTLES_MS && !browserCaughtUp()) return;
        const front = sites.find(siteInFront);
        // the cat only acts on the tab the person is looking at: tabs in the back are left alone
        // until they come to the front
        if (front === undefined) return;
        // a social tab just came to the front and the cat can close it: act right away;
        // otherwise (no way to close it) only nag now and then
        const canActNow =
            !catHasFocus() &&
            (closeTab !== null || (usePortal && portal.ready));
        if (!canActNow && Date.now() - lastNag < NAG_EVERY_MS) return;
        lastNag = Date.now();
        const site = front;
        // Ctrl+W lands on whatever is in front: only with the blocked tab in front of a browser and the
        // keyboard not on the cat, checked again right before pressing
        if (closeTab) {
            if (!siteInFront(site) || catHasFocus()) return;
            return void hacker.play(cat, site, "keyboard", () => pressCtrlW(() => closeTab(blockedInFront() ?? site)));
        }
        if (usePortal && portal.ready) {
            if (!siteInFront(site) || catHasFocus()) return;
            // checked again right before pressing: the tab must still be in front and the keyboard not on the cat
            return void hacker.play(cat, site, "keyboard", () => pressCtrlW(() => void portal.closeTabInFront().catch(() => {})));
        }
        hacker.play(cat, site, "system");
    },
    () => endStudyBlock(),
);

const today = () => new Date().toLocaleDateString("sv");
const closedToday = () => (settings.closedDay === today() ? settings.closedCount : 0);
function countClosed(): void {
    update({ closedDay: today(), closedCount: closedToday() + 1 });
}
const plural = (n: number, one: string, many: string) => `${n} ${n === 1 ? one : many}`;

/** End of a timed block: a little dance with the day's score, then a coffee break */
let breakTimer: ReturnType<typeof setTimeout> | null = null;
function endStudyBlock(): void {
    const length = settings.studyLength;
    update({ studyUntil: null });
    if (!length) return;
    const n = closedToday();
    tellCat({ type: "celebrate", ms: 3200 });
    tellCat({
        type: "say",
        text:
            n > 0
                ? `hoje: ${plural(n, "distração derrotada", "distrações derrotadas")} 🏆`
                : "bloco concluído! 🏆",
    });
    const pause = length >= 50 * 60_000 ? 10 : 5;
    breakTimer = setTimeout(() => {
        breakTimer = null;
        update({ breakUntil: Date.now() + pause * 60_000 });
        startBreak();
        tellCat({ type: "say", text: `pausa de ${pause} min ☕` });
    }, 3400);
}

/** Shows the mug for what is left of the break, then calls the user back */
function startBreak(): void {
    if (breakTimer) clearTimeout(breakTimer);
    breakTimer = null;
    if (settings.breakUntil === null) return void tellCat({ type: "break", ms: 0 });
    const left = settings.breakUntil - Date.now();
    if (left <= 0) return backToStudy();
    tellCat({ type: "break", ms: left });
    breakTimer = setTimeout(backToStudy, left);
}

function backToStudy(): void {
    breakTimer = null;
    const length = settings.studyLength;
    update({ breakUntil: null, studyUntil: length ? Date.now() + length : null });
    tellCat({ type: "break", ms: 0 });
    if (!length) return;
    tellCat({ type: "stern", ms: 1400 });
    tellCat({ type: "say", text: "volta pro estudo! 📚" });
}

/** Explains what the cat will do, then lets the system ask for the keyboard permission */
async function askKeyControl(): Promise<void> {
    const { response } = await dialog.showMessageBox({
        type: "question",
        title: "Gato de Mesa",
        message: "Posso fechar as abas de redes sociais para você?",
        detail:
            "No modo estudo, quando a aba de uma rede social estiver na frente no navegador, eu aviso no terminal e aperto Ctrl+W para fechá-la. " +
            "Só faço isso no modo estudo e só com a aba dessas redes na frente.\n\n" +
            "O sistema vai pedir sua permissão para eu usar o teclado. Você pode tirar essa permissão quando quiser pelo menu do gato, em Modo estudo.",
        buttons: ["Permitir", "Agora não"],
        defaultId: 0,
        cancelId: 1,
        noLink: true,
    });
    if (response !== 0) return update({ keyControl: "denied" });
    update({ keyControl: "granted" });
    await startPortal();
}

/** Opens the keyboard session; the system dialog only shows when it has no saved answer */
async function startPortal(): Promise<void> {
    if (!usePortal || settings.keyControl !== "granted" || portal.ready) return;
    try {
        const token = await portal.start(settings.keyToken);
        if (token !== settings.keyToken) update({ keyToken: token });
    } catch (e) {
        if (e instanceof Error && e.message === "recusado")
            update({ keyControl: "denied", keyToken: null });
    }
}

function toggleKeyControl(): void {
    if (settings.keyControl === "granted") {
        portal.stop();
        update({ keyControl: "denied", keyToken: null });
    } else askKeyControl();
}

/** Turning study mode on: first time on Wayland, ask; otherwise get the keyboard ready */
function studyChanged(): void {
    lastNag = 0;
    // a new block (or turning it off) cancels a break that was about to start or still running
    if (settings.studyUntil !== null && breakTimer) {
        clearTimeout(breakTimer);
        breakTimer = null;
    }
    study.sync(settings.studyUntil);
    if (settings.studyUntil === null || !usePortal) return;
    if (settings.keyControl === "ask") askKeyControl();
    else startPortal();
}
const syncFocusBridge = () => (settings.focusGuard ? focusBridge.start() : focusBridge.stop());

const view = (): CatView => ({ settings, skin: resolveSkin(settings), devices });

function update(patch: Partial<Settings>): void {
    const resized = patch.size && patch.size !== settings.size;
    settings = { ...settings, ...patch };
    store.save(settings);
    if (resized) resize();
    if ("focusGuard" in patch) syncFocusBridge();
    if ("studyUntil" in patch) studyChanged();
    if ("breakUntil" in patch && patch.breakUntil === null && breakTimer) {
        clearTimeout(breakTimer);
        breakTimer = null;
        tellCat({ type: "break", ms: 0 });
    }
    cat.webContents.send("view", view());
    menu.send("menu:model", menuModel());
}

function catSize(): { width: number; height: number } {
    const width = SIZES[settings.size].width;
    return { width, height: Math.round(width * ASPECT) };
}

function resize(): void {
    // Non-resizable windows refuse programmatic resizes on some window managers
    cat.setResizable(true);
    cat.setContentSize(catSize().width, catSize().height);
    cat.setResizable(false);
}

function desktop(): Rect {
    const areas = screen.getAllDisplays().map((d) => d.bounds);
    const x = Math.min(...areas.map((a) => a.x));
    const y = Math.min(...areas.map((a) => a.y));
    return {
        x,
        y,
        width: Math.max(...areas.map((a) => a.x + a.width)) - x,
        height: Math.max(...areas.map((a) => a.y + a.height)) - y,
    };
}

/**
 * The saved place, if the cat would still be seen there: a monitor that was unplugged would leave it
 * off screen, and with no taskbar button it could then be neither reached nor closed
 */
function onScreen(p: { x: number; y: number } | undefined): { x: number; y: number } | null {
    if (!p) return null;
    const { width, height } = catSize();
    const cx = p.x + width / 2, cy = p.y + height / 2;
    return screen
        .getAllDisplays()
        .some(({ workArea: a }) => cx >= a.x && cx <= a.x + a.width && cy >= a.y && cy <= a.y + a.height)
        ? p
        : null;
}

/** Bottom-right of the monitor the user is looking at (where the pointer is) */
function homeSpot(): { x: number; y: number } {
    const work = screen.getDisplayNearestPoint(screen.getCursorScreenPoint()).workArea;
    const { width, height } = catSize();
    return { x: work.x + work.width - width - 40, y: work.y + work.height - height - 20 };
}

function createCat(): void {
    const { width, height } = catSize();
    const at = onScreen(settings.position) ?? homeSpot();
    cat = new BrowserWindow({
        width,
        height,
        x: at.x,
        y: at.y,
        transparent: true,
        frame: false,
        resizable: false,
        maximizable: false,
        fullscreenable: false,
        // clicking or dragging the cat never takes the keyboard away from what you are using
        focusable: false,
        skipTaskbar: true,
        hasShadow: false,
        alwaysOnTop: true,
        backgroundColor: "#00000000",
        webPreferences: {
            preload: join(__dirname, "preload.js"),
            autoplayPolicy: "no-user-gesture-required",
        },
    });
    cat.setAlwaysOnTop(true, "screen-saver");
    cat.setVisibleOnAllWorkspaces(true);
    // GNOME only honours skip-taskbar once the window is mapped
    cat.once("show", () => cat.setSkipTaskbar(true));
    cat.loadFile(join(STATIC, "index.html"));
    // only "Sair" ends the cat: no shortcut or stray key closes its window
    cat.on("close", (e) => {
        if (!quitting) e.preventDefault();
    });
    snapshotIfRequested();
}

/** Dev aid: CAT_SNAPSHOT=file.png saves what the window draws, then quits */
function snapshotIfRequested(): void {
    const file = process.env.CAT_SNAPSHOT;
    if (!file) return;
    cat.webContents.once("did-finish-load", () =>
        setTimeout(async () => {
            const { writeFileSync } = await import("node:fs");
            writeFileSync(file, (await cat.webContents.capturePage()).toPNG());
            app.quit();
        }, 1200),
    );
}

function openEditor(): void {
    if (editor) return editor.focus();
    editor = new BrowserWindow({
        width: 620,
        height: 520,
        title: "Criar pelagem",
        autoHideMenuBar: true,
        backgroundColor: "#f6f1e8",
        webPreferences: { preload: join(__dirname, "preload.js") },
    });
    editor.loadFile(join(STATIC, "editor.html"));
    editor.on("closed", () => (editor = null));
}

/** macOS: the cat cannot see the keyboard until Accessibility is allowed for this copy of the app */
async function tellAccessibility(): Promise<void> {
    // the cat has no Dock icon, so bring the app forward or the message opens behind other windows
    app.focus({ steal: true });
    const { response } = await dialog.showMessageBox({
        type: "info",
        message: "O gato ainda não consegue ver o teclado",
        detail:
            "Em Ajustes do Sistema, Privacidade e Segurança, Acessibilidade, ligue o Gato de Mesa.\n\n" +
            "Se ele já aparece ligado, selecione-o, clique em − para remover e ligue de novo: depois de " +
            "reinstalar, o Mac guarda a permissão da cópia antiga. O gato começa a digitar assim que ela valer.",
        buttons: ["Abrir Acessibilidade", "Depois"],
        defaultId: 0,
    });
    if (response === 0) void shell.openExternal("x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility");
}

function createInputSource(): InputSource {
    if (process.platform === "darwin") {
        // macOS lets an app watch the keyboard only with Accessibility allowed: ask once, then wait
        // macOS already reports the pointer in points, and has no screenToDipPoint (it would throw)
        const askedAt = Date.now();
        let told = false;
        return new HookInput((p) => p, (ask) => {
            const trusted = systemPreferences.isTrustedAccessibilityClient(ask);
            // still not allowed a while after the system's request: say what to do, once
            if (!trusted && !told && Date.now() - askedAt > 8000) {
                told = true;
                void tellAccessibility();
            }
            return trusted;
        });
    }
    if (process.platform !== "linux") return new HookInput((p) => screen.screenToDipPoint(p));
    let warned = false;
    return new LinuxEvdevInput(() => {
        if (warned) return;
        warned = true;
        dialog.showMessageBox({
            type: "info",
            message: "O gato ainda não consegue ver o teclado",
            detail: "No Linux ele lê as teclas direto do sistema. Rode uma vez no terminal e depois saia e entre na sessão:\n\nsudo usermod -aG input $USER",
        });
    });
}

function startInput(): void {
    relay = new InputRelay(
        createInputSource(),
        () => cat.getContentBounds(),
        desktop,
        // during the terminal show the cat does only its own thing: your keys and mouse wait
        (input: CatInput) => {
            // a key press always frees a held pointer, right away
            if (input.type === "key" && input.down && grab.active) grab.release();
            if (!hacker.busy) cat.webContents.send("input", input);
        },
        (current) => {
            devices = current;
            cat.webContents.send("view", view());
            menu.send("menu:model", menuModel());
        },
    );
    relay.start();

    // Where the platform reports the real pointer (Windows, X11, or over
    // XWayland windows on Wayland), use it to correct the estimate
    let last = screen.getCursorScreenPoint();
    setInterval(() => {
        const p = screen.getCursorScreenPoint();
        if (p.x !== last.x || p.y !== last.y) relay.syncPointer(p);
        last = p;
    }, 120);
}

ipcMain.handle("view", () => view());

// Dragging by any part of the cat: the page reports how far the pointer went
let dragOrigin = { x: 0, y: 0 };
ipcMain.on("drag:start", () => {
    const [x, y] = cat.getPosition();
    dragOrigin = { x, y };
});
ipcMain.on("drag:move", (_e, dx: number, dy: number) =>
    cat.setPosition(Math.round(dragOrigin.x + dx), Math.round(dragOrigin.y + dy)),
);
ipcMain.on("drag:end", () => {
    const [x, y] = cat.getPosition();
    settings = { ...settings, position: { x, y } };
    store.save(settings);
});
ipcMain.on("grab", (_e, on: boolean) => {
    if (on && settings.pointerGrab && !settings.privacy && !hacker.busy) grab.hold();
    else grab.release();
});
ipcMain.on("menu", () => menu.toggle(cat.getBounds()));
ipcMain.handle("menu:model", () => menuModel());
ipcMain.on("menu:update", (_e, patch: Partial<Settings>) =>
    update(
        "blockedSites" in patch
            ? { ...patch, blockedSites: sanitize({ ...settings, ...patch }).blockedSites }
            : patch,
    ),
);
ipcMain.on("menu:resize", (_e, height: number) => menu.fit(height));
const config = loadConfig();
const updater = new AppUpdater(
    config,
    () => {
        menu.send("menu:model", menuModel());
    },
    (version) => {
        cat?.webContents.send("input", { type: "say", text: `Versão v${version} disponível!` });
    },
);

ipcMain.on("menu:action", (_e, name: PanelAction) => {
    if (name === "keyControl") return toggleKeyControl();
    if (name === "checkUpdate") return void updater.check(true);
    if (name === "installUpdate") return void updater.downloadAndInstall();
    if (name === "openRelease") return updater.openReleasePage();
    menu.close();
    if (name === "installExtension") openInstaller();
    if (name === "editor") openEditor();
    if (name === "quit") app.quit();
});

/** The extension installer: a guide window; it also turns on the link the extension talks to */
let installer: BrowserWindow | null = null;
/** In packaged builds (including AppImages), copy the bundled extension into userData so Chrome/Firefox get a stable folder on disk */
function extensionDir(): string {
    if (!app.isPackaged) return join(app.getAppPath(), "extension");
    const target = join(app.getPath("userData"), "extension");
    const bundled = join(process.resourcesPath, "extension");
    if (existsSync(bundled)) cpSync(bundled, target, { recursive: true, force: true });
    return target;
}
function openInstaller(): void {
    if (installer && !installer.isDestroyed()) return installer.focus();
    if (!settings.focusGuard) update({ focusGuard: true });
    installer = new BrowserWindow({
        width: 520,
        height: 640,
        title: "Instalar a extensão",
        autoHideMenuBar: true,
        backgroundColor: "#2f3b4c",
        webPreferences: { preload: join(__dirname, "preload.js") },
    });
    installer.loadFile(join(STATIC, "install.html"));
    installer.on("closed", () => (installer = null));
}
ipcMain.handle("install:info", () => ({
    browsers: installedBrowsers().map(({ id, name, page, firefox }) => ({
        id,
        name,
        page,
        firefox,
    })),
    folder: extensionDir(),
    connected: extensionConnected(),
}));
ipcMain.handle("install:open", (_e, id: string) => {
    const browser = installedBrowsers().find((b) => b.id === id);
    return browser ? openExtensionsPage(browser) : false;
});
ipcMain.on("install:copy", (_e, text: string) => clipboard.writeText(String(text).slice(0, 500)));
ipcMain.on("install:folder", () => {
    shell.openPath(extensionDir());
});

/** Everything the settings menu shows, and what this computer lets it offer */
function menuModel(): PanelModel {
    return {
        settings,
        skins: allSkins(settings),
        devices,
        extension: { connected: extensionConnected() },
        update: updater.snapshot(),
        can: {
            size: true,
            editor: true,
            study: true,
            keyControl: usePortal,
            extension: true,
            greenScreen: true,
            quit: true,
        },
    };
}
/** A coat from the editor: hex colors, a known pattern and a short name, or nothing is saved */
const HEX = /^#[0-9a-f]{6}$/i;
const validSkin = (k: Skin) =>
    typeof k?.id === "string" && /^custom-[a-z0-9-]{1,40}$/.test(k.id) && typeof k.name === "string" && k.name.length <= 40 &&
    [k.body, k.belly, k.accent, k.accent2, k.eyeLeft, k.eyeRight, k.nose].every((c) => typeof c === "string" && HEX.test(c));
ipcMain.handle("skin:save", (_e, skin: Skin) => {
    if (!validSkin(skin)) return;
    const others = settings.customSkins.filter((s) => s.id !== skin.id);
    update({ customSkins: [...others, skin], skinId: skin.id });
});

app.whenReady().then(() => {
    // no app menu, so no default shortcuts: a Ctrl+W landing on the cat must not close it
    Menu.setApplicationMenu(null);
    // Linux compositors need a moment before a transparent window is created
    setTimeout(
        () => {
            createCat();
            startInput();
            syncFocusBridge();
            studyChanged();
            // a break was running when the app closed
            setTimeout(startBreak, 1500);
            updater.scheduleStartupCheck();
        },
        process.platform === "linux" ? 300 : 0,
    );
});

app.on("window-all-closed", () => app.quit());
let quitting = false;
app.on("before-quit", () => {
    grab.release();
    if (breakTimer) clearTimeout(breakTimer);
    updater.dispose();
    quitting = true;
    relay?.stop();
    focusBridge.stop();
    hacker.stop();
    study.stop();
    portal.stop();
});
