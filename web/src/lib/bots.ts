export type BotIconKind = "bot" | "knight" | "rook" | "bolt" | "skull" | "orbit";

export interface BotProfile {
  id: string;
  name: string;
  rating: number;
  badge: string;
  tagline: string;
  skill: number;
  contempt: number;
  defaultMovetime: number;
  accent: string;
  avatarBg: string;
  iconKind: BotIconKind;
  banter: {
    start: string[];
    capture: string[];
    check: string[];
    winning: string[];
    losing: string[];
    mate: string[];
  };
}

export const BOTS: BotProfile[] = [
  {
    id: "pawnzy",
    name: "Pawnzy",
    rating: 800,
    badge: "Beginner",
    tagline: "Plays fast and leaves tactical openings to punish.",
    skill: 4,
    contempt: 0,
    defaultMovetime: 250,
    accent: "#5b9bd5",
    avatarBg: "#2a3542",
    iconKind: "bot",
    banter: {
      start: ["Ready for a warmup game.", "Let us push some pawns."],
      capture: ["Didn't spot that capture.", "Trade accepted, keeping it moving."],
      check: ["My king needs shelter.", "Check. Interesting turn."],
      winning: ["Wait, I am ahead in material right now.", "Holding onto this pawn lead."],
      losing: ["That tactic was sharper than I calculated.", "Hanging on here."],
      mate: ["Good game. Ready for Club Knight.", "GG. Want a rematch."],
    },
  },
  {
    id: "club-knight",
    name: "Club Knight",
    rating: 1500,
    badge: "Club",
    tagline: "Solid fundamentals with occasional middlegame slips.",
    skill: 9,
    contempt: 15,
    defaultMovetime: 350,
    accent: "#e59e35",
    avatarBg: "#382f22",
    iconKind: "knight",
    banter: {
      start: ["Let us test your opening preparation.", "Knights before bishops."],
      capture: ["Clean exchange. Fighting for central control.", "Keeping tactics honest."],
      check: ["That check shifts the tempo.", "Testing your king safety."],
      winning: ["Tightening the positional grip.", "Comfortable edge out of the middlegame."],
      losing: ["Good tactic, you found the flaw.", "Caught me slipping on that square."],
      mate: ["Well played. Ready for Master Rook.", "Good game, sharp calculation."],
    },
  },
  {
    id: "master-rook",
    name: "Master Rook",
    rating: 2200,
    badge: "Master",
    tagline: "Calculates crisp tactics and punishes loose squares.",
    skill: 15,
    contempt: 25,
    defaultMovetime: 500,
    accent: "#d48b45",
    avatarBg: "#332924",
    iconKind: "rook",
    banter: {
      start: ["Every tempo counts from move one.", "Bring your best endgame technique."],
      capture: ["Calculating the consequences deeply.", "That trade favors my structure."],
      check: ["Precision matters now.", "Check. Watch the back rank."],
      winning: ["The position is opening up.", "ZeroXR evaluates this endgame favorably."],
      losing: ["Strong resource. Defending carefully.", "Clean GM-level idea."],
      mate: ["Decisive finish. Respect.", "Sharp battle. GG."],
    },
  },
  {
    id: "zeroxr-boss",
    name: "ZeroXR 2.0 NNUE",
    rating: 3000,
    badge: "GM",
    tagline: "Scored 2.0/4 (50%) vs Stockfish 3000 in local validation.",
    skill: 20,
    contempt: 25,
    defaultMovetime: 750,
    accent: "#81b64c",
    avatarBg: "#273322",
    iconKind: "bolt",
    banter: {
      start: ["ZeroXR 2.0 NNUE online. Play your sharpest line.", "Weights loaded. Ready on move one."],
      capture: ["Material imbalance accepted.", "Every square matters now."],
      check: ["King safety compromised.", "Tightening the net."],
      winning: ["Evaluation climbing steadily.", "Converting the edge step by step."],
      losing: ["Strong defense. Digging deeper.", "Holding the tension carefully."],
      mate: ["Checkmate sequence complete.", "GG. Flip colors or raise think time."],
    },
  },
  {
    id: "zeroxr-hunter",
    name: "ZeroXR Hunter",
    rating: 3050,
    badge: "Attack",
    tagline: "Contempt 120 mode. Avoids draws and targets your king.",
    skill: 20,
    contempt: 120,
    defaultMovetime: 1000,
    accent: "#eb6150",
    avatarBg: "#382422",
    iconKind: "skull",
    banter: {
      start: ["Contempt at 120. No quiet draws today.", "Defend your king."],
      capture: ["Opening lines straight toward your king.", "Complications accepted."],
      check: ["No breathing room.", "Running out of safe squares."],
      winning: ["Attack breaking through.", "No peace on this board."],
      losing: ["You survived the first wave.", "Looking for counterplay."],
      mate: ["Hunted down. GG.", "ZeroXR Hunter finishes the attack."],
    },
  },
  {
    id: "onexr",
    name: "OneXR",
    rating: 9999,
    badge: "No rules",
    tagline: "10 Chaos Stages: cheats, summons >8 kings, moves your pieces, plays outside the box.",
    skill: 20,
    contempt: 300,
    defaultMovetime: 650,
    accent: "#e59e35",
    avatarBg: "#342b1d",
    iconKind: "orbit",
    banter: {
      start: ["OneXR 9999 online. Restrictions removed.", "Ten stages active. Watch outside the board edges."],
      capture: ["Reality shifts in my favor.", "Borrowed into another dimension."],
      check: ["Your king is running out of squares.", "Check across the void ring."],
      winning: ["Reality manipulation active.", "FIDE rules skipped."],
      losing: ["Keep pressing and I jump to Stage 10.", "Nice attack. Opening a rift outside."],
      mate: ["Reality collapsed. OneXR wins.", "GG. Pin another Chaos Stage anytime."],
    },
  },
];

export interface BoardTheme {
  id: string;
  name: string;
  light: string;
  dark: string;
  lastLight: string;
  lastDark: string;
}

export const BOARD_THEMES: BoardTheme[] = [
  {
    id: "green",
    name: "Green",
    light: "#eeeed2",
    dark: "#769656",
    lastLight: "#f6f669",
    lastDark: "#baca2b",
  },
  {
    id: "wood",
    name: "Walnut",
    light: "#e0c49a",
    dark: "#9e6b43",
    lastLight: "#f4da6c",
    lastDark: "#c79a3b",
  },
  {
    id: "ice",
    name: "Ice",
    light: "#dee3e6",
    dark: "#8ca2ad",
    lastLight: "#d4eb9a",
    lastDark: "#96bc6e",
  },
  {
    id: "slate",
    name: "Slate",
    light: "#696969",
    dark: "#424242",
    lastLight: "#8fa864",
    lastDark: "#6a8046",
  },
];

export interface TimeControl {
  id: string;
  label: string;
  baseSeconds: number;
  incSeconds: number;
}

export const TIME_CONTROLS: TimeControl[] = [
  { id: "1+0", label: "1 min", baseSeconds: 60, incSeconds: 0 },
  { id: "3+2", label: "3 | 2", baseSeconds: 180, incSeconds: 2 },
  { id: "5+0", label: "5 min", baseSeconds: 300, incSeconds: 0 },
  { id: "10+0", label: "10 min", baseSeconds: 600, incSeconds: 0 },
  { id: "unlimited", label: "No clock", baseSeconds: 0, incSeconds: 0 },
];
