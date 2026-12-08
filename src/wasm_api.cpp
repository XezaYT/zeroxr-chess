#include "board.hpp"
#include "eval.hpp"
#include "nnue.hpp"
#include "search.hpp"
#include "uci.hpp"
#include <iostream>
#include <memory>
#include <sstream>
#include <string>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#else
#define EMSCRIPTEN_KEEPALIVE
#endif

using namespace titan;

namespace {

Board g_board;
std::unique_ptr<SearchEngine> g_engine;
std::string g_last_output;
bool g_initialized = false;

void ensure_init() {
    if (!g_initialized) {
        init_tables();
        init_eval();
        g_engine = std::make_unique<SearchEngine>();
        g_engine->set_hash_mb(32);
        g_engine->set_threads(1);
        g_board.set_fen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
        g_initialized = true;
    }
}

} // namespace

extern "C" {

EMSCRIPTEN_KEEPALIVE
int zeroxr_init(const char* weights_path) {
    ensure_init();
    if (weights_path && weights_path[0] != '\0') {
        return nnue::load_weights(weights_path) ? 1 : 0;
    }
    return nnue::load_weights("/zeroxr.nnue") ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE
const char* zeroxr_command(const char* cmd_str) {
    ensure_init();
    g_last_output.clear();
    if (!cmd_str) return g_last_output.c_str();

    std::ostringstream cap;
    std::streambuf* old_cout = std::cout.rdbuf(cap.rdbuf());

    std::istringstream lines(cmd_str);
    std::string line;
    while (std::getline(lines, line)) {
        if (line.empty()) continue;
        std::istringstream iss(line);
        std::string cmd;
        iss >> cmd;

        if (cmd == "uci") {
            uci::print_uci_info();
        } else if (cmd == "isready") {
            std::cout << "readyok\n";
        } else if (cmd == "setoption") {
            uci::handle_setoption(*g_engine, iss);
        } else if (cmd == "ucinewgame") {
            g_engine->new_game();
            g_board.set_fen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
        } else if (cmd == "position") {
            uci::handle_position(g_board, iss);
        } else if (cmd == "go") {
            SearchLimits lim = uci::parse_go(iss);
            Move best = g_engine->go(g_board, lim, false);
            std::cout << "bestmove " << move_to_uci(best) << "\n";
        } else if (cmd == "eval") {
            std::cout << "Eval (stm): " << evaluate(g_board) << " cp\n";
        } else if (cmd == "san") {
            std::string uci_s;
            iss >> uci_s;
            Move m = g_board.parse_uci_move(uci_s);
            std::cout << "SAN: " << uci::move_to_san(g_board, m) << "\n";
        }
    }

    std::cout.rdbuf(old_cout);
    g_last_output = cap.str();
    return g_last_output.c_str();
}

} // extern "C"
