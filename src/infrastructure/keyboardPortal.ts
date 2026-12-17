import { Message, sessionBus, Variant, type MessageBus } from "dbus-next";

/**
 * Presses keys for the user through the desktop's Remote Desktop portal (the
 * Wayland way: GNOME, KDE…). The system asks the user for permission in its
 * own dialog; with "persist", the answer is remembered through a restore token,
 * so later sessions start without asking again until the user revokes it.
 */
const DEST = "org.freedesktop.portal.Desktop";
const PATH = "/org/freedesktop/portal/desktop";
const REMOTE = "org.freedesktop.portal.RemoteDesktop";
const KEYBOARD = 1, PERSIST_UNTIL_REVOKED = 2;
const KEY_LEFTCTRL = 29, KEY_W = 17;

export class KeyboardPortal {
  private bus: MessageBus | null = null;
  private session: string | null = null;
  private counter = 0;

  get ready(): boolean { return this.session !== null; }

  /**
   * Opens a session. Without a token (or with one the system no longer
   * accepts) the system shows its permission dialog. Resolves to the token to
   * keep for next time; rejects if the user says no or there is no portal.
   */
  async start(restoreToken: string | null): Promise<string | null> {
    if (this.session) return restoreToken;
    this.bus ??= sessionBus();
    const created = await this.request("CreateSession", "a{sv}", (h) => [{ handle_token: h, session_handle_token: new Variant("s", this.token("gato")) }]);
    const session = String(created.session_handle?.value ?? "");
    if (!session) throw new Error("sem sessão");
    const select: Record<string, Variant> = { types: new Variant("u", KEYBOARD), persist_mode: new Variant("u", PERSIST_UNTIL_REVOKED) };
    if (restoreToken) select.restore_token = new Variant("s", restoreToken);
    await this.request("SelectDevices", "oa{sv}", (h) => [session, { handle_token: h, ...select }]);
    const started = await this.request("Start", "osa{sv}", (h) => [session, "", { handle_token: h }]);
    if (!((Number(started.devices?.value ?? 0) & KEYBOARD))) throw new Error("teclado não liberado");
    this.session = session;
    return (started.restore_token?.value as string | undefined) ?? restoreToken;
  }

  /** Ctrl+W: closes the tab in front, in the window that has the focus */
  async closeTabInFront(): Promise<void> {
    await this.key(KEY_LEFTCTRL, 1);
    await this.key(KEY_W, 1);
    await this.key(KEY_W, 0);
    await this.key(KEY_LEFTCTRL, 0);
  }

  stop(): void {
    if (this.session && this.bus) {
      this.bus.call(new Message({ destination: DEST, path: this.session, interface: "org.freedesktop.portal.Session", member: "Close" })).catch(() => {});
    }
    this.session = null;
    this.bus?.disconnect();
    this.bus = null;
  }

  private async key(code: number, state: 0 | 1): Promise<void> {
    if (!this.bus || !this.session) throw new Error("sem permissão");
    await this.bus.call(new Message({
      destination: DEST, path: PATH, interface: REMOTE, member: "NotifyKeyboardKeycode",
      signature: "oa{sv}iu", body: [this.session, {}, code, state],
    }));
  }

  private token(prefix: string): string {
    return `${prefix}_${process.pid}_${++this.counter}`;
  }

  /** Calls a portal method and waits for the Response signal on its request object */
  private async request(member: string, signature: string, body: (handle: Variant) => unknown[]): Promise<Record<string, Variant>> {
    const bus = this.bus!;
    const handle = this.token("pedido");
    // our unique bus name is only known once connected: a ping waits for that
    await bus.call(new Message({ destination: "org.freedesktop.DBus", path: "/org/freedesktop/DBus", interface: "org.freedesktop.DBus.Peer", member: "Ping" }));
    const name = (bus as unknown as { name: string | null }).name ?? "";
    const sender = name.slice(1).replace(/\./g, "_");
    const path = `${PATH}/request/${sender}/${handle}`;
    const rule = `type='signal',interface='org.freedesktop.portal.Request',member='Response',path='${path}'`;
    await bus.call(new Message({ destination: "org.freedesktop.DBus", path: "/org/freedesktop/DBus", interface: "org.freedesktop.DBus", member: "AddMatch", signature: "s", body: [rule] }));
    let cleanup = () => {};
    const response = new Promise<Record<string, Variant>>((resolve, reject) => {
      const on = (msg: Message) => {
        if (msg.path !== path || msg.member !== "Response") return;
        cleanup();
        const [code, results] = msg.body as [number, Record<string, Variant>];
        if (code === 0) resolve(results);
        else reject(new Error(code === 1 ? "recusado" : "falhou"));
      };
      const timer = setTimeout(() => { cleanup(); reject(new Error("sem resposta")); }, 120_000);
      cleanup = () => {
        clearTimeout(timer);
        bus.removeListener("message", on);
      };
      bus.on("message", on);
    });
    try {
      await bus.call(new Message({ destination: DEST, path: PATH, interface: REMOTE, member, signature, body: body(new Variant("s", handle)) }));
      return await response;
    } catch (err) {
      cleanup();
      throw err;
    } finally {
      bus.call(new Message({ destination: "org.freedesktop.DBus", path: "/org/freedesktop/DBus", interface: "org.freedesktop.DBus", member: "RemoveMatch", signature: "s", body: [rule] })).catch(() => {});
    }
  }
}
