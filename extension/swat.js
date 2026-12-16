// Injetado na aba do site bloqueado: uma pata de gato entra pela direita,
// dá um tapa na página e sai. O fundo fecha a aba logo depois.
(() => {
  if (window.__gatoDeMesaPatada) return;
  window.__gatoDeMesaPatada = true;

  const host = document.createElement("gato-de-mesa-patada");
  host.style.cssText = "all: initial; position: fixed; inset: 0; z-index: 2147483647; pointer-events: none;";
  const root = host.attachShadow({ mode: "closed" });
  root.innerHTML = `
    <style>
      :host { all: initial; }
      .veu { position: fixed; inset: 0; background: rgb(23 23 26 / 0.38); animation: veu 1.2s ease-out forwards; }
      @keyframes veu { 0% { opacity: 0; } 18% { opacity: 1; } 100% { opacity: 1; } }
      .braco { position: fixed; right: -40px; top: 50%; width: min(62vw, 560px); transform-origin: 100% 50%;
        translate: 0 -50%; animation: patada 1.1s cubic-bezier(.3, 1.25, .5, 1) forwards; }
      @keyframes patada {
        0% { transform: translateX(105%) rotate(14deg); }
        34% { transform: translateX(6%) rotate(-10deg); }
        48% { transform: translateX(10%) rotate(-6deg); }
        78% { transform: translateX(12%) rotate(-7deg); }
        100% { transform: translateX(110%) rotate(10deg); }
      }
      .fala { position: fixed; left: 50%; top: calc(50% - 150px); translate: -50% 0;
        margin: 0; padding: 14px 20px; border-radius: 16px; background: #fffdf8; color: #241f1c;
        font: 600 20px/1.3 ui-rounded, "SF Pro Rounded", "Nunito", system-ui, sans-serif;
        box-shadow: 0 10px 30px -10px rgb(0 0 0 / .5); white-space: nowrap;
        animation: fala 1.2s ease-out forwards; }
      @keyframes fala { 0%, 22% { opacity: 0; transform: translateY(8px) scale(.96); } 34% { opacity: 1; transform: none; } 100% { opacity: 1; } }
      @media (prefers-reduced-motion: reduce) {
        .braco { display: none; }
        .fala { animation: none; }
      }
    </style>
    <div class="veu"></div>
    <svg class="braco" viewBox="0 0 400 160" aria-hidden="true">
      <path d="M400 46 C300 40 200 44 150 52 C120 56 100 66 100 80 C100 94 120 104 150 108 C200 116 300 120 400 114 Z" fill="#17171a"/>
      <ellipse cx="96" cy="80" rx="58" ry="50" fill="#17171a"/>
      <ellipse cx="88" cy="88" rx="22" ry="19" fill="#e8a0a8"/>
      <ellipse cx="50" cy="58" rx="10" ry="12" fill="#e8a0a8"/>
      <ellipse cx="46" cy="86" rx="10" ry="12" fill="#e8a0a8"/>
      <ellipse cx="58" cy="112" rx="10" ry="11" fill="#e8a0a8"/>
      <ellipse cx="80" cy="44" rx="9" ry="10" fill="#e8a0a8"/>
      <ellipse cx="120" cy="60" rx="26" ry="14" fill="#fff" opacity=".06"/>
    </svg>
    <p class="fala" role="status">Ei! Agora é hora de foco.</p>`;
  (document.documentElement || document).appendChild(host);
})();
