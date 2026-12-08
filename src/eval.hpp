#pragma once

#include "board.hpp"
#include <string>

namespace titan {

void init_eval();
int evaluate(const Board& board);

// NNUE interface (activated when weights are loaded)
namespace nnue {
    bool load_weights(const std::string& path);
    bool is_loaded();
    int evaluate(const Board& board);
}

} // namespace titan
