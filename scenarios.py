#!/usr/bin/env python3
"""
TitanChess Under-20-Move Custom Scenario Gauntlet
Tests TitanChess against Stockfish in high-stakes custom matches where TitanChess MUST
deliver checkmate, win (no draws allowed!), or hold a clutch draw within <= 20 moves.
"""

import argparse
import json
import time
from pathlib import Path
from arena import UCIEngine, BoardState, render_board, format_pgn, write_viewer_html


CURATED_SCENARIOS = [
    {
        "name": "Scenario 1 (Must-Mate <20m): Queen + Rook Kingside Storm",
        "fen": "r1b2rk1/pp2bppp/2n1p3/3pP3/3P2N1/2PB4/P1P2PPP/R2QK2R w KQ - 0 13",
        "goal": "win",
        "titan_side": "w",
        "max_moves": 20,
        "sf_elo": 2400,
        "contempt": 120,
    },
    {
        "name": "Scenario 2 (Must-Win <20m, No Draws!): Lucena Bridge vs Full SF19",
        "fen": "1K1k4/1P6/8/8/8/8/r7/2R5 w - - 0 1",
        "goal": "win",
        "titan_side": "w",
        "max_moves": 20,
        "sf_elo": 0,  # Full-Strength Stockfish 19!
        "contempt": 150,
    },
    {
        "name": "Scenario 3 (Must-Mate <20m): K+Q vs K+R Conversion vs Full SF19",
        "fen": "4k3/8/4K3/8/4r3/8/8/6Q1 w - - 0 1",
        "goal": "mate",
        "titan_side": "w",
        "max_moves": 20,
        "sf_elo": 0,  # Full-Strength Stockfish 19!
        "contempt": 150,
    },
    {
        "name": "Scenario 4 (Must-Win <20m, No Draws!): Exchange Up Squeeze",
        "fen": "2r3k1/1p3ppp/p3p3/3pP3/3P4/P2R1N2/1P3PPP/6K1 w - - 0 25",
        "goal": "win",
        "titan_side": "w",
        "max_moves": 20,
        "sf_elo": 2600,
        "contempt": 120,
    },
    {
        "name": "Scenario 5 (Must-Win <20m, No Draws!): Sharp Sicilian Opposite-Castle Attack",
        "fen": "r2q1rk1/1p1nbppp/p2ppn2/8/3NP1b1/2N1B3/PPPQ1PPP/2KR1B1R w - - 0 11",
        "goal": "win",
        "titan_side": "w",
        "max_moves": 20,
        "sf_elo": 2500,
        "contempt": 120,
    },
    {
        "name": "Scenario 6 (Clutch Draw <20m): Philidor Defense vs Full SF19",
        "fen": "8/8/8/4pk2/8/4PK2/1r6/4R3 w - - 0 1",
        "goal": "draw",
        "titan_side": "w",
        "max_moves": 20,
        "sf_elo": 0,  # Full-Strength Stockfish 19!
        "contempt": 0,
    },
]


def eval_to_cp(eval_str):
    if not eval_str or eval_str == "-":
        return 0
    if eval_str.startswith("M"):
        m = int(eval_str[1:])
        return 30000 if m >= 0 else -30000
    try:
        return int(round(float(eval_str) * 100))
    except Exception:
        return 0


def run_scenario(sc, titan_bin, sf_bin, movetime, threads, hash_mb, show_board=False):
    sf_elo = sc.get("sf_elo", 0)
    sf_opts = {"Threads": threads, "Hash": hash_mb}
    sf_name = "Stockfish 19"
    if sf_elo > 0:
        sf_opts["UCI_LimitStrength"] = "true"
        sf_opts["UCI_Elo"] = sf_elo
        sf_name = f"Stockfish({sf_elo})"

    contempt = sc.get("contempt", 100)
    titan_opts = {"Threads": threads, "Hash": hash_mb, "Contempt": contempt}

    titan = UCIEngine(titan_bin, "ZeroXR 1.0", titan_opts)
    sf = UCIEngine(sf_bin, sf_name, sf_opts)
    ref = BoardState(titan_bin)

    fen = sc["fen"]
    titan_white = (sc["titan_side"].lower() == "w")
    max_plies = sc["max_moves"] * 2
    goal = sc["goal"]

    fen_parts = fen.split()
    start_white = (len(fen_parts) < 2 or fen_parts[1] == "w")

    def send_pos(eng, mv_list):
        pos = f"position fen {fen}" + (" moves " + " ".join(mv_list) if mv_list else "")
        eng.send(pos)

    def inspect_fen(mv_list):
        pos = f"position fen {fen}" + (" moves " + " ".join(mv_list) if mv_list else "")
        ref.proc.stdin.write(pos + "\nd\n")
        ref.proc.stdin.flush()
        rows, cur_fen = [], ""
        while True:
            ln = ref.proc.stdout.readline()
            if not ln:
                break
            s = ln.strip()
            if s.startswith("FEN: "):
                cur_fen = s[5:]
            elif s.startswith("Hash: "):
                break
            elif len(s) >= 3 and s[0].isdigit() and s[1:3] == "  ":
                rows.append(s)
        parts = cur_fen.split()
        rep_key = " ".join(parts[:4]) if len(parts) >= 4 else cur_fen
        hm = int(parts[4]) if len(parts) >= 5 else 0
        ref.position_history[rep_key] = ref.position_history.get(rep_key, 0) + 1
        rc = ref.position_history[rep_key]
        board_part = parts[0] if parts else ""
        pieces = [c for c in board_part if c.isalpha() and c.lower() != 'k']
        insuff = (len(pieces) == 0) or (len(pieces) == 1 and pieces[0].lower() in ('n', 'b'))
        return rows, cur_fen, rc, hm, insuff

    def get_san_fen(mv_list, uci):
        pos = f"position fen {fen}" + (" moves " + " ".join(mv_list) if mv_list else "")
        ref.proc.stdin.write(f"{pos}\nsan {uci}\n")
        ref.proc.stdin.flush()
        while True:
            ln = ref.proc.stdout.readline()
            if not ln:
                return uci
            s = ln.strip()
            if s.startswith("SAN: "):
                return s[5:]

    def go_on_fen(eng, mv_list, go_cmd):
        send_pos(eng, mv_list)
        t0 = time.monotonic()
        eng.send(go_cmd)
        lines = eng.read_until("bestmove")
        ms = (time.monotonic() - t0) * 1000.0
        bm, depth, score_str, nps = "0000", "-", "-", "-"
        for ln in lines:
            p = ln.split()
            if p and p[0] == "info":
                for i, tok in enumerate(p):
                    if tok == "depth" and i + 1 < len(p):
                        depth = p[i + 1]
                    elif tok == "nps" and i + 1 < len(p):
                        nps = p[i + 1]
                    elif tok == "score" and i + 2 < len(p):
                        if p[i + 1] == "cp":
                            score_str = f"{int(p[i + 2])/100.0:+.2f}"
                        elif p[i + 1] == "mate":
                            score_str = f"M{p[i + 2]}"
            elif p and p[0] == "bestmove" and len(p) >= 2:
                bm = p[1]
        return bm, depth, score_str, nps, ms

    print(f"\n=== {sc['name']} ===")
    print(f"FEN: {fen}")
    print(f"Goal: {goal.upper()} within {sc['max_moves']} moves | Titan={'White' if titan_white else 'Black'} (Contempt={contempt}) vs {sf_name}")

    moves = []
    move_records = []
    san_moves = []
    rows, cur_fen, rc, hm, insuff = inspect_fen([])
    if show_board:
        print(render_board(rows))

    result = None
    reason = ""
    go_cmd = f"go movetime {movetime}"

    try:
        for ply in range(max_plies):
            stm_white = start_white if (ply % 2 == 0) else (not start_white)
            is_titan_turn = (stm_white == titan_white)
            eng = titan if is_titan_turn else sf

            bm, depth, score_str, nps, ms = go_on_fen(eng, moves, go_cmd)
            if bm in ("0000", "(none)", "none"):
                send_pos(sf, moves)
                sf.send("d")
                d_lines = sf.read_until("Checkers:")
                in_check = len(d_lines[-1].split(":", 1)[1].strip()) > 0
                if in_check:
                    result = "0-1" if stm_white else "1-0"
                    reason = "checkmate"
                else:
                    result = "1/2-1/2"
                    reason = "stalemate"
                break

            san = get_san_fen(moves, bm)
            moves.append(bm)
            san_moves.append(san)
            move_records.append([bm, eng.name, str(depth), score_str, san])
            rows, cur_fen, rc, hm, insuff = inspect_fen(moves)

            mv_num = ply // 2 + 1
            pfx = f"{mv_num}." if stm_white else f"{mv_num}..."
            print(f"  {pfx:<5} {san:<7} [{eng.name:<15} d={depth:<3} eval={score_str:<7} {ms:.0f}ms]")
            if show_board:
                print(render_board(rows))

            if rc >= 3:
                result, reason = "1/2-1/2", "threefold repetition"
                break
            if hm >= 100:
                result, reason = "1/2-1/2", "50-move rule"
                break
            if insuff:
                result, reason = "1/2-1/2", "insufficient material"
                break

        sf_final_cp = 0
        if result is None:
            _, _, sf_s, _, _ = go_on_fen(sf, moves, "go movetime 150")
            sf_stm_white = start_white if (len(moves) % 2 == 0) else (not start_white)
            raw_cp = eval_to_cp(sf_s)
            sf_final_cp = raw_cp if (sf_stm_white == titan_white) else -raw_cp
            result = "*"
            reason = f"{sc['max_moves']}-move limit (SF eval {sf_final_cp/100:+.2f})"

        titan_won = (result == "1-0" and titan_white) or (result == "0-1" and not titan_white)
        titan_lost = (result == "0-1" and titan_white) or (result == "1-0" and not titan_white)
        is_draw = (result == "1/2-1/2")

        passed = False
        if goal == "mate":
            passed = titan_won and reason == "checkmate"
        elif goal == "win":
            # Draws (3-fold/50-move/stalemate/insufficient) FAIL! Must checkmate or hit >= +2.50 at move 20
            passed = titan_won or (not is_draw and not titan_lost and sf_final_cp >= 250)
        elif goal == "draw":
            # Hold an actual draw OR survive 20 moves without being worse than -1.50
            passed = titan_won or is_draw or (not titan_lost and sf_final_cp >= -150)

        verdict = "PASS" if passed else "FAIL"
        print("Final Position:")
        print(render_board(rows))
        print(f"Scenario [{verdict}] | Outcome: {result} ({reason}) | Plies: {len(moves)}")

        return passed, {
            "title": f"[{verdict}] {sc['name']}",
            "fen": fen,
            "result": f"{result} ({reason})",
            "moves": move_records,
            "pgn": format_pgn("TitanChess 2.0" if titan_white else sf_name,
                              sf_name if titan_white else "TitanChess 2.0",
                              result, reason, san_moves, 1),
        }
    finally:
        titan.close()
        sf.close()
        ref.close()


def main():
    parser = argparse.ArgumentParser(description="ZeroXR Under-20-Move Custom Scenario Gauntlet")
    parser.add_argument("--titan", default="./zeroxr")
    parser.add_argument("--stockfish", default="stockfish")
    parser.add_argument("--movetime", type=int, default=200)
    parser.add_argument("--threads", type=int, default=2)
    parser.add_argument("--hash", type=int, default=64)
    parser.add_argument("--show-board", action="store_true")
    parser.add_argument("--fen", default="", help="Run a single custom FEN scenario")
    parser.add_argument("--goal", choices=["mate", "win", "draw"], default="win")
    parser.add_argument("--max-moves", type=int, default=20)
    parser.add_argument("--sf-elo", type=int, default=2500)
    parser.add_argument("--contempt", type=int, default=120)
    parser.add_argument("--side", choices=["w", "b"], default="w")
    args = parser.parse_args()

    suite = CURATED_SCENARIOS
    if args.fen:
        suite = [{
            "name": f"Custom Match ({args.goal.upper()} <= {args.max_moves}m)",
            "fen": args.fen,
            "goal": args.goal,
            "titan_side": args.side,
            "max_moves": args.max_moves,
            "sf_elo": args.sf_elo,
            "contempt": args.contempt,
        }]

    passes = 0
    results = []
    for sc in suite:
        ok, rec = run_scenario(sc, args.titan, args.stockfish, args.movetime, args.threads, args.hash, args.show_board)
        if ok:
            passes += 1
        results.append(rec)

    print("\n=========================================")
    print(f"Scenario Gauntlet: {passes}/{len(suite)} PASSED")
    print("=========================================")

    saved_path = Path("saved_games.json")
    existing = []
    if saved_path.exists():
        try:
            existing = json.loads(saved_path.read_text(encoding="utf-8"))
        except Exception:
            existing = []
    # Keep non-scenario games plus latest scenario runs
    base_games = [g for g in existing if not g.get("title", "").startswith(("[PASS]", "[FAIL]"))]
    combined = base_games + results
    saved_path.write_text(json.dumps(combined), encoding="utf-8")
    write_viewer_html(combined, Path("viewer.html"))
    Path("matches").mkdir(exist_ok=True)
    Path("matches/scenarios_latest.pgn").write_text("\n".join(r["pgn"] for r in results), encoding="utf-8")
    print(f"Updated viewer.html ({len(combined)} games total) and matches/scenarios_latest.pgn")


if __name__ == "__main__":
    main()
