---
title: ZeroXR Chess Engine API
emoji: ♟️
colorFrom: green
colorTo: gray
sdk: docker
app_port: 7860
pinned: false
---

# ZeroXR 1.0 NNUE Engine Server

Persistent native C++20 UCI chess engine API (`zeroxr` + `zeroxr.nnue`) built for ZeroXR Chess.
- `GET /health`: returns engine status, thread count, and NNUE load state
- `POST /move`: computes best move, evaluation (`scoreCp`, `mate`), PV, depth, nodes, and NPS
