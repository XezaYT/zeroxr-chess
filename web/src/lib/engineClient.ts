export type EngineBackendMode = "auto" | "cloud" | "wasm";

export interface EngineSearchResult {
  bestmove: string;
  ponder?: string | null;
  depth: number;
  seldepth: number;
  scoreCp: number;
  mate: number | null;
  whiteEvalCp: number;
  whiteMate: number | null;
  nodes: number;
  nps: number;
  timeMs: number;
  pv: string[];
  engine: string;
  backend: "hf-docker" | "wasm";
  threads: number;
}

export interface WasmStatus {
  status: "idle" | "loading" | "ready" | "error";
  message: string;
  nnueLoaded?: boolean;
}

class ZeroXREngineClient {
  private worker: Worker | null = null;
  private reqId = 0;
  private pending = new Map<
    number,
    { resolve: (res: EngineSearchResult) => void; reject: (err: Error) => void }
  >();
  private statusListeners = new Set<(s: WasmStatus) => void>();
  public wasmStatus: WasmStatus = { status: "idle", message: "WASM standby" };

  onWasmStatus(cb: (s: WasmStatus) => void) {
    this.statusListeners.add(cb);
    cb(this.wasmStatus);
    return () => {
      this.statusListeners.delete(cb);
    };
  }

  private emitStatus(s: WasmStatus) {
    this.wasmStatus = s;
    this.statusListeners.forEach((cb) => cb(s));
  }

  ensureWorker(): Worker {
    if (typeof window === "undefined") {
      throw new Error("Worker unavailable on SSR");
    }
    if (!this.worker) {
      this.worker = new Worker("/workers/zeroxr-worker.js");
      this.worker.onmessage = (event) => {
        const msg = event.data || {};
        if (msg.type === "status") {
          this.emitStatus({
            status: msg.status,
            message: msg.message || "",
            nnueLoaded: Boolean(msg.nnueLoaded),
          });
        } else if (msg.type === "result") {
          const entry = this.pending.get(msg.id);
          if (entry) {
            this.pending.delete(msg.id);
            if (msg.ok) {
              entry.resolve(msg.result);
            } else {
              entry.reject(new Error(msg.error || "Engine search failed"));
            }
          }
        }
      };
      this.worker.onerror = (err) => {
        this.emitStatus({
          status: "error",
          message: err.message || "WASM worker crashed",
        });
      };
    }
    return this.worker;
  }

  warmupWasm() {
    try {
      const w = this.ensureWorker();
      w.postMessage({ type: "warmup" });
    } catch {
      // ignore on SSR
    }
  }

  private normalizeWhitePerspective(
    res: Omit<EngineSearchResult, "whiteEvalCp" | "whiteMate">,
    fen: string
  ): EngineSearchResult {
    const stmIsBlack = (fen.split(" ")[1] || "w") === "b";
    const sign = stmIsBlack ? -1 : 1;
    return {
      ...res,
      whiteEvalCp: res.scoreCp * sign,
      whiteMate: res.mate !== null ? res.mate * sign : null,
    };
  }

  async searchWasm(params: {
    fen: string;
    moves?: string[];
    movetime?: number;
    depth?: number;
    skill?: number;
    contempt?: number;
  }): Promise<EngineSearchResult> {
    const w = this.ensureWorker();
    const id = ++this.reqId;
    const raw = await new Promise<Omit<EngineSearchResult, "whiteEvalCp" | "whiteMate">>(
      (resolve, reject) => {
        this.pending.set(id, {
          resolve: resolve as (r: EngineSearchResult) => void,
          reject,
        });
        w.postMessage({ type: "search", id, ...params });
      }
    );
    return this.normalizeWhitePerspective(raw, params.fen);
  }

  async searchCloud(params: {
    fen: string;
    moves?: string[];
    movetime?: number;
    depth?: number;
    skill?: number;
    contempt?: number;
    customUrl?: string;
  }): Promise<EngineSearchResult> {
    const res = await fetch("/api/move", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify(params),
    });
    if (!res.ok) {
      const errBody = await res.json().catch(() => ({}));
      throw new Error(errBody.error || `Cloud HTTP ${res.status}`);
    }
    const raw = await res.json();
    return this.normalizeWhitePerspective(raw, params.fen);
  }

  async search(params: {
    fen: string;
    moves?: string[];
    movetime?: number;
    depth?: number;
    skill?: number;
    contempt?: number;
    mode: EngineBackendMode;
    customUrl?: string;
    cloudAvailable?: boolean;
  }): Promise<EngineSearchResult> {
    const { mode, customUrl, cloudAvailable, ...searchArgs } = params;
    const shouldTryCloud =
      mode === "cloud" || (mode === "auto" && (Boolean(customUrl) || Boolean(cloudAvailable)));

    if (shouldTryCloud) {
      try {
        return await this.searchCloud({ ...searchArgs, customUrl });
      } catch (err) {
        if (mode === "cloud") throw err;
        // Seamless fallback to in-browser ZeroXR WASM
      }
    }
    return this.searchWasm(searchArgs);
  }
}

export const engineClient = new ZeroXREngineClient();
