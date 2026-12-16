// Regras de site, sem nada de chrome.*: dá para testar em Node.
// Os ids batem com src/domain/focus.ts (o app só aceita esses).
(function (root) {
  const KNOWN = [
    { id: "instagram", label: "Instagram", domains: ["instagram.com"] },
    { id: "tiktok", label: "TikTok", domains: ["tiktok.com"] },
    { id: "facebook", label: "Facebook", domains: ["facebook.com", "fb.com"] },
    { id: "x", label: "X", domains: ["x.com", "twitter.com"] },
    { id: "youtube", label: "YouTube", domains: ["youtube.com", "youtu.be"] },
    { id: "reddit", label: "Reddit", domains: ["reddit.com"] },
  ];
  const DEFAULT_SITES = ["instagram.com", "tiktok.com"];

  /** "https://www.Instagram.com/reels/" -> "instagram.com"; null when it isn't a domain */
  function normalize(input) {
    let text = String(input || "").trim().toLowerCase();
    if (!text) return null;
    if (!/^[a-z]+:\/\//.test(text)) text = "https://" + text;
    let host;
    try { host = new URL(text).hostname; } catch { return null; }
    host = host.replace(/^www\./, "").replace(/\.$/, "");
    return /^([a-z0-9-]+\.)+[a-z]{2,}$/.test(host) ? host : null;
  }

  const covers = (host, domain) => host === domain || host.endsWith("." + domain);

  /** Which blocked site this URL belongs to, or null */
  function match(url, sites) {
    let host;
    try {
      const u = new URL(url);
      if (u.protocol !== "http:" && u.protocol !== "https:") return null;
      host = u.hostname.replace(/^www\./, "");
    } catch { return null; }
    const domain = sites.find((d) => covers(host, d));
    if (!domain) return null;
    const known = KNOWN.find((k) => k.domains.some((d) => covers(domain, d) || covers(host, d)));
    return known ? { id: known.id, label: known.label, domain } : { id: "other", label: domain, domain };
  }

  /** Host permission pattern for a domain and all its subdomains */
  const originPattern = (domain) => `*://*.${domain}/*`;

  root.FocoSites = { DEFAULT_SITES, normalize, match, originPattern };
  if (typeof module !== "undefined") module.exports = root.FocoSites;
})(typeof globalThis !== "undefined" ? globalThis : this);
