/**
 * Sites the browser extension can report. The cat only ever shows one of
 * these labels: text that arrives over the network is never displayed.
 */
export const DISTRACTIONS = {
  instagram: "Instagram",
  tiktok: "TikTok",
  facebook: "Facebook",
  x: "X",
  youtube: "YouTube",
  reddit: "Reddit",
  other: "Site",
} as const;

export type Distraction = keyof typeof DISTRACTIONS;

export const isDistraction = (value: unknown): value is Distraction =>
  typeof value === "string" && Object.prototype.hasOwnProperty.call(DISTRACTIONS, value);

/** A site to close: which known site it is (or "other"), its domain, and the name the cat shows */
export interface Target { id: Distraction; domain: string; name: string }

/** What study mode closes until the user changes the list; YouTube stays out, it is often where the class is */
export const DEFAULT_BLOCKED: readonly string[] = ["instagram.com", "tiktok.com", "facebook.com", "x.com", "twitter.com", "reddit.com"];
export const MAX_BLOCKED = 40;

const KNOWN: { id: Exclude<Distraction, "other">; domains: string[] }[] = [
  { id: "instagram", domains: ["instagram.com"] },
  { id: "tiktok", domains: ["tiktok.com"] },
  { id: "facebook", domains: ["facebook.com", "fb.com"] },
  { id: "x", domains: ["x.com", "twitter.com"] },
  { id: "youtube", domains: ["youtube.com", "youtu.be"] },
  { id: "reddit", domains: ["reddit.com"] },
];

const covers = (host: string, domain: string) => host === domain || host.endsWith(`.${domain}`);

/** "https://www.Netflix.com/browse" -> "netflix.com"; null when it isn't a plain domain. Only [a-z0-9.-] ever comes out. */
export function normalizeDomain(input: string): string | null {
  let text = String(input ?? "").trim().toLowerCase();
  if (!text) return null;
  if (!/^[a-z]+:\/\//.test(text)) text = `https://${text}`;
  let host: string;
  try { host = new URL(text).hostname; } catch { return null; }
  host = host.replace(/^www\./, "").replace(/\.$/, "");
  return /^([a-z0-9-]+\.)+[a-z]{2,}$/.test(host) && host.length <= 80 ? host : null;
}

/** The target for a blocked domain: known sites keep their proper name, the others show their domain */
export function targetOf(domain: string): Target {
  const known = KNOWN.find((k) => k.domains.some((d) => covers(domain, d)));
  return known ? { id: known.id, domain, name: DISTRACTIONS[known.id] } : { id: "other", domain, name: domain };
}

/** Which blocked site a tab's address belongs to, if any (web pages only) */
export function matchUrl(url: string, blocked: readonly string[]): Target | null {
  let u: URL;
  try { u = new URL(url); } catch { return null; }
  if (u.protocol !== "http:" && u.protocol !== "https:") return null;
  const host = u.hostname.toLowerCase().replace(/^www\./, "");
  const domain = blocked.find((d) => covers(host, d));
  return domain ? targetOf(domain) : null;
}

/** For window titles: "Instagram", or "netflix" for netflix.com */
export const windowName = (t: Target) => (t.id === "other" ? t.domain.split(".")[0] : t.name);
