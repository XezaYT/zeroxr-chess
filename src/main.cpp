#include "board.hpp"
#include "eval.hpp"
#include "nnue.hpp"
#include "search.hpp"
#include "uci.hpp"
#include <chrono>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>

using namespace titan;

namespace {

bool run_perft_suite() {
    struct TestCase {
        const char* name;
        const char* fen;
        int depth;
        U64 expected;
    };

    const TestCase cases[] = {
        { "Startpos d4", "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 4, 197281 },
        { "Startpos d5", "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 5, 4865609 },
        { "Kiwipete d4", "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", 4, 4085603 },
        { "Pos3 d5",     "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 5, 674624 },
        { "Pos4 d4",     "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1", 4, 422333 },
        { "Pos5 d4",     "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8", 4, 2103487 },
        { "Pos6 d4",     "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10", 4, 3894594 }
    };

    bool all_ok = true;
    Board b;
    for (const auto& tc : cases) {
        b.set_fen(tc.fen);
        auto t0 = std::chrono::steady_clock::now();
        U64 got = b.perft(tc.depth);
        auto t1 = std::chrono::steady_clock::now();
        double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        double mnps = (double(got) / 1e6) / std::max(ms / 1000.0, 1e-6);
        bool ok = (got == tc.expected);
        all_ok &= ok;
        std::cout << (ok ? "[PASS] " : "[FAIL] ") << tc.name
                  << " | got=" << got << " expected=" << tc.expected
                  << " | " << ms << " ms (" << mnps << " MN/s)\n";
    }
    return all_ok;
}

} // namespace

int main(int argc, char** argv) {
    init_tables();
    init_eval();
    nnue::load_weights("zeroxr.nnue");

    if (argc > 1 && std::string(argv[1]) == "--perft") {
        return run_perft_suite() ? 0 : 1;
    }

    Board board;
    SearchEngine engine;
    std::thread search_thread;

    auto join_search = [&]() {
        if (search_thread.joinable()) {
            search_thread.join();
        }
    };

    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.empty()) continue;
        std::istringstream iss(line);
        std::string cmd;
        iss >> cmd;

        if (cmd == "uci") {
            uci::print_uci_info();
        } else if (cmd == "isready") {
            std::cout << "readyok\n" << std::flush;
        } else if (cmd == "setoption") {
            join_search();
            uci::handle_setoption(engine, iss);
        } else if (cmd == "ucinewgame") {
            join_search();
            engine.new_game();
            board.set_fen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
        } else if (cmd == "position") {
            join_search();
            uci::handle_position(board, iss);
        } else if (cmd == "go") {
            join_search();
            SearchLimits lim = uci::parse_go(iss);
            Board search_board = board;
            search_thread = std::thread([&engine, search_board, lim]() mutable {
                Move best = engine.go(search_board, lim, false);
                std::cout << "bestmove " << move_to_uci(best) << "\n" << std::flush;
            });
        } else if (cmd == "stop") {
            engine.stop();
            join_search();
        } else if (cmd == "quit") {
            engine.stop();
            join_search();
            break;
        } else if (cmd == "d") {
            board.print();
            std::cout << std::flush;
        } else if (cmd == "san") {
            std::string uci_s;
            iss >> uci_s;
            Move m = board.parse_uci_move(uci_s);
            std::cout << "SAN: " << uci::move_to_san(board, m) << "\n" << std::flush;
        } else if (cmd == "eval") {
            std::cout << "Eval (stm): " << evaluate(board) << " cp\n" << std::flush;
        } else if (cmd == "perft") {
            int d = 4;
            iss >> d;
            auto t0 = std::chrono::steady_clock::now();
            U64 nodes = board.perft(d);
            auto t1 = std::chrono::steady_clock::now();
            double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
            std::cout << "perft(" << d << ") = " << nodes << " (" << ms << " ms)\n" << std::flush;
        } else if (cmd == "perfttest") {
            run_perft_suite();
            std::cout << std::flush;
        }
    }

    engine.stop();
    join_search();
    return 0;
}
