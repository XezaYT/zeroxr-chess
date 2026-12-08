#pragma once

#include <cstdint>
#include <string>

namespace titan {

using U64 = uint64_t;

enum Color : int { WHITE = 0, BLACK = 1, NO_COLOR = 2 };

constexpr Color operator~(Color c) { return Color(c ^ 1); }

enum PieceType : int {
    PAWN = 0,
    KNIGHT = 1,
    BISHOP = 2,
    ROOK = 3,
    QUEEN = 4,
    KING = 5,
    NO_PIECE_TYPE = 6
};

enum Piece : int {
    W_PAWN = 0, W_KNIGHT, W_BISHOP, W_ROOK, W_QUEEN, W_KING,
    B_PAWN = 6, B_KNIGHT, B_BISHOP, B_ROOK, B_QUEEN, B_KING,
    NO_PIECE = 12
};

constexpr Piece make_piece(Color c, PieceType pt) {
    return Piece(c * 6 + pt);
}

constexpr Color piece_color(Piece p) {
    return p < 6 ? WHITE : (p < 12 ? BLACK : NO_COLOR);
}

constexpr PieceType piece_type(Piece p) {
    return p < 12 ? PieceType(p % 6) : NO_PIECE_TYPE;
}

// Square indexing: a1 = 0, b1 = 1, ..., h8 = 63
constexpr int file_of(int sq) { return sq & 7; }
constexpr int rank_of(int sq) { return sq >> 3; }
constexpr int make_sq(int file, int rank) { return (rank << 3) | file; }

inline std::string sq_to_str(int sq) {
    std::string s(2, ' ');
    s[0] = char('a' + file_of(sq));
    s[1] = char('1' + rank_of(sq));
    return s;
}

inline int str_to_sq(const std::string& s) {
    if (s.size() < 2) return -1;
    int f = s[0] - 'a';
    int r = s[1] - '1';
    if (f < 0 || f > 7 || r < 0 || r > 7) return -1;
    return make_sq(f, r);
}

// Move encoding (32-bit):
// bits  0..5 : from square (0..63)
// bits  6..11: to square (0..63)
// bits 12..14: promotion PieceType (0..5, or NO_PIECE_TYPE=6)
// bits 15..16: flags (0=normal, 1=en_passant, 2=castling, 3=double_pawn_push)
// bit  17    : is_capture
using Move = uint32_t;
constexpr Move MOVE_NONE = 0;

enum MoveFlag : uint32_t {
    FLAG_NONE = 0,
    FLAG_EP = 1,
    FLAG_CASTLE = 2,
    FLAG_DOUBLE_PUSH = 3
};

constexpr Move encode_move(int from, int to, PieceType promo = NO_PIECE_TYPE,
                           MoveFlag flag = FLAG_NONE, bool capture = false) {
    return uint32_t(from) |
           (uint32_t(to) << 6) |
           (uint32_t(promo) << 12) |
           (uint32_t(flag) << 15) |
           (uint32_t(capture ? 1 : 0) << 17);
}

constexpr int move_from(Move m) { return int(m & 0x3F); }
constexpr int move_to(Move m) { return int((m >> 6) & 0x3F); }
constexpr PieceType move_promo(Move m) { return PieceType((m >> 12) & 0x7); }
constexpr MoveFlag move_flag(Move m) { return MoveFlag((m >> 15) & 0x3); }
constexpr bool move_is_capture(Move m) { return ((m >> 17) & 1) != 0; }

inline std::string move_to_uci(Move m) {
    if (m == MOVE_NONE) return "0000";
    std::string s = sq_to_str(move_from(m)) + sq_to_str(move_to(m));
    PieceType p = move_promo(m);
    if (p != NO_PIECE_TYPE) {
        const char* chars = " pnbrqk";
        s += chars[p + 1];
    }
    return s;
}

// Bitboard helpers
constexpr U64 FILE_A = 0x0101010101010101ULL;
constexpr U64 FILE_B = FILE_A << 1;
constexpr U64 FILE_G = FILE_A << 6;
constexpr U64 FILE_H = FILE_A << 7;

constexpr U64 RANK_1 = 0x00000000000000FFULL;
constexpr U64 RANK_2 = RANK_1 << 8;
constexpr U64 RANK_3 = RANK_1 << 16;
constexpr U64 RANK_6 = RANK_1 << 40;
constexpr U64 RANK_7 = RANK_1 << 48;
constexpr U64 RANK_8 = RANK_1 << 56;

inline int pop_lsb(U64& bb) {
    int sq = __builtin_ctzll(bb);
    bb &= bb - 1;
    return sq;
}

inline int lsb(U64 bb) { return __builtin_ctzll(bb); }
inline int msb(U64 bb) { return 63 - __builtin_clzll(bb); }
inline int popcount(U64 bb) { return __builtin_popcountll(bb); }

constexpr int MAX_PLY = 128;
constexpr int INF = 32000;
constexpr int MATE_SCORE = 30000;

} // namespace titan
