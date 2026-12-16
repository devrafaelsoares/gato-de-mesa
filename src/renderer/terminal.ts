import type { HackerShow } from "../domain/hacker";

// The show comes in the page address, so this window needs no bridge to the app
const show = JSON.parse(decodeURIComponent(location.hash.slice(1))) as HackerShow;
document.body.dataset.os = show.os;
document.querySelector(".title")!.textContent = show.title;
const screen = document.querySelector<HTMLElement>(".screen")!;

const span = (cls: string, text = "") => Object.assign(document.createElement("span"), { className: cls, textContent: text });
const cursor = span("cursor");
let command = span("cmd");
const newPrompt = () => {
  command = span("cmd");
  screen.append(span("prompt", show.prompt), command, cursor);
};
if (show.os === "windows") screen.append(span("dim", "Microsoft Windows\n\n"));
newPrompt();

for (const step of show.screen) {
  setTimeout(() => {
    if (step.kind === "char") {
      document.body.classList.add("typing");
      command.textContent += step.ch;
    } else if (step.kind === "enter") {
      document.body.classList.remove("typing");
      cursor.remove();
      screen.append("\n");
    } else {
      screen.append(span(step.tone, step.text + "\n"));
      screen.append(cursor);
    }
  }, step.at);
}
setTimeout(() => document.body.classList.add("leaving"), show.endAt - show.openAt - 220);
