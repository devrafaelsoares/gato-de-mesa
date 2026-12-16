// Web demo: the same cat as the desktop app, reacting to what happens inside
// this page (a browser cannot see keys typed in other programs).
import { CatBrain, gazeToward, toCatUnits } from "../domain/cat";
import { DEFAULT_DEVICES, DEFAULT_SETTINGS, DESK_COLORS, PRESET_SKINS } from "../domain/catalog";
import { activeTheme, type ThemeChoice } from "../domain/theme";
import { labelForScanCode } from "../domain/keyboard";
import type { CatInput, MouseButton, Settings } from "../domain/types";
import { SettingsPanel, type PointerKind } from "../ui/panel";
import { CatView } from "../renderer/catView";
import { Jingle } from "../renderer/jingle";
import { Purr } from "../renderer/purr";

// KeyboardEvent.code -> Linux evdev scan code, the numbering the cat understands
const CODES: Record<string, number> = {
  Escape: 1, Minus: 12, Equal: 13, Backspace: 14, Tab: 15, BracketLeft: 26, BracketRight: 27, Enter: 28,
  ControlLeft: 29, Semicolon: 39, Quote: 40, Backquote: 41, ShiftLeft: 42, Backslash: 43, Comma: 51,
  Period: 52, Slash: 53, ShiftRight: 54, NumpadMultiply: 55, AltLeft: 56, Space: 57, CapsLock: 58,
  NumLock: 69, NumpadSubtract: 74, NumpadAdd: 78, NumpadDecimal: 83, IntlBackslash: 86, F11: 87, F12: 88,
  IntlRo: 89, NumpadEnter: 96, ControlRight: 97, NumpadDivide: 98, AltRight: 100, ArrowUp: 103,
  ArrowLeft: 105, ArrowRight: 106, ArrowDown: 108, Delete: 111, MetaLeft: 125, ContextMenu: 127,
};
[..."1234567890"].forEach((d, i) => (CODES[`Digit${d}`] = 2 + i));
[..."QWERTYUIOP"].forEach((c, i) => (CODES[`Key${c}`] = 16 + i));
[..."ASDFGHJKL"].forEach((c, i) => (CODES[`Key${c}`] = 30 + i));
[..."ZXCVBNM"].forEach((c, i) => (CODES[`Key${c}`] = 44 + i));
for (let i = 1; i <= 10; i++) CODES[`F${i}`] = 58 + i;
[[7, 71], [8, 72], [9, 73], [4, 75], [5, 76], [6, 77], [1, 79], [2, 80], [3, 81], [0, 82]].forEach(([n, c]) => (CODES[`Numpad${n}`] = c));

// Phone keyboards report no key codes: map the typed character instead
const BY_LABEL = new Map<string, number>();
for (let code = 1; code < 128; code++) if (!BY_LABEL.has(labelForScanCode(code))) BY_LABEL.set(labelForScanCode(code), code);
const codeForChar = (ch: string): number => (ch === " " ? 57 : BY_LABEL.get(ch.toUpperCase()) ?? 30);

const host = document.getElementById("cat")!;
const view = new CatView(host);
const brain = new CatBrain();
const purr = new Purr();
const jingle = new Jingle();

function localStorageGet(key: string): string | null {
  try { return localStorage.getItem(`gato:${key}`); } catch { return null; }
}
function localStorageSet(key: string, value: string): void {
  try { localStorage.setItem(`gato:${key}`, value); } catch { /* private mode: just not remembered */ }
}

// Settings live in this browser only; the panel is the same one the desktop app shows
const settings: Settings = {
  ...DEFAULT_SETTINGS,
  skinId: localStorageGet("skin") ?? "felix",
  keyboardColor: localStorageGet("keyboard") ?? localStorageGet("desk") ?? DESK_COLORS[0].value,
  mouseColor: localStorageGet("mouse") ?? localStorageGet("desk") ?? DESK_COLORS[0].value,
  theme: (localStorageGet("theme") as ThemeChoice | null) ?? "auto",
  privacy: localStorageGet("privacy") === "true",
  pointerGrab: localStorageGet("grab") !== "false",
};
const STORED: Partial<Record<keyof Settings, string>> = { skinId: "skin", keyboardColor: "keyboard", mouseColor: "mouse", theme: "theme", privacy: "privacy", pointerGrab: "grab" };

function paint(): void {
  const skin = PRESET_SKINS.find((s) => s.id === settings.skinId) ?? PRESET_SKINS[0];
  view.paint(skin, settings.keyboardColor, settings.mouseColor);
  view.setTheme(activeTheme(settings.theme, new Date()));
  // the page goes dead under the paws only when the cat is allowed to hold the pointer
  document.body.classList.toggle("can-grab", settings.pointerGrab);
}

// Mouse or touchpad: chosen by hand, or guessed from how the wheel scrolls
let pointerChoice = (localStorageGet("pointer") as PointerKind | null) ?? "auto";
let sawTouchpad = localStorageGet("pointer-seen") === "touchpad";
let shownTouchpad: boolean | null = null;
function showPointer(): void {
  const touchpad = pointerChoice === "touchpad" || (pointerChoice === "auto" && sawTouchpad);
  if (touchpad === shownTouchpad) return;
  shownTouchpad = touchpad;
  view.showDevices({ ...DEFAULT_DEVICES, pointer: { name: "", touchpad } });
}
/** A touchpad scrolls in small pixel steps and sideways too; a mouse wheel jumps in big notches */
function guessPointer(e: WheelEvent): void {
  if (sawTouchpad || e.deltaMode !== 0) return;
  if (Math.abs(e.deltaX) > 0.5 || (Math.abs(e.deltaY) > 0 && Math.abs(e.deltaY) < 40) || !Number.isInteger(e.deltaY)) {
    sawTouchpad = true;
    localStorageSet("pointer-seen", "touchpad");
    showPointer();
  }
}

const panel = new SettingsPanel(document.getElementById("settings")!, {
  update(patch) {
    Object.assign(settings, patch);
    for (const [key, value] of Object.entries(patch)) {
      const stored = STORED[key as keyof Settings];
      if (stored) localStorageSet(stored, String(value));
    }
    paint();
    drawPanel();
  },
  action() { /* the page has no editor, menu window or quitting */ },
  pointerKind(kind) {
    pointerChoice = kind;
    localStorageSet("pointer", kind);
    showPointer();
    drawPanel();
  },
});
const drawPanel = () => panel.render({
  settings, skins: PRESET_SKINS, pointerKind: pointerChoice,
  can: { size: false, editor: false, study: false, keyControl: false, extension: false, greenScreen: false, quit: false },
});
paint();
showPointer();
drawPanel();

const send = (input: CatInput) => {
  const bubble = brain.handle(input);
  if (bubble && !settings.privacy) view.bubble(bubble);
};
// for trying the cat's actions from the browser console, e.g. gatoSend({ type: "celebrate", ms: 3000 })
(globalThis as { gatoSend?: typeof send }).gatoSend = send;
const typing = document.getElementById("type") as HTMLInputElement;
// keys and clicks inside the settings panel are for the panel, not for the cat
const inForm = (t: EventTarget | null) => t instanceof Element && t.closest(".panel, select") !== null;

// Keyboard: keys anywhere on the page
const held = new Set<string>();
window.addEventListener("keydown", (e) => {
  if (inForm(e.target)) return;
  const code = CODES[e.code];
  if (code === undefined) return;
  // keep Space, Tab and arrows from scrolling the page or moving focus
  if (e.target !== typing && ["Space", "Tab", "ArrowUp", "ArrowDown", "ArrowLeft", "ArrowRight", "Backspace"].includes(e.code)) e.preventDefault();
  if (held.has(e.code)) return; // auto-repeat
  held.add(e.code);
  send({ type: "key", code, label: labelForScanCode(code), down: true });
});
window.addEventListener("keyup", (e) => {
  held.delete(e.code);
  const code = CODES[e.code];
  if (code !== undefined) send({ type: "key", code, label: labelForScanCode(code), down: false });
});
window.addEventListener("blur", () => held.clear());
// phones: the typing box reports characters, not keys
typing.addEventListener("input", (e) => {
  const data = (e as InputEvent).data ?? "";
  for (const ch of data) {
    const code = codeForChar(ch);
    send({ type: "key", code, label: labelForScanCode(code), down: true });
    send({ type: "key", code, label: labelForScanCode(code), down: false });
  }
  if (typing.value.length > 40) typing.value = typing.value.slice(-20);
});

// Pointer: the eyes follow it, clicks and the wheel go to the mouse paw
let lastGaze = 0;
window.addEventListener("pointermove", (e) => {
  const now = performance.now();
  if (now - lastGaze < 33) return;
  lastGaze = now;
  const r = (host.querySelector("svg") ?? host).getBoundingClientRect();
  const box = { x: r.left, y: r.top, width: r.width, height: r.height };
  const p = { x: e.clientX, y: e.clientY };
  // the head sits at x = 100 of a drawing spanning -24..200
  send({ type: "gaze", ...gazeToward(p, { x: r.left + r.width * (124 / 224), y: r.top + r.height / 3 }), at: toCatUnits(p, box) });
});
const BUTTONS: MouseButton[] = ["left", "middle", "right"];
window.addEventListener("pointerdown", (e) => { if (!inForm(e.target) && e.pointerType === "mouse") send({ type: "button", which: BUTTONS[e.button] ?? "left", down: true }); });
window.addEventListener("pointerup", (e) => { if (e.pointerType === "mouse") send({ type: "button", which: BUTTONS[e.button] ?? "left", down: false }); });
window.addEventListener("wheel", (e) => { guessPointer(e); send({ type: "wheel", direction: e.deltaY < 0 ? 1 : -1 }); }, { passive: true });
host.addEventListener("contextmenu", (e) => e.preventDefault());

// Petting: strokes over the head (mouse or finger)
view.onPet(() => brain.stroke());

let slammed = false;
const frame = () => {
  const pose = brain.pose(settings.privacy);
  view.render(pose);
  purr.set(pose.petting);
  if (pose.slam && !slammed && activeTheme(settings.theme, new Date()) === "christmas") jingle.ring();
  slammed = pose.slam;
  requestAnimationFrame(frame);
};
requestAnimationFrame(frame);
