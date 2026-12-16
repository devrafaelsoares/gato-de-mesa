import { windowName, type Distraction, type Target } from "./focus";
import { labelForScanCode } from "./keyboard";

/**
 * The "hacker" show: the cat opens a terminal with the shortcut of the user's
 * system and types a command that "kills" the distracting tab. It is theatre:
 * the terminal is a window drawn by the app and nothing is ever run; the
 * browser extension closes the real tab when the cat hits Enter.
 */
export type HackerOs = "windows" | "mac" | "linux";

export const hackerOs = (platform: string): HackerOs =>
  platform === "win32" ? "windows" : platform === "darwin" ? "mac" : "linux";

/** A key the cat presses: its scan code and the label that pops up */
export interface ShowKey { at: number; code: number; label: string; down: boolean }

/** What the terminal window shows, at a time relative to the window opening */
export type ScreenStep =
  | { at: number; kind: "char"; ch: string }
  | { at: number; kind: "enter" }
  | { at: number; kind: "out"; text: string; tone: "ok" | "dim" | "warn" };

export interface HackerShow {
  os: HackerOs;
  title: string;
  prompt: string;
  /** Keys for the cat, from the start of the show */
  keys: ShowKey[];
  /** When the terminal window appears */
  openAt: number;
  /** Steps for the terminal, from the moment it appears */
  screen: ScreenStep[];
  /** When the command "runs": the extension closes the tab then */
  closeTabAt: number;
  /** When the terminal goes away and the cat scolds */
  endAt: number;
}

export const DOMAINS: Record<Distraction, string> = {
  instagram: "instagram.com", tiktok: "tiktok.com", facebook: "facebook.com", x: "x.com",
  youtube: "youtube.com", reddit: "reddit.com", other: "distracao",
};

// Scan codes (Linux evdev numbering, as the rest of the app) for what the cat types
const CODE: Record<string, number> = { " ": 57, ".": 52, "-": 12, "/": 89, "\"": 41, "*": 55, "=": 13, "\n": 28 };
[..."1234567890"].forEach((c, i) => (CODE[c] = 2 + i));
[..."qwertyuiop"].forEach((c, i) => (CODE[c] = 16 + i));
[..."asdfghjkl"].forEach((c, i) => (CODE[c] = 30 + i));
[..."zxcvbnm"].forEach((c, i) => (CODE[c] = 44 + i));
const codeOf = (ch: string) => CODE[ch.toLowerCase()] ?? 52;
const SUPER = 125, CTRL = 29, ALT = 56, R = 19, T = 20;

/** Typing rhythm: quick, with small irregular pauses so it reads as a hand, not a macro */
const RHYTHM = [52, 41, 63, 46, 74, 44, 56, 48, 86, 45];

/**
 * How the tab gets closed, which changes what the terminal says:
 * - extension: the browser extension closes it at the Enter;
 * - keyboard: the cat presses Ctrl+W (with the user's permission), after a one-second warning;
 * - front: it could, but the tab isn't the one in front, so it asks for it;
 * - system: nothing on this system may close it, so it asks the user to.
 */
export type CloseMode = "extension" | "keyboard" | "front" | "system";

export function hackerShow(os: HackerOs, target: Target, mode: CloseMode = "extension"): HackerShow {
  const { name, domain } = target;
  const keys: ShowKey[] = [];
  let t = 0;
  const tap = (code: number, label: string, hold = 70) => {
    keys.push({ at: t, code, label, down: true }, { at: t + hold, code, label, down: false });
  };
  const chord = (codes: number[], _shown: string) => {
    // pressed one after the other and held, like fingers on a shortcut; the cat shows it as one chord
    codes.forEach((c, i) => keys.push({ at: t + i * 60, code: c, label: labelForScanCode(c), down: true }));
    const up = t + codes.length * 60 + 120;
    codes.forEach((c) => keys.push({ at: up, code: c, label: labelForScanCode(c), down: false }));
    t = up + 160;
  };
  const type = (text: string, onChar?: (ch: string, at: number) => void) => {
    [...text].forEach((ch, i) => {
      tap(codeOf(ch), ch === " " ? "␣" : ch);
      onChar?.(ch, t);
      t += RHYTHM[i % RHYTHM.length];
    });
  };

  // 1. open the terminal the way this system does it
  if (os === "windows") { chord([SUPER, R], "❖+R"); type("cmd"); tap(28, "↵"); t += 380; }
  else if (os === "mac") { chord([SUPER, 57], "⌘+␣"); type("terminal"); tap(28, "↵"); t += 420; }
  else { chord([CTRL, ALT, T], "Ctrl+Alt+T"); t += 300; }
  const openAt = t;

  // 2. the command, typed into the terminal
  const command = os === "windows" ? `taskkill /f /fi "windowtitle eq ${windowName(target)}*"` : `pkill -f ${domain}`;
  const screen: ScreenStep[] = [];
  t += 280; // a beat to look at the prompt
  type(command, (ch, at) => screen.push({ at: at - openAt, kind: "char", ch }));
  t += 260;
  tap(28, "↵", 90);
  screen.push({ at: t - openAt, kind: "enter" });
  const enterAt = t;

  // 3. what the terminal answers: a scan, the verdict, a word to the human
  type Reply = { text: string; tone: "ok" | "dim" | "warn"; gap?: number };
  const scan: Reply = { text: `› procurando abas do ${domain}... 1 encontrada`, tone: "dim" };
  const replies: Reply[] = mode === "extension" ? [scan, { text: `✔ aba do ${name} fechada.`, tone: "ok" }, { text: "› sem distração por aqui. bora estudar 🐾", tone: "dim" }]
    : mode === "keyboard" ? [scan, { text: "› fechando em 1 segundo (Ctrl+W)...", tone: "dim" }, { text: `✔ aba do ${name} fechada.`, tone: "ok", gap: 1000 }, { text: "› sem distração por aqui. bora estudar 🐾", tone: "dim" }]
    : mode === "front" ? [scan, { text: `✖ a aba do ${name} não está na frente.`, tone: "warn" }, { text: "› abre ela que eu fecho, tô de olho 👀", tone: "dim" }]
    : [scan, { text: "✖ o sistema não me deixa fechar daqui.", tone: "warn" }, { text: "› fecha você, que eu tô de olho 👀", tone: "dim" }];
  let at = t + 240;
  let closeTabAt = enterAt + 120;
  replies.forEach((r, i) => {
    at += i === 0 ? 0 : (r.gap ?? 420);
    // with the keyboard, Ctrl+W goes right before the "closed" line
    if (mode === "keyboard" && r.tone === "ok") closeTabAt = at - 60;
    screen.push({ at: at - openAt, kind: "out", text: r.text, tone: r.tone });
  });
  t = at;
  const endAt = t + 1700;

  const title = os === "windows" ? "C:\\WINDOWS\\system32\\cmd.exe" : os === "mac" ? "gato — -zsh — 80×24" : "gato@mesa: ~";
  const prompt = os === "windows" ? "C:\\Users\\gato>" : os === "mac" ? "gato@mesa ~ % " : "gato@mesa:~$ ";
  return { os, title, prompt, keys, openAt, screen, closeTabAt, endAt };
}
