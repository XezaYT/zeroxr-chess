import asyncio
import os
import re
import subprocess
import threading
import time
from typing import List, Optional

from fastapi import FastAPI, HTTPException
from fastapi.middleware.cors import CORSMiddleware
from pydantic import BaseModel, Field

ENGINE_BIN = "/app/zeroxr"
ENGINE_THREADS = max(1, min(os.cpu_count() or 2, 4))
ENGINE_HASH_MB = 128

app = FastAPI(title="ZeroXR 1.0 NNUE Engine API")
app.add_middleware(
    CORSMiddleware,
    allow_origins=["*"],
    allow_credentials=False,
    allow_methods=["*"],
    allow_headers=["*"],
)


class MoveRequest(BaseModel):
    fen: Optional[str] = None
    moves: List[str] = Field(default_factory=list)
    movetime: int = Field(default=600, ge=20, le=5000)
    depth: Optional[int] = Field(default=None, ge=1, le=20)
    skill: int = Field(default=20, ge=1, le=20)
    contempt: int = Field(default=25, ge=0, le=300)


class EngineProcess:
    def __init__(self) -> None:
        self._lock = threading.Lock()
        self._proc: Optional[subprocess.Popen[str]] = None
        self.engine_name = "ZeroXR 1.0 NNUE"
        self.nnue_loaded = False

    def _ensure_started(self) -> subprocess.Popen[str]:
        if self._proc is not None and self._proc.poll() is None:
            return self._proc

        self._proc = subprocess.Popen(
            [ENGINE_BIN],
            cwd="/app",
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
            text=True,
            bufsize=1,
        )
        self._send("uci")
        while True:
            line = self._readline()
            if line.startswith("id name "):
                self.engine_name = line[len("id name ") :].strip()
                self.nnue_loaded = "NNUE" in self.engine_name
            elif line == "uciok":
                break
        self._send(f"setoption name Hash value {ENGINE_HASH_MB}")
        self._send(f"setoption name Threads value {ENGINE_THREADS}")
        self._send("isready")
        while self._readline() != "readyok":
            pass
        return self._proc

    def _send(self, cmd: str) -> None:
        assert self._proc is not None and self._proc.stdin is not None
        self._proc.stdin.write(cmd + "\n")
        self._proc.stdin.flush()

    def _readline(self) -> str:
        assert self._proc is not None and self._proc.stdout is not None
        line = self._proc.stdout.readline()
        if not line:
            raise RuntimeError("ZeroXR engine process exited unexpectedly")
        return line.strip()

    def search(self, req: MoveRequest) -> dict:
        with self._lock:
            for attempt in range(2):
                try:
                    self._ensure_started()
                    self._send(f"setoption name Skill Level value {req.skill}")
                    self._send(f"setoption name Contempt value {req.contempt}")

                    if req.fen:
                        # Basic sanity sanitization against newline injection
                        clean_fen = " ".join(req.fen.strip().splitlines()[:1]).split()
                        pos_cmd = f"position fen {' '.join(clean_fen[:6])}"
                    else:
                        pos_cmd = "position startpos"

                    if req.moves:
                        safe_moves = [m for m in req.moves if re.fullmatch(r"[a-h][1-8][a-h][1-8][nbrq]?", m)]
                        if safe_moves:
                            pos_cmd += " moves " + " ".join(safe_moves)

                    self._send(pos_cmd)

                    go_cmd = f"go depth {req.depth}" if req.depth else f"go movetime {req.movetime}"
                    t0 = time.time()
                    self._send(go_cmd)

                    info = {
                        "depth": 1,
                        "seldepth": 1,
                        "scoreCp": 0,
                        "mate": None,
                        "nodes": 0,
                        "nps": 0,
                        "pv": [],
                    }
                    bestmove = "0000"
                    ponder = None

                    while True:
                        line = self._readline()
                        if line.startswith("info "):
                            toks = line.split()
                            i = 1
                            while i < len(toks):
                                k = toks[i]
                                if k == "depth" and i + 1 < len(toks):
                                    info["depth"] = int(toks[i + 1])
                                    i += 2
                                elif k == "seldepth" and i + 1 < len(toks):
                                    info["seldepth"] = int(toks[i + 1])
                                    i += 2
                                elif k == "nodes" and i + 1 < len(toks):
                                    info["nodes"] = int(toks[i + 1])
                                    i += 2
                                elif k == "nps" and i + 1 < len(toks):
                                    info["nps"] = int(toks[i + 1])
                                    i += 2
                                elif k == "score" and i + 2 < len(toks):
                                    kind, val = toks[i + 1], int(toks[i + 2])
                                    if kind == "cp":
                                        info["scoreCp"] = val
                                        info["mate"] = None
                                    elif kind == "mate":
                                        info["mate"] = val
                                    i += 3
                                elif k == "pv":
                                    info["pv"] = toks[i + 1 :]
                                    break
                                else:
                                    i += 1
                        elif line.startswith("bestmove "):
                            parts = line.split()
                            bestmove = parts[1] if len(parts) > 1 else "0000"
                            if len(parts) > 3 and parts[2] == "ponder":
                                ponder = parts[3]
                            break

                    elapsed_ms = int((time.time() - t0) * 1000)
                    return {
                        "bestmove": bestmove,
                        "ponder": ponder,
                        "engine": self.engine_name,
                        "backend": "hf-docker",
                        "threads": ENGINE_THREADS,
                        "timeMs": elapsed_ms,
                        **info,
                    }
                except Exception as exc:
                    self._proc = None
                    if attempt == 1:
                        raise HTTPException(status_code=500, detail=str(exc))
        raise HTTPException(status_code=500, detail="Engine search failed")


engine = EngineProcess()


@app.on_event("startup")
def warmup() -> None:
    try:
        engine._ensure_started()
    except Exception:
        pass


@app.get("/")
@app.get("/health")
def health() -> dict:
    ok = os.path.exists(ENGINE_BIN) and os.path.exists("/app/zeroxr.nnue")
    return {
        "ok": ok,
        "engine": engine.engine_name,
        "nnueLoaded": engine.nnue_loaded,
        "threads": ENGINE_THREADS,
        "backend": "hf-docker",
    }


@app.post("/move")
async def get_move(req: MoveRequest) -> dict:
    return await asyncio.to_thread(engine.search, req)
