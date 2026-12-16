import { createServer, type IncomingMessage, type Server, type ServerResponse } from "node:http";
import { isDistraction, type Distraction } from "../domain/focus";

/** Fixed, documented port: the browser extension posts here */
export const FOCUS_BRIDGE_PORT = 47613;
const MAX_BODY = 2048;
/** The app's own extension: Chromium browsers get its fixed id (from the "key" in extension/manifest.json); Firefox
 *  gives every install a random uuid, so there any extension origin is accepted */
export const EXTENSION_ID = "cogdacoicpidgfbanmmamignnbbndlce";
export const EXTENSION_ORIGIN = new RegExp(`^(chrome-extension://${EXTENSION_ID}|moz-extension://[a-f0-9-]+)$`, "i");

/**
 * Tiny local endpoint for the browser extension's focus guard. Listens on
 * 127.0.0.1 only, accepts only extension origins and a known site id.
 */
export class FocusBridge {
  private server: Server | null = null;

  /** `onDistraction` answers how many ms until the tab should close (the cat's show), or 0 for at once */
  /** `studyOn` answers the extension's "is study mode on?", which also tells the app the extension is there */
  constructor(
    private readonly onDistraction: (site: Distraction, domain?: string) => number,
    private readonly studyOn: () => boolean = () => false,
    private readonly blocked: () => readonly string[] = () => [],
  ) {}

  start(): void {
    if (this.server) return;
    const server = createServer((req, res) => this.handle(req, res));
    // another copy of the app, or something else on the port: the cat just doesn't listen
    server.on("error", () => { this.server = null; });
    server.listen(FOCUS_BRIDGE_PORT, "127.0.0.1");
    this.server = server;
  }

  stop(): void {
    this.server?.close();
    this.server = null;
  }

  private handle(req: IncomingMessage, res: ServerResponse): void {
    const origin = req.headers.origin ?? "";
    if (!EXTENSION_ORIGIN.test(origin)) return end(res, 403);
    res.setHeader("Access-Control-Allow-Origin", origin);
    res.setHeader("Vary", "Origin");
    if (req.method === "OPTIONS") {
      res.setHeader("Access-Control-Allow-Methods", "GET, POST");
      res.setHeader("Access-Control-Allow-Headers", "Content-Type");
      return end(res, 204);
    }
    if (req.method === "GET" && req.url === "/study") {
      res.setHeader("Content-Type", "application/json");
      res.statusCode = 200;
      // the extension follows the app's list while the app's study mode is on
      return void res.end(JSON.stringify({ on: this.studyOn(), sites: this.blocked() }));
    }
    if (req.method !== "POST" || req.url !== "/distraction") return end(res, 404);

    let body = "";
    let tooBig = false;
    req.setEncoding("utf8");
    req.on("data", (chunk: string) => {
      body += chunk;
      if (body.length > MAX_BODY) { tooBig = true; req.destroy(); }
    });
    req.on("end", () => {
      if (tooBig) return end(res, 413);
      let site: unknown, domain: unknown;
      try { ({ site, domain } = JSON.parse(body) as { site?: unknown; domain?: unknown }); } catch { return end(res, 400); }
      if (!isDistraction(site)) return end(res, 400);
      const closeIn = Math.max(0, Math.min(15000, Math.round(this.onDistraction(site, typeof domain === "string" ? domain.slice(0, 100) : undefined))));
      res.setHeader("Content-Type", "application/json");
      res.statusCode = 200;
      res.end(JSON.stringify({ closeIn }));
    });
  }
}

function end(res: ServerResponse, status: number): void {
  res.statusCode = status;
  res.end();
}
