import type { CatInput, MouseButton } from "./types";
import { DISTRACTIONS } from "./focus";
import { handForKey } from "./keyboard";

export type Eyes = "open" | "closed" | "happy" | "sleepy";
export type Paw = "left" | "right";

export type HuntPhase = "stalk" | "wiggle" | "pounce" | "caught" | "missed";
/** When each phase of a hunt starts, in ms from the moment the cat locks on; the leap lands at LANDS_AT */
const HUNT_PHASES: [HuntPhase, number][] = [["stalk", 0], ["wiggle", 500], ["pounce", 1150]];
const LANDS_AT = 1480;
const HUNT_SEQUENCE_MS = 2650;
const HUNT_COOLDOWN_MS = 3600;
/** How far the pointer may slip away during the leap and still end up under the paws */
const CATCH_SLACK = 0.2;
/** How long a caught cursor stays in the paws (a key press lets it go at once) */
export const HOLD_MS = 3500;
/** The same, in drawing units, when the real pointer position is known: about a paw's width */
const CATCH_REACH = 16;
/** Where the paws can get to, in drawing units: from the shoulders, and over the desk but never under it */
const SHOULDERS = [{ x: 83, y: 108 }, { x: 117, y: 108 }];
const PAW_REACH = 108;
/** Farther than the paws reach, but still close enough to be watched */
const NOTICE_REACH = 170;
const DESK_FRONT = 200;
/** In front of the face, above the chin: a cat never leaps at its own face; there it only watches (and gets petted) */
const FACE = { x: 100, halfWidth: 52, chin: 104 };
export function withinPawReach(p: { x: number; y: number }): boolean {
  if (p.y < FACE.chin && Math.abs(p.x - FACE.x) < FACE.halfWidth) return false;
  return p.y <= DESK_FRONT && SHOULDERS.some((s) => Math.hypot(p.x - s.x, p.y - s.y) <= PAW_REACH);
}

/** The pointer on screen, in the cat's drawing units; the drawing (viewBox -24 0 224 222) fits its box, centered */
export function toCatUnits(pointer: { x: number; y: number }, box: { x: number; y: number; width: number; height: number }): { x: number; y: number } {
  const scale = Math.min(box.width / 224, box.height / 222);
  const offX = (box.width - 224 * scale) / 2, offY = (box.height - 222 * scale) / 2;
  return { x: -24 + (pointer.x - box.x - offX) / scale, y: (pointer.y - box.y - offY) / scale };
}
/** After a hunt, the pointer still by the head is watched, not taken for the user's mouse */
const AFTER_HUNT_MS = 900;

export interface Pose {
  left: "rest" | "key";
  right: "rest" | "key" | "mouse" | "click";
  eyes: Eyes;
  gaze: { x: number; y: number };
  /** Where the pointer really is, in drawing units, when the platform can tell */
  pointer: { x: number; y: number } | null;
  /** Scan code of the key being pressed */
  pressed: number | null;
  /** The key under each paw: two keys at once take both paws, and a held key keeps its paw down */
  keyOf: Record<Paw, number | null>;
  sleeping: boolean;
  /** 0 wide awake .. 1 about to fall asleep: the eyelids sink and the head starts to nod */
  drowsy: number;
  petting: boolean;
  /** Typing fast or being petted: livelier tail, wider pupils */
  excited: boolean;
  /** Mouse button held down, and the wheel spinning up (1) or down (-1) */
  button: MouseButton | null;
  scroll: 1 | -1 | 0;
  /** Keyboard lights, following the lock keys */
  capsLock: boolean;
  numLock: boolean;
  /** Modifier held in a shortcut like Ctrl+C: the other paw presses it */
  chord: number | null;
  /** Enter hit hard */
  slam: boolean;
  /** Yawning and stretching just before falling asleep */
  yawning: boolean;
  /** The pointer darts close by: crouch, wide pupils, and now and then a swat */
  hunting: boolean;
  /** The hunt plays out like a real cat's: crouch, wiggle the hips, pounce */
  hunt: HuntPhase | null;
  swat: boolean;
  /** One eye closed for a moment */
  wink: "L" | "R" | null;
  /** A distracting site was just closed: ears back, a cross look and a few swats */
  scolding: boolean;
  /** Frowning brows and narrowed eyes: "não é para ficar mexendo nisso" */
  stern: boolean;
  /** Licking one paw now and then while things are quiet */
  grooming: Paw | null;
  /** Backspace again and again: ears drop, a worried look */
  fretting: boolean;
  /** Enter after a good stretch of typing: a pleased squint */
  proud: boolean;
  /** Dancing, paws up: a study block done */
  celebrating: boolean;
  /** On a study break, with a mug of coffee */
  onBreak: boolean;
}

/** A label to pop up, from the paw that typed or from the mouse */
export interface Bubble { label: string; paw: Paw; at: "paw" | "mouse" | "head" }

const LABEL_OF: Record<number, string> = { 29: "Ctrl", 97: "Ctrl", 56: "Alt", 100: "AltGr", 125: "❖" };
const BUTTON_LABELS: Record<MouseButton, string> = { left: "Esq", right: "Dir", middle: "Meio" };
const KEY_CAPS_LOCK = 58, KEY_NUM_LOCK = 69;
const MODIFIERS = new Set([29, 97, 56, 100, 125]); // Ctrl, Alt, AltGr, Super
const ENTER = new Set([28, 96]);
const BACKSPACE = 14;
/** Keys typed before an Enter that make the cat proud of you */
const PROUD_AFTER_KEYS = 40;
const YAWN_MS = 3000;
// gaze is a direction scaled down only when the pointer is near the head
const NEAR = 0.95;
/** Moves this soon after a dart are still play, even when one overshoots the hunting zone */
const PLAY_MS = 700;
const DART_SPEED = 2.5; // gaze units per second
const DARTS_TO_HUNT = 3;
const HUNT_MS = 1600;
const SCOLD_MS = 1600;
const SCOLD_SWATS = 3;
const SCOLD_SWAT_EVERY_MS = 360;
/** Where the scolding paw aims: out towards the screen, on the mouse side */
const SCOLD_GAZE = { x: -0.85, y: -0.2 };

const TAP_MS = 140;
const HOLD_MAX_MS = 4000;
const MOUSE_HOLD_MS = 1100;
/** Drowsy after 25 s without input, asleep at 70 s (with a yawn just before) */
const SLEEPY_MS = 25_000;
const SLEEP_MS = 70_000;
/** Now and then, while it is quiet, it licks a paw: at random, every 25 to 70 s, never while busy or nodding off */
export const GROOM_MS = 3400;
const GROOM_IDLE_MS = 6000;
const GROOM_EVERY_MS = 25_000;
const GROOM_SPREAD_MS = 45_000;
const PET_STROKES = 8;
const PET_WINDOW_MS = 1000;
const EXCITED_KEYS = 6;
const EXCITED_WINDOW_MS = 1500;
const SCROLL_MS = 220;

/** The cat's behaviour, free of rendering and OS details. Time is injected. */
export class CatBrain {
  private leftUntil = 0;
  private rightUntil = 0;
  private clickUntil = 0;
  private mouseUntil = 0;
  private pressed: { code: number; until: number } | null = null;
  private pawKey: Record<Paw, { code: number; until: number } | null> = { left: null, right: null };
  /** Keys still held down, with the paw on each and when it went down */
  private heldKeys = new Map<number, { paw: Paw; since: number }>();
  private gaze = { x: 0, y: 0 };
  private pointerAt: { x: number; y: number } | null = null;
  private lastInput: number;
  private nextBlink: number;
  private wink: "L" | "R" | null = null;
  private blinkUntil = 0;
  private petUntil = 0;
  private strokes: number[] = [];
  private alternate: Paw = "left";
  private recentKeys: number[] = [];
  private held: MouseButton | null = null;
  private scroll: { direction: 1 | -1; until: number } | null = null;
  private capsLock = false;
  private numLock = true;
  private modifiers = new Set<number>();
  private chord: { code: number; until: number } | null = null;
  private slamUntil = 0;
  private lastGaze = { x: 0, y: 0, t: 0 };
  private darts: number[] = [];
  private huntUntil = 0;
  private huntStart = -Infinity;
  private lastPrey = -Infinity;
  /** Where the pointer was when the cat leapt, and whether it was still there on landing */
  private preyAt: { x: number; y: number } | null = null;
  private caught: boolean | null = null;
  private preyPoint: { x: number; y: number } | null = null;
  /** Something darting out of reach: eyes on it, no leap */
  private watchUntil = 0;
  private lastTurn = -Infinity;
  private lastMove = { x: 0, y: 0 };
  private swatUntil = 0;
  private scoldFrom = 0;
  private scoldUntil = 0;
  private sternUntil = 0;
  private backspaces: number[] = [];
  private fretUntil = 0;
  private typedSinceEnter = 0;
  private proudUntil = 0;
  private celebrateUntil = 0;
  private breakUntil = 0;
  private nextGroom: number;
  private groomUntil = 0;
  private groomPaw: Paw = "left";

  constructor(private readonly now: () => number = Date.now, private readonly random: () => number = Math.random) {
    this.lastInput = now();
    this.nextBlink = this.lastInput + 3000;
    this.nextGroom = this.lastInput + GROOM_EVERY_MS * 0.6 + random() * GROOM_SPREAD_MS;
  }

  /** A paw still on a key other than `code`: tapping it just now, or holding it down */
  private pawBusy(paw: Paw, t: number, code: number): boolean {
    const k = this.pawKey[paw];
    return k !== null && k.code !== code && (t < k.until || this.holds(paw, t));
  }

  /** A held key keeps its paw down, for a few seconds at most in case a key-up got lost */
  private holds(paw: Paw, t: number): boolean {
    for (const h of this.heldKeys.values()) if (h.paw === paw && t - h.since < HOLD_MAX_MS) return true;
    return false;
  }

  /** Feeds one input; returns what to pop up as a bubble, if anything */
  handle(input: CatInput): Bubble | null {
    const t = this.now();
    this.lastInput = t;
    // anything happening interrupts the grooming
    this.groomUntil = 0;
    switch (input.type) {
      case "key": {
        if (MODIFIERS.has(input.code)) {
          if (input.down) this.modifiers.add(input.code); else this.modifiers.delete(input.code);
        }
        if (!input.down) {
          this.heldKeys.delete(input.code);
          return null;
        }
        if (input.code === KEY_CAPS_LOCK) this.capsLock = !this.capsLock;
        if (input.code === KEY_NUM_LOCK) this.numLock = !this.numLock;
        this.recentKeys = [...this.recentKeys.filter((k) => t - k < EXCITED_WINDOW_MS), t];
        let paw: Paw = handForKey(input.code) ?? (this.alternate = this.alternate === "left" ? "right" : "left");
        // that paw is still on another key: the free one takes this key
        const other: Paw = paw === "left" ? "right" : "left";
        if (this.pawBusy(paw, t, input.code) && !this.pawBusy(other, t, input.code)) paw = other;
        this.stopHunt();
        this.pawKey[paw] = { code: input.code, until: t + TAP_MS };
        this.heldKeys.set(input.code, { paw, since: t });
        if (paw === "left") this.leftUntil = t + TAP_MS;
        else { this.rightUntil = t + TAP_MS; this.mouseUntil = 0; }
        this.pressed = { code: input.code, until: t + TAP_MS };
        // a shortcut takes both paws: one holds the modifier, the other taps the key
        const modifier = MODIFIERS.has(input.code) ? undefined : [...this.modifiers][0];
        if (modifier !== undefined) {
          this.chord = { code: modifier, until: t + TAP_MS * 2 };
          this.leftUntil = this.rightUntil = t + TAP_MS * 2;
          // the tapping paw stays on its key as long as the shortcut lasts: with no key it would drop
          // somewhere else on the keyboard (right over Enter) while the other paw still holds the modifier
          this.pawKey[paw] = { code: input.code, until: t + TAP_MS * 2 };
          this.mouseUntil = 0;
        }
        if (ENTER.has(input.code)) {
          this.slamUntil = t + 260;
          if (this.typedSinceEnter >= PROUD_AFTER_KEYS) this.proudUntil = t + 1100;
          this.typedSinceEnter = 0;
        } else if (input.code === BACKSPACE) {
          this.backspaces = [...this.backspaces.filter((b) => t - b < 1500), t];
          if (this.backspaces.length >= 4) this.fretUntil = t + 1000;
        } else if (!MODIFIERS.has(input.code)) this.typedSinceEnter++;
        const label = modifier !== undefined ? `${LABEL_OF[modifier]}+${input.label}` : input.label;
        return { label, paw, at: "paw" };
      }
      case "button":
        if (this.holding(t) && input.down) return null;
        if (!input.down) {
          if (this.held === input.which) this.held = null;
          return null;
        }
        this.held = input.which;
        this.stopHunt();
        this.clickUntil = t + TAP_MS;
        this.mouseUntil = t + MOUSE_HOLD_MS;
        return { label: BUTTON_LABELS[input.which], paw: "right", at: "mouse" };
      case "wheel": {
        if (this.holding(t)) return null;
        // one bubble per scroll gesture, not one per wheel notch
        const fresh = !this.scroll || t > this.scroll.until || this.scroll.direction !== input.direction;
        this.scroll = { direction: input.direction, until: t + SCROLL_MS };
        this.stopHunt();
        this.mouseUntil = t + MOUSE_HOLD_MS;
        return fresh ? { label: input.direction > 0 ? "↑" : "↓", paw: "right", at: "mouse" } : null;
      }
      case "distraction": {
        this.scoldFrom = t;
        this.scoldUntil = t + SCOLD_MS;
        this.petUntil = this.huntUntil = 0;
        const name = input.name ?? (input.site === "other" ? null : DISTRACTIONS[input.site]);
        return { label: name ? `${name} não!` : "Foco!", paw: "right", at: "paw" };
      }
      case "say":
        return { label: input.text, paw: "right", at: "head" };
      case "celebrate":
        this.celebrateUntil = t + Math.min(input.ms, 10000);
        return null;
      case "break":
        this.breakUntil = input.ms > 0 ? t + input.ms : 0;
        return null;
      case "stern": {
        this.sternUntil = t + Math.max(0, Math.min(input.ms, 15000));
        this.petUntil = this.huntUntil = 0;
        return null;
      }
      case "gaze": {
        // a dart right by the head is prey, not someone using the mouse: the paw stays off it
        this.pointerAt = input.at ?? null;
        this.gaze = { x: input.x, y: input.y };
        const prey = this.noteDart(input, t);
        // the pointer right by the cat is something to watch or hunt, not the user working:
        // only clicks, the wheel or moves away from the cat put the paw on the mouse
        if (prey) this.lastPrey = t;
        const byTheCat = this.nearCat();
        const hunted = t - this.lastPrey < PLAY_MS || (byTheCat && t < this.huntUntil + AFTER_HUNT_MS);
        if (hunted) this.mouseUntil = 0;
        else if (!byTheCat) this.mouseUntil = Math.max(this.mouseUntil, t + MOUSE_HOLD_MS);
        return null;
      }
    }
  }

  /** The scripted hunt, plus its ending: the pointer either stayed put under the leap or got away */
  private huntPhase(since: number): HuntPhase | null {
    if (since < 0) return null;
    const phase = scriptedPhase(since);
    if (phase === "pounce" && this.preyAt === null) { this.preyAt = { ...this.gaze }; this.preyPoint = this.pointerAt && { ...this.pointerAt }; }
    if (since < LANDS_AT) return phase;
    if (this.caught === null) {
      // with the real position: did it stay under the paws? Without it, did the direction hold?
      if (this.preyPoint && this.pointerAt) this.caught = Math.hypot(this.pointerAt.x - this.preyPoint.x, this.pointerAt.y - this.preyPoint.y) < CATCH_REACH;
      else {
        const from = this.preyAt ?? this.gaze;
        this.caught = Math.hypot(this.gaze.x - from.x, this.gaze.y - from.y) < CATCH_SLACK;
      }
    }
    // a catch is held for a few seconds; a miss is shrugged off quickly
    const ends = this.caught ? LANDS_AT + HOLD_MS : HUNT_SEQUENCE_MS;
    if (this.caught) this.huntUntil = Math.max(this.huntUntil, this.huntStart + ends + 200);
    if (since >= ends) return null;
    return this.caught ? "caught" : "missed";
  }

  /** Holding the caught cursor: the mouse is the cat's now, clicks and the wheel don't take it back */
  private holding(t: number): boolean {
    return this.caught === true && t - this.huntStart >= LANDS_AT && t - this.huntStart < LANDS_AT + HOLD_MS;
  }

  /** Close enough to catch the cat's eye: measured on the drawing when the real position is known, whatever the window size */
  private nearCat(): boolean {
    if (this.pointerAt) return SHOULDERS.some((s) => Math.hypot(this.pointerAt!.x - s.x, this.pointerAt!.y - s.y) <= NOTICE_REACH);
    return Math.hypot(this.gaze.x, this.gaze.y) < NEAR;
  }

  /** Typing, clicking or scrolling means the user is working: the hunt stops at once */
  private stopHunt(): void {
    this.huntUntil = 0;
    this.huntStart = this.lastPrey = -Infinity;
    this.watchUntil = 0;
    this.darts = [];
  }

  /** Fast pointer moves near the head wake the hunter */
  private noteDart(gaze: { x: number; y: number }, t: number): boolean {
    const dt = Math.max(t - this.lastGaze.t, 1);
    const move = { x: gaze.x - this.lastGaze.x, y: gaze.y - this.lastGaze.y };
    const speed = (Math.hypot(move.x, move.y) / dt) * 1000;
    this.lastGaze = { ...gaze, t };
    // prey jinks back and forth; a pointer sweeping past in one direction is just passing by
    const turned = move.x * this.lastMove.x + move.y * this.lastMove.y < 0;
    this.lastMove = move;
    const near = this.nearCat();
    // strokes over the head are petting, not prey
    const petted = this.strokes.some((s) => t - s < PET_WINDOW_MS);
    if (!near || speed < DART_SPEED || petted) return false;
    // out of reach (under the desk, too far): it watches, wide-eyed, but never leaps at what it can't get
    if (this.pointerAt && !withinPawReach(this.pointerAt)) { this.watchUntil = t + HUNT_MS; return true; }
    this.darts = [...this.darts.filter((d) => t - d < 500), t];
    if (turned) this.lastTurn = t;
    if (this.darts.length < DARTS_TO_HUNT || t - this.lastTurn > 500) return true;
    // locking on starts the whole hunt; more darts keep it going but never restart it mid-pounce
    if (t - this.huntStart >= HUNT_COOLDOWN_MS + (this.caught ? HOLD_MS : 0)) { this.huntStart = t; this.preyAt = this.preyPoint = null; this.caught = null; }
    this.huntUntil = Math.max(t + HUNT_MS, this.huntStart + HUNT_SEQUENCE_MS + 200);
    return true;
  }

  /** One stroke of the pointer over the head; enough strokes in a row is petting */
  stroke(): void {
    const t = this.now();
    this.strokes = [...this.strokes.filter((s) => t - s < PET_WINDOW_MS), t];
    if (this.strokes.length >= PET_STROKES) {
      this.petUntil = t + 1500;
      this.huntUntil = this.swatUntil = 0;
      this.huntStart = -Infinity;
      this.lastInput = t;
    }
  }

  pose(privacy: boolean): Pose {
    const t = this.now();
    if (t >= this.nextBlink) {
      const r = this.random();
      // mostly single blinks, some doubles, now and then a slow wink
      // both eyes blink together; a one-eyed blink read as a glitch
      this.wink = null;
      this.blinkUntil = t + (this.wink ? 320 : 140);
      this.nextBlink = r > 0.75 ? t + 280 : t + 2500 + this.random() * 4000;
    }
    const idle = t - this.lastInput;
    const sleeping = idle > SLEEP_MS;
    const yawning = !privacy && idle > SLEEP_MS - YAWN_MS && !sleeping;
    const petting = t < this.petUntil;
    const scolding = t < this.scoldUntil;
    // a few quick swats at the start of the scolding, then a cross stare
    const sinceScold = t - this.scoldFrom;
    const scoldSwat = scolding && sinceScold < SCOLD_SWATS * SCOLD_SWAT_EVERY_MS && sinceScold % SCOLD_SWAT_EVERY_MS < SCOLD_SWAT_EVERY_MS / 2;
    const onMouse = t < this.mouseUntil;
    if (t >= this.groomUntil && t >= this.nextGroom) {
      const calm = !privacy && !petting && !scolding && idle >= GROOM_IDLE_MS && idle < SLEEPY_MS - GROOM_MS
        && t >= this.huntUntil && t >= this.watchUntil && t >= this.sternUntil && t >= this.celebrateUntil && t >= this.breakUntil;
      if (calm) {
        this.groomUntil = t + GROOM_MS;
        this.groomPaw = this.random() < 0.5 ? "left" : "right";
        this.nextGroom = t + GROOM_EVERY_MS + this.random() * GROOM_SPREAD_MS;
      } else {
        // busy just then: try again in a little while
        this.nextGroom = t + 5000;
      }
    }
    const grooming = !privacy && t < this.groomUntil;

    const eyes: Eyes = petting || grooming || (!privacy && (t < this.proudUntil || t < this.celebrateUntil)) ? "happy"
      : scolding && !privacy ? "open"
      : privacy || sleeping || yawning ? "closed"
      : idle > SLEEPY_MS ? "sleepy"
      // a hunter locked on its prey does not blink
      : t < this.blinkUntil && !this.wink && t >= this.huntUntil ? "closed"
      : "open";

    return {
      left: t < this.leftUntil || this.holds("left", t) ? "key" : "rest",
      right: t < this.rightUntil || this.holds("right", t) ? "key" : t < this.clickUntil ? "click" : onMouse ? "mouse" : "rest",
      eyes,
      pointer: this.pointerAt,
      gaze: scolding ? SCOLD_GAZE : eyes === "open" || eyes === "sleepy" ? this.gaze : { x: 0, y: 0 },
      pressed: !privacy && this.pressed && t < this.pressed.until ? this.pressed.code : null,
      keyOf: {
        left: !privacy && this.pawKey.left && (t < this.pawKey.left.until || this.holds("left", t)) ? this.pawKey.left.code : null,
        right: !privacy && this.pawKey.right && (t < this.pawKey.right.until || this.holds("right", t)) ? this.pawKey.right.code : null,
      },
      sleeping: sleeping && !scolding,
      drowsy: eyes === "sleepy" ? Math.min(1, Math.max(0, (idle - SLEEPY_MS) / (SLEEP_MS - YAWN_MS - SLEEPY_MS))) : 0,
      petting,
      excited: petting || t < this.huntUntil || t < this.celebrateUntil || this.recentKeys.filter((k) => t - k < EXCITED_WINDOW_MS).length >= EXCITED_KEYS,
      button: this.held,
      scroll: this.scroll && t < this.scroll.until ? this.scroll.direction : 0,
      capsLock: this.capsLock,
      numLock: this.numLock,
      chord: this.chord && t < this.chord.until ? this.chord.code : null,
      slam: t < this.slamUntil,
      yawning,
      wink: eyes === "open" && t < this.blinkUntil ? this.wink : null,
      hunting: !privacy && !sleeping && !petting && (t < this.huntUntil || t < this.watchUntil),
      hunt: !privacy && !sleeping && !petting && !scolding && t < this.huntUntil ? this.huntPhase(t - this.huntStart) : null,
      swat: scoldSwat || (!privacy && !sleeping && !petting && t < this.swatUntil),
      scolding,
      stern: !privacy && (scolding || t < this.sternUntil),
      fretting: !privacy && t < this.fretUntil,
      proud: !privacy && t < this.proudUntil,
      celebrating: !privacy && t < this.celebrateUntil,
      onBreak: t < this.breakUntil,
      grooming: grooming ? this.groomPaw : null,
    };
  }
}

/** Unit-length (at most) direction from the cat's head to the pointer */
export function gazeToward(pointer: { x: number; y: number }, head: { x: number; y: number }): { x: number; y: number } {
  const dx = pointer.x - head.x;
  const dy = pointer.y - head.y;
  const scale = 1 / Math.max(Math.hypot(dx, dy), 250);
  return { x: dx * scale, y: dy * scale };
}

/** Which part of the hunt plays this long after locking on */
function scriptedPhase(since: number): HuntPhase | null {
  if (since < 0 || since >= HUNT_SEQUENCE_MS) return null;
  let phase: HuntPhase | null = null;
  for (const [name, from] of HUNT_PHASES) if (since >= from) phase = name;
  return phase;
}
