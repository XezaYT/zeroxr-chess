#pragma once

#include "board.hpp"
#include <cstdint>
#include <string>

namespace titan {
namespace nnue {

constexpr int NUM_KING_BUCKETS = 16;
constexpr int INPUT_BASE = 768;
constexpr int INPUT_SIZE = NUM_KING_BUCKETS * INPUT_BASE; // 12288
constexpr int HIDDEN_SIZE = 512;
constexpr int OUTPUT_BUCKETS = 8;
constexpr int QA = 255;
constexpr int QB = 64;
constexpr int EVAL_SCALE = 400;

constexpr int KING_BUCKETS[64] = {
     0,  1,  2,  3,  3,  2,  1,  0,
     4,  5,  6,  7,  7,  6,  5,  4,
     8,  9, 10, 11, 11, 10,  9,  8,
     8,  9, 10, 11, 11, 10,  9,  8,
    12, 12, 13, 13, 13, 13, 12, 12,
    12, 12, 13, 13, 13, 13, 12, 12,
    14, 14, 15, 15, 15, 15, 14, 14,
    14, 14, 15, 15, 15, 15, 14, 14
};

inline int feature_index(Color persp, int ksq, Piece p, int sq) {
    int rel_ksq = (persp == WHITE) ? ksq : (ksq ^ 56);
    int mirror = (file_of(rel_ksq) >= 4) ? 7 : 0;
    int bucket = KING_BUCKETS[rel_ksq];
    int rel_color = (piece_color(p) == persp) ? 0 : 1;
    int rel_piece = rel_color * 6 + piece_type(p);
    int rel_sq = ((persp == WHITE) ? sq : (sq ^ 56)) ^ mirror;
    return bucket * INPUT_BASE + rel_piece * 64 + rel_sq;
}

inline int output_bucket(const Board& board) {
    int cnt = popcount(board.occ[2]);
    int b = (cnt - 2) / 4;
    return b < 0 ? 0 : (b >= OUTPUT_BUCKETS ? OUTPUT_BUCKETS - 1 : b);
}

struct alignas(16) Accumulator {
    int16_t colors[2][HIDDEN_SIZE];

    void refresh(const Board& board);
    void refresh_perspective(Color persp, const Board& board);
    void update_move_persp(Color persp, int ksq, Move m, Piece moved, Piece captured);
    void update_move(const Board& board_after, Move m, Piece moved, Piece captured);
};

bool load_weights(const std::string& path);
bool is_loaded();
int evaluate(const Board& board);
int evaluate_acc(const Accumulator& acc, const Board& board);

} // namespace nnue
} // namespace titan
