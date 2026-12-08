# ZeroXR Chess Engine

A C++20 bitboard UCI chess engine with **ARM64 NEON (`+dotprod`) NNUE evaluation**, **Correction History**, **Singular Extensions**, **ProbCut**, **Anti-Draw Contempt**, and a **PyTorch CUDA Cloud Trainer**.

## Features
- **Board & Move Gen**: 64-bit bitboards, ray-scan sliders, Zobrist hashing, Static Exchange Evaluation (`SEE`), verified 7/7 on standard `perft` suites (~24 MN/s on mobile ARM64).
- **Search**: Lockless XOR Transposition Table + Lazy SMP, PVS + Iterative Deepening + Aspiration Windows, Correction History (Pawn + Non-Pawn), Singular & Double Extensions, Multi-Cut, ProbCut, Capture & 1/2-ply Continuation History, LMR, NMP, Dynamic Time Management, and Anti-Draw `Contempt`.
- **NNUE (`zeroxr.nnue`)**: `(16 Mirrored King Buckets x 768) -> 512 x 2 (SCReLU) -> 8 Material Output Buckets`, auto-loaded if `zeroxr.nnue` exists in the working directory (falls back to ~2700+ Elo PeSTO + Threats + OCB + Mop-Up HCE otherwise).

## Quick Build & Verify
```bash
make -j4
./zeroxr --perft
```

## Run Matches & Under-20-Move Scenarios vs Stockfish
```bash
# Head-to-head match
python3 arena.py --games 4 --movetime 300 --threads 4 --sf-elo 2800 --show-board

# Custom Under-20-Move Tactical & Must-Win Scenarios
python3 scenarios.py --movetime 200 --threads 2
```

## Overnight Cloud GPU Training (Kaggle / Colab)
Open [`cloud/ZeroXR_Kaggle_Trainer.ipynb`](cloud/ZeroXR_Kaggle_Trainer.ipynb) on Kaggle (GPU **T4/P100** + **Internet** enabled) and click **Save & Run All (Commit)** to train on 50M+ positions for 6–7+ hours overnight. Download the resulting `zeroxr.nnue` (~12 MB) into this directory and run `./zeroxr`.
