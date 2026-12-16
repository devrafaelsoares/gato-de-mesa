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
  tab.insertAdjacentHTML("beforeend", '<span class="mine">o seu</span>');
}

function drawBrowser() {
  const b = BROWSERS.find((x) => x.id === browser) ?? BROWSERS[0];
  $("browsers").innerHTML = BROWSERS.map((x) =>
    `<button class="cap" role="radio" aria-checked="${x.id === b.id}" data-browser="${x.id}">${esc(x.name)}</button>`).join("");
  const step = (_n, title, body) => `<li><h3>${title}</h3>${body}</li>`;
  const open = `<p>Copie o endereço e cole na barra de endereços. Por segurança, nenhuma página pode abri-lo por você.</p>
    <div class="code"><code id="ext-page">${esc(b.page)}</code><button class="btn ghost copy" data-copy="ext-page">Copiar</button></div>`;
  $("ext-steps").innerHTML = b.firefox
    ? step(1, "Baixe e descompacte o .zip", "<p>Numa pasta que vá ficar no computador.</p>") +
      step(2, `Abra a página de depuração do ${esc(b.name)}`, open) +
      step(3, "Carregue a extensão", "<p>Clique em <b>Carregar extensão temporária…</b> e escolha o arquivo <b>manifest.json</b> da pasta.</p><p class=\"hint\">No Firefox ela fica só até o navegador fechar. Depois, carregue de novo.</p>")
    : step(1, "Baixe e descompacte o .zip", "<p>Numa pasta que vá ficar no computador: o navegador carrega a extensão de lá.</p>") +
      step(2, `Abra a página de extensões do ${esc(b.name)}`, open) +
      step(3, "Carregue a extensão", "<p>Ligue o <b>Modo do desenvolvedor</b>, no canto da página, clique em <b>Carregar sem compactação</b> e escolha a pasta descompactada.</p>") +
      step(4, "Fixe o ícone do gato", "<p>Na barra do navegador, para ligar o modo estudo direto por lá.</p>");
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
    for (const el of document.querySelectorAll("[data-size]")) {
      const size = sizes.get(el.dataset.size);
      if (size) el.textContent = mb(size);
    }
    for (const a of document.querySelectorAll("[data-asset]")) {
      if (!sizes.has(a.dataset.asset)) unavailable(a);
    }
    if (mine) sizeOfMine = sizes.get(document.querySelector(`#${mine} [data-asset]`)?.dataset.asset);
    $("version").textContent = `Versão ${release.tag_name.replace(/^v/, "")}, de ${new Date(release.published_at).toLocaleDateString("pt-BR")}.`;
    drawCta();
  } catch { /* offline or rate-limited: the links still work */ }
}

function unavailable(a) {
  a.setAttribute("aria-disabled", "true");
  a.removeAttribute("href");
  const soon = a.closest(".panel")?.querySelector(".soon");
  if (soon) soon.hidden = false;
}

function noRelease() {
  for (const a of document.querySelectorAll("[data-asset]")) unavailable(a);
  $("version").textContent = "A primeira versão ainda está sendo gerada. Enquanto isso, brinque com o gato no navegador.";
  drawCta();
}

let macArch = "";
let sizeOfMine = 0;
const mb = (n) => `${(n / 1024 / 1024).toFixed(n < 10 * 1024 * 1024 ? 1 : 0).replace(".", ",")} MB`;
function drawCta() {
  const cta = $("cta");
  if (!mine) {
    cta.href = "#baixar";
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
    cta.href = "#baixar";
  }
  const meta = {
    windows: "Para Windows 10 ou 11, 64 bits",
    macos: macArch === "x86" ? "Para Mac com processador Intel" : "Para Mac com Apple Silicon (M1 ou mais novo)",
    linux: "Para Linux 64 bits, com X11 ou Wayland",
  };
  $("cta-meta").textContent = `${meta[mine]}${sizeOfMine && mine !== "macos" ? `, ${mb(sizeOfMine)}` : ""}. Outro sistema? Escolha logo abaixo.`;
}

document.addEventListener("click", async (e) => {
  const el = e.target.closest("button, a");
  if (!el) return;
  if (el.getAttribute("aria-disabled") === "true") return void e.preventDefault();
  if (el.dataset.os) return void (select(el.dataset.os), history.replaceState(null, "", `#${el.dataset.os}`));
  if (el.dataset.browser) { browser = el.dataset.browser; return drawBrowser(); }
  if (el.dataset.copy) {
    try {
      await navigator.clipboard.writeText($(el.dataset.copy).textContent);
    } catch {
      // no clipboard (plain http, old browser): select the text so Ctrl+C works
      getSelection().selectAllChildren($(el.dataset.copy));
      return;
    }
    clearTimeout(el.doneTimer);
    el.dataset.done = "";
    el.textContent = "Copiado";
    $("announce").textContent = "Copiado para a área de transferência";
    el.doneTimer = setTimeout(() => { el.textContent = "Copiar"; delete el.dataset.done; }, 1600);
  }
  if (el.id === "cta" && el.getAttribute("href").startsWith("#")) {
    e.preventDefault();
    if (mine) select(mine);
    $("baixar").scrollIntoView({ behavior: matchMedia("(prefers-reduced-motion: reduce)").matches ? "auto" : "smooth", block: "start" });
    document.querySelector("[role=tab][aria-selected=true]").focus({ preventScroll: true });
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
wakeCat();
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

/** The one moving moment: once the picture is in, the cat rises from behind the card and then
    turns its head a little toward the pointer, like the one on the desk does. */
function wakeCat() {
  const root = document.documentElement;
  if (!root.classList.contains("asleep")) return;
  const cat = document.querySelector(".cat");
  const rise = () => requestAnimationFrame(() => requestAnimationFrame(() => root.classList.remove("asleep")));
  (cat.decode ? cat.decode() : Promise.resolve()).then(rise, rise);
  if (!matchMedia("(pointer: fine)").matches) return;
  const peek = document.querySelector(".peek");
  let frame = 0;
  addEventListener("pointermove", (e) => {
    if (frame) return;
    frame = requestAnimationFrame(() => {
      frame = 0;
      const r = peek.getBoundingClientRect();
      const dx = e.clientX - (r.left + r.width / 2);
      const dy = e.clientY - (r.top + r.height / 2);
      const tilt = Math.max(-9, Math.min(9, (Math.atan2(dx, Math.max(80, Math.abs(dy))) * 180) / Math.PI / 4));
      peek.style.setProperty("--tilt", `${tilt.toFixed(1)}deg`);
    });
  }, { passive: true });
}
