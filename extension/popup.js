const DEFAULTS = { focus: { on: false, until: null }, sites: FocoSites.DEFAULT_SITES, closed: { day: "", count: 0 } };
const $ = (id) => document.getElementById(id);
const today = () => new Date().toLocaleDateString("sv");
let tick = null;

const focusActive = (f) => Boolean(f.on && (!f.until || f.until > Date.now()));
const mmss = (ms) => {
  const s = Math.max(0, Math.ceil(ms / 1000));
  return `${String(Math.floor(s / 60)).padStart(2, "0")}:${String(s % 60).padStart(2, "0")}`;
};

async function render() {
  const { focus, sites, closed } = await chrome.storage.local.get(DEFAULTS);
  const on = focusActive(focus);
  document.body.classList.toggle("vigiando", on);
  $("parado").hidden = on;
  $("ativo").hidden = !on;
  $("titulo").textContent = on ? "O gato está vigiando" : "O gato está cochilando";
  $("subtitulo").textContent = on
    ? "Abriu um desses sites, leva patada e a aba fecha."
    : "Ligue o foco e ele vigia as abas para você.";

  clearInterval(tick);
  if (on) {
    const paint = () => ($("relogio").textContent = focus.until ? mmss(focus.until - Date.now()) : "Sem hora para acabar");
    paint();
    if (focus.until) tick = setInterval(() => (focusActive(focus) ? paint() : render()), 1000);
  }

  const list = $("lista");
  list.replaceChildren(...sites.map((domain) => {
    const li = document.createElement("li");
    const name = document.createElement("span");
    name.textContent = domain;
    const remove = document.createElement("button");
    remove.type = "button";
    remove.textContent = "Tirar";
    remove.setAttribute("aria-label", `Tirar ${domain} da lista`);
    remove.addEventListener("click", () => chrome.storage.local.set({ sites: sites.filter((d) => d !== domain) }));
    li.append(name, remove);
    return li;
  }));
  if (!sites.length) {
    const li = document.createElement("li");
    li.className = "vazio";
    li.textContent = "Nenhum site ainda. Adicione o primeiro aqui embaixo.";
    list.append(li);
  }

  const count = closed.day === today() ? closed.count : 0;
  $("contagem").textContent = count === 0 ? "Hoje o gato ainda não fechou nenhuma aba."
    : count === 1 ? "Hoje o gato fechou 1 aba." : `Hoje o gato fechou ${count} abas.`;
}

$("comecar").addEventListener("click", () => {
  const minutes = Number(document.querySelector("input[name=tempo]:checked").value);
  chrome.storage.local.set({ focus: { on: true, until: minutes ? Date.now() + minutes * 60_000 : null } });
});
$("parar").addEventListener("click", () => chrome.storage.local.set({ focus: { on: false, until: null } }));

$("novo").addEventListener("submit", async (e) => {
  e.preventDefault();
  const error = $("erro");
  const domain = FocoSites.normalize($("dominio").value);
  if (!domain) {
    error.textContent = "Escreva só o endereço do site, por exemplo youtube.com.";
    error.hidden = false;
    return;
  }
  error.hidden = true;
  const { sites } = await chrome.storage.local.get(DEFAULTS);
  if (!sites.includes(domain)) {
    // a permissão do site só serve para a animação da patada; sem ela, a aba fecha do mesmo jeito
    try { await chrome.permissions.request({ origins: [FocoSites.originPattern(domain)] }); } catch { /* recusou */ }
    await chrome.storage.local.set({ sites: [...sites, domain] });
  }
  $("dominio").value = "";
});

chrome.storage.onChanged.addListener(render);
render();
