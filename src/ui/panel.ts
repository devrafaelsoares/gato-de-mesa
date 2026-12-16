// The cat's settings panel: one piece of DOM shared by the desktop menu window and the browser page.
// It only draws the model it is given and reports what the user picked; the host saves and repaints.
import { DESK_COLORS, SIZES } from "../domain/catalog";
import { MAX_BLOCKED, normalizeDomain, targetOf } from "../domain/focus";
import type { ThemeChoice } from "../domain/theme";
import type { Devices, Settings, Size, Skin } from "../domain/types";

export type PointerKind = "auto" | "mouse" | "touchpad";
export type PanelAction = "editor" | "quit" | "keyControl" | "close" | "installExtension";

export interface PanelModel {
  settings: Settings;
  skins: readonly Skin[];
  devices?: Devices;
  /** What this host can offer: the browser has no study mode, no window size, no quitting */
  can: { size: boolean; editor: boolean; study: boolean; keyControl: boolean; extension: boolean; greenScreen: boolean; quit: boolean };
  /** Desktop only: whether the browser extension has talked to the cat lately */
  extension?: { connected: boolean };
  /** Browser only: draw a mouse or a touchpad */
  pointerKind?: PointerKind;
}

export interface PanelHandlers {
  update(patch: Partial<Settings>): void;
  action(name: PanelAction): void;
  pointerKind?(kind: PointerKind): void;
}

type Tab = "visual" | "gato" | "estudo";
const TABS: { id: Tab; name: string }[] = [
  { id: "visual", name: "Visual" },
  { id: "gato", name: "Gato" },
  { id: "estudo", name: "Estudo" },
];
const THEMES: { value: ThemeChoice; name: string }[] = [
  { value: "auto", name: "Automático" },
  { value: "christmas", name: "Natal" },
  { value: "none", name: "Nenhum" },
];
const POINTERS: { value: PointerKind; name: string }[] = [
  { value: "auto", name: "Automático" },
  { value: "mouse", name: "Mouse" },
  { value: "touchpad", name: "Touchpad" },
];

const esc = (s: string) => s.replace(/[&<>"']/g, (c) => `&#${c.charCodeAt(0)};`);
/** Colors go into a style attribute; custom coats come from a file that can be edited by hand, so only hex colors pass */
const color = (c: string) => (/^#[0-9a-f]{3,8}$/i.test(c) ? c : "#888888");
const today = () => new Date().toLocaleDateString("sv");

export class SettingsPanel {
  private tab: Tab = "visual";
  private model: PanelModel | null = null;
  /** What was typed in the "add a site" box, and why it was refused, kept across repaints */
  private draft = "";
  private problem = "";

  constructor(private readonly root: HTMLElement, private readonly on: PanelHandlers) {
    root.classList.add("panel");
    root.addEventListener("click", (e) => this.click(e));
    root.addEventListener("keydown", (e) => this.key(e));
    root.addEventListener("input", (e) => { if ((e.target as HTMLElement).id === "site-input") { this.draft = (e.target as HTMLInputElement).value; this.problem = ""; } });
    root.addEventListener("submit", (e) => { e.preventDefault(); this.addSite(); });
  }

  render(model: PanelModel): void {
    this.model = model;
    if (this.tab === "estudo" && !model.can.study) this.tab = "visual";
    // keep keyboard focus on the same control across repaints
    const active = document.activeElement as HTMLElement | null;
    const focused = active?.dataset?.focus;
    const caret = active instanceof HTMLInputElement ? active.selectionStart : null;
    this.root.innerHTML = this.markup(model);
    const again = focused ? this.root.querySelector<HTMLElement>(`[data-focus="${CSS.escape(focused)}"]`) : null;
    again?.focus();
    if (again instanceof HTMLInputElement && caret !== null) again.setSelectionRange(caret, caret);
  }

  private markup(m: PanelModel): string {
    const tabs = TABS.filter((t) => t.id !== "estudo" || m.can.study);
    const tablist = tabs.map((t) => {
      const on = t.id === this.tab;
      return `<button class="cap tab" role="tab" id="tab-${t.id}" aria-selected="${on}" aria-controls="pane" tabindex="${on ? 0 : -1}" data-tab="${t.id}" data-focus="tab-${t.id}">${t.name}</button>`;
    }).join("");
    const pane = this.tab === "visual" ? this.visual(m) : this.tab === "gato" ? this.cat(m) : this.study(m);
    const quit = m.can.quit ? `<footer><button class="quit" data-act="quit" data-focus="quit">Sair do Gato de Mesa</button></footer>` : "";
    return `<div class="tabs" role="tablist" aria-label="Ajustes do gato">${tablist}</div>
      <section id="pane" role="tabpanel" aria-labelledby="tab-${this.tab}">${pane}</section>${quit}`;
  }

  private visual(m: PanelModel): string {
    const s = m.settings;
    const current = m.skins.find((k) => k.id === s.skinId) ?? m.skins[0];
    const coats = m.skins.map((k) => {
      const on = k.id === current.id;
      return `<button class="coat" role="radio" aria-checked="${on}" tabindex="${on ? 0 : -1}" title="${esc(k.name)}" aria-label="${esc(k.name)}"
        data-set="skinId" data-value="${esc(k.id)}" data-focus="coat-${esc(k.id)}"
        style="--a:${color(k.body)};--b:${color(k.belly)};--c:${color(k.accent)}"></button>`;
    }).join("");
    const make = m.can.editor ? `<button class="coat make" data-act="editor" data-focus="make" title="Criar pelagem" aria-label="Criar pelagem">+</button>` : "";
    const sizes = m.can.size
      ? this.group("Tamanho", "size", (Object.keys(SIZES) as Size[]).map((v) => ({ value: v, name: SIZES[v].name })), s.size)
      : "";
    const pointer = m.pointerKind ? this.group("Ponteiro", "pointerKind", POINTERS, m.pointerKind) : "";
    return `
      <div class="field">
        <h2 id="coat-label">Pelagem <span class="pick">${esc(current.name)}</span></h2>
        <div class="coats" role="radiogroup" aria-labelledby="coat-label">${coats}${make}</div>
      </div>
      ${this.group("Tema", "theme", THEMES, s.theme, s.theme === "auto" ? "Natal liga sozinho em dezembro." : "")}
      ${sizes}
      ${this.dots("Cor do teclado", "keyboardColor", s.keyboardColor)}
      ${this.dots("Cor do mouse", "mouseColor", s.mouseColor)}
      ${pointer}`;
  }

  private cat(m: PanelModel): string {
    const s = m.settings;
    const d = m.devices;
    const devices = d ? `<p class="devices">Teclado: ${esc(d.keyboard.name || "ainda não usado")}<br>${d.pointer.touchpad ? "Touchpad" : "Mouse"}: ${esc(d.pointer.name || "ainda não usado")}</p>` : "";
    return `
      ${this.toggle("privacy", s.privacy, "Modo privado", "Ele fecha os olhos e não mostra as teclas que você aperta.")}
      ${this.toggle("pointerGrab", s.pointerGrab, "Prender o ponteiro", "Quando pega o cursor, segura por 3 segundos. Qualquer tecla solta.")}
      ${m.can.greenScreen ? this.toggle("greenScreen", s.greenScreen, "Fundo verde", "Para recortar o gato em lives e gravações.") : ""}
      ${m.can.extension ? this.toggle("focusGuard", s.focusGuard, "Conversar com a extensão", "Com a extensão instalada no navegador, ela fecha as abas e o gato faz o show.") : ""}
      ${this.extensionCard(m)}
      ${devices}`;
  }

  private study(m: PanelModel): string {
    const s = m.settings;
    const now = Date.now();
    const closed = s.closedDay === today() ? s.closedCount : 0;
    const left = (until: number) => Math.max(1, Math.ceil((until - now) / 60_000));
    const status = s.breakUntil !== null ? `Pausa: volta em ${left(s.breakUntil)} min`
      : s.studyUntil === 0 ? "Estudando até você desligar"
      : s.studyUntil !== null ? `Estudando: faltam ${left(s.studyUntil)} min`
      : "Modo estudo desligado";
    const on = s.studyUntil !== null || s.breakUntil !== null;
    const score = closed === 0 ? "Nenhuma distração fechada hoje" : closed === 1 ? "1 distração fechada hoje" : `${closed} distrações fechadas hoje`;
    const keyControl = m.can.keyControl
      ? this.toggle("keyControl", s.keyControl === "granted", "Fechar abas com Ctrl+W", "Sem a extensão: o gato aperta Ctrl+W quando um site da lista está na frente. O sistema pede permissão.", true)
      : "";
    return `
      <div class="status" data-on="${on}">
        <p class="now">${status}</p>
        <p class="score">${score}</p>
      </div>
      <div class="field">
        <h2 id="start-label">${on ? "Recomeçar" : "Começar"}</h2>
        <div class="caps" role="group" aria-labelledby="start-label">
          <button class="cap" data-study="25" data-focus="study-25">25 min</button>
          <button class="cap" data-study="50" data-focus="study-50">50 min</button>
          <button class="cap" data-study="0" data-focus="study-0">Sem tempo</button>
        </div>
        <p class="hint">25 e 50 minutos terminam com uma pausa de 5 ou 10.</p>
      </div>
      ${on ? `<button class="stop" data-study="off" data-focus="study-off">Desligar o modo estudo</button>` : ""}
      ${this.extensionCard(m)}
      ${this.sites(s.blockedSites)}
      ${keyControl}`;
  }

  /** Whether the browser extension is there, and the way to install it */
  private extensionCard(m: PanelModel): string {
    if (!m.can.extension || !m.extension) return "";
    return m.extension.connected
      ? `<div class="ext"><span class="text"><span class="title ok">Extensão conectada ✓</span><span class="hint">Ela fecha as abas da lista no navegador.</span></span></div>`
      : `<div class="ext"><span class="text"><span class="title">Extensão do navegador</span><span class="hint">Com ela o gato fecha as abas sozinho, sem pedir nada ao sistema.</span></span>
          <button class="cap" data-act="installExtension" data-focus="install">Instalar</button></div>`;
  }

  /** The sites study mode closes: each one removable, and a box to add more */
  private sites(list: readonly string[]): string {
    const items = list.map((d) => {
      const t = targetOf(d);
      const label = t.id === "other" || t.name.toLowerCase() === d.split(".")[0] ? esc(d) : `${esc(t.name)} <span class="domain">${esc(d)}</span>`;
      return `<li><span class="site">${label}</span><button class="remove" data-remove="${esc(d)}" data-focus="remove-${esc(d)}" aria-label="Tirar ${esc(d)} da lista" title="Tirar da lista">×</button></li>`;
    }).join("");
    const full = list.length >= MAX_BLOCKED;
    return `<div class="field">
        <h2 id="sites-label">Sites que ele fecha</h2>
        ${list.length ? `<ul class="sites" aria-labelledby="sites-label">${items}</ul>` : `<p class="hint">Nenhum site na lista: no modo estudo ele não fecha nada.</p>`}
        <form class="add" autocomplete="off">
          <input id="site-input" data-focus="site-input" type="text" inputmode="url" spellcheck="false" placeholder="ex.: youtube.com" aria-label="Site para fechar" value="${esc(this.draft)}" ${full ? "disabled" : ""}>
          <button class="cap" type="submit" data-focus="site-add" ${full ? "disabled" : ""}>Adicionar</button>
        </form>
        ${this.problem ? `<p class="problem" role="alert">${esc(this.problem)}</p>` : `<p class="hint">Vale para o endereço e todas as páginas dele, como m.youtube.com.</p>`}
      </div>`;
  }

  private addSite(): void {
    if (!this.model) return;
    const list = this.model.settings.blockedSites;
    const domain = normalizeDomain(this.draft);
    if (!domain) { this.problem = "Escreva só o endereço do site, como netflix.com."; return this.render(this.model); }
    if (list.includes(domain)) { this.problem = `${domain} já está na lista.`; return this.render(this.model); }
    if (list.length >= MAX_BLOCKED) { this.problem = `A lista vai até ${MAX_BLOCKED} sites.`; return this.render(this.model); }
    this.draft = "";
    this.problem = "";
    this.on.update({ blockedSites: [...list, domain] });
  }

  /** A row of keycaps where exactly one is pressed */
  private group(title: string, key: string, options: { value: string; name: string }[], value: string, hint = ""): string {
    const id = `g-${key}`;
    const caps = options.map((o) => {
      const on = o.value === value;
      return `<button class="cap" role="radio" aria-checked="${on}" tabindex="${on ? 0 : -1}" data-set="${key}" data-value="${esc(o.value)}" data-focus="${key}-${esc(o.value)}">${esc(o.name)}</button>`;
    }).join("");
    return `<div class="field"><h2 id="${id}">${title}</h2><div class="caps" role="radiogroup" aria-labelledby="${id}">${caps}</div>${hint ? `<p class="hint">${hint}</p>` : ""}</div>`;
  }

  private dots(title: string, key: "keyboardColor" | "mouseColor", value: string): string {
    const id = `g-${key}`;
    const current = DESK_COLORS.find((c) => c.value === value);
    const dots = DESK_COLORS.map((c) => {
      const on = c.value === value;
      return `<button class="dot" role="radio" aria-checked="${on}" tabindex="${on ? 0 : -1}" title="${esc(c.name)}" aria-label="${esc(c.name)}" data-set="${key}" data-value="${esc(c.value)}" data-focus="${key}-${esc(c.value)}" style="--a:${c.value}"></button>`;
    }).join("");
    return `<div class="field"><h2 id="${id}">${title} ${current ? `<span class="pick">${esc(current.name)}</span>` : ""}</h2><div class="dots" role="radiogroup" aria-labelledby="${id}">${dots}</div></div>`;
  }

  private toggle(key: string, on: boolean, title: string, hint: string, isAction = false): string {
    return `<button class="toggle" role="switch" aria-checked="${on}" ${isAction ? `data-act="${key}"` : `data-flip="${key}"`} data-focus="flip-${key}">
      <span class="text"><span class="title">${title}</span><span class="hint">${hint}</span></span><span class="switch" aria-hidden="true"></span></button>`;
  }

  private click(e: MouseEvent): void {
    const el = (e.target as HTMLElement).closest<HTMLElement>("button");
    if (!el || !this.model) return;
    const s = this.model.settings;
    const { tab, set, value, flip, act, study, remove } = el.dataset;
    if (remove) return this.on.update({ blockedSites: s.blockedSites.filter((d) => d !== remove) });
    if (tab) { this.tab = tab as Tab; this.render(this.model); this.root.querySelector<HTMLElement>(`[data-tab="${tab}"]`)?.focus(); return; }
    if (act) return this.on.action(act as PanelAction);
    if (flip) return this.on.update({ [flip]: !s[flip as keyof Settings] } as Partial<Settings>);
    if (set === "pointerKind") return this.on.pointerKind?.(value as PointerKind);
    if (set) return this.on.update({ [set]: value } as Partial<Settings>);
    if (study === "off") return this.on.update({ studyUntil: null, studyLength: null, breakUntil: null });
    if (study) {
      const minutes = Number(study);
      this.on.update(minutes === 0
        ? { studyUntil: 0, studyLength: null, breakUntil: null }
        : { studyUntil: Date.now() + minutes * 60_000, studyLength: minutes * 60_000, breakUntil: null });
    }
  }

  /** Arrow keys move inside a group of tabs or choices (and pick, like native radio buttons); Esc closes */
  private key(e: KeyboardEvent): void {
    if (e.key === "Escape") { e.preventDefault(); this.on.action("close"); return; }
    const el = e.target as HTMLElement;
    const group = el.closest<HTMLElement>('[role="tablist"], [role="radiogroup"]');
    if (!group) return;
    const step = { ArrowRight: 1, ArrowDown: 1, ArrowLeft: -1, ArrowUp: -1 }[e.key];
    if (!step) return;
    e.preventDefault();
    const items = [...group.querySelectorAll<HTMLElement>('[role="tab"], [role="radio"]')];
    const next = items[(items.indexOf(el) + step + items.length) % items.length];
    next.click();
    this.root.querySelector<HTMLElement>(`[data-focus="${CSS.escape(next.dataset.focus ?? "")}"]`)?.focus();
  }
}
