import type { InputSource, Point, RawInput } from "../application/ports";

interface HookEvent { keycode: number; x: number; y: number; button: number; rotation: number }

// libuiohook numbers buttons 1 = left, 2 = right, 3 = middle
const BUTTONS = { 1: "left", 2: "right", 3: "middle" } as const;
const buttonOf = (n: number) => BUTTONS[n as 1 | 2 | 3] ?? "left";
interface UiohookApi {
  on(event: string, listener: (e: HookEvent) => void): void;
  removeAllListeners(): void;
  start(): void;
  stop(): void;
}

// libuiohook codes that differ from Linux evdev numbering
const TO_EVDEV: Record<number, number> = {
  0xe048: 103, 0xe04b: 105, 0xe04d: 106, 0xe050: 108, 0x0e53: 111, 0x0e5b: 125, 0x0e5d: 127,
  0x0e1d: 97, 0x0e38: 100, 0x0e1c: 96, 0x0e35: 98, 0x0e45: 69,
};
const evdev = (code: number) => TO_EVDEV[code] ?? code;

/** How long to wait between checks while macOS has not yet allowed the hook */
const RETRY_MS = 2000;

/** Global keyboard and mouse hook (libuiohook). Used on Windows and macOS. */
export class HookInput implements InputSource {
  private hook: UiohookApi | null = null;
  private retry: ReturnType<typeof setTimeout> | null = null;

  /**
   * toDip converts physical pixels to the window system's coordinates.
   * trusted, on macOS, says whether the app may watch the keyboard (Accessibility); with
   * ask true it also shows the system's request. libuiohook throws when it may not, so the
   * hook waits for the permission instead of taking the app down.
   */
  constructor(
    private readonly toDip: (p: Point) => Point,
    private readonly trusted: (ask: boolean) => boolean = () => true,
  ) {}

  start(emit: (input: RawInput) => void): void {
    // Loaded lazily: the native module only exists where it is needed
    // eslint-disable-next-line @typescript-eslint/no-require-imports
    const hook = (require("uiohook-napi") as { uIOhook: UiohookApi }).uIOhook;
    // libuiohook aborts the whole app (napi_fatal_error) when a listener throws, so none may
    const on = (event: string, handle: (e: HookEvent) => void) =>
      hook.on(event, (e) => {
        try {
          handle(e);
        } catch (err) {
          console.warn(`Erro ao tratar ${event} do teclado/mouse:`, err);
        }
      });
    on("keydown", (e) => emit({ kind: "key", code: evdev(e.keycode), down: true }));
    on("keyup", (e) => emit({ kind: "key", code: evdev(e.keycode), down: false }));
    on("mousedown", (e) => emit({ kind: "button", which: buttonOf(e.button), down: true }));
    on("mouseup", (e) => emit({ kind: "button", which: buttonOf(e.button), down: false }));
    // positive rotation scrolls down
    on("wheel", (e) => emit({ kind: "wheel", direction: e.rotation > 0 ? -1 : 1 }));
    on("mousemove", (e) => emit({ kind: "point", ...this.toDip({ x: e.x, y: e.y }) }));
    this.hook = hook;
    this.begin(true);
  }

  /** Starts the hook once it is allowed; until then checks again every few seconds */
  private begin(firstTry: boolean): void {
    this.retry = null;
    if (!this.hook) return;
    let started = false;
    if (this.trusted(firstTry)) {
      try {
        this.hook.start();
        started = true;
      } catch (err) {
        console.warn("O gato ainda não consegue ver o teclado:", err);
      }
    }
    if (!started) this.retry = setTimeout(() => this.begin(false), RETRY_MS);
  }

  stop(): void {
    if (this.retry) clearTimeout(this.retry);
    this.retry = null;
    this.hook?.removeAllListeners();
    try {
      this.hook?.stop();
    } catch {
      /* it never started: macOS had not allowed it yet */
    }
    this.hook = null;
  }
}
