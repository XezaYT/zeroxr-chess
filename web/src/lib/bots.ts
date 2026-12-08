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
  emoji: string;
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
    tagline: "Plays fast & leaves occasional tactical openings to punish.",
    skill: 4,
    contempt: 0,
    defaultMovetime: 250,
    accent: "#5b9bd5",
    avatarBg: "linear-gradient(135deg, #2e5a88, #4d88c4)",
    emoji: "🤖",
    banter: {
      start: ["Hey! Ready for a chill warmup game?", "Let's push some pawns and have fun!"],
      capture: ["Whoa, didn't see that one!", "Trade accepted — let's keep going!"],
      check: ["Uh oh, my king has to run!", "Check! Exciting position."],
      winning: ["Wait, am I actually ahead right now?!", "Pawnzy power activated!"],
      losing: ["You're way sharper than I expected!", "Trying to hang on here..."],
      mate: ["Good game! Ready for the next bot?", "GG! Want a rematch?"],
    },
  },
  {
    id: "club-knight",
    name: "Club Knight",
    rating: 1500,
    badge: "Club",
    tagline: "Solid club fundamentals with occasional tactical oversights.",
    skill: 9,
    contempt: 15,
    defaultMovetime: 350,
    accent: "#e59e35",
    avatarBg: "linear-gradient(135deg, #8c5915, #cf8c2e)",
    emoji: "♞",
    banter: {
      start: ["Let's see how solid your opening prep is.", "Knights before bishops — classic chess."],
      capture: ["Clean exchange. Let's fight for the center.", "Keep your tactics sharp!"],
      check: ["That check changes the tempo.", "Testing your king safety!"],
      winning: ["Slowly tightening the positional grip.", "Looking comfortable out of the middlegame."],
      losing: ["Nice tactic — you found the flaw.", "You caught me slipping on that square!"],
      mate: ["Well played! Ready for Master Rook?", "Good game — sharp calculation."],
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
    accent: "#b569e5",
    avatarBg: "linear-gradient(135deg, #5d2c87, #9c4ec9)",
    emoji: "♜",
    banter: {
      start: ["Every tempo counts from move one.", "Bring your best endgame technique."],
      capture: ["Calculating the consequences deeply.", "That trade favors my structure."],
      check: ["Precision under pressure matters now.", "Check — watch the back rank."],
      winning: ["The position is cracking open.", "My NNUE likes this endgame cleanly."],
      losing: ["Impressive resource — I need to defend accurately.", "You're finding GM-level ideas!"],
      mate: ["Decisive finish. Respect!", "What a battle — GG!"],
    },
  },
  {
    id: "zeroxr-boss",
    name: "ZeroXR 2.0 NNUE",
    rating: 3000,
    badge: "GM Boss",
    tagline: "Trained 7.5h on Kaggle GPUs. Scored 2.0/4 (50%) vs Stockfish(3000).",
    skill: 20,
    contempt: 25,
    defaultMovetime: 750,
    accent: "#81b64c",
    avatarBg: "linear-gradient(135deg, #3c691e, #81b64c)",
    emoji: "⚡",
    banter: {
      start: ["ZeroXR 2.0 NNUE online. Let's play real chess.", "NNUE weights loaded — give me your best."],
      capture: ["Material imbalance accepted.", "Every pawn and square matters now."],
      check: ["King safety compromised.", "Tightening the net."],
      winning: ["Evaluation climbing steadily.", "I see a clean conversion path."],
      losing: ["Strong play! Digging deeper...", "Interesting defense — holding the tension."],
      mate: ["ZeroXR checkmate sequence complete.", "GG! Try flipping colors or boosting movetime."],
    },
  },
  {
    id: "zeroxr-hunter",
    name: "ZeroXR Hunter",
    rating: 3050,
    badge: "Ruthless",
    tagline: "Contempt 120 mode — refuses draws and hunts your king.",
    skill: 20,
    contempt: 120,
    defaultMovetime: 1000,
    accent: "#eb6150",
    avatarBg: "linear-gradient(135deg, #7f1d1d, #d94436)",
    emoji: "💀",
    banter: {
      start: ["Contempt set to 120. No peaceful draws today.", "ZeroXR Hunter ready — defend your king."],
      capture: ["Opening lines straight toward your king.", "Complications welcomed."],
      check: ["No breathing room!", "Nowhere safe for your king."],
      winning: ["Attack breaking through!", "This king hunt isn't stopping."],
      losing: ["Respect — you survived the first wave!", "Going down swinging if I have to!"],
      mate: ["Hunted down. GG!", "ZeroXR Hunter strikes again."],
    },
  },
  {
    id: "onexr",
    name: "OneXR",
    rating: 9999,
    badge: "No Rules",
    tagline: "10 Chaos Stages: cheats, summons >8 Kings, moves your pieces, breaks dimensions & plays outside the board.",
    skill: 20,
    contempt: 300,
    defaultMovetime: 650,
    accent: "#c084fc",
    avatarBg: "linear-gradient(135deg, #581c87, #db2777)",
    emoji: "🌀",
    banter: {
      start: ["OneXR 9999 online. Restrictions deleted.", "No rules. Ten stages. Watch the edges of the board."],
      capture: ["Reality bends in my favor.", "Borrowed into another dimension."],
      check: ["Your King is running out of squares.", "Check across three dimensions."],
      winning: ["9999 Elo reality manipulation active.", "Who needs FIDE rules anyway?"],
      losing: ["Wait... don't make me jump to Stage 10!", "Cute attack — watch this dimension rift."],
      mate: ["Reality collapsed. OneXR wins!", "GG — want to pin another Chaos Stage?"],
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
  { id: "unlimited", label: "No Clock", baseSeconds: 0, incSeconds: 0 },
];
