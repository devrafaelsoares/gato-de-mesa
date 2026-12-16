import type { Distraction } from "./focus";
import type { KeyboardFeatures } from "./keyboardLayout";
import type { ThemeChoice } from "./theme";

/** Optional details on top of the pattern */
export type Mark = "blaze" | "mustache" | "fluffy" | "frosted";

export type Pattern = "solid" | "tuxedo" | "bicolor" | "tabby" | "calico" | "pointed";

/** A coat: every color the drawing needs. Presets and custom coats share it. */
export interface Skin {
  id: string;
  name: string;
  pattern: Pattern;
  body: string;
  belly: string;
  accent: string;
  accent2: string;
  eyeLeft: string;
  eyeRight: string;
  nose: string;
  marks?: Mark[];
}

export type Size = "big" | "small" | "mini";

export interface Settings {
  skinId: string;
  size: Size;
  keyboardColor: string;
  mouseColor: string;
  privacy: boolean;
  /** When the cat catches the cursor it holds it for a few seconds: the pointer can't be used meanwhile */
  pointerGrab: boolean;
  /** Domains study mode closes (subdomains included) */
  blockedSites: string[];
  greenScreen: boolean;
  /** Seasonal outfit over the coat */
  theme: ThemeChoice;
  /** Listen for the browser extension's focus guard */
  focusGuard: boolean;
  /** Study mode without the extension: off (null), until a time (ms), or 0 for until turned off */
  studyUntil: number | null;
  /** Closing tabs by pressing Ctrl+W through the system (Wayland): not asked yet, allowed, or declined */
  keyControl: "ask" | "granted" | "denied";
  /** What the system gave back to skip its permission dialog next time */
  keyToken: string | null;
  /** Length of a study block, to start the next one after the break; null for "until turned off" */
  studyLength: number | null;
  /** The break between study blocks runs until this time */
  breakUntil: number | null;
  /** Tabs the cat closed today, for the score */
  closedDay: string;
  closedCount: number;
  position?: { x: number; y: number };
  customSkins: Skin[];
}

export type MouseButton = "left" | "right" | "middle";

/** What the cat reacts to, already independent of OS and device */
export type CatInput =
  | { type: "key"; code: number; label: string; down: boolean }
  | { type: "button"; which: MouseButton; down: boolean }
  | { type: "wheel"; direction: 1 | -1 }
  /** at: the pointer in the cat's own drawing units (viewBox), when known; it may lie outside the drawing */
  | { type: "gaze"; x: number; y: number; at?: { x: number; y: number } }
  /** The browser extension closed a distracting site during a focus session */
  /** name: what to call it, from the user's own list (never text from the network) */
  | { type: "distraction"; site: Distraction; name?: string }
  /** "Don't you touch that": a stern face while the cat deals with a distraction */
  | { type: "stern"; ms: number }
  /** A line the cat says from above its head */
  | { type: "say"; text: string }
  /** A little victory dance */
  | { type: "celebrate"; ms: number }
  /** A study break: a mug of coffee, a relaxed cat; ms 0 ends it */
  | { type: "break"; ms: number };

/** The keyboard and pointer the user is touching right now */
export interface Devices {
  keyboard: { name: string; laptop: boolean; features: KeyboardFeatures };
  pointer: { name: string; touchpad: boolean };
}

/** Everything the window needs to draw: settings, the resolved coat, the devices in use */
export interface CatView {
  settings: Settings;
  skin: Skin;
  devices: Devices;
}
