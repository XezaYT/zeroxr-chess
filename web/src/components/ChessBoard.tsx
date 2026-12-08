"use client";

import React, { useEffect, useMemo, useRef, useState } from "react";
import { Chess, Square } from "chess.js";
import { BoardTheme } from "@/lib/bots";
import {
  BoardGrid,
  FxArrow,
  FxKind,
  OuterPiece,
  generateRuleMoves,
} from "@/lib/onexr";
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
  chaosGrid?: BoardGrid | null;
  chaosTurn?: "w" | "b";
  outerPieces?: OuterPiece[];
  fxCells?: Record<string, FxKind>;
  fxArrows?: FxArrow[];
  reserveOuterSpace?: boolean;
  onMove: (from: string, to: string, promotion?: "q" | "r" | "b" | "n") => boolean;
}

const FILES = ["a", "b", "c", "d", "e", "f", "g", "h"];
const RANKS = ["8", "7", "6", "5", "4", "3", "2", "1"];

function sqToVisualCoords(sq: string, flipped: boolean): { col: number; row: number } {
  const fIdx = FILES.indexOf(sq[0]);
  const rIdx = RANKS.indexOf(sq[1]);
  return {
    col: flipped ? 7 - fIdx : fIdx,
    row: flipped ? 7 - rIdx : rIdx,
  };
}

function pointCenter(target: string, flipped: boolean): { x: number; y: number } {
  if (target.startsWith("out:")) {
    const [, edge, slotStr] = target.split(":");
    const slot = Number(slotStr) || 0;
    const along = slot * 100 + 50;
    if (edge === "top") return { x: along, y: -40 };
    if (edge === "bottom") return { x: along, y: 840 };
    if (edge === "left") return { x: -40, y: along };
    return { x: 840, y: along };
  }
  const { col, row } = sqToVisualCoords(target, flipped);
  return { x: col * 100 + 50, y: row * 100 + 50 };
}

function fxCellStyle(kind: FxKind): React.CSSProperties {
  switch (kind) {
    case "summon":
      return {
        border: "2px solid rgba(76, 195, 138, 0.85)",
        backgroundColor: "rgba(76, 195, 138, 0.24)",
      };
    case "void":
      return {
        border: "2px solid rgba(217, 119, 6, 0.85)",
        backgroundColor: "rgba(217, 119, 6, 0.22)",
      };
    case "betray":
      return {
        border: "2px solid rgba(229, 158, 53, 0.9)",
        backgroundColor: "rgba(229, 158, 53, 0.26)",
      };
    case "omnipotent":
      return {
        border: "2px solid rgba(250, 204, 21, 0.9)",
        backgroundColor: "rgba(234, 179, 8, 0.26)",
      };
    case "eat":
      return {
        border: "2px solid rgba(229, 72, 77, 0.95)",
        backgroundColor: "rgba(229, 72, 77, 0.36)",
      };
  }
}

export const ChessBoard: React.FC<ChessBoardProps> = ({
  fen,
  flipped,
  theme,
  interactive,
  lastMove,
  hintMove,
  chaosGrid = null,
  chaosTurn = "w",
  outerPieces = [],
  fxCells = {},
  fxArrows = [],
  reserveOuterSpace = false,
  onMove,
}) => {
  const boardRef = useRef<HTMLDivElement | null>(null);
  const [selectedSq, setSelectedSq] = useState<string | null>(null);
  const [dragState, setDragState] = useState<{
    from: string;
    hoverSq: string;
    piece: PieceCode;
    x: number;
    y: number;
    moved: boolean;
    isTouch: boolean;
  } | null>(null);
  const [pendingPromo, setPendingPromo] = useState<{
    from: string;
    to: string;
    color: "w" | "b";
  } | null>(null);
  const [highlights, setHighlights] = useState<Record<string, boolean>>({});
  const [userArrows, setUserArrows] = useState<ArrowAnnotation[]>([]);
  const rightDragFrom = useRef<string | null>(null);
  const skipNextAnimRef = useRef<boolean>(false);

  const [slideOffsets, setSlideOffsets] = useState<
    Record<string, { dx: number; dy: number; animate: boolean }>
  >({});

  const game = useMemo(() => {
    if (chaosGrid) return null;
    try {
      return new Chess(fen);
    } catch {
      return null;
    }
  }, [fen, chaosGrid]);

  const activeTurn: "w" | "b" = chaosGrid ? chaosTurn : game?.turn() || "w";

  // Slide animation on non-drag moves
  useEffect(() => {
    if (!lastMove) {
      setSlideOffsets({});
      return;
    }
    if (skipNextAnimRef.current) {
      skipNextAnimRef.current = false;
      setSlideOffsets({});
      return;
    }

    const fromPos = sqToVisualCoords(lastMove.from, flipped);
    const toPos = sqToVisualCoords(lastMove.to, flipped);
    const next: Record<string, { dx: number; dy: number; animate: boolean }> = {
      [lastMove.to]: {
        dx: (fromPos.col - toPos.col) * 100,
        dy: (fromPos.row - toPos.row) * 100,
        animate: false,
      },
    };

    const destPiece = chaosGrid ? chaosGrid[lastMove.to] : (() => {
      const p = game?.get(lastMove.to as Square);
      return p ? (`${p.color}${p.type}` as PieceCode) : undefined;
    })();

    if (
      destPiece?.[1] === "k" &&
      Math.abs(FILES.indexOf(lastMove.from[0]) - FILES.indexOf(lastMove.to[0])) === 2
    ) {
      const rank = lastMove.to[1];
      const rookFrom = lastMove.to[0] === "g" ? `h${rank}` : `a${rank}`;
      const rookTo = lastMove.to[0] === "g" ? `f${rank}` : `d${rank}`;
      const rFromPos = sqToVisualCoords(rookFrom, flipped);
      const rToPos = sqToVisualCoords(rookTo, flipped);
      next[rookTo] = {
        dx: (rFromPos.col - rToPos.col) * 100,
        dy: (rFromPos.row - rToPos.row) * 100,
        animate: false,
      };
    }

    setSlideOffsets(next);
    let raf1 = 0;
    let raf2 = 0;
    raf1 = requestAnimationFrame(() => {
      raf2 = requestAnimationFrame(() => {
        setSlideOffsets((prev) => {
          const updated: typeof prev = {};
          for (const key of Object.keys(prev)) {
            updated[key] = { dx: 0, dy: 0, animate: true };
          }
          return updated;
        });
      });
    });

    const cleanup = setTimeout(() => setSlideOffsets({}), 210);
    return () => {
      cancelAnimationFrame(raf1);
      cancelAnimationFrame(raf2);
      clearTimeout(cleanup);
    };
  }, [fen, chaosGrid, lastMove, flipped, game]);

  const chaosMoves = useMemo(() => {
    if (!chaosGrid || !interactive) return [];
    return generateRuleMoves(chaosGrid, activeTurn);
  }, [chaosGrid, activeTurn, interactive]);

  const legalTargets = useMemo(() => {
    const activeSq = dragState?.from || selectedSq;
    const map = new Map<string, boolean>();
    if (!activeSq || !interactive) return map;

    if (chaosGrid) {
      for (const m of chaosMoves) {
        if (m.from === activeSq) {
          map.set(m.to, Boolean(m.captured));
        }
      }
      return map;
    }

    if (game) {
      const moves = game.moves({ square: activeSq as Square, verbose: true });
      for (const m of moves) {
        map.set(m.to, Boolean(m.captured));
      }
    }
    return map;
  }, [dragState?.from, selectedSq, interactive, game, chaosGrid, chaosMoves]);

  const checkedKingSq = useMemo(() => {
    if (chaosGrid || !game || !game.inCheck()) return null;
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
  }, [game, chaosGrid]);

  const squares = useMemo(() => {
    const list: { sq: string; row: number; col: number; isLight: boolean; piece: PieceCode | null }[] = [];
    const grid = game ? game.board() : null;
    for (let vRow = 0; vRow < 8; vRow++) {
      for (let vCol = 0; vCol < 8; vCol++) {
        const boardRow = flipped ? 7 - vRow : vRow;
        const boardCol = flipped ? 7 - vCol : vCol;
        const sq = `${FILES[boardCol]}${8 - boardRow}`;
        let piece: PieceCode | null = null;
        if (chaosGrid) {
          piece = chaosGrid[sq] || null;
        } else if (grid) {
          const cell = grid[boardRow][boardCol];
          piece = cell ? (`${cell.color}${cell.type}` as PieceCode) : null;
        }
        const isLight = (boardRow + boardCol) % 2 === 0;
        list.push({ sq, row: vRow, col: vCol, isLight, piece });
      }
    }
    return list;
  }, [game, chaosGrid, flipped]);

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

  const tryExecuteMove = (from: string, to: string, viaDrag = false) => {
    if (chaosGrid) {
      const matches = chaosMoves.filter((m) => m.from === from && m.to === to);
      if (matches.length === 0) return false;
      if (matches.some((m) => Boolean(m.promo))) {
        setPendingPromo({ from, to, color: activeTurn });
        setSelectedSq(null);
        return true;
      }
      if (viaDrag) skipNextAnimRef.current = true;
      const ok = onMove(from, to);
      if (ok) {
        setSelectedSq(null);
        setHighlights({});
        setUserArrows([]);
      } else if (viaDrag) {
        skipNextAnimRef.current = false;
      }
      return ok;
    }

    if (!game) return false;
    const moves = game.moves({ square: from as Square, verbose: true });
    const match = moves.find((m) => m.to === to);
    if (!match) return false;

    if (match.promotion) {
      setPendingPromo({ from, to, color: activeTurn });
      setSelectedSq(null);
      return true;
    }

    if (viaDrag) skipNextAnimRef.current = true;
    const ok = onMove(from, to);
    if (ok) {
      setSelectedSq(null);
      setHighlights({});
      setUserArrows([]);
    } else if (viaDrag) {
      skipNextAnimRef.current = false;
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

    if (selectedSq && legalTargets.has(sq)) {
      tryExecuteMove(selectedSq, sq, false);
      return;
    }

    if (piece && piece[0] === activeTurn) {
      setSelectedSq(sq);
      setDragState({
        from: sq,
        hoverSq: sq,
        piece,
        x: e.clientX,
        y: e.clientY,
        moved: false,
        isTouch: e.pointerType === "touch",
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
    const touchShift = dragState.isTouch ? -16 : 0;
    const hovered = sqFromClientPoint(e.clientX, e.clientY + touchShift) || dragState.hoverSq;
    setDragState((prev) =>
      prev
        ? {
            ...prev,
            x: e.clientX,
            y: e.clientY,
            hoverSq: hovered,
            moved: prev.moved || dx > 3 || dy > 3,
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
    const touchShift = dragState.isTouch ? -16 : 0;
    const targetSq = sqFromClientPoint(e.clientX, e.clientY + touchShift);
    const fromSq = dragState.from;
    const didMove = dragState.moved;
    setDragState(null);

    if (didMove && targetSq && targetSq !== fromSq) {
      tryExecuteMove(fromSq, targetSq, true);
    }
  };

  const allArrows: ArrowAnnotation[] = useMemo(() => {
    const arr: ArrowAnnotation[] = [...userArrows, ...fxArrows];
    if (hintMove) {
      arr.push({ from: hintMove.from, to: hintMove.to, color: "rgba(129, 182, 76, 0.9)" });
    }
    return arr;
  }, [userArrows, fxArrows, hintMove]);

  const hoverCoords = useMemo(() => {
    if (!dragState) return null;
    return sqToVisualCoords(dragState.hoverSq, flipped);
  }, [dragState, flipped]);

  const isHoverLegal = dragState ? legalTargets.has(dragState.hoverSq) : false;
  const hasOuterPieces = outerPieces.length > 0;
  const showOuterRing = reserveOuterSpace || hasOuterPieces;
  const svgViewBox = showOuterRing ? "-80 -80 960 960" : "0 0 800 800";

  return (
    <div
      className={`relative w-full aspect-square ${
        showOuterRing ? "p-[8.3333%] rounded-lg bg-[#21201d] border border-[#3c3934]" : ""
      }`}
    >
      {/* Subtle Outer Perimeter caption when empty in OneXR mode */}
      {showOuterRing && !hasOuterPieces && (
        <div className="absolute top-1 left-1/2 -translate-x-1/2 text-[10px] font-medium text-[#8a847a] pointer-events-none">
          Outer ring
        </div>
      )}

      {/* Outside-of-the-Chess-Box Reality Manipulation Pieces */}
      {outerPieces.map((op) => {
        const alongPct = `${8.3333 + (op.slot + 0.5) * 10.4167}%`;
        const isBlack = op.piece[0] === "b";
        const posStyle: React.CSSProperties =
          op.edge === "top"
            ? { top: "4.1667%", left: alongPct, transform: "translate(-50%, -50%)" }
            : op.edge === "bottom"
            ? { top: "95.8333%", left: alongPct, transform: "translate(-50%, -50%)" }
            : op.edge === "left"
            ? { left: "4.1667%", top: alongPct, transform: "translate(-50%, -50%)" }
            : { left: "95.8333%", top: alongPct, transform: "translate(-50%, -50%)" };

        return (
          <div
            key={op.id}
            style={posStyle}
            className="absolute z-30 flex flex-col items-center pointer-events-none animate-fadeIn transition-[left,top,transform,opacity] duration-300 ease-[cubic-bezier(0.22,1,0.36,1)]"
          >
            <div
              className={`w-6 h-6 sm:w-8 sm:h-8 rounded-full bg-[#262421] border p-0.5 ${
                isBlack ? "border-[#e59e35]" : "border-[#7c7972]"
              }`}
            >
              <ChessPiece piece={op.piece} />
            </div>
            <span className="text-[8px] font-medium font-mono px-1 rounded bg-[#262421] text-[#dcdad5] border border-white/10 -mt-1 whitespace-nowrap">
              {op.tag}
            </span>
          </div>
        );
      })}

      {/* Full-Wrapper Reality Arrows (cross inside & outside the chess box cleanly) */}
      {allArrows.length > 0 && (
        <svg viewBox={svgViewBox} className="absolute inset-0 w-full h-full pointer-events-none z-20">
          {allArrows.map((a, idx) => {
            const p1 = pointCenter(a.from, flipped);
            const p2 = pointCenter(a.to, flipped);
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

      <div
        ref={boardRef}
        onContextMenu={(e) => e.preventDefault()}
        onPointerMove={handlePointerMove}
        className={`relative w-full h-full aspect-square rounded-[4px] overflow-hidden shadow-xl select-none touch-none ${
          showOuterRing ? "ring-1 ring-[#e59e35]/45" : ""
        }`}
      >
        <div className="grid grid-cols-8 grid-rows-8 w-full h-full">
          {squares.map(({ sq, row, col, isLight, piece }) => {
            const isLast = lastMove && (lastMove.from === sq || lastMove.to === sq);
            const isSelected = selectedSq === sq;
            const isHighlight = Boolean(highlights[sq]);
            const isTarget = legalTargets.has(sq);
            const isCaptureTarget = legalTargets.get(sq) === true;
            const isCheck = checkedKingSq === sq;
            const isBeingDragged = dragState?.moved && dragState.from === sq;
            const isHoveredTarget = dragState && dragState.hoverSq === sq && dragState.from !== sq;
            const slide = slideOffsets[sq];
            const fx = fxCells[sq];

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
                {fx && (
                  <div
                    className="absolute inset-0 pointer-events-none z-10"
                    style={fxCellStyle(fx)}
                  />
                )}

                {isHighlight && (
                  <div
                    className="absolute inset-0 pointer-events-none"
                    style={{ backgroundColor: "rgba(235, 97, 80, 0.72)" }}
                  />
                )}

                {isHoveredTarget && (
                  <div
                    className="absolute inset-0 pointer-events-none z-10"
                    style={{
                      boxShadow: isHoverLegal
                        ? "inset 0 0 0 4px rgba(255, 255, 255, 0.88)"
                        : "inset 0 0 0 3px rgba(255, 255, 255, 0.45)",
                    }}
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

                {piece && (
                  <div
                    className="w-[86%] h-[86%]"
                    style={{
                      opacity: isBeingDragged ? 0.25 : 1,
                      transform: slide ? `translate(${slide.dx}%, ${slide.dy}%)` : "translate(0%, 0%)",
                      transition: slide?.animate
                        ? "transform 165ms cubic-bezier(0.22, 1, 0.36, 1)"
                        : "none",
                      zIndex: slide ? 15 : 5,
                    }}
                  >
                    <ChessPiece piece={piece} />
                  </div>
                )}

                {isTarget && !isCaptureTarget && (
                  <div className="absolute w-[28%] h-[28%] rounded-full bg-black/22 pointer-events-none z-10" />
                )}

                {isTarget && isCaptureTarget && (
                  <div className="absolute inset-[6%] rounded-full border-[5px] sm:border-[6px] border-black/22 pointer-events-none z-10" />
                )}
              </div>
            );
          })}
        </div>

        {/* Floating Cue #2: Circular Target Halo */}
        {dragState && hoverCoords && (
          <div
            className="absolute pointer-events-none z-[25] rounded-full transition-[left,top,border-color] duration-75 ease-out"
            style={{
              width: "26%",
              height: "26%",
              left: `${(hoverCoords.col + 0.5) * 12.5}%`,
              top: `${(hoverCoords.row + 0.5) * 12.5}%`,
              transform: "translate(-50%, -50%)",
              background: isHoverLegal
                ? "radial-gradient(circle, rgba(129, 182, 76, 0.34) 0%, rgba(129, 182, 76, 0.14) 60%, rgba(129,182,76,0) 75%)"
                : "radial-gradient(circle, rgba(255, 255, 255, 0.26) 0%, rgba(255, 255, 255, 0.10) 60%, rgba(255,255,255,0) 75%)",
              border: isHoverLegal ? "2px solid rgba(129, 182, 76, 0.45)" : "2px solid rgba(255,255,255,0.22)",
            }}
          />
        )}

        {/* Floating Cue #1: Lifted Floating Piece */}
        {dragState && (
          <div
            className="fixed z-50 pointer-events-none"
            style={{
              left: dragState.x,
              top: dragState.y + (dragState.isTouch ? -24 : 0),
              width: boardRef.current ? (boardRef.current.clientWidth / 8) * 1.28 : 72,
              height: boardRef.current ? (boardRef.current.clientWidth / 8) * 1.28 : 72,
              transform: "translate(-50%, -55%)",
              filter: "drop-shadow(0 12px 18px rgba(0,0,0,0.52))",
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
    </div>
  );
};
