#pragma once

#include "board.hpp"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <vector>

namespace titan {

struct SearchLimits {
    int depth = 64;
    int64_t movetime_ms = -1;
    int64_t wtime_ms = -1;
    int64_t btime_ms = -1;
    int64_t winc_ms = 0;
    int64_t binc_ms = 0;
    int movestogo = 0;
    uint64_t max_nodes = 0;
    bool infinite = false;
};

enum Bound : uint8_t {
    BOUND_NONE = 0,
    BOUND_EXACT = 1,
    BOUND_LOWER = 2,
    BOUND_UPPER = 3
};

struct TTEntry {
    std::atomic<uint64_t> key{0};
    std::atomic<uint64_t> data{0};
};

class TranspositionTable {
public:
    TranspositionTable(size_t mb = 64);
    void resize(size_t mb);
    void clear();
    void new_search() { age = (age + 1) & 31; }

    bool probe(U64 hash, Move& move, int& score, int& depth, Bound& bound, bool& tt_pv, int ply) const;
    void store(U64 hash, Move move, int score, int depth, Bound bound, bool tt_pv, int ply);

private:
    std::vector<TTEntry> table;
    uint8_t age = 0;
};

class SearchEngine {
public:
    SearchEngine();
    void set_hash_mb(size_t mb) { tt.resize(mb); }
    void set_threads(int n) { num_threads = std::max(1, std::min(n, 16)); }
    void set_contempt(int cp) { contempt = std::clamp(cp, 0, 300); }
    int get_contempt() const { return contempt; }
    void set_skill(int s) { skill_level = std::clamp(s, 1, 20); }
    int get_skill() const { return skill_level; }
    void new_game();
    void stop() { stop_flag.store(true, std::memory_order_relaxed); }

    Move go(Board& board, const SearchLimits& limits, bool silent = false);

private:
    TranspositionTable tt;
    int num_threads = 1;
    int contempt = 25;
    int skill_level = 20;
    std::atomic<bool> stop_flag{false};
    std::atomic<uint64_t> total_nodes{0};
};

} // namespace titan
