#include "nnue.hpp"
#include <algorithm>
#include <cstring>
#include <fstream>
#include <memory>

#if defined(__aarch64__) || defined(__ARM_NEON)
#include <arm_neon.h>
#define ZEROXR_NEON 1
#endif

namespace titan {
namespace nnue {

namespace {

constexpr uint32_t MAGIC = 0x4E52585A; // "ZXRN"
constexpr uint32_t VERSION = 2;

struct alignas(64) Network {
    int16_t l1_weights[INPUT_SIZE][HIDDEN_SIZE];
    int16_t l1_bias[HIDDEN_SIZE];
    int16_t l2_weights[OUTPUT_BUCKETS][HIDDEN_SIZE * 2];
    int32_t l2_bias[OUTPUT_BUCKETS];
};

std::unique_ptr<Network> net;
bool net_loaded = false;

inline void vec_add(int16_t* dst, const int16_t* src) {
#ifdef ZEROXR_NEON
    for (int i = 0; i < HIDDEN_SIZE; i += 8) {
        int16x8_t a = vld1q_s16(dst + i);
        int16x8_t b = vld1q_s16(src + i);
        vst1q_s16(dst + i, vaddq_s16(a, b));
    }
#else
    for (int i = 0; i < HIDDEN_SIZE; ++i) dst[i] += src[i];
#endif
}

inline void vec_sub(int16_t* dst, const int16_t* src) {
#ifdef ZEROXR_NEON
    for (int i = 0; i < HIDDEN_SIZE; i += 8) {
        int16x8_t a = vld1q_s16(dst + i);
        int16x8_t b = vld1q_s16(src + i);
        vst1q_s16(dst + i, vsubq_s16(a, b));
    }
#else
    for (int i = 0; i < HIDDEN_SIZE; ++i) dst[i] -= src[i];
#endif
}

inline void vec_sub_add(int16_t* dst, const int16_t* sub1, const int16_t* add1) {
#ifdef ZEROXR_NEON
    for (int i = 0; i < HIDDEN_SIZE; i += 8) {
        int16x8_t d = vld1q_s16(dst + i);
        int16x8_t s = vld1q_s16(sub1 + i);
        int16x8_t a = vld1q_s16(add1 + i);
        vst1q_s16(dst + i, vaddq_s16(vsubq_s16(d, s), a));
    }
#else
    for (int i = 0; i < HIDDEN_SIZE; ++i) dst[i] += add1[i] - sub1[i];
#endif
}

} // namespace

bool load_weights(const std::string& path) {
    if (path == "none" || path == "<none>" || path.empty()) {
        net_loaded = false;
        return false;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;

    uint32_t magic = 0, ver = 0, nb = 0, hid = 0, ob = 0;
    in.read(reinterpret_cast<char*>(&magic), 4);
    in.read(reinterpret_cast<char*>(&ver), 4);
    in.read(reinterpret_cast<char*>(&nb), 4);
    in.read(reinterpret_cast<char*>(&hid), 4);
    in.read(reinterpret_cast<char*>(&ob), 4);
    if (!in || magic != MAGIC || ver != VERSION ||
        nb != NUM_KING_BUCKETS || hid != HIDDEN_SIZE || ob != OUTPUT_BUCKETS) {
        return false;
    }

    auto loaded_net = std::make_unique<Network>();
    in.read(reinterpret_cast<char*>(loaded_net->l1_weights), sizeof(loaded_net->l1_weights));
    in.read(reinterpret_cast<char*>(loaded_net->l1_bias), sizeof(loaded_net->l1_bias));
    in.read(reinterpret_cast<char*>(loaded_net->l2_weights), sizeof(loaded_net->l2_weights));
    in.read(reinterpret_cast<char*>(loaded_net->l2_bias), sizeof(loaded_net->l2_bias));
    if (!in) return false;

    net = std::move(loaded_net);
    net_loaded = true;
    return true;
}

bool is_loaded() {
    return net_loaded && net != nullptr;
}

void Accumulator::refresh_perspective(Color persp, const Board& board) {
    std::memcpy(colors[persp], net->l1_bias, sizeof(net->l1_bias));
    int ksq = board.king_sq(persp);
    U64 occ = board.occ[2];
    while (occ) {
        int sq = pop_lsb(occ);
        Piece p = board.mailbox[sq];
        vec_add(colors[persp], net->l1_weights[feature_index(persp, ksq, p, sq)]);
    }
}

void Accumulator::refresh(const Board& board) {
    refresh_perspective(WHITE, board);
    refresh_perspective(BLACK, board);
}

void Accumulator::update_move_persp(Color persp, int ksq, Move m, Piece moved, Piece captured) {
    int from = move_from(m);
    int to = move_to(m);
    MoveFlag flag = move_flag(m);
    PieceType promo = move_promo(m);
    Color us = piece_color(moved);

    if (flag == FLAG_EP) {
        int cap_sq = (us == WHITE) ? (to - 8) : (to + 8);
        vec_sub_add(colors[persp],
                    net->l1_weights[feature_index(persp, ksq, moved, from)],
                    net->l1_weights[feature_index(persp, ksq, moved, to)]);
        vec_sub(colors[persp], net->l1_weights[feature_index(persp, ksq, captured, cap_sq)]);
    } else if (flag == FLAG_CASTLE) {
        Piece rook = make_piece(us, ROOK);
        int rfrom = (to == from + 2) ? (from + 3) : (from - 4);
        int rto = (to == from + 2) ? (from + 1) : (from - 1);
        vec_sub_add(colors[persp],
                    net->l1_weights[feature_index(persp, ksq, moved, from)],
                    net->l1_weights[feature_index(persp, ksq, moved, to)]);
        vec_sub_add(colors[persp],
                    net->l1_weights[feature_index(persp, ksq, rook, rfrom)],
                    net->l1_weights[feature_index(persp, ksq, rook, rto)]);
    } else {
        Piece placed = (promo != NO_PIECE_TYPE) ? make_piece(us, promo) : moved;
        vec_sub_add(colors[persp],
                    net->l1_weights[feature_index(persp, ksq, moved, from)],
                    net->l1_weights[feature_index(persp, ksq, placed, to)]);
        if (captured != NO_PIECE) {
            vec_sub(colors[persp], net->l1_weights[feature_index(persp, ksq, captured, to)]);
        }
    }
}

void Accumulator::update_move(const Board& board_after, Move m, Piece moved, Piece captured) {
    int from = move_from(m);
    int to = move_to(m);

    for (int c_int = 0; c_int < 2; ++c_int) {
        Color persp = Color(c_int);
        int ksq = board_after.king_sq(persp);

        if (piece_type(moved) == KING && piece_color(moved) == persp) {
            int old_rel = (persp == WHITE) ? from : (from ^ 56);
            int new_rel = (persp == WHITE) ? to : (to ^ 56);
            if ((file_of(old_rel) >= 4) != (file_of(new_rel) >= 4) ||
                KING_BUCKETS[old_rel] != KING_BUCKETS[new_rel]) {
                refresh_perspective(persp, board_after);
                continue;
            }
        }

        update_move_persp(persp, ksq, m, moved, captured);
    }
}

int evaluate_acc(const Accumulator& acc, const Board& board) {
    Color stm = board.side;
    const int16_t* us = acc.colors[stm];
    const int16_t* them = acc.colors[~stm];
    int ob = output_bucket(board);
    const int16_t* w2 = net->l2_weights[ob];

#ifdef ZEROXR_NEON
    int16x8_t zero = vdupq_n_s16(0);
    int16x8_t qa = vdupq_n_s16(QA);
    int32x4_t sum0 = vdupq_n_s32(0);
    int32x4_t sum1 = vdupq_n_s32(0);

    for (int i = 0; i < HIDDEN_SIZE; i += 8) {
        int16x8_t v_us = vminq_s16(vmaxq_s16(vld1q_s16(us + i), zero), qa);
        int32x4_t sq_lo = vshrq_n_s32(vmull_s16(vget_low_s16(v_us), vget_low_s16(v_us)), 8);
        int32x4_t sq_hi = vshrq_n_s32(vmull_s16(vget_high_s16(v_us), vget_high_s16(v_us)), 8);
        int16x8_t sq16 = vcombine_s16(vmovn_s32(sq_lo), vmovn_s32(sq_hi));
        int16x8_t w = vld1q_s16(w2 + i);
        sum0 = vmlal_s16(sum0, vget_low_s16(sq16), vget_low_s16(w));
        sum1 = vmlal_s16(sum1, vget_high_s16(sq16), vget_high_s16(w));

        int16x8_t v_th = vminq_s16(vmaxq_s16(vld1q_s16(them + i), zero), qa);
        int32x4_t tq_lo = vshrq_n_s32(vmull_s16(vget_low_s16(v_th), vget_low_s16(v_th)), 8);
        int32x4_t tq_hi = vshrq_n_s32(vmull_s16(vget_high_s16(v_th), vget_high_s16(v_th)), 8);
        int16x8_t tq16 = vcombine_s16(vmovn_s32(tq_lo), vmovn_s32(tq_hi));
        int16x8_t wt = vld1q_s16(w2 + HIDDEN_SIZE + i);
        sum0 = vmlal_s16(sum0, vget_low_s16(tq16), vget_low_s16(wt));
        sum1 = vmlal_s16(sum1, vget_high_s16(tq16), vget_high_s16(wt));
    }

    int64_t total = int64_t(vaddvq_s32(sum0)) + int64_t(vaddvq_s32(sum1)) + net->l2_bias[ob];
#else
    int64_t total = net->l2_bias[ob];
    for (int i = 0; i < HIDDEN_SIZE; ++i) {
        int32_t vu = std::clamp<int32_t>(us[i], 0, QA);
        int32_t vt = std::clamp<int32_t>(them[i], 0, QA);
        total += ((vu * vu) >> 8) * w2[i];
        total += ((vt * vt) >> 8) * w2[HIDDEN_SIZE + i];
    }
#endif

    return int((total * EVAL_SCALE) / (254 * QB));
}

int evaluate(const Board& board) {
    Accumulator acc;
    acc.refresh(board);
    return evaluate_acc(acc, board);
}

} // namespace nnue
} // namespace titan
