"use client";

import React, { useCallback, useEffect, useMemo, useRef, useState } from "react";
import { Chess, Square } from "chess.js";
import {
  Bot,
  Check,
  ChevronFirst,
  ChevronLast,
  ChevronLeft,
  ChevronRight,
  Cloud,
  Copy,
  Cpu,
  Crown,
  Download,
  Flag,
  Handshake,
  Lightbulb,
  List,
  Orbit,
  Palette,
  Play,
  RefreshCw,
  RotateCcw,
  Settings,
  Shuffle,
  Skull,
  SlidersHorizontal,
  Swords,
  Trophy,
  Undo2,
  User,
  Users,
  Volume2,
  VolumeX,
  X,
  Zap,
} from "lucide-react";
import { ChessBoard } from "@/components/ChessBoard";
import { EvalBar } from "@/components/EvalBar";
import { PlayerStrip } from "@/components/PlayerStrip";
import { ChessPiece, PieceCode } from "@/components/ChessPiece";
import {
  BOARD_THEMES,
  BOTS,
  BotIconKind,
  BotProfile,
  TIME_CONTROLS,
  TimeControl,
} from "@/lib/bots";

function renderBotIcon(kind: BotIconKind, accent: string) {
  switch (kind) {
    case "bot":
      return <Bot className="w-5 h-5" style={{ color: accent }} strokeWidth={1.6} />;
    case "knight":
      return <ChessPiece piece="wn" className="w-6 h-6" />;
    case "rook":
      return <ChessPiece piece="br" className="w-6 h-6" />;
    case "bolt":
      return <Zap className="w-5 h-5" style={{ color: accent }} strokeWidth={1.6} />;
    case "skull":
      return <Skull className="w-5 h-5" style={{ color: accent }} strokeWidth={1.6} />;
    case "orbit":
      return <Orbit className="w-5 h-5" style={{ color: accent }} strokeWidth={1.6} />;
  }
}
import {
  EngineBackendMode,
  EngineSearchResult,
  WasmStatus,
  engineClient,
} from "@/lib/engineClient";
import {
  BoardGrid,
  FxArrow,
  FxKind,
  ONEXR_STAGES,
  OuterPiece,
  applySimpleMoveToGrid,
  fenToGrid,
  generateRuleMoves,
  gridToPlacement,
  runOneXRTurn,
  tryGridToStandardFen,
} from "@/lib/onexr";
import { playChessSound, warmupChessSounds } from "@/lib/sound";

const START_FEN = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";
const PIECE_VALUES: Record<string, number> = { p: 1, n: 3, b: 3, r: 5, q: 9, k: 0 };
const PIECE_ORDER = ["q", "r", "b", "n", "p"] as const;

type GameOverReason =
  | { winner: "white" | "black" | "draw"; title: string; subtitle: string }
  | null;

type ActiveTab = "play" | "bots" | "hosting";

interface ChaosSnapshot {
  grid: BoardGrid;
  outer: OuterPiece[];
  fxCells: Record<string, FxKind>;
  fxArrows: FxArrow[];
  turn: "w" | "b";
  stage: number;
}

function computeMaterialFromPlacement(placement: string) {
  const counts: Record<string, number> = {
    wp: 0,
    wn: 0,
    wb: 0,
    wr: 0,
    wq: 0,
    bp: 0,
    bn: 0,
    bb: 0,
    br: 0,
    bq: 0,
  };
  const startCounts: Record<string, number> = { p: 8, n: 2, b: 2, r: 2, q: 1 };

  let wMat = 0;
  let bMat = 0;

  for (const ch of placement) {
    if (ch === "/" || (ch >= "1" && ch <= "8")) continue;
    const isUpper = ch >= "A" && ch <= "Z";
    const c = isUpper ? "w" : "b";
    const t = ch.toLowerCase();
    const key = `${c}${t}`;
    if (key in counts) counts[key]++;
    if (isUpper) wMat += PIECE_VALUES[t] || 0;
    else bMat += PIECE_VALUES[t] || 0;
  }

  const capturedByWhite: PieceCode[] = [];
  const capturedByBlack: PieceCode[] = [];
  for (const t of PIECE_ORDER) {
    const missB = Math.max(0, startCounts[t] - counts[`b${t}`]);
    for (let i = 0; i < missB; i++) capturedByWhite.push(`b${t}` as PieceCode);
    const missW = Math.max(0, startCounts[t] - counts[`w${t}`]);
    for (let i = 0; i < missW; i++) capturedByBlack.push(`w${t}` as PieceCode);
  }

  return {
    capturedByWhite,
    capturedByBlack,
    whiteAdv: Math.max(0, wMat - bMat),
    blackAdv: Math.max(0, bMat - wMat),
  };
}

function pickRandom(arr: string[]): string {
  return arr[Math.floor(Math.random() * arr.length)] || "";
}

export default function ZeroXRChessPage() {
  const [activeTab, setActiveTab] = useState<ActiveTab>("play");
  const [mobileSheetOpen, setMobileSheetOpen] = useState<boolean>(false);
  const [selectedBot, setSelectedBot] = useState<BotProfile>(BOTS[3]);
  const [playMode, setPlayMode] = useState<"bot" | "local">("bot");
  const [playerColorPref, setPlayerColorPref] = useState<"w" | "b" | "random">("w");
  const [playerColor, setPlayerColor] = useState<"w" | "b">("w");
  const [flipped, setFlipped] = useState(false);
  const [timeControl, setTimeControl] = useState<TimeControl>(TIME_CONTROLS[2]);
  const [movetimeMs, setMovetimeMs] = useState<number>(750);
  const [themeId, setThemeId] = useState<string>("green");
  const [soundEnabled, setSoundEnabled] = useState<boolean>(true);
  const [showEvalBar, setShowEvalBar] = useState<boolean>(true);

  // OneXR Chaos Mode settings
  const [oneXRForcedStage, setOneXRForcedStage] = useState<number | null>(null);
  const [chaosHistory, setChaosHistory] = useState<ChaosSnapshot[]>([
    {
      grid: fenToGrid(START_FEN),
      outer: [],
      fxCells: {},
      fxArrows: [],
      turn: "w",
      stage: 1,
    },
  ]);

  // Engine & hosting state
  const [backendMode, setBackendMode] = useState<EngineBackendMode>("auto");
  const [customCloudUrl, setCustomCloudUrl] = useState<string>("");
  const [cloudStatus, setCloudStatus] = useState<{
    checked: boolean;
    ok: boolean;
    engine?: string;
    threads?: number;
    hasEnvUrl?: boolean;
  }>({ checked: false, ok: false });
  const [wasmStatus, setWasmStatus] = useState<WasmStatus>({
    status: "idle",
    message: "Loading WASM...",
  });
  const [lastEngineInfo, setLastEngineInfo] = useState<EngineSearchResult | null>(null);

  // Live chess game state
  const [gameStarted, setGameStarted] = useState<boolean>(false);
  const [fens, setFens] = useState<string[]>([START_FEN]);
  const [sanMoves, setSanMoves] = useState<string[]>([]);
  const [uciMoves, setUciMoves] = useState<string[]>([]);
  const [moveBounds, setMoveBounds] = useState<{ from: string; to: string }[]>([]);
  const [viewPly, setViewPly] = useState<number>(0);

  const [whiteClock, setWhiteClock] = useState<number | null>(300);
  const [blackClock, setBlackClock] = useState<number | null>(300);
  const [whiteCp, setWhiteCp] = useState<number>(15);
  const [whiteMate, setWhiteMate] = useState<number | null>(null);
  const [botThinking, setBotThinking] = useState<boolean>(false);
  const [hintLoading, setHintLoading] = useState<boolean>(false);
  const [hintMove, setHintMove] = useState<{ from: string; to: string } | null>(null);
  const [banter, setBanter] = useState<string>(BOTS[3].banter.start[0]);
  const [gameOver, setGameOver] = useState<GameOverReason>(null);
  const [copiedFlag, setCopiedFlag] = useState<string | null>(null);

  const searchEpochRef = useRef<number>(0);
  const movesEndRef = useRef<HTMLDivElement | null>(null);
  const mobileTickerEndRef = useRef<HTMLSpanElement | null>(null);

  const isOneXR = playMode === "bot" && selectedBot.id === "onexr";

  const theme = useMemo(
    () => BOARD_THEMES.find((t) => t.id === themeId) || BOARD_THEMES[0],
    [themeId]
  );

  // Standard Chess state
  const liveFen = fens[fens.length - 1];
  const displayedFen = fens[viewPly] ?? liveFen;
  const displayedLastMove = viewPly > 0 ? moveBounds[viewPly - 1] ?? null : null;

  const liveChaosSnap = chaosHistory[chaosHistory.length - 1];
  const displayedChaosSnap = chaosHistory[viewPly] ?? liveChaosSnap;

  const liveTurn: "w" | "b" = useMemo(() => {
    if (isOneXR) return liveChaosSnap.turn;
    try {
      return new Chess(liveFen).turn();
    } catch {
      return "w";
    }
  }, [isOneXR, liveChaosSnap.turn, liveFen]);

  const isPlayerTurn =
    gameStarted &&
    !gameOver &&
    viewPly === sanMoves.length &&
    (playMode === "local" || liveTurn === playerColor);

  useEffect(() => {
    const savedUrl = window.localStorage.getItem("zeroxr_cloud_url") || "";
    const savedMode =
      (window.localStorage.getItem("zeroxr_backend_mode") as EngineBackendMode) || "auto";
    if (savedUrl) setCustomCloudUrl(savedUrl);
    if (savedMode) setBackendMode(savedMode);

    const unsub = engineClient.onWasmStatus(setWasmStatus);
    engineClient.warmupWasm();
    warmupChessSounds();
    return () => {
      unsub();
    };
  }, []);

  const checkCloudHealth = useCallback(
    async (urlOverride?: string) => {
      const urlToUse = urlOverride !== undefined ? urlOverride : customCloudUrl;
      try {
        const qs = urlToUse.trim() ? `?url=${encodeURIComponent(urlToUse.trim())}` : "";
        const res = await fetch(`/api/health${qs}`);
        const data = await res.json();
        setCloudStatus({
          checked: true,
          ok: Boolean(data.ok),
          engine: data.engine,
          threads: data.threads,
          hasEnvUrl: Boolean(data.hasEnvUrl),
        });
      } catch {
        setCloudStatus({ checked: true, ok: false });
      }
    },
    [customCloudUrl]
  );

  useEffect(() => {
    checkCloudHealth();
  }, [checkCloudHealth]);

  useEffect(() => {
    movesEndRef.current?.scrollIntoView({ behavior: "smooth", block: "nearest" });
    mobileTickerEndRef.current?.scrollIntoView({ behavior: "smooth", inline: "end", block: "nearest" });
  }, [sanMoves.length]);

  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      if (e.target instanceof HTMLInputElement || e.target instanceof HTMLTextAreaElement) return;
      if (e.key === "ArrowLeft") setViewPly((v) => Math.max(0, v - 1));
      else if (e.key === "ArrowRight") setViewPly((v) => Math.min(sanMoves.length, v + 1));
      else if (e.key === "Home") setViewPly(0);
      else if (e.key === "End") setViewPly(sanMoves.length);
    };
    window.addEventListener("keydown", onKey);
    return () => window.removeEventListener("keydown", onKey);
  }, [sanMoves.length]);

  const checkTerminal = useCallback(
    (chess: Chess, justMovedColor: "w" | "b", isLocal: boolean, bot: BotProfile, pCol: "w" | "b") => {
      if (chess.isCheckmate()) {
        const winner = justMovedColor === "w" ? "white" : "black";
        const winnerName = isLocal
          ? winner === "white"
            ? "White"
            : "Black"
          : winner === (pCol === "w" ? "white" : "black")
          ? "You"
          : bot.name;
        playChessSound("gameEnd", soundEnabled);
        setBanter(pickRandom(bot.banter.mate));
        setGameOver({
          winner,
          title: `${winnerName} won`,
          subtitle: "by checkmate",
        });
        return true;
      }
      if (chess.isDraw()) {
        let subtitle = "by agreement or rule";
        if (chess.isStalemate()) subtitle = "by stalemate";
        else if (chess.isThreefoldRepetition()) subtitle = "by repetition";
        else if (chess.isInsufficientMaterial()) subtitle = "by insufficient material";
        playChessSound("gameEnd", soundEnabled);
        setGameOver({
          winner: "draw",
          title: "Draw",
          subtitle,
        });
        return true;
      }
      return false;
    },
    [soundEnabled]
  );

  useEffect(() => {
    if (!gameStarted || gameOver || timeControl.baseSeconds === 0) return;
    const interval = setInterval(() => {
      if (liveTurn === "w") {
        setWhiteClock((prev) => {
          if (prev === null) return null;
          if (prev <= 1) {
            setGameOver({
              winner: "black",
              title:
                playMode === "bot" && playerColor === "b"
                  ? "You won"
                  : `${playMode === "bot" ? selectedBot.name : "Black"} won`,
              subtitle: "on time",
            });
            playChessSound("gameEnd", soundEnabled);
            return 0;
          }
          return prev - 1;
        });
      } else {
        setBlackClock((prev) => {
          if (prev === null) return null;
          if (prev <= 1) {
            setGameOver({
              winner: "white",
              title:
                playMode === "bot" && playerColor === "w"
                  ? "You won"
                  : `${playMode === "bot" ? selectedBot.name : "White"} won`,
              subtitle: "on time",
            });
            playChessSound("gameEnd", soundEnabled);
            return 0;
          }
          return prev - 1;
        });
      }
    }, 1000);
    return () => clearInterval(interval);
  }, [gameStarted, gameOver, liveTurn, timeControl.baseSeconds, playMode, playerColor, selectedBot.name, soundEnabled]);

  const applyStandardMove = useCallback(
    (from: string, to: string, promo?: "q" | "r" | "b" | "n") => {
      const chess = new Chess(fens[fens.length - 1]);
      let move;
      try {
        move = chess.move({ from: from as Square, to: to as Square, promotion: promo });
      } catch {
        return false;
      }
      if (!move) return false;

      const uciStr = `${move.from}${move.to}${move.promotion || ""}`;
      const newFen = chess.fen();
      const movedColor = move.color;

      if (timeControl.incSeconds > 0 && timeControl.baseSeconds > 0) {
        if (movedColor === "w") setWhiteClock((c) => (c !== null ? c + timeControl.incSeconds : null));
        else setBlackClock((c) => (c !== null ? c + timeControl.incSeconds : null));
      }

      if (chess.inCheck()) playChessSound("check", soundEnabled);
      else if (move.flags.includes("k") || move.flags.includes("q")) playChessSound("castle", soundEnabled);
      else if (move.promotion) playChessSound("promote", soundEnabled);
      else if (move.captured) playChessSound("capture", soundEnabled);
      else playChessSound("move", soundEnabled);

      const nextFens = [...fens, newFen];
      const nextSans = [...sanMoves, move.san];
      const nextUcis = [...uciMoves, uciStr];
      const nextBounds = [...moveBounds, { from: move.from, to: move.to }];

      setFens(nextFens);
      setSanMoves(nextSans);
      setUciMoves(nextUcis);
      setMoveBounds(nextBounds);
      setViewPly(nextSans.length);
      setHintMove(null);

      checkTerminal(chess, movedColor, playMode === "local", selectedBot, playerColor);
      return true;
    },
    [
      fens,
      sanMoves,
      uciMoves,
      moveBounds,
      timeControl,
      soundEnabled,
      checkTerminal,
      playMode,
      selectedBot,
      playerColor,
    ]
  );

  // Trigger Bot / OneXR Turn automatically
  useEffect(() => {
    if (!gameStarted || gameOver || playMode !== "bot") return;
    if (liveTurn === playerColor) return;

    const myEpoch = ++searchEpochRef.current;
    setBotThinking(true);

    if (isOneXR) {
      // OneXR 10-Stage Reality-Breaking Turn
      (async () => {
        try {
          await new Promise((r) => setTimeout(r, 280));
          if (myEpoch !== searchEpochRef.current) return;

          const currentSnap = chaosHistory[chaosHistory.length - 1];
          const res = await runOneXRTurn({
            grid: currentSnap.grid,
            outerPieces: currentSnap.outer,
            ply: sanMoves.length,
            forcedStage: oneXRForcedStage,
            askZeroXR: async (fen, skill) => {
              const eRes = await engineClient.search({
                fen,
                movetime: Math.min(movetimeMs, 450),
                skill,
                contempt: 25,
                mode: backendMode,
                customUrl: customCloudUrl,
                cloudAvailable: cloudStatus.ok,
              });
              return eRes.bestmove;
            },
          });

          if (myEpoch !== searchEpochRef.current) return;

          const nextSnap: ChaosSnapshot = {
            grid: res.nextGrid,
            outer: res.outerPieces,
            fxCells: res.fxCells,
            fxArrows: res.fxArrows,
            turn: "w",
            stage: res.stageUsed,
          };

          const nextChaos = [...chaosHistory, nextSnap];
          const nextSans = [...sanMoves, res.moveNotation];
          const nextBounds = [...moveBounds, res.lastMove || { from: "e8", to: "e8" }];

          setChaosHistory(nextChaos);
          setSanMoves(nextSans);
          setMoveBounds(nextBounds);
          setViewPly(nextSans.length);
          setWhiteCp(res.whiteEvalCp);
          setWhiteMate(res.kingEaten ? -1 : null);
          setBanter(res.banter);
          setHintMove(null);

          if (res.kingEaten || !Object.values(res.nextGrid).some((p) => p === "wk")) {
            playChessSound("gameEnd", soundEnabled);
            setGameOver({
              winner: "black",
              title: "OneXR 9999 won",
              subtitle:
                res.stageUsed === 9
                  ? "Stage 9: devoured your king in the opening"
                  : "Reality collapse: your king was removed",
            });
          } else if (generateRuleMoves(res.nextGrid, "w").length === 0) {
            playChessSound("gameEnd", soundEnabled);
            setGameOver({
              winner: "black",
              title: "OneXR 9999 won",
              subtitle: `Stage ${res.stageUsed}: no legal White moves remain`,
            });
          } else if (res.stageUsed >= 7) {
            playChessSound("promote", soundEnabled);
          } else if (res.stageUsed >= 4) {
            playChessSound("check", soundEnabled);
          } else {
            playChessSound("move", soundEnabled);
          }
        } catch (err) {
          if (myEpoch === searchEpochRef.current) {
            setBanter(err instanceof Error ? `OneXR glitch: ${err.message}` : "OneXR rift error");
          }
        } finally {
          if (myEpoch === searchEpochRef.current) {
            setBotThinking(false);
          }
        }
      })();
      return;
    }

    // Standard ZeroXR UCI Turn
    (async () => {
      try {
        const res = await engineClient.search({
          fen: liveFen,
          moves: uciMoves,
          movetime: movetimeMs,
          skill: selectedBot.skill,
          contempt: selectedBot.contempt,
          mode: backendMode,
          customUrl: customCloudUrl,
          cloudAvailable: cloudStatus.ok,
        });

        if (myEpoch !== searchEpochRef.current) return;
        setLastEngineInfo(res);
        setWhiteCp(res.whiteEvalCp);
        setWhiteMate(res.whiteMate);

        const bm = res.bestmove;
        if (!bm || bm === "0000" || bm.length < 4) {
          setBotThinking(false);
          return;
        }
        const from = bm.slice(0, 2);
        const to = bm.slice(2, 4);
        const promo = bm.length > 4 ? (bm[4] as "q" | "r" | "b" | "n") : undefined;

        const ok = applyStandardMove(from, to, promo);
        if (ok) {
          const botAhead = playerColor === "w" ? res.whiteEvalCp < -140 : res.whiteEvalCp > 140;
          const botBehind = playerColor === "w" ? res.whiteEvalCp > 140 : res.whiteEvalCp < -140;
          if (botAhead) setBanter(pickRandom(selectedBot.banter.winning));
          else if (botBehind) setBanter(pickRandom(selectedBot.banter.losing));
        }
      } catch (err) {
        if (myEpoch === searchEpochRef.current) {
          setBanter(err instanceof Error ? `Engine error: ${err.message}` : "Engine offline");
        }
      } finally {
        if (myEpoch === searchEpochRef.current) {
          setBotThinking(false);
        }
      }
    })();
  }, [
    gameStarted,
    gameOver,
    playMode,
    isOneXR,
    liveTurn,
    playerColor,
    liveFen,
    uciMoves,
    chaosHistory,
    sanMoves,
    moveBounds,
    oneXRForcedStage,
    movetimeMs,
    selectedBot,
    backendMode,
    customCloudUrl,
    cloudStatus.ok,
    applyStandardMove,
    soundEnabled,
  ]);

  const startNewGame = (botOverride?: BotProfile) => {
    const bot = botOverride || selectedBot;
    if (botOverride) {
      setSelectedBot(botOverride);
      setMovetimeMs(botOverride.defaultMovetime);
    }

    searchEpochRef.current++;
    const resolvedColor: "w" | "b" =
      bot.id === "onexr"
        ? "w"
        : playerColorPref === "random"
        ? Math.random() < 0.5
          ? "w"
          : "b"
        : playerColorPref;

    setPlayerColor(resolvedColor);
    setFlipped(playMode === "bot" && resolvedColor === "b");
    setFens([START_FEN]);
    setChaosHistory([
      {
        grid: fenToGrid(START_FEN),
        outer: [],
        fxCells: {},
        fxArrows: [],
        turn: "w",
        stage: oneXRForcedStage ?? 1,
      },
    ]);
    setSanMoves([]);
    setUciMoves([]);
    setMoveBounds([]);
    setViewPly(0);
    setHintMove(null);
    setBotThinking(false);
    setGameOver(null);
    setWhiteCp(15);
    setWhiteMate(null);
    setLastEngineInfo(null);
    setBanter(pickRandom(bot.banter.start));

    const sec = timeControl.baseSeconds > 0 ? timeControl.baseSeconds : null;
    setWhiteClock(sec);
    setBlackClock(sec);
    setGameStarted(true);
    setActiveTab("play");
    setMobileSheetOpen(false);
    playChessSound("move", soundEnabled);
  };

  const handlePlayerMove = (from: string, to: string, promo?: "q" | "r" | "b" | "n") => {
    if (!isPlayerTurn) return false;

    if (isOneXR) {
      const snap = chaosHistory[chaosHistory.length - 1];
      const legal = generateRuleMoves(snap.grid, "w").find(
        (m) => m.from === from && m.to === to && (!promo || m.promo === promo)
      );
      if (!legal) return false;

      const nextGrid = applySimpleMoveToGrid(snap.grid, { ...legal, promo });
      const wasCap = Boolean(snap.grid[to]);
      playChessSound(wasCap ? "capture" : "move", soundEnabled);

      const bKingsLeft = Object.values(nextGrid).filter((p) => p === "bk").length;
      const sanLabel = `${from}${wasCap ? "x" : ""}${to}${promo ? `=${promo.toUpperCase()}` : ""}`;

      const nextSnap: ChaosSnapshot = {
        grid: nextGrid,
        outer: snap.outer,
        fxCells: {},
        fxArrows: [],
        turn: bKingsLeft === 0 ? "w" : "b",
        stage: snap.stage,
      };
      const nextChaos = [...chaosHistory, nextSnap];
      const nextSans = [...sanMoves, sanLabel];
      const nextBounds = [...moveBounds, { from, to }];

      setChaosHistory(nextChaos);
      setSanMoves(nextSans);
      setMoveBounds(nextBounds);
      setViewPly(nextSans.length);
      setHintMove(null);

      if (bKingsLeft === 0) {
        playChessSound("gameEnd", soundEnabled);
        setGameOver({
          winner: "white",
          title: "You defeated OneXR 9999",
          subtitle: "Captured every OneXR king on the board",
        });
      }
      return true;
    }

    return applyStandardMove(from, to, promo);
  };

  const handleTakeback = () => {
    if (sanMoves.length === 0) return;
    searchEpochRef.current++;
    setBotThinking(false);
    setGameOver(null);
    setHintMove(null);

    const dropCount = playMode === "bot" && liveTurn === playerColor && sanMoves.length >= 2 ? 2 : 1;
    const keepLen = Math.max(0, sanMoves.length - dropCount);
    if (isOneXR) {
      setChaosHistory((prev) => prev.slice(0, keepLen + 1));
    } else {
      setFens((prev) => prev.slice(0, keepLen + 1));
      setUciMoves((prev) => prev.slice(0, keepLen));
    }
    setSanMoves((prev) => prev.slice(0, keepLen));
    setMoveBounds((prev) => prev.slice(0, keepLen));
    setViewPly(keepLen);
  };

  const handleHint = async () => {
    if (hintLoading || gameOver) return;
    setHintLoading(true);
    try {
      if (isOneXR) {
        const stdFen = tryGridToStandardFen(liveChaosSnap.grid, liveChaosSnap.turn);
        if (stdFen) {
          const res = await engineClient.search({
            fen: stdFen,
            movetime: 400,
            skill: 20,
            contempt: 25,
            mode: backendMode,
            customUrl: customCloudUrl,
            cloudAvailable: cloudStatus.ok,
          });
          setWhiteCp(res.whiteEvalCp);
          setWhiteMate(res.whiteMate);
          if (res.bestmove && res.bestmove.length >= 4 && res.bestmove !== "0000") {
            setHintMove({ from: res.bestmove.slice(0, 2), to: res.bestmove.slice(2, 4) });
          }
        } else {
          // Rule-breaking board fallback hint (picks highest-value capture or active advance)
          const moves = generateRuleMoves(liveChaosSnap.grid, "w");
          if (moves.length > 0) {
            moves.sort((a, b) => (PIECE_VALUES[b.captured?.[1] || ""] || 0) - (PIECE_VALUES[a.captured?.[1] || ""] || 0));
            setHintMove({ from: moves[0].from, to: moves[0].to });
          }
        }
        return;
      }

      const res = await engineClient.search({
        fen: liveFen,
        moves: uciMoves,
        movetime: 450,
        skill: 20,
        contempt: 25,
        mode: backendMode,
        customUrl: customCloudUrl,
        cloudAvailable: cloudStatus.ok,
      });
      setWhiteCp(res.whiteEvalCp);
      setWhiteMate(res.whiteMate);
      setLastEngineInfo(res);
      if (res.bestmove && res.bestmove.length >= 4 && res.bestmove !== "0000") {
        setHintMove({ from: res.bestmove.slice(0, 2), to: res.bestmove.slice(2, 4) });
      }
    } finally {
      setHintLoading(false);
    }
  };

  const handleResign = () => {
    if (!gameStarted || gameOver) return;
    searchEpochRef.current++;
    setBotThinking(false);
    setMobileSheetOpen(false);
    playChessSound("gameEnd", soundEnabled);
    setGameOver({
      winner: playerColor === "w" ? "black" : "white",
      title: `${selectedBot.name} won`,
      subtitle: "by resignation",
    });
  };

  const copyText = async (label: string, text: string) => {
    try {
      await navigator.clipboard.writeText(text);
      setCopiedFlag(label);
      setTimeout(() => setCopiedFlag(null), 1800);
    } catch {
      // ignore clipboard errors
    }
  };

  const buildPgn = () => {
    const pairs: string[] = [];
    for (let i = 0; i < sanMoves.length; i += 2) {
      const num = i / 2 + 1;
      const w = sanMoves[i];
      const b = sanMoves[i + 1] ? ` ${sanMoves[i + 1]}` : "";
      pairs.push(`${num}. ${w}${b}`);
    }
    const headers = [
      `[Event "ZeroXR Chess Match"]`,
      `[White "${playMode === "local" ? "Player 1" : playerColor === "w" ? "Friend" : selectedBot.name}"]`,
      `[Black "${playMode === "local" ? "Player 2" : playerColor === "b" ? "Friend" : selectedBot.name}"]`,
      `[Result "${gameOver ? (gameOver.winner === "white" ? "1-0" : gameOver.winner === "black" ? "0-1" : "1/2-1/2") : "*"}"]`,
    ].join("\n");
    return `${headers}\n\n${pairs.join(" ") || "*"}`;
  };

  const displayedPlacement = useMemo(
    () => (isOneXR ? gridToPlacement(displayedChaosSnap.grid) : displayedFen.split(" ")[0]),
    [isOneXR, displayedChaosSnap.grid, displayedFen]
  );

  const mat = useMemo(() => computeMaterialFromPlacement(displayedPlacement), [displayedPlacement]);

  const oneXRKingCount = useMemo(() => {
    if (!isOneXR) return 1;
    const onBoard = Object.values(displayedChaosSnap.grid).filter((p) => p === "bk").length;
    const outBox = displayedChaosSnap.outer.filter((o) => o.piece === "bk").length;
    return onBoard + outBox;
  }, [isOneXR, displayedChaosSnap]);

  const movePairs = useMemo(() => {
    const rows: { num: number; w?: string; b?: string; wIdx: number; bIdx: number }[] = [];
    for (let i = 0; i < sanMoves.length; i += 2) {
      rows.push({
        num: i / 2 + 1,
        w: sanMoves[i],
        b: sanMoves[i + 1],
        wIdx: i + 1,
        bIdx: i + 2,
      });
    }
    return rows;
  }, [sanMoves]);

  const topIsWhite = flipped;
  const topClock = topIsWhite ? whiteClock : blackClock;
  const bottomClock = topIsWhite ? blackClock : whiteClock;
  const topClockActive = gameStarted && !gameOver && (topIsWhite ? liveTurn === "w" : liveTurn === "b");
  const bottomClockActive = gameStarted && !gameOver && (topIsWhite ? liveTurn === "b" : liveTurn === "w");
  const topCaptured = topIsWhite ? mat.capturedByWhite : mat.capturedByBlack;
  const bottomCaptured = topIsWhite ? mat.capturedByBlack : mat.capturedByWhite;
  const topAdv = topIsWhite ? mat.whiteAdv : mat.blackAdv;
  const bottomAdv = topIsWhite ? mat.blackAdv : mat.whiteAdv;

  const topIsBot = playMode === "bot" && (flipped ? playerColor === "b" : playerColor === "w");
  const bottomIsBot = playMode === "bot" && !topIsBot;
  const activeCloudBadge = lastEngineInfo?.backend === "hf-docker" || (backendMode !== "wasm" && cloudStatus.ok);

  const openMobileTab = (tab: ActiveTab) => {
    setActiveTab(tab);
    if (gameStarted) setMobileSheetOpen(true);
  };

  const activeStageMeta = ONEXR_STAGES[(displayedChaosSnap.stage || 1) - 1] || ONEXR_STAGES[0];

  const panelContent = (
    <>
      <div className="grid grid-cols-3 bg-[#21201d] border-b border-[#3c3934] text-xs font-medium shrink-0">
        <button
          onClick={() => setActiveTab("play")}
          className={`py-3 flex items-center justify-center gap-1.5 border-b-2 transition-colors cursor-pointer ${
            activeTab === "play"
              ? "border-[#81b64c] text-white bg-[#262421]"
              : "border-transparent text-[#9e9b95] hover:text-white"
          }`}
        >
          <Play className="w-4 h-4" strokeWidth={1.6} />
          <span>{gameStarted ? "Match" : "New game"}</span>
        </button>
        <button
          onClick={() => setActiveTab("bots")}
          className={`py-3 flex items-center justify-center gap-1.5 border-b-2 transition-colors cursor-pointer ${
            activeTab === "bots"
              ? "border-[#81b64c] text-white bg-[#262421]"
              : "border-transparent text-[#9e9b95] hover:text-white"
          }`}
        >
          <Bot className="w-4 h-4" strokeWidth={1.6} />
          <span>Bots</span>
        </button>
        <button
          onClick={() => setActiveTab("hosting")}
          className={`py-3 flex items-center justify-center gap-1.5 border-b-2 transition-colors cursor-pointer ${
            activeTab === "hosting"
              ? "border-[#81b64c] text-white bg-[#262421]"
              : "border-transparent text-[#9e9b95] hover:text-white"
          }`}
        >
          <Settings className="w-4 h-4" strokeWidth={1.6} />
          <span>Settings</span>
        </button>
      </div>

      {activeTab === "play" && (
        <div className="flex-1 flex flex-col justify-between p-4 gap-4 overflow-y-auto">
          {!gameStarted ? (
            <div className="flex flex-col gap-4">
              <div className="bg-[#21201d] border border-white/10 rounded-lg p-3 flex items-center gap-3">
                <div
                  className="w-11 h-11 rounded-md flex items-center justify-center shrink-0 border border-white/10"
                  style={{ backgroundColor: selectedBot.avatarBg }}
                >
                  {renderBotIcon(selectedBot.iconKind, selectedBot.accent)}
                </div>
                <div className="min-w-0 flex-1">
                  <div className="flex items-center gap-2">
                    <span className="font-semibold text-white truncate">{selectedBot.name}</span>
                    <span
                      className="text-xs font-medium tabular-nums"
                      style={{ color: selectedBot.accent }}
                    >
                      {selectedBot.rating}
                    </span>
                  </div>
                  <p className="text-xs text-[#9e9b95] mt-0.5 leading-snug">{selectedBot.tagline}</p>
                </div>
              </div>

              <div>
                <label className="text-xs font-medium text-[#9e9b95] block mb-1.5">
                  Mode
                </label>
                <div className="grid grid-cols-2 gap-2">
                  <button
                    onClick={() => setPlayMode("bot")}
                    className={`py-2 px-3 rounded-md text-xs font-medium flex items-center justify-center gap-1.5 border transition-colors cursor-pointer ${
                      playMode === "bot"
                        ? "bg-[#3c3934] border-[#81b64c] text-white"
                        : "bg-[#21201d] border-[#383530] text-[#9e9b95] hover:text-white"
                    }`}
                  >
                    <Bot className="w-4 h-4" strokeWidth={1.6} />
                    <span>Bot match</span>
                  </button>
                  <button
                    onClick={() => setPlayMode("local")}
                    className={`py-2 px-3 rounded-md text-xs font-medium flex items-center justify-center gap-1.5 border transition-colors cursor-pointer ${
                      playMode === "local"
                        ? "bg-[#3c3934] border-[#81b64c] text-white"
                        : "bg-[#21201d] border-[#383530] text-[#9e9b95] hover:text-white"
                    }`}
                  >
                    <Users className="w-4 h-4" strokeWidth={1.6} />
                    <span>Pass & play</span>
                  </button>
                </div>
              </div>

              {isOneXR ? (
                <div className="bg-[#21201d] border border-white/10 rounded-lg p-3 space-y-2">
                  <div className="flex items-center justify-between text-xs font-medium text-[#f3f2ef]">
                    <span className="flex items-center gap-1.5">
                      <Orbit className="w-4 h-4 text-[#e59e35]" strokeWidth={1.6} />
                      OneXR chaos stages
                    </span>
                    <button
                      onClick={() => setOneXRForcedStage(null)}
                      className={`px-2 py-0.5 rounded text-[11px] font-medium transition-colors cursor-pointer ${
                        oneXRForcedStage === null
                          ? "bg-[#b45309] text-white"
                          : "bg-[#2c2a26] text-[#c2bfba] hover:text-white"
                      }`}
                    >
                      Auto (1-10)
                    </button>
                  </div>
                  <div className="grid grid-cols-5 gap-1">
                    {ONEXR_STAGES.map((st) => (
                      <button
                        key={st.stage}
                        onClick={() => setOneXRForcedStage(oneXRForcedStage === st.stage ? null : st.stage)}
                        title={`Stage ${st.stage}: ${st.name}`}
                        className={`py-1 rounded text-[11px] font-medium tabular-nums border transition-colors cursor-pointer ${
                          oneXRForcedStage === st.stage
                            ? "bg-[#b45309] border-[#e59e35] text-white"
                            : "bg-[#262421] border-[#383530] text-[#c2bfba] hover:border-[#68645d]"
                        }`}
                      >
                        S{st.stage}
                      </button>
                    ))}
                  </div>
                  <p className="text-[11px] text-[#a1a19a] leading-snug">
                    {oneXRForcedStage
                      ? `Stage ${oneXRForcedStage}: ${ONEXR_STAGES[oneXRForcedStage - 1].subtitle}`
                      : "Starts human and random, then skips rules, shifts outside the board and summons extra kings."}
                  </p>
                </div>
              ) : (
                playMode === "bot" && (
                  <div>
                    <label className="text-xs font-medium text-[#9e9b95] block mb-1.5">
                      Play as
                    </label>
                    <div className="grid grid-cols-3 gap-2">
                      <button
                        onClick={() => setPlayerColorPref("w")}
                        className={`py-2 rounded-md text-xs font-medium border flex items-center justify-center gap-1.5 transition-colors cursor-pointer ${
                          playerColorPref === "w"
                            ? "bg-[#3c3934] border-[#81b64c] text-white"
                            : "bg-[#21201d] border-[#383530] text-[#b3b0aa] hover:text-white"
                        }`}
                      >
                        <ChessPiece piece="wk" className="w-4 h-4" />
                        <span>White</span>
                      </button>
                      <button
                        onClick={() => setPlayerColorPref("random")}
                        className={`py-2 rounded-md text-xs font-medium border flex items-center justify-center gap-1.5 transition-colors cursor-pointer ${
                          playerColorPref === "random"
                            ? "bg-[#3c3934] border-[#81b64c] text-white"
                            : "bg-[#21201d] border-[#383530] text-[#b3b0aa] hover:text-white"
                        }`}
                      >
                        <Shuffle className="w-3.5 h-3.5" strokeWidth={1.6} />
                        <span>Random</span>
                      </button>
                      <button
                        onClick={() => setPlayerColorPref("b")}
                        className={`py-2 rounded-md text-xs font-medium border flex items-center justify-center gap-1.5 transition-colors cursor-pointer ${
                          playerColorPref === "b"
                            ? "bg-[#3c3934] border-[#81b64c] text-white"
                            : "bg-[#21201d] border-[#383530] text-[#b3b0aa] hover:text-white"
                        }`}
                      >
                        <ChessPiece piece="bk" className="w-4 h-4" />
                        <span>Black</span>
                      </button>
                    </div>
                  </div>
                )
              )}

              <div>
                <label className="text-xs font-medium text-[#9e9b95] block mb-1.5">
                  Time control
                </label>
                <div className="grid grid-cols-3 gap-2">
                  {TIME_CONTROLS.map((tc) => (
                    <button
                      key={tc.id}
                      onClick={() => setTimeControl(tc)}
                      className={`py-2 rounded-md text-xs font-medium border transition-colors cursor-pointer ${
                        timeControl.id === tc.id
                          ? "bg-[#3c3934] border-[#81b64c] text-white"
                          : "bg-[#21201d] border-[#383530] text-[#b3b0aa] hover:text-white"
                      }`}
                    >
                      {tc.label}
                    </button>
                  ))}
                </div>
              </div>

              {playMode === "bot" && !isOneXR && (
                <div>
                  <div className="flex justify-between text-xs font-medium text-[#9e9b95] mb-1">
                    <span>Think time</span>
                    <span className="text-[#81b64c] tabular-nums">{movetimeMs} ms</span>
                  </div>
                  <input
                    type="range"
                    min={200}
                    max={2500}
                    step={50}
                    value={movetimeMs}
                    onChange={(e) => setMovetimeMs(Number(e.target.value))}
                    className="w-full accent-[#81b64c] cursor-pointer"
                  />
                </div>
              )}

              <button
                onClick={() => startNewGame()}
                className={`w-full py-3 rounded-lg font-semibold text-base tracking-normal cursor-pointer transition-colors active:scale-[0.98] text-white shadow-[inset_0_1px_0_rgba(255,255,255,0.16)] border border-black/25 ${
                  isOneXR
                    ? "bg-[#b45309] hover:bg-[#d97706]"
                    : "bg-[#81b64c] hover:bg-[#93c85e]"
                }`}
              >
                {isOneXR ? "Start OneXR 9999" : "Play"}
              </button>
            </div>
          ) : (
            <>
              {/* Telemetry / Live Stage Strip */}
              {isOneXR ? (
                <div className="bg-[#21201d] border border-white/10 rounded-md px-3 py-2 space-y-1.5 text-xs">
                  <div className="flex items-center justify-between">
                    <span className="font-medium text-[#f3f2ef] flex items-center gap-1.5">
                      <Orbit className="w-3.5 h-3.5 text-[#e59e35]" strokeWidth={1.6} />
                      <span>
                        Stage {activeStageMeta.stage}/10 · {activeStageMeta.name}
                      </span>
                    </span>
                    <span className="font-mono text-[#e59e35] tabular-nums flex items-center gap-1.5">
                      <Crown className="w-3.5 h-3.5" strokeWidth={1.6} />
                      <span>{oneXRKingCount}</span>
                      {displayedChaosSnap.outer.length > 0 && (
                        <span className="text-[#b3b0aa]">+{displayedChaosSnap.outer.length} out</span>
                      )}
                    </span>
                  </div>
                  <div className="grid grid-cols-6 gap-1">
                    <button
                      onClick={() => setOneXRForcedStage(null)}
                      className={`py-0.5 rounded text-[11px] font-medium cursor-pointer transition-colors ${
                        oneXRForcedStage === null
                          ? "bg-[#b45309] text-white"
                          : "bg-[#2c2a26] text-[#c2bfba] hover:text-white"
                      }`}
                    >
                      Auto
                    </button>
                    {ONEXR_STAGES.map((st) => (
                      <button
                        key={st.stage}
                        onClick={() => setOneXRForcedStage(oneXRForcedStage === st.stage ? null : st.stage)}
                        title={`Stage ${st.stage}: ${st.name}`}
                        className={`py-0.5 rounded text-[11px] font-medium tabular-nums cursor-pointer transition-colors ${
                          oneXRForcedStage === st.stage
                            ? "bg-[#d97706] text-white"
                            : "bg-[#262421] text-[#b3b0aa] hover:text-white"
                        }`}
                      >
                        S{st.stage}
                      </button>
                    ))}
                  </div>
                </div>
              ) : (
                <div className="bg-[#21201d] border border-white/10 rounded-md px-3 py-2 flex items-center justify-between text-xs">
                  <div className="flex items-center gap-1.5 font-medium text-[#c2bfba]">
                    <Cpu className="w-3.5 h-3.5 text-[#81b64c]" strokeWidth={1.6} />
                    <span>
                      {lastEngineInfo
                        ? `${lastEngineInfo.backend === "hf-docker" ? "Cloud" : "WASM"} · d=${lastEngineInfo.depth}`
                        : activeCloudBadge
                        ? "Cloud ready"
                        : wasmStatus.status === "ready"
                        ? "WASM NNUE ready"
                        : "Loading NNUE"}
                    </span>
                  </div>
                  <span className="font-mono text-[#9e9b95] tabular-nums">
                    {lastEngineInfo?.nps ? `${Math.round(lastEngineInfo.nps / 1000)}k nps` : `${movetimeMs} ms`}
                  </span>
                </div>
              )}

              <div className="flex-1 min-h-[180px] bg-[#21201d] border border-white/10 rounded-md overflow-y-auto p-1.5 text-sm font-medium">
                {movePairs.length === 0 ? (
                  <div className="h-full flex items-center justify-center text-xs text-[#7c7972] py-12">
                    Your move
                  </div>
                ) : (
                  <div className="space-y-0.5">
                    {movePairs.map((row) => (
                      <div
                        key={row.num}
                        className="grid grid-cols-[36px_1fr_1fr] items-center rounded px-1 py-0.5 odd:bg-[#262421]"
                      >
                        <span className="text-xs text-[#7c7972] font-mono tabular-nums">{row.num}.</span>
                        <button
                          onClick={() => {
                            setViewPly(row.wIdx);
                            setMobileSheetOpen(false);
                          }}
                          className={`text-left px-2 py-1 rounded cursor-pointer truncate transition-colors ${
                            viewPly === row.wIdx
                              ? "bg-[#4a4742] text-white"
                              : "text-[#e6e4df] hover:bg-[#34312d]"
                          }`}
                        >
                          {row.w}
                        </button>
                        {row.b ? (
                          <button
                            onClick={() => {
                              setViewPly(row.bIdx);
                              setMobileSheetOpen(false);
                            }}
                            className={`text-left px-2 py-1 rounded cursor-pointer truncate transition-colors ${
                              viewPly === row.bIdx
                                ? "bg-[#4a4742] text-white"
                                : isOneXR
                                ? "text-[#e59e35] hover:bg-[#34312d]"
                                : "text-[#e6e4df] hover:bg-[#34312d]"
                            }`}
                          >
                            {row.b}
                          </button>
                        ) : (
                          <span />
                        )}
                      </div>
                    ))}
                    <div ref={movesEndRef} />
                  </div>
                )}
              </div>

              <div className="grid grid-cols-4 gap-1.5">
                <button
                  onClick={() => setViewPly(0)}
                  disabled={viewPly === 0}
                  aria-label="First move"
                  className="py-2 rounded bg-[#3c3934] hover:bg-[#4a4742] disabled:opacity-35 flex items-center justify-center cursor-pointer transition-colors"
                >
                  <ChevronFirst className="w-4 h-4" strokeWidth={1.6} />
                </button>
                <button
                  onClick={() => setViewPly((v) => Math.max(0, v - 1))}
                  disabled={viewPly === 0}
                  aria-label="Previous move"
                  className="py-2 rounded bg-[#3c3934] hover:bg-[#4a4742] disabled:opacity-35 flex items-center justify-center cursor-pointer transition-colors"
                >
                  <ChevronLeft className="w-4 h-4" strokeWidth={1.6} />
                </button>
                <button
                  onClick={() => setViewPly((v) => Math.min(sanMoves.length, v + 1))}
                  disabled={viewPly === sanMoves.length}
                  aria-label="Next move"
                  className="py-2 rounded bg-[#3c3934] hover:bg-[#4a4742] disabled:opacity-35 flex items-center justify-center cursor-pointer transition-colors"
                >
                  <ChevronRight className="w-4 h-4" strokeWidth={1.6} />
                </button>
                <button
                  onClick={() => setViewPly(sanMoves.length)}
                  disabled={viewPly === sanMoves.length}
                  aria-label="Latest move"
                  className="py-2 rounded bg-[#3c3934] hover:bg-[#4a4742] disabled:opacity-35 flex items-center justify-center cursor-pointer transition-colors"
                >
                  <ChevronLast className="w-4 h-4" strokeWidth={1.6} />
                </button>
              </div>

              <div className="grid grid-cols-4 gap-1.5 text-xs font-medium">
                <button
                  onClick={() => {
                    setMobileSheetOpen(false);
                    handleHint();
                  }}
                  disabled={hintLoading || Boolean(gameOver)}
                  className="py-2 rounded bg-[#3c3934] hover:bg-[#4a4742] disabled:opacity-40 flex flex-col items-center gap-1 cursor-pointer transition-colors"
                >
                  <Lightbulb className="w-4 h-4 text-[#f5c242]" strokeWidth={1.6} />
                  <span>{hintLoading ? "Wait" : "Hint"}</span>
                </button>
                <button
                  onClick={() => {
                    setMobileSheetOpen(false);
                    handleTakeback();
                  }}
                  disabled={sanMoves.length === 0}
                  className="py-2 rounded bg-[#3c3934] hover:bg-[#4a4742] disabled:opacity-40 flex flex-col items-center gap-1 cursor-pointer transition-colors"
                >
                  <Undo2 className="w-4 h-4 text-[#dcdad5]" strokeWidth={1.6} />
                  <span>Takeback</span>
                </button>
                <button
                  onClick={() => setFlipped((f) => !f)}
                  className="py-2 rounded bg-[#3c3934] hover:bg-[#4a4742] flex flex-col items-center gap-1 cursor-pointer transition-colors"
                >
                  <RotateCcw className="w-4 h-4 text-[#dcdad5]" strokeWidth={1.6} />
                  <span>Flip</span>
                </button>
                <button
                  onClick={handleResign}
                  disabled={Boolean(gameOver)}
                  className="py-2 rounded bg-[#3c3934] hover:bg-[#7f2d27] disabled:opacity-40 flex flex-col items-center gap-1 cursor-pointer transition-colors"
                >
                  <Flag className="w-4 h-4 text-[#eb6150]" strokeWidth={1.6} />
                  <span>Resign</span>
                </button>
              </div>

              <div className="flex items-center gap-2 pt-2 border-t border-[#383530]">
                <button
                  onClick={() => copyText("pgn", buildPgn())}
                  className="flex-1 py-2 rounded bg-[#21201d] hover:bg-[#34312d] border border-white/10 text-xs font-medium text-[#c2bfba] flex items-center justify-center gap-1.5 cursor-pointer transition-colors"
                >
                  {copiedFlag === "pgn" ? (
                    <Check className="w-3.5 h-3.5 text-[#81b64c]" strokeWidth={1.6} />
                  ) : (
                    <Download className="w-3.5 h-3.5" strokeWidth={1.6} />
                  )}
                  <span>{copiedFlag === "pgn" ? "Copied PGN" : "Copy PGN"}</span>
                </button>
                <button
                  onClick={() =>
                    copyText("fen", isOneXR ? `${displayedPlacement} ${displayedChaosSnap.turn} - - 0 1` : displayedFen)
                  }
                  className="flex-1 py-2 rounded bg-[#21201d] hover:bg-[#34312d] border border-white/10 text-xs font-medium text-[#c2bfba] flex items-center justify-center gap-1.5 cursor-pointer transition-colors"
                >
                  {copiedFlag === "fen" ? (
                    <Check className="w-3.5 h-3.5 text-[#81b64c]" strokeWidth={1.6} />
                  ) : (
                    <Copy className="w-3.5 h-3.5" strokeWidth={1.6} />
                  )}
                  <span>{copiedFlag === "fen" ? "Copied FEN" : "Copy FEN"}</span>
                </button>
                <button
                  onClick={() => setGameStarted(false)}
                  className="py-2 px-3 rounded bg-[#81b64c] hover:bg-[#93c85e] text-xs font-semibold text-white cursor-pointer transition-colors"
                >
                  New
                </button>
              </div>
            </>
          )}
        </div>
      )}

      {activeTab === "bots" && (
        <div className="flex-1 p-4 space-y-2 overflow-y-auto">
          <div className="text-xs font-medium text-[#9e9b95] mb-1">
            Opponents
          </div>
          {BOTS.map((bot) => {
            const active = bot.id === selectedBot.id;
            return (
              <button
                key={bot.id}
                onClick={() => {
                  setPlayMode("bot");
                  startNewGame(bot);
                }}
                className={`w-full text-left p-3 rounded-lg border transition-colors flex items-center gap-3 cursor-pointer ${
                  active
                    ? "bg-[#34312c] border-[#81b64c]"
                    : "bg-[#21201d] border-[#383530] hover:border-[#68645d]"
                }`}
              >
                <div
                  className="w-10 h-10 rounded-md flex items-center justify-center shrink-0 border border-white/10"
                  style={{ backgroundColor: bot.avatarBg }}
                >
                  {renderBotIcon(bot.iconKind, bot.accent)}
                </div>
                <div className="min-w-0 flex-1">
                  <div className="flex items-center gap-2">
                    <span className="font-semibold text-sm text-white">{bot.name}</span>
                    <span
                      className="text-xs font-medium tabular-nums"
                      style={{ color: bot.accent }}
                    >
                      {bot.rating}
                    </span>
                    <span className="text-[11px] px-1.5 py-0.5 rounded bg-[#2c2a26] text-[#c2bfba]">
                      {bot.badge}
                    </span>
                  </div>
                  <p className="text-xs text-[#9e9b95] mt-0.5 line-clamp-2">{bot.tagline}</p>
                </div>
              </button>
            );
          })}
        </div>
      )}

      {activeTab === "hosting" && (
        <div className="flex-1 p-4 space-y-4 overflow-y-auto text-xs">
          <div>
            <div className="flex items-center gap-1.5 font-medium text-[#9e9b95] mb-2">
              <Palette className="w-4 h-4" strokeWidth={1.6} />
              <span>Board theme</span>
            </div>
            <div className="grid grid-cols-4 gap-2">
              {BOARD_THEMES.map((t) => (
                <button
                  key={t.id}
                  onClick={() => setThemeId(t.id)}
                  className={`p-1.5 rounded-md border flex flex-col items-center gap-1 transition-colors cursor-pointer ${
                    themeId === t.id ? "border-[#81b64c] bg-[#34312c]" : "border-[#383530] bg-[#21201d]"
                  }`}
                >
                  <div className="w-8 h-8 rounded overflow-hidden grid grid-cols-2 grid-rows-2">
                    <div style={{ backgroundColor: t.light }} />
                    <div style={{ backgroundColor: t.dark }} />
                    <div style={{ backgroundColor: t.dark }} />
                    <div style={{ backgroundColor: t.light }} />
                  </div>
                  <span className="text-[11px] font-medium">{t.name}</span>
                </button>
              ))}
            </div>
          </div>

          <div className="grid grid-cols-2 gap-2">
            <button
              onClick={() => setShowEvalBar((v) => !v)}
              className="py-2 px-3 rounded bg-[#21201d] border border-[#383530] font-medium flex items-center justify-between cursor-pointer transition-colors"
            >
              <span>Eval bar</span>
              <span className={showEvalBar ? "text-[#81b64c]" : "text-[#7c7972]"}>
                {showEvalBar ? "On" : "Off"}
              </span>
            </button>
            <button
              onClick={() => setSoundEnabled((v) => !v)}
              className="py-2 px-3 rounded bg-[#21201d] border border-[#383530] font-medium flex items-center justify-between cursor-pointer transition-colors"
            >
              <span>Sound</span>
              <span className={soundEnabled ? "text-[#81b64c]" : "text-[#7c7972]"}>
                {soundEnabled ? "On" : "Off"}
              </span>
            </button>
          </div>

          <div className="bg-[#21201d] border border-white/10 rounded-lg p-3 space-y-2.5">
            <div className="font-semibold text-white flex items-center gap-1.5">
              <Cpu className="w-4 h-4 text-[#81b64c]" strokeWidth={1.6} />
              <span>Engine backend</span>
            </div>
            <div className="grid grid-cols-3 gap-1.5">
              {(
                [
                  { id: "auto", label: "Auto" },
                  { id: "wasm", label: "WASM" },
                  { id: "cloud", label: "Cloud" },
                ] as const
              ).map((m) => (
                <button
                  key={m.id}
                  onClick={() => {
                    setBackendMode(m.id);
                    window.localStorage.setItem("zeroxr_backend_mode", m.id);
                  }}
                  className={`py-1.5 rounded font-medium border transition-colors cursor-pointer ${
                    backendMode === m.id
                      ? "bg-[#3c3934] border-[#81b64c] text-white"
                      : "bg-[#262421] border-[#383530] text-[#9e9b95]"
                  }`}
                >
                  {m.label}
                </button>
              ))}
            </div>
            <div className="space-y-1 text-[11px] text-[#c2bfba]">
              <div className="flex justify-between">
                <span>Browser WASM</span>
                <span className={wasmStatus.status === "ready" ? "text-[#81b64c] font-medium" : "text-[#e59e35]"}>
                  {wasmStatus.status === "ready" ? "Ready (12 MB)" : wasmStatus.status}
                </span>
              </div>
              <div className="flex justify-between">
                <span>Cloud C++</span>
                <span className={cloudStatus.ok ? "text-[#81b64c] font-medium" : "text-[#9e9b95]"}>
                  {cloudStatus.ok ? `Online (${cloudStatus.threads || 2} threads)` : "Local WASM"}
                </span>
              </div>
            </div>
          </div>

          <div className="bg-[#21201d] border border-white/10 rounded-lg p-3 space-y-2">
            <label htmlFor="cloud-url-input" className="font-semibold text-white flex items-center gap-1.5">
              <Cloud className="w-4 h-4 text-[#5b9bd5]" strokeWidth={1.6} />
              <span>Cloud engine HTTPS URL</span>
            </label>
            <div className="flex gap-1.5">
              <input
                id="cloud-url-input"
                type="url"
                placeholder="https://zeroxr-engine.example.com"
                value={customCloudUrl}
                onChange={(e) => setCustomCloudUrl(e.target.value)}
                className="flex-1 bg-[#191815] border border-[#3c3934] rounded px-2.5 py-1.5 text-xs text-white focus:outline-none focus:border-[#81b64c]"
              />
              <button
                onClick={() => {
                  window.localStorage.setItem("zeroxr_cloud_url", customCloudUrl.trim());
                  checkCloudHealth(customCloudUrl);
                }}
                className="px-3 py-1.5 rounded bg-[#3c3934] hover:bg-[#4a4742] font-medium text-white flex items-center gap-1 cursor-pointer transition-colors"
              >
                <RefreshCw className="w-3.5 h-3.5" strokeWidth={1.6} />
                <span>Test</span>
              </button>
            </div>
          </div>
        </div>
      )}
    </>
  );

  return (
    <div
      className={`${
        gameStarted ? "h-[100dvh] lg:min-h-screen lg:h-auto overflow-hidden lg:overflow-visible" : "min-h-screen"
      } flex flex-col lg:flex-row bg-[#302e2b] text-[#f3f2ef]`}
    >
      <aside className="bg-[#262421] border-b lg:border-b-0 lg:border-r border-[#3c3934] lg:w-[152px] shrink-0 flex lg:flex-col justify-between px-2.5 sm:px-3 py-2 lg:py-4">
        <div className="flex lg:flex-col items-center lg:items-stretch justify-between lg:justify-start gap-1.5 w-full">
          <div className="flex items-center gap-2 px-1 py-0.5 lg:mb-4">
            <div className="w-7 h-7 rounded bg-[#3c3934] border border-white/10 flex items-center justify-center p-1">
              <ChessPiece piece="wn" className="w-full h-full" />
            </div>
            <div className="leading-tight">
              <div className="font-semibold tracking-tight text-white text-sm sm:text-base">ZeroXR</div>
              <div className="text-[11px] font-medium text-[#81b64c] hidden lg:block">
                Arena
              </div>
            </div>
          </div>

          <div className="flex lg:flex-col items-center lg:items-stretch gap-1">
            <button
              onClick={() => openMobileTab("play")}
              className={`flex items-center gap-2 lg:gap-2.5 px-2.5 lg:px-3 py-1.5 lg:py-2 rounded-md text-xs lg:text-sm font-medium transition-colors cursor-pointer ${
                activeTab === "play"
                  ? "bg-[#3c3934] text-white"
                  : "text-[#c2bfba] hover:bg-[#312f2b] hover:text-white"
              }`}
            >
              <Swords className="w-4 h-4 text-[#81b64c]" strokeWidth={1.6} />
              <span>Play</span>
            </button>

            <button
              onClick={() => openMobileTab("bots")}
              className={`flex items-center gap-2 lg:gap-2.5 px-2.5 lg:px-3 py-1.5 lg:py-2 rounded-md text-xs lg:text-sm font-medium transition-colors cursor-pointer ${
                activeTab === "bots"
                  ? "bg-[#3c3934] text-white"
                  : "text-[#c2bfba] hover:bg-[#312f2b] hover:text-white"
              }`}
            >
              <Bot className="w-4 h-4 text-[#e59e35]" strokeWidth={1.6} />
              <span>Bots</span>
            </button>

            <button
              onClick={() => openMobileTab("hosting")}
              className={`flex items-center gap-2 lg:gap-2.5 px-2.5 lg:px-3 py-1.5 lg:py-2 rounded-md text-xs lg:text-sm font-medium transition-colors cursor-pointer ${
                activeTab === "hosting"
                  ? "bg-[#3c3934] text-white"
                  : "text-[#c2bfba] hover:bg-[#312f2b] hover:text-white"
              }`}
            >
              <Settings className="w-4 h-4 text-[#5b9bd5]" strokeWidth={1.6} />
              <span>Settings</span>
            </button>

            <button
              onClick={() => setSoundEnabled((s) => !s)}
              className="lg:hidden p-1.5 rounded-md text-[#c2bfba] hover:bg-[#312f2b] cursor-pointer transition-colors"
              aria-label="Toggle sound"
            >
              {soundEnabled ? (
                <Volume2 className="w-4 h-4" strokeWidth={1.6} />
              ) : (
                <VolumeX className="w-4 h-4" strokeWidth={1.6} />
              )}
            </button>
          </div>
        </div>

        <div className="hidden lg:flex flex-col gap-2 pt-4 border-t border-[#3c3934]">
          <button
            onClick={() => setSoundEnabled((s) => !s)}
            className="flex items-center gap-2 px-3 py-2 rounded-md text-xs font-medium text-[#c2bfba] hover:bg-[#312f2b] cursor-pointer transition-colors"
          >
            {soundEnabled ? (
              <Volume2 className="w-4 h-4" strokeWidth={1.6} />
            ) : (
              <VolumeX className="w-4 h-4" strokeWidth={1.6} />
            )}
            <span>{soundEnabled ? "Sound on" : "Muted"}</span>
          </button>

          <div className="px-3 py-2 rounded bg-[#21201d] border border-white/10 text-[11px] space-y-1">
            <div className="flex items-center gap-1.5 font-medium text-[#dcdad5]">
              <span
                className={`w-2 h-2 rounded-full ${
                  wasmStatus.status === "ready" || cloudStatus.ok
                    ? "bg-[#81b64c]"
                    : wasmStatus.status === "error"
                    ? "bg-[#eb6150]"
                    : "bg-[#e59e35]"
                }`}
              />
              <span>{activeCloudBadge ? "Cloud server" : "Browser WASM"}</span>
            </div>
            <div className="text-[#9e9b95] truncate">
              {wasmStatus.status === "ready" ? "NNUE ready" : wasmStatus.message}
            </div>
          </div>
        </div>
      </aside>

      {/* Chess.com Mobile Horizontal Move Ticker Bar */}
      {gameStarted && (
        <div className="lg:hidden shrink-0 h-9 bg-[#21201d] border-b border-[#383530] flex items-center justify-between px-2 gap-2">
          <div className="flex-1 flex items-center gap-1 overflow-x-auto whitespace-nowrap no-scrollbar text-xs font-medium">
            {sanMoves.length === 0 ? (
              <span className="text-[#7c7972] text-[11px] px-1">
                {isOneXR
                  ? "Stage 1 active, your move"
                  : wasmStatus.status === "ready"
                  ? "Your move"
                  : wasmStatus.message}
              </span>
            ) : (
              movePairs.map((row) => (
                <React.Fragment key={row.num}>
                  <span className="text-[#7c7972] font-mono text-[11px] tabular-nums ml-1">{row.num}.</span>
                  <button
                    onClick={() => setViewPly(row.wIdx)}
                    className={`px-1.5 py-0.5 rounded cursor-pointer ${
                      viewPly === row.wIdx ? "bg-[#4a4742] text-white" : "text-[#e6e4df]"
                    }`}
                  >
                    {row.w}
                  </button>
                  {row.b && (
                    <button
                      onClick={() => setViewPly(row.bIdx)}
                      className={`px-1.5 py-0.5 rounded cursor-pointer ${
                        viewPly === row.bIdx
                          ? "bg-[#4a4742] text-white"
                          : isOneXR
                          ? "text-[#e59e35]"
                          : "text-[#e6e4df]"
                      }`}
                    >
                      {row.b}
                    </button>
                  )}
                </React.Fragment>
              ))
            )}
            <span ref={mobileTickerEndRef} />
          </div>
          {isOneXR ? (
            <span className="shrink-0 text-[11px] font-mono font-medium tabular-nums px-1.5 py-0.5 rounded bg-[#262421] text-[#e59e35] border border-white/10 flex items-center gap-1">
              <span>S{activeStageMeta.stage}</span>
              {oneXRKingCount > 1 && <span>{oneXRKingCount}K</span>}
            </span>
          ) : (
            lastEngineInfo && (
              <span className="shrink-0 text-[11px] font-mono px-1.5 py-0.5 rounded bg-[#2c2a26] text-[#81b64c] border border-white/10 tabular-nums">
                d={lastEngineInfo.depth}
              </span>
            )
          )}
        </div>
      )}

      <main
        className={`flex-1 flex flex-col lg:flex-row items-center lg:items-stretch justify-center ${
          gameStarted
            ? "justify-between lg:justify-center py-2 sm:py-3 lg:p-6 min-h-0"
            : "p-2 sm:p-4 lg:p-6 gap-4"
        } lg:gap-6 max-w-[1260px] w-full mx-auto`}
      >
        <div
          className={`flex flex-col items-center justify-center ${
            gameStarted
              ? "px-2 sm:px-4 lg:px-0 w-full lg:max-w-[620px] flex-1 min-h-0 gap-1 sm:gap-2"
              : "w-full max-w-[600px] lg:max-w-[620px] gap-2"
          }`}
        >
          <div
            className="flex flex-col gap-1 w-full"
            style={
              gameStarted
                ? { maxWidth: "min(96vw, calc(100dvh - 236px), 620px)" }
                : { maxWidth: "600px" }
            }
          >
            <PlayerStrip
              name={
                playMode === "local"
                  ? topIsWhite
                    ? "Player 1 (White)"
                    : "Player 2 (Black)"
                  : topIsBot
                  ? selectedBot.name
                  : "You"
              }
              rating={topIsBot ? selectedBot.rating : undefined}
              badge={topIsBot ? selectedBot.badge : undefined}
              isBot={topIsBot}
              avatarIcon={
                topIsBot ? (
                  renderBotIcon(selectedBot.iconKind, selectedBot.accent)
                ) : (
                  <User className="w-4 h-4 text-[#b3b0aa]" strokeWidth={1.6} />
                )
              }
              avatarBg={topIsBot ? selectedBot.avatarBg : undefined}
              thinking={topIsBot && botThinking}
              banter={topIsBot && gameStarted ? banter : undefined}
              capturedPieces={topCaptured}
              materialAdv={topAdv}
              clockSeconds={topClock}
              isClockActive={topClockActive}
              isWhiteSide={topIsWhite}
            />

            <div className="relative w-full flex items-stretch gap-2">
              {showEvalBar && (
                <div className="py-0.5">
                  <EvalBar whiteCp={whiteCp} whiteMate={whiteMate} flipped={flipped} />
                </div>
              )}

              <div className="relative flex-1">
                <ChessBoard
                  fen={displayedFen}
                  flipped={flipped}
                  theme={theme}
                  interactive={isPlayerTurn}
                  lastMove={displayedLastMove}
                  hintMove={viewPly === sanMoves.length ? hintMove : null}
                  chaosGrid={isOneXR ? displayedChaosSnap.grid : null}
                  chaosTurn={isOneXR ? displayedChaosSnap.turn : undefined}
                  outerPieces={isOneXR ? displayedChaosSnap.outer : []}
                  fxCells={isOneXR ? displayedChaosSnap.fxCells : {}}
                  fxArrows={isOneXR ? displayedChaosSnap.fxArrows : []}
                  reserveOuterSpace={isOneXR}
                  onMove={handlePlayerMove}
                />

                {gameOver && (
                  <div className="absolute inset-0 z-40 bg-black/55 flex items-center justify-center p-4">
                    <div className="bg-[#262421] border border-white/15 rounded-xl shadow-xl w-full max-w-[300px] overflow-hidden animate-fadeIn">
                      <div className="bg-[#21201d] px-5 py-4 text-center border-b border-[#383530] flex flex-col items-center">
                        {gameOver.winner === "draw" ? (
                          <Handshake className="w-6 h-6 text-[#c2bfba] mb-1.5" strokeWidth={1.6} />
                        ) : (
                          <Trophy className="w-6 h-6 text-[#e59e35] mb-1.5" strokeWidth={1.6} />
                        )}
                        <h3 className="text-lg font-semibold text-white">{gameOver.title}</h3>
                        <p className="text-xs text-[#9e9b95] mt-0.5">{gameOver.subtitle}</p>
                      </div>
                      <div className="p-4 flex flex-col gap-2">
                        <button
                          onClick={() => startNewGame()}
                          className="w-full py-2.5 rounded-md bg-[#81b64c] hover:bg-[#93c85e] font-semibold text-white text-sm cursor-pointer transition-colors"
                        >
                          Rematch
                        </button>
                        <button
                          onClick={() => setGameOver(null)}
                          className="w-full py-2 rounded-md bg-[#3c3934] hover:bg-[#4b4843] font-medium text-[#dcdad5] text-xs cursor-pointer transition-colors"
                        >
                          Inspect board
                        </button>
                      </div>
                    </div>
                  </div>
                )}
              </div>
            </div>

            <PlayerStrip
              name={
                playMode === "local"
                  ? topIsWhite
                    ? "Player 2 (Black)"
                    : "Player 1 (White)"
                  : bottomIsBot
                  ? selectedBot.name
                  : "You"
              }
              rating={bottomIsBot ? selectedBot.rating : undefined}
              badge={bottomIsBot ? selectedBot.badge : undefined}
              isBot={bottomIsBot}
              avatarIcon={
                bottomIsBot ? (
                  renderBotIcon(selectedBot.iconKind, selectedBot.accent)
                ) : (
                  <User className="w-4 h-4 text-[#b3b0aa]" strokeWidth={1.6} />
                )
              }
              avatarBg={bottomIsBot ? selectedBot.avatarBg : undefined}
              thinking={bottomIsBot && botThinking}
              banter={bottomIsBot && gameStarted ? banter : undefined}
              capturedPieces={bottomCaptured}
              materialAdv={bottomAdv}
              clockSeconds={bottomClock}
              isClockActive={bottomClockActive}
              isWhiteSide={!topIsWhite}
            />
          </div>
        </div>

        <section
          className={`${
            gameStarted ? "hidden lg:flex" : "flex"
          } w-full max-w-[600px] lg:w-[390px] bg-[#262421] border border-[#3c3934] rounded-lg shadow-xl flex-col overflow-hidden lg:max-h-[680px]`}
        >
          {panelContent}
        </section>
      </main>

      {gameStarted && (
        <nav className="lg:hidden shrink-0 h-14 bg-[#262421] border-t border-[#3c3934] grid grid-cols-5 items-center text-[11px] font-medium text-[#c2bfba] px-1">
          <button
            onClick={() => {
              setActiveTab("play");
              setMobileSheetOpen(true);
            }}
            className="flex flex-col items-center justify-center gap-0.5 py-1 hover:text-white cursor-pointer"
          >
            <SlidersHorizontal className="w-4 h-4 text-[#81b64c]" strokeWidth={1.6} />
            <span>Options</span>
          </button>

          <button
            onClick={() => setViewPly((v) => Math.max(0, v - 1))}
            disabled={viewPly === 0}
            className="flex flex-col items-center justify-center gap-0.5 py-1 disabled:opacity-35 hover:text-white cursor-pointer"
          >
            <ChevronLeft className="w-4 h-4" strokeWidth={1.6} />
            <span>Back</span>
          </button>

          <button
            onClick={handleHint}
            disabled={hintLoading || Boolean(gameOver)}
            className="flex flex-col items-center justify-center gap-0.5 py-1 disabled:opacity-35 hover:text-white cursor-pointer"
          >
            <Lightbulb className="w-4 h-4 text-[#f5c242]" strokeWidth={1.6} />
            <span>{hintLoading ? "Wait" : "Hint"}</span>
          </button>

          <button
            onClick={handleTakeback}
            disabled={sanMoves.length === 0}
            className="flex flex-col items-center justify-center gap-0.5 py-1 disabled:opacity-35 hover:text-white cursor-pointer"
          >
            <Undo2 className="w-4 h-4" strokeWidth={1.6} />
            <span>Undo</span>
          </button>

          <button
            onClick={() => {
              setActiveTab("play");
              setMobileSheetOpen(true);
            }}
            className="flex flex-col items-center justify-center gap-0.5 py-1 hover:text-white cursor-pointer"
          >
            <List className="w-4 h-4" strokeWidth={1.6} />
            <span>Moves</span>
          </button>
        </nav>
      )}

      {mobileSheetOpen && gameStarted && (
        <div className="lg:hidden fixed inset-0 z-50 bg-black/60 flex items-end">
          <div className="w-full max-h-[82dvh] bg-[#262421] border-t border-[#4a4742] rounded-t-2xl flex flex-col overflow-hidden animate-fadeIn">
            <div className="flex items-center justify-between px-4 py-2.5 bg-[#21201d] border-b border-[#383530]">
              <span className="text-xs font-semibold text-[#b3b0aa]">
                Game menu
              </span>
              <button
                onClick={() => setMobileSheetOpen(false)}
                aria-label="Close menu"
                className="p-1 rounded hover:bg-[#3c3934] text-[#c2bfba] cursor-pointer"
              >
                <X className="w-4 h-4" strokeWidth={1.6} />
              </button>
            </div>
            {panelContent}
          </div>
        </div>
      )}
    </div>
  );
}
