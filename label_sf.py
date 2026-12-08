#!/usr/bin/env python3
"""
Parallel Stockfish 19 Teacher Distillation Labeler
Reads FEN|wdl lines from positions.txt and labels each with Stockfish 19's search score!
"""

import argparse
import multiprocessing as mp
import subprocess
import time
from pathlib import Path


def worker(chunk, nodes, out_path):
    p = subprocess.Popen(
        ["stockfish"],
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.DEVNULL,
        text=True,
        bufsize=1,
    )
    p.stdin.write("uci\nsetoption name Threads value 1\nsetoption name Hash value 4\nisready\n")
    p.stdin.flush()
    while not p.stdout.readline().startswith("readyok"):
        pass

    results = []
    for idx, line in enumerate(chunk):
        line = line.strip()
        if not line or "|" not in line:
            continue
        fen, wdl = line.rsplit("|", 1)
        p.stdin.write(f"position fen {fen}\ngo nodes {nodes}\n")
        p.stdin.flush()

        cp = None
        while True:
            ln = p.stdout.readline()
            if not ln:
                break
            s = ln.strip()
            if s.startswith("info ") and " score " in s:
                toks = s.split()
                for i, t in enumerate(toks):
                    if t == "score" and i + 2 < len(toks):
                        if toks[i + 1] == "cp":
                            cp = int(toks[i + 2])
                        elif toks[i + 1] == "mate":
                            m = int(toks[i + 2])
                            cp = 2500 if m > 0 else -2500
            elif s.startswith("bestmove "):
                break

        if cp is not None:
            results.append(f"{fen}|{cp}|{wdl}\n")

    p.stdin.write("quit\n")
    p.stdin.flush()
    p.wait()
    Path(out_path).write_text("".join(results), encoding="utf-8")
    return len(results)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--in", dest="inp", default="positions.txt")
    parser.add_argument("--out", default="labeled.txt")
    parser.add_argument("--nodes", type=int, default=1200)
    parser.add_argument("--workers", type=int, default=6)
    args = parser.parse_args()

    lines = [ln for ln in Path(args.inp).read_text(encoding="utf-8").splitlines() if "|" in ln]
    total = len(lines)
    print(f"Labeling {total} positions using {args.workers} Stockfish 19 workers (nodes={args.nodes})...")
    t0 = time.monotonic()

    chunks = [lines[i::args.workers] for i in range(args.workers)]
    tmp_files = [f"/data/user/0/ai.antigem/files/usr/tmp/sf_lbl_{i}.txt" for i in range(args.workers)]

    with mp.Pool(args.workers) as pool:
        counts = pool.starmap(worker, [(chunks[i], args.nodes, tmp_files[i]) for i in range(args.workers)])

    with open(args.out, "w", encoding="utf-8") as out:
        for tf in tmp_files:
            p = Path(tf)
            if p.exists():
                out.write(p.read_text(encoding="utf-8"))
                p.unlink()

    dt = time.monotonic() - t0
    done = sum(counts)
    print(f"Done! Labeled {done} positions in {dt:.1f}s ({done/max(dt,0.1):.1f} pos/s) -> {args.out}")


if __name__ == "__main__":
    main()
