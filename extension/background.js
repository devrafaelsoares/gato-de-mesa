// Fundo da extensão. No Chrome é um service worker (morre a qualquer hora):
// todo estado fica em chrome.storage.local e o fim do foco num alarme.
if (typeof importScripts === "function" && typeof FocoSites === "undefined") importScripts("sites.js");

const APP_URL = "http://127.0.0.1:47613/distraction";
const STUDY_URL = "http://127.0.0.1:47613/study";
/** Enquanto o modo estudo do app estiver ligado, a extensão confere as abas neste ritmo */
const APP_ALARM = "vigia-do-app";
const SWAT_MS = 1250;
/** O espetáculo do terminal nunca segura a aba aberta por mais que isto */
const MAX_SHOW_MS = 12000;
const ALARM = "fim-do-foco";
const DEFAULTS = { focus: { on: false, until: null }, sites: FocoSites.DEFAULT_SITES, closed: { day: "", count: 0 } };

const today = () => new Date().toLocaleDateString("sv"); // AAAA-MM-DD no fuso da pessoa
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const focusActive = (focus) => Boolean(focus.on && (!focus.until || focus.until > Date.now()));
const state = () => chrome.storage.local.get(DEFAULTS);

/** Abas já levando patada: evita dois tapas na mesma aba (onUpdated dispara várias vezes) */
const swatting = new Set();

/**
 * A aba está na frente da pessoa? Ativa na janela dela, numa janela que não está minimizada.
 * O gato só mexe na aba que a pessoa está vendo: as de trás ficam quietas até virem para a frente.
 */
async function inView(tabId) {
  try {
    const tab = await chrome.tabs.get(tabId);
    if (!tab.active) return false;
    const win = await chrome.windows.get(tab.windowId);
    return win.state !== "minimized";
  } catch {
    return false; // a aba ou a janela sumiu
  }
}

async function guard(tabId, url, windowId) {
  if (!url || swatting.has(tabId)) return;
  if (!(await inView(tabId))) return;
  const { focus, sites } = await state();
  // vale o foco ligado aqui no popup ou o modo estudo ligado no menu do gato (com a lista de sites do gato)
  const own = focusActive(focus);
  const app = await appStudy();
  if (!own && !app.on) return;
  const hit = FocoSites.match(url, [...(own ? sites : []), ...(app.on ? app.sites : [])]);
  if (!hit) return;
  swatting.add(tabId);
  try {
    let shown = false;
    try {
      await chrome.scripting.executeScript({ target: { tabId }, files: ["swat.js"], injectImmediately: true });
      shown = true;
    } catch { /* sem permissão no site, ou página especial: fecha sem a animação */ }
    // com o app aberto, o gato "hackeia" a aba pelo terminal: ela fecha quando ele aperta Enter
    const closeIn = await tellTheCat(hit.id, hit.domain);
    if (closeIn !== null) await sleep(Math.min(closeIn, MAX_SHOW_MS));
    else if (shown) await sleep(SWAT_MS);
    await closeGently(tabId, windowId, hit.label);
    await countClosed();
  } catch { /* a aba já foi fechada pela pessoa */ } finally {
    swatting.delete(tabId);
  }
}

/** Nunca fecha a última aba: isso fecharia a janela inteira */
async function closeGently(tabId, windowId, label) {
  const tabs = await chrome.tabs.query({ windowId });
  if (tabs.length > 1) return chrome.tabs.remove(tabId);
  await chrome.tabs.update(tabId, { url: chrome.runtime.getURL(`foco.html?site=${encodeURIComponent(label)}`) });
}

/**
 * Avisa o app (se estiver aberto) para o gato da área de trabalho agir.
 * Responde em quantos ms fechar a aba, ou null se o app não respondeu a tempo.
 */
async function tellTheCat(site, domain) {
  try {
    const res = await fetch(APP_URL, {
      method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ site, domain }),
      signal: AbortSignal.timeout(800),
    });
    if (!res.ok) return null;
    const { closeIn } = await res.json();
    return Number.isFinite(closeIn) && closeIn >= 0 ? closeIn : null;
  } catch {
    return null;
  }
}

async function countClosed() {
  const { closed } = await state();
  const day = today();
  await chrome.storage.local.set({ closed: { day, count: closed.day === day ? closed.count + 1 : 1 } });
}

/** Ao começar o foco (e de tempos em tempos), o gato olha a aba da frente de cada janela */
async function sweepOpenTabs() {
  for (const tab of await chrome.tabs.query({ active: true })) guard(tab.id, tab.url, tab.windowId);
}

/** O modo estudo do app (menu do gato) está ligado, e com quais sites? Lembrado por uns segundos para não perguntar a cada evento */
let studyCache = { at: 0, on: false, sites: [] };
async function appStudy() {
  if (Date.now() - studyCache.at < 3000) return studyCache;
  let on = false, sites = [];
  try {
    const res = await fetch(STUDY_URL, { signal: AbortSignal.timeout(600) });
    if (res.ok) {
      const body = await res.json();
      on = body.on === true;
      // só domínios de verdade, do jeito que a lista do popup guarda
      if (Array.isArray(body.sites)) sites = body.sites.map(FocoSites.normalize).filter(Boolean).slice(0, 60);
    }
  } catch { /* app fechado */ }
  studyCache = { at: Date.now(), on, sites };
  return studyCache;
}
const appStudyOn = async () => (await appStudy()).on;

// clicar numa aba também conta: o gato confere a aba que acabou de ficar na frente
chrome.tabs.onActivated.addListener(async ({ tabId }) => {
  try {
    const tab = await chrome.tabs.get(tabId);
    guard(tab.id, tab.url, tab.windowId);
  } catch { /* a aba sumiu */ }
});

// voltar para uma janela também conta: o gato confere a aba da frente dela
chrome.windows.onFocusChanged.addListener(async (windowId) => {
  if (windowId === chrome.windows.WINDOW_ID_NONE) return;
  try {
    const [tab] = await chrome.tabs.query({ active: true, windowId });
    if (tab) guard(tab.id, tab.url, tab.windowId);
  } catch { /* a janela sumiu */ }
});

// a cada 30 s, se o modo estudo do app estiver ligado, olha a aba da frente de cada janela
chrome.alarms.create(APP_ALARM, { periodInMinutes: 0.5 });
// recém-instalada (ou o navegador acabou de abrir): avisa o gato na hora, e o instalador do app mostra ✓
chrome.runtime.onInstalled.addListener(() => { appStudy(); });
chrome.runtime.onStartup.addListener(() => { appStudy(); });

chrome.tabs.onUpdated.addListener((tabId, info, tab) => {
  const url = info.url ?? (info.status === "loading" ? tab.url : undefined);
  if (url) guard(tabId, url, tab.windowId);
});

chrome.storage.onChanged.addListener((changes, area) => {
  if (area !== "local" || !changes.focus) return;
  const focus = changes.focus.newValue ?? DEFAULTS.focus;
  chrome.alarms.clear(ALARM);
  if (focus.on && focus.until) chrome.alarms.create(ALARM, { when: focus.until });
  if (focusActive(focus) && !changes.focus.oldValue?.on) sweepOpenTabs();
  paintBadge(focus);
});

chrome.alarms.onAlarm.addListener(async (alarm) => {
  if (alarm.name === APP_ALARM) {
    if (await appStudyOn()) sweepOpenTabs();
    return;
  }
  if (alarm.name !== ALARM) return;
  await chrome.storage.local.set({ focus: { on: false, until: null } });
});

function paintBadge(focus) {
  const on = focusActive(focus);
  chrome.action.setBadgeText({ text: on ? "foco" : "" });
  chrome.action.setBadgeBackgroundColor({ color: "#2f6b3a" });
}

// Ao acordar o service worker, o selo do ícone volta a mostrar o estado certo
state().then(({ focus }) => {
  if (focus.on && focus.until && focus.until <= Date.now()) chrome.storage.local.set({ focus: { on: false, until: null } });
  else paintBadge(focus);
});
