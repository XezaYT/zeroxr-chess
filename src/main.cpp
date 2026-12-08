#include "board.hpp"
#include "eval.hpp"
#include "nnue.hpp"
#include "search.hpp"
#include <chrono>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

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

void handle_position(Board& board, std::istringstream& iss) {
    std::string token;
    if (!(iss >> token)) return;

    if (token == "startpos") {
        board.set_fen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
        iss >> token;
    } else if (token == "fen") {
        std::string fen;
        int parts = 0;
        while (parts < 6 && (iss >> token)) {
            if (token == "moves") break;
            if (!fen.empty()) fen += ' ';
            fen += token;
            parts++;
        }
        board.set_fen(fen);
        if (token != "moves") iss >> token;
    }

    if (token == "moves") {
        UndoInfo undo;
        while (iss >> token) {
            Move m = board.parse_uci_move(token);
            if (m != MOVE_NONE) {
                board.make_move(m, undo);
            }
        }
    }
}

std::string move_to_san(Board& b, Move m) {
    if (m == MOVE_NONE) return "0000";
    MoveFlag flag = move_flag(m);
    int from = move_from(m);
    int to = move_to(m);
    PieceType pt = piece_type(b.mailbox[from]);
    std::string san;

    if (flag == FLAG_CASTLE) {
        san = (file_of(to) > file_of(from)) ? "O-O" : "O-O-O";
    } else if (pt == PAWN) {
        if (move_is_capture(m)) {
            san += char('a' + file_of(from));
            san += 'x';
        }
        san += sq_to_str(to);
        PieceType promo = move_promo(m);
        if (promo != NO_PIECE_TYPE) {
            const char* pchars = " PNBRQK";
            san += '=';
            san += pchars[promo + 1];
        }
    } else {
        const char* pchars = " PNBRQK";
        san += pchars[pt + 1];

        MoveList legal;
        b.generate_legal_moves(legal);
        bool conflict = false, same_file = false, same_rank = false;
        for (int i = 0; i < legal.count; ++i) {
            Move om = legal.moves[i];
            if (om == m) continue;
            if (move_to(om) == to && piece_type(b.mailbox[move_from(om)]) == pt) {
                conflict = true;
                if (file_of(move_from(om)) == file_of(from)) same_file = true;
                if (rank_of(move_from(om)) == rank_of(from)) same_rank = true;
            }
        }
        if (conflict) {
            if (!same_file) san += char('a' + file_of(from));
            else if (!same_rank) san += char('1' + rank_of(from));
            else san += sq_to_str(from);
        }
        if (move_is_capture(m)) san += 'x';
        san += sq_to_str(to);
    }

    UndoInfo u;
    b.make_move(m, u);
    if (b.in_check()) {
        MoveList opp;
        b.generate_legal_moves(opp);
        san += (opp.count == 0) ? '#' : '+';
    }
    b.unmake_move(m, u);
    return san;
}

SearchLimits parse_go(std::istringstream& iss) {
    SearchLimits lim;
    std::string tok;
    while (iss >> tok) {
        if (tok == "depth") iss >> lim.depth;
        else if (tok == "movetime") iss >> lim.movetime_ms;
        else if (tok == "wtime") iss >> lim.wtime_ms;
        else if (tok == "btime") iss >> lim.btime_ms;
        else if (tok == "winc") iss >> lim.winc_ms;
        else if (tok == "binc") iss >> lim.binc_ms;
        else if (tok == "movestogo") iss >> lim.movestogo;
        else if (tok == "nodes") iss >> lim.max_nodes;
        else if (tok == "infinite") lim.infinite = true;
    }
    return lim;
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
            std::cout << "id name ZeroXR 1.0" << (nnue::is_loaded() ? " NNUE" : "") << "\n"
                      << "id author ZeroXR\n"
                      << "option name Hash type spin default 64 min 1 max 2048\n"
                      << "option name Threads type spin default 1 min 1 max 16\n"
                      << "option name Contempt type spin default 25 min 0 max 300\n"
                      << "option name EvalFile type string default zeroxr.nnue\n"
                      << "uciok\n" << std::flush;
        } else if (cmd == "isready") {
            std::cout << "readyok\n" << std::flush;
        } else if (cmd == "setoption") {
            join_search();
            std::string tok, name, val;
            while (iss >> tok) {
                if (tok == "name") {
                    while (iss >> tok && tok != "value") {
                        if (!name.empty()) name += ' ';
                        name += tok;
                    }
                }
                if (tok == "value") {
                    while (iss >> tok) {
                        if (!val.empty()) val += ' ';
                        val += tok;
                    }
                }
            }
            if (name == "Hash" && !val.empty()) {
                engine.set_hash_mb(std::stoul(val));
            } else if (name == "Threads" && !val.empty()) {
                engine.set_threads(std::stoi(val));
            } else if (name == "Contempt" && !val.empty()) {
                engine.set_contempt(std::stoi(val));
            } else if (name == "EvalFile" && !val.empty()) {
                nnue::load_weights(val);
            }
        } else if (cmd == "ucinewgame") {
            join_search();
            engine.new_game();
            board.set_fen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
        } else if (cmd == "position") {
            join_search();
            handle_position(board, iss);
        } else if (cmd == "go") {
            join_search();
            SearchLimits lim = parse_go(iss);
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
            std::string uci;
            iss >> uci;
            Move m = board.parse_uci_move(uci);
            std::cout << "SAN: " << move_to_san(board, m) << "\n" << std::flush;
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
