// Runs inside the exporter's offscreen window. Draws the real CatView and
// exposes helpers the exporter calls to isolate one part of the cat at a time.
import type { Pose } from "../../src/domain/cat";
import { PRESET_SKINS } from "../../src/domain/catalog";
import { labelForScanCode } from "../../src/domain/keyboard";
import { CatView } from "../../src/renderer/catView";

const STILL: Pose = { left: "rest", right: "rest", eyes: "open", gaze: { x: 0, y: 0 }, pressed: null, keyOf: { left: null, right: null }, sleeping: false, petting: false, excited: false, button: null, scroll: 0, capsLock: false, numLock: true, chord: null, slam: false, yawning: false, hunting: false, swat: false, wink: null, scolding: false, stern: false, fretting: false, proud: false, celebrating: false, onBreak: false, hunt: null, pointer: null, drowsy: 0 };

/**
 * Each exported layer: the parts to show, plus tweaks to draw them at rest.
 * Everything that bends or moves on its own (tail, legs, paws, eyes, keyboard,
 * mouse, snow) is drawn live by the native renderer from the same numbers.
 */
const LAYERS: Record<string, { show: string; css?: string }> = {
  torso: { show: ".torso" },
  feet: { show: ".feet" },
  "ear-left": { show: ".ear-left" },
  "ear-right": { show: ".ear-right" },
  "head-base": { show: ".head-base" },
  "head-shape": { show: ".head-shape", css: ".head-shape { fill: #fff !important; }" },
  face: { show: ".face-patterns", css: ".face-patterns { clip-path: none !important; }" },
  nose: { show: ".nose" },
  mouth: { show: ".mouth" },
  "mouth-flat": { show: ".mouth-flat", css: ".mouth-flat { opacity: 1 !important; }" },
  "lick-tongue": { show: ".lick-tongue", css: ".lick-tongue { opacity: 1 !important; }" },
  "brow-l": { show: ".brow-l", css: ".brows { opacity: 1 !important; }" },
  "brow-r": { show: ".brow-r", css: ".brows { opacity: 1 !important; }" },
  yawn: { show: ".yawn", css: ".yawn { display: inline !important; }" },
  "whiskers-l": { show: ".whiskers-l" },
  "whiskers-r": { show: ".whiskers-r" },
  "eye-line-L": { show: ".eye-L .eye-line", css: ".eye-line { opacity: 1 !important; }" },
  "eye-line-R": { show: ".eye-R .eye-line", css: ".eye-line { opacity: 1 !important; }" },
  "eye-happy-L": { show: ".eye-L .eye-happy", css: ".eye-happy { opacity: 1 !important; }" },
  "eye-happy-R": { show: ".eye-R .eye-happy", css: ".eye-happy { opacity: 1 !important; }" },
  mug: { show: ".mug", css: ".mug { opacity: 1 !important; } .steam { display: none !important; }" },
  zzz: { show: ".zzz", css: ".zzz { display: inline !important; }" },
  heart: { show: ".heart", css: ".heart { display: inline !important; }" },
};

/** Christmas outfit: the same for every coat, photographed once; parts that swing on their own come apart */
const XMAS_LAYERS: Record<string, { show: string; css?: string }> = {
  hat: { show: ".hat", css: ".hat-pom { display: none !important; }" },
  "hat-pom": { show: ".hat-pom" },
  scarf: { show: ".scarf", css: ".scarf-tails, .scarf .bell { display: none !important; }" },
  "scarf-tails": { show: ".scarf-tails" },
  bell: { show: ".scarf .bell" },
  "scarf-back": { show: ".scarf-back" },
  "tail-bell": { show: ".tail-bell", css: ".tail-bell-swing { display: none !important; }" },
  "tail-bell-swing": { show: ".tail-bell-swing" },
};

// every transform the view sets while it animates goes back to rest
const FROZEN = `
  * { animation: none !important; transition: none !important; }
  .lean, .breath, .head, .head-lag, .face-shift, .tail, .tail-wag, .ear, .whiskers, .whiskers-l, .whiskers-r, .feet,
  .hat, .hat-pom, .scarf-tails, .bell, .tail-bell-swing, .brow, .lick-tongue, .mouth-flat { transform: none !important; }
  svg *:not(defs, defs *) { visibility: hidden !important; }`;

const host = document.getElementById("cat")!;
let view: CatView;
const style = document.createElement("style");
document.head.append(style);

function draw(skinId: string): SVGSVGElement {
  view = new CatView(host);
  const skin = PRESET_SKINS.find((s) => s.id === skinId)!;
  view.paint(skin, "#efe9dc", "#efe9dc");
  for (let i = 0; i < 80; i++) view.render(STILL); // let the springs settle
  return host.querySelector("svg")!;
}

const showOnly = (show: string, css = "") =>
  `${FROZEN}\n${show}, ${show.split(",").map((s) => `${s} *`).join(", ")} { visibility: visible !important; }\n${css}`;

Object.assign(window, {
  skins: () => PRESET_SKINS.map((s) => s.id),
  layers: () => Object.keys(LAYERS),
  xmasLayers: () => Object.keys(XMAS_LAYERS),
  /** Shows only one part of one coat */
  prepare(skinId: string, layer: string) {
    const svg = draw(skinId);
    const spec = LAYERS[layer];
    style.textContent = showOnly(spec.show, spec.css);
    svg.getBoundingClientRect();
  },
  /** Shows only one piece of the Christmas outfit, at rest */
  prepareXmas(layer: string) {
    const svg = draw(PRESET_SKINS[0].id);
    view.setTheme("christmas");
    for (let i = 0; i < 80; i++) view.render(STILL);
    // the tail bell is photographed where it hangs with the tail straight
    svg.querySelector(".tail-bell")!.setAttribute("transform", "translate(168 108)");
    const { show, css } = XMAS_LAYERS[layer];
    style.textContent = showOnly(show, `${show} { display: inline !important; }\n${css ?? ""}`);
    svg.getBoundingClientRect();
  },
  /** Glyph atlas for keycap bubbles and menus, drawn with the system font */
  glyphs(fontCss: string, chars: string, cell: number) {
    const list = [...new Set([...chars])];
    const canvas = document.createElement("canvas");
    const cols = 16;
    canvas.width = cols * cell;
    canvas.height = Math.ceil(list.length / cols) * cell;
    const ctx = canvas.getContext("2d")!;
    ctx.font = fontCss;
    ctx.fillStyle = "#fff";
    ctx.textBaseline = "alphabetic";
    const baseline = Math.round(cell * 0.75);
    const metrics = list.map((ch, i) => {
      const x = (i % cols) * cell, y = Math.floor(i / cols) * cell;
      ctx.fillText(ch, x + 2, y + baseline);
      return `${ch.codePointAt(0)} ${x} ${y} ${ctx.measureText(ch).width.toFixed(2)}`;
    });
    return { png: canvas.toDataURL("image/png"), metrics: `${cell} ${baseline} 2\n${metrics.join("\n")}\n` };
  },
  /** Keycap labels, plus everything the cat may say over its head */
  bubbleChars() {
    let all = "EsqDirMeio+↑↓•CtrlAltGr❖0123456789";
    for (let code = 0; code < 520; code++) all += labelForScanCode(code);
    for (let c = 32; c < 127; c++) all += String.fromCharCode(c);
    for (let c = 160; c < 256; c++) all += String.fromCharCode(c);
    return all + "…–—“”‘’☕🎉";
  },
});
