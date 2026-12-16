// The desktop menu window: draws the shared settings panel and reports picks to the main process
import { SettingsPanel, type PanelModel } from "../ui/panel";
import { desk } from "./bridge";

const root = document.getElementById("panel")!;
const panel = new SettingsPanel(root, {
  update: (patch) => desk.menuUpdate(patch),
  action: (name) => desk.menuAction(name),
});
let model: PanelModel | null = null;
const draw = (next: PanelModel) => {
  model = next;
  panel.render(next);
  // the window takes the panel's height
  desk.menuResize(Math.ceil(root.getBoundingClientRect().height) + 12);
};
desk.menuModel().then((m) => { draw(m); root.querySelector<HTMLElement>('[aria-selected="true"]')?.focus(); });
desk.onMenuModel(draw);
// the study countdown stays current while the menu is open
setInterval(() => { if (model) draw(model); }, 20_000);
