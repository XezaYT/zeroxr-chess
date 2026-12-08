"use client";

import React from "react";
import { User } from "lucide-react";
import { ChessPiece, PieceCode } from "./ChessPiece";

interface PlayerStripProps {
  name: string;
  rating?: number;
  badge?: string;
  isBot?: boolean;
  avatarIcon?: React.ReactNode;
  avatarBg?: string;
  thinking?: boolean;
  banter?: string;
  capturedPieces: PieceCode[];
  materialAdv: number;
  clockSeconds: number | null;
  isClockActive: boolean;
  isWhiteSide: boolean;
}

function formatClock(sec: number): string {
  const s = Math.max(0, Math.floor(sec));
  const m = Math.floor(s / 60);
  const rem = s % 60;
  return `${m}:${rem.toString().padStart(2, "0")}`;
}

export const PlayerStrip: React.FC<PlayerStripProps> = ({
  name,
  rating,
  badge,
  isBot,
  avatarIcon,
  avatarBg = "#34312d",
  thinking,
  banter,
  capturedPieces,
  materialAdv,
  clockSeconds,
  isClockActive,
  isWhiteSide,
}) => {
  return (
    <div className="flex flex-col gap-1 w-full">
      {isBot && banter && (
        <div className="hidden sm:flex items-center gap-2 ml-12 animate-fadeIn">
          <div className="relative bg-[#383632] text-[#e6e4df] text-xs px-3 py-1 rounded-lg border border-white/10 max-w-full">
            <span className="absolute -bottom-1.5 left-3 w-2.5 h-2.5 bg-[#383632] border-r border-b border-white/10 rotate-45" />
            <span className="relative z-10">{banter}</span>
          </div>
        </div>
      )}

      <div className="flex items-center justify-between gap-2 py-1">
        <div className="flex items-center gap-2 min-w-0">
          <div
            className="w-8 h-8 sm:w-10 sm:h-10 rounded-md flex items-center justify-center shrink-0 border border-white/10 relative text-[#e6e4df]"
            style={{ backgroundColor: avatarBg }}
          >
            {avatarIcon ?? <User className="w-4 h-4 text-[#b3b0aa]" strokeWidth={1.6} />}
            {thinking && (
              <span className="absolute -top-1 -right-1 w-2.5 h-2.5 rounded-full bg-[#81b64c] ring-2 ring-[#302e2b]" />
            )}
          </div>

          <div className="flex flex-col min-w-0">
            <div className="flex items-center gap-2 min-w-0">
              <span className="font-semibold text-xs sm:text-sm text-[#f3f2ef] truncate">
                {name}
              </span>
              {rating ? (
                <span className="text-xs font-medium text-[#b3b0aa] tabular-nums">({rating})</span>
              ) : null}
              {badge && (
                <span className="text-[11px] font-medium px-1.5 py-0.5 rounded bg-[#262421] text-[#b3b0aa] border border-white/10">
                  {badge}
                </span>
              )}
              {thinking && (
                <span className="text-[11px] font-medium text-[#81b64c]">Thinking</span>
              )}
            </div>

            {isBot && banter && (
              <div className="sm:hidden text-[11px] text-[#b3b0aa] truncate leading-tight">
                {banter}
              </div>
            )}

            <div className="flex items-center gap-1 min-h-[16px]">
              <div className="flex items-center -space-x-1.5">
                {capturedPieces.map((cp, idx) => (
                  <div key={`${cp}-${idx}`} className="w-3.5 h-3.5 sm:w-4 sm:h-4 opacity-90">
                    <ChessPiece piece={cp} />
                  </div>
                ))}
              </div>
              {materialAdv > 0 && (
                <span className="text-[11px] font-medium text-[#c2bfba] tabular-nums ml-1">
                  +{materialAdv}
                </span>
              )}
            </div>
          </div>
        </div>

        {clockSeconds !== null && (
          <div
            className={`px-3 py-1 rounded-[5px] font-mono font-semibold text-sm sm:text-lg tabular-nums shrink-0 border transition-colors ${
              isClockActive
                ? isWhiteSide
                  ? "bg-[#f4f3ef] text-[#22201d] border-white"
                  : "bg-[#22201d] text-[#f4f3ef] border-[#81b64c]"
                : "bg-[#262421] text-[#8b8882] border-[#383530]"
            } ${isClockActive && clockSeconds <= 15 ? "!bg-[#7f1d1d] !text-white !border-[#ef4444]" : ""}`}
          >
            {formatClock(clockSeconds)}
          </div>
        )}
      </div>
    </div>
  );
};
