/** A tiny synthesized sleigh bell: two bright partials that fade fast */
export class Jingle {
  private ctx: AudioContext | null = null;
  private last = 0;

  ring(): void {
    const now = performance.now();
    if (now - this.last < 180) return; // a burst of Enters is one jingle, not a din
    this.last = now;
    this.ctx ??= new AudioContext();
    const ctx = this.ctx;
    void ctx.resume();
    const t = ctx.currentTime;
    const out = ctx.createGain();
    out.gain.setValueAtTime(0.0001, t);
    out.gain.exponentialRampToValueAtTime(0.09, t + 0.008);
    out.gain.exponentialRampToValueAtTime(0.0001, t + 0.55);
    out.connect(ctx.destination);
    for (const [freq, level, delay] of [[2637, 1, 0], [3951, 0.45, 0], [2793, 0.6, 0.07]] as const) {
      const osc = ctx.createOscillator();
      const g = ctx.createGain();
      osc.type = "sine";
      osc.frequency.value = freq;
      g.gain.value = level;
      osc.connect(g).connect(out);
      osc.start(t + delay);
      osc.stop(t + 0.6);
    }
  }
}
