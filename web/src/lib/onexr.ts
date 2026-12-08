import { Chess } from "chess.js";
import type { PieceCode } from "@/components/ChessPiece";

export type BoardGrid = Record<string, PieceCode>;

export interface OuterPiece {
  id: string;
  piece: PieceCode;
  edge: "top" | "bottom" | "left" | "right";
  slot: number; // 0..7 aligned along edge outside chess box
  tag: string; // e.g. "DIM-X9", "VOID", "RIFT-∞", "KING-9"
}

export interface FxArrow {
  from: string;
  to: string;
  color: string;
}

export interface OneXRStageMeta {
  stage: number;
  name: string;
  subtitle: string;
}

export const ONEXR_STAGES: OneXRStageMeta[] = [
  { stage: 1, name: "Human Mimic", subtitle: "Plays normal human-style chess" },
  { stage: 2, name: "Chaos Drift", subtitle: "Plays unexpected random moves" },
  { stage: 3, name: "Brainfog", subtitle: "Dumb moves in opening/middlegame (sharp in endgame)" },
  { stage: 4, name: "Transcend", subtitle: "Banishes pieces into random dimensions" },
  { stage: 5, name: "Unrestricted", subtitle: "Moves pieces ignoring chess rules + dimension shift" },
  { stage: 6, name: "Piece Recovery", subtitle: "Recovers lost pieces back from dimensions/void" },
  { stage: 7, name: "Genesis Summon", subtitle: "Summons brand-new pieces out of thin air" },
  { stage: 8, name: "Omnipotence King", subtitle: "King gains omnidirectional flight (rare low-piece trigger)" },
  { stage: 9, name: "King Eater", subtitle: "Very rare early-game override: eats your King outright" },
  { stage: 10, name: "Absolute Reality Break", subtitle: "Cheats everything, summons >8 Kings, moves your pieces & exits the board box" },
];

export type FxKind = "summon" | "void" | "betray" | "omnipotent" | "eat";

export interface OneXRTurnResult {
  nextGrid: BoardGrid;
  outerPieces: OuterPiece[];
  stageUsed: number;
  stageMeta: OneXRStageMeta;
  headline: string;
  banter: string;
  moveNotation: string;
  lastMove: { from: string; to: string } | null;
  fxCells: Record<string, FxKind>;
  fxArrows: FxArrow[];
  kingEaten: boolean;
  whiteEvalCp: number;
}

const FILES = ["a", "b", "c", "d", "e", "f", "g", "h"];
const RANKS = ["8", "7", "6", "5", "4", "3", "2", "1"];
const PIECE_VAL: Record<string, number> = { p: 100, n: 320, b: 330, r: 500, q: 900, k: 20000 };
const DIM_NAMES = ["DIM-X9", "NULL-Ø", "VOID-7", "RIFT-∞", "HYPER-4", "Z-PLANE"];
const EDGES: OuterPiece["edge"][] = ["top", "right", "left", "bottom"];

export function fenToGrid(fen: string): BoardGrid {
  const grid: BoardGrid = {};
  const placement = fen.split(" ")[0];
  const rows = placement.split("/");
  for (let r = 0; r < 8; r++) {
    let col = 0;
    for (const ch of rows[r] || "") {
      if (ch >= "1" && ch <= "8") {
        col += Number(ch);
      } else {
        const isW = ch >= "A" && ch <= "Z";
        const sq = `${FILES[col]}${8 - r}`;
        grid[sq] = `${isW ? "w" : "b"}${ch.toLowerCase()}` as PieceCode;
        col++;
      }
    }
  }
  return grid;
}

export function gridToPlacement(grid: BoardGrid): string {
  const rows: string[] = [];
  for (let r = 0; r < 8; r++) {
    let empty = 0;
    let rowStr = "";
    for (let c = 0; c < 8; c++) {
      const sq = `${FILES[c]}${8 - r}`;
      const p = grid[sq];
      if (!p) {
        empty++;
      } else {
        if (empty > 0) {
          rowStr += String(empty);
          empty = 0;
        }
        rowStr += p[0] === "w" ? p[1].toUpperCase() : p[1].toLowerCase();
      }
    }
    if (empty > 0) rowStr += String(empty);
    rows.push(rowStr);
  }
  return rows.join("/");
}

export function tryGridToStandardFen(grid: BoardGrid, turn: "w" | "b"): string | null {
  let wk = 0;
  let bk = 0;
  for (const [sq, p] of Object.entries(grid)) {
    if (p === "wk") wk++;
    if (p === "bk") bk++;
    if (p[1] === "p" && (sq[1] === "1" || sq[1] === "8")) return null;
  }
  if (wk !== 1 || bk !== 1) return null;
  const fen = `${gridToPlacement(grid)} ${turn} - - 0 1`;
  try {
    new Chess(fen);
    return fen;
  } catch {
    return null;
  }
}

export interface SimpleMove {
  from: string;
  to: string;
  promo?: "q" | "r" | "b" | "n";
  captured?: PieceCode;
}

function sqCoords(sq: string): [number, number] {
  return [FILES.indexOf(sq[0]), RANKS.indexOf(sq[1])];
}

function coordsSq(f: number, rIdx: number): string | null {
  if (f < 0 || f > 7 || rIdx < 0 || rIdx > 7) return null;
  return `${FILES[f]}${RANKS[rIdx]}`;
}

export function generateRuleMoves(grid: BoardGrid, color: "w" | "b"): SimpleMove[] {
  const moves: SimpleMove[] = [];
  const enemy = color === "w" ? "b" : "w";

  for (const [sq, p] of Object.entries(grid)) {
    if (p[0] !== color) continue;
    const type = p[1];
    const [f, rIdx] = sqCoords(sq);

    if (type === "p") {
      const dir = color === "w" ? -1 : 1; // rIdx=0 is rank 8
      const startRow = color === "w" ? 6 : 1;
      const promoRow = color === "w" ? 0 : 7;

      const one = coordsSq(f, rIdx + dir);
      if (one && !grid[one]) {
        if (rIdx + dir === promoRow) {
          for (const pr of ["q", "r", "b", "n"] as const) moves.push({ from: sq, to: one, promo: pr });
        } else {
          moves.push({ from: sq, to: one });
          const two = coordsSq(f, rIdx + dir * 2);
          if (rIdx === startRow && two && !grid[two]) {
            moves.push({ from: sq, to: two });
          }
        }
      }
      for (const df of [-1, 1]) {
        const cap = coordsSq(f + df, rIdx + dir);
        if (cap && grid[cap] && grid[cap][0] === enemy) {
          if (rIdx + dir === promoRow) {
            for (const pr of ["q", "r", "b", "n"] as const) {
              moves.push({ from: sq, to: cap, promo: pr, captured: grid[cap] });
            }
          } else {
            moves.push({ from: sq, to: cap, captured: grid[cap] });
          }
        }
      }
    } else if (type === "n") {
      const jumps = [
        [1, 2],
        [2, 1],
        [2, -1],
        [1, -2],
        [-1, -2],
        [-2, -1],
        [-2, 1],
        [-1, 2],
      ];
      for (const [df, dr] of jumps) {
        const to = coordsSq(f + df, rIdx + dr);
        if (!to) continue;
        if (!grid[to] || grid[to][0] === enemy) {
          moves.push({ from: sq, to, captured: grid[to] });
        }
      }
    } else if (type === "k") {
      for (let df = -1; df <= 1; df++) {
        for (let dr = -1; dr <= 1; dr++) {
          if (df === 0 && dr === 0) continue;
          const to = coordsSq(f + df, rIdx + dr);
          if (!to) continue;
          if (!grid[to] || grid[to][0] === enemy) {
            moves.push({ from: sq, to, captured: grid[to] });
          }
        }
      }
      // Basic castling support if king is on e1/e8 and rook on h/a
      if (color === "w" && sq === "e1") {
        if (!grid["f1"] && !grid["g1"] && grid["h1"] === "wr") moves.push({ from: "e1", to: "g1" });
        if (!grid["d1"] && !grid["c1"] && !grid["b1"] && grid["a1"] === "wr") moves.push({ from: "e1", to: "c1" });
      }
      if (color === "b" && sq === "e8") {
        if (!grid["f8"] && !grid["g8"] && grid["h8"] === "br") moves.push({ from: "e8", to: "g8" });
        if (!grid["d8"] && !grid["c8"] && !grid["b8"] && grid["a8"] === "br") moves.push({ from: "e8", to: "c8" });
      }
    } else {
      const dirs: number[][] = [];
      if (type === "b" || type === "q") dirs.push([1, 1], [1, -1], [-1, 1], [-1, -1]);
      if (type === "r" || type === "q") dirs.push([1, 0], [-1, 0], [0, 1], [0, -1]);
      for (const [df, dr] of dirs) {
        let nf = f + df;
        let nr = rIdx + dr;
        while (nf >= 0 && nf < 8 && nr >= 0 && nr < 8) {
          const to = coordsSq(nf, nr)!;
          if (!grid[to]) {
            moves.push({ from: sq, to });
          } else {
            if (grid[to][0] === enemy) {
              moves.push({ from: sq, to, captured: grid[to] });
            }
            break;
          }
          nf += df;
          nr += dr;
        }
      }
    }
  }
  return moves;
}

export function applySimpleMoveToGrid(grid: BoardGrid, m: SimpleMove): BoardGrid {
  const next = { ...grid };
  const moving = next[m.from];
  if (!moving) return next;
  delete next[m.from];
  // Handle castling rook slide
  if (moving[1] === "k" && m.from === "e1" && m.to === "g1" && next["h1"] === "wr") {
    delete next["h1"];
    next["f1"] = "wr";
  } else if (moving[1] === "k" && m.from === "e1" && m.to === "c1" && next["a1"] === "wr") {
    delete next["a1"];
    next["d1"] = "wr";
  } else if (moving[1] === "k" && m.from === "e8" && m.to === "g8" && next["h8"] === "br") {
    delete next["h8"];
    next["f8"] = "br";
  } else if (moving[1] === "k" && m.from === "e8" && m.to === "c8" && next["a8"] === "br") {
    delete next["a8"];
    next["d8"] = "br";
  }
  next[m.to] = m.promo ? (`${moving[0]}${m.promo}` as PieceCode) : moving;
  return next;
}

function emptySquares(grid: BoardGrid): string[] {
  const res: string[] = [];
  for (const r of RANKS) {
    for (const f of FILES) {
      const sq = `${f}${r}`;
      if (!grid[sq]) res.push(sq);
    }
  }
  return res;
}

function pick<T>(arr: T[]): T {
  return arr[Math.floor(Math.random() * arr.length)];
}

function findWhiteKingSq(grid: BoardGrid): string | null {
  for (const [sq, p] of Object.entries(grid)) {
    if (p === "wk") return sq;
  }
  return null;
}

function scoreMaterialBalance(grid: BoardGrid, outerPieces: OuterPiece[]): number {
  let score = 0;
  for (const p of Object.values(grid)) {
    const val = PIECE_VAL[p[1]] || 0;
    score += p[0] === "w" ? val : -val;
  }
  // Penalize slightly for black pieces orbiting outside ready to strike
  for (const op of outerPieces) {
    if (op.piece[0] === "b") score -= (op.piece[1] === "k" ? 300 : PIECE_VAL[op.piece[1]] || 100);
  }
  return score;
}

function chooseSmartMove(grid: BoardGrid, color: "w" | "b"): SimpleMove | null {
  const moves = generateRuleMoves(grid, color);
  if (moves.length === 0) return null;
  const enemy: "w" | "b" = color === "w" ? "b" : "w";
  const enemyAttacked = new Set(generateRuleMoves(grid, enemy).map((em) => em.to));

  let best = moves[0];
  let bestVal = -999999;
  for (const m of moves) {
    let sc = Math.random() * 14;
    const movingVal = PIECE_VAL[grid[m.from]?.[1] || ""] || 100;
    if (m.captured) {
      const capVal = PIECE_VAL[m.captured[1]] || 100;
      sc += capVal * 1.45;
      if (m.captured[1] === "k") sc += 200000;
    }
    if (m.promo === "q") sc += 900;
    if (enemyAttacked.has(m.to) && movingVal >= 300) {
      sc -= movingVal * 0.55;
    }
    const [tf, tr] = sqCoords(m.to);
    const centerDist = Math.abs(3.5 - tf) + Math.abs(3.5 - tr);
    sc += (7 - centerDist) * 10;
    if (sc > bestVal) {
      bestVal = sc;
      best = m;
    }
  }
  return best;
}

function chooseDumbMove(grid: BoardGrid, color: "w" | "b"): SimpleMove | null {
  const moves = generateRuleMoves(grid, color);
  if (moves.length === 0) return null;
  const nonKingMoves = moves.filter((m) => grid[m.from]?.[1] !== "k");
  const pool = nonKingMoves.length > 0 ? nonKingMoves : moves;
  // Prefer moving away from center, skipping free captures, pushing rim pawns or putting queen in danger
  const whiteAttacks = new Set(generateRuleMoves(grid, "w").map((wm) => wm.to));
  let worst = pool[0];
  let worstScore = 999999;
  for (const m of pool) {
    let sc = Math.random() * 40;
    if (m.captured) sc += PIECE_VAL[m.captured[1]] || 100;
    const movingVal = PIECE_VAL[grid[m.from][1]] || 100;
    if (whiteAttacks.has(m.to) && movingVal >= 300) sc -= movingVal * 0.8;
    const [tf, tr] = sqCoords(m.to);
    const edgeBonus = Math.abs(3.5 - tf) + Math.abs(3.5 - tr);
    sc -= edgeBonus * 14;
    if (sc < worstScore) {
      worstScore = sc;
      worst = m;
    }
  }
  return worst;
}

export function pickAutoStage(grid: BoardGrid, ply: number, outerPieces: OuterPiece[]): number {
  const blackNonKing = Object.entries(grid).filter(([, p]) => p[0] === "b" && p !== "bk");
  const nonPawnCount = Object.values(grid).filter((p) => p[1] !== "p" && p[1] !== "k").length;

  // Stage 9: Very rare early-game King Eat (~2.5% per turn in ply 2..10)
  if (ply >= 2 && ply <= 10 && Math.random() < 0.025) {
    return 9;
  }
  // Stage 8: Rare Omnipotence King when OneXR has no/almost no pieces left
  if (blackNonKing.length === 0 && Math.random() < 0.35) {
    return 8;
  }
  if (blackNonKing.length <= 1 && Math.random() < 0.14) {
    return 8;
  }
  if (ply <= 4) {
    return pick([1, 1, 2, 3]);
  }
  if (ply <= 10) {
    return pick([1, 2, 3, 4, 5, 7]);
  }
  if (ply <= 18) {
    const pool = [2, 4, 5, 6, 7, 10];
    if (nonPawnCount >= 6) pool.push(3);
    if (outerPieces.some((o) => o.piece[0] === "b")) pool.push(6, 6);
    return pick(pool);
  }
  // Late / Full Reality Break
  return pick([4, 5, 6, 7, 10, 10, 10]);
}

export async function runOneXRTurn(params: {
  grid: BoardGrid;
  outerPieces: OuterPiece[];
  ply: number;
  forcedStage: number | null; // null = auto escalate 1..10
  askZeroXR?: (fen: string, skill: number) => Promise<string | null>;
}): Promise<OneXRTurnResult> {
  const { grid, outerPieces, ply, forcedStage, askZeroXR } = params;
  const stage = forcedStage ?? pickAutoStage(grid, ply, outerPieces);
  const meta = ONEXR_STAGES[stage - 1] || ONEXR_STAGES[9];

  let nextGrid: BoardGrid = { ...grid };
  let nextOuter: OuterPiece[] = [...outerPieces];
  const fxCells: Record<string, FxKind> = {};
  const fxArrows: FxArrow[] = [];
  let lastMove: { from: string; to: string } | null = null;
  let headline = `Stage ${stage}: ${meta.name}`;
  let banter = meta.subtitle;
  let moveNotation = `S${stage}`;
  let kingEaten = false;

  const nonPawnCount = Object.values(nextGrid).filter((p) => p[1] !== "p" && p[1] !== "k").length;

  const tryEngineMove = async (skill: number): Promise<SimpleMove | null> => {
    const stdFen = tryGridToStandardFen(nextGrid, "b");
    if (stdFen && askZeroXR) {
      try {
        const bm = await askZeroXR(stdFen, skill);
        if (bm && bm.length >= 4 && bm !== "0000") {
          const from = bm.slice(0, 2);
          const to = bm.slice(2, 4);
          const promo = bm.length > 4 ? (bm[4] as "q" | "r" | "b" | "n") : undefined;
          if (nextGrid[from]?.[0] === "b") {
            return { from, to, promo, captured: nextGrid[to] };
          }
        }
      } catch {
        // fallback cleanly
      }
    }
    return chooseSmartMove(nextGrid, "b");
  };

  if (stage === 1) {
    // Stage 1: Human-style play
    const mv = await tryEngineMove(11);
    if (mv) {
      nextGrid = applySimpleMoveToGrid(nextGrid, mv);
      lastMove = { from: mv.from, to: mv.to };
      moveNotation = `${mv.from}${mv.to}`;
      banter = "Stage 1 — Playing like a regular human... enjoy the calm.";
    }
  } else if (stage === 2) {
    // Stage 2: Pure Random Moves
    const moves = generateRuleMoves(nextGrid, "b");
    if (moves.length > 0) {
      const mv = pick(moves);
      nextGrid = applySimpleMoveToGrid(nextGrid, mv);
      lastMove = { from: mv.from, to: mv.to };
      moveNotation = `${mv.from}${mv.to}?`;
      banter = "Stage 2 — Rules? Plans? Pure chaos roll.";
    }
  } else if (stage === 3) {
    // Stage 3: Dumb moves ONLY in early/middle game; sharp in endgame
    const isEndgame = nonPawnCount < 5;
    const mv = isEndgame ? await tryEngineMove(20) : chooseDumbMove(nextGrid, "b");
    if (mv) {
      nextGrid = applySimpleMoveToGrid(nextGrid, mv);
      lastMove = { from: mv.from, to: mv.to };
      moveNotation = isEndgame ? `${mv.from}${mv.to}!` : `${mv.from}${mv.to}??`;
      banter = isEndgame
        ? "Stage 3 — Endgame detected. No more dumb plays!"
        : "Stage 3 — Intentionally playing a dumb middlegame move. Take your shot!";
    }
  } else if (stage === 4) {
    // Stage 4: Transcend — send piece(s) to a random dimension OUTSIDE the chess box + move
    const candidates = Object.entries(nextGrid).filter(([, p]) => p !== "bk" && p !== "wk");
    if (candidates.length > 0) {
      const [sq, p] = pick(candidates);
      delete nextGrid[sq];
      fxCells[sq] = "void";
      const dim = pick(DIM_NAMES);
      const edge = pick(EDGES);
      const slot = Math.floor(Math.random() * 8);
      nextOuter.push({
        id: `out-${ply}-${sq}-${Math.random().toString(36).slice(2, 6)}`,
        piece: p,
        edge,
        slot,
        tag: dim,
      });
      fxArrows.push({ from: sq, to: `out:${edge}:${slot}`, color: "rgba(168, 85, 247, 0.92)" });
      moveNotation = `${sq}→${dim}`;
      banter = `Stage 4 — Transcended ${sq} straight into ${dim} outside the box!`;
    }
    const mv = chooseSmartMove(nextGrid, "b");
    if (mv) {
      nextGrid = applySimpleMoveToGrid(nextGrid, mv);
      lastMove = { from: mv.from, to: mv.to };
    }
  } else if (stage === 5) {
    // Stage 5: Unrestricted movement ignoring chess rules + Transcend to random dimension
    const blackAttackers = Object.entries(nextGrid).filter(([, p]) => p[0] === "b" && p !== "bk");
    const whiteTargets = Object.entries(nextGrid).filter(([, p]) => p[0] === "w" && p !== "wk");
    if (blackAttackers.length > 0) {
      const [fromSq, mover] = pick(blackAttackers);
      const targetSq =
        whiteTargets.length > 0
          ? pick(whiteTargets)[0]
          : pick(emptySquares(nextGrid));
      if (targetSq) {
        delete nextGrid[fromSq];
        const edge = pick(EDGES);
        const slot = Math.floor(Math.random() * 8);
        if (nextGrid[targetSq]) {
          // Transcend captured piece out of reality
          nextOuter.push({
            id: `out-${ply}-${targetSq}-${Math.random().toString(36).slice(2, 5)}`,
            piece: nextGrid[targetSq],
            edge,
            slot,
            tag: pick(DIM_NAMES),
          });
          fxArrows.push({ from: targetSq, to: `out:${edge}:${slot}`, color: "rgba(192, 132, 252, 0.85)" });
        } else {
          // Also phase a stray piece outside the box alongside the unrestricted jump
          const other = Object.entries(nextGrid).filter(([s, p]) => s !== fromSq && p !== "wk" && p !== "bk");
          if (other.length > 0) {
            const [trSq, trP] = pick(other);
            delete nextGrid[trSq];
            fxCells[trSq] = "void";
            nextOuter.push({
              id: `out-${ply}-${trSq}-${Math.random().toString(36).slice(2, 5)}`,
              piece: trP,
              edge,
              slot,
              tag: pick(DIM_NAMES),
            });
            fxArrows.push({ from: trSq, to: `out:${edge}:${slot}`, color: "rgba(192, 132, 252, 0.85)" });
          }
        }
        nextGrid[targetSq] = mover;
        fxCells[targetSq] = "void";
        fxArrows.push({ from: fromSq, to: targetSq, color: "rgba(192, 132, 252, 0.95)" });
        lastMove = { from: fromSq, to: targetSq };
        moveNotation = `${fromSq}⇒${targetSq}`;
        banter = `Stage 5 — Ignored every rule, phased ${fromSq} → ${targetSq} & warped into outer void!`;
      }
    }
  } else if (stage === 6) {
    // Stage 6: Piece Recovery — pull lost/dimensional pieces from outside dimensions or graveyard back onto board
    const blackVoid = nextOuter.filter((o) => o.piece[0] === "b");
    const empties = emptySquares(nextGrid);
    let recoveredCount = 0;
    const toRecover = blackVoid.slice(0, 2);
    for (const item of toRecover) {
      if (empties.length === 0) break;
      const sq = empties.splice(Math.floor(Math.random() * empties.length), 1)[0];
      nextGrid[sq] = item.piece;
      fxCells[sq] = "summon";
      fxArrows.push({ from: `out:${item.edge}:${item.slot}`, to: sq, color: "rgba(52, 211, 153, 0.92)" });
      nextOuter = nextOuter.filter((o) => o.id !== item.id);
      recoveredCount++;
    }
    if (recoveredCount < 2 && empties.length > 0) {
      // Recover missing captured Black pieces compared to standard starting army
      const startMap: Record<PieceCode, number> = {
        bq: 1, br: 2, bb: 2, bn: 2, bp: 8, bk: 1,
        wq: 0, wr: 0, wb: 0, wn: 0, wp: 0, wk: 0,
      };
      const curCounts: Record<string, number> = {};
      for (const p of Object.values(nextGrid)) curCounts[p] = (curCounts[p] || 0) + 1;
      const missing: PieceCode[] = [];
      for (const pCode of ["bq", "br", "bb", "bn", "bp"] as PieceCode[]) {
        const diff = Math.max(0, startMap[pCode] - (curCounts[pCode] || 0));
        for (let i = 0; i < diff; i++) missing.push(pCode);
      }
      while (recoveredCount < 2 && empties.length > 0) {
        const sq = empties.splice(Math.floor(Math.random() * empties.length), 1)[0];
        const piece = missing.length > 0 ? missing.shift()! : pick(["bq", "br", "bn", "bb"] as PieceCode[]);
        nextGrid[sq] = piece;
        fxCells[sq] = "summon";
        recoveredCount++;
      }
    }
    const mv = chooseSmartMove(nextGrid, "b");
    if (mv) {
      nextGrid = applySimpleMoveToGrid(nextGrid, mv);
      lastMove = { from: mv.from, to: mv.to };
    }
    moveNotation = `+REC(${recoveredCount})`;
    banter = `Stage 6 — Pulled ${recoveredCount} lost piece(s) back from dimensional void!`;
  } else if (stage === 7) {
    // Stage 7: Summons pieces out of thin air
    const wkSq = findWhiteKingSq(nextGrid);
    const allEmpties = emptySquares(nextGrid);
    const safeEmpties = wkSq
      ? allEmpties.filter((sq) => {
          const [sf, sr] = sqCoords(sq);
          const [kf, kr] = sqCoords(wkSq);
          return Math.max(Math.abs(sf - kf), Math.abs(sr - kr)) > 2;
        })
      : allEmpties;
    const empties = safeEmpties.length >= 2 ? safeEmpties : allEmpties;
    const summonPool: PieceCode[] = ["bq", "bq", "br", "bn", "bb"];
    let count = 0;
    for (let k = 0; k < 2 && empties.length > 0; k++) {
      const idx = Math.floor(Math.random() * empties.length);
      const sq = empties.splice(idx, 1)[0];
      nextGrid[sq] = pick(summonPool);
      fxCells[sq] = "summon";
      count++;
    }
    const mv = chooseSmartMove(nextGrid, "b");
    if (mv && mv.captured !== "wk") {
      nextGrid = applySimpleMoveToGrid(nextGrid, mv);
      lastMove = { from: mv.from, to: mv.to };
    }
    moveNotation = `SUMMON×${count}`;
    banter = `Stage 7 — Conjured ${count} fresh pieces out of thin air!`;
  } else if (stage === 8) {
    // Stage 8: Omnipotence King (moves in ALL directions anywhere on board — triggers when low/out of pieces!)
    const bKings = Object.entries(nextGrid).filter(([, p]) => p === "bk");
    if (bKings.length > 0) {
      const [kSq] = bKings[0];
      const whiteNonKing = Object.entries(nextGrid).filter(([, p]) => p[0] === "w" && p !== "wk");
      const targetSq =
        whiteNonKing.length > 0
          ? whiteNonKing.sort((a, b) => (PIECE_VAL[b[1][1]] || 0) - (PIECE_VAL[a[1][1]] || 0))[0][0]
          : pick(emptySquares(nextGrid));
      if (targetSq) {
        delete nextGrid[kSq];
        nextGrid[targetSq] = "bk";
        fxCells[targetSq] = "omnipotent";
        fxArrows.push({ from: kSq, to: targetSq, color: "rgba(250, 204, 21, 0.95)" });
        lastMove = { from: kSq, to: targetSq };
        moveNotation = `👑${kSq}→${targetSq}`;
        banter = "Stage 8 — OMNIPOTENCE KING! Zero army left — King unlocks omnidirectional flight!";
      }
    }
  } else if (stage === 9) {
    // Stage 9: Very Rare Early King Eat — devours your King outright!
    const wkSq = findWhiteKingSq(nextGrid);
    const hunters = Object.entries(nextGrid).filter(([, p]) => p[0] === "b");
    if (wkSq && hunters.length > 0) {
      const [hSq, hPiece] = pick(hunters);
      delete nextGrid[hSq];
      nextGrid[wkSq] = hPiece;
      fxCells[wkSq] = "eat";
      fxArrows.push({ from: hSq, to: wkSq, color: "rgba(239, 68, 68, 0.95)" });
      lastMove = { from: hSq, to: wkSq };
      moveNotation = `${hSq}×K☠️`;
      kingEaten = true;
      headline = "Stage 9: KING DEVOURED!";
      banter = "Stage 9 — Very rare early-game override! OneXR just ate your King!";
    }
  } else {
    // Stage 10: Absolute Cheats — Move outer pieces outside the box, move YOUR pieces, summon >8 Kings & summon army!
    const empties = emptySquares(nextGrid);
    let movedOuterText = "";

    // 1) Play / move an existing piece OUTSIDE the chess box or launch one onto the board
    const blackOuterIdx = nextOuter.findIndex((o) => o.piece[0] === "b");
    if (blackOuterIdx >= 0) {
      const item = nextOuter[blackOuterIdx];
      const oldEdge = item.edge;
      const oldSlot = item.slot;
      const newEdge = pick(EDGES);
      const newSlot = Math.floor(Math.random() * 8);
      nextOuter[blackOuterIdx] = { ...item, edge: newEdge, slot: newSlot, tag: "ORBIT-MV" };
      fxArrows.push({
        from: `out:${oldEdge}:${oldSlot}`,
        to: `out:${newEdge}:${newSlot}`,
        color: "rgba(56, 189, 248, 0.92)",
      });
      movedOuterText = ` & slid ${item.piece.toUpperCase()} outside box`;
    }

    // 2) Move/betray player's own piece on board AND fling one OUTSIDE the chess box!
    const whiteKillers = Object.entries(nextGrid).filter(([, p]) => p[0] === "w" && p !== "wk");
    if (whiteKillers.length > 0) {
      const [wSq, wP] = pick(whiteKillers);
      delete nextGrid[wSq];
      fxCells[wSq] = "void";
      const edge = pick(EDGES);
      const slot = Math.floor(Math.random() * 8);
      nextOuter.push({
        id: `out-betray-${ply}-${wSq}-${Math.random().toString(36).slice(2, 5)}`,
        piece: wP,
        edge,
        slot,
        tag: "EXILED",
      });
      fxArrows.push({ from: wSq, to: `out:${edge}:${slot}`, color: "rgba(244, 114, 182, 0.9)" });
    }
    const remainingWhite = Object.entries(nextGrid)
      .filter(([, p]) => p[0] === "w" && p !== "wk")
      .sort((a, b) => (PIECE_VAL[b[1][1]] || 0) - (PIECE_VAL[a[1][1]] || 0));
    if (remainingWhite.length > 0 && empties.length > 0) {
      const [wSq2, wP2] = remainingWhite[0];
      const dst = empties.splice(Math.floor(Math.random() * empties.length), 1)[0];
      delete nextGrid[wSq2];
      nextGrid[dst] = wP2;
      fxCells[dst] = "betray";
      fxArrows.push({ from: wSq2, to: dst, color: "rgba(217, 70, 239, 0.9)" });
    }

    // 3) Summon until >8 Black Kings exist across reality (guaranteed 9-10+ Kings!)
    const currentKings =
      Object.values(nextGrid).filter((p) => p === "bk").length +
      nextOuter.filter((o) => o.piece === "bk").length;
    const neededKings = Math.max(2, 10 - currentKings);
    let kingsAdded = 0;
    for (let i = 0; i < neededKings; i++) {
      if (empties.length > 0 && i % 2 === 0) {
        const sq = empties.splice(Math.floor(Math.random() * empties.length), 1)[0];
        nextGrid[sq] = "bk";
        fxCells[sq] = "omnipotent";
        kingsAdded++;
      } else {
        const edge = pick(EDGES);
        const slot = Math.floor(Math.random() * 8);
        nextOuter.push({
          id: `out-king-${ply}-${i}-${Math.random().toString(36).slice(2, 5)}`,
          piece: "bk",
          edge,
          slot,
          tag: `KING-${currentKings + i + 1}`,
        });
        kingsAdded++;
      }
    }

    // 4) Summon extra Queen + out-of-box striker onto board
    if (empties.length > 0) {
      const qSq = empties.splice(Math.floor(Math.random() * empties.length), 1)[0];
      nextGrid[qSq] = "bq";
      fxCells[qSq] = "summon";
    }
    const existingOuterQ = nextOuter.find((o) => o.piece === "bq");
    const outerSourceTag = existingOuterQ
      ? `out:${existingOuterQ.edge}:${existingOuterQ.slot}`
      : "out:top:3";
    if (!existingOuterQ) {
      nextOuter.push({
        id: `out-q-${ply}-${Math.random().toString(36).slice(2, 5)}`,
        piece: "bq",
        edge: "top",
        slot: 3,
        tag: "OUT-BOX",
      });
    }

    const wkSq = findWhiteKingSq(nextGrid);
    if (wkSq && empties.length > 0) {
      const dropSq = empties.shift()!;
      nextGrid[dropSq] = "bn";
      fxCells[dropSq] = "summon";
      fxArrows.push({ from: outerSourceTag, to: dropSq, color: "rgba(56, 189, 248, 0.9)" });
      fxArrows.push({ from: dropSq, to: wkSq, color: "rgba(239, 68, 68, 0.85)" });
      lastMove = { from: dropSq, to: wkSq };
    }

    const totalKingsNow =
      Object.values(nextGrid).filter((p) => p === "bk").length +
      nextOuter.filter((o) => o.piece === "bk").length;

    moveNotation = `GOD×${totalKingsNow}K`;
    headline = "Stage 10: REALITY OVERWRITE!";
    banter = `Stage 10 — Moved your piece, summoned ${totalKingsNow} Kings${movedOuterText}!`;
  }

  // Keep outerPieces capped visually at 14 while preserving Black Kings so >8 Kings stays intact
  if (nextOuter.length > 14) {
    const outerKings = nextOuter.filter((o) => o.piece === "bk");
    const others = nextOuter.filter((o) => o.piece !== "bk");
    const keepOthers = Math.max(0, 14 - outerKings.length);
    nextOuter = [...outerKings.slice(-10), ...others.slice(-keepOthers)];
  }

  return {
    nextGrid,
    outerPieces: nextOuter,
    stageUsed: stage,
    stageMeta: meta,
    headline,
    banter,
    moveNotation,
    lastMove,
    fxCells,
    fxArrows,
    kingEaten,
    whiteEvalCp: kingEaten ? -30000 : scoreMaterialBalance(nextGrid, nextOuter),
  };
}
