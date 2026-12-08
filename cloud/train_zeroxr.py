#!/usr/bin/env python3
"""
ZeroXR Cloud GPU NNUE Trainer (PyTorch CUDA / Kaggle / Colab)
Architecture: (16 King Buckets x 768) -> 512 x 2 (SCReLU) -> 8 Material Output Buckets
Exports exact `zeroxr.nnue` binary weights compatible with ZeroXR C++ ARM64 NEON engine.
"""

import argparse
import math
import os
import struct
import time
from pathlib import Path

import numpy as np

KING_BUCKETS = [
     0,  1,  2,  3,  3,  2,  1,  0,
     4,  5,  6,  7,  7,  6,  5,  4,
     8,  9, 10, 11, 11, 10,  9,  8,
     8,  9, 10, 11, 11, 10,  9,  8,
    12, 12, 13, 13, 13, 13, 12, 12,
    12, 12, 13, 13, 13, 13, 12, 12,
    14, 14, 15, 15, 15, 15, 14, 14,
    14, 14, 15, 15, 15, 15, 14, 14,
]

PIECE_MAP = {
    'P': (0, 0), 'N': (0, 1), 'B': (0, 2), 'R': (0, 3), 'Q': (0, 4), 'K': (0, 5),
    'p': (1, 0), 'n': (1, 1), 'b': (1, 2), 'r': (1, 3), 'q': (1, 4), 'k': (1, 5),
}
MAT_VAL = (100, 320, 330, 500, 900, 0)

MAGIC = 0x4E52585A  # "ZXRN"
VERSION = 2
NUM_KING_BUCKETS = 16
INPUT_BASE = 768
INPUT_SIZE = NUM_KING_BUCKETS * INPUT_BASE  # 12288
HIDDEN_SIZE = 512
OUTPUT_BUCKETS = 8
QA = 255
QB = 64

# Compact binary record: count(u1), stm(u1), cp(i2), wdl(u1), out_bucket(u1), wf[32](u2), bf[32](u2) = 134 bytes
SAMPLE_DTYPE = np.dtype([
    ('count', '<u1'),
    ('stm', '<u1'),
    ('score_cp', '<i2'),
    ('wdl', '<u1'),
    ('out_bucket', '<u1'),
    ('wf', '<u2', (32,)),
    ('bf', '<u2', (32,)),
], align=False)


def material_diff_white(fen: str) -> int:
    board_str = fen.split()[0]
    diff = 0
    for ch in board_str:
        if ch in PIECE_MAP:
            c, pt = PIECE_MAP[ch]
            diff += MAT_VAL[pt] if c == 0 else -MAT_VAL[pt]
    return diff


def parse_fen_to_sample(fen: str, score_cp: int, wdl: int = 1):
    parts = fen.split()
    if len(parts) < 2:
        return None
    board_str, side_str = parts[0], parts[1]
    stm = 0 if side_str == 'w' else 1

    pieces = []
    wksq = -1
    bksq = -1
    rank = 7
    file = 0
    for ch in board_str:
        if ch == '/':
            rank -= 1
            file = 0
        elif '1' <= ch <= '8':
            file += ord(ch) - 48
        elif ch in PIECE_MAP:
            c, pt = PIECE_MAP[ch]
            sq = rank * 8 + file
            pieces.append((sq, c, pt))
            if pt == 5:
                if c == 0:
                    wksq = sq
                else:
                    bksq = sq
            file += 1
    if wksq < 0 or bksq < 0 or len(pieces) > 32:
        return None
    pieces.sort()

    def feat(persp, ksq, c, pt, sq):
        rel_ksq = ksq if persp == 0 else (ksq ^ 56)
        mirror = 7 if (rel_ksq & 7) >= 4 else 0
        bucket = KING_BUCKETS[rel_ksq]
        rel_color = 0 if c == persp else 1
        rel_piece = rel_color * 6 + pt
        rel_sq = (sq if persp == 0 else (sq ^ 56)) ^ mirror
        return bucket * INPUT_BASE + rel_piece * 64 + rel_sq

    wf = [0] * 32
    bf = [0] * 32
    for idx, (sq, c, pt) in enumerate(pieces):
        wf[idx] = feat(0, wksq, c, pt, sq)
        bf[idx] = feat(1, bksq, c, pt, sq)

    cnt = len(pieces)
    ob = max(0, min(OUTPUT_BUCKETS - 1, (cnt - 2) // 4))
    cp_clamped = max(-3000, min(3000, int(score_cp)))
    return (cnt, stm, cp_clamped, wdl, ob, wf, bf)


def extract_row_cp(row):
    cp = row.get("cp")
    mate = row.get("mate")
    if cp is None and "eval" in row:
        cp = row["eval"]
    if mate is not None:
        m = int(mate)
        return 2500 if m > 0 else -2500
    if cp is not None:
        return int(cp)
    return None


def detect_white_relative(rows_probe):
    """Auto-detect whether dataset `cp` is White-relative or STM-relative using black-to-move material imbalances."""
    white_agree = 0
    stm_agree = 0
    for fen, cp in rows_probe:
        parts = fen.split()
        if len(parts) < 2 or parts[1] != 'b':
            continue
        md = material_diff_white(fen)
        if abs(md) < 250 or abs(cp) < 100:
            continue
        if (md > 0 and cp > 0) or (md < 0 and cp < 0):
            white_agree += 1
        else:
            stm_agree += 1
    total = white_agree + stm_agree
    if total == 0:
        return True  # Lichess standard default
    is_white_rel = white_agree >= stm_agree
    pct = 100.0 * max(white_agree, stm_agree) / total
    print(f"Auto-detected score perspective: {'WHITE-relative' if is_white_rel else 'STM-relative'} ({pct:.1f}% across {total} black-to-move probes)")
    return is_white_rel


def prepare_hf_dataset(out_bin: str, max_positions: int, min_depth: int, dataset_name: str, extra_txt: str = ""):
    from datasets import load_dataset
    print(f"Streaming {dataset_name} (target={max_positions:,} positions, min_depth={min_depth})...")
    ds = load_dataset(dataset_name, split="train", streaming=True)

    probe = []
    cached_rows = []
    it = iter(ds)
    for _ in range(4000):
        try:
            row = next(it)
        except StopIteration:
            break
        fen = row.get("fen") or row.get("FEN")
        cp_raw = extract_row_cp(row)
        if fen and cp_raw is not None:
            cached_rows.append(row)
            probe.append((fen, cp_raw))
            if len(probe) >= 1500:
                break

    white_rel = detect_white_relative(probe)

    buf = []
    written = 0
    t0 = time.time()
    out_path = Path(out_bin)
    if out_path.exists():
        out_path.unlink()

    def row_stream():
        for r in cached_rows:
            yield r
        for r in it:
            yield r

    with open(out_path, "ab") as f:
        for row in row_stream():
            fen = row.get("fen") or row.get("FEN")
            if not fen:
                continue
            depth = row.get("depth")
            if depth is not None and int(depth) < min_depth:
                continue

            cp_val = extract_row_cp(row)
            if cp_val is None:
                continue

            parts = fen.split()
            if white_rel and len(parts) >= 2 and parts[1] == 'b':
                cp_val = -cp_val

            wdl = 2 if cp_val > 150 else (0 if cp_val < -150 else 1)
            rec = parse_fen_to_sample(fen, cp_val, wdl)
            if rec is None:
                continue

            buf.append(rec)
            if len(buf) >= 100_000:
                np.array(buf, dtype=SAMPLE_DTYPE).tofile(f)
                written += len(buf)
                buf.clear()
                dt = time.time() - t0
                print(f"  Packed {written:,}/{max_positions:,} positions ({written/max(dt,0.1):,.0f} pos/s)")
                if written >= max_positions:
                    break

        if buf and written < max_positions:
            remain = max_positions - written
            arr = np.array(buf[:remain], dtype=SAMPLE_DTYPE)
            arr.tofile(f)
            written += len(arr)
            buf.clear()

        # Optional extra local FEN|cp|wdl lines (always STM-relative)
        if extra_txt and Path(extra_txt).exists():
            print(f"Appending extra custom STM-relative lines from {extra_txt}...")
            with open(extra_txt, "r", encoding="utf-8") as ef:
                for line in ef:
                    parts = line.strip().split("|")
                    if len(parts) != 3:
                        continue
                    rec = parse_fen_to_sample(parts[0], int(parts[1]), int(parts[2]))
                    if rec is not None:
                        buf.append(rec)
                        if len(buf) >= 100_000:
                            np.array(buf, dtype=SAMPLE_DTYPE).tofile(f)
                            written += len(buf)
                            buf.clear()
                if buf:
                    np.array(buf, dtype=SAMPLE_DTYPE).tofile(f)
                    written += len(buf)

    print(f"Dataset ready: {written:,} positions -> {out_bin} ({out_path.stat().st_size / (1024**2):.1f} MB)")


def export_zeroxr_nnue(model, out_path: str):
    import torch
    with torch.no_grad():
        w1 = np.round(model.ft.weight.detach().cpu().numpy() * QA).astype("<i2")
        b1 = np.round(model.ft_bias.detach().cpu().numpy() * QA).astype("<i2")
        w2 = np.round(model.l2_weight.detach().cpu().numpy() * QB).astype("<i2")
        b2 = np.round(model.l2_bias.detach().cpu().numpy() * 254.0 * QB).astype("<i4")

    with open(out_path, "wb") as f:
        f.write(struct.pack("<5I", MAGIC, VERSION, NUM_KING_BUCKETS, HIDDEN_SIZE, OUTPUT_BUCKETS))
        f.write(w1.tobytes())
        f.write(b1.tobytes())
        f.write(w2.tobytes())
        f.write(b2.tobytes())
    mb = os.path.getsize(out_path) / (1024 * 1024)
    print(f"Exported {out_path} ({mb:.2f} MB)")


def train(args):
    import torch
    import torch.nn as nn

    device = torch.device("cuda" if torch.cuda.is_available() else "cpu")
    print(f"Training ZeroXR NNUE on {device}" + (f" ({torch.cuda.get_device_name(0)})" if device.type == "cuda" else ""))

    fsize = os.path.getsize(args.data)
    if fsize <= 12 * (1024 ** 3):
        print(f"Loading dataset into RAM ({fsize / (1024**3):.2f} GB)...")
        data = np.fromfile(args.data, dtype=SAMPLE_DTYPE)
    else:
        data = np.memmap(args.data, dtype=SAMPLE_DTYPE, mode="r")
    n_total = len(data)
    val_n = min(100_000, max(500, n_total // 20))
    train_n = n_total - val_n
    print(f"Dataset ready: {n_total:,} samples (train={train_n:,}, val={val_n:,})")

    class ZeroXRNet(nn.Module):
        def __init__(self):
            super().__init__()
            self.ft = nn.EmbeddingBag(INPUT_SIZE, HIDDEN_SIZE, mode="sum")
            nn.init.normal_(self.ft.weight, std=1.0 / math.sqrt(24.0))
            self.ft_bias = nn.Parameter(torch.zeros(HIDDEN_SIZE))
            self.l2_weight = nn.Parameter(torch.randn(OUTPUT_BUCKETS, HIDDEN_SIZE * 2) / math.sqrt(HIDDEN_SIZE * 2))
            self.l2_bias = nn.Parameter(torch.zeros(OUTPUT_BUCKETS))

        def forward(self, stm_idx, stm_off, nstm_idx, nstm_off, out_b):
            h0 = self.ft(stm_idx, stm_off) + self.ft_bias
            h1 = self.ft(nstm_idx, nstm_off) + self.ft_bias
            a0 = torch.clamp(h0, 0.0, 1.0).square()
            a1 = torch.clamp(h1, 0.0, 1.0).square()
            cat = torch.cat([a0, a1], dim=1)
            w2 = self.l2_weight[out_b]
            b2 = self.l2_bias[out_b]
            return torch.sigmoid((cat * w2).sum(dim=1) + b2)

    model = ZeroXRNet().to(device)
    opt = torch.optim.AdamW(model.parameters(), lr=args.lr, weight_decay=1e-4)
    start_epoch = 1
    best_val = 1e9

    if args.resume and Path(args.resume).exists():
        ckpt = torch.load(args.resume, map_location=device)
        model.load_state_dict(ckpt["model"])
        opt.load_state_dict(ckpt["opt"])
        start_epoch = 1 if args.reset_best else (ckpt["epoch"] + 1)
        best_val = 1e9 if args.reset_best else ckpt.get("best_val", 1e9)
        print(f"Resumed from {args.resume} at epoch {start_epoch} (best_val={best_val:.6f})")

    def make_batch(indices):
        batch = data[indices]
        counts = batch["count"].astype(np.int64)
        stm = batch["stm"]
        wf = batch["wf"]
        bf = batch["bf"]

        is_w = (stm == 0)[:, None]
        stm_feat_mat = np.where(is_w, wf, bf)
        nstm_feat_mat = np.where(is_w, bf, wf)

        mask = np.arange(32)[None, :] < counts[:, None]
        stm_idx = stm_feat_mat[mask].astype(np.int64)
        nstm_idx = nstm_feat_mat[mask].astype(np.int64)

        offsets = np.zeros(len(counts), dtype=np.int64)
        if len(counts) > 1:
            offsets[1:] = np.cumsum(counts[:-1])

        cp = torch.from_numpy(batch["score_cp"].astype(np.float32)).to(device)
        wdl = torch.from_numpy(batch["wdl"].astype(np.float32) * 0.5).to(device)
        target = args.wdl_blend * torch.sigmoid(cp / 400.0) + (1.0 - args.wdl_blend) * wdl
        out_b = torch.from_numpy(batch["out_bucket"].astype(np.int64)).to(device)

        return (
            torch.from_numpy(stm_idx).to(device),
            torch.from_numpy(offsets).to(device),
            torch.from_numpy(nstm_idx).to(device),
            torch.from_numpy(offsets).to(device),
            out_b,
            target,
        )

    rng = np.random.default_rng(42)
    val_indices = np.arange(train_n, n_total)
    bs = args.batch_size
    run_start = time.time()

    for ep in range(start_epoch, args.epochs + 1):
        t0 = time.time()
        progress = (ep - 1) / max(1, args.epochs - 1)
        lr = args.min_lr + 0.5 * (args.lr - args.min_lr) * (1.0 + math.cos(math.pi * progress))
        for g in opt.param_groups:
            g["lr"] = lr

        perm = rng.permutation(train_n)
        model.train()
        tr_loss = 0.0
        steps = 0

        for s in range(0, train_n, bs):
            idx = perm[s : s + bs]
            si, so, ni, no, ob, tgt = make_batch(idx)
            opt.zero_grad(set_to_none=True)
            pred = model(si, so, ni, no, ob)
            loss = ((pred - tgt) ** 2).mean()
            loss.backward()
            opt.step()

            with torch.no_grad():
                model.ft.weight.clamp_(-1.98, 1.98)
                model.ft_bias.clamp_(-1.98, 1.98)
                model.l2_weight.clamp_(-7.98, 7.98)
                model.l2_bias.clamp_(-7.98, 7.98)

            tr_loss += float(loss.item())
            steps += 1

        model.eval()
        vl_loss = 0.0
        v_steps = 0
        with torch.no_grad():
            for s in range(0, len(val_indices), bs):
                idx = val_indices[s : s + bs]
                si, so, ni, no, ob, tgt = make_batch(idx)
                pred = model(si, so, ni, no, ob)
                vl_loss += float(((pred - tgt) ** 2).mean().item())
                v_steps += 1

        tr_avg = tr_loss / max(1, steps)
        vl_avg = vl_loss / max(1, v_steps)
        dt = time.time() - t0
        star = ""
        if vl_avg < best_val:
            best_val = vl_avg
            export_zeroxr_nnue(model, args.out)
            star = " *"

        torch.save({
            "epoch": ep,
            "model": model.state_dict(),
            "opt": opt.state_dict(),
            "best_val": best_val,
        }, args.ckpt)
        elapsed_hrs = (time.time() - run_start) / 3600.0
        print(f"Epoch {ep}/{args.epochs} | lr={lr:.6f} | train={tr_avg:.6f} | val={vl_avg:.6f} | {dt:.1f}s | total={elapsed_hrs:.2f}h{star}")
        if args.target_hours > 0 and elapsed_hrs >= args.target_hours:
            print(f"Reached target training time ({elapsed_hrs:.2f}h >= {args.target_hours:.2f}h). Stopping cleanly.")
            break


def main():
    p = argparse.ArgumentParser(description="ZeroXR Cloud NNUE Data Prep & Trainer")
    sub = p.add_subparsers(dest="cmd", required=True)

    p_prep = sub.add_parser("prep", help="Stream HuggingFace dataset into ZeroXR binary format")
    p_prep.add_argument("--dataset", default="mateuszgrzyb/lichess-stockfish-normalized")
    p_prep.add_argument("--max-pos", type=int, default=30_000_000)
    p_prep.add_argument("--min-depth", type=int, default=12)
    p_prep.add_argument("--extra-txt", default="")
    p_prep.add_argument("--out", default="zeroxr_data.bin")

    p_tr = sub.add_parser("train", help="Train ZeroXR NNUE on GPU")
    p_tr.add_argument("--data", default="zeroxr_data.bin")
    p_tr.add_argument("--out", default="zeroxr.nnue")
    p_tr.add_argument("--ckpt", default="zeroxr_ckpt.pt")
    p_tr.add_argument("--resume", default="zeroxr_ckpt.pt")
    p_tr.add_argument("--epochs", type=int, default=120)
    p_tr.add_argument("--target-hours", type=float, default=0.0, help="Stop cleanly after N hours (0 = run full epochs)")
    p_tr.add_argument("--reset-best", action="store_true", help="Reset epoch counter & best_val when fine-tuning on new dataset")
    p_tr.add_argument("--batch-size", type=int, default=16384)
    p_tr.add_argument("--lr", type=float, default=1.5e-3)
    p_tr.add_argument("--min-lr", type=float, default=5e-5)
    p_tr.add_argument("--wdl-blend", type=float, default=0.85)

    args = p.parse_args()
    if args.cmd == "prep":
        prepare_hf_dataset(args.out, args.max_pos, args.min_depth, args.dataset, args.extra_txt)
    elif args.cmd == "train":
        train(args)


if __name__ == "__main__":
    main()
