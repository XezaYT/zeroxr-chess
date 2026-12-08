/* eslint-disable no-undef */
let wasmModule = null;
let initPromise = null;
let nnueReady = false;

async function ensureReady() {
  if (wasmModule && nnueReady) return;
  if (initPromise) return initPromise;

  initPromise = (async () => {
    self.postMessage({ type: "status", status: "loading", message: "Loading ZeroXR WASM & NNUE brain (12 MB)..." });

    importScripts("/engine/zeroxr.js");
    if (typeof createZeroXRModule !== "function") {
      throw new Error("createZeroXRModule missing from /engine/zeroxr.js");
    }

    const mod = await createZeroXRModule({
      locateFile: (file) => `/engine/${file}`,
    });

    const resp = await fetch("/engine/zeroxr.nnue");
    if (!resp.ok) {
      throw new Error(`Failed to fetch zeroxr.nnue (${resp.status})`);
    }
    const buf = new Uint8Array(await resp.arrayBuffer());
    mod.FS.writeFile("/zeroxr.nnue", buf);

    const ok = mod.ccall("zeroxr_init", "number", ["string"], ["/zeroxr.nnue"]);
    if (!ok) {
      throw new Error("Failed to initialize NNUE weights inside WASM");
    }

    wasmModule = mod;
    nnueReady = true;
    self.postMessage({
      type: "status",
      status: "ready",
      nnueLoaded: true,
      message: "ZeroXR 1.0 NNUE ready in browser",
    });
  })();

  try {
    await initPromise;
  } catch (err) {
    initPromise = null;
    self.postMessage({
      type: "status",
      status: "error",
      message: err?.message || "Failed to start ZeroXR WASM engine",
    });
    throw err;
  }
}

function parseUciOutput(raw) {
  const lines = String(raw || "").split(/\r?\n/);
  const info = {
    depth: 1,
    seldepth: 1,
    scoreCp: 0,
    mate: null,
    nodes: 0,
    nps: 0,
    timeMs: 0,
    pv: [],
  };
  let bestmove = "0000";
  let ponder = null;

  for (const line of lines) {
    if (line.startsWith("info ")) {
      const toks = line.trim().split(/\s+/);
      for (let i = 1; i < toks.length; ) {
        const k = toks[i];
        if (k === "depth" && i + 1 < toks.length) {
          info.depth = parseInt(toks[i + 1], 10) || 1;
          i += 2;
        } else if (k === "seldepth" && i + 1 < toks.length) {
          info.seldepth = parseInt(toks[i + 1], 10) || 1;
          i += 2;
        } else if (k === "nodes" && i + 1 < toks.length) {
          info.nodes = parseInt(toks[i + 1], 10) || 0;
          i += 2;
        } else if (k === "nps" && i + 1 < toks.length) {
          info.nps = parseInt(toks[i + 1], 10) || 0;
          i += 2;
        } else if (k === "time" && i + 1 < toks.length) {
          info.timeMs = parseInt(toks[i + 1], 10) || 0;
          i += 2;
        } else if (k === "score" && i + 2 < toks.length) {
          const kind = toks[i + 1];
          const val = parseInt(toks[i + 2], 10) || 0;
          if (kind === "cp") {
            info.scoreCp = val;
            info.mate = null;
          } else if (kind === "mate") {
            info.mate = val;
          }
          i += 3;
        } else if (k === "pv") {
          info.pv = toks.slice(i + 1);
          break;
        } else {
          i += 1;
        }
      }
    } else if (line.startsWith("bestmove ")) {
      const parts = line.trim().split(/\s+/);
      bestmove = parts[1] || "0000";
      if (parts.length > 3 && parts[2] === "ponder") {
        ponder = parts[3];
      }
    }
  }
  return { bestmove, ponder, ...info };
}

self.onmessage = async (event) => {
  const msg = event.data || {};
  if (msg.type === "warmup") {
    try {
      await ensureReady();
    } catch {
      // handled in ensureReady
    }
    return;
  }

  if (msg.type === "search") {
    const { id, fen, moves, movetime = 500, depth, skill = 20, contempt = 25 } = msg;
    try {
      await ensureReady();
      const t0 = performance.now();
      const cmds = [
        `setoption name Skill Level value ${Math.max(1, Math.min(20, skill))}`,
        `setoption name Contempt value ${Math.max(0, Math.min(300, contempt))}`,
      ];
      if (fen) {
        cmds.push(`position fen ${fen}`);
      } else if (Array.isArray(moves) && moves.length > 0) {
        cmds.push(`position startpos moves ${moves.join(" ")}`);
      } else {
        cmds.push("position startpos");
      }
      cmds.push(depth ? `go depth ${depth}` : `go movetime ${Math.max(20, Math.min(5000, movetime))}`);

      const raw = wasmModule.ccall("zeroxr_command", "string", ["string"], [cmds.join("\n")]);
      const parsed = parseUciOutput(raw);
      const wallMs = Math.round(performance.now() - t0);
      self.postMessage({
        type: "result",
        id,
        ok: true,
        result: {
          ...parsed,
          timeMs: parsed.timeMs || wallMs,
          engine: "ZeroXR 1.0 NNUE (WASM)",
          backend: "wasm",
          threads: 1,
        },
      });
    } catch (err) {
      self.postMessage({
        type: "result",
        id,
        ok: false,
        error: err?.message || "WASM search error",
      });
    }
  }
};
