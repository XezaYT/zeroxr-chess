"use client";

import React, { useMemo, useRef, useState } from "react";
import { Chess, Square } from "chess.js";
import { BoardTheme } from "@/lib/bots";
import { ChessPiece, PieceCode } from "./ChessPiece";

export interface ArrowAnnotation {
  from: string;
  to: string;
  color?: string;
}

interface ChessBoardProps {
  fen: string;
  flipped: boolean;
  theme: BoardTheme;
  interactive: boolean;
  lastMove?: { from: string; to: string } | null;
  hintMove?: { from: string; to: string } | null;
  onMove: (from: string, to: string, promotion?: "q" | "r" | "b" | "n") => boolean;
}

const FILES = ["a", "b", "c", "d", "e", "f", "g", "h"];
const RANKS = ["8", "7", "6", "5", "4", "3", "2", "1"];

function squareCenter(sq: string, flipped: boolean): { x: number; y: number } {
  const fIdx = FILES.indexOf(sq[0]);
  const rIdx = RANKS.indexOf(sq[1]);
  const col = flipped ? 7 - fIdx : fIdx;
  const row = flipped ? 7 - rIdx : rIdx;
  return { x: col * 100 + 50, y: row * 100 + 50 };
}

export const ChessBoard: React.FC<ChessBoardProps> = ({
  fen,
  flipped,
  theme,
  interactive,
  lastMove,
  hintMove,
  onMove,
}) => {
  const boardRef = useRef<HTMLDivElement | null>(null);
  const [selectedSq, setSelectedSq] = useState<string | null>(null);
  const [dragState, setDragState] = useState<{
    from: string;
    piece: PieceCode;
    x: number;
    y: number;
    moved: boolean;
  } | null>(null);
  const [pendingPromo, setPendingPromo] = useState<{
    from: string;
    to: string;
    color: "w" | "b";
  } | null>(null);
  const [highlights, setHighlights] = useState<Record<string, boolean>>({});
  const [userArrows, setUserArrows] = useState<ArrowAnnotation[]>([]);
  const rightDragFrom = useRef<string | null>(null);

  const game = useMemo(() => new Chess(fen), [fen]);

  const legalTargets = useMemo(() => {
    const activeSq = dragState?.from || selectedSq;
    if (!activeSq || !interactive) return new Map<string, boolean>();
    const moves = game.moves({ square: activeSq as Square, verbose: true });
    const map = new Map<string, boolean>();
    for (const m of moves) {
      map.set(m.to, Boolean(m.captured));
    }
    return map;
  }, [dragState?.from, selectedSq, interactive, game]);

  const checkedKingSq = useMemo(() => {
    if (!game.inCheck()) return null;
    const turn = game.turn();
    const grid = game.board();
    for (let r = 0; r < 8; r++) {
      for (let c = 0; c < 8; c++) {
        const p = grid[r][c];
        if (p && p.type === "k" && p.color === turn) {
          return `${FILES[c]}${8 - r}`;
        }
      }
    }
    return null;
  }, [game]);

  const squares = useMemo(() => {
    const list: { sq: string; row: number; col: number; isLight: boolean; piece: PieceCode | null }[] = [];
    const grid = game.board();
    for (let vRow = 0; vRow < 8; vRow++) {
      for (let vCol = 0; vCol < 8; vCol++) {
        const boardRow = flipped ? 7 - vRow : vRow;
        const boardCol = flipped ? 7 - vCol : vCol;
        const sq = `${FILES[boardCol]}${8 - boardRow}`;
        const cell = grid[boardRow][boardCol];
        const piece = cell ? (`${cell.color}${cell.type}` as PieceCode) : null;
        const isLight = (boardRow + boardCol) % 2 === 0;
        list.push({ sq, row: vRow, col: vCol, isLight, piece });
      }
    }
    return list;
  }, [game, flipped]);

  const sqFromClientPoint = (clientX: number, clientY: number): string | null => {
    const el = boardRef.current;
    if (!el) return null;
    const rect = el.getBoundingClientRect();
    if (clientX < rect.left || clientX > rect.right || clientY < rect.top || clientY > rect.bottom) {
      return null;
    }
    const vCol = Math.floor(((clientX - rect.left) / rect.width) * 8);
    const vRow = Math.floor(((clientY - rect.top) / rect.height) * 8);
    const boardCol = flipped ? 7 - vCol : vCol;
    const boardRow = flipped ? 7 - vRow : vRow;
    if (boardCol < 0 || boardCol > 7 || boardRow < 0 || boardRow > 7) return null;
    return `${FILES[boardCol]}${8 - boardRow}`;
  };

  const tryExecuteMove = (from: string, to: string) => {
    const moves = game.moves({ square: from as Square, verbose: true });
    const match = moves.find((m) => m.to === to);
    if (!match) return false;

    if (match.promotion) {
      setPendingPromo({ from, to, color: game.turn() });
      setSelectedSq(null);
      return true;
    }

    const ok = onMove(from, to);
    if (ok) {
      setSelectedSq(null);
      setHighlights({});
      setUserArrows([]);
    }
    return ok;
  };

  const handlePointerDown = (e: React.PointerEvent, sq: string, piece: PieceCode | null) => {
    if (e.button === 2) {
      rightDragFrom.current = sq;
      return;
    }
    if (e.button !== 0) return;

    if (pendingPromo) {
      setPendingPromo(null);
      return;
    }

    setHighlights({});
    setUserArrows([]);

    if (!interactive) return;

    // If a piece is already selected and user taps a legal destination
    if (selectedSq && legalTargets.has(sq)) {
      tryExecuteMove(selectedSq, sq);
      return;
    }

    // Own piece to drag or select
    const turnPrefix = game.turn();
    if (piece && piece[0] === turnPrefix) {
      setSelectedSq(sq);
      setDragState({
        from: sq,
        piece,
        x: e.clientX,
        y: e.clientY,
        moved: false,
      });
      (e.currentTarget as HTMLElement).setPointerCapture?.(e.pointerId);
    } else {
      setSelectedSq(null);
    }
  };

  const handlePointerMove = (e: React.PointerEvent) => {
    if (!dragState) return;
    const dx = Math.abs(e.clientX - dragState.x);
    const dy = Math.abs(e.clientY - dragState.y);
    setDragState((prev) =>
      prev
        ? {
            ...prev,
            x: e.clientX,
            y: e.clientY,
            moved: prev.moved || dx > 4 || dy > 4,
          }
        : null
    );
  };

  const handlePointerUp = (e: React.PointerEvent, sq: string) => {
    if (e.button === 2) {
      const startSq = rightDragFrom.current;
      rightDragFrom.current = null;
      const endSq = sqFromClientPoint(e.clientX, e.clientY) || sq;
      if (!startSq) return;
      if (startSq === endSq) {
        setHighlights((prev) => ({ ...prev, [startSq]: !prev[startSq] }));
      } else {
        setUserArrows((prev) => {
          const exists = prev.some((a) => a.from === startSq && a.to === endSq);
          if (exists) return prev.filter((a) => !(a.from === startSq && a.to === endSq));
          return [...prev, { from: startSq, to: endSq, color: "rgba(255, 164, 0, 0.82)" }];
        });
      }
      return;
    }

    if (!dragState) return;
    const targetSq = sqFromClientPoint(e.clientX, e.clientY);
    const fromSq = dragState.from;
    const didMove = dragState.moved;
    setDragState(null);

    if (didMove && targetSq && targetSq !== fromSq) {
      tryExecuteMove(fromSq, targetSq);
    }
  };

  const allArrows: ArrowAnnotation[] = useMemo(() => {
    const arr = [...userArrows];
    if (hintMove) {
      arr.push({ from: hintMove.from, to: hintMove.to, color: "rgba(129, 182, 76, 0.9)" });
    }
    return arr;
  }, [userArrows, hintMove]);

  return (
    <div
      ref={boardRef}
      onContextMenu={(e) => e.preventDefault()}
      onPointerMove={handlePointerMove}
      className="relative w-full aspect-square rounded-[4px] overflow-hidden shadow-2xl select-none touch-none"
    >
      <div className="grid grid-cols-8 grid-rows-8 w-full h-full">
        {squares.map(({ sq, row, col, isLight, piece }) => {
          const isLast = lastMove && (lastMove.from === sq || lastMove.to === sq);
          const isSelected = selectedSq === sq;
          const isHighlight = Boolean(highlights[sq]);
          const isTarget = legalTargets.has(sq);
          const isCaptureTarget = legalTargets.get(sq) === true;
          const isCheck = checkedKingSq === sq;
          const isHiddenByDrag = dragState?.moved && dragState.from === sq;

          let bg = isLight ? theme.light : theme.dark;
          if (isLast || isSelected) {
            bg = isLight ? theme.lastLight : theme.lastDark;
          }

          const coordColor = isLight ? theme.dark : theme.light;
          const showRank = col === 0;
          const showFile = row === 7;

          return (
            <div
              key={sq}
              onPointerDown={(e) => handlePointerDown(e, sq, piece)}
              onPointerUp={(e) => handlePointerUp(e, sq)}
              className="relative flex items-center justify-center cursor-pointer"
              style={{ backgroundColor: bg }}
            >
              {isHighlight && (
                <div
                  className="absolute inset-0 pointer-events-none"
                  style={{ backgroundColor: "rgba(235, 97, 80, 0.72)" }}
                />
              )}

              {isCheck && (
                <div
                  className="absolute inset-0 pointer-events-none"
                  style={{
                    background:
                      "radial-gradient(circle, rgba(255,0,0,0.85) 0%, rgba(231,0,0,0.45) 55%, rgba(255,0,0,0) 80%)",
                  }}
                />
              )}

              {showRank && (
                <span
                  className="absolute top-0.5 left-1 text-[10px] sm:text-[11px] font-bold leading-none pointer-events-none"
                  style={{ color: coordColor }}
                >
                  {sq[1]}
                </span>
              )}
              {showFile && (
                <span
                  className="absolute bottom-0.5 right-1 text-[10px] sm:text-[11px] font-bold leading-none pointer-events-none"
                  style={{ color: coordColor }}
                >
                  {sq[0]}
                </span>
              )}

              {piece && !isHiddenByDrag && (
                <div className="w-[86%] h-[86%] transition-transform duration-75">
                  <ChessPiece piece={piece} />
                </div>
              )}

              {isTarget && !isCaptureTarget && (
                <div className="absolute w-[28%] h-[28%] rounded-full bg-black/20 pointer-events-none" />
              )}

              {isTarget && isCaptureTarget && (
                <div
                  className="absolute inset-[6%] rounded-full border-[5px] sm:border-[6px] border-black/20 pointer-events-none"
                />
              )}
            </div>
          );
        })}
      </div>

      {/* SVG Arrows Overlay */}
      {allArrows.length > 0 && (
        <svg viewBox="0 0 800 800" className="absolute inset-0 w-full h-full pointer-events-none z-20">
          {allArrows.map((a, idx) => {
            const p1 = squareCenter(a.from, flipped);
            const p2 = squareCenter(a.to, flipped);
            const dx = p2.x - p1.x;
            const dy = p2.y - p1.y;
            const len = Math.hypot(dx, dy) || 1;
            const ux = dx / len;
            const uy = dy / len;
            const headLen = 30;
            const endX = p2.x - ux * headLen * 0.65;
            const endY = p2.y - uy * headLen * 0.65;
            const perpX = -uy;
            const perpY = ux;
            const tip = `${p2.x},${p2.y}`;
            const left = `${p2.x - ux * headLen + perpX * 20},${p2.y - uy * headLen + perpY * 20}`;
            const right = `${p2.x - ux * headLen - perpX * 20},${p2.y - uy * headLen - perpY * 20}`;
            const col = a.color || "rgba(129, 182, 76, 0.9)";

            return (
              <g key={`${a.from}-${a.to}-${idx}`}>
                <line
                  x1={p1.x + ux * 16}
                  y1={p1.y + uy * 16}
                  x2={endX}
                  y2={endY}
                  stroke={col}
                  strokeWidth="16"
                  strokeLinecap="round"
                />
                <polygon points={`${tip} ${left} ${right}`} fill={col} />
              </g>
            );
          })}
        </svg>
      )}

      {/* Floating Dragged Piece */}
      {dragState?.moved && (
        <div
          className="fixed z-50 pointer-events-none"
          style={{
            left: dragState.x,
            top: dragState.y,
            width: boardRef.current ? boardRef.current.clientWidth / 7.2 : 64,
            height: boardRef.current ? boardRef.current.clientWidth / 7.2 : 64,
            transform: "translate(-50%, -55%)",
          }}
        >
          <ChessPiece piece={dragState.piece} />
        </div>
      )}

      {/* Promotion Picker */}
      {pendingPromo && (
        <div className="absolute inset-0 z-30 bg-black/45 flex items-center justify-center">
          <div className="bg-[#262421] border border-[#4a4742] rounded-lg p-2.5 shadow-2xl flex items-center gap-2">
            {(["q", "r", "b", "n"] as const).map((promo) => (
              <button
                key={promo}
                onClick={() => {
                  const ok = onMove(pendingPromo.from, pendingPromo.to, promo);
                  if (ok) {
                    setPendingPromo(null);
                    setHighlights({});
                    setUserArrows([]);
                  }
                }}
                className="w-14 h-14 sm:w-16 sm:h-16 rounded-md bg-[#3c3934] hover:bg-[#81b64c] p-1.5 transition-colors cursor-pointer"
              >
                <ChessPiece piece={`${pendingPromo.color}${promo}` as PieceCode} />
              </button>
            ))}
          </div>
        </div>
      )}
    </div>
  );
};
