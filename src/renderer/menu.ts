// The desktop menu window: draws the shared settings panel and reports picks to the main process
import { SettingsPanel, type PanelModel } from "../ui/panel";
import { desk } from "./bridge";

const root = document.getElementById("panel")!;
const panel = new SettingsPanel(root, {
    update: (patch) => desk.menuUpdate(patch),
    action: (name) => desk.menuAction(name),
});
let model: PanelModel | null = null;
let fitQueued = false;
const fit = () => {
    const pane = root.querySelector<HTMLElement>("#pane");
    // Include any clipped scroll height inside #pane so the window grows back when switching to taller tabs
    const overflow = pane ? Math.max(0, pane.scrollHeight - pane.clientHeight) : 0;
    desk.menuResize(Math.ceil(root.getBoundingClientRect().height + overflow) + 12);
};
const scheduleFit = () => {
    if (fitQueued) return;
    fitQueued = true;
    requestAnimationFrame(() => {
        fitQueued = false;
        fit();
    });
};
new MutationObserver(scheduleFit).observe(root, { childList: true, subtree: true });

const draw = (next: PanelModel) => {
    model = next;
    panel.render(next);
    scheduleFit();
};
desk.menuModel().then((m) => {
    draw(m);
    root.querySelector<HTMLElement>('[aria-selected="true"]')?.focus();
});
desk.onMenuModel(draw);
// the study countdown stays current while the menu is open
setInterval(() => {
    if (model) draw(model);
}, 20_000);
