import type { Bubble, Paw, Pose } from "../domain/cat";
import { buildLayout, FULL_KEYBOARD, type KeyboardFeatures } from "../domain/keyboardLayout";
import type { Theme } from "../domain/theme";
import type { Devices, Skin } from "../domain/types";

interface Point { x: number; y: number }

// The cat faces the viewer, so its left paw is on the viewer's right
// and its right paw (the mouse paw) on the viewer's left.
const SHOULDER: Record<Paw, Point> = { left: { x: 117, y: 108 }, right: { x: 83, y: 108 } };
const REST: Record<Paw, Point> = { left: { x: 114, y: 146 }, right: { x: 86, y: 146 } };
const MOUSE: Point = { x: 30, y: 186 };
const PIVOT: Point = { x: 100, y: 172 };
const LEAN_DEG = -15;
/** How far the body shifts towards the mouse */
const MOUSE_SLIDE = -14;
/** With reduced motion on, cloth, whiskers and tail stay still */
const REDUCED_MOTION = typeof matchMedia === "function" ? matchMedia("(prefers-reduced-motion: reduce)") : { matches: false };
/** Degrees of lean per unit the key sits off centre, and the most it leans while typing */
const KEY_LEAN = 0.15, KEY_LEAN_MAX = 8;
/** Longest a foreleg gets: beyond it the paw stops short instead of stretching */
const MAX_REACH = 112;
const PAWS: Paw[] = ["left", "right"];

const lerp = (a: number, b: number, t: number) => a + (b - a) * t;
const approach = (from: Point, to: Point, k: number): Point => ({ x: lerp(from.x, to.x, k), y: lerp(from.y, to.y, k) });

/** One step of a damped spring: pulled to `rest`, slowed by `damp`, pushed by `kick`; returns the new angle */
function spring(st: { a: number; v: number }, rest: number, stiff: number, damp: number, kick: number, max: number): number {
  st.v += (rest - st.a) * stiff - st.v * damp + kick;
  st.a = Math.max(-max, Math.min(max, st.a + st.v));
  return st.a;
}

/** Pulls a paw target back so the leg never stretches past MAX_REACH */
function withinReach(shoulder: Point, target: Point): Point {
  const dx = target.x - shoulder.x, dy = target.y - shoulder.y, length = Math.hypot(dx, dy);
  if (length <= MAX_REACH) return target;
  return { x: shoulder.x + (dx / length) * MAX_REACH, y: shoulder.y + (dy / length) * MAX_REACH };
}

/** A point of the body after the body leans by `deg` around its base */
function leaned(p: Point, deg: number): Point {
  const a = (deg * Math.PI) / 180, dx = p.x - PIVOT.x, dy = p.y - PIVOT.y;
  return { x: PIVOT.x + dx * Math.cos(a) - dy * Math.sin(a), y: PIVOT.y + dx * Math.sin(a) + dy * Math.cos(a) };
}

// Keyboard in perspective, turned towards the cat: its nearest row (space
// bar) at the top, mirrored left/right, centred on the cat.
// Real proportions: a keyboard is about twice as wide as a sitting cat, so it
// always spans KB_WIDTH whatever the layout, and its keys shrink to fit.
const KB_TOP = 175, KB_BOTTOM = 206, KB_WIDTH = 148, BACK_SCALE = 0.9;

/** Keys with a colored cap, like on a custom keyboard */
const ACCENT_KEYS = new Set([1, 28, 96]);

interface KeyboardDrawing { markup: string; centers: Map<number, Point>; mouseX: number }

function drawKeyboard(features: KeyboardFeatures): KeyboardDrawing {
  const { keys, width, rows } = buildLayout(features);
  const cx = PIVOT.x, UNIT = KB_WIDTH / width;
  const step = (KB_BOTTOM - KB_TOP - 3) / rows, keyH = step * 0.78;
  const scaleAt = (y: number) => lerp(BACK_SCALE, 1, (y - KB_TOP) / (KB_BOTTOM - KB_TOP));
  const f = (n: number) => n.toFixed(2);
  const centers = new Map<number, Point>();

  const caps = keys.map((k) => {
    const y = KB_TOP + 1.5 + (rows - 1 - k.row) * step;
    const s = scaleAt(y + keyH / 2);
    const x = cx + (width - k.x - k.w - width / 2) * UNIT * s + 0.45 * s;
    const w = k.w * UNIT * s - 0.9 * s;
    if (!centers.has(k.code)) centers.set(k.code, { x: x + w / 2, y: y + keyH / 2 });
    return `<g class="cap${ACCENT_KEYS.has(k.code) ? " accent" : ""}" data-code="${k.code}"><rect class="cap-side" x="${f(x)}" y="${f(y + 1.5)}" width="${f(w)}" height="${f(keyH)}" rx=".8"/>` +
      `<rect class="cap-top" x="${f(x)}" y="${f(y)}" width="${f(w)}" height="${f(keyH)}" rx=".8"/>` +
      `<rect class="cap-glow" x="${f(x)}" y="${f(y)}" width="${f(w)}" height="${f(keyH)}" rx=".8"/></g>`;
  }).join("");

  const half = (s: number) => (width / 2) * UNIT * s + 3;
  const tl = cx - half(BACK_SCALE), tr = cx + half(BACK_SCALE), bl = cx - half(1), br = cx + half(1);
  const B = KB_BOTTOM, T = KB_TOP;
  const front = `M${f(bl)} ${B - 2} L${f(br)} ${B - 2} L${f(br)} ${B + 6} Q${f(br)} ${B + 9} ${f(br - 3)} ${B + 9} L${f(bl + 3)} ${B + 9} Q${f(bl)} ${B + 9} ${f(bl)} ${B + 6} Z`;
  const deck = `M${f(tl + 2)} ${T - 1.5} L${f(tr - 2)} ${T - 1.5} Q${f(tr)} ${T - 1.5} ${f(tr + 1)} ${T + 1} L${f(br)} ${B - 1} Q${f(br)} ${B + 1} ${f(br - 3)} ${B + 1} ` +
    `L${f(bl + 3)} ${B + 1} Q${f(bl)} ${B + 1} ${f(bl)} ${B - 1} L${f(tl - 1)} ${T + 1} Q${f(tl)} ${T - 1.5} ${f(tl + 2)} ${T - 1.5} Z`;
  const markup = `
    <ellipse cx="${cx}" cy="${B + 9}" rx="${f((br - bl) / 2 + 2)}" ry="4" fill="rgba(0,0,0,.2)"/>
    <path d="${front}" fill="var(--kb)"/><path d="${front}" fill="url(#kb-front)"/>
    <path d="${deck}" fill="var(--kb)" stroke="rgba(0,0,0,.25)" stroke-width=".8"/>
    <path d="${deck}" fill="url(#kb-deck)"/>
    ${caps}
    <circle class="led led-num" cx="${f(bl + 7)}" cy="${B + 3.6}" r=".9"/>
    <circle class="led led-caps" cx="${f(bl + 10.5)}" cy="${B + 3.6}" r=".9"/>
    <circle class="led" cx="${f(bl + 14)}" cy="${B + 3.6}" r=".9"/>
    ${stringLights(bl, br, B)}`;
  // the mouse sits beside the keyboard, on the cat's right
  // up by the keyboard's far corner, close to the cat, with a clear gap so it never touches the keys
  return { markup, centers, mouseX: tl - 16 };
}

/** Christmas lights draped along the front of the keyboard, sagging between bulbs */
const BULB_COLORS = ["#ff4b55", "#ffd23f", "#47d16c", "#4aa8ff"];
function stringLights(left: number, right: number, bottom: number): string {
  const count = Math.max(6, Math.round((right - left) / 9));
  const step = (right - left) / count;
  const y = bottom + 8.6, sag = 2.2;
  let wire = `M${(left - 1).toFixed(1)} ${(y - 1).toFixed(1)}`;
  let bulbs = "";
  for (let i = 0; i <= count; i++) {
    const x = left + i * step;
    if (i > 0) wire += ` Q${(x - step / 2).toFixed(1)} ${(y + sag).toFixed(1)} ${x.toFixed(1)} ${y.toFixed(1)}`;
    if (i === count) break;
    const bx = x + step / 2, by = y + sag * 0.55;
    const tilt = i % 2 ? 16 : -16;
    bulbs += `<g class="bulb" style="--i:${i % 4};--c:${BULB_COLORS[i % 4]}" transform="translate(${bx.toFixed(1)} ${by.toFixed(1)}) rotate(${tilt})">` +
      `<rect x="-.9" y="-.4" width="1.8" height="1.3" rx=".3" fill="#2d3a2e"/><ellipse class="bulb-glow" cy="3" rx="3.4" ry="3.8"/>` +
      `<ellipse class="bulb-glass" cy="2.6" rx="1.45" ry="2.1"/><ellipse cx="-.45" cy="2" rx=".4" ry=".7" fill="#fff" opacity=".7"/></g>`;
  }
  return `<g class="xmas lights"><path d="${wire}" fill="none" stroke="#1f3a26" stroke-width=".7" stroke-linecap="round"/>${bulbs}</g>`;
}

/** Snow and sparkles around the cat, drawn behind it */
const SEASON_SVG = (() => {
  const flakes = [[-10, 0], [8, 3.2], [30, 1.4], [150, 2.4], [172, .6], [188, 4], [-18, 5.2], [184, 6.4]]
    .map(([x, delay], i) => `<circle class="flake" style="--d:${delay}s;--t:${7 + (i % 3) * 1.6}s;--dx:${i % 2 ? 6 : -6}px" cx="${x}" cy="-6" r="${(0.9 + (i % 3) * 0.35).toFixed(2)}"/>`).join("");
  const star = (x: number, y: number, r: number, delay: number) =>
    `<path class="sparkle" style="--d:${delay}s" transform="translate(${x} ${y})" d="M0 ${-r} Q${r * 0.18} ${-r * 0.18} ${r} 0 Q${r * 0.18} ${r * 0.18} 0 ${r} Q${-r * 0.18} ${r * 0.18} ${-r} 0 Q${-r * 0.18} ${-r * 0.18} 0 ${-r} Z"/>`;
  return `<g class="xmas season">${flakes}${star(-8, 52, 3.6, 0)}${star(176, 28, 3, 1.1)}${star(186, 96, 2.4, 2.3)}${star(4, 116, 2.2, 1.7)}${star(24, 22, 2, 2.9)}</g>`;
})();

/** Santa hat: small, perched on the right of the head, the tip flopping down with the pompom */
const HAT_SVG = `
  <g class="xmas hat"><g transform="translate(-5 5) rotate(14 116 40)">
    <path d="M90 39 C91 21 104 8 120 7 C135 6 147 15 152 30 C146 25 139 24 135 28 L140 39 Z" fill="#d7263d"/>
    <path d="M120 7 C135 6 147 15 152 30 C146 25 139 24 135 28 L140 39 L124 39 C128 27 127 15 120 7 Z" fill="#000" opacity=".15"/>
    <path d="M98 33 C100 22 108 14 117 12" stroke="#fff" stroke-opacity=".25" stroke-width="2" fill="none" stroke-linecap="round"/>
    <rect x="84" y="35" width="61" height="11" rx="5.5" fill="#f7f4ee"/>
    <path d="M88 44.5 L141 44.5" stroke="#d9d3c8" stroke-width="2" stroke-linecap="round"/>
    <g class="hat-pom"><circle cx="152" cy="32" r="6" fill="#f7f4ee"/><circle cx="150" cy="30" r="2.2" fill="#fff"/><circle cx="154" cy="35" r="2.8" fill="#d9d3c8" opacity=".6"/></g>
  </g></g>`;

/** Knitted scarf wrapped under the chin, knotted on one side, striped ends hanging in front */
const SCARF_SVG = `
  <g class="xmas scarf">
    <defs>
      <linearGradient id="scarf-wrap" x1="64" x2="136" y1="0" y2="0" gradientUnits="userSpaceOnUse">
        <stop offset="0" stop-color="#7e1222"/><stop offset=".16" stop-color="#b81e33"/><stop offset=".42" stop-color="#e3384d"/>
        <stop offset=".6" stop-color="#d7263d"/><stop offset=".86" stop-color="#b01c31"/><stop offset="1" stop-color="#741020"/></linearGradient>
      <linearGradient id="scarf-fold" x1="0" x2="0" y1="96" y2="119" gradientUnits="userSpaceOnUse">
        <stop offset="0" stop-color="#fff" stop-opacity=".22"/><stop offset=".35" stop-color="#fff" stop-opacity="0"/>
        <stop offset=".7" stop-color="#000" stop-opacity="0"/><stop offset="1" stop-color="#000" stop-opacity=".28"/></linearGradient>
    </defs>
    <path d="M66 95 C81 108 119 108 134 95 C137 100 137 107 134 111 C119 121 81 121 66 111 C63 107 63 100 66 95 Z" fill="url(#scarf-wrap)"/>
    <path d="M66 95 C81 108 119 108 134 95 C137 100 137 107 134 111 C119 121 81 121 66 111 C63 107 63 100 66 95 Z" fill="url(#scarf-fold)"/>
    <path d="M68 101 C83 112 117 112 132 101" stroke="#000" stroke-opacity=".18" stroke-width="1.1" fill="none"/>
    <path d="M72 108 C87 116 113 116 128 108" stroke="#fff" stroke-opacity=".2" stroke-width=".9" fill="none" stroke-dasharray="2 2.4"/>
    <path d="M67 97 C65 101 65 106 67 110 M133 97 C135 101 135 106 133 110" stroke="#000" stroke-opacity=".22" stroke-width="1.4" fill="none" stroke-linecap="round"/>
    <path d="M90 107.5 C96 109.3 104 109.3 110 107.5" stroke="#fff" stroke-opacity=".35" stroke-width="1.4" fill="none" stroke-linecap="round"/>
    <g class="scarf-tails">
      <path d="M78 110 C74 122 70 134 66 146 L76 149 C79 137 82 125 84 113 Z" fill="#c21f34"/>
      <path d="M71 134 L80 137 M68 141 L78 144" stroke="#f7f4ee" stroke-width="2.4"/>
      <path d="M66 146 L76 149 M67 147 l-1.4 4 M70 148 l-.8 4 M73 149 l0 4 M76 150 l.6 4" stroke="#c21f34" stroke-width="1.3" stroke-linecap="round"/>
      <path d="M84 111 C86 122 87 131 86 140 L95 140 C95 131 93 121 90 111 Z" fill="#d7263d"/>
      <path d="M86 128 L94 128 M86 134 L95 134" stroke="#f7f4ee" stroke-width="2.2"/>
      <ellipse cx="84" cy="110" rx="6.5" ry="5.5" fill="#b51d30"/><path d="M80 108 Q84 112 88 108" stroke="#000" stroke-opacity=".2" fill="none"/>
    </g>
    <g class="bell"><path d="M104 112 l0 2.2" stroke="#8a6a1c" stroke-width="1"/>
      <circle cx="104" cy="118.5" r="4.6" fill="#f2c14e"/><circle cx="102.6" cy="116.9" r="1.5" fill="#fff6d2" opacity=".85"/>
      <path d="M100.2 119.7 Q104 122.1 107.8 119.7" stroke="#8a6a1c" stroke-width="1" fill="none"/><circle cx="104" cy="121.8" r=".9" fill="#6b4f12"/></g>
  </g>`;

/** A small cross mark over the head while the cat scolds */
const CROSS_SVG = `<g class="cross" transform="translate(54 42)"><path d="M-4 -1.5 Q-1.5 -1.5 -1.5 -4 M4 -1.5 Q1.5 -1.5 1.5 -4 M-4 1.5 Q-1.5 1.5 -1.5 4 M4 1.5 Q1.5 1.5 1.5 4" stroke="#e0364b" stroke-width="1.6" fill="none" stroke-linecap="round"/></g>`;

// Mouse on the cat's right, buttons pointing away from the cat
const M = MOUSE.y;
const MOUSE_SVG = `
  <g class="mouse">
    <defs><clipPath id="mouse-shape"><ellipse cx="0" cy="${M}" rx="10" ry="13"/></clipPath></defs>
    <ellipse cx="1.5" cy="${M + 5}" rx="11.5" ry="13.5" fill="rgba(0,0,0,.2)"/>
    <ellipse cx="0" cy="${M + 3}" rx="10" ry="13" fill="var(--mouse)"/>
    <ellipse cx="0" cy="${M + 3}" rx="10" ry="13" fill="rgba(0,0,0,.32)"/>
    <ellipse cx="0" cy="${M}" rx="10" ry="13" fill="var(--mouse)"/>
    <ellipse cx="0" cy="${M}" rx="10" ry="13" fill="url(#mouse-shine)"/>
    <g clip-path="url(#mouse-shape)">
      <rect class="mb mb-right" x="-10" y="${M + 2}" width="10" height="12"/>
      <rect class="mb mb-left" x="0" y="${M + 2}" width="10" height="12"/>
      <ellipse cx="-3" cy="${M - 5}" rx="4" ry="5" fill="#fff" opacity=".18"/>
    </g>
    <path d="M-9.6 ${M + 2.4} Q0 ${M} 9.6 ${M + 2.4} M0 ${M + 1.2} L0 ${M + 13}" stroke="rgba(0,0,0,.4)" stroke-width=".9" fill="none"/>
    <rect class="wheel" x="-1.6" y="${M + 3.5}" width="3.2" height="6" rx="1.6"/>
    <path class="wheel-ridges" d="M-1.1 ${M + 5} L1.1 ${M + 5} M-1.1 ${M + 6.5} L1.1 ${M + 6.5} M-1.1 ${M + 8} L1.1 ${M + 8}" stroke="rgba(255,255,255,.55)" stroke-width=".5"/>
    <ellipse cx="0" cy="${M}" rx="10" ry="13" fill="none" stroke="rgba(0,0,0,.45)" stroke-width="1.4"/>
  </g>`;
// Buttons point away from the cat, so its left button is on the viewer's right

// Laptop users get a touchpad where the mouse would be
const TOUCHPAD_SVG = `
  <g class="touchpad">
    <rect x="-13" y="${MOUSE.y - 8}" width="26" height="20" rx="4" fill="rgba(0,0,0,.22)"/>
    <rect x="-13" y="${MOUSE.y - 10}" width="26" height="20" rx="4" fill="var(--mouse)" stroke="rgba(0,0,0,.45)" stroke-width="1.5"/>
    <path d="M-13 ${MOUSE.y + 5} L13 ${MOUSE.y + 5}" stroke="rgba(0,0,0,.3)" stroke-width="1"/>
  </g>`;

/** A whole foreleg, shoulder to paw, so the paw never detaches from the body */
/**
 * A paw as the leg's rounded end: as wide as the wrist where they meet, a little
 * fuller at the toes, with two toe creases. Local +y points away from the leg.
 */
// The paw grows out of the wrist (its top tucks under the arm, no seam line); only the toes get a soft rim,
// so a white paw still reads against a white chest
/** A paw; the front ones get a domed top, so the sock meets the leg in a curve instead of a straight cut */
const pawShape = (cls: string, dome = false) => `<g class="${cls}"><path d="M-7.3 -5 C-7.6 2 -6 7 0 7.6 C6 7 7.6 2 7.3 -5 ${dome ? "C6 -8.4 -6 -8.4 -7.3 -5 " : ""}Z" fill="var(--paw)"/>` +
  `<path d="M-7.2 1.2 C-6.6 6 -4 7.6 0 7.6 C4 7.6 6.6 6 7.2 1.2" fill="none" stroke="rgb(0 0 0 / .16)" stroke-width=".8" stroke-linecap="round"/>` +
  `<path d="M-2.5 7.2 L-2.2 4.4 M2.5 7.2 L2.2 4.4" stroke="var(--seam)" stroke-width="1.1" fill="none" stroke-linecap="round"/></g>`;

/** Where the tail's tip is for a given bend: the far end turned around the tail's middle */
function tailTip(bend: number): Point {
  const a = (bend * Math.PI) / 180, o = { x: 170, y: 168 }, dx = 168 - o.x, dy = 108 - o.y;
  return { x: o.x + dx * Math.cos(a) - dy * Math.sin(a), y: o.y + dx * Math.sin(a) + dy * Math.cos(a) };
}

/** A tail as a filled shape, thick at the root and tapering to a round tip */
function taperedTail(w0: number, w1: number, bend = 0): string {
  const turn = (q: Point, deg: number) => {
    const a = (deg * Math.PI) / 180, o = { x: 170, y: 168 }, dx = q.x - o.x, dy = q.y - o.y;
    return { x: o.x + dx * Math.cos(a) - dy * Math.sin(a), y: o.y + dx * Math.sin(a) + dy * Math.cos(a) };
  };
  const P = [{ x: 124, y: 160 }, { x: 170, y: 168 }, turn({ x: 186, y: 134 }, bend * 0.55), turn({ x: 168, y: 108 }, bend)];
  const at = (t: number) => {
    const u = 1 - t;
    const x = u ** 3 * P[0].x + 3 * u * u * t * P[1].x + 3 * u * t * t * P[2].x + t ** 3 * P[3].x;
    const y = u ** 3 * P[0].y + 3 * u * u * t * P[1].y + 3 * u * t * t * P[2].y + t ** 3 * P[3].y;
    const tx = 3 * u * u * (P[1].x - P[0].x) + 6 * u * t * (P[2].x - P[1].x) + 3 * t * t * (P[3].x - P[2].x);
    const ty = 3 * u * u * (P[1].y - P[0].y) + 6 * u * t * (P[2].y - P[1].y) + 3 * t * t * (P[3].y - P[2].y);
    const len = Math.hypot(tx, ty), w = lerp(w0, w1, t);
    return { a: `${(x - (ty / len) * w).toFixed(1)} ${(y + (tx / len) * w).toFixed(1)}`, b: `${(x + (ty / len) * w).toFixed(1)} ${(y - (tx / len) * w).toFixed(1)}`, tip: { x, y, tx: tx / len, ty: ty / len } };
  };
  const pts = Array.from({ length: 13 }, (_, i) => at(i / 12));
  const end = pts[12].tip;
  const cap = `${(end.x + end.tx * w1 * 1.3).toFixed(1)} ${(end.y + end.ty * w1 * 1.3).toFixed(1)}`;
  return `M${pts.map((p) => p.a).join(" L")} Q${cap} ${pts[12].b} L${pts.map((p) => p.b).reverse().slice(1).join(" L")} Z`;
}

/**
 * A leg grows out of the body: over the body it lets the fur behind show
 * through, past the body's edge it is fur colored, and along the forearm it
 * shades into the paw color. No outline, no shoulder patch, nothing glued on.
 */
const arm = (paw: Paw) => `<g class="arm arm-${paw}" id="leg-${paw}">
    <defs><clipPath id="arm-clip-${paw}"><path class="limb"/></clipPath>
    <linearGradient id="arm-shade-${paw}" class="shade" gradientUnits="userSpaceOnUse"><stop offset="0" stop-color="var(--paw)" stop-opacity="0"/><stop offset="1" stop-color="var(--paw)"/></linearGradient></defs>
    <g clip-path="url(#arm-clip-${paw})"><rect x="-60" y="0" width="320" height="260" fill="var(--body)"/><rect x="-60" y="0" width="320" height="260" fill="url(#arm-shade-${paw})"/></g>
    <path class="limb-line"/>
    ${pawShape("pad", true)}</g>`;

/** Where the fur turns into paw color, as a fraction of the leg: a crisp sock, or Siamese points darkening slowly */
/** White sock length in units, counted back from the paw */
const SOCK_LENGTH = 2.5;
/** Siamese points darken over this many units above the paw */
const POINT_LENGTH = 22;

/**
 * A foreleg's outline: thick at the shoulder, slimmer at the wrist,
 * bowed a little at the elbow, with a rounded shoulder.
 */
function foreleg(s: Point, p: Point, paw: Paw): { d: string; edge: string; end: number } {
  // the elbow bows outwards, more when the leg is folded against the chest, less as it reaches
  const folded = Math.max(0, 72 - Math.hypot(p.x - s.x, p.y - s.y));
  const bow = 3 + folded * 0.17;
  const c = { x: (s.x + p.x) / 2 + (paw === "left" ? bow : -bow), y: (s.y + p.y) / 2 + folded * 0.05 };
  const at = (t: number) => {
    const u = 1 - t;
    const x = u * u * s.x + 2 * u * t * c.x + t * t * p.x, y = u * u * s.y + 2 * u * t * c.y + t * t * p.y;
    const tx = 2 * u * (c.x - s.x) + 2 * t * (p.x - c.x), ty = 2 * u * (c.y - s.y) + 2 * t * (p.y - c.y);
    const len = Math.hypot(tx, ty) || 1;
    // forearm muscle; the wrist ends slimmer than the paw, so the paw always covers the leg's end
    const w = lerp(10, 6.2, t) + Math.sin(t * Math.PI) * 1.1;
    return { a: { x: x - (ty / len) * w, y: y + (tx / len) * w }, b: { x: x + (ty / len) * w, y: y - (tx / len) * w } };
  };
  const pts = Array.from({ length: 9 }, (_, i) => at(i / 8));
  const n = (v: Point) => `${v.x.toFixed(1)} ${v.y.toFixed(1)}`;
  const side = (from: number, key: "a" | "b") => pts.slice(from).map((q) => n(q[key]));
  const limb = `M${side(0, "a").join(" L")} L${side(0, "b").reverse().join(" L")} Z`;
  // a round start exactly as wide as the leg there, so its sides run into it without a bump or a corner
  const root = `M${s.x - 10} ${s.y} A10 10 0 1 0 ${s.x + 10} ${s.y} A10 10 0 1 0 ${s.x - 10} ${s.y} Z`;
  // the edge starts a little below the shoulder, so the round start stays clean;
  // end: the leg's direction where it meets the paw (the curve's end, not the line from the shoulder)
  return { d: `${limb} ${root}`, edge: `M${side(2, "a").join(" L")} M${side(2, "b").join(" L")}`, end: Math.atan2(p.y - c.y, p.x - c.x) };
}

// Almond eyes: rounder below, the outer corner a little higher than the inner one
const ALMOND = {
  L: "M-9 0 A9 9 0 1 0 9 0 A9 9 0 1 0 -9 0 Z",
  R: "M-9 0 A9 9 0 1 0 9 0 A9 9 0 1 0 -9 0 Z",
};

/** Cross: the upper lid comes down slanted, low by the nose and high at the outer corner */
const ANGRY_LID = { outer: -6.2, inner: 0.2 };
const angryLid = (side: "L" | "R") => {
  // the left eye's inner corner is on its right (+x), the right eye's on its left
  const s = side === "L" ? 1 : -1;
  const o = ANGRY_LID.outer, n = ANGRY_LID.inner;
  return { fill: `M${-12 * s} -24 L${12 * s} -24 L${12 * s} ${n} Q0 ${(o + n) / 2 - 1.2} ${-12 * s} ${o} Z`, edge: `M${11 * s} ${n - 0.3} Q0 ${(o + n) / 2 - 1.5} ${-11 * s} ${o - 0.3}` };
};

const eye = (x: number, side: "L" | "R") => `
  <g class="eye eye-${side}" transform="translate(${x} 70) scale(1.15)">
    <defs><clipPath id="eye-clip-${side}"><path d="${ALMOND[side]}"/></clipPath></defs>
    <g class="eye-open">
      <path d="${ALMOND[side]}" fill="var(--eye${side})"/>
      <g clip-path="url(#eye-clip-${side})"><g class="pupil"><circle r="5.6" fill="#111"/></g>
        <circle class="glint" cx="-3.2" cy="-3.6" r="1.7" fill="#fff" opacity=".9"/><circle class="glint" cx="2.6" cy="2.4" r=".8" fill="#fff" opacity=".55"/>
        <g class="eyelid"><path d="M-12 -24 H12 V-12.5 Q0 -8 -12 -12.5 Z" fill="var(--body)"/><path d="M-11 -12.2 Q0 -7.6 11 -12.2" fill="none" stroke="var(--lid)" stroke-width="1.5" stroke-linecap="round"/></g>
        <g class="angry-lid"><path d="${angryLid(side).fill}" fill="var(--body)"/><path d="${angryLid(side).edge}" fill="none" stroke="var(--lid)" stroke-width="1.6" stroke-linecap="round"/></g></g>
    </g>
    <path class="eye-line" d="M-8 0 Q0 6 8 0 M${side === "L" ? "7 1 L10 -1.5" : "-7 1 L-10 -1.5"}" stroke="var(--lid)"/>
    <path class="eye-happy" d="M-7.5 3 Q0 -5 7.5 3" stroke="var(--lid)"/>
  </g>`;

/** Wider than tall, flat on top, full cheeks: a cat head, not a ball */
const HEAD = "M100 38 C125 38 142 49 145 68 C148 90 129 107 100 107 C71 107 52 90 55 68 C58 49 75 38 100 38 Z";

// a soft teardrop: narrow at the chest, round over the belly, closed in a curve above the seat
const BIB = "M87 92 C95 99 105 99 113 92 C122 103 128 121 127 141 C126 157 115 167 100 167 C85 167 74 157 73 141 C72 121 78 103 87 92 Z";

// pear shaped: narrow under the head, round and heavy where it sits
const BODY = "M81 86 C70 96 63 116 60 136 C58 152 62 165 72 170 C88 175 112 175 128 170 C138 165 142 152 140 136 C137 116 130 96 119 86 Z";

const ear = (side: Paw, outer: string, inner: string, tufts: string) => `
  <g class="ear ear-${side}"><g transform="translate(${side === "left" ? 76 : 124} 54) rotate(${side === "left" ? -6 : 6}) scale(1.14) translate(${side === "left" ? -76 : -124} -54)">
    <path d="${outer}" fill="var(--body)"/><path class="p-pointed" d="${outer}" fill="var(--accent)"/>
    <path d="${inner}" fill="var(--nose)" opacity=".55"/>
    <path class="m-fluffy" d="${tufts}" stroke="var(--belly)" stroke-width="1.1" stroke-linecap="round" fill="none" opacity=".9"/>
  </g></g>`;

const TEMPLATE = `
<svg viewBox="-24 0 224 222" xmlns="http://www.w3.org/2000/svg">
  <defs>
    <clipPath id="tail-tip"><rect x="150" y="90" width="50" height="42"/></clipPath>
    <clipPath id="clip-body"><path d="${BODY}"/></clipPath>
    <radialGradient id="body-shade" cx=".5" cy=".28" r=".78"><stop offset=".5" stop-color="#000" stop-opacity="0"/><stop offset="1" stop-color="#000" stop-opacity=".24"/></radialGradient>
    <linearGradient id="head-shade" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#fff" stop-opacity=".1"/><stop offset=".4" stop-color="#fff" stop-opacity="0"/><stop offset=".75" stop-color="#000" stop-opacity="0"/><stop offset="1" stop-color="#000" stop-opacity=".16"/></linearGradient>
    <mask id="outside-body" maskUnits="userSpaceOnUse" x="-60" y="0" width="320" height="260"><rect x="-60" y="0" width="320" height="260" fill="#fff"/><path d="${BODY}" fill="#000"/></mask>
    <linearGradient id="cap-shine" x1="0" y1="0" x2="0" y2="1">
      <stop offset="0" stop-color="#ffffff"/><stop offset="1" stop-color="#ebe5d8"/>
    </linearGradient>
    <!-- long-haired coats: edges break into tufts -->
    <filter id="fur" x="-25%" y="-25%" width="150%" height="150%">
      <feTurbulence type="fractalNoise" baseFrequency=".9 .35" numOctaves="1" seed="7"/>
      <feDisplacementMap in="SourceGraphic" scale="1.8" xChannelSelector="R" yChannelSelector="G"/>
    </filter>
    <filter id="chin-shadow" x="-30%" y="-100%" width="160%" height="300%"><feGaussianBlur stdDeviation="2.2"/></filter>
    <filter id="soft-fur" x="-10%" y="-10%" width="120%" height="120%"><feGaussianBlur stdDeviation=".45"/></filter>
    <linearGradient id="ear-inner" x1="0" y1="1" x2="0" y2="0">
      <stop offset="0" stop-color="var(--nose)" stop-opacity=".9"/><stop offset="1" stop-color="var(--nose)" stop-opacity=".35"/>
    </linearGradient>
    <linearGradient id="kb-deck" x1="0" y1="0" x2="1" y2="1">
      <stop offset="0" stop-color="#fff" stop-opacity=".35"/><stop offset="1" stop-color="#000" stop-opacity=".12"/>
    </linearGradient>
    <linearGradient id="kb-front" x1="0" y1="0" x2="0" y2="1">
      <stop offset="0" stop-color="#000" stop-opacity=".18"/><stop offset="1" stop-color="#000" stop-opacity=".42"/>
    </linearGradient>
    <radialGradient id="mouse-shine" cx=".35" cy=".3" r=".8">
      <stop offset="0" stop-color="#fff" stop-opacity=".45"/><stop offset=".55" stop-color="#fff" stop-opacity="0"/><stop offset="1" stop-color="#000" stop-opacity=".22"/>
    </radialGradient>
    <!-- light from the top left, shadow bottom right: volume on any coat -->
    <radialGradient id="shade" cx="35%" cy="25%" r="85%">
      <stop offset="0" stop-color="#fff" stop-opacity=".16"/>
      <stop offset=".55" stop-color="#fff" stop-opacity="0"/>
      <stop offset="1" stop-color="#000" stop-opacity=".3"/>
    </radialGradient>
    <clipPath id="clip-head"><path d="${HEAD}"/></clipPath>
    <clipPath id="over-keyboard" clipPathUnits="userSpaceOnUse"><rect x="-60" y="${KB_TOP - 4}" width="320" height="120"/></clipPath>
  </defs>
  ${SEASON_SVG}
  ${MOUSE_SVG}
  ${TOUCHPAD_SVG}
  <g class="lean">
  <g class="tail"><g class="tail-wag">
    <path class="tail-short" d="${taperedTail(4, 3.6)}" fill="var(--body)"/>
    <path class="tail-long" d="${taperedTail(5.5, 5)}" fill="var(--body)"/>
    <g class="p-pointed" clip-path="url(#tail-tip)"><path class="tail-short" d="${taperedTail(4, 3.6)}" fill="var(--accent)"/><path class="tail-long" d="${taperedTail(5.5, 5)}" fill="var(--accent)"/></g>
    <g class="xmas tail-bell" transform="translate(168 108)"><path d="M-4.5 1.5 C-2 -1.5 2 -1.5 4.5 1.5" stroke="#d7263d" stroke-width="2.6" fill="none" stroke-linecap="round"/>
      <g class="tail-bell-swing"><path d="M0 1.5 l0 2" stroke="#8a6a1c" stroke-width=".9"/><circle cy="7" r="3.6" fill="#f2c14e"/><circle cx="-1.1" cy="5.8" r="1.1" fill="#fff6d2" opacity=".85"/><circle cy="9.2" r=".75" fill="#6b4f12"/></g></g>
  </g></g>
  <g class="breath">
    <g class="feet">
      <g transform="translate(70 168) rotate(12) scale(1.05)">${pawShape("foot")}</g>
      <g transform="translate(130 168) rotate(-12) scale(1.05)">${pawShape("foot")}</g>
    </g>
    <g class="torso"><path d="${BODY}" fill="var(--body)"/>
    <g clip-path="url(#clip-body)">
      <path d="${BIB}" fill="var(--belly)"/>
      <path class="m-fluffy" d="M80 126 L84 114 L88 122 L92 110 L96 120 L100 108 L104 120 L108 110 L112 122 L116 114 L120 126 Z" fill="var(--belly)"/>
      <path class="p-bicolor" d="M0 138 C40 126 70 122 100 122 C130 122 160 126 200 138 L200 210 L0 210 Z" fill="var(--belly)"/>
      <g class="p-calico"><path d="M112 126 C124 120 140 126 141 140 C142 152 132 158 122 154 C114 150 106 136 112 126 Z" fill="var(--accent)"/><path d="M58 150 C62 140 74 138 80 146 C85 153 80 166 70 168 C62 169 56 160 58 150 Z" fill="var(--accent2)"/></g>
      <path class="p-tabby" stroke="var(--accent)" stroke-width="3.2" stroke-linecap="round" fill="none"
        d="M62 128 L77 133 M60 141 L75 145 M138 128 L123 133 M140 141 L125 145"/>
      <rect class="shade-body" x="50" y="80" width="100" height="100" fill="url(#body-shade)"/>
    </g></g>
    <g class="xmas scarf-back">
      <path d="M64 98 C66 88 80 83 100 83 C120 83 134 88 136 98 C133 102 128 101 126 99 C120 93 110 91 100 91 C90 91 80 93 74 99 C72 101 67 102 64 98 Z" fill="#8a1526"/>
      <path d="M66 96 C70 89 82 86 100 86" stroke="#000" stroke-opacity=".25" stroke-width="1" fill="none"/>
    </g>
    <g class="head"><g class="head-lag"><g transform="translate(8 0) scale(.92)">
      ${ear("left", "M58 62 C57 46 59 30 63 22 Q66 17 71 21 C79 28 88 36 94 45 Z", "M65 53 C64 43 65 34 67 29 Q69 26 72 29 C77 34 82 39 86 46 Z", "M68 50 Q63 41 65 32 M72 48 Q68 40 70 33 M76 47 Q74 41 76 36 M80 46 Q80 42 82 39")}
      ${ear("right", "M142 62 C143 46 141 30 137 22 Q134 17 129 21 C121 28 112 36 106 45 Z", "M135 53 C136 43 135 34 133 29 Q131 26 128 29 C123 34 118 39 114 46 Z", "M132 50 Q137 41 135 32 M128 48 Q132 40 130 33 M124 47 Q126 41 124 36 M120 46 Q120 42 118 39")}
      <g class="head-base"><path class="m-fluffy" d="M60 68 L48 77 L58 81 L49 89 L61 91 Z M140 68 L152 77 L142 81 L151 89 L139 91 Z" fill="var(--body)"/>
      <path class="head-shape" d="${HEAD}" fill="var(--body)"/>
      <path class="tufts" d="M56 76 L50.5 80.5 L57.5 81.5 L52.5 86 L59.5 86 Z M144 76 L149.5 80.5 L142.5 81.5 L147.5 86 L140.5 86 Z" fill="var(--body)"/></g>
      <g class="face-patterns" clip-path="url(#clip-head)"><g class="face-shift">
        <ellipse class="p-tuxedo p-bicolor" cx="100" cy="90" rx="19" ry="13" fill="var(--belly)"/>
        <g class="p-calico"><ellipse cx="74" cy="58" rx="26" ry="20" fill="var(--accent)"/><ellipse cx="130" cy="80" rx="18" ry="22" fill="var(--accent2)"/></g>
        <path class="p-tabby" stroke="var(--accent)" stroke-width="3.2" stroke-linecap="round" fill="none"
          d="M92 40 L94 52 M100 38 L100 53 M108 40 L106 52 M57 70 L70 73 M57 79 L70 79 M143 70 L130 73 M143 79 L130 79"/>
        <path class="m-blaze" d="M100 42 C99.5 56 97 70 92 86 L100 86 C100.5 70 101.5 56 100 42 Z" fill="var(--belly)"/>
        <g class="m-mustache" fill="var(--body)">
          <path d="M95.5 84 C94.5 79.5 97.5 77 101.5 76.5 C107 76 113 77 121 79 C122 85 120 91 115.5 93.5 C112 95 108.5 94.6 105.5 93.4 C103.5 94 101 92.6 99.5 91 C97.5 89.5 96 87 95.5 84 Z"/>
        </g>
        <path class="m-frosted" d="M88 50 l1 2.5 M93 46 l.6 2.4 M107 47 l-.8 2.4 M112 52 l-1 2.2 M85 57 l1.2 2 M115 58 l-1 2" stroke="var(--belly)" stroke-width="1" stroke-linecap="round" opacity=".7"/>
        <ellipse class="p-pointed" cx="100" cy="84" rx="23" ry="19" fill="var(--accent)" opacity=".92"/>
        <path class="shade-head" d="${HEAD}" fill="url(#head-shade)"/>
      </g></g>
      <g class="face-shift">${eye(78, "L")}${eye(122, "R")}
      <ellipse class="lick-tongue" cx="100" cy="94" rx="2.2" ry="1.8" fill="#e8798a" stroke="var(--mouth)" stroke-width=".5"/>
      <path class="mouth-flat" d="M95.2 94.6 Q97.6 91.4 100 92.4 Q102.4 91.4 104.8 94.6" stroke="var(--mouth)" stroke-width="1.3" fill="none" stroke-linecap="round" stroke-linejoin="round"/>
      <path class="nose" d="M96 84 L104 84 L100 89 Z" fill="var(--nose)"/>
      <path class="mouth" d="M100 89 Q96 94 92 92 M100 89 Q104 94 108 92" stroke="var(--mouth)" stroke-width="1.1" fill="none" stroke-linecap="round"/>
      <ellipse class="yawn" cx="100" cy="94" rx="4.5" ry="5.5" fill="#5a2630" stroke="var(--mouth)" stroke-width=".8"/>
      <g class="whiskers" stroke="var(--whisker)" fill="none" stroke-linecap="round">
        <g class="whiskers-l"><path d="M88 87 Q70 81 50 82" stroke-width="1"/><path d="M88 90 Q70 89 48 92" stroke-width=".9"/><path d="M88 92 Q71 96 52 101" stroke-width=".8"/></g>
        <g class="whiskers-r"><path d="M112 87 Q130 81 150 82" stroke-width="1"/><path d="M112 90 Q130 89 152 92" stroke-width=".9"/><path d="M112 92 Q129 96 148 101" stroke-width=".8"/></g>
      </g>
      </g>
      ${HAT_SVG}
      <ellipse class="pet-zone" cx="100" cy="62" rx="46" ry="40" fill="transparent"/>
    </g></g></g>
    ${arm("left")}${arm("right")}
    ${SCARF_SVG}
  </g></g>
  <g class="mug" transform="translate(186 190)">
    <ellipse cy="13" rx="8" ry="2" fill="rgba(0,0,0,.18)"/>
    <path d="M5.5 2.5 C10 2.5 10.5 9 5.5 9" stroke="#c9584a" stroke-width="2" fill="none"/>
    <path d="M-6 0 L6 0 L5.2 12 Q0 13.6 -5.2 12 Z" fill="#d9634f"/><ellipse rx="6" ry="1.8" fill="#5b3a29"/>
    <path d="M-3.5 4 L-3.2 10" stroke="#fff" stroke-opacity=".35" stroke-width="1.2" stroke-linecap="round"/>
    <g class="steam" stroke="#fff" stroke-opacity=".75" stroke-width="1.2" fill="none" stroke-linecap="round">
      <path style="--d:0s" d="M-2 -3 C-4 -6 0 -8 -2 -12"/><path style="--d:.7s" d="M2 -3 C0 -6 4 -8 2 -12"/></g>
  </g>
  <!-- the cat sits behind the keyboard: its seat and feet are hidden by it, and
       only the paws reaching onto the keys are drawn again in front of it -->
  <g class="keyboard"></g>
  <g clip-path="url(#over-keyboard)"><g class="lean-front"><ellipse class="paw-shadow" data-paw="right" rx="7" ry="2.2"/><ellipse class="paw-shadow" data-paw="left" rx="7" ry="2.2"/><use href="#leg-right"/><use href="#leg-left"/></g></g>
  <g class="caught-layer"><g class="caught-cursor"><path d="M0 0 L0 12 L3.1 9.2 L5.4 14 L7.4 13.1 L5.2 8.4 L9 8.3 Z" fill="#fff" stroke="#151515" stroke-width="1.1" stroke-linejoin="round"/></g></g>
  ${CROSS_SVG}
  <text class="zzz" x="140" y="40">z z</text>
  <text class="heart" x="100" y="30" text-anchor="middle">♥</text>
  <g class="bubbles"></g>
</svg>`;

/** Relative luminance, to pick whiskers that show on any coat */
function luminance(hex: string): number {
  const n = parseInt(hex.slice(1), 16);
  const [r, g, b] = [n >> 16, (n >> 8) & 255, n & 255].map((v) => v / 255);
  return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}

/** The color around the mouth: white on tuxedo and bicolor coats */
const muzzleColor = (skin: Skin): string =>
  skin.pattern === "tuxedo" || skin.pattern === "bicolor" ? skin.belly : skin.pattern === "pointed" ? skin.accent : skin.body;

const pawColor = (skin: Skin): string =>
  skin.pattern === "tuxedo" || skin.pattern === "bicolor" ? skin.belly
  : skin.pattern === "pointed" ? skin.accent
  : skin.body;

/** Draws the cat and the desk. Knows nothing about input or timing rules. */
export class CatView {
  private readonly svg: SVGSVGElement;
  private readonly bubbles: SVGGElement;
  private shown: Record<string, string> = {};
  private pressedCaps: Element[] = [];
  private paws: Record<Paw, Point> = { left: { ...REST.left }, right: { ...REST.right } };
  private lean = 0;
  /** How far the body sinks into a key press, and where the last key was, so the body leans after it */
  private dip = 0;
  private slide = 0;
  private lastWinX: number | null = null;
  private look: Point = { x: 0, y: 0 };
  /** Hat and scarf ends are springs dragged along by the body: angle and angular speed */
  private hatSpring = { a: 0, v: 0 };
  private tailSpring = { a: 0, v: 0 };
  private lastLean = 0;
  private lastDip = 0;
  private hat?: SVGGElement | null;
  private pom?: SVGGElement | null;
  private whiskers?: SVGGElement | null;
  private tailPaths?: { el: SVGPathElement; w0: number; w1: number }[];
  /** The tail's far half, the whiskers and the pompom lag behind the body the same way */
  private tailSpring2 = { a: 0, v: 0 };
  private whiskerSpring = { a: 0, v: 0 };
  private pomSpring = { a: 0, v: 0 };
  /** The head follows the body a beat late and nods into each key */
  private headSpring = { a: 0, v: 0 };
  private headLag?: SVGGElement | null;
  private tailBell?: SVGGElement | null;
  private leanFront?: SVGGElement | null;
  private mouseSpring = { a: 0, v: 0 };
  private lastLookX = 0;
  private lastBend = 0;
  private wasStern = false;
  private lastHunt: Pose["hunt"] = null;
  /** When the current hunt phase began, which side the leap went, and where it aimed (world units) */
  private huntAt = 0;
  private huntDir = 1;
  private prey: Point = { x: 100, y: 60 };
  private caughtCursor: SVGGElement | null = null;
  private tails?: SVGGElement | null;
  private typedX: number | null = null;
  private typedUntil = 0;
  private mouseOffset: Point = { x: 0, y: 0 };
  private readonly arms: Record<Paw, { limb: SVGPathElement; shade: SVGLinearGradientElement; pad: SVGGElement; edge: SVGPathElement }>;
  private pointed = false;
  private readonly leanGroup: SVGGElement;
  private readonly mouse: SVGGElement;
  private readonly keyboard: SVGGElement;
  private readonly touchpad: SVGGElement;
  private keyCenters = new Map<number, Point>();
  /** Where each paw last pressed a key, for keys the drawn keyboard lacks */
  private lastKey: Record<Paw, Point | null> = { left: null, right: null };
  private keyboardShape = "";
  private mouseX = MOUSE.x;

  constructor(host: HTMLElement) {
    host.innerHTML = TEMPLATE;
    this.svg = host.querySelector("svg")!;
    this.bubbles = this.svg.querySelector(".bubbles")!;
    this.leanGroup = this.svg.querySelector(".lean")!;
    this.mouse = this.svg.querySelector(".mouse")!;
    this.keyboard = this.svg.querySelector(".keyboard")!;
    this.touchpad = this.svg.querySelector(".touchpad")!;
    this.useKeyboard(FULL_KEYBOARD);
    const armOf = (paw: Paw) => ({ limb: this.svg.querySelector<SVGPathElement>(`.arm-${paw} .limb`)!, shade: this.svg.querySelector<SVGLinearGradientElement>(`.arm-${paw} .shade`)!, pad: this.svg.querySelector<SVGGElement>(`.arm-${paw} .pad`)!, edge: this.svg.querySelector<SVGPathElement>(`.arm-${paw} .limb-line`)! });
    this.arms = { left: armOf("left"), right: armOf("right") };
    this.twitchEars();
  }

  /** Now and then one ear flicks, twice, like a real cat listening */
  twitchEars(): void {
    setTimeout(() => {
      const ear = this.svg.querySelector(Math.random() < 0.5 ? ".ear-left" : ".ear-right")!;
      const flick = (delay: number) => setTimeout(() => {
        ear.classList.add("twitch");
        setTimeout(() => ear.classList.remove("twitch"), 130);
      }, delay);
      flick(0);
      flick(260);
      this.twitchEars();
    }, 4000 + Math.random() * 6000);
  }

  onPet(stroke: () => void): void {
    this.svg.querySelector(".pet-zone")!.addEventListener("pointermove", stroke);
  }

  paint(skin: Skin, keyboardColor: string, mouseColor: string): void {
    const vars: Record<string, string> = {
      body: skin.body, belly: skin.belly, accent: skin.accent, accent2: skin.accent2,
      eyeL: skin.eyeLeft, eyeR: skin.eyeRight, nose: skin.nose, paw: pawColor(skin),
      line: luminance(skin.body) < 0.35 ? "rgba(255,255,255,.55)" : "rgba(0,0,0,.5)",
      seam: luminance(pawColor(skin)) < 0.35 ? "rgba(255,255,255,.18)" : "rgba(0,0,0,.14)",
      whisker: luminance(skin.body) < 0.35 ? "rgba(255,255,255,.85)" : "rgba(40,36,40,.55)",
      lid: luminance(skin.body) < 0.35 ? "#e4ded3" : "#3a3236",
      // a muzzle split between white and black needs a mouth that shows on both
      mouth: skin.marks?.includes("mustache") ? "#8a8a92" : luminance(muzzleColor(skin)) < 0.35 ? "rgba(255,255,255,.6)" : "rgba(0,0,0,.55)",
      kb: keyboardColor, mouse: mouseColor,
    };
    for (const [name, value] of Object.entries(vars)) this.svg.style.setProperty(`--${name}`, value);
    this.svg.dataset.pattern = skin.pattern;
    this.pointed = skin.pattern === "pointed";
    this.svg.dataset.marks = (skin.marks ?? []).join(" ");
  }

  /** Dresses the cat for the season */
  setTheme(theme: Theme): void {
    this.set("theme", theme);
  }

  /** Draws the keyboard and pointer the user actually has in hand */
  showDevices(devices: Devices): void {
    this.useKeyboard(devices.keyboard.features);
    this.set("keyboard", devices.keyboard.laptop ? "laptop" : "external");
    this.set("pointer", devices.pointer.touchpad ? "touchpad" : "mouse");
  }

  render(pose: Pose): void {
    this.animate(pose);
    this.set("left", pose.left);
    this.set("right", pose.right);
    this.set("eyes", pose.eyes);
    this.set("drowsy", String(pose.drowsy > 0));
    this.set("sleeping", String(pose.sleeping));
    this.set("petting", String(pose.petting));

    this.set("excited", String(pose.excited));
    this.set("button", pose.button ?? "none");
    this.set("scroll", String(pose.scroll));
    this.set("caps", String(pose.capsLock));
    this.set("num", String(pose.numLock));
    this.set("slam", String(pose.slam));
    this.set("yawning", String(pose.yawning));
    this.set("hunting", String(pose.hunting));
    this.set("hunt", pose.hunt ?? "none");
    this.set("wink", pose.wink ?? "none");
    this.set("scolding", String(pose.scolding));
    this.set("stern", String(pose.stern));
    this.set("fretting", String(pose.fretting));
    this.set("celebrating", String(pose.celebrating));
    this.set("break", String(pose.onBreak));
    this.set("grooming", pose.grooming && !REDUCED_MOTION.matches ? pose.grooming : "none");
    this.set("button", pose.button ?? "none");
    // while typing the eyes and head follow the paw down to the key
    const typing = this.typedX !== null && performance.now() < this.typedUntil && !pose.scolding && !pose.stern && !this.dragging;
    // indignant, it types without looking down: it stares at you
    const want = pose.hunt === "caught" ? { x: this.huntDir * 0.45, y: 0.95 } : pose.hunt === "missed" && performance.now() - this.huntAt > 300 ? { x: -this.huntDir * 0.25, y: 0.55 } : pose.stern ? { x: 0, y: -0.1 } : pose.grooming && !REDUCED_MOTION.matches ? { x: pose.grooming === "left" ? 0.3 : -0.3, y: 0.6 } : typing ? { x: Math.max(-1, Math.min(1, (this.typedX! - PIVOT.x) / 60)), y: 0.9 } : pose.gaze;
    this.look = approach(this.look, want, typing ? 0.35 : 0.2);
    const { x, y } = this.look;
    // drowsy: heavy lids, and past halfway the head nods off slowly and jerks back awake
    const nod = this.nod(pose.drowsy);
    const lid = pose.drowsy > 0 ? Math.min(0.95, 0.25 + pose.drowsy * 0.5 + nod * 0.3) : 0;
    this.vars({
      "lid-drop": lid.toFixed(3), droop: pose.drowsy.toFixed(3),
      // pupils, head and the mouse all follow the pointer, each a little less
      px: `${(x * 3.2).toFixed(1)}px`, py: `${(y * 2.6).toFixed(1)}px`,
      fx: `${(2.5 + x * 5).toFixed(1)}px`, fy: `${(y * 2.5).toFixed(1)}px`,
      hx: `${(x * 2.5).toFixed(1)}px`, hy: `${(y * 1.6 + nod * 5).toFixed(1)}px`, tilt: `${(x * 5 - nod * 6).toFixed(1)}deg`,
    });

    const down = [pose.pressed, pose.chord, pose.keyOf.left, pose.keyOf.right].filter((c) => c !== null)
      .flatMap((c) => [...this.keyboard.querySelectorAll(`[data-code="${c}"]`)]);
    if (down.length !== this.pressedCaps.length || down.some((c, i) => c !== this.pressedCaps[i])) {
      this.pressedCaps.forEach((c) => c.classList.remove("down"));
      down.forEach((c) => c.classList.add("down"));
      this.pressedCaps = down;
    }
  }

  /** Redraws the keyboard when the one in use has a different layout */
  private useKeyboard(features: KeyboardFeatures): void {
    const shape = JSON.stringify(features);
    if (shape === this.keyboardShape) return;
    this.keyboardShape = shape;
    const drawing = drawKeyboard(features);
    this.keyboard.innerHTML = drawing.markup;
    this.keyCenters = drawing.centers;
    this.lastKey = { left: null, right: null };
    this.mouseX = drawing.mouseX;
    this.touchpad.setAttribute("transform", `translate(${drawing.mouseX.toFixed(1)} 0)`);
    this.pressedCaps = [];
  }

  /** Springs the body, arms and mouse towards where the pose wants them */
  private animate(pose: Pose): void {
    // a hunt takes the paw off the mouse
    const onMouse = !(pose.hunt && !REDUCED_MOTION.matches) && (pose.right === "mouse" || pose.right === "click");
    // the body follows the paw: it leans towards the key and sinks a little into the press
    const now = performance.now();
    const keyX = PAWS.map((paw) => (pose[paw] === "key" ? this.keyX(paw, pose) : null)).find((x) => x !== null) ?? null;
    if (keyX !== null) { this.typedX = keyX; this.typedUntil = now + 380; }
    const typing = this.typedX !== null && now < this.typedUntil;
    const dance = pose.celebrating && !REDUCED_MOTION.matches ? Math.sin(now / 210) : null;
    const hunt = REDUCED_MOTION.matches ? null : pose.hunt;
    const huntSide = Math.max(-1, Math.min(1, pose.gaze.x));
    const wiggle = hunt === "wiggle" ? Math.sin(now / 52) : 0;
    const since = now - this.huntAt;
    const hold = this.holdPoint();
    const leanTo = hunt === "pounce" ? this.huntDir * 9 : hunt === "caught" ? Math.max(-7, Math.min(7, (hold.x - 100) * 0.12)) : hunt === "missed" ? (since < 260 ? this.huntDir * 8 : -this.huntDir * 3) : hunt ? huntSide * 4 + wiggle * 3.2 : dance !== null ? dance * 7 : onMouse ? LEAN_DEG : typing ? Math.max(-KEY_LEAN_MAX, Math.min(KEY_LEAN_MAX, (this.typedX! - PIVOT.x) * KEY_LEAN)) : 0;
    this.lean = lerp(this.lean, leanTo, hunt === "pounce" ? 0.45 : hunt === "wiggle" ? 0.35 : hunt ? 0.12 : onMouse ? 0.2 : keyX !== null ? 0.3 : 0.07);
    // dragged across the screen, the body lags behind the window and swings back
    const winX = typeof window === "undefined" ? 0 : window.screenX;
    const moved = this.lastWinX === null ? 0 : winX - this.lastWinX;
    this.lastWinX = winX;
    if (!REDUCED_MOTION.matches) this.lean += Math.max(-3, Math.min(3, -moved * 0.12));
    // reaching for the mouse, the cat shifts its whole body that way instead of stretching one leg
    this.slide = lerp(this.slide, onMouse ? MOUSE_SLIDE : hunt === "wiggle" ? wiggle * 1.6 : hunt === "pounce" ? this.huntDir * 6 : hunt === "caught" ? Math.max(-6, Math.min(6, (hold.x - 100) * 0.12)) : 0, hunt ? 0.35 : 0.15);
    // sinks into a key press; rises a little in a big yawning stretch
    // the crouch deepens through the wiggle: coiling up before the leap
    // after landing: hunched over the prize, or a sheepish little sink after the miss
    const crouch = hunt === "stalk" ? 5 : hunt === "wiggle" ? 6.5 + Math.abs(wiggle) * 0.8 : hunt === "caught" ? 4 + Math.max(0, hold.y - 166) * 0.45 : hunt === "missed" ? 2 : 0;
    this.dip = hunt === "pounce" ? lerp(this.dip, -11, 0.5) : crouch ? lerp(this.dip, crouch, 0.18) : lerp(this.dip, dance !== null ? -Math.abs(dance) * 3 : keyX !== null ? (pose.slam ? 3.2 : 1.6) : pose.yawning ? -3 : 0, dance !== null ? 0.3 : keyX !== null ? 0.45 : 0.08);
    const lastMouseX = this.mouseOffset.x;
    // the mouse only slides outwards and up/down, never onto the keyboard
    this.mouseOffset = approach(this.mouseOffset, onMouse ? { x: Math.min(1, pose.gaze.x * 6), y: pose.gaze.y * 3 } : { x: 0, y: 0 }, 0.3);
    // pushed sideways it tips a little and settles; a click presses it down
    const mouseTilt = +spring(this.mouseSpring, 0, 0.25, 0.25, (this.mouseOffset.x - lastMouseX) * 1.6, 8);
    const press = pose.right === "click" ? 0.6 : 0;
    this.leanGroup.setAttribute("transform", `translate(${this.slide.toFixed(2)} ${this.dip.toFixed(2)}) rotate(${this.lean.toFixed(2)} ${PIVOT.x} ${PIVOT.y})`);
    if (pose.stern && !this.wasStern && !REDUCED_MOTION.matches) {
      this.dip -= 3.5;
      this.headSpring.v -= 2.2;
      this.hatSpring.v += 2.5;
    }
    this.wasStern = pose.stern;
    // springs carry the hunt: the head ducks into the crouch, the leap flings hat and tail, the landing squashes
    if (hunt !== this.lastHunt) {
      this.huntAt = now;
      if (hunt === "pounce") {
        // the leap is aimed once, at where the prey was: if it slips away, the paws hit empty air
        this.huntDir = (pose.pointer ? pose.pointer.x - 100 : huntSide) >= 0 ? 1 : -1;
        this.prey = this.preyPoint(pose);
      }
    }
    if (hunt !== this.lastHunt && !REDUCED_MOTION.matches) {
      if (hunt === "stalk") { this.headSpring.v += 1.4; this.tailSpring2.v -= 3; }
      if (hunt === "pounce") { this.headSpring.v -= 2.6; this.hatSpring.v -= 4; this.pomSpring.v -= 6; this.tailSpring2.v += 9; }
      if (hunt === "caught" || hunt === "missed") { this.dip += 5; this.hatSpring.v += 3; this.pomSpring.v += 5; this.tailSpring.v += 4; }
      if (hunt === "caught") this.tailSpring2.v += 8;
      if (hunt === "missed") { this.headSpring.v += 2.4; this.whiskerSpring.v += 4; }
    }
    if (hunt === "wiggle") this.tailSpring2.v += Math.cos(now / 52) * 0.9;
    this.lastHunt = hunt;
    this.placeCaughtCursor(hunt === "caught");
    this.leanFront ??= this.svg.querySelector<SVGGElement>(".lean-front");
    this.leanFront?.setAttribute("transform", this.leanGroup.getAttribute("transform")!);
    this.swingAccessories();
    this.mouse.setAttribute("transform", `translate(${(this.mouseX + this.mouseOffset.x).toFixed(1)} ${(this.mouseOffset.y + press).toFixed(1)}) rotate(${mouseTilt.toFixed(2)} 0 ${MOUSE.y})`);

    for (const paw of PAWS) {
      const pressing = pose[paw] === "key" || (paw === "right" && pose.right === "click");
      const s = SHOULDER[paw];
      const goal = this.pawTarget(paw, pose);
      const target = withinReach(s, leaned({ x: goal.x - this.slide, y: goal.y - this.dip }, -this.lean));
      this.paws[paw] = approach(this.paws[paw], target, pressing ? 0.55 : pose.hunt === "pounce" ? 0.42 : pose.hunt === "caught" ? 0.3 : 0.22);
      // the paw lifts while travelling and lands on the target: an arc, not a slide
      const lift = Math.min(9, Math.hypot(target.x - this.paws[paw].x, target.y - this.paws[paw].y) * 0.45);
      const p = { x: this.paws[paw].x, y: this.paws[paw].y - lift };
      const n = (v: number) => v.toFixed(1);
      const leg = foreleg(s, p, paw);
      this.arms[paw].limb.setAttribute("d", leg.d);
      this.arms[paw].edge.setAttribute("d", leg.edge);
      const len = Math.hypot(p.x - s.x, p.y - s.y) || 1;
      const { from, span } = this.pointed ? { from: Math.max(0.15, 1 - POINT_LENGTH / len), span: Math.min(0.6, 10 / len) } : { from: Math.max(0.3, 1 - SOCK_LENGTH / len), span: 2 / len };
      // measured back from the paw along the wrist, so the sock's edge sits square across it
      const along = (t: number) => ({ x: n(p.x - Math.cos(leg.end) * len * (1 - t)), y: n(p.y - Math.sin(leg.end) * len * (1 - t)) });
      const a = along(from), b = along(from + span);
      const shade = this.arms[paw].shade;
      shade.setAttribute("x1", a.x); shade.setAttribute("y1", a.y); shade.setAttribute("x2", b.x); shade.setAttribute("y2", b.y);
      // the paw squashes while it presses, more on a hard Enter
      const slam = pressing && pose.slam;
      const [sx, sy] = slam ? [1.14, 0.7] : pressing ? [1, 0.83] : [0.86, 1];
      // a contact shadow on the keys: faint while the paw hovers, darker as it lands
      const shadow = this.svg.querySelector<SVGEllipseElement>(`.paw-shadow[data-paw="${paw}"]`);
      if (shadow) {
        const over = p.y + lift > KB_TOP - 1;
        shadow.setAttribute("cx", n(p.x)); shadow.setAttribute("cy", n(p.y + lift + 5));
        shadow.setAttribute("opacity", over ? Math.max(0, 0.32 - lift * 0.035).toFixed(2) : "0");
      }
      // the paw points along the leg, so the two read as one piece
      const turn = (leg.end * 180) / Math.PI - 90;
      this.arms[paw].pad.setAttribute("transform", `translate(${n(p.x)} ${n(p.y)}) rotate(${turn.toFixed(1)}) scale(${sx} ${sy})`);
    }
  }

  private dragging = false;

  /** Picked up: paws dangle, feet hang, a startled face; put down: a little landing bounce */
  private landingTimer: ReturnType<typeof setTimeout> | undefined;

  setDragging(on: boolean): void {
    if (this.dragging === on) return;
    this.dragging = on;
    this.set("dragging", String(on));
    if (on) return;
    this.svg.classList.remove("landing");
    void this.svg.getBoundingClientRect();
    this.svg.classList.add("landing");
    // the landing replaces the breathing animation: once it is over, the cat breathes again
    clearTimeout(this.landingTimer);
    this.landingTimer = setTimeout(() => this.svg.classList.remove("landing"), 400);
  }

  /**
   * Cloth lags behind the body: when the body turns or sinks, the hat wobbles
   * on the head and the scarf ends swing, then settle. The scarf ends hang with
   * gravity, so they stay near vertical while the body leans.
   */
  private swingAccessories(): void {
    if (REDUCED_MOTION.matches) return;
    this.hat ??= this.svg.querySelector<SVGGElement>(".hat");
    this.tails ??= this.svg.querySelector<SVGGElement>(".scarf-tails");
    const turn = this.lean - this.lastLean, sink = this.dip - this.lastDip;
    this.lastLean = this.lean; this.lastDip = this.dip;
    const headLag = spring(this.headSpring, 0, 0.2, 0.24, -turn * 0.7 + sink * 0.8, 6);
    this.headLag ??= this.svg.querySelector<SVGGElement>(".head-lag");
    this.headLag?.setAttribute("transform", `rotate(${headLag.toFixed(2)} 100 104)`);
    const hat = spring(this.hatSpring, 0, 0.14, 0.2, -turn * 0.8 + sink * 0.9, 10);
    const tails = spring(this.tailSpring, -this.lean * 0.85, 0.07, 0.14, -turn * 0.6 - sink * 1.2, 24);
    this.hat?.setAttribute("transform", `rotate(${hat.toFixed(2)} 112 44)`);
    const t = performance.now();
    const lookTurn = this.look.x - this.lastLookX;
    this.lastLookX = this.look.x;
    // the pompom hangs off the tip: it swings with the hat and bobs on its own
    this.pom ??= this.svg.querySelector<SVGGElement>(".hat-pom");
    const pom = spring(this.pomSpring, Math.sin(t / 1800) * 4, 0.09, 0.12, -this.hatSpring.v * 0.5 + sink * 0.9, 16);
    this.pom?.setAttribute("transform", `rotate(${pom.toFixed(2)} 146 28)`);
    // whiskers trail the head when it turns
    this.whiskers ??= this.svg.querySelector<SVGGElement>(".whiskers");
    const wh = spring(this.whiskerSpring, 0, 0.22, 0.2, -turn * 0.8 - lookTurn * 6, 7);
    this.whiskers?.setAttribute("transform", `rotate(${wh.toFixed(2)} 100 88)`);
    // the far half of the tail lags and curls, with a slow idle curl of its own
    this.tailPaths ??= [...this.svg.querySelectorAll<SVGPathElement>(".tail-short, .tail-long")].map((el) => ({ el, w0: el.classList.contains("tail-long") ? 5.5 : 4, w1: el.classList.contains("tail-long") ? 5 : 3.6 }));
    const bend = spring(this.tailSpring2, Math.sin(t / 1400) * 7, 0.06, 0.1, -turn * 1.3 + sink * 1.8, 20);
    if (Math.abs(bend - this.lastBend) > 0.05) {
      this.lastBend = bend;
      for (const { el, w0, w1 } of this.tailPaths) el.setAttribute("d", taperedTail(w0, w1, bend));
      const tip = tailTip(bend);
      this.tailBell ??= this.svg.querySelector<SVGGElement>(".tail-bell");
      this.tailBell?.setAttribute("transform", `translate(${tip.x.toFixed(1)} ${tip.y.toFixed(1)}) rotate(${(bend * 0.6).toFixed(1)})`);
    }
    this.tails?.setAttribute("transform", `rotate(${tails.toFixed(2)} 84 110)`);
  }

  /** A point of the cat's body, as it is placed now: leaned, slid and sunk */
  private toWorld(p: Point): Point {
    const q = leaned(p, this.lean);
    return { x: q.x + this.slide, y: q.y + this.dip };
  }

  /** The key a paw is on: its own key, else the modifier it holds in a shortcut, else the last key */
  private keyFor(paw: Paw, pose: Pose): number | null {
    return pose.keyOf[paw] ?? (pose.chord !== null && paw === "left" ? pose.chord : pose.pressed);
  }

  /** Where on the keyboard a paw is pressing, if it is */
  private keyX(paw: Paw, pose: Pose): number | null {
    const code = this.keyFor(paw, pose);
    return code === null ? null : this.keyCenters.get(code)?.x ?? null;
  }

  /** Where the hunt puts each paw: tucked in, cocked high, swung down on the prey, then the ending */
  private huntPaw(paw: Paw, pose: Pose): Point {
    const now = performance.now(), since = now - this.huntAt, dir = this.huntDir;
    // the paw on the prey's side leads; the other comes in under the chin
    const lead = (paw === "left") === (dir > 0);
    if (pose.hunt === "stalk" || pose.hunt === "wiggle") {
      const knead = pose.hunt === "wiggle" ? Math.sin(now / 90 + (paw === "left" ? 0 : Math.PI)) * 1.5 : 0;
      return { x: REST[paw].x + (paw === "left" ? -5 : 5), y: REST[paw].y + 9 + knead };
    }
    if (pose.hunt === "pounce") {
      // first both paws rear up beside the head, then they swing out and down onto the prey together
      if (since < 120) {
        // cocked: each paw rears up on its own side, beside the cheek, never in front of the face
        const s = this.toWorld(SHOULDER[paw]);
        return { x: s.x + (paw === "left" ? 20 : -20), y: s.y - 24 };
      }
      return this.slap(lead);
    }
    if (pose.hunt === "caught") {
      // pins it down on the desk edge, then lifts the lead paw for a peek at the prize
      const hold = this.holdPoint();
      // two peeks at the prize during the hold, then the paws ease off just before letting go
      const peekAt = (from: number) => (since > from && since < from + 480 ? Math.sin(Math.PI * (since - from) / 480) : 0);
      const peek = peekAt(420) + peekAt(2000);
      // one paw pins it; the other rests on its own side of the desk instead of reaching across the body
      return lead
        ? { x: hold.x + dir * (2 + peek * 3), y: hold.y - 1 - peek * 7 }
        : ownSide(paw, { x: REST[paw].x - dir * 4, y: Math.min(hold.y + 2, 184) });
    }
    // missed: the paws slap empty air, then one comes up to the mouth for a casual lick, as if nothing happened
    if (since < 260) return this.slap(lead);
    if (lead) return { x: REST[paw].x, y: REST[paw].y + 4 };
    const lick = Math.sin(now / 95) * 1.6;
    return this.toWorld({ x: 100 - dir * 11, y: 88 + lick });
  }

  /** Both paws come down on the prey: the lead one on top, the other just under it, both below the chin */
  private slap(lead: boolean): Point {
    const dir = this.huntDir;
    const p = { x: this.prey.x + (lead ? dir * 2 : -dir * 9), y: this.prey.y + (lead ? -3 : 7) };
    // the trailing paw never crosses far over the body: it stops just past the middle
    return lead ? p : ownSide(dir > 0 ? "right" : "left", p);
  }

  /** Where the pointer was when the leap began, in world units, within reach of the paws */
  private preyPoint({ pointer, gaze }: Pose): Point {
    // the real spot when known: on the desk, beside the head, wherever it really is within reach
    if (pointer) return { x: Math.max(-14, Math.min(190, pointer.x)), y: Math.max(20, Math.min(196, pointer.y)) };
    const head = this.toWorld({ x: 100, y: 62 });
    const x = Math.max(-0.95, Math.min(0.95, gaze.x)), y = Math.max(-0.6, Math.min(0.8, gaze.y));
    // the swipe goes out to the side at chin height or lower, so the arms sweep beside the face, not across it
    return { x: head.x + x * 80, y: Math.max(head.y + 40, head.y + y * 70) };
  }

  /** Caught on the desk, it stays pinned right there; caught in the air, it is pulled down to the desk edge */
  private holdPoint(): Point {
    return { x: Math.max(44, Math.min(156, this.prey.x)), y: Math.max(166, Math.min(194, this.prey.y)) };
  }

  /** The cursor drawn between the paws while it is caught */
  private placeCaughtCursor(show: boolean): void {
    this.caughtCursor ??= this.svg.querySelector<SVGGElement>(".caught-cursor");
    if (!this.caughtCursor) return;
    this.caughtCursor.toggleAttribute("data-on", show);
    if (!show) return;
    // drawn over the keyboard, so a cursor pinned on the keys stays in sight; it moves with the body
    this.caughtCursor.parentElement?.setAttribute("transform", this.leanGroup.getAttribute("transform")!);
    // held under the paw that pins it (it stays put while the other paw lifts to peek), tip poking out
    const pin = this.paws[this.huntDir > 0 ? "left" : "right"];
    this.caughtCursor.setAttribute("transform", `translate(${(pin.x - 5 + this.huntDir * 9).toFixed(1)} ${(pin.y - 21).toFixed(1)}) rotate(${(this.huntDir * 22).toFixed(0)} 4.5 7) scale(1.55)`);
  }

  private pawTarget(paw: Paw, pose: Pose): Point {
    if (this.dragging) {
      const s = this.toWorld(SHOULDER[paw]);
      const sway = Math.sin(performance.now() / 160 + (paw === "left" ? 0 : 1.4)) * 2.5;
      return { x: s.x + (paw === "left" ? 4 : -4) + sway, y: s.y + 50 };
    }
    if (pose.hunt && !REDUCED_MOTION.matches) return this.huntPaw(paw, pose);
    // grooming: the paw comes up to the mouth and bobs with each lick
    if (pose.grooming === paw && !REDUCED_MOTION.matches) {
      return this.toWorld({ x: paw === "left" ? 111 : 89, y: 89 + Math.sin(performance.now() / 120) * 1.8 });
    }
    if (paw === "right" && (pose.right === "mouse" || pose.right === "click")) {
      // fingers move onto the button being pressed; the wheel gets a rolling nudge
      const press = pose.button === "left" ? { x: 3.5, y: 3 }
        : pose.button === "right" ? { x: -3.5, y: 3 }
        : pose.button === "middle" || pose.scroll ? { x: 0, y: 3.5 }
        : { x: 0, y: 0 };
      const roll = pose.scroll ? Math.sin(performance.now() / 40) * 1.2 : 0;
      return {
        x: this.mouseX + this.mouseOffset.x + press.x,
        y: MOUSE.y - 5 + this.mouseOffset.y + press.y + roll + (pose.right === "click" ? 1.5 : 0),
      };
    }
    if (pose.swat && paw === "right") {
      const s = this.toWorld(SHOULDER.right);
      return { x: s.x + pose.gaze.x * MAX_REACH, y: s.y + 20 + pose.gaze.y * 30 };
    }
    if (pose.celebrating) {
      // paws up over the head, waving in turns
      const beat = Math.sin(performance.now() / 160 + (paw === "left" ? 0 : Math.PI));
      return this.toWorld({ x: paw === "left" ? 146 + beat * 3 : 54 - beat * 3, y: 58 + beat * 7 });
    }
    if (pose.yawning) {
      // stretch: both paws reach out over the keyboard
      return { x: REST[paw].x + (paw === "left" ? 10 : -10), y: REST[paw].y + 22 };
    }
    if (pose[paw] === "key") {
      // in a shortcut the cat's left paw (outer side of the keyboard) holds the modifier
      const code = this.keyFor(paw, pose);
      const key = code === null ? undefined : this.keyCenters.get(code);
      if (key) return (this.lastKey[paw] = { x: key.x, y: key.y - 1 });
      // a key the drawn keyboard lacks (volume, media): stay on the last key rather than land on another
      return this.lastKey[paw] ?? this.toWorld(REST[paw]);
    }
    return this.toWorld(REST[paw]);
  }

  /** A keycap label that pops up from the paw that typed it */
  bubble({ label, paw, at }: Bubble): void {
    if (at === "head") return this.say(label);
    const width = 8 + label.length * 5.2;
    const x = at === "mouse" ? this.mouseX + this.mouseOffset.x : REST[paw].x + (paw === "left" ? 26 : -26);
    const y = at === "mouse" ? 167 : 136;
    const g = document.createElementNS("http://www.w3.org/2000/svg", "g");
    g.setAttribute("class", "bubble");
    // rapid clicks replace the mouse label instead of stacking copies
    if (at === "mouse") this.bubbles.querySelector(".bubble[data-at=mouse]")?.remove();
    g.dataset.at = at;
    g.innerHTML = `<rect x="${x - width / 2}" y="${y}" width="${width}" height="12" rx="3"/><text x="${x}" y="${y + 9}" text-anchor="middle"></text>`;
    g.querySelector("text")!.textContent = label;
    this.bubbles.append(g);
    if (this.bubbles.childElementCount > 4) this.bubbles.firstElementChild?.remove();
    g.addEventListener("animationend", () => g.remove());
  }

  /** A speech bubble over the head that stays long enough to read, its tail pointing at the cat */
  private say(text: string): void {
    this.bubbles.querySelector(".speech")?.remove();
    const width = Math.min(190, 14 + [...text].length * 4.7);
    const x = Math.max(-20 + width / 2, Math.min(196 - width / 2, 100));
    const NS = "http://www.w3.org/2000/svg";
    const g = document.createElementNS(NS, "g");
    g.setAttribute("class", "speech");
    g.innerHTML = `<rect x="${(x - width / 2).toFixed(1)}" y="3" width="${width.toFixed(1)}" height="15" rx="7.5"/><path d="M96 17.5 L100 23 L104 17.5 Z"/>`;
    const label = document.createElementNS(NS, "text");
    label.setAttribute("x", x.toFixed(1));
    label.setAttribute("y", "13.4");
    label.setAttribute("text-anchor", "middle");
    label.textContent = text; // text, never markup
    g.append(label);
    this.bubbles.append(g);
    g.addEventListener("animationend", () => g.remove());
  }

  /** 0..1: how far the head has sunk in its nodding-off cycle; a slow sink, then a quick jerk awake */
  private nodPhase = 0;
  private nodAt = -1;
  /** The cycle's phase is advanced by elapsed time: the period shortens as it gets sleepier, and a phase
   *  taken from the clock modulo that period jumps around every frame (the cat shook) */
  private nod(drowsy: number): number {
    const now = performance.now();
    const dt = this.nodAt < 0 ? 0 : Math.min(250, Math.max(0, now - this.nodAt));
    this.nodAt = now;
    if (drowsy < 0.35 || REDUCED_MOTION.matches) { this.nodPhase = 0; return 0; }
    const period = 4800 - drowsy * 1200;
    this.nodPhase = (this.nodPhase + dt / period) % 1;
    const p = this.nodPhase;
    const sink = p < 0.82 ? (p / 0.82) ** 2.2 : Math.max(0, 1 - (p - 0.82) / 0.05);
    return sink * Math.min(1, (drowsy - 0.35) / 0.4);
  }

  private vars(values: Record<string, string>): void {
    for (const [name, value] of Object.entries(values)) {
      if (this.shown[`--${name}`] === value) continue;
      this.shown[`--${name}`] = value;
      this.svg.style.setProperty(`--${name}`, value);
    }
  }

  private set(name: string, value: string): void {
    if (this.shown[name] === value) return;
    this.shown[name] = value;
    this.svg.dataset[name] = value;
  }
}

/** Keeps a paw on its own half of the body, at most a little past the middle */
function ownSide(paw: Paw, p: Point): Point {
  const side = paw === "left" ? 1 : -1;
  const x = side > 0 ? Math.max(p.x, 92) : Math.min(p.x, 108);
  return { x, y: p.y };
}
