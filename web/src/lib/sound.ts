type SoundKind = "move" | "capture" | "check" | "castle" | "promote" | "gameEnd" | "illegal";

let ctx: AudioContext | null = null;
const buffers: Partial<Record<"move" | "snap", AudioBuffer>> = {};
let loadingStarted = false;

function getAudioCtx(): AudioContext | null {
  if (typeof window === "undefined") return null;
  if (!ctx) {
    const AudioCtx =
      window.AudioContext ||
      (window as unknown as { webkitAudioContext: typeof AudioContext }).webkitAudioContext;
    if (AudioCtx) ctx = new AudioCtx();
  }
  if (ctx && ctx.state === "suspended") {
    ctx.resume().catch(() => {});
  }
  return ctx;
}

async function fetchAndDecode(key: "move" | "snap", url: string) {
  const c = getAudioCtx();
  if (!c) return;
  try {
    const res = await fetch(url);
    if (!res.ok) return;
    const arr = await res.arrayBuffer();
    buffers[key] = await c.decodeAudioData(arr);
  } catch {
    // fallback handled gracefully
  }
}

export function warmupChessSounds() {
  if (loadingStarted || typeof window === "undefined") return;
  loadingStarted = true;
  fetchAndDecode("move", "/sounds/move.mp3");
  fetchAndDecode("snap", "/sounds/snap.mp3");
}

function playBuffer(
  key: "move" | "snap",
  gainVal = 0.85,
  rate = 1.0,
  delaySec = 0
) {
  const c = getAudioCtx();
  const buf = buffers[key];
  if (!c || !buf) return false;
  const src = c.createBufferSource();
  src.buffer = buf;
  src.playbackRate.value = rate;

  const gain = c.createGain();
  gain.gain.setValueAtTime(gainVal, c.currentTime + delaySec);

  src.connect(gain);
  gain.connect(c.destination);
  src.start(c.currentTime + delaySec);
  return true;
}

function softChime(freq: number, dur: number, gainVal: number, delaySec = 0) {
  const c = getAudioCtx();
  if (!c) return;
  const t = c.currentTime + delaySec;
  const osc = c.createOscillator();
  const gain = c.createGain();
  osc.type = "sine";
  osc.frequency.setValueAtTime(freq, t);
  gain.gain.setValueAtTime(0.001, t);
  gain.gain.linearRampToValueAtTime(gainVal, t + 0.008);
  gain.gain.exponentialRampToValueAtTime(0.0008, t + dur);
  osc.connect(gain);
  gain.connect(c.destination);
  osc.start(t);
  osc.stop(t + dur + 0.01);
}

export function playChessSound(kind: SoundKind, enabled = true) {
  if (!enabled) return;
  try {
    warmupChessSounds();

    switch (kind) {
      case "move":
        playBuffer("move", 0.9, 1.0, 0);
        break;
      case "capture":
        playBuffer("snap", 0.95, 0.95, 0);
        playBuffer("move", 0.55, 0.82, 0.012);
        break;
      case "castle":
        playBuffer("move", 0.85, 1.06, 0);
        playBuffer("move", 0.9, 0.92, 0.085);
        break;
      case "check":
        playBuffer("snap", 0.8, 1.1, 0);
        softChime(880, 0.14, 0.14, 0.005);
        softChime(1318.5, 0.16, 0.1, 0.025);
        break;
      case "promote":
        playBuffer("move", 0.75, 1.1, 0);
        softChime(587.3, 0.12, 0.14, 0.02);
        softChime(880, 0.18, 0.15, 0.08);
        break;
      case "gameEnd":
        playBuffer("snap", 0.7, 0.9, 0);
        softChime(523.25, 0.18, 0.14, 0.02);
        softChime(659.25, 0.22, 0.14, 0.1);
        softChime(783.99, 0.34, 0.16, 0.18);
        break;
      case "illegal":
        playBuffer("move", 0.45, 0.58, 0);
        break;
    }
  } catch {
    // Ignore strict browser audio lock before interaction
  }
}
