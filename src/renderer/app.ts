import { CatBrain } from "../domain/cat";
import { activeTheme, type Theme } from "../domain/theme";
import type { CatView as View } from "../domain/types";
import { desk } from "./bridge";
import { CatView } from "./catView";
import { Jingle } from "./jingle";
import { Purr } from "./purr";

const view = new CatView(document.getElementById("cat")!);
const brain = new CatBrain();
let privacy = false;
const purr = new Purr();
const jingle = new Jingle();
let current: View | null = null;
let theme: Theme = "none";

function applyTheme(): void {
  if (!current) return;
  theme = activeTheme(current.settings.theme, new Date());
  view.setTheme(theme);
}
// "Automático" turns Christmas on and off by itself, even if the app never restarts
setInterval(applyTheme, 60 * 60 * 1000);

function apply(next: View): void {
  const { settings, skin, devices } = next;
  current = next;
  privacy = settings.privacy;
  applyTheme();
  view.paint(skin, settings.keyboardColor, settings.mouseColor);
  view.showDevices(devices);
  document.body.classList.toggle("green", settings.greenScreen);
}

desk.getView().then(apply);
desk.onView(apply);
/** When something last happened to the cat: it draws smoothly for a while after, then slows down */
let activeAt = 0;
const touched = () => { activeAt = performance.now(); };
desk.onInput((input) => {
  touched();
  const typed = brain.handle(input);
  if (typed && !privacy) view.bubble(typed);
});
// Drag the cat from anywhere on it
// A click is not a drag: the cat is only "picked up" once the pointer really moves
const PICK_UP_PX = 5;
let drag: { x: number; y: number; moved: boolean } | null = null;
window.addEventListener("pointerdown", (e) => {
  touched();
  if (e.button !== 0) return;
  drag = { x: e.screenX, y: e.screenY, moved: false };
  document.body.setPointerCapture(e.pointerId);
  desk.dragStart();
});
window.addEventListener("pointermove", (e) => {
  touched();
  if (!drag) return;
  const dx = e.screenX - drag.x, dy = e.screenY - drag.y;
  if (!drag.moved && Math.hypot(dx, dy) < PICK_UP_PX) return;
  drag.moved = true;
  view.setDragging(true);
  desk.dragMove(dx, dy);
});
window.addEventListener("pointerup", () => {
  if (!drag) return;
  if (drag.moved) view.setDragging(false);
  else view.twitchEars(); // a tap on the cat: it flicks its ears
  drag = null;
  desk.dragEnd();
});
view.onPet(() => {
  if (!drag) brain.stroke();
});

window.addEventListener("contextmenu", (e) => {
  e.preventDefault();
  desk.openMenu();
});

let slammed = false;
let grabbing = false;
let purring = false;
/** Full speed while something moves; a resting cat only breathes and blinks (the breath is CSS), a sleeping one even less */
const BUSY_FOR_MS = 2500, IDLE_MS = 66, ASLEEP_MS = 100;
const frame = () => {
  const pose = brain.pose(privacy);
  view.render(pose);
  if (pose.petting !== purring) purr.set(pose.petting);
  purring = pose.petting;
  if (pose.slam && !slammed && theme === "christmas" && !privacy) jingle.ring();
  slammed = pose.slam;
  // caught the cursor: the app takes the pointer away while the cat holds it
  const holds = pose.hunt === "caught";
  if (holds !== grabbing) desk.grab(holds);
  grabbing = holds;
  // grooming moves the paw: smooth while it licks, and while the paw settles back down after
  if (pose.grooming) touched();
  const busy =
    drag !== null || performance.now() - activeAt < BUSY_FOR_MS || pose.petting || pose.hunting || pose.hunt !== null ||
    pose.excited || pose.yawning || pose.slam || pose.scolding || pose.left !== "rest" || (pose.right !== "rest" && pose.right !== "mouse") ||
    pose.drowsy > 0.35;
  if (busy) requestAnimationFrame(frame);
  else setTimeout(() => requestAnimationFrame(frame), pose.sleeping ? ASLEEP_MS : IDLE_MS);
};
requestAnimationFrame(frame);
