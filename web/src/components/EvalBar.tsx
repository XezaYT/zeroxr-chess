"use client";

import React from "react";

interface EvalBarProps {
  whiteCp: number;
  whiteMate: number | null;
  flipped: boolean;
}

export const EvalBar: React.FC<EvalBarProps> = ({ whiteCp, whiteMate, flipped }) => {
  let whitePct = 50;
  let label = "0.0";

  if (whiteMate !== null) {
    whitePct = whiteMate > 0 ? 100 : 0;
    label = `M${Math.abs(whiteMate)}`;
  } else {
    const winProb = 1 / (1 + Math.exp(-whiteCp / 350));
    whitePct = Math.max(4, Math.min(96, winProb * 100));
    const pawns = whiteCp / 100;
    label = pawns >= 0 ? `+${pawns.toFixed(1)}` : pawns.toFixed(1);
    if (Math.abs(pawns) < 0.05) label = "0.0";
  }

  const whiteAhead = whiteMate !== null ? whiteMate > 0 : whiteCp >= 0;
  // Normal orientation: White bar fills from bottom, Black fills top
  // Flipped orientation: White bar fills from top, Black fills bottom
  const blackPct = 100 - whitePct;

  return (
    <div
      className="relative w-6 sm:w-7 rounded-[4px] overflow-hidden border border-[#22201d] bg-[#21201d] select-none shrink-0 flex flex-col justify-between"
      style={{ height: "100%" }}
      title={`Evaluation: ${label}`}
    >
      <div
        className="w-full transition-[height] duration-300 ease-out"
        style={{
          height: `${flipped ? whitePct : blackPct}%`,
          backgroundColor: flipped ? "#f0efe9" : "#3a3834",
        }}
      />
      <div
        className="w-full transition-[height] duration-300 ease-out"
        style={{
          height: `${flipped ? blackPct : whitePct}%`,
          backgroundColor: flipped ? "#3a3834" : "#f0efe9",
        }}
      />
      <span
        className="absolute left-0 right-0 text-center font-semibold tabular-nums leading-none pointer-events-none"
        style={{
          fontSize: "9px",
          top: (flipped ? whiteAhead : !whiteAhead) ? "6px" : "auto",
          bottom: (flipped ? !whiteAhead : whiteAhead) ? "6px" : "auto",
          color: whiteAhead ? "#262421" : "#f0efe9",
        }}
      >
        {label}
      </span>
    </div>
  );
};
