// The download page on GitHub Pages: picks the visitor's system, links each file from the latest
// release, and shows how to load the browser extension in the browser it is open in.
"use strict";

const REPO = "devrafaelsoares/gato-de-mesa";
const DOWNLOAD = (name) => `https://github.com/${REPO}/releases/latest/download/${name}`;
const $ = (id) => document.getElementById(id);
const esc = (s) => String(s).replace(/[&<>"']/g, (c) => `&#${c.charCodeAt(0)};`);

/** windows, macos, linux, or "" on phones and tablets (and anything unknown) */
function detectOs() {
  const ua = navigator.userAgent;
  const platform = (navigator.userAgentData && navigator.userAgentData.platform) || navigator.platform || "";
  if (/Android|iPhone|iPad|iPod/i.test(ua) || (/Mac/.test(platform) && navigator.maxTouchPoints > 1)) return "";
  if (/Win/i.test(platform) || /Windows/.test(ua)) return "windows";
  if (/Mac/i.test(platform) || /Mac OS X/.test(ua)) return "macos";
  if (/Linux|X11|CrOS/i.test(platform) || /Linux|X11/.test(ua)) return "linux";
  return "";
}

/** Apple Silicon or Intel: Chromium says so outright; elsewhere the graphics chip gives it away */
async function detectMacArch() {
  try {
    const v = await navigator.userAgentData?.getHighEntropyValues(["architecture"]);
    if (v?.architecture) return v.architecture === "arm" ? "arm" : "x86";
  } catch { /* not offered */ }
  try {
    const gl = document.createElement("canvas").getContext("webgl");
    const ext = gl && gl.getExtension("WEBGL_debug_renderer_info");
    const gpu = ext ? String(gl.getParameter(ext.UNMASKED_RENDERER_WEBGL)) : "";
    if (/Apple (M\d|GPU)/i.test(gpu)) return "arm";
    if (/Intel|AMD|Radeon/i.test(gpu)) return "x86";
  } catch { /* no WebGL */ }
  return "";
}

const BROWSERS = [
  { id: "chrome", name: "Chrome", page: "chrome://extensions" },
  { id: "edge", name: "Edge", page: "edge://extensions" },
  { id: "brave", name: "Brave", page: "brave://extensions" },
  { id: "vivaldi", name: "Vivaldi", page: "vivaldi://extensions" },
  { id: "opera", name: "Opera", page: "opera://extensions" },
  { id: "firefox", name: "Firefox", page: "about:debugging#/runtime/this-firefox", firefox: true },
];

function detectBrowser() {
  const ua = navigator.userAgent;
  if (/Firefox\//.test(ua)) return "firefox";
  if (/Edg\//.test(ua)) return "edge";
  if (/OPR\//.test(ua)) return "opera";
  if (/Vivaldi/.test(ua)) return "vivaldi";
  if (navigator.brave) return "brave";
  return "chrome";
}

const OS_NAME = { windows: "Windows", macos: "macOS", linux: "Linux" };
const TABS = ["windows", "macos", "linux", "extensao"];
const mine = detectOs();
let browser = detectBrowser();

function select(tab, focus = false) {
  for (const id of TABS) {
    const on = id === tab;
    const button = $(`tab-${id}`);
    button.setAttribute("aria-selected", String(on));
    button.tabIndex = on ? 0 : -1;
    $(id).hidden = !on;
    if (on && focus) button.focus();
  }
}

function markMine() {
  if (!mine) return;
  const tab = $(`tab-${mine}`);
  tab.insertAdjacentHTML("beforeend", ' <span class="mine">seu sistema</span>');
}

function drawBrowser() {
  const b = BROWSERS.find((x) => x.id === browser) ?? BROWSERS[0];
  $("browsers").innerHTML = BROWSERS.map((x) =>
    `<button class="cap" role="radio" aria-checked="${x.id === b.id}" data-browser="${x.id}">${esc(x.name)}</button>`).join("");
  const step = (n, title, body) =>
    `<li class="step"><span class="num" aria-hidden="true">${n}</span><div class="body"><h3>${title}</h3>${body}</div></li>`;
  const open = `<div class="pre" id="ext-page">${esc(b.page)}</div>
    <div class="row copy-row"><button class="btn ghost" data-copy="ext-page">Copiar endereço</button></div>
    <p class="hint">O navegador não deixa uma página abrir esse endereço: cole na barra de endereços.</p>`;
  $("ext-steps").innerHTML = b.firefox
    ? step(1, "Baixe e descompacte o .zip", "<p>Numa pasta que vá ficar no computador.</p>") +
      step(2, `Abra a página de depuração do ${esc(b.name)}`, open) +
      step(3, "Carregue a extensão", "<p>Clique em <b>Carregar extensão temporária…</b> e escolha o arquivo <b>manifest.json</b> da pasta.</p><p class=\"hint\">No Firefox ela fica até o navegador fechar; depois é só carregar de novo.</p>")
    : step(1, "Baixe e descompacte o .zip", "<p>Numa pasta que vá ficar no computador: o navegador carrega a extensão de lá.</p>") +
      step(2, `Abra a página de extensões do ${esc(b.name)}`, open) +
      step(3, "Carregue a extensão", "<p>Ligue o <b>Modo do desenvolvedor</b>, no canto da página, clique em <b>Carregar sem compactação</b> e escolha a pasta descompactada.</p>") +
      step(4, "Pronto", "<p>Fixe o ícone do gato na barra do navegador para ligar o foco direto por lá.</p>");
}

/** Every download points at the latest release; sizes and version come from GitHub when it answers */
function linkDownloads() {
  for (const a of document.querySelectorAll("[data-asset]")) a.href = DOWNLOAD(a.dataset.asset);
}

async function releaseInfo() {
  try {
    const res = await fetch(`https://api.github.com/repos/${REPO}/releases/latest`, { headers: { Accept: "application/vnd.github+json" } });
    if (res.status === 404) return noRelease();
    if (!res.ok) return;
    const release = await res.json();
    const sizes = new Map(release.assets.map((a) => [a.name, a.size]));
    const mb = (n) => `${(n / 1024 / 1024).toFixed(n < 10 * 1024 * 1024 ? 1 : 0).replace(".", ",")} MB`;
    for (const el of document.querySelectorAll("[data-size]")) {
      const size = sizes.get(el.dataset.size);
      if (size) el.textContent = mb(size);
    }
    for (const a of document.querySelectorAll("[data-asset]")) {
      if (!sizes.has(a.dataset.asset)) unavailable(a);
    }
    $("version").textContent = `Versão ${release.tag_name.replace(/^v/, "")}, de ${new Date(release.published_at).toLocaleDateString("pt-BR")}.`;
    drawCta();
  } catch { /* offline or rate-limited: the links still work */ }
}

function unavailable(a) {
  a.setAttribute("aria-disabled", "true");
  a.removeAttribute("href");
  a.title = "Ainda não disponível nesta versão";
}

function noRelease() {
  for (const a of document.querySelectorAll("[data-asset]")) unavailable(a);
  $("version").textContent = "A primeira versão está sendo preparada. Enquanto isso, experimente o gato no navegador.";
  drawCta();
}

let macArch = "";
function drawCta() {
  const cta = $("cta");
  if (!mine) {
    cta.href = "#windows";
    $("cta-label").textContent = "Escolher o sistema";
    return;
  }
  // the main button downloads for this system right away (on a Mac, for its chip)
  const pick = mine === "macos"
    ? document.querySelector(`#macos [data-arch="${macArch || "arm"}"]`)
    : document.querySelector(`#${mine} [data-asset]`);
  $("cta-label").textContent = `Baixar para ${OS_NAME[mine]}`;
  if (pick && pick.getAttribute("aria-disabled") !== "true") {
    cta.href = pick.href;
    cta.removeAttribute("aria-disabled");
  } else {
    cta.href = `#${mine}`;
  }
  const meta = { windows: "Windows 10 ou 11 · 64 bits · grátis", macos: macArch === "x86" ? "Para Mac com Intel · grátis" : "Para Mac com Apple Silicon · grátis", linux: "64 bits · X11 ou Wayland · grátis" };
  $("cta-meta").textContent = meta[mine];
}

document.addEventListener("click", async (e) => {
  const el = e.target.closest("button, a");
  if (!el) return;
  if (el.getAttribute("aria-disabled") === "true") return void e.preventDefault();
  if (el.dataset.os) return void (select(el.dataset.os), history.replaceState(null, "", `#${el.dataset.os}`));
  if (el.dataset.browser) { browser = el.dataset.browser; return drawBrowser(); }
  if (el.dataset.copy) {
    await navigator.clipboard.writeText($(el.dataset.copy).textContent);
    const was = el.textContent;
    el.textContent = "Copiado ✓";
    setTimeout(() => (el.textContent = was), 1400);
  }
  if (el.id === "cta" && el.getAttribute("href").startsWith("#")) {
    e.preventDefault();
    select(el.getAttribute("href").slice(1) || "windows", true);
    document.querySelector(".card").scrollIntoView({ behavior: "smooth", block: "start" });
  }
});

// tabs: arrows move between them, as in any tab list
document.querySelector("[role=tablist]").addEventListener("keydown", (e) => {
  const at = TABS.indexOf(document.activeElement?.dataset?.os);
  if (at < 0) return;
  const step = e.key === "ArrowRight" ? 1 : e.key === "ArrowLeft" ? -1 : 0;
  const to = e.key === "Home" ? 0 : e.key === "End" ? TABS.length - 1 : step ? (at + step + TABS.length) % TABS.length : -1;
  if (to < 0) return;
  e.preventDefault();
  select(TABS[to], true);
});

$("mobile").hidden = mine !== "";
const fromHash = location.hash.slice(1);
select(TABS.includes(fromHash) ? fromHash : mine || "windows");
markMine();
linkDownloads();
drawBrowser();
drawCta();
releaseInfo();
if (mine === "macos") {
  detectMacArch().then((arch) => {
    macArch = arch;
    if (arch) {
      const best = document.querySelector(`#macos [data-arch="${arch}"]`);
      const other = document.querySelector(`#macos [data-arch]:not([data-arch="${arch}"])`);
      best.className = "btn primary big";
      other.className = "btn ghost big";
      $("mac-guess").textContent = `Pelo navegador, seu Mac parece ser ${arch === "arm" ? "Apple Silicon" : "Intel"}.`;
    }
    drawCta();
  });
}
