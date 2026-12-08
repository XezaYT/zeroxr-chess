#pragma once

#include "board.hpp"
#include "eval.hpp"
#include "nnue.hpp"
#include "search.hpp"
#include <iostream>
#include <sstream>
#include <string>

namespace titan {
namespace uci {

inline void handle_position(Board& board, std::istringstream& iss) {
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

inline std::string move_to_san(Board& b, Move m) {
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

inline SearchLimits parse_go(std::istringstream& iss) {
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

inline void print_uci_info() {
    std::cout << "id name ZeroXR 2.0" << (nnue::is_loaded() ? " NNUE" : "") << "\n"
              << "id author ZeroXR\n"
              << "option name Hash type spin default 64 min 1 max 2048\n"
              << "option name Threads type spin default 1 min 1 max 16\n"
              << "option name Contempt type spin default 25 min 0 max 300\n"
              << "option name Skill Level type spin default 20 min 1 max 20\n"
              << "option name EvalFile type string default zeroxr.nnue\n"
              << "uciok\n" << std::flush;
}

inline void handle_setoption(SearchEngine& engine, std::istringstream& iss) {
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
    } else if ((name == "Skill Level" || name == "Skill") && !val.empty()) {
        engine.set_skill(std::stoi(val));
    } else if (name == "EvalFile" && !val.empty()) {
        nnue::load_weights(val);
    }
}

} // namespace uci
} // namespace titan
