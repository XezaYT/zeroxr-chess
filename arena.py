#!/usr/bin/env python3
"""
TitanChess vs Stockfish UCI Arena
Runs head-to-head matches over UCI on mobile/Termux with zero external Python dependencies.
Exports PGNs and generates an interactive HTML replay viewer (viewer.html).
"""

import argparse
import datetime
import json
import math
import os
import subprocess
import time
from pathlib import Path


UNICODE_PIECES = {
    'P': '♙', 'N': '♘', 'B': '♗', 'R': '♖', 'Q': '♕', 'K': '♔',
    'p': '♟', 'n': '♞', 'b': '♝', 'r': '♜', 'q': '♛', 'k': '♚',
    '.': '·',
}

OPENINGS = [
    [],  # Startpos
    ["e2e4", "e7e5", "g1f3", "b8c6", "f1b5"],         # Ruy Lopez
    ["e2e4", "c7c5", "g1f3", "d7d6", "d2d4", "c5d4"], # Sicilian
    ["d2d4", "d7d5", "c2c4", "e7e6"],                 # Queen's Gambit Declined
    ["d2d4", "g8f6", "c2c4", "g7g6"],                 # King's Indian
    ["e2e4", "e7e6", "d2d4", "d7d5"],                 # French Defense
    ["e2e4", "c7c6", "d2d4", "d7d5"],                 # Caro-Kann
    ["c2c4", "e7e5"],                                 # English Opening
]


class UCIEngine:
    def __init__(self, cmd, name, options=None):
        self.name = name
        self.proc = subprocess.Popen(
            [cmd],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
            text=True,
            bufsize=1,
        )
        self.send("uci")
        self.read_until("uciok")
        if options:
            for k, v in options.items():
                self.send(f"setoption name {k} value {v}")
        self.send("isready")
        self.read_until("readyok")

    def send(self, line):
        self.proc.stdin.write(line + "\n")
        self.proc.stdin.flush()

    def read_until(self, prefix):
        lines = []
        while True:
            line = self.proc.stdout.readline()
            if not line:
                raise RuntimeError(f"Engine {self.name} terminated unexpectedly")
            line = line.strip()
            lines.append(line)
            if line.startswith(prefix):
                return lines

    def new_game(self):
        self.send("ucinewgame")
        self.send("isready")
        self.read_until("readyok")

    def go(self, moves, go_cmd):
        pos = "position startpos"
        if moves:
            pos += " moves " + " ".join(moves)
        self.send(pos)
        t0 = time.monotonic()
        self.send(go_cmd)
        lines = self.read_until("bestmove")
        elapsed_ms = (time.monotonic() - t0) * 1000.0

        bestmove = "0000"
        depth = "-"
        score_str = "-"
        nps = "-"
        for ln in lines:
            parts = ln.split()
            if parts and parts[0] == "info":
                for i, tok in enumerate(parts):
                    if tok == "depth" and i + 1 < len(parts):
                        depth = parts[i + 1]
                    elif tok == "nps" and i + 1 < len(parts):
                        nps = parts[i + 1]
                    elif tok == "score" and i + 2 < len(parts):
                        kind, val = parts[i + 1], parts[i + 2]
                        if kind == "cp":
                            score_str = f"{int(val)/100.0:+.2f}"
                        elif kind == "mate":
                            score_str = f"M{val}"
            elif parts and parts[0] == "bestmove" and len(parts) >= 2:
                bestmove = parts[1]

        return bestmove, depth, score_str, nps, elapsed_ms

    def close(self):
        try:
            self.send("quit")
            self.proc.wait(timeout=2)
        except Exception:
            self.proc.kill()


class BoardState:
    """Lightweight board tracker using FEN + hash history for adjudication, SAN, and display."""
    def __init__(self, referee_bin):
        self.proc = subprocess.Popen(
            [referee_bin],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
            text=True,
            bufsize=1,
        )
        self.proc.stdin.write("uci\n")
        self.proc.stdin.flush()
        while True:
            if self.proc.stdout.readline().startswith("uciok"):
                break
        self.position_history = {}
        self.halfmove = 0

    def get_san(self, moves_before, uci_move):
        pos = "position startpos" + (" moves " + " ".join(moves_before) if moves_before else "")
        self.proc.stdin.write(f"{pos}\nsan {uci_move}\n")
        self.proc.stdin.flush()
        while True:
            line = self.proc.stdout.readline()
            if not line:
                return uci_move
            s = line.strip()
            if s.startswith("SAN: "):
                return s[5:]

    def apply_and_inspect(self, moves):
        pos = "position startpos" + (" moves " + " ".join(moves) if moves else "")
        self.proc.stdin.write(pos + "\nd\n")
        self.proc.stdin.flush()
        rows = []
        fen = ""
        while True:
            line = self.proc.stdout.readline()
            if not line:
                break
            s = line.strip()
            if s.startswith("FEN: "):
                fen = s[5:]
            elif s.startswith("Hash: "):
                break
            elif len(s) >= 3 and s[0].isdigit() and s[1:3] == "  ":
                rows.append(s)

        parts = fen.split()
        rep_key = " ".join(parts[:4]) if len(parts) >= 4 else fen
        self.halfmove = int(parts[4]) if len(parts) >= 5 else 0
        self.position_history[rep_key] = self.position_history.get(rep_key, 0) + 1
        rep_count = self.position_history[rep_key]

        board_part = parts[0] if parts else ""
        pieces = [c for c in board_part if c.isalpha() and c.lower() != 'k']
        insuff = (len(pieces) == 0) or (len(pieces) == 1 and pieces[0].lower() in ('n', 'b'))

        return rows, fen, rep_count, self.halfmove, insuff

    def reset(self):
        self.position_history.clear()
        self.halfmove = 0

    def close(self):
        try:
            self.proc.stdin.write("quit\n")
            self.proc.stdin.flush()
            self.proc.wait(timeout=2)
        except Exception:
            self.proc.kill()


def render_board(rows):
    out = []
    for r in rows:
        rank = r[0]
        squares = r[3:].split()
        pretty = " ".join(UNICODE_PIECES.get(sq, sq) for sq in squares)
        out.append(f"  {rank}  {pretty}")
    out.append("     a b c d e f g h")
    return "\n".join(out)


def format_pgn(white_name, black_name, result, reason, san_moves, game_idx):
    today = datetime.datetime.now().strftime("%Y.%m.%d")
    headers = [
        f'[Event "TitanChess vs Stockfish Arena"]',
        f'[Site "Android / Termux"]',
        f'[Date "{today}"]',
        f'[Round "{game_idx}"]',
        f'[White "{white_name}"]',
        f'[Black "{black_name}"]',
        f'[Result "{result}"]',
        f'[Termination "{reason}"]',
    ]
    body_tokens = []
    for i, san in enumerate(san_moves):
        if i % 2 == 0:
            body_tokens.append(f"{i // 2 + 1}.")
        body_tokens.append(san)
    body_tokens.append(result)
    lines = []
    cur = ""
    for tok in body_tokens:
        if len(cur) + len(tok) + 1 > 80:
            lines.append(cur)
            cur = tok
        else:
            cur = (cur + " " + tok) if cur else tok
    if cur:
        lines.append(cur)
    return "\n".join(headers) + "\n\n" + "\n".join(lines) + "\n"


def write_viewer_html(games_list, out_path):
    games_json = json.dumps(games_list)
    html = f"""<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>TitanChess Replay Viewer</title>
<style>
  :root {{ --bg:#0f1218; --panel:#171c26; --text:#e8edf5; --muted:#8f9ab0; --light:#eed7b2; --dark:#b58863; --hl:rgba(245, 200, 66, 0.55); --accent:#4da3ff; }}
  * {{ box-sizing:border-box; }}
  body {{ margin:0; font-family:system-ui,-apple-system,sans-serif; background:var(--bg); color:var(--text); padding:12px; display:flex; flex-direction:column; align-items:center; }}
  .wrap {{ width:100%; max-width:760px; display:flex; flex-direction:column; gap:10px; }}
  .bar {{ display:flex; gap:8px; flex-wrap:wrap; align-items:center; background:var(--panel); padding:10px; border-radius:10px; }}
  select, button {{ background:#242b3a; color:var(--text); border:1px solid #333c50; border-radius:8px; padding:8px 10px; font-size:14px; cursor:pointer; }}
  select {{ flex:1; min-width:200px; }}
  button:hover {{ border-color:var(--accent); }}
  .arena {{ display:flex; gap:12px; flex-wrap:wrap; justify-content:center; align-items:flex-start; }}
  .board-row {{ display:flex; gap:8px; align-items:stretch; }}
  .eval-wrap {{ width:22px; background:#222; border-radius:6px; overflow:hidden; display:flex; flex-direction:column; border:1px solid #333; position:relative; }}
  .eval-black {{ background:#1f232c; transition:height .25s ease; }}
  .eval-white {{ background:#f2f4f8; flex:1; }}
  .eval-label {{ font-size:10px; font-weight:700; text-align:center; margin-top:4px; color:var(--muted); }}
  .board {{ display:grid; grid-template-columns:repeat(8, minmax(38px, 46px)); grid-template-rows:repeat(8, minmax(38px, 46px)); border-radius:6px; overflow:hidden; box-shadow:0 8px 24px rgba(0,0,0,.45); user-select:none; }}
  .sq {{ display:flex; align-items:center; justify-content:center; font-size:30px; line-height:1; position:relative; }}
  .sq.l {{ background:var(--light); color:#111; }}
  .sq.d {{ background:var(--dark); color:#111; }}
  .sq.hl::after {{ content:""; position:absolute; inset:0; background:var(--hl); pointer-events:none; }}
  .wp {{ color:#fff; text-shadow:0 1px 2px #000, 0 0 2px #000; }}
  .bp {{ color:#151820; text-shadow:0 0 1px rgba(255,255,255,.35); }}
  .side {{ flex:1; min-width:240px; background:var(--panel); border-radius:10px; padding:10px; display:flex; flex-direction:column; gap:8px; }}
  .controls {{ display:grid; grid-template-columns:repeat(5, 1fr); gap:6px; }}
  .info {{ font-size:13px; color:var(--muted); display:flex; justify-content:space-between; }}
  .moves {{ max-height:250px; overflow-y:auto; display:grid; grid-template-columns:34px 1fr 1fr; gap:3px 6px; font-size:13px; padding:4px; background:#11151d; border-radius:8px; }}
  .mnum {{ color:var(--muted); text-align:right; padding:4px 2px; }}
  .mv {{ padding:4px 6px; border-radius:5px; cursor:pointer; }}
  .mv:hover {{ background:#222a3a; }}
  .mv.active {{ background:var(--accent); color:#09101c; font-weight:700; }}
</style>
</head>
<body>
<div class="wrap">
  <div class="bar">
    <select id="gameSel"></select>
    <button id="flipBtn">Flip</button>
  </div>
  <div class="arena">
    <div style="display:flex;flex-direction:column;align-items:center;">
      <div class="board-row">
        <div class="eval-wrap" title="White advantage"><div id="evalBlack" class="eval-black" style="height:50%"></div><div class="eval-white"></div></div>
        <div id="board" class="board"></div>
      </div>
      <div id="evalText" class="eval-label">Eval: 0.00</div>
    </div>
    <div class="side">
      <div class="info"><span id="plyInfo">Move 0/0</span><span id="resInfo"></span></div>
      <div class="controls">
        <button id="firstBtn">|&lt;</button>
        <button id="prevBtn">&lt;</button>
        <button id="playBtn">Play</button>
        <button id="nextBtn">&gt;</button>
        <button id="lastBtn">&gt;|</button>
      </div>
      <div id="moves" class="moves"></div>
    </div>
  </div>
</div>
<script>
const GAMES = {games_json};
const GLYPHS = {{P:'♙',N:'♘',B:'♗',R:'♖',Q:'♕',K:'♔',p:'♟',n:'♞',b:'♝',r:'♜',q:'♛',k:'♚'}};
let gIdx = 0, ply = 0, flipped = false, timer = null;

function initBoard(fen) {{
  const b = Array.from({{length: 8}}, () => Array(8).fill(null));
  const placement = (fen || 'rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR').split(' ')[0];
  const rows = placement.split('/');
  for (let r = 0; r < 8 && r < rows.length; r++) {{
    let f = 0;
    for (const ch of rows[r]) {{
      if (ch >= '1' && ch <= '8') f += parseInt(ch, 10);
      else if (f < 8) {{ b[r][f++] = ch; }}
    }}
  }}
  return b;
}}

function startWhite(fen) {{
  if (!fen) return true;
  const parts = fen.split(' ');
  return (parts[1] || 'w') === 'w';
}}

function applyUci(b, uci, whiteTurn) {{
  const ff = uci.charCodeAt(0) - 97, fr = 8 - parseInt(uci[1], 10);
  const tf = uci.charCodeAt(2) - 97, tr = 8 - parseInt(uci[3], 10);
  const piece = b[fr][ff];
  if (!piece) return [fr, ff, tr, tf];
  if ((piece === 'P' || piece === 'p') && ff !== tf && !b[tr][tf]) {{
    b[fr][tf] = null; // En passant
  }}
  if ((piece === 'K' || piece === 'k') && Math.abs(tf - ff) === 2) {{
    if (tf === 6) {{ b[fr][5] = b[fr][7]; b[fr][7] = null; }}
    else if (tf === 2) {{ b[fr][3] = b[fr][0]; b[fr][0] = null; }}
  }}
  b[fr][ff] = null;
  const promo = uci[4];
  b[tr][tf] = promo ? (whiteTurn ? promo.toUpperCase() : promo.toLowerCase()) : piece;
  return [fr, ff, tr, tf];
}}

function evalToWhitePct(ev, whiteMove) {{
  if (!ev || ev === '-') return 50;
  let cp = 0;
  if (ev.startsWith('M')) {{
    const m = parseInt(ev.slice(1), 10);
    cp = (m >= 0 ? 1 : -1) * 1500;
  }} else {{
    cp = parseFloat(ev) * 100;
  }}
  const wcp = whiteMove ? cp : -cp;
  const pct = 50 + 50 * (2 / (1 + Math.exp(-0.004 * wcp)) - 1);
  return Math.max(4, Math.min(96, pct));
}}

function render() {{
  const g = GAMES[gIdx];
  const b = initBoard(g.fen);
  const sw = startWhite(g.fen);
  let last = null;
  for (let i = 0; i < ply; i++) {{
    const whiteTurn = (i % 2 === 0) ? sw : !sw;
    last = applyUci(b, g.moves[i][0], whiteTurn);
  }}
  const boardEl = document.getElementById('board');
  boardEl.innerHTML = '';
  for (let r = 0; r < 8; r++) {{
    for (let f = 0; f < 8; f++) {{
      const rr = flipped ? 7 - r : r;
      const ff = flipped ? 7 - f : f;
      const sq = document.createElement('div');
      const light = (rr + ff) % 2 === 0;
      const isHl = last && ((last[0] === rr && last[1] === ff) || (last[2] === rr && last[3] === ff));
      sq.className = 'sq ' + (light ? 'l' : 'd') + (isHl ? ' hl' : '');
      const p = b[rr][ff];
      if (p) {{
        const sp = document.createElement('span');
        sp.className = (p === p.toUpperCase()) ? 'wp' : 'bp';
        sp.textContent = GLYPHS[p];
        sq.appendChild(sp);
      }}
      boardEl.appendChild(sq);
    }}
  }}
  document.getElementById('plyInfo').textContent = `Ply ${{ply}} / ${{g.moves.length}}`;
  document.getElementById('resInfo').textContent = g.result;
  if (ply > 0) {{
    const mv = g.moves[ply - 1];
    const whiteMove = ((ply - 1) % 2 === 0) ? sw : !sw;
    const wpct = evalToWhitePct(mv[3], whiteMove);
    document.getElementById('evalBlack').style.height = `${{(100 - wpct).toFixed(1)}}%`;
    document.getElementById('evalText').textContent = `${{mv[1]}} (d=${{mv[2]}}) ${{mv[3]}}`;
  }} else {{
    document.getElementById('evalBlack').style.height = '50%';
    document.getElementById('evalText').textContent = 'Start Position';
  }}
  document.querySelectorAll('.mv').forEach(el => {{
    el.classList.toggle('active', parseInt(el.dataset.ply, 10) === ply);
  }});
  const act = document.querySelector('.mv.active');
  if (act) act.scrollIntoView({{ block: 'nearest' }});
}}

function renderMoveList() {{
  const g = GAMES[gIdx];
  const mEl = document.getElementById('moves');
  mEl.innerHTML = '';
  for (let i = 0; i < g.moves.length; i += 2) {{
    const num = document.createElement('div');
    num.className = 'mnum';
    num.textContent = `${{i / 2 + 1}}.`;
    mEl.appendChild(num);
    for (let k = 0; k < 2; k++) {{
      const cell = document.createElement('div');
      if (i + k < g.moves.length) {{
        cell.className = 'mv';
        cell.dataset.ply = i + k + 1;
        cell.textContent = g.moves[i + k][4] || g.moves[i + k][0];
        cell.onclick = () => {{ stopPlay(); ply = i + k + 1; render(); }};
      }}
      mEl.appendChild(cell);
    }}
  }}
}}

function stopPlay() {{
  if (timer) {{ clearInterval(timer); timer = null; }}
  document.getElementById('playBtn').textContent = 'Play';
}}

const sel = document.getElementById('gameSel');
GAMES.forEach((g, idx) => {{
  const opt = document.createElement('option');
  opt.value = idx;
  opt.textContent = `${{idx + 1}}. ${{g.title}} [${{g.result}}]`;
  sel.appendChild(opt);
}});
sel.onchange = () => {{ stopPlay(); gIdx = parseInt(sel.value, 10); ply = 0; renderMoveList(); render(); }};
document.getElementById('flipBtn').onclick = () => {{ flipped = !flipped; render(); }};
document.getElementById('firstBtn').onclick = () => {{ stopPlay(); ply = 0; render(); }};
document.getElementById('prevBtn').onclick = () => {{ stopPlay(); if (ply > 0) ply--; render(); }};
document.getElementById('nextBtn').onclick = () => {{ stopPlay(); if (ply < GAMES[gIdx].moves.length) ply++; render(); }};
document.getElementById('lastBtn').onclick = () => {{ stopPlay(); ply = GAMES[gIdx].moves.length; render(); }};
document.getElementById('playBtn').onclick = () => {{
  if (timer) {{ stopPlay(); return; }}
  document.getElementById('playBtn').textContent = 'Pause';
  timer = setInterval(() => {{
    if (ply < GAMES[gIdx].moves.length) {{ ply++; render(); }}
    else stopPlay();
  }}, 500);
}};
document.addEventListener('keydown', e => {{
  if (e.key === 'ArrowLeft') {{ stopPlay(); if (ply > 0) ply--; render(); }}
  if (e.key === 'ArrowRight') {{ stopPlay(); if (ply < GAMES[gIdx].moves.length) ply++; render(); }}
}});

renderMoveList();
render();
</script>
</body>
</html>
"""
    Path(out_path).write_text(html, encoding="utf-8")


def play_game(game_idx, white_eng, black_eng, referee, go_cmd_w, go_cmd_b, opening, board_every=0):
    white_eng.new_game()
    black_eng.new_game()
    referee.reset()

    moves = []
    san_moves = []
    move_records = []

    rows, fen, rep_count, halfmove, insuff = referee.apply_and_inspect([])
    for om in opening:
        san = referee.get_san(moves, om)
        moves.append(om)
        san_moves.append(san)
        move_records.append([om, "Opening", "-", "0.00", san])
        rows, fen, rep_count, halfmove, insuff = referee.apply_and_inspect(moves)

    print(f"\n=== Game {game_idx}: {white_eng.name} (White) vs {black_eng.name} (Black) ===")
    if opening:
        print(f"Opening: {' '.join(san_moves)}")

    result = None
    reason = ""

    for ply in range(len(moves), 400):
        stm_white = (ply % 2 == 0)
        eng = white_eng if stm_white else black_eng
        go_cmd = go_cmd_w if stm_white else go_cmd_b

        bestmove, depth, score_str, nps, elapsed_ms = eng.go(moves, go_cmd)
        if bestmove in ("0000", "(none)", "none"):
            result = "0-1" if stm_white else "1-0"
            reason = "no legal moves (mate/stalemate)"
            break

        san = referee.get_san(moves, bestmove)
        moves.append(bestmove)
        san_moves.append(san)
        move_records.append([bestmove, eng.name, str(depth), score_str, san])
        rows, fen, rep_count, halfmove, insuff = referee.apply_and_inspect(moves)

        move_num = ply // 2 + 1
        prefix = f"{move_num}." if stm_white else f"{move_num}..."
        print(f"  {prefix:<5} {san:<7} [{eng.name:<15} d={depth:<3} eval={score_str:<7} nps={nps:<8} {elapsed_ms:.0f}ms]")

        if board_every > 0 and ((ply + 1) % board_every == 0):
            print(render_board(rows))

        if rep_count >= 3:
            result = "1/2-1/2"
            reason = "threefold repetition"
            break
        if halfmove >= 100:
            result = "1/2-1/2"
            reason = "50-move rule"
            break
        if insuff:
            result = "1/2-1/2"
            reason = "insufficient material"
            break

    if result is None:
        result = "1/2-1/2"
        reason = "max plies reached"

    if reason == "no legal moves (mate/stalemate)":
        sf = white_eng if "Stockfish" in white_eng.name else (black_eng if "Stockfish" in black_eng.name else None)
        if sf is not None:
            sf.send(("position startpos moves " + " ".join(moves)) if moves else "position startpos")
            sf.send("d")
            d_lines = sf.read_until("Checkers:")
            checkers_line = d_lines[-1]
            in_check = len(checkers_line.split(":", 1)[1].strip()) > 0
        else:
            out = subprocess.check_output(
                ["stockfish"],
                input=f"position fen {fen}\nd\nquit\n",
                text=True,
                stderr=subprocess.DEVNULL,
            )
            in_check = any(ln.startswith("Checkers:") and len(ln.split(":", 1)[1].strip()) > 0 for ln in out.splitlines())
        if in_check:
            stm_white = (len(moves) % 2 == 0)
            result = "0-1" if stm_white else "1-0"
            reason = "checkmate"
        else:
            result = "1/2-1/2"
            reason = "stalemate"

    print("\nFinal Position:")
    print(render_board(rows))
    print(f"Result: {result} ({reason}) after {len(moves)} plies | FEN: {fen}")
    return {
        "title": f"{white_eng.name} (White) vs {black_eng.name} (Black)",
        "white": white_eng.name,
        "black": black_eng.name,
        "result": f"{result} ({reason})",
        "raw_result": result,
        "reason": reason,
        "moves": move_records,
        "pgn": format_pgn(white_eng.name, black_eng.name, result, reason, san_moves, game_idx),
    }


def main():
    parser = argparse.ArgumentParser(description="ZeroXR vs Stockfish UCI Arena")
    parser.add_argument("--titan", default="./zeroxr", help="Path to ZeroXR binary")
    parser.add_argument("--titan-name", default="ZeroXR 1.0", help="Display name for ZeroXR")
    parser.add_argument("--stockfish", default="stockfish", help="Path to opponent binary (Stockfish or another UCI engine)")
    parser.add_argument("--opp-name", default="", help="Display name for opponent")
    parser.add_argument("--games", type=int, default=2, help="Number of games to play")
    parser.add_argument("--movetime", type=int, default=200, help="Time per move in ms")
    parser.add_argument("--threads", type=int, default=2, help="Threads per engine")
    parser.add_argument("--hash", type=int, default=64, help="Hash MB per engine")
    parser.add_argument("--contempt", type=int, default=25, help="TitanChess anti-draw contempt (cp)")
    parser.add_argument("--opp-eval", default="", help="Optional EvalFile setoption for opponent")
    parser.add_argument("--sf-elo", type=int, default=0, help="Limit Stockfish Elo (0 = full strength)")
    parser.add_argument("--show-board", action="store_true", help="Print board after every move")
    parser.add_argument("--board-every", type=int, default=0, help="Print board every N plies")
    args = parser.parse_args()

    board_every = 1 if args.show_board else args.board_every

    sf_opts = {"Threads": args.threads, "Hash": args.hash}
    sf_name = args.opp_name or "Stockfish 19"
    if args.sf_elo > 0 and "Stockfish" in sf_name:
        sf_opts["UCI_LimitStrength"] = "true"
        sf_opts["UCI_Elo"] = args.sf_elo
        sf_name = f"Stockfish({args.sf_elo})"
    if args.opp_eval:
        sf_opts["EvalFile"] = args.opp_eval

    titan_opts = {"Threads": args.threads, "Hash": args.hash, "Contempt": args.contempt}
    titan = UCIEngine(args.titan, args.titan_name, titan_opts)
    sf = UCIEngine(args.stockfish, sf_name, sf_opts)
    referee = BoardState(args.titan)

    go_cmd = f"go movetime {args.movetime}"
    titan_wins = 0
    draws = 0
    sf_wins = 0
    recorded_games = []

    try:
        for g in range(1, args.games + 1):
            opening = OPENINGS[((g - 1) // 2) % len(OPENINGS)]
            titan_is_white = (g % 2 == 1)
            w_eng = titan if titan_is_white else sf
            b_eng = sf if titan_is_white else titan

            game_data = play_game(
                g, w_eng, b_eng, referee, go_cmd, go_cmd, opening, board_every=board_every
            )
            recorded_games.append(game_data)

            res = game_data["raw_result"]
            if res == "1/2-1/2":
                draws += 1
            elif (res == "1-0" and titan_is_white) or (res == "0-1" and not titan_is_white):
                titan_wins += 1
            else:
                sf_wins += 1

        matches_dir = Path("matches")
        matches_dir.mkdir(exist_ok=True)
        stamp = datetime.datetime.now().strftime("%Y%m%d_%H%M%S")
        pgn_path = matches_dir / f"match_{stamp}.pgn"
        pgn_path.write_text("\n".join(gd["pgn"] for gd in recorded_games), encoding="utf-8")

        # Update cumulative saved_games.json and viewer.html
        saved_path = Path("saved_games.json")
        existing = []
        if saved_path.exists():
            try:
                existing = json.loads(saved_path.read_text(encoding="utf-8"))
            except Exception:
                existing = []
        combined = existing + recorded_games
        saved_path.write_text(json.dumps(combined), encoding="utf-8")
        write_viewer_html(combined, Path("viewer.html"))

        total = titan_wins + draws + sf_wins
        score = titan_wins + 0.5 * draws
        pct = (score / total * 100.0) if total else 0.0
        print("\n=========================================")
        print(f"Match Summary: TitanChess vs {sf_name}")
        print(f"Games: {total} | TitanChess +{titan_wins} ={draws} -{sf_wins} | Score: {score:.1f}/{total} ({pct:.1f}%)")
        if 0 < score < total:
            elo_diff = -400.0 * math.log10(total / score - 1.0)
            print(f"Estimated Elo difference: {elo_diff:+.0f}")
        print(f"Saved PGN: {pgn_path}")
        print(f"Updated HTML viewer: viewer.html ({len(combined)} games total)")
        print("=========================================")
    finally:
        titan.close()
        sf.close()
        referee.close()


if __name__ == "__main__":
    main()
