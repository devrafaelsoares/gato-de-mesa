const site = new URLSearchParams(location.search).get("site");
if (site) document.getElementById("titulo").textContent = `${site} fica para depois.`;

async function paint() {
  const { focus } = await chrome.storage.local.get({ focus: { on: false, until: null } });
  const left = focus.until ? Math.ceil((focus.until - Date.now()) / 60_000) : null;
  const on = focus.on && (left === null || left > 0);
  document.getElementById("resto").textContent = !on ? "O foco acabou. Pode abrir o que quiser."
    : left === null ? "O gato está vigiando até você desligar o foco."
    : left === 1 ? "Falta 1 minuto de foco." : `Faltam ${left} minutos de foco.`;
  document.getElementById("parar").hidden = !on;
}
document.getElementById("parar").addEventListener("click", () => chrome.storage.local.set({ focus: { on: false, until: null } }));
chrome.storage.onChanged.addListener(paint);
setInterval(paint, 30_000);
paint();
