type SoundKind = "move" | "capture" | "check" | "castle" | "promote" | "gameEnd" | "illegal";

let ctx: AudioContext | null = null;

function getAudioCtx(): AudioContext | null {
  if (typeof window === "undefined") return null;
  if (!ctx) {
    const AudioCtx = window.AudioContext || (window as unknown as { webkitAudioContext: typeof AudioContext }).webkitAudioContext;
    if (AudioCtx) ctx = new AudioCtx();
  }
  if (ctx && ctx.state === "suspended") {
    ctx.resume().catch(() => {});
  }
  return ctx;
}

function tone(freq: number, dur: number, type: OscillatorType, gainVal: number, delay = 0) {
  const c = getAudioCtx();
  if (!c) return;
  const t = c.currentTime + delay;
  const osc = c.createOscillator();
  const gain = c.createGain();
  osc.type = type;
  osc.frequency.setValueAtTime(freq, t);
  osc.frequency.exponentialRampToValueAtTime(Math.max(40, freq * 0.55), t + dur);

  gain.gain.setValueAtTime(gainVal, t);
  gain.gain.exponentialRampToValueAtTime(0.001, t + dur);

  osc.connect(gain);
  gain.connect(c.destination);
  osc.start(t);
  osc.stop(t + dur + 0.01);
}

export function playChessSound(kind: SoundKind, enabled = true) {
  if (!enabled) return;
  try {
    switch (kind) {
      case "move":
        tone(220, 0.055, "triangle", 0.16);
        break;
      case "capture":
        tone(160, 0.08, "sawtooth", 0.18);
        tone(310, 0.04, "triangle", 0.12);
        break;
      case "castle":
        tone(220, 0.05, "triangle", 0.14, 0);
        tone(260, 0.06, "triangle", 0.15, 0.07);
        break;
      case "promote":
        tone(392, 0.08, "sine", 0.16, 0);
        tone(523, 0.11, "sine", 0.18, 0.06);
        break;
      case "check":
        tone(540, 0.09, "square", 0.12, 0);
        tone(420, 0.11, "triangle", 0.14, 0.04);
        break;
      case "gameEnd":
        tone(330, 0.12, "triangle", 0.16, 0);
        tone(440, 0.14, "triangle", 0.16, 0.09);
        tone(554, 0.22, "sine", 0.18, 0.18);
        break;
      case "illegal":
        tone(130, 0.09, "sawtooth", 0.1);
        break;
    }
  } catch {
    // Ignore audio context errors on strict mobile policies
  }
}
