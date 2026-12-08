#pragma once

#include "types.hpp"
#include <array>
#include <string>
#include <vector>

namespace titan {

struct UndoInfo {
    Piece captured = NO_PIECE;
    uint8_t castling = 0;
    int ep_square = -1;
    int halfmove = 0;
    U64 hash = 0;
};

struct MoveList {
    Move moves[256];
    int count = 0;
    void push(Move m) { moves[count++] = m; }
};

// Castling bitmasks
constexpr uint8_t WK_CASTLE = 1;
constexpr uint8_t WQ_CASTLE = 2;
constexpr uint8_t BK_CASTLE = 4;
constexpr uint8_t BQ_CASTLE = 8;

class Board {
public:
    U64 pieces[12]{};
    U64 occ[3]{}; // WHITE, BLACK, BOTH
    Piece mailbox[64]{};

    Color side = WHITE;
    uint8_t castling = 0;
    int ep_square = -1;
    int halfmove = 0;
    int fullmove = 1;
    U64 hash = 0;
    U64 pawn_hash = 0;
    U64 non_pawn_hash[2]{};

    std::vector<U64> history;

    Board();
    void set_fen(const std::string& fen);
    std::string to_fen() const;
    void print() const;

    bool is_square_attacked(int sq, Color by) const;
    U64 attackers_to(int sq, U64 occupied) const;
    bool in_check() const { return is_square_attacked(king_sq(side), ~side); }
    int king_sq(Color c) const { return lsb(pieces[make_piece(c, KING)]); }

    bool make_move(Move m, UndoInfo& undo);
    void unmake_move(Move m, const UndoInfo& undo);

    void make_null_move(UndoInfo& undo);
    void unmake_null_move(const UndoInfo& undo);

    void generate_pseudo_moves(MoveList& list, bool captures_only = false) const;
    void generate_legal_moves(MoveList& list, bool captures_only = false);
    Move parse_uci_move(const std::string& uci);

    bool see_ge(Move m, int threshold) const;
    bool is_repetition(int ply) const;
    bool is_insufficient_material() const;
    bool has_non_pawn_material(Color c) const;

    U64 perft(int depth);

private:
    void clear();
    void put_piece(Piece p, int sq);
    void remove_piece(Piece p, int sq);
    void move_piece(Piece p, int from, int to);
    U64 compute_hash() const;
};

// Precomputed attack tables & helpers
struct Magic {
    U64* attacks;
    U64 mask;
    U64 magic;
    int shift;
};

extern Magic BISHOP_MAGICS[64];
extern Magic ROOK_MAGICS[64];

void init_tables();

inline U64 bishop_attacks(int sq, U64 occupied) {
    const Magic& m = BISHOP_MAGICS[sq];
    return m.attacks[((occupied & m.mask) * m.magic) >> m.shift];
}

inline U64 rook_attacks(int sq, U64 occupied) {
    const Magic& m = ROOK_MAGICS[sq];
    return m.attacks[((occupied & m.mask) * m.magic) >> m.shift];
}

inline U64 queen_attacks(int sq, U64 occupied) {
    return bishop_attacks(sq, occupied) | rook_attacks(sq, occupied);
}

extern U64 KNIGHT_ATTACKS[64];
extern U64 KING_ATTACKS[64];
extern U64 PAWN_ATTACKS[2][64];

} // namespace titan
