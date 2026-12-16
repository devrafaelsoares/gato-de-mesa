// The extension installer, served by the cat itself on 127.0.0.1. It opens the browser's extensions page,
// hands over the folder, shows when the extension reaches the cat, and edits study mode and the site list.
"use strict";

const $ = (id) => document.getElementById(id);
let info = null;
let chosen = "";
let lastFetchOk = true;

const esc = (s) => String(s).replace(/[&<>"']/g, (c) => `&#${c.charCodeAt(0)};`);

/** The browser this page is open in, to pick it first */
function guessBrowser(list) {
  const ua = navigator.userAgent;
  const want = /Firefox\//.test(ua) ? "firefox" : /Edg\//.test(ua) ? "edge" : /Vivaldi/.test(ua) ? "vivaldi"
    : navigator.brave ? "brave" : /Chrome\//.test(ua) ? "chrome" : "";
  return list.find((b) => b.id === want)?.id ?? (want === "chrome" ? list.find((b) => b.id === "chromium")?.id : undefined) ?? list[0]?.id ?? "";
}

async function post(path, body = {}) {
  const res = await fetch(path, { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(body) });
  if (!res.ok) throw new Error(String(res.status));
  return res.json();
}

function problem(text) {
  $("problem").hidden = !text;
  $("problem").textContent = text || "";
}

function drawStatus() {
  const s = $("status");
  if (!lastFetchOk) {
    s.dataset.on = "gone";
    $("status-title").textContent = "O gato não está respondendo";
    $("status-text").textContent = "Abra o Gato de Mesa de novo: esta página volta sozinha quando ele abrir.";
    return;
  }
  s.dataset.on = String(info.connected);
  $("status-title").textContent = info.connected ? "Extensão conectada ✓" : "Esperando a extensão…";
  $("status-text").textContent = info.connected
    ? "No modo estudo, ela fecha as abas da sua lista e o gato faz o show."
    : "Esta página avisa sozinha quando ela se conectar ao gato.";
}

function drawBrowsers() {
  const list = info.browsers;
  if (!chosen || !list.some((b) => b.id === chosen)) chosen = guessBrowser(list);
  const browser = list.find((b) => b.id === chosen);
  $("no-browser").hidden = list.length > 0;
  $("open-row").hidden = !browser;
  $("browsers").innerHTML = list.map((b) =>
    `<button class="cap" role="radio" aria-checked="${b.id === chosen}" data-browser="${esc(b.id)}">${esc(b.name)}</button>`).join("");
  if (!browser) return void ($("step-load").innerHTML = "");
  $("open").textContent = `Abrir ${browser.name}`;
  $("page").textContent = browser.page;
  const folder = `
    <div class="row"><code class="path" id="folder">${esc(info.folder)}</code></div>
    <div class="row">
      <button class="btn ghost" data-copy="folder">Copiar caminho</button>
      <button class="btn ghost" data-act="folder">Abrir a pasta</button>
    </div>`;
  $("step-load").innerHTML = browser.firefox
    ? `<h3>Carregue a extensão</h3>
       <p>Clique em <b>Carregar extensão temporária…</b> e, na pasta abaixo, escolha o arquivo <b>manifest.json</b>.</p>${folder}
       <p class="hint">No Firefox ela fica até o navegador fechar; depois é só carregar de novo.</p>`
    : `<h3>Carregue a extensão</h3>
       <p>Ligue o <b>Modo do desenvolvedor</b>, no canto de cima da página. Depois clique em <b>Carregar sem compactação</b> e escolha esta pasta:</p>${folder}`;
}

function drawStudy() {
  $("study-now").textContent = info.study.status;
  $("score").textContent = info.closed === 0 ? "Nenhuma distração fechada hoje"
    : info.closed === 1 ? "1 distração fechada hoje" : `${info.closed} distrações fechadas hoje`;
  $("study-off").hidden = !info.study.on;
}

function drawSites() {
  $("sites").innerHTML = info.sites.map((s) => {
    const label = s.name.toLowerCase() === s.domain.split(".")[0] || s.name === s.domain ? esc(s.domain) : `${esc(s.name)} <span class="domain">${esc(s.domain)}</span>`;
    return `<li><span>${label}</span><button class="remove" data-remove="${esc(s.domain)}" aria-label="Tirar ${esc(s.domain)} da lista" title="Tirar da lista">×</button></li>`;
  }).join("");
  $("sites-empty").hidden = info.sites.length > 0;
  const full = info.sites.length >= info.maxSites;
  $("site").disabled = full;
  $("sites-hint").textContent = full ? `A lista vai até ${info.maxSites} sites.` : "Vale para o endereço e todas as páginas dele, como m.youtube.com.";
}

function draw() {
  drawStatus();
  if (!info) return;
  drawBrowsers();
  drawStudy();
  drawSites();
}

async function refresh() {
  try {
    const res = await fetch("/instalar/estado", { cache: "no-store" });
    if (!res.ok) throw new Error(String(res.status));
    const next = await res.json();
    lastFetchOk = true;
    // redraw only what changed: never under the user's cursor while typing a site
    const changed = JSON.stringify(next) !== JSON.stringify(info);
    info = next;
    if (changed) draw();
    else drawStatus();
  } catch {
    lastFetchOk = false;
    drawStatus();
  }
}

document.addEventListener("click", async (e) => {
  const el = e.target.closest("button");
  if (!el || !info) return;
  const { browser, act, copy, study, remove } = el.dataset;
  problem("");
  try {
    if (browser) { chosen = browser; return drawBrowsers(); }
    if (copy) {
      const text = $(copy)?.textContent ?? "";
      await navigator.clipboard.writeText(text);
      const was = el.textContent;
      el.textContent = "Copiado ✓";
      setTimeout(() => (el.textContent = was), 1400);
      return;
    }
    if (el.id === "open") {
      const r = await post("/instalar/abrir", { id: chosen });
      if (!r.ok) problem("Não consegui abrir o navegador. Abra ele e cole o endereço da página de extensões na barra.");
      return;
    }
    if (act === "folder") {
      const r = await post("/instalar/pasta");
      if (!r.ok) problem("Não consegui abrir a pasta. Copie o caminho e abra pelo gerenciador de arquivos.");
      return;
    }
    if (study) { info = await post("/instalar/estudo", { minutes: study }); return draw(); }
    if (remove) { info = await post("/instalar/sites", { remove }); return draw(); }
  } catch {
    problem("O gato não respondeu. Ele ainda está aberto?");
  }
});

$("add").addEventListener("submit", async (e) => {
  e.preventDefault();
  const input = $("site");
  const text = input.value.trim();
  if (!text) return;
  problem("");
  try {
    const r = await post("/instalar/sites", { add: text });
    if (r.problem) return problem(r.problem);
    input.value = "";
    info = r;
    draw();
  } catch {
    problem("O gato não respondeu. Ele ainda está aberto?");
  }
});

refresh();
setInterval(refresh, 1500);
