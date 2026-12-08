#include "eval.hpp"
#include "nnue.hpp"
#include <algorithm>
#include <cstdlib>

namespace titan {

namespace {

constexpr U64 DARK_SQUARES = 0xAA55AA55AA55AA55ULL;

// Tapered PeSTO piece values (MG, EG)
constexpr int MG_VALUE[6] = { 82, 337, 365, 477, 1025, 0 };
constexpr int EG_VALUE[6] = { 94, 281, 297, 512,  936, 0 };
constexpr int PHASE_WEIGHT[6] = { 0, 1, 1, 2, 4, 0 };

// PeSTO MG Piece-Square Tables (rank 8 at top, rank 1 at bottom; White uses sq^56, Black uses sq)
constexpr int MG_PSQT[6][64] = {
    // PAWN
    {
          0,   0,   0,   0,   0,   0,  0,   0,
         98, 134,  61,  95,  68, 126, 34, -11,
         -6,   7,  26,  31,  65,  56, 25, -20,
        -14,  13,   6,  21,  23,  12, 17, -23,
        -27,  -2,  -5,  12,  17,   6, 10, -25,
        -26,  -4,  -4, -10,   3,   3, 33, -12,
        -35,  -1, -20, -23, -15,  24, 38, -22,
          0,   0,   0,   0,   0,   0,  0,   0
    },
    // KNIGHT
    {
        -167, -89, -34, -49,  61, -97, -15, -107,
         -73, -41,  72,  36,  23,  62,   7,  -17,
         -47,  60,  37,  65,  84, 129,  73,   44,
          -9,  17,  19,  53,  37,  69,  18,   22,
         -13,   4,  16,  13,  28,  19,  21,   -8,
         -23,  -9,  12,  10,  19,  17,  25,  -16,
         -29, -53, -12,  -3,  -1,  18, -14,  -19,
        -105, -21, -58, -33, -17, -28, -19,  -23
    },
    // BISHOP
    {
        -29,   4, -82, -37, -25, -42,   7,  -8,
        -26,  16, -18, -13,  30,  59,  18, -47,
        -16,  37,  43,  40,  35,  50,  37,  -2,
         -4,   5,  19,  50,  37,  37,   7,  -2,
         -6,  13,  13,  26,  34,  12,  10,   4,
          0,  15,  15,  15,  14,  27,  18,  10,
          4,  15,  16,   0,   7,  21,  33,   1,
        -33,  -3, -14, -21, -13, -12, -39, -21
    },
    // ROOK
    {
         32,  42,  32,  51, 63,  9,  31,  43,
         27,  32,  58,  62, 80, 67,  26,  44,
         -5,  19,  26,  36, 17, 45,  61,  16,
        -24, -11,   7,  26, 24, 35,  -8, -20,
        -36, -26, -12,  -1,  9, -7,   6, -23,
        -45, -25, -16, -17,  3,  0,  -5, -33,
        -44, -16, -20,  -9, -1, 11,  -6, -71,
        -19, -13,   1,  17, 16,  7, -37, -26
    },
    // QUEEN
    {
        -28,   0,  29,  12,  59,  44,  43,  45,
        -24, -39,  -5,   1, -16,  57,  28,  54,
        -13, -17,   7,   8,  29,  56,  47,  57,
        -27, -27, -16, -16,  -1,  17,  -2,   1,
         -9, -26,  -9, -10,  -2,  -4,   3,  -3,
        -14,   2, -11,  -2,  -5,   2,  14,   5,
        -35,  -8,  11,   2,   8,  15,  -3,   1,
         -1, -18,  -9,  10, -15, -25, -31, -50
    },
    // KING
    {
        -65,  23,  16, -15, -56, -34,   2,  13,
         29,  -1, -20,  -7,  -8,  -4, -38, -29,
         -9,  24,   2, -16, -20,   6,  22, -22,
        -17, -20, -12, -27, -30, -25, -14, -36,
        -49,  -1, -27, -39, -46, -44, -33, -51,
        -14, -14, -22, -46, -44, -30, -15, -27,
          1,   7,  -8, -64, -43, -16,   9,   8,
        -15,  36,  12, -54,   8, -28,  24,  14
    }
};

constexpr int EG_PSQT[6][64] = {
    // PAWN
    {
          0,   0,   0,   0,   0,   0,   0,   0,
        178, 173, 158, 134, 147, 132, 165, 187,
         94, 100,  85,  67,  56,  53,  82,  84,
         32,  24,  13,   5,  -2,   4,  17,  17,
         13,   9,  -3,  -7,  -7,  -8,   3,  -1,
          4,   7,  -6,   1,   0,  -5,  -1,  -8,
         13,   8,   8,  10,  13,   0,   2,  -7,
          0,   0,   0,   0,   0,   0,   0,   0
    },
    // KNIGHT
    {
        -58, -38, -13, -28, -31, -27, -63, -99,
        -25,  -8, -25,  -2,  -9, -25, -24, -52,
        -24, -20,  10,   9,  -1,  -9, -19, -41,
        -17,   3,  22,  22,  22,  11,   8, -18,
        -18,  -6,  16,  25,  16,  17,   4, -18,
        -23,  -3,  -1,  15,  10,  -3, -20, -22,
        -42, -20, -10,  -5,  -2, -20, -23, -44,
        -29, -51, -23, -15, -22, -18, -50, -64
    },
    // BISHOP
    {
        -14, -21, -11,  -8, -7,  -9, -17, -24,
         -8,  -4,   7, -12, -3, -13,  -4, -14,
          2,  -8,   0,  -1, -2,   6,   0,   4,
         -3,   9,  12,   9, 14,  10,   3,   2,
         -6,   3,  13,  19,  7,  10,  -3,  -9,
        -12,  -3,   8,  10, 13,   3,  -7, -15,
        -14, -18,  -7,  -1,  4,  -9, -15, -27,
        -23,  -9, -23,  -5, -9, -16,  -5, -17
    },
    // ROOK
    {
        13, 10, 18, 15, 12,  12,   8,   5,
        11, 13, 13, 11, -3,   3,   8,   3,
         7,  7,  7,  5,  4,  -3,  -5,  -3,
         4,  3, 13,  1,  2,   1,  -1,   2,
         3,  5,  8,  4, -5,  -6,  -8, -11,
        -4,  0, -5, -1, -7, -12,  -8, -16,
        -6, -6,  0,  2, -9,  -9, -11,  -3,
        -9,  2,  3, -1, -5, -13,   4, -20
    },
    // QUEEN
    {
         -9,  22,  22,  27,  27,  19,  10,  20,
        -17,  20,  32,  41,  58,  25,  30,   0,
        -20,   6,   9,  49,  47,  35,  19,   9,
          3,  22,  24,  45,  57,  40,  57,  36,
        -18,  28,  19,  47,  31,  34,  39,  23,
        -16, -27,  15,   6,   9,  17,  10,   5,
        -22, -23, -30, -16, -16, -23, -36, -32,
        -33, -28, -22, -43,  -5, -32, -20, -41
    },
    // KING
    {
        -74, -35, -18, -18, -11,  15,   4, -17,
        -12,  17,  14,  17,  17,  38,  23,  11,
         10,  17,  23,  15,  20,  45,  44,  13,
         -8,  22,  24,  27,  26,  33,  26,   3,
        -18,  -4,  21,  24,  27,  23,   9, -11,
        -19,  -3,  11,  21,  23,  16,   7,  -9,
        -27, -11,   4,  13,  14,   4,  -5, -17,
        -53, -34, -21, -11, -28, -14, -24, -43
    }
};

U64 FILE_MASK[8];
U64 ADJ_FILE_MASK[8];
U64 PASSED_MASK[2][64];
U64 OUTPOST_MASK[2][64];
U64 KING_ZONE[64];

constexpr int PASSED_MG[8] = { 0, 6, 12, 20, 34, 58, 92, 0 };
constexpr int PASSED_EG[8] = { 0, 12, 22, 36, 64, 110, 175, 0 };

constexpr int MOB_MG[6] = { 0, 4, 5, 3, 2, 0 };
constexpr int MOB_EG[6] = { 0, 4, 5, 4, 3, 0 };

inline int manhattan_dist(int s1, int s2) {
    return std::abs(file_of(s1) - file_of(s2)) + std::abs(rank_of(s1) - rank_of(s2));
}

inline int center_dist(int sq) {
    return std::abs(2 * file_of(sq) - 7) + std::abs(2 * rank_of(sq) - 7);
}

} // namespace

void init_eval() {
    static bool initialized = false;
    if (initialized) return;
    initialized = true;

    for (int f = 0; f < 8; ++f) {
        FILE_MASK[f] = FILE_A << f;
        ADJ_FILE_MASK[f] = 0;
        if (f > 0) ADJ_FILE_MASK[f] |= FILE_A << (f - 1);
        if (f < 7) ADJ_FILE_MASK[f] |= FILE_A << (f + 1);
    }

    for (int sq = 0; sq < 64; ++sq) {
        int f = file_of(sq);
        int r = rank_of(sq);

        U64 files = FILE_MASK[f] | ADJ_FILE_MASK[f];
        U64 ahead_w = 0, ahead_b = 0;
        for (int rr = r + 1; rr < 8; ++rr) ahead_w |= (RANK_1 << (rr * 8));
        for (int rr = r - 1; rr >= 0; --rr) ahead_b |= (RANK_1 << (rr * 8));

        PASSED_MASK[WHITE][sq] = files & ahead_w;
        PASSED_MASK[BLACK][sq] = files & ahead_b;

        OUTPOST_MASK[WHITE][sq] = ADJ_FILE_MASK[f] & ahead_w;
        OUTPOST_MASK[BLACK][sq] = ADJ_FILE_MASK[f] & ahead_b;

        KING_ZONE[sq] = KING_ATTACKS[sq] | (1ULL << sq);
    }
}

int evaluate(const Board& board) {
    if (nnue::is_loaded()) {
        return nnue::evaluate(board);
    }
    init_eval();

    int mg[2] = {0, 0};
    int eg[2] = {0, 0};
    int phase = 0;

    U64 wp = board.pieces[W_PAWN];
    U64 bp = board.pieces[B_PAWN];
    U64 pawns_bb[2] = { wp, bp };

    U64 pawn_att[2] = {
        ((wp & ~FILE_A) << 7) | ((wp & ~FILE_H) << 9),
        ((bp & ~FILE_H) >> 7) | ((bp & ~FILE_A) >> 9)
    };

    // Phalanx (horizontally connected) pawns
    U64 phalanx_w = wp & ((wp & ~FILE_H) << 1);
    U64 phalanx_b = bp & ((bp & ~FILE_H) << 1);
    mg[WHITE] += popcount(phalanx_w) * 10;
    eg[WHITE] += popcount(phalanx_w) * 14;
    mg[BLACK] += popcount(phalanx_b) * 10;
    eg[BLACK] += popcount(phalanx_b) * 14;

    int wksq = board.king_sq(WHITE);
    int bksq = board.king_sq(BLACK);
    int ksq_arr[2] = { wksq, bksq };
    U64 kzone[2] = { KING_ZONE[wksq], KING_ZONE[bksq] };
    int king_attack_units[2] = {0, 0};

    U64 minor_att[2] = {0, 0};
    U64 rook_att[2] = {0, 0};
    U64 all_att[2] = { pawn_att[WHITE], pawn_att[BLACK] };

    for (int c_int = 0; c_int < 2; ++c_int) {
        Color c = Color(c_int);
        Color them = ~c;
        U64 my_pawns = pawns_bb[c];
        U64 enemy_pawns = pawns_bb[them];
        U64 mobility_safe = ~(board.occ[c] | pawn_att[them]);

        // Bishop pair
        if (popcount(board.pieces[make_piece(c, BISHOP)]) >= 2) {
            mg[c] += 36;
            eg[c] += 56;
        }

        // Pawns
        U64 bb = my_pawns;
        while (bb) {
            int sq = pop_lsb(bb);
            int psq = (c == WHITE) ? (sq ^ 56) : sq;
            mg[c] += MG_VALUE[PAWN] + MG_PSQT[PAWN][psq];
            eg[c] += EG_VALUE[PAWN] + EG_PSQT[PAWN][psq];

            int f = file_of(sq);
            int rel_rank = (c == WHITE) ? rank_of(sq) : (7 - rank_of(sq));

            // Supported pawn
            if (PAWN_ATTACKS[them][sq] & my_pawns) {
                mg[c] += 6 + rel_rank * 2;
                eg[c] += 8 + rel_rank * 2;
            }
            // Isolated pawn
            if (!(my_pawns & ADJ_FILE_MASK[f])) {
                mg[c] -= 12;
                eg[c] -= 16;
            }
            // Doubled pawn
            if (popcount(my_pawns & FILE_MASK[f]) > 1) {
                mg[c] -= 10;
                eg[c] -= 18;
            }
            // Passed pawn
            if (!(enemy_pawns & PASSED_MASK[c][sq])) {
                int pmg = PASSED_MG[rel_rank];
                int peg = PASSED_EG[rel_rank];
                if (PAWN_ATTACKS[them][sq] & my_pawns) {
                    pmg += 14;
                    peg += 24;
                }
                int stop_sq = sq + (c == WHITE ? 8 : -8);
                if (stop_sq >= 0 && stop_sq < 64) {
                    peg += (manhattan_dist(ksq_arr[them], stop_sq) * 4 - manhattan_dist(ksq_arr[c], stop_sq) * 2) * rel_rank / 3;
                    if (!(board.occ[2] & (1ULL << stop_sq))) {
                        peg += rel_rank * 3;
                    }
                }
                mg[c] += pmg;
                eg[c] += peg;
            }
        }

        // Knights
        bb = board.pieces[make_piece(c, KNIGHT)];
        while (bb) {
            int sq = pop_lsb(bb);
            int psq = (c == WHITE) ? (sq ^ 56) : sq;
            mg[c] += MG_VALUE[KNIGHT] + MG_PSQT[KNIGHT][psq];
            eg[c] += EG_VALUE[KNIGHT] + EG_PSQT[KNIGHT][psq];
            phase += PHASE_WEIGHT[KNIGHT];

            U64 att = KNIGHT_ATTACKS[sq];
            minor_att[c] |= att;
            all_att[c] |= att;

            int mob = popcount(att & mobility_safe);
            mg[c] += (mob - 4) * MOB_MG[KNIGHT];
            eg[c] += (mob - 4) * MOB_EG[KNIGHT];

            if (att & kzone[them]) {
                king_attack_units[them] += 2 * popcount(att & kzone[them]);
            }

            int rel_rank = (c == WHITE) ? rank_of(sq) : (7 - rank_of(sq));
            if (rel_rank >= 3 && rel_rank <= 5 &&
                (PAWN_ATTACKS[them][sq] & my_pawns) &&
                !(OUTPOST_MASK[c][sq] & enemy_pawns)) {
                mg[c] += 26;
                eg[c] += 14;
            }
        }

        // Bishops
        bb = board.pieces[make_piece(c, BISHOP)];
        while (bb) {
            int sq = pop_lsb(bb);
            int psq = (c == WHITE) ? (sq ^ 56) : sq;
            mg[c] += MG_VALUE[BISHOP] + MG_PSQT[BISHOP][psq];
            eg[c] += EG_VALUE[BISHOP] + EG_PSQT[BISHOP][psq];
            phase += PHASE_WEIGHT[BISHOP];

            U64 att = bishop_attacks(sq, board.occ[2]);
            minor_att[c] |= att;
            all_att[c] |= att;

            int mob = popcount(att & mobility_safe);
            mg[c] += (mob - 6) * MOB_MG[BISHOP];
            eg[c] += (mob - 6) * MOB_EG[BISHOP];

            if (att & kzone[them]) {
                king_attack_units[them] += 2 * popcount(att & kzone[them]);
            }
        }

        // Rooks
        U64 rooks = board.pieces[make_piece(c, ROOK)];
        bb = rooks;
        while (bb) {
            int sq = pop_lsb(bb);
            int psq = (c == WHITE) ? (sq ^ 56) : sq;
            mg[c] += MG_VALUE[ROOK] + MG_PSQT[ROOK][psq];
            eg[c] += EG_VALUE[ROOK] + EG_PSQT[ROOK][psq];
            phase += PHASE_WEIGHT[ROOK];

            U64 att = rook_attacks(sq, board.occ[2]);
            rook_att[c] |= att;
            all_att[c] |= att;

            int mob = popcount(att & mobility_safe);
            mg[c] += (mob - 7) * MOB_MG[ROOK];
            eg[c] += (mob - 7) * MOB_EG[ROOK];

            if (att & kzone[them]) {
                king_attack_units[them] += 3 * popcount(att & kzone[them]);
            }

            int f = file_of(sq);
            if (!(my_pawns & FILE_MASK[f])) {
                if (!(enemy_pawns & FILE_MASK[f])) {
                    mg[c] += 26;
                    eg[c] += 14;
                } else {
                    mg[c] += 14;
                    eg[c] += 7;
                }
            }
            if (popcount(rooks & FILE_MASK[f]) >= 2) {
                mg[c] += 12;
                eg[c] += 8;
            }
            int rel_rank = (c == WHITE) ? rank_of(sq) : (7 - rank_of(sq));
            if (rel_rank == 6) {
                mg[c] += 20;
                eg[c] += 26;
            }
        }

        // Queens
        bb = board.pieces[make_piece(c, QUEEN)];
        while (bb) {
            int sq = pop_lsb(bb);
            int psq = (c == WHITE) ? (sq ^ 56) : sq;
            mg[c] += MG_VALUE[QUEEN] + MG_PSQT[QUEEN][psq];
            eg[c] += EG_VALUE[QUEEN] + EG_PSQT[QUEEN][psq];
            phase += PHASE_WEIGHT[QUEEN];

            U64 att = queen_attacks(sq, board.occ[2]);
            all_att[c] |= att;

            int mob = popcount(att & mobility_safe);
            mg[c] += (mob - 14) * MOB_MG[QUEEN];
            eg[c] += (mob - 14) * MOB_EG[QUEEN];

            if (att & kzone[them]) {
                king_attack_units[them] += 4 * popcount(att & kzone[them]);
            }
        }

        // King
        int ksq = ksq_arr[c];
        int psq = (c == WHITE) ? (ksq ^ 56) : ksq;
        mg[c] += MG_PSQT[KING][psq];
        eg[c] += EG_PSQT[KING][psq];
        all_att[c] |= KING_ATTACKS[ksq];

        int kf = file_of(ksq);
        int kr = rank_of(ksq);
        int shield_r1 = (c == WHITE) ? kr + 1 : kr - 1;
        int shield_r2 = (c == WHITE) ? kr + 2 : kr - 2;
        for (int df = -1; df <= 1; ++df) {
            int nf = kf + df;
            if (nf < 0 || nf > 7) continue;
            if (shield_r1 >= 0 && shield_r1 < 8 && (my_pawns & (1ULL << make_sq(nf, shield_r1)))) {
                mg[c] += 15;
            } else if (shield_r2 >= 0 && shield_r2 < 8 && (my_pawns & (1ULL << make_sq(nf, shield_r2)))) {
                mg[c] += 8;
            } else if ((c == WHITE && kr <= 1) || (c == BLACK && kr >= 6)) {
                mg[c] -= 11;
            }
        }
    }

    // Threats
    for (int c_int = 0; c_int < 2; ++c_int) {
        Color c = Color(c_int);
        Color them = ~c;
        U64 enemy_minors = board.pieces[make_piece(them, KNIGHT)] | board.pieces[make_piece(them, BISHOP)];
        U64 enemy_rooks  = board.pieces[make_piece(them, ROOK)];
        U64 enemy_queens = board.pieces[make_piece(them, QUEEN)];

        mg[c] += popcount(pawn_att[c] & enemy_minors) * 24;
        eg[c] += popcount(pawn_att[c] & enemy_minors) * 20;
        mg[c] += popcount(pawn_att[c] & enemy_rooks) * 32;
        eg[c] += popcount(pawn_att[c] & enemy_rooks) * 26;
        mg[c] += popcount(pawn_att[c] & enemy_queens) * 42;

        mg[c] += popcount(minor_att[c] & enemy_rooks) * 20;
        eg[c] += popcount(minor_att[c] & enemy_rooks) * 18;
        mg[c] += popcount(minor_att[c] & enemy_queens) * 30;

        mg[c] += popcount(rook_att[c] & enemy_queens) * 24;

        U64 enemy_non_pawn = board.occ[them] ^ pawns_bb[them] ^ (1ULL << ksq_arr[them]);
        U64 hanging = enemy_non_pawn & all_att[c] & ~all_att[them];
        mg[c] += popcount(hanging) * 18;
        eg[c] += popcount(hanging) * 18;
    }

    // King danger (quadratic scaling in MG)
    for (int c = 0; c < 2; ++c) {
        int u = std::min(king_attack_units[c], 22);
        mg[c] -= (u * u) / 2;
    }

    phase = std::clamp(phase, 0, 24);
    int mg_diff = mg[board.side] - mg[~board.side];
    int eg_diff = eg[board.side] - eg[~board.side];

    // Opposite-Colored Bishops drawishness scaling in pure OCB endgames
    if (phase == 2 &&
        popcount(board.pieces[W_BISHOP]) == 1 &&
        popcount(board.pieces[B_BISHOP]) == 1) {
        bool w_dark = (board.pieces[W_BISHOP] & DARK_SQUARES) != 0;
        bool b_dark = (board.pieces[B_BISHOP] & DARK_SQUARES) != 0;
        if (w_dark != b_dark) {
            int pawn_diff = std::abs(popcount(wp) - popcount(bp));
            if (pawn_diff <= 2) {
                eg_diff = (eg_diff * (pawn_diff <= 1 ? 45 : 65)) / 100;
            }
        }
    }

    // Endgame Mop-Up: drive enemy king to corner and bring own king closer to force mate faster
    if (phase <= 4 && std::abs(eg_diff) > 250 && popcount(wp | bp) <= 2) {
        Color win = (eg_diff > 0) ? board.side : ~board.side;
        Color lose = ~win;
        int w_ksq = ksq_arr[win];
        int l_ksq = ksq_arr[lose];
        int mopup = center_dist(l_ksq) * 9 + (14 - manhattan_dist(w_ksq, l_ksq)) * 5;
        mopup = (mopup * (6 - phase)) / 6;
        if (eg_diff > 0) eg_diff += mopup;
        else eg_diff -= mopup;
    }

    int score = (mg_diff * phase + eg_diff * (24 - phase)) / 24;
    return score + 12; // tempo
}

} // namespace titan
