#include "search.hpp"
#include "eval.hpp"
#include "nnue.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <memory>
#include <random>
#if !defined(__EMSCRIPTEN__)
#include <thread>
#endif

namespace titan {

namespace {

int LMR_TABLE[64][64];
bool lmr_initialized = false;

void init_lmr() {
    if (lmr_initialized) return;
    lmr_initialized = true;
    for (int d = 0; d < 64; ++d) {
        for (int m = 0; m < 64; ++m) {
            if (d == 0 || m == 0) {
                LMR_TABLE[d][m] = 0;
            } else {
                LMR_TABLE[d][m] = int(0.80 + std::log(double(d)) * std::log(double(m)) / 2.05);
            }
        }
    }
}

constexpr int MVV_LVA[7][6] = {
    {105, 104, 103, 102, 101, 100}, // P
    {205, 204, 203, 202, 201, 200}, // N
    {305, 304, 303, 302, 301, 300}, // B
    {405, 404, 403, 402, 401, 400}, // R
    {505, 504, 503, 502, 501, 500}, // Q
    {0,   0,   0,   0,   0,   0},   // K
    {0,   0,   0,   0,   0,   0}    // NO_PIECE_TYPE
};

inline int score_to_tt(int score, int ply) {
    if (score >= MATE_SCORE - MAX_PLY) return score + ply;
    if (score <= -MATE_SCORE + MAX_PLY) return score - ply;
    return score;
}

inline int score_from_tt(int score, int ply) {
    if (score >= MATE_SCORE - MAX_PLY) return score - ply;
    if (score <= -MATE_SCORE + MAX_PLY) return score + ply;
    return score;
}

inline uint64_t pack_tt_data(Move move, int16_t score, int8_t depth, Bound bound, bool tt_pv, uint8_t age) {
    uint64_t d = uint64_t(move);
    d |= uint64_t(uint16_t(score)) << 32;
    d |= uint64_t(uint8_t(depth)) << 48;
    uint8_t flags = (uint8_t(bound) & 3) | ((tt_pv ? 1 : 0) << 2) | ((age & 31) << 3);
    d |= uint64_t(flags) << 56;
    return d;
}

inline void unpack_tt_data(uint64_t d, Move& move, int& score, int& depth, Bound& bound, bool& tt_pv, uint8_t& age) {
    move = Move(d & 0xFFFFFFFFULL);
    score = int16_t((d >> 32) & 0xFFFFULL);
    depth = int8_t((d >> 48) & 0xFFULL);
    uint8_t flags = uint8_t((d >> 56) & 0xFFULL);
    bound = Bound(flags & 3);
    tt_pv = ((flags >> 2) & 1) != 0;
    age = flags >> 3;
}

struct StackEntry {
    Move move = MOVE_NONE;
    Piece moved_piece = NO_PIECE;
    Move excluded_move = MOVE_NONE;
    int static_eval = -INF;
    bool tt_pv = false;
    Move dirty_move = MOVE_NONE;
    Piece dirty_moved = NO_PIECE;
    Piece dirty_captured = NO_PIECE;
    bool acc_computed = false;
    nnue::Accumulator acc;
};

} // namespace

TranspositionTable::TranspositionTable(size_t mb) {
    resize(mb);
}

void TranspositionTable::resize(size_t mb) {
    size_t bytes = std::max<size_t>(mb, 1) * 1024ULL * 1024ULL;
    size_t count = bytes / sizeof(TTEntry);
    size_t pow2 = 4;
    while (pow2 * 2 <= count) pow2 *= 2;
    table = std::vector<TTEntry>(pow2);
    clear();
}

void TranspositionTable::clear() {
    for (auto& e : table) {
        e.key.store(0, std::memory_order_relaxed);
        e.data.store(0, std::memory_order_relaxed);
    }
    age = 0;
}

bool TranspositionTable::probe(U64 hash, Move& move, int& score, int& depth, Bound& bound, bool& tt_pv, int ply) const {
    size_t cluster_mask = (table.size() >> 2) - 1;
    size_t base = (hash & cluster_mask) << 2;
    for (int i = 0; i < 4; ++i) {
        uint64_t d = table[base + i].data.load(std::memory_order_relaxed);
        uint64_t k = table[base + i].key.load(std::memory_order_relaxed);
        if (d != 0 && (k ^ d) == hash) {
            uint8_t unused_age;
            unpack_tt_data(d, move, score, depth, bound, tt_pv, unused_age);
            score = score_from_tt(score, ply);
            return true;
        }
    }
    return false;
}

void TranspositionTable::store(U64 hash, Move move, int score, int depth, Bound bound, bool tt_pv, int ply) {
    size_t cluster_mask = (table.size() >> 2) - 1;
    size_t base = (hash & cluster_mask) << 2;
    int replace_idx = 0;
    int worst_quality = 1000000;
    bool same_key = false;
    uint64_t old_d = 0;

    for (int i = 0; i < 4; ++i) {
        uint64_t d = table[base + i].data.load(std::memory_order_relaxed);
        uint64_t k = table[base + i].key.load(std::memory_order_relaxed);
        if (d == 0) {
            replace_idx = i;
            break;
        }
        if ((k ^ d) == hash) {
            replace_idx = i;
            same_key = true;
            old_d = d;
            break;
        }
        Move om; int os; int od; Bound ob; bool opv; uint8_t oage;
        unpack_tt_data(d, om, os, od, ob, opv, oage);
        int age_diff = (int(age) - int(oage)) & 31;
        int quality = od - age_diff * 8 + (ob == BOUND_EXACT ? 2 : 0);
        if (quality < worst_quality) {
            worst_quality = quality;
            replace_idx = i;
            old_d = d;
        }
    }

    if (same_key) {
        Move om; int os; int od; Bound ob; bool opv; uint8_t oage;
        unpack_tt_data(old_d, om, os, od, ob, opv, oage);
        if (move == MOVE_NONE) move = om;
        tt_pv = tt_pv || opv;
        if (depth < od - 1 && bound != BOUND_EXACT) {
            return;
        }
    }

    int tt_score = score_to_tt(score, ply);
    uint64_t new_d = pack_tt_data(move, int16_t(tt_score), int8_t(depth), bound, tt_pv, age);
    table[base + replace_idx].data.store(new_d, std::memory_order_relaxed);
    table[base + replace_idx].key.store(hash ^ new_d, std::memory_order_relaxed);
}

struct SearchWorker {
    Board board;
    TranspositionTable* tt = nullptr;
    std::atomic<bool>* stop_flag = nullptr;
    std::atomic<uint64_t>* total_nodes = nullptr;

    std::chrono::steady_clock::time_point start_time;
    int64_t hard_limit_ms = -1;
    uint64_t max_nodes = 0;

    uint64_t local_nodes = 0;
    int root_depth = 1;
    int seldepth = 0;
    Color root_side = WHITE;
    int contempt = 25;

    Move killers[MAX_PLY][2]{};
    int16_t history[2][64][64]{};
    int16_t cont_hist[12][64][12][64]{};
    int16_t cap_hist[12][64][6]{};
    int16_t pawn_corr[2][16384]{};
    int16_t np_corr[2][2][16384]{};
    Move countermoves[64][64]{};

    StackEntry stack_buf[MAX_PLY + 4]{};
    StackEntry* ss = stack_buf + 2;

    Move pv[MAX_PLY][MAX_PLY]{};
    int pv_len[MAX_PLY]{};

    void clear_heuristics() {
        std::memset(killers, 0, sizeof(killers));
        std::memset(history, 0, sizeof(history));
        std::memset(cont_hist, 0, sizeof(cont_hist));
        std::memset(cap_hist, 0, sizeof(cap_hist));
        std::memset(pawn_corr, 0, sizeof(pawn_corr));
        std::memset(np_corr, 0, sizeof(np_corr));
        std::memset(countermoves, 0, sizeof(countermoves));
        for (auto& e : stack_buf) e = StackEntry{};
    }

    inline int draw_score() const {
        if (contempt == 0) return 0;
        return (board.side == root_side) ? -contempt : contempt;
    }

    inline void ensure_acc(int ply) {
        if (ss[ply].acc_computed) return;
        int p = ply;
        while (p > 0 && !ss[p].acc_computed) --p;

        if (!ss[p].acc_computed || ply - p > 4) {
            ss[ply].acc.refresh(board);
            ss[ply].acc_computed = true;
            return;
        }

        for (int c_int = 0; c_int < 2; ++c_int) {
            Color persp = Color(c_int);
            bool need_refresh = false;
            for (int k = p + 1; k <= ply; ++k) {
                Move dm = ss[k].dirty_move;
                if (dm != MOVE_NONE && piece_type(ss[k].dirty_moved) == KING && piece_color(ss[k].dirty_moved) == persp) {
                    int from = move_from(dm);
                    int to = move_to(dm);
                    int old_rel = (persp == WHITE) ? from : (from ^ 56);
                    int new_rel = (persp == WHITE) ? to : (to ^ 56);
                    if ((file_of(old_rel) >= 4) != (file_of(new_rel) >= 4) ||
                        nnue::KING_BUCKETS[old_rel] != nnue::KING_BUCKETS[new_rel]) {
                        need_refresh = true;
                        break;
                    }
                }
            }
            if (need_refresh) {
                ss[ply].acc.refresh_perspective(persp, board);
            } else {
                std::memcpy(ss[ply].acc.colors[persp], ss[p].acc.colors[persp], sizeof(ss[ply].acc.colors[persp]));
                int ksq = board.king_sq(persp);
                for (int k = p + 1; k <= ply; ++k) {
                    if (ss[k].dirty_move != MOVE_NONE) {
                        ss[ply].acc.update_move_persp(persp, ksq, ss[k].dirty_move, ss[k].dirty_moved, ss[k].dirty_captured);
                    }
                }
            }
        }
        ss[ply].acc_computed = true;
    }

    inline int eval_pos(int ply) {
        if (!nnue::is_loaded()) return evaluate(board);
        ensure_acc(ply);
        return nnue::evaluate_acc(ss[ply].acc, board);
    }

    inline int adjust_eval(int raw_eval) const {
        int corr = pawn_corr[board.side][board.pawn_hash & 16383]
                 + np_corr[board.side][0][board.non_pawn_hash[WHITE] & 16383]
                 + np_corr[board.side][1][board.non_pawn_hash[BLACK] & 16383];
        int adj = raw_eval + corr / 256;
        if (board.halfmove > 20) {
            adj = (adj * std::max(10, 120 - int(board.halfmove))) / 100;
        }
        return std::clamp(adj, -MATE_SCORE + MAX_PLY + 1, MATE_SCORE - MAX_PLY - 1);
    }

    inline void update_corr_hist(int raw_eval, int best_score, int depth, Bound bound, Move best_move) {
        if (best_move != MOVE_NONE && (move_is_capture(best_move) || move_promo(best_move) != NO_PIECE_TYPE))
            return;
        if (std::abs(best_score) >= MATE_SCORE - MAX_PLY) return;
        if (bound == BOUND_LOWER && best_score <= raw_eval) return;
        if (bound == BOUND_UPPER && best_score >= raw_eval) return;

        int diff = std::clamp(best_score - raw_eval, -256, 256);
        int w = std::min(depth * depth + 2 * depth, 128);
        auto upd = [&](int16_t& entry) {
            int v = (entry * (256 - w) + diff * 256 * w) / 256;
            entry = int16_t(std::clamp(v, -16384, 16384));
        };
        upd(pawn_corr[board.side][board.pawn_hash & 16383]);
        upd(np_corr[board.side][0][board.non_pawn_hash[WHITE] & 16383]);
        upd(np_corr[board.side][1][board.non_pawn_hash[BLACK] & 16383]);
    }

    inline void push_acc(int ply, Move m, Piece moved, Piece captured) {
        if (nnue::is_loaded()) {
            ss[ply + 1].dirty_move = m;
            ss[ply + 1].dirty_moved = moved;
            ss[ply + 1].dirty_captured = captured;
            ss[ply + 1].acc_computed = false;
        }
    }

    void check_limits() {
        if (root_depth <= 1) return;
        if ((local_nodes & 2047) == 0) {
            if (hard_limit_ms >= 0) {
                auto now = std::chrono::steady_clock::now();
                auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - start_time).count();
                if (elapsed >= hard_limit_ms) {
                    stop_flag->store(true, std::memory_order_relaxed);
                }
            }
            if (max_nodes > 0 && total_nodes->load(std::memory_order_relaxed) + local_nodes >= max_nodes) {
                stop_flag->store(true, std::memory_order_relaxed);
            }
        }
    }

    static inline void update_entry(int16_t& val, int bonus) {
        int clamped = std::clamp(bonus, -16384, 16384);
        int v = val;
        v += clamped - (v * std::abs(clamped)) / 16384;
        val = int16_t(std::clamp(v, -16384, 16384));
    }

    void update_quiet_history(Color side, Move m, int ply, int bonus) {
        int from = move_from(m);
        int to = move_to(m);
        Piece p = board.mailbox[from];
        update_entry(history[side][from][to], bonus);
        if (p != NO_PIECE) {
            if (ply >= 1 && ss[ply - 1].moved_piece != NO_PIECE) {
                update_entry(cont_hist[ss[ply - 1].moved_piece][move_to(ss[ply - 1].move)][p][to], bonus);
            }
            if (ply >= 2 && ss[ply - 2].moved_piece != NO_PIECE) {
                update_entry(cont_hist[ss[ply - 2].moved_piece][move_to(ss[ply - 2].move)][p][to], bonus);
            }
        }
    }

    void update_capture_history(Move m, int bonus) {
        int from = move_from(m);
        int to = move_to(m);
        Piece att = board.mailbox[from];
        PieceType vic = (move_flag(m) == FLAG_EP) ? PAWN : piece_type(board.mailbox[to]);
        if (att != NO_PIECE && vic < NO_PIECE_TYPE) {
            update_entry(cap_hist[att][to][vic], bonus);
        }
    }

    int get_quiet_score(Color side, Move m, int ply) const {
        int from = move_from(m);
        int to = move_to(m);
        Piece p = board.mailbox[from];
        int s = history[side][from][to];
        if (p != NO_PIECE) {
            if (ply >= 1 && ss[ply - 1].moved_piece != NO_PIECE) {
                s += cont_hist[ss[ply - 1].moved_piece][move_to(ss[ply - 1].move)][p][to];
            }
            if (ply >= 2 && ss[ply - 2].moved_piece != NO_PIECE) {
                s += cont_hist[ss[ply - 2].moved_piece][move_to(ss[ply - 2].move)][p][to];
            }
        }
        return s;
    }

    void score_moves(const MoveList& list, int* scores, Move tt_move, int ply, bool qsearch_mode) const {
        Move prev_move = (ply >= 1) ? ss[ply - 1].move : MOVE_NONE;
        Move cm = (prev_move != MOVE_NONE) ? countermoves[move_from(prev_move)][move_to(prev_move)] : MOVE_NONE;

        for (int i = 0; i < list.count; ++i) {
            Move m = list.moves[i];
            if (m == tt_move) {
                scores[i] = 10000000;
                continue;
            }
            bool cap = move_is_capture(m);
            PieceType promo = move_promo(m);
            if (cap || promo != NO_PIECE_TYPE) {
                int from = move_from(m);
                int to = move_to(m);
                Piece att_piece = board.mailbox[from];
                PieceType att = piece_type(att_piece);
                PieceType vic = (move_flag(m) == FLAG_EP) ? PAWN : piece_type(board.mailbox[to]);
                int mvv = (vic != NO_PIECE_TYPE) ? MVV_LVA[vic][att] * 16 : 0;
                if (att_piece != NO_PIECE && vic < NO_PIECE_TYPE) {
                    mvv += cap_hist[att_piece][to][vic];
                }
                if (promo == QUEEN) mvv += 16000;
                else if (promo != NO_PIECE_TYPE) mvv += 4000;

                if (qsearch_mode || board.see_ge(m, -mvv / 160)) {
                    scores[i] = 5000000 + mvv;
                } else {
                    scores[i] = -1000000 + mvv;
                }
            } else {
                if (m == killers[ply][0]) scores[i] = 4000000;
                else if (m == killers[ply][1]) scores[i] = 3900000;
                else if (m == cm) scores[i] = 3800000;
                else scores[i] = get_quiet_score(board.side, m, ply);
            }
        }
    }

    static void pick_next(MoveList& list, int* scores, int idx) {
        int best = idx;
        for (int i = idx + 1; i < list.count; ++i) {
            if (scores[i] > scores[best]) best = i;
        }
        if (best != idx) {
            std::swap(list.moves[idx], list.moves[best]);
            std::swap(scores[idx], scores[best]);
        }
    }

    int qsearch(int alpha, int beta, int ply) {
        check_limits();
        if (stop_flag->load(std::memory_order_relaxed)) return 0;

        local_nodes++;
        if (ply > seldepth) seldepth = ply;

        if (ply >= MAX_PLY - 1) return adjust_eval(eval_pos(ply));
        if (board.is_repetition(ply) || board.is_insufficient_material() || board.halfmove >= 100)
            return draw_score();

        bool pv_node = (beta - alpha) > 1;
        Move tt_move = MOVE_NONE;
        int tt_score = 0;
        int tt_depth = -1;
        Bound tt_bound = BOUND_NONE;
        bool tt_was_pv = false;
        bool tt_hit = tt->probe(board.hash, tt_move, tt_score, tt_depth, tt_bound, tt_was_pv, ply);
        if (tt_hit && !pv_node) {
            if (tt_bound == BOUND_EXACT) return tt_score;
            if (tt_bound == BOUND_LOWER && tt_score >= beta) return tt_score;
            if (tt_bound == BOUND_UPPER && tt_score <= alpha) return tt_score;
        }

        bool in_check = board.in_check();
        int stand_pat = -INF;

        if (!in_check) {
            stand_pat = adjust_eval(eval_pos(ply));
            if (stand_pat >= beta) return stand_pat;
            if (stand_pat > alpha) alpha = stand_pat;
        }

        MoveList list;
        board.generate_pseudo_moves(list, !in_check);
        int scores[256];
        score_moves(list, scores, tt_move, ply, true);

        int legal_played = 0;
        int best_score = in_check ? -INF : stand_pat;
        Move best_move = MOVE_NONE;
        Bound bound = BOUND_UPPER;
        UndoInfo undo;

        static constexpr int DELTA_VAL[7] = {100, 340, 365, 515, 1025, 0, 0};

        for (int i = 0; i < list.count; ++i) {
            pick_next(list, scores, i);
            Move m = list.moves[i];

            if (!in_check && m != tt_move) {
                PieceType promo = move_promo(m);
                if (promo == NO_PIECE_TYPE) {
                    PieceType vic = (move_flag(m) == FLAG_EP) ? PAWN : piece_type(board.mailbox[move_to(m)]);
                    if (stand_pat + DELTA_VAL[vic] + 190 <= alpha) continue;
                }
                if (!board.see_ge(m, 0)) continue;
            }

            Piece moved_p = board.mailbox[move_from(m)];
            if (!board.make_move(m, undo)) continue;
            legal_played++;
            ss[ply].move = m;
            ss[ply].moved_piece = moved_p;
            push_acc(ply, m, moved_p, undo.captured);

            int score = -qsearch(-beta, -alpha, ply + 1);
            board.unmake_move(m, undo);

            if (stop_flag->load(std::memory_order_relaxed)) return 0;

            if (score > best_score) {
                best_score = score;
                best_move = m;
                if (score > alpha) {
                    alpha = score;
                    bound = BOUND_EXACT;
                    if (score >= beta) {
                        bound = BOUND_LOWER;
                        break;
                    }
                }
            }
        }

        if (in_check && legal_played == 0) {
            return -MATE_SCORE + ply;
        }
        tt->store(board.hash, best_move, best_score, 0, bound, tt_was_pv, ply);
        return best_score;
    }

    int alpha_beta(int alpha, int beta, int depth, int ply, bool cutnode, bool do_nmp = true) {
        pv_len[ply] = 0;

        check_limits();
        if (stop_flag->load(std::memory_order_relaxed)) return 0;

        if (ply >= MAX_PLY - 1) return eval_pos(ply);

        bool is_root = (ply == 0);
        bool pv_node = (beta - alpha) > 1;
        Move excluded = ss[ply].excluded_move;

        if (!is_root) {
            if (board.halfmove >= 100 || board.is_repetition(ply) || board.is_insufficient_material()) {
                return draw_score();
            }
            alpha = std::max(alpha, -MATE_SCORE + ply);
            beta = std::min(beta, MATE_SCORE - ply - 1);
            if (alpha >= beta) return alpha;
        }

        Move tt_move = MOVE_NONE;
        int tt_score = 0;
        int tt_depth = -1;
        Bound tt_bound = BOUND_NONE;
        bool tt_was_pv = false;
        bool tt_hit = (excluded == MOVE_NONE) &&
                      tt->probe(board.hash, tt_move, tt_score, tt_depth, tt_bound, tt_was_pv, ply);

        bool tt_pv = pv_node || (tt_hit && tt_was_pv);
        ss[ply].tt_pv = tt_pv;

        if (tt_hit && !is_root && !pv_node && tt_depth >= depth) {
            if (tt_bound == BOUND_EXACT) return tt_score;
            if (tt_bound == BOUND_LOWER && tt_score >= beta) return tt_score;
            if (tt_bound == BOUND_UPPER && tt_score <= alpha) return tt_score;
        }

        if (depth <= 0) {
            return qsearch(alpha, beta, ply);
        }

        local_nodes++;
        if (ply > seldepth) seldepth = ply;

        bool in_check = board.in_check();
        int raw_eval = in_check ? -INF : eval_pos(ply);
        int eval = in_check ? -INF : adjust_eval(raw_eval);
        ss[ply].static_eval = eval;

        bool improving = !in_check && ply >= 2 &&
                         ss[ply - 2].static_eval != -INF && eval > ss[ply - 2].static_eval;

        if (excluded == MOVE_NONE) {
            // Reverse Futility Pruning (Static Null Move Pruning)
            if (!pv_node && !in_check && depth <= 7 && std::abs(beta) < MATE_SCORE - MAX_PLY) {
                int margin = (75 - 12 * tt_pv) * depth - (improving ? 35 : 0);
                if (eval - margin >= beta) return eval;
            }

            // Razoring
            if (!pv_node && !in_check && depth <= 2 && eval + 220 * depth <= alpha) {
                int q = qsearch(alpha, beta, ply);
                if (q <= alpha) return q;
            }

            // Null Move Pruning (with Verification at depth >= 12)
            if (do_nmp && !pv_node && !in_check &&
                ss[ply - 1].move != MOVE_NONE &&
                depth >= 3 && eval >= beta &&
                board.has_non_pawn_material(board.side)) {
                int R = 3 + depth / 5 + std::min((eval - beta) / 180, 3);
                UndoInfo null_undo;
                board.make_null_move(null_undo);
                ss[ply].move = MOVE_NONE;
                ss[ply].moved_piece = NO_PIECE;
                push_acc(ply, MOVE_NONE, NO_PIECE, NO_PIECE);
                int null_score = -alpha_beta(-beta, -beta + 1, depth - 1 - R, ply + 1, !cutnode);
                board.unmake_null_move(null_undo);

                if (stop_flag->load(std::memory_order_relaxed)) return 0;
                if (null_score >= beta) {
                    if (null_score >= MATE_SCORE - MAX_PLY) null_score = beta;
                    if (depth < 12) return null_score;
                    int verif = alpha_beta(beta - 1, beta, std::max(1, depth - 1 - R), ply, false, false);
                    if (stop_flag->load(std::memory_order_relaxed)) return 0;
                    if (verif >= beta) return null_score;
                }
            }

            // ProbCut
            if (!pv_node && !in_check && depth >= 5 && std::abs(beta) < MATE_SCORE - MAX_PLY) {
                int prob_beta = beta + 180 - 45 * improving;
                if (!tt_hit || tt_depth < depth - 3 || tt_score >= prob_beta) {
                    MoveList cap_list;
                    board.generate_pseudo_moves(cap_list, true);
                    int cap_scores[256];
                    score_moves(cap_list, cap_scores, MOVE_NONE, ply, true);
                    UndoInfo p_undo;
                    for (int i = 0; i < cap_list.count; ++i) {
                        pick_next(cap_list, cap_scores, i);
                        Move cm = cap_list.moves[i];
                        if (!board.see_ge(cm, prob_beta - eval)) continue;
                        Piece mp = board.mailbox[move_from(cm)];
                        if (!board.make_move(cm, p_undo)) continue;
                        ss[ply].move = cm;
                        ss[ply].moved_piece = mp;
                        push_acc(ply, cm, mp, p_undo.captured);
                        int p_score = (depth - 4 <= 0)
                            ? -qsearch(-prob_beta, -prob_beta + 1, ply + 1)
                            : -alpha_beta(-prob_beta, -prob_beta + 1, depth - 4, ply + 1, !cutnode);
                        board.unmake_move(cm, p_undo);
                        if (stop_flag->load(std::memory_order_relaxed)) return 0;
                        if (p_score >= prob_beta) {
                            tt->store(board.hash, cm, prob_beta, depth - 3, BOUND_LOWER, tt_pv, ply);
                            return prob_beta;
                        }
                    }
                }
            }

            // Internal Iterative Reduction
            if (depth >= 4 && tt_move == MOVE_NONE) {
                depth--;
            }
        }

        MoveList list;
        board.generate_pseudo_moves(list, false);
        int scores[256];
        score_moves(list, scores, tt_move, ply, false);

        Move quiets_tried[256];
        int quiets_count = 0;
        Move caps_tried[64];
        int caps_count = 0;

        int legal_played = 0;
        int best_score = -INF;
        Move best_move = MOVE_NONE;
        Bound bound = BOUND_UPPER;
        UndoInfo undo;

        for (int i = 0; i < list.count; ++i) {
            pick_next(list, scores, i);
            Move m = list.moves[i];
            if (m == excluded) continue;

            bool is_capture = move_is_capture(m);
            PieceType promo = move_promo(m);
            bool is_quiet = !is_capture && (promo == NO_PIECE_TYPE);
            bool is_killer = (m == killers[ply][0] || m == killers[ply][1]);

            if (!is_root && legal_played > 0 && best_score > -MATE_SCORE + MAX_PLY) {
                if (is_quiet && !in_check) {
                    int lmp_limit = (3 + depth * depth) / (improving ? 1 : 2);
                    if (depth <= 4 && legal_played >= lmp_limit) continue;
                    if (!pv_node && depth <= 6 && eval + 115 * depth + 110 <= alpha) continue;
                    if (!is_killer && depth <= 4 && scores[i] < -2200 * depth) continue;
                    if (depth <= 5 && !board.see_ge(m, -25 * depth * depth)) continue;
                } else if (is_capture && !in_check) {
                    if (depth <= 4 && !board.see_ge(m, -95 * depth)) continue;
                }
            }

            // Singular Extensions
            int ext = 0;
            if (!is_root && ply < 2 * root_depth &&
                depth >= 7 &&
                m == tt_move &&
                excluded == MOVE_NONE &&
                tt_depth >= depth - 3 &&
                (tt_bound == BOUND_LOWER || tt_bound == BOUND_EXACT) &&
                std::abs(tt_score) < MATE_SCORE - MAX_PLY) {
                int s_beta = std::max(-MATE_SCORE + MAX_PLY, tt_score - 2 * depth);
                int s_depth = (depth - 1) / 2;

                ss[ply].excluded_move = m;
                int s_score = alpha_beta(s_beta - 1, s_beta, s_depth, ply, cutnode);
                ss[ply].excluded_move = MOVE_NONE;
                ss[ply].static_eval = eval;
                ss[ply].tt_pv = tt_pv;

                if (stop_flag->load(std::memory_order_relaxed)) return 0;

                if (s_score < s_beta) {
                    ext = 1;
                    if (!pv_node && s_score < s_beta - 20) ext = 2;
                } else if (s_beta >= beta) {
                    return s_beta; // Multi-Cut
                } else if (tt_score >= beta) {
                    ext = -1;
                }
            }

            Piece moved_p = board.mailbox[move_from(m)];
            bool pawn_7th = (piece_type(moved_p) == PAWN) &&
                            (rank_of(move_to(m)) == 6 || rank_of(move_to(m)) == 1);
            if (!board.make_move(m, undo)) continue;
            legal_played++;
            ss[ply].move = m;
            ss[ply].moved_piece = moved_p;
            push_acc(ply, m, moved_p, undo.captured);

            bool gives_check = board.in_check();
            if (ext == 0 && ply < 2 * root_depth && (gives_check || (pawn_7th && scores[i] >= 0))) {
                ext = 1;
            }
            int new_depth = std::max(0, depth - 1 + ext);

            int score = 0;
            if (legal_played == 1) {
                score = -alpha_beta(-beta, -alpha, new_depth, ply + 1, false);
            } else {
                int r = 0;
                if (depth >= 3 && legal_played >= (pv_node ? 4 : 2) && is_quiet) {
                    r = LMR_TABLE[std::min(depth, 63)][std::min(legal_played, 63)];
                    if (tt_pv) r--;
                    if (cutnode) r++;
                    if (is_killer) r--;
                    if (gives_check) r--;
                    if (!improving) r++;
                    r -= scores[i] / 6000;
                    r = std::clamp(r, 0, std::max(0, new_depth - 1));
                } else if (depth >= 3 && legal_played >= 3 && is_capture && scores[i] < 0) {
                    r = 1;
                }

                score = -alpha_beta(-alpha - 1, -alpha, new_depth - r, ply + 1, true);
                if (r > 0 && score > alpha && !stop_flag->load(std::memory_order_relaxed)) {
                    bool do_deeper = score > (best_score + 70 + 12 * new_depth);
                    int rd = new_depth + (do_deeper ? 1 : 0);
                    score = -alpha_beta(-alpha - 1, -alpha, rd, ply + 1, !cutnode);
                }
                if (pv_node && score > alpha && score < beta && !stop_flag->load(std::memory_order_relaxed)) {
                    score = -alpha_beta(-beta, -alpha, new_depth, ply + 1, false);
                }
            }

            board.unmake_move(m, undo);

            if (stop_flag->load(std::memory_order_relaxed)) return 0;

            if (score > best_score) {
                best_score = score;
                best_move = m;

                if (score > alpha) {
                    alpha = score;
                    bound = BOUND_EXACT;

                    pv[ply][0] = m;
                    for (int k = 0; k < pv_len[ply + 1]; ++k) {
                        pv[ply][k + 1] = pv[ply + 1][k];
                    }
                    pv_len[ply] = pv_len[ply + 1] + 1;

                    if (score >= beta) {
                        bound = BOUND_LOWER;
                        int bonus = std::min(depth * depth * 16 + 32, 4096);
                        if (is_quiet) {
                            if (killers[ply][0] != m) {
                                killers[ply][1] = killers[ply][0];
                                killers[ply][0] = m;
                            }
                            if (ply >= 1 && ss[ply - 1].move != MOVE_NONE) {
                                countermoves[move_from(ss[ply - 1].move)][move_to(ss[ply - 1].move)] = m;
                            }
                            update_quiet_history(board.side, m, ply, bonus);
                            for (int q = 0; q < quiets_count; ++q) {
                                update_quiet_history(board.side, quiets_tried[q], ply, -bonus);
                            }
                        } else if (is_capture) {
                            update_capture_history(m, bonus);
                        }
                        for (int c = 0; c < caps_count; ++c) {
                            update_capture_history(caps_tried[c], -bonus);
                        }
                        break;
                    }
                }
            }

            if (is_quiet) {
                quiets_tried[quiets_count++] = m;
            } else if (is_capture && caps_count < 64) {
                caps_tried[caps_count++] = m;
            }
        }

        if (legal_played == 0) {
            if (excluded != MOVE_NONE) return alpha;
            return in_check ? (-MATE_SCORE + ply) : draw_score();
        }

        if (excluded == MOVE_NONE) {
            tt->store(board.hash, best_move, best_score, depth, bound, tt_pv, ply);
            if (!in_check) update_corr_hist(raw_eval, best_score, depth, bound, best_move);
        }
        return best_score;
    }
};

SearchEngine::SearchEngine() : tt(64) {
    init_lmr();
    init_eval();
}

void SearchEngine::new_game() {
    tt.clear();
}

Move SearchEngine::go(Board& board, const SearchLimits& in_limits, bool silent) {
    init_lmr();
    init_eval();
    SearchLimits limits = in_limits;
    if (skill_level < 20) {
        int cap = (skill_level <= 4) ? 2 : (skill_level <= 9) ? 4 : (skill_level <= 15) ? 7 : 10;
        limits.depth = std::min(limits.depth, cap);
    }
    tt.new_search();
    stop_flag.store(false, std::memory_order_relaxed);
    total_nodes.store(0, std::memory_order_relaxed);

    auto start = std::chrono::steady_clock::now();

    int64_t soft_limit_ms = -1;
    int64_t hard_limit_ms = -1;

    if (!limits.infinite) {
        if (limits.movetime_ms >= 0) {
            hard_limit_ms = std::max<int64_t>(limits.movetime_ms - 15, 5);
            soft_limit_ms = (hard_limit_ms * 85) / 100;
        } else if (limits.wtime_ms >= 0 || limits.btime_ms >= 0) {
            int64_t my_time = (board.side == WHITE) ? limits.wtime_ms : limits.btime_ms;
            int64_t my_inc  = (board.side == WHITE) ? limits.winc_ms  : limits.binc_ms;
            if (my_time < 0) my_time = 1000;
            int divisor = (limits.movestogo > 0) ? (limits.movestogo + 2) : 24;
            int64_t alloc = my_time / divisor + (my_inc * 3) / 4;
            int64_t safety = std::min<int64_t>(my_time / 2, 30);
            hard_limit_ms = std::clamp((alloc * 5) / 2, int64_t(10), std::max<int64_t>(10, my_time - safety));
            soft_limit_ms = std::clamp((alloc * 85) / 100, int64_t(10), hard_limit_ms);
        }
    }

    MoveList root_legal;
    board.generate_legal_moves(root_legal);
    if (root_legal.count == 0) return MOVE_NONE;
    if (root_legal.count == 1 && !limits.infinite && limits.movetime_ms < 0) {
        if (!silent) {
            std::cout << "info depth 1 score cp " << evaluate(board)
                      << " nodes 1 pv " << move_to_uci(root_legal.moves[0]) << "\n";
        }
        return root_legal.moves[0];
    }

    Move global_best = root_legal.moves[0];

    auto run_worker = [&](int thread_id, Move& out_best) {
        auto wp = std::make_unique<SearchWorker>();
        SearchWorker& w = *wp;
        w.board = board;
        w.tt = &tt;
        w.stop_flag = &stop_flag;
        w.total_nodes = &total_nodes;
        w.start_time = start;
        w.hard_limit_ms = hard_limit_ms;
        w.max_nodes = limits.max_nodes;
        w.root_side = board.side;
        w.contempt = contempt;
        w.clear_heuristics();
        if (nnue::is_loaded()) {
            w.ss[0].acc.refresh(w.board);
            w.ss[0].acc_computed = true;
        }

        int prev_score = 0;
        Move best_move = root_legal.moves[0];
        Move prev_best = MOVE_NONE;
        int stability = 0;

        for (int depth = 1; depth <= limits.depth; ++depth) {
            if (depth > 1 && stop_flag.load(std::memory_order_relaxed)) break;

            int search_depth = depth;
            if (thread_id > 0 && (depth + thread_id) % 2 == 0) search_depth++;

            w.root_depth = search_depth;
            w.seldepth = 0;

            int alpha = -INF;
            int beta = INF;
            int delta = 25;

            if (search_depth >= 5) {
                alpha = std::max(-INF, prev_score - delta);
                beta  = std::min(INF,  prev_score + delta);
            }

            int score = 0;
            while (true) {
                score = w.alpha_beta(alpha, beta, search_depth, 0, false);
                if (stop_flag.load(std::memory_order_relaxed)) break;

                if (score <= alpha) {
                    beta = (alpha + beta) / 2;
                    alpha = std::max(-INF, alpha - delta);
                    delta *= 2;
                } else if (score >= beta) {
                    beta = std::min(INF, beta + delta);
                    delta *= 2;
                } else {
                    break;
                }
                if (delta > 1000) {
                    alpha = -INF;
                    beta = INF;
                }
            }

            if (stop_flag.load(std::memory_order_relaxed)) {
                if (depth == 1 && w.pv_len[0] > 0) best_move = w.pv[0][0];
                break;
            }

            int eval_drop = (depth >= 2) ? (prev_score - score) : 0;
            prev_score = score;
            if (w.pv_len[0] > 0) {
                best_move = w.pv[0][0];
            }
            if (best_move == prev_best) stability++;
            else { stability = 0; prev_best = best_move; }

            if (thread_id == 0 && !silent) {
                auto now = std::chrono::steady_clock::now();
                int64_t elapsed = std::max<int64_t>(1,
                    std::chrono::duration_cast<std::chrono::milliseconds>(now - start).count());
                uint64_t nodes_sum = total_nodes.load(std::memory_order_relaxed) + w.local_nodes;
                uint64_t nps = (nodes_sum * 1000ULL) / uint64_t(elapsed);

                std::cout << "info depth " << search_depth
                          << " seldepth " << w.seldepth;
                if (std::abs(score) >= MATE_SCORE - MAX_PLY) {
                    int mate_plies = MATE_SCORE - std::abs(score);
                    int mate_moves = (mate_plies + 1) / 2;
                    if (score < 0) mate_moves = -mate_moves;
                    std::cout << " score mate " << mate_moves;
                } else {
                    std::cout << " score cp " << score;
                }
                std::cout << " nodes " << nodes_sum
                          << " nps " << nps
                          << " time " << elapsed
                          << " pv";
                for (int i = 0; i < w.pv_len[0]; ++i) {
                    std::cout << " " << move_to_uci(w.pv[0][i]);
                }
                std::cout << "\n" << std::flush;
            }

            if (thread_id == 0 && soft_limit_ms >= 0 && limits.movetime_ms < 0) {
                int scale_pct = 100;
                if (search_depth >= 6) {
                    if (stability >= 4 && eval_drop <= 10) scale_pct = 75;
                    else if (stability == 0) scale_pct = 130;
                    if (eval_drop >= 30) scale_pct = std::max(scale_pct, 145);
                }
                int64_t adj_soft = std::min(hard_limit_ms, (soft_limit_ms * scale_pct) / 100);
                auto now = std::chrono::steady_clock::now();
                int64_t elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - start).count();
                if (elapsed >= adj_soft) {
                    stop_flag.store(true, std::memory_order_relaxed);
                    break;
                }
            } else if (thread_id == 0 && soft_limit_ms >= 0 && limits.movetime_ms >= 0) {
                auto now = std::chrono::steady_clock::now();
                int64_t elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - start).count();
                if (elapsed >= soft_limit_ms) {
                    stop_flag.store(true, std::memory_order_relaxed);
                    break;
                }
            }
        }

        total_nodes.fetch_add(w.local_nodes, std::memory_order_relaxed);
        out_best = best_move;
        if (thread_id == 0) {
            stop_flag.store(true, std::memory_order_relaxed);
        }
    };

#if defined(__EMSCRIPTEN__)
    run_worker(0, global_best);
#else
    if (num_threads <= 1 || skill_level < 20) {
        run_worker(0, global_best);
    } else {
        std::vector<std::thread> helpers;
        std::vector<Move> helper_best(num_threads, MOVE_NONE);
        for (int t = 1; t < num_threads; ++t) {
            helpers.emplace_back([&, t]() { run_worker(t, helper_best[t]); });
        }
        run_worker(0, global_best);
        for (auto& th : helpers) th.join();
    }
#endif

    if (skill_level < 20 && root_legal.count > 1 && limits.movetime_ms != 0) {
        // Pick among sound root moves with controlled variance proportional to (20 - skill)
        stop_flag.store(false, std::memory_order_relaxed);
        auto wp = std::make_unique<SearchWorker>();
        SearchWorker& w = *wp;
        w.board = board;
        w.tt = &tt;
        w.stop_flag = &stop_flag;
        w.total_nodes = &total_nodes;
        w.start_time = start;
        w.hard_limit_ms = -1;
        w.max_nodes = 0;
        w.root_side = board.side;
        w.contempt = contempt;
        w.clear_heuristics();
        if (nnue::is_loaded()) {
            w.ss[0].acc.refresh(w.board);
            w.ss[0].acc_computed = true;
        }
        int probe_d = std::max(1, std::min(3, limits.depth - 1));
        w.root_depth = probe_d;
        std::vector<std::pair<int, Move>> scored;
        scored.reserve(root_legal.count);
        UndoInfo u;
        for (int i = 0; i < root_legal.count; ++i) {
            Move rm = root_legal.moves[i];
            Piece mp = w.board.mailbox[move_from(rm)];
            if (!w.board.make_move(rm, u)) continue;
            w.ss[0].move = rm;
            w.ss[0].moved_piece = mp;
            w.push_acc(0, rm, mp, u.captured);
            int sc = -w.alpha_beta(-INF, INF, probe_d - 1, 1, false);
            w.board.unmake_move(rm, u);
            scored.push_back({sc, rm});
        }
        if (!scored.empty()) {
            int best_sc = -INF;
            for (const auto& it : scored) best_sc = std::max(best_sc, it.first);
            int delta = (20 - skill_level) * (20 - skill_level) * 2; // e.g. skill 4 -> 512cp, skill 10 -> 200cp, skill 15 -> 50cp
            thread_local std::mt19937 rng(std::random_device{}());
            int noisy_best = -INF;
            Move chosen = global_best;
            for (const auto& it : scored) {
                if (best_sc - it.first > delta + 60) continue;
                std::uniform_int_distribution<int> dist(-delta, delta);
                int nsc = it.first + dist(rng);
                if (nsc > noisy_best) {
                    noisy_best = nsc;
                    chosen = it.second;
                }
            }
            global_best = chosen;
        }
    }

    return global_best;
}

} // namespace titan
