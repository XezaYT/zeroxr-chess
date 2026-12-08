#include "board.hpp"
#include "eval.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

using namespace titan;

namespace {

constexpr U64 DARK_SQUARES = 0xAA55AA55AA55AA55ULL;
constexpr int PHASE_WEIGHT[6] = { 0, 1, 1, 2, 4, 0 };

constexpr float INIT_MG_VAL[5] = { 82, 337, 365, 477, 1025 };
constexpr float INIT_EG_VAL[5] = { 94, 281, 297, 512,  936 };

constexpr int INIT_MG_PSQT[6][64] = {
    { 0,0,0,0,0,0,0,0, 98,134,61,95,68,126,34,-11, -6,7,26,31,65,56,25,-20, -14,13,6,21,23,12,17,-23, -27,-2,-5,12,17,6,10,-25, -26,-4,-4,-10,3,3,33,-12, -35,-1,-20,-23,-15,24,38,-22, 0,0,0,0,0,0,0,0 },
    { -167,-89,-34,-49,61,-97,-15,-107, -73,-41,72,36,23,62,7,-17, -47,60,37,65,84,129,73,44, -9,17,19,53,37,69,18,22, -13,4,16,13,28,19,21,-8, -23,-9,12,10,19,17,25,-16, -29,-53,-12,-3,-1,18,-14,-19, -105,-21,-58,-33,-17,-28,-19,-23 },
    { -29,4,-82,-37,-25,-42,7,-8, -26,16,-18,-13,30,59,18,-47, -16,37,43,40,35,50,37,-2, -4,5,19,50,37,37,7,-2, -6,13,13,26,34,12,10,4, 0,15,15,15,14,27,18,10, 4,15,16,0,7,21,33,1, -33,-3,-14,-21,-13,-12,-39,-21 },
    { 32,42,32,51,63,9,31,43, 27,32,58,62,80,67,26,44, -5,19,26,36,17,45,61,16, -24,-11,7,26,24,35,-8,-20, -36,-26,-12,-1,9,-7,6,-23, -45,-25,-16,-17,3,0,-5,-33, -44,-16,-20,-9,-1,11,-6,-71, -19,-13,1,17,16,7,-37,-26 },
    { -28,0,29,12,59,44,43,45, -24,-39,-5,1,-16,57,28,54, -13,-17,7,8,29,56,47,57, -27,-27,-16,-16,-1,17,-2,1, -9,-26,-9,-10,-2,-4,3,-3, -14,2,-11,-2,-5,2,14,5, -35,-8,11,2,8,15,-3,1, -1,-18,-9,10,-15,-25,-31,-50 },
    { -65,23,16,-15,-56,-34,2,13, 29,-1,-20,-7,-8,-4,-38,-29, -9,24,2,-16,-20,6,22,-22, -17,-20,-12,-27,-30,-25,-14,-36, -49,-1,-27,-39,-46,-44,-33,-51, -14,-14,-22,-46,-44,-30,-15,-27, 1,7,-8,-64,-43,-16,9,8, -15,36,12,-54,8,-28,24,14 }
};

constexpr int INIT_EG_PSQT[6][64] = {
    { 0,0,0,0,0,0,0,0, 178,173,158,134,147,132,165,187, 94,100,85,67,56,53,82,84, 32,24,13,5,-2,4,17,17, 13,9,-3,-7,-7,-8,3,-1, 4,7,-6,1,0,-5,-1,-8, 13,8,8,10,13,0,2,-7, 0,0,0,0,0,0,0,0 },
    { -58,-38,-13,-28,-31,-27,-63,-99, -25,-8,-25,-2,-9,-25,-24,-52, -24,-20,10,9,-1,-9,-19,-41, -17,3,22,22,22,11,8,-18, -18,-6,16,25,16,17,4,-18, -23,-3,-1,15,10,-3,-20,-22, -42,-20,-10,-5,-2,-20,-23,-44, -29,-51,-23,-15,-22,-18,-50,-64 },
    { -14,-21,-11,-8,-7,-9,-17,-24, -8,-4,7,-12,-3,-13,-4,-14, 2,-8,0,-1,-2,6,0,4, -3,9,12,9,14,10,3,2, -6,3,13,19,7,10,-3,-9, -12,-3,8,10,13,3,-7,-15, -14,-18,-7,-1,4,-9,-15,-27, -23,-9,-23,-5,-9,-16,-5,-17 },
    { 13,10,18,15,12,12,8,5, 11,13,13,11,-3,3,8,3, 7,7,7,5,4,-3,-5,-3, 4,3,13,1,2,1,-1,2, 3,5,8,4,-5,-6,-8,-11, -4,0,-5,-1,-7,-12,-8,-16, -6,-6,0,2,-9,-9,-11,-3, -9,2,3,-1,-5,-13,4,-20 },
    { -9,22,22,27,27,19,10,20, -17,20,32,41,58,25,30,0, -20,6,9,49,47,35,19,9, 3,22,24,45,57,40,57,36, -18,28,19,47,31,34,39,23, -16,-27,15,6,9,17,10,5, -22,-23,-30,-16,-16,-23,-36,-32, -33,-28,-22,-43,-5,-32,-20,-41 },
    { -74,-35,-18,-18,-11,15,4,-17, -12,17,14,17,17,38,23,11, 10,17,23,15,20,45,44,13, -8,22,24,27,26,33,26,3, -18,-4,21,24,27,23,9,-11, -19,-3,11,21,23,16,7,-9, -27,-11,4,13,14,4,-5,-17, -53,-34,-21,-11,-28,-14,-24,-43 }
};

enum ParamOffsets {
    OFF_MG_VAL = 0,         // 5
    OFF_EG_VAL = 5,         // 5
    OFF_MG_PSQT = 10,       // 384
    OFF_EG_PSQT = 394,      // 384
    OFF_EXTRA = 778,        // 58
    TOTAL_PARAMS = 836
};

// Extra param indices (relative to OFF_EXTRA)
enum ExtraIdx {
    EX_BPAIR_MG = 0, EX_BPAIR_EG,
    EX_PHALANX_MG, EX_PHALANX_EG,
    EX_SUPP_MG, EX_SUPP_EG,
    EX_ISO_MG, EX_ISO_EG,
    EX_DBL_MG, EX_DBL_EG,
    EX_PASS_MG0, // 6 entries (ranks 1..6)
    EX_PASS_EG0 = EX_PASS_MG0 + 6, // 6 entries
    EX_PASS_PROT_MG = EX_PASS_EG0 + 6, EX_PASS_PROT_EG,
    EX_MOB_MG0, // 4 entries (N,B,R,Q)
    EX_MOB_EG0 = EX_MOB_MG0 + 4, // 4 entries
    EX_OUTPOST_MG = EX_MOB_EG0 + 4, EX_OUTPOST_EG,
    EX_ROOK_OPEN_MG, EX_ROOK_OPEN_EG,
    EX_ROOK_SEMI_MG, EX_ROOK_SEMI_EG,
    EX_ROOK_BATT_MG, EX_ROOK_BATT_EG,
    EX_ROOK_7TH_MG, EX_ROOK_7TH_EG,
    EX_SHIELD1_MG, EX_SHIELD2_MG, EX_SHIELD_MISS_MG,
    EX_THREAT_PM_MG, EX_THREAT_PM_EG,
    EX_THREAT_PR_MG, EX_THREAT_PR_EG,
    EX_THREAT_PQ_MG,
    EX_THREAT_MR_MG, EX_THREAT_MR_EG,
    EX_THREAT_MQ_MG,
    EX_THREAT_RQ_MG,
    EX_HANG_MG, EX_HANG_EG,
    EX_KDANGER_MG,
    EX_TEMPO,
    EX_COUNT
};

static_assert(EX_COUNT == 58, "Extra param count mismatch");

U64 FILE_MASK[8], ADJ_FILE_MASK[8], PASSED_MASK[2][64], OUTPOST_MASK[2][64], KING_ZONE[64];

void init_masks() {
    for (int f = 0; f < 8; ++f) {
        FILE_MASK[f] = FILE_A << f;
        ADJ_FILE_MASK[f] = 0;
        if (f > 0) ADJ_FILE_MASK[f] |= FILE_A << (f - 1);
        if (f < 7) ADJ_FILE_MASK[f] |= FILE_A << (f + 1);
    }
    for (int sq = 0; sq < 64; ++sq) {
        int f = file_of(sq), r = rank_of(sq);
        U64 files = FILE_MASK[f] | ADJ_FILE_MASK[f];
        U64 aw = 0, ab = 0;
        for (int rr = r + 1; rr < 8; ++rr) aw |= (RANK_1 << (rr * 8));
        for (int rr = r - 1; rr >= 0; --rr) ab |= (RANK_1 << (rr * 8));
        PASSED_MASK[WHITE][sq] = files & aw;
        PASSED_MASK[BLACK][sq] = files & ab;
        OUTPOST_MASK[WHITE][sq] = ADJ_FILE_MASK[f] & aw;
        OUTPOST_MASK[BLACK][sq] = ADJ_FILE_MASK[f] & ab;
        KING_ZONE[sq] = KING_ATTACKS[sq] | (1ULL << sq);
    }
}

struct Term {
    uint16_t idx;
    float coeff;
};

struct SparsePos {
    std::vector<Term> terms;
    float target_wdl;
};

void add_term(std::vector<Term>& vec, uint16_t idx, float coeff) {
    if (std::abs(coeff) < 1e-6f) return;
    for (auto& t : vec) {
        if (t.idx == idx) { t.coeff += coeff; return; }
    }
    vec.push_back({idx, coeff});
}

SparsePos extract_features(const Board& board, int score_cp, int wdl) {
    float raw_mg[TOTAL_PARAMS]{};
    float raw_eg[TOTAL_PARAMS]{};
    int phase = 0;

    U64 wp = board.pieces[W_PAWN];
    U64 bp = board.pieces[B_PAWN];
    U64 pawns_bb[2] = { wp, bp };
    U64 pawn_att[2] = {
        ((wp & ~FILE_A) << 7) | ((wp & ~FILE_H) << 9),
        ((bp & ~FILE_H) >> 7) | ((bp & ~FILE_A) >> 9)
    };

    int wksq = board.king_sq(WHITE);
    int bksq = board.king_sq(BLACK);
    int ksq_arr[2] = { wksq, bksq };
    U64 kzone[2] = { KING_ZONE[wksq], KING_ZONE[bksq] };
    int king_attack_units[2] = {0, 0};
    U64 minor_att[2] = {0, 0}, rook_att[2] = {0, 0}, all_att[2] = { pawn_att[WHITE], pawn_att[BLACK] };

    for (int c_int = 0; c_int < 2; ++c_int) {
        Color c = Color(c_int);
        Color them = ~c;
        float s = (c == board.side) ? 1.0f : -1.0f;
        U64 my_pawns = pawns_bb[c];
        U64 enemy_pawns = pawns_bb[them];
        U64 mob_safe = ~(board.occ[c] | pawn_att[them]);

        U64 phalanx = my_pawns & ((my_pawns & ~FILE_H) << 1);
        raw_mg[OFF_EXTRA + EX_PHALANX_MG] += s * popcount(phalanx);
        raw_eg[OFF_EXTRA + EX_PHALANX_EG] += s * popcount(phalanx);

        if (popcount(board.pieces[make_piece(c, BISHOP)]) >= 2) {
            raw_mg[OFF_EXTRA + EX_BPAIR_MG] += s;
            raw_eg[OFF_EXTRA + EX_BPAIR_EG] += s;
        }

        U64 bb = my_pawns;
        while (bb) {
            int sq = pop_lsb(bb);
            int psq = (c == WHITE) ? (sq ^ 56) : sq;
            raw_mg[OFF_MG_VAL + PAWN] += s;
            raw_eg[OFF_EG_VAL + PAWN] += s;
            raw_mg[OFF_MG_PSQT + PAWN * 64 + psq] += s;
            raw_eg[OFF_EG_PSQT + PAWN * 64 + psq] += s;

            int f = file_of(sq);
            int rr = (c == WHITE) ? rank_of(sq) : (7 - rank_of(sq));
            if (PAWN_ATTACKS[them][sq] & my_pawns) {
                raw_mg[OFF_EXTRA + EX_SUPP_MG] += s;
                raw_eg[OFF_EXTRA + EX_SUPP_EG] += s;
            }
            if (!(my_pawns & ADJ_FILE_MASK[f])) {
                raw_mg[OFF_EXTRA + EX_ISO_MG] -= s;
                raw_eg[OFF_EXTRA + EX_ISO_EG] -= s;
            }
            if (popcount(my_pawns & FILE_MASK[f]) > 1) {
                raw_mg[OFF_EXTRA + EX_DBL_MG] -= s;
                raw_eg[OFF_EXTRA + EX_DBL_EG] -= s;
            }
            if (!(enemy_pawns & PASSED_MASK[c][sq]) && rr >= 1 && rr <= 6) {
                raw_mg[OFF_EXTRA + EX_PASS_MG0 + (rr - 1)] += s;
                raw_eg[OFF_EXTRA + EX_PASS_EG0 + (rr - 1)] += s;
                if (PAWN_ATTACKS[them][sq] & my_pawns) {
                    raw_mg[OFF_EXTRA + EX_PASS_PROT_MG] += s;
                    raw_eg[OFF_EXTRA + EX_PASS_PROT_EG] += s;
                }
            }
        }

        bb = board.pieces[make_piece(c, KNIGHT)];
        while (bb) {
            int sq = pop_lsb(bb);
            int psq = (c == WHITE) ? (sq ^ 56) : sq;
            raw_mg[OFF_MG_VAL + KNIGHT] += s;
            raw_eg[OFF_EG_VAL + KNIGHT] += s;
            raw_mg[OFF_MG_PSQT + KNIGHT * 64 + psq] += s;
            raw_eg[OFF_EG_PSQT + KNIGHT * 64 + psq] += s;
            phase += PHASE_WEIGHT[KNIGHT];

            U64 att = KNIGHT_ATTACKS[sq];
            minor_att[c] |= att; all_att[c] |= att;
            int mob = popcount(att & mob_safe);
            raw_mg[OFF_EXTRA + EX_MOB_MG0 + 0] += s * (mob - 4);
            raw_eg[OFF_EXTRA + EX_MOB_EG0 + 0] += s * (mob - 4);
            if (att & kzone[them]) king_attack_units[them] += 2 * popcount(att & kzone[them]);

            int rr = (c == WHITE) ? rank_of(sq) : (7 - rank_of(sq));
            if (rr >= 3 && rr <= 5 && (PAWN_ATTACKS[them][sq] & my_pawns) && !(OUTPOST_MASK[c][sq] & enemy_pawns)) {
                raw_mg[OFF_EXTRA + EX_OUTPOST_MG] += s;
                raw_eg[OFF_EXTRA + EX_OUTPOST_EG] += s;
            }
        }

        bb = board.pieces[make_piece(c, BISHOP)];
        while (bb) {
            int sq = pop_lsb(bb);
            int psq = (c == WHITE) ? (sq ^ 56) : sq;
            raw_mg[OFF_MG_VAL + BISHOP] += s;
            raw_eg[OFF_EG_VAL + BISHOP] += s;
            raw_mg[OFF_MG_PSQT + BISHOP * 64 + psq] += s;
            raw_eg[OFF_EG_PSQT + BISHOP * 64 + psq] += s;
            phase += PHASE_WEIGHT[BISHOP];

            U64 att = bishop_attacks(sq, board.occ[2]);
            minor_att[c] |= att; all_att[c] |= att;
            int mob = popcount(att & mob_safe);
            raw_mg[OFF_EXTRA + EX_MOB_MG0 + 1] += s * (mob - 6);
            raw_eg[OFF_EXTRA + EX_MOB_EG0 + 1] += s * (mob - 6);
            if (att & kzone[them]) king_attack_units[them] += 2 * popcount(att & kzone[them]);
        }

        U64 rooks = board.pieces[make_piece(c, ROOK)];
        bb = rooks;
        while (bb) {
            int sq = pop_lsb(bb);
            int psq = (c == WHITE) ? (sq ^ 56) : sq;
            raw_mg[OFF_MG_VAL + ROOK] += s;
            raw_eg[OFF_EG_VAL + ROOK] += s;
            raw_mg[OFF_MG_PSQT + ROOK * 64 + psq] += s;
            raw_eg[OFF_EG_PSQT + ROOK * 64 + psq] += s;
            phase += PHASE_WEIGHT[ROOK];

            U64 att = rook_attacks(sq, board.occ[2]);
            rook_att[c] |= att; all_att[c] |= att;
            int mob = popcount(att & mob_safe);
            raw_mg[OFF_EXTRA + EX_MOB_MG0 + 2] += s * (mob - 7);
            raw_eg[OFF_EXTRA + EX_MOB_EG0 + 2] += s * (mob - 7);
            if (att & kzone[them]) king_attack_units[them] += 3 * popcount(att & kzone[them]);

            int f = file_of(sq);
            if (!(my_pawns & FILE_MASK[f])) {
                if (!(enemy_pawns & FILE_MASK[f])) {
                    raw_mg[OFF_EXTRA + EX_ROOK_OPEN_MG] += s;
                    raw_eg[OFF_EXTRA + EX_ROOK_OPEN_EG] += s;
                } else {
                    raw_mg[OFF_EXTRA + EX_ROOK_SEMI_MG] += s;
                    raw_eg[OFF_EXTRA + EX_ROOK_SEMI_EG] += s;
                }
            }
            if (popcount(rooks & FILE_MASK[f]) >= 2) {
                raw_mg[OFF_EXTRA + EX_ROOK_BATT_MG] += s;
                raw_eg[OFF_EXTRA + EX_ROOK_BATT_EG] += s;
            }
            int rr = (c == WHITE) ? rank_of(sq) : (7 - rank_of(sq));
            if (rr == 6) {
                raw_mg[OFF_EXTRA + EX_ROOK_7TH_MG] += s;
                raw_eg[OFF_EXTRA + EX_ROOK_7TH_EG] += s;
            }
        }

        bb = board.pieces[make_piece(c, QUEEN)];
        while (bb) {
            int sq = pop_lsb(bb);
            int psq = (c == WHITE) ? (sq ^ 56) : sq;
            raw_mg[OFF_MG_VAL + QUEEN] += s;
            raw_eg[OFF_EG_VAL + QUEEN] += s;
            raw_mg[OFF_MG_PSQT + QUEEN * 64 + psq] += s;
            raw_eg[OFF_EG_PSQT + QUEEN * 64 + psq] += s;
            phase += PHASE_WEIGHT[QUEEN];

            U64 att = queen_attacks(sq, board.occ[2]);
            all_att[c] |= att;
            int mob = popcount(att & mob_safe);
            raw_mg[OFF_EXTRA + EX_MOB_MG0 + 3] += s * (mob - 14);
            raw_eg[OFF_EXTRA + EX_MOB_EG0 + 3] += s * (mob - 14);
            if (att & kzone[them]) king_attack_units[them] += 4 * popcount(att & kzone[them]);
        }

        int ksq = ksq_arr[c];
        int psq = (c == WHITE) ? (ksq ^ 56) : ksq;
        raw_mg[OFF_MG_PSQT + KING * 64 + psq] += s;
        raw_eg[OFF_EG_PSQT + KING * 64 + psq] += s;
        all_att[c] |= KING_ATTACKS[ksq];

        int kf = file_of(ksq), kr = rank_of(ksq);
        int sr1 = (c == WHITE) ? kr + 1 : kr - 1;
        int sr2 = (c == WHITE) ? kr + 2 : kr - 2;
        for (int df = -1; df <= 1; ++df) {
            int nf = kf + df;
            if (nf < 0 || nf > 7) continue;
            if (sr1 >= 0 && sr1 < 8 && (my_pawns & (1ULL << make_sq(nf, sr1))))
                raw_mg[OFF_EXTRA + EX_SHIELD1_MG] += s;
            else if (sr2 >= 0 && sr2 < 8 && (my_pawns & (1ULL << make_sq(nf, sr2))))
                raw_mg[OFF_EXTRA + EX_SHIELD2_MG] += s;
            else if ((c == WHITE && kr <= 1) || (c == BLACK && kr >= 6))
                raw_mg[OFF_EXTRA + EX_SHIELD_MISS_MG] -= s;
        }
    }

    for (int c_int = 0; c_int < 2; ++c_int) {
        Color c = Color(c_int);
        Color them = ~c;
        float s = (c == board.side) ? 1.0f : -1.0f;
        U64 em = board.pieces[make_piece(them, KNIGHT)] | board.pieces[make_piece(them, BISHOP)];
        U64 er = board.pieces[make_piece(them, ROOK)];
        U64 eq = board.pieces[make_piece(them, QUEEN)];

        raw_mg[OFF_EXTRA + EX_THREAT_PM_MG] += s * popcount(pawn_att[c] & em);
        raw_eg[OFF_EXTRA + EX_THREAT_PM_EG] += s * popcount(pawn_att[c] & em);
        raw_mg[OFF_EXTRA + EX_THREAT_PR_MG] += s * popcount(pawn_att[c] & er);
        raw_eg[OFF_EXTRA + EX_THREAT_PR_EG] += s * popcount(pawn_att[c] & er);
        raw_mg[OFF_EXTRA + EX_THREAT_PQ_MG] += s * popcount(pawn_att[c] & eq);

        raw_mg[OFF_EXTRA + EX_THREAT_MR_MG] += s * popcount(minor_att[c] & er);
        raw_eg[OFF_EXTRA + EX_THREAT_MR_EG] += s * popcount(minor_att[c] & er);
        raw_mg[OFF_EXTRA + EX_THREAT_MQ_MG] += s * popcount(minor_att[c] & eq);
        raw_mg[OFF_EXTRA + EX_THREAT_RQ_MG] += s * popcount(rook_att[c] & eq);

        U64 enp = board.occ[them] ^ pawns_bb[them] ^ (1ULL << ksq_arr[them]);
        U64 hang = enp & all_att[c] & ~all_att[them];
        raw_mg[OFF_EXTRA + EX_HANG_MG] += s * popcount(hang);
        raw_eg[OFF_EXTRA + EX_HANG_EG] += s * popcount(hang);
    }

    int u_us = std::min(king_attack_units[board.side], 22);
    int u_th = std::min(king_attack_units[~board.side], 22);
    raw_mg[OFF_EXTRA + EX_KDANGER_MG] += float((u_th * u_th) / 2 - (u_us * u_us) / 2);

    phase = std::clamp(phase, 0, 24);
    float mg_w = float(phase) / 24.0f;
    float eg_w = float(24 - phase) / 24.0f;

    if (phase == 2 && popcount(board.pieces[W_BISHOP]) == 1 && popcount(board.pieces[B_BISHOP]) == 1) {
        bool wd = (board.pieces[W_BISHOP] & DARK_SQUARES) != 0;
        bool bd = (board.pieces[B_BISHOP] & DARK_SQUARES) != 0;
        if (wd != bd) {
            int pd = std::abs(popcount(wp) - popcount(bp));
            if (pd <= 2) eg_w *= (pd <= 1 ? 0.45f : 0.65f);
        }
    }

    SparsePos sp;
    for (int i = 0; i < TOTAL_PARAMS; ++i) {
        if (raw_mg[i] != 0.0f) add_term(sp.terms, uint16_t(i), raw_mg[i] * mg_w);
        if (raw_eg[i] != 0.0f) add_term(sp.terms, uint16_t(i), raw_eg[i] * eg_w);
    }
    add_term(sp.terms, OFF_EXTRA + EX_TEMPO, 1.0f);

    float sf_wdl = 1.0f / (1.0f + std::exp(-std::clamp(float(score_cp) / 400.0f, -15.0f, 15.0f)));
    sp.target_wdl = 0.85f * sf_wdl + 0.15f * (float(wdl) * 0.5f);
    return sp;
}

void init_params(std::vector<float>& w) {
    w.assign(TOTAL_PARAMS, 0.0f);
    for (int i = 0; i < 5; ++i) {
        w[OFF_MG_VAL + i] = INIT_MG_VAL[i];
        w[OFF_EG_VAL + i] = INIT_EG_VAL[i];
    }
    for (int p = 0; p < 6; ++p) {
        for (int sq = 0; sq < 64; ++sq) {
            w[OFF_MG_PSQT + p * 64 + sq] = float(INIT_MG_PSQT[p][sq]);
            w[OFF_EG_PSQT + p * 64 + sq] = float(INIT_EG_PSQT[p][sq]);
        }
    }
    w[OFF_EXTRA + EX_BPAIR_MG] = 36; w[OFF_EXTRA + EX_BPAIR_EG] = 56;
    w[OFF_EXTRA + EX_PHALANX_MG] = 10; w[OFF_EXTRA + EX_PHALANX_EG] = 14;
    w[OFF_EXTRA + EX_SUPP_MG] = 12; w[OFF_EXTRA + EX_SUPP_EG] = 14;
    w[OFF_EXTRA + EX_ISO_MG] = 12; w[OFF_EXTRA + EX_ISO_EG] = 16;
    w[OFF_EXTRA + EX_DBL_MG] = 10; w[OFF_EXTRA + EX_DBL_EG] = 18;
    const float pm[6] = {6, 12, 20, 34, 58, 92};
    const float pe[6] = {12, 22, 36, 64, 110, 175};
    for (int r = 0; r < 6; ++r) {
        w[OFF_EXTRA + EX_PASS_MG0 + r] = pm[r];
        w[OFF_EXTRA + EX_PASS_EG0 + r] = pe[r];
    }
    w[OFF_EXTRA + EX_PASS_PROT_MG] = 14; w[OFF_EXTRA + EX_PASS_PROT_EG] = 24;
    w[OFF_EXTRA + EX_MOB_MG0 + 0] = 4; w[OFF_EXTRA + EX_MOB_MG0 + 1] = 5;
    w[OFF_EXTRA + EX_MOB_MG0 + 2] = 3; w[OFF_EXTRA + EX_MOB_MG0 + 3] = 2;
    w[OFF_EXTRA + EX_MOB_EG0 + 0] = 4; w[OFF_EXTRA + EX_MOB_EG0 + 1] = 5;
    w[OFF_EXTRA + EX_MOB_EG0 + 2] = 4; w[OFF_EXTRA + EX_MOB_EG0 + 3] = 3;
    w[OFF_EXTRA + EX_OUTPOST_MG] = 26; w[OFF_EXTRA + EX_OUTPOST_EG] = 14;
    w[OFF_EXTRA + EX_ROOK_OPEN_MG] = 26; w[OFF_EXTRA + EX_ROOK_OPEN_EG] = 14;
    w[OFF_EXTRA + EX_ROOK_SEMI_MG] = 14; w[OFF_EXTRA + EX_ROOK_SEMI_EG] = 7;
    w[OFF_EXTRA + EX_ROOK_BATT_MG] = 12; w[OFF_EXTRA + EX_ROOK_BATT_EG] = 8;
    w[OFF_EXTRA + EX_ROOK_7TH_MG] = 20; w[OFF_EXTRA + EX_ROOK_7TH_EG] = 26;
    w[OFF_EXTRA + EX_SHIELD1_MG] = 15; w[OFF_EXTRA + EX_SHIELD2_MG] = 8; w[OFF_EXTRA + EX_SHIELD_MISS_MG] = 11;
    w[OFF_EXTRA + EX_THREAT_PM_MG] = 24; w[OFF_EXTRA + EX_THREAT_PM_EG] = 20;
    w[OFF_EXTRA + EX_THREAT_PR_MG] = 32; w[OFF_EXTRA + EX_THREAT_PR_EG] = 26;
    w[OFF_EXTRA + EX_THREAT_PQ_MG] = 42;
    w[OFF_EXTRA + EX_THREAT_MR_MG] = 20; w[OFF_EXTRA + EX_THREAT_MR_EG] = 18;
    w[OFF_EXTRA + EX_THREAT_MQ_MG] = 30;
    w[OFF_EXTRA + EX_THREAT_RQ_MG] = 24;
    w[OFF_EXTRA + EX_HANG_MG] = 18; w[OFF_EXTRA + EX_HANG_EG] = 18;
    w[OFF_EXTRA + EX_KDANGER_MG] = 1.0f;
    w[OFF_EXTRA + EX_TEMPO] = 12.0f;
}

} // namespace

int main(int argc, char** argv) {
    init_tables();
    init_masks();

    std::string in_txt = (argc >= 2) ? argv[1] : "labeled.txt";
    std::string out_hpp = (argc >= 3) ? argv[2] : "src/tuned_eval.hpp";

    std::ifstream in(in_txt);
    if (!in) {
        std::cerr << "Cannot open " << in_txt << "\n";
        return 1;
    }

    std::vector<SparsePos> data;
    Board b;
    std::string line;
    while (std::getline(in, line)) {
        auto p1 = line.find('|');
        auto p2 = line.find('|', p1 + 1);
        if (p1 == std::string::npos || p2 == std::string::npos) continue;
        std::string fen = line.substr(0, p1);
        int cp = std::stoi(line.substr(p1 + 1, p2 - p1 - 1));
        int wdl = std::stoi(line.substr(p2 + 1));
        b.set_fen(fen);
        data.push_back(extract_features(b, cp, wdl));
    }

    std::mt19937 rng(42);
    std::shuffle(data.begin(), data.end(), rng);
    size_t val_n = std::max<size_t>(1000, data.size() / 10);
    size_t train_n = data.size() - val_n;

    std::vector<float> w, w_init, m(TOTAL_PARAMS, 0.0f), v(TOTAL_PARAMS, 0.0f);
    init_params(w);
    w_init = w;

    auto eval_loss = [&](size_t a, size_t b_end) {
        double sum = 0.0;
        for (size_t i = a; i < b_end; ++i) {
            float cp = 0.0f;
            for (const auto& t : data[i].terms) cp += w[t.idx] * t.coeff;
            float pred = 1.0f / (1.0f + std::exp(-std::clamp(cp / 400.0f, -15.0f, 15.0f)));
            float d = pred - data[i].target_wdl;
            sum += double(d * d);
        }
        return sum / double(b_end - a);
    };

    std::cout << "Loaded " << data.size() << " positions | Initial (PeSTO) val_loss = "
              << eval_loss(train_n, data.size()) << "\n";

    std::vector<float> best_w = w;
    double best_vl = eval_loss(train_n, data.size());

    std::vector<size_t> order(train_n);
    for (size_t i = 0; i < train_n; ++i) order[i] = i;

    const int epochs = 60;
    const int batch_size = 512;
    const float anchor_wd = 5e-6f;
    int step = 0;

    for (int ep = 1; ep <= epochs; ++ep) {
        std::shuffle(order.begin(), order.end(), rng);
        float lr = 2.0f * (0.1f + 0.9f * (1.0f - float(ep - 1) / epochs));

        for (size_t start = 0; start < train_n; start += batch_size) {
            size_t end = std::min(train_n, start + batch_size);
            std::vector<float> grad(TOTAL_PARAMS, 0.0f);

            for (size_t idx = start; idx < end; ++idx) {
                const auto& sp = data[order[idx]];
                float cp = 0.0f;
                for (const auto& t : sp.terms) cp += w[t.idx] * t.coeff;
                float pred = 1.0f / (1.0f + std::exp(-std::clamp(cp / 400.0f, -15.0f, 15.0f)));
                float g_cp = 2.0f * (pred - sp.target_wdl) * pred * (1.0f - pred) / 400.0f;
                for (const auto& t : sp.terms) grad[t.idx] += g_cp * t.coeff;
            }

            step++;
            float bc1 = 1.0f - std::pow(0.9f, float(step));
            float bc2 = 1.0f - std::pow(0.999f, float(step));
            float inv_bs = 1.0f / float(end - start);

            for (int i = 0; i < TOTAL_PARAMS; ++i) {
                // Keep pawn rank 1/8 PSQTs at 0
                if ((i >= OFF_MG_PSQT && i < OFF_MG_PSQT + 64) || (i >= OFF_EG_PSQT && i < OFF_EG_PSQT + 64)) {
                    int sq = (i - OFF_MG_PSQT) % 64;
                    if (sq < 8 || sq >= 56) continue;
                }
                float gi = grad[i] * inv_bs + anchor_wd * (w[i] - w_init[i]);
                m[i] = 0.9f * m[i] + 0.1f * gi;
                v[i] = 0.999f * v[i] + 0.001f * gi * gi;
                float step_lr = (i == OFF_EXTRA + EX_KDANGER_MG) ? lr * 0.02f : lr;
                w[i] -= step_lr * (m[i] / bc1) / (std::sqrt(v[i] / bc2) + 1e-8f);
            }
            w[OFF_EXTRA + EX_KDANGER_MG] = std::clamp(w[OFF_EXTRA + EX_KDANGER_MG], 0.2f, 3.0f);
        }

        double vl = eval_loss(train_n, data.size());
        if (vl < best_vl) {
            best_vl = vl;
            best_w = w;
        }
        if (ep % 10 == 0 || ep == 1) {
            double tl = eval_loss(0, std::min<size_t>(train_n, 5000));
            std::cout << "Epoch " << ep << "/" << epochs << " | train_loss=" << tl
                      << " | val_loss=" << vl << "\n";
        }
    }

    // Export tuned_eval.hpp
    std::ofstream out(out_hpp);
    out << "#pragma once\n// Auto-generated Texel-tuned weights (distilled from Stockfish 19, best_val_loss="
        << best_vl << ")\n\n";
    out << "namespace titan::tuned {\n\n";
    out << "constexpr int MG_VALUE[6] = { ";
    for (int i = 0; i < 5; ++i) out << int(std::round(best_w[OFF_MG_VAL + i])) << ", ";
    out << "0 };\n";
    out << "constexpr int EG_VALUE[6] = { ";
    for (int i = 0; i < 5; ++i) out << int(std::round(best_w[OFF_EG_VAL + i])) << ", ";
    out << "0 };\n\n";

    auto dump_psqt = [&](const char* name, int offset) {
        out << "constexpr int " << name << "[6][64] = {\n";
        for (int p = 0; p < 6; ++p) {
            out << "    {\n";
            for (int r = 0; r < 8; ++r) {
                out << "        ";
                for (int f = 0; f < 8; ++f) {
                    out << int(std::round(best_w[offset + p * 64 + r * 8 + f]));
                    if (r < 7 || f < 7) out << ", ";
                }
                out << "\n";
            }
            out << "    }" << (p < 5 ? "," : "") << "\n";
        }
        out << "};\n\n";
    };
    dump_psqt("MG_PSQT", OFF_MG_PSQT);
    dump_psqt("EG_PSQT", OFF_EG_PSQT);

    auto emit = [&](const char* name, int ex_idx) {
        out << "constexpr int " << name << " = " << int(std::round(best_w[OFF_EXTRA + ex_idx])) << ";\n";
    };
    emit("BPAIR_MG", EX_BPAIR_MG); emit("BPAIR_EG", EX_BPAIR_EG);
    emit("PHALANX_MG", EX_PHALANX_MG); emit("PHALANX_EG", EX_PHALANX_EG);
    emit("SUPP_MG", EX_SUPP_MG); emit("SUPP_EG", EX_SUPP_EG);
    emit("ISO_MG", EX_ISO_MG); emit("ISO_EG", EX_ISO_EG);
    emit("DBL_MG", EX_DBL_MG); emit("DBL_EG", EX_DBL_EG);
    emit("PASS_PROT_MG", EX_PASS_PROT_MG); emit("PASS_PROT_EG", EX_PASS_PROT_EG);
    emit("OUTPOST_MG", EX_OUTPOST_MG); emit("OUTPOST_EG", EX_OUTPOST_EG);
    emit("ROOK_OPEN_MG", EX_ROOK_OPEN_MG); emit("ROOK_OPEN_EG", EX_ROOK_OPEN_EG);
    emit("ROOK_SEMI_MG", EX_ROOK_SEMI_MG); emit("ROOK_SEMI_EG", EX_ROOK_SEMI_EG);
    emit("ROOK_BATT_MG", EX_ROOK_BATT_MG); emit("ROOK_BATT_EG", EX_ROOK_BATT_EG);
    emit("ROOK_7TH_MG", EX_ROOK_7TH_MG); emit("ROOK_7TH_EG", EX_ROOK_7TH_EG);
    emit("SHIELD1_MG", EX_SHIELD1_MG); emit("SHIELD2_MG", EX_SHIELD2_MG); emit("SHIELD_MISS_MG", EX_SHIELD_MISS_MG);
    emit("THREAT_PM_MG", EX_THREAT_PM_MG); emit("THREAT_PM_EG", EX_THREAT_PM_EG);
    emit("THREAT_PR_MG", EX_THREAT_PR_MG); emit("THREAT_PR_EG", EX_THREAT_PR_EG);
    emit("THREAT_PQ_MG", EX_THREAT_PQ_MG);
    emit("THREAT_MR_MG", EX_THREAT_MR_MG); emit("THREAT_MR_EG", EX_THREAT_MR_EG);
    emit("THREAT_MQ_MG", EX_THREAT_MQ_MG);
    emit("THREAT_RQ_MG", EX_THREAT_RQ_MG);
    emit("HANG_MG", EX_HANG_MG); emit("HANG_EG", EX_HANG_EG);
    emit("TEMPO", EX_TEMPO);
    out << "constexpr int KDANGER_PCT = " << int(std::round(best_w[OFF_EXTRA + EX_KDANGER_MG] * 100.0f)) << ";\n";

    out << "constexpr int PASSED_MG[8] = { 0, ";
    for (int r = 0; r < 6; ++r) out << int(std::round(best_w[OFF_EXTRA + EX_PASS_MG0 + r])) << ", ";
    out << "0 };\n";
    out << "constexpr int PASSED_EG[8] = { 0, ";
    for (int r = 0; r < 6; ++r) out << int(std::round(best_w[OFF_EXTRA + EX_PASS_EG0 + r])) << ", ";
    out << "0 };\n";
    out << "constexpr int MOB_MG[6] = { 0, ";
    for (int i = 0; i < 4; ++i) out << int(std::round(best_w[OFF_EXTRA + EX_MOB_MG0 + i])) << ", ";
    out << "0 };\n";
    out << "constexpr int MOB_EG[6] = { 0, ";
    for (int i = 0; i < 4; ++i) out << int(std::round(best_w[OFF_EXTRA + EX_MOB_EG0 + i])) << ", ";
    out << "0 };\n\n} // namespace titan::tuned\n";
    out.close();

    std::cout << "Exported tuned weights to " << out_hpp << " (best_val_loss=" << best_vl << ")\n";
    std::cout << "Tuned MG values: P=" << best_w[0] << " N=" << best_w[1] << " B=" << best_w[2]
              << " R=" << best_w[3] << " Q=" << best_w[4] << "\n";
    std::cout << "Tuned EG values: P=" << best_w[5] << " N=" << best_w[6] << " B=" << best_w[7]
              << " R=" << best_w[8] << " Q=" << best_w[9] << "\n";
    return 0;
}
