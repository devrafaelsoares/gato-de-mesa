// The extension installer: a guide that opens the browser's extensions page, hands over the folder
// and shows when the extension has reached the cat
import { desk } from "./bridge";
import type { InstallInfo } from "../main/preload";

const root = document.getElementById("install")!;
let info: InstallInfo | null = null;
let chosen = "";
let note = "";

const esc = (s: string) => s.replace(/[&<>"']/g, (c) => `&#${c.charCodeAt(0)};`);

function draw(): void {
  if (!info) return;
  const browser = info.browsers.find((b) => b.id === chosen) ?? info.browsers[0];
  const status = info.connected
    ? `<div class="status" data-on="true" role="status"><p class="now">Extensão conectada ✓</p><p class="score">No modo estudo, ela fecha as abas da sua lista e o gato faz o show.</p></div>`
    : `<div class="status" role="status"><p class="now">Esperando a extensão…</p><p class="score">Esta janela avisa sozinha quando ela se conectar ao gato.</p></div>`;
  const choose = info.browsers.length
    ? `<div class="caps" role="radiogroup" aria-label="Navegador">${info.browsers.map((b) => `<button class="cap" role="radio" aria-checked="${b.id === browser?.id}" data-browser="${b.id}">${esc(b.name)}</button>`).join("")}</div>`
    : `<p class="hint">Não achei Chrome, Brave, Edge, Vivaldi nem Firefox neste computador.</p>`;
  const page = browser ? `<code class="path">${esc(browser.page)}</code>` : "";
  const steps = browser?.firefox
    ? `<li>Clique em <b>Carregar extensão temporária…</b></li>
       <li>Na pasta abaixo, escolha o arquivo <b>manifest.json</b>.${folder()}<p class="hint">No Firefox ela fica até o navegador fechar; depois é só carregar de novo.</p></li>`
    : `<li>Ligue o <b>Modo do desenvolvedor</b>, no canto de cima da página.</li>
       <li>Clique em <b>Carregar sem compactação</b> e escolha esta pasta:${folder()}</li>`;
  root.innerHTML = `
    <h1 class="title-lg">Instalar a extensão</h1>
    <p class="lead">Com ela, o gato fecha de verdade as abas dos sites da sua lista, em qualquer sistema.</p>
    ${status}
    <ol class="steps">
      <li>Escolha o navegador e abra a página de extensões.
        ${choose}
        ${browser ? `<div class="row"><button class="cap" data-act="open">Abrir ${esc(browser.name)}</button>${page}<button class="link" data-copy="${esc(browser.page)}">Copiar endereço</button></div>` : ""}
      </li>
      ${steps}
      <li>Pronto. O quadro lá em cima fica ✓ quando ela se conectar.</li>
    </ol>
    ${note ? `<p class="problem" role="alert">${esc(note)}</p>` : ""}
    <footer><button class="quit" data-act="close">Fechar</button></footer>`;
}

function folder(): string {
  if (!info) return "";
  return `<div class="row"><code class="path">${esc(info.folder)}</code></div>
    <div class="row"><button class="cap" data-copy="${esc(info.folder)}">Copiar caminho</button><button class="cap" data-act="folder">Abrir a pasta</button></div>`;
}

root.addEventListener("click", async (e) => {
  const el = (e.target as HTMLElement).closest<HTMLElement>("button");
  if (!el || !info) return;
  const { browser, act, copy } = el.dataset;
  note = "";
  if (browser) chosen = browser;
  if (copy) { desk.installCopy(copy); el.textContent = "Copiado ✓"; return; }
  if (act === "folder") desk.installFolder();
  if (act === "close") return window.close();
  if (act === "open") {
    const id = chosen || info.browsers[0]?.id;
    if (id && !(await desk.installOpen(id))) note = "Não consegui abrir o navegador. Abra ele e cole o endereço da página de extensões na barra.";
  }
  draw();
});

desk.installInfo().then((i) => { info = i; chosen = i.browsers[0]?.id ?? ""; draw(); });
desk.onInstallStatus((connected) => { if (info) { info.connected = connected; draw(); } });
