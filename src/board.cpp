#include "board.hpp"
#include <cstring>
#include <iostream>
#include <sstream>

namespace titan {

U64 KNIGHT_ATTACKS[64];
U64 KING_ATTACKS[64];
U64 PAWN_ATTACKS[2][64];
Magic BISHOP_MAGICS[64];
Magic ROOK_MAGICS[64];

namespace {

enum Dir { N = 0, NE, E, SE, S, SW, W, NW };
U64 RAYS[8][64];
U64 BISHOP_TABLE[5248];
U64 ROOK_TABLE[102400];

U64 ZOBRIST_PIECE[12][64];
U64 ZOBRIST_CASTLE[16];
U64 ZOBRIST_EP[8];
U64 ZOBRIST_SIDE;

uint64_t splitmix64(uint64_t& x) {
    uint64_t z = (x += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

// Castling mask update table per square
constexpr uint8_t CASTLE_MASK[64] = {
    13, 15, 15, 15, 12, 15, 15, 14, // rank 1: a1(13=~WQ), e1(12=~(WK|WQ)), h1(14=~WK)
    15, 15, 15, 15, 15, 15, 15, 15,
    15, 15, 15, 15, 15, 15, 15, 15,
    15, 15, 15, 15, 15, 15, 15, 15,
    15, 15, 15, 15, 15, 15, 15, 15,
    15, 15, 15, 15, 15, 15, 15, 15,
    15, 15, 15, 15, 15, 15, 15, 15,
     7, 15, 15, 15,  3, 15, 15, 11  // rank 8: a8(7=~BQ), e8(3=~(BK|BQ)), h8(11=~BK)
};

inline U64 ray_pos(Dir d, int sq, U64 occ) {
    U64 att = RAYS[d][sq];
    U64 b = att & occ;
    if (b) att ^= RAYS[d][lsb(b)];
    return att;
}

inline U64 ray_neg(Dir d, int sq, U64 occ) {
    U64 att = RAYS[d][sq];
    U64 b = att & occ;
    if (b) att ^= RAYS[d][msb(b)];
    return att;
}

U64 slow_bishop_attacks(int sq, U64 occ) {
    return ray_pos(NE, sq, occ) | ray_pos(NW, sq, occ) |
           ray_neg(SE, sq, occ) | ray_neg(SW, sq, occ);
}

U64 slow_rook_attacks(int sq, U64 occ) {
    return ray_pos(N, sq, occ) | ray_pos(E, sq, occ) |
           ray_neg(S, sq, occ) | ray_neg(W, sq, occ);
}

U64 slider_mask(int sq, bool is_rook) {
    U64 mask = 0;
    int f = file_of(sq), r = rank_of(sq);
    const int b_df[4] = {1, 1, -1, -1};
    const int b_dr[4] = {1, -1, 1, -1};
    const int r_df[4] = {0, 1, 0, -1};
    const int r_dr[4] = {1, 0, -1, 0};
    const int* dfs = is_rook ? r_df : b_df;
    const int* drs = is_rook ? r_dr : b_dr;
    for (int d = 0; d < 4; ++d) {
        int nf = f + dfs[d], nr = r + drs[d];
        while (nf + dfs[d] >= 0 && nf + dfs[d] < 8 && nr + drs[d] >= 0 && nr + drs[d] < 8) {
            mask |= (1ULL << make_sq(nf, nr));
            nf += dfs[d];
            nr += drs[d];
        }
    }
    return mask;
}

void init_magic_table(bool is_rook, Magic magics[64], U64* table, uint64_t& rng) {
    U64 occs[4096];
    U64 refs[4096];
    U64 used[4096];
    int offset = 0;

    for (int sq = 0; sq < 64; ++sq) {
        U64 mask = slider_mask(sq, is_rook);
        int bits = popcount(mask);
        int size = 1 << bits;
        int shift = 64 - bits;

        U64 sub = 0;
        for (int i = 0; i < size; ++i) {
            occs[i] = sub;
            refs[i] = is_rook ? slow_rook_attacks(sq, sub) : slow_bishop_attacks(sq, sub);
            sub = (sub - mask) & mask;
        }

        U64* slot = table + offset;
        while (true) {
            U64 magic = splitmix64(rng) & splitmix64(rng) & splitmix64(rng);
            if (popcount((mask * magic) & 0xFF00000000000000ULL) < 6) continue;

            std::memset(used, 0xFF, size * sizeof(U64));
            bool fail = false;
            for (int i = 0; i < size; ++i) {
                int idx = int((occs[i] * magic) >> shift);
                if (used[idx] == ~0ULL) {
                    used[idx] = refs[i];
                } else if (used[idx] != refs[i]) {
                    fail = true;
                    break;
                }
            }
            if (!fail) {
                std::memcpy(slot, used, size * sizeof(U64));
                magics[sq] = {slot, mask, magic, shift};
                offset += size;
                break;
            }
        }
    }
}

} // namespace

void init_tables() {
    static bool initialized = false;
    if (initialized) return;
    initialized = true;

    const int df[8] = { 0,  1, 1,  1,  0, -1, -1, -1};
    const int dr[8] = { 1,  1, 0, -1, -1, -1,  0,  1};

    for (int sq = 0; sq < 64; ++sq) {
        int f = file_of(sq);
        int r = rank_of(sq);

        // Rays
        for (int d = 0; d < 8; ++d) {
            U64 ray = 0;
            int nf = f + df[d], nr = r + dr[d];
            while (nf >= 0 && nf < 8 && nr >= 0 && nr < 8) {
                ray |= (1ULL << make_sq(nf, nr));
                nf += df[d];
                nr += dr[d];
            }
            RAYS[d][sq] = ray;
        }

        // Knight
        U64 bb = 1ULL << sq;
        U64 n = 0;
        n |= (bb & ~FILE_H) << 17;
        n |= (bb & ~FILE_A) << 15;
        n |= (bb & ~(FILE_G | FILE_H)) << 10;
        n |= (bb & ~(FILE_A | FILE_B)) << 6;
        n |= (bb & ~FILE_A) >> 17;
        n |= (bb & ~FILE_H) >> 15;
        n |= (bb & ~(FILE_A | FILE_B)) >> 10;
        n |= (bb & ~(FILE_G | FILE_H)) >> 6;
        KNIGHT_ATTACKS[sq] = n;

        // King
        U64 k = 0;
        for (int d = 0; d < 8; ++d) {
            int nf = f + df[d], nr = r + dr[d];
            if (nf >= 0 && nf < 8 && nr >= 0 && nr < 8)
                k |= (1ULL << make_sq(nf, nr));
        }
        KING_ATTACKS[sq] = k;

        // Pawns
        PAWN_ATTACKS[WHITE][sq] = ((bb & ~FILE_A) << 7) | ((bb & ~FILE_H) << 9);
        PAWN_ATTACKS[BLACK][sq] = ((bb & ~FILE_H) >> 7) | ((bb & ~FILE_A) >> 9);
    }

    uint64_t seed = 0x123456789ABCDEF0ULL;
    for (int p = 0; p < 12; ++p)
        for (int sq = 0; sq < 64; ++sq)
            ZOBRIST_PIECE[p][sq] = splitmix64(seed);
    for (int i = 0; i < 16; ++i)
        ZOBRIST_CASTLE[i] = splitmix64(seed);
    for (int i = 0; i < 8; ++i)
        ZOBRIST_EP[i] = splitmix64(seed);
    ZOBRIST_SIDE = splitmix64(seed);

    uint64_t magic_rng = 0x5A45524F58523130ULL;
    init_magic_table(false, BISHOP_MAGICS, BISHOP_TABLE, magic_rng);
    init_magic_table(true, ROOK_MAGICS, ROOK_TABLE, magic_rng);
}

Board::Board() {
    init_tables();
    set_fen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
}

void Board::clear() {
    std::memset(pieces, 0, sizeof(pieces));
    std::memset(occ, 0, sizeof(occ));
    for (int i = 0; i < 64; ++i) mailbox[i] = NO_PIECE;
    side = WHITE;
    castling = 0;
    ep_square = -1;
    halfmove = 0;
    fullmove = 1;
    hash = 0;
    pawn_hash = 0;
    non_pawn_hash[0] = 0;
    non_pawn_hash[1] = 0;
    history.clear();
}

void Board::put_piece(Piece p, int sq) {
    U64 b = 1ULL << sq;
    pieces[p] |= b;
    occ[piece_color(p)] |= b;
    occ[2] |= b;
    mailbox[sq] = p;
    U64 z = ZOBRIST_PIECE[p][sq];
    hash ^= z;
    PieceType pt = piece_type(p);
    if (pt == PAWN) pawn_hash ^= z;
    else if (pt != KING) non_pawn_hash[piece_color(p)] ^= z;
}

void Board::remove_piece(Piece p, int sq) {
    U64 b = ~(1ULL << sq);
    pieces[p] &= b;
    occ[piece_color(p)] &= b;
    occ[2] &= b;
    mailbox[sq] = NO_PIECE;
    U64 z = ZOBRIST_PIECE[p][sq];
    hash ^= z;
    PieceType pt = piece_type(p);
    if (pt == PAWN) pawn_hash ^= z;
    else if (pt != KING) non_pawn_hash[piece_color(p)] ^= z;
}

void Board::move_piece(Piece p, int from, int to) {
    U64 mask = (1ULL << from) | (1ULL << to);
    pieces[p] ^= mask;
    occ[piece_color(p)] ^= mask;
    occ[2] ^= mask;
    mailbox[from] = NO_PIECE;
    mailbox[to] = p;
    U64 z = ZOBRIST_PIECE[p][from] ^ ZOBRIST_PIECE[p][to];
    hash ^= z;
    PieceType pt = piece_type(p);
    if (pt == PAWN) pawn_hash ^= z;
    else if (pt != KING) non_pawn_hash[piece_color(p)] ^= z;
}

U64 Board::compute_hash() const {
    U64 h = 0;
    for (int sq = 0; sq < 64; ++sq) {
        if (mailbox[sq] != NO_PIECE) h ^= ZOBRIST_PIECE[mailbox[sq]][sq];
    }
    h ^= ZOBRIST_CASTLE[castling];
    if (ep_square != -1) h ^= ZOBRIST_EP[file_of(ep_square)];
    if (side == BLACK) h ^= ZOBRIST_SIDE;
    return h;
}

void Board::set_fen(const std::string& fen) {
    clear();
    std::istringstream iss(fen);
    std::string board_str, side_str, castle_str, ep_str;
    iss >> board_str >> side_str >> castle_str >> ep_str;
    if (!(iss >> halfmove)) halfmove = 0;
    if (!(iss >> fullmove)) fullmove = 1;

    int rank = 7, file = 0;
    for (char c : board_str) {
        if (c == '/') {
            rank--;
            file = 0;
        } else if (c >= '1' && c <= '8') {
            file += (c - '0');
        } else {
            Piece p = NO_PIECE;
            switch (c) {
                case 'P': p = W_PAWN; break;
                case 'N': p = W_KNIGHT; break;
                case 'B': p = W_BISHOP; break;
                case 'R': p = W_ROOK; break;
                case 'Q': p = W_QUEEN; break;
                case 'K': p = W_KING; break;
                case 'p': p = B_PAWN; break;
                case 'n': p = B_KNIGHT; break;
                case 'b': p = B_BISHOP; break;
                case 'r': p = B_ROOK; break;
                case 'q': p = B_QUEEN; break;
                case 'k': p = B_KING; break;
                default: break;
            }
            if (p != NO_PIECE) {
                put_piece(p, make_sq(file, rank));
                file++;
            }
        }
    }

    side = (side_str == "b") ? BLACK : WHITE;
    for (char c : castle_str) {
        if (c == 'K') castling |= WK_CASTLE;
        else if (c == 'Q') castling |= WQ_CASTLE;
        else if (c == 'k') castling |= BK_CASTLE;
        else if (c == 'q') castling |= BQ_CASTLE;
    }
    ep_square = (ep_str != "-" && ep_str.size() >= 2) ? str_to_sq(ep_str) : -1;
    hash = compute_hash();
}

std::string Board::to_fen() const {
    std::string s;
    const char* pchars = "PNBRQKpnbrqk";
    for (int r = 7; r >= 0; --r) {
        int empty = 0;
        for (int f = 0; f < 8; ++f) {
            Piece p = mailbox[make_sq(f, r)];
            if (p == NO_PIECE) {
                empty++;
            } else {
                if (empty) { s += char('0' + empty); empty = 0; }
                s += pchars[p];
            }
        }
        if (empty) s += char('0' + empty);
        if (r > 0) s += '/';
    }
    s += (side == WHITE ? " w " : " b ");
    std::string c;
    if (castling & WK_CASTLE) c += 'K';
    if (castling & WQ_CASTLE) c += 'Q';
    if (castling & BK_CASTLE) c += 'k';
    if (castling & BQ_CASTLE) c += 'q';
    s += (c.empty() ? "-" : c);
    s += ' ';
    s += (ep_square == -1 ? "-" : sq_to_str(ep_square));
    s += ' ' + std::to_string(halfmove) + ' ' + std::to_string(fullmove);
    return s;
}

void Board::print() const {
    const char* pchars = "PNBRQKpnbrqk";
    std::cout << "\n";
    for (int r = 7; r >= 0; --r) {
        std::cout << (r + 1) << "  ";
        for (int f = 0; f < 8; ++f) {
            Piece p = mailbox[make_sq(f, r)];
            std::cout << (p == NO_PIECE ? '.' : pchars[p]) << ' ';
        }
        std::cout << "\n";
    }
    std::cout << "   a b c d e f g h\n";
    std::cout << "FEN: " << to_fen() << "\n";
    std::cout << "Hash: " << std::hex << hash << std::dec << "\n\n";
}

bool Board::is_square_attacked(int sq, Color by) const {
    // Pawns: reverse lookup (if a pawn of color `by` attacks `sq`, a pawn of `~by` at `sq` attacks it)
    if (PAWN_ATTACKS[~by][sq] & pieces[make_piece(by, PAWN)]) return true;
    if (KNIGHT_ATTACKS[sq] & pieces[make_piece(by, KNIGHT)]) return true;
    if (KING_ATTACKS[sq] & pieces[make_piece(by, KING)]) return true;

    U64 bq = pieces[make_piece(by, BISHOP)] | pieces[make_piece(by, QUEEN)];
    if (bq && (bishop_attacks(sq, occ[2]) & bq)) return true;

    U64 rq = pieces[make_piece(by, ROOK)] | pieces[make_piece(by, QUEEN)];
    if (rq && (rook_attacks(sq, occ[2]) & rq)) return true;

    return false;
}

U64 Board::attackers_to(int sq, U64 occupied) const {
    U64 bq = pieces[W_BISHOP] | pieces[B_BISHOP] | pieces[W_QUEEN] | pieces[B_QUEEN];
    U64 rq = pieces[W_ROOK]   | pieces[B_ROOK]   | pieces[W_QUEEN] | pieces[B_QUEEN];
    return (PAWN_ATTACKS[BLACK][sq] & pieces[W_PAWN]) |
           (PAWN_ATTACKS[WHITE][sq] & pieces[B_PAWN]) |
           (KNIGHT_ATTACKS[sq] & (pieces[W_KNIGHT] | pieces[B_KNIGHT])) |
           (KING_ATTACKS[sq]   & (pieces[W_KING]   | pieces[B_KING])) |
           (bishop_attacks(sq, occupied) & bq) |
           (rook_attacks(sq, occupied) & rq);
}

bool Board::make_move(Move m, UndoInfo& undo) {
    undo.captured = NO_PIECE;
    undo.castling = castling;
    undo.ep_square = ep_square;
    undo.halfmove = halfmove;
    undo.hash = hash;

    history.push_back(hash);

    int from = move_from(m);
    int to = move_to(m);
    Piece moved = mailbox[from];
    PieceType pt = piece_type(moved);
    Color us = side;
    Color them = ~us;
    MoveFlag flag = move_flag(m);

    // Clear old ep hash
    if (ep_square != -1) hash ^= ZOBRIST_EP[file_of(ep_square)];
    hash ^= ZOBRIST_CASTLE[castling];

    ep_square = -1;
    halfmove++;

    if (pt == PAWN) halfmove = 0;

    if (flag == FLAG_EP) {
        int cap_sq = (us == WHITE) ? (to - 8) : (to + 8);
        undo.captured = mailbox[cap_sq];
        remove_piece(undo.captured, cap_sq);
        move_piece(moved, from, to);
        halfmove = 0;
    } else if (flag == FLAG_CASTLE) {
        move_piece(moved, from, to);
        if (to == from + 2) { // kingside
            move_piece(make_piece(us, ROOK), from + 3, from + 1);
        } else { // queenside
            move_piece(make_piece(us, ROOK), from - 4, from - 1);
        }
    } else {
        if (mailbox[to] != NO_PIECE) {
            undo.captured = mailbox[to];
            remove_piece(undo.captured, to);
            halfmove = 0;
        }
        move_piece(moved, from, to);

        if (flag == FLAG_DOUBLE_PUSH) {
            int ep = (us == WHITE) ? (from + 8) : (from - 8);
            // Only set EP hash if enemy pawn can actually capture
            if (PAWN_ATTACKS[us][ep] & pieces[make_piece(them, PAWN)]) {
                ep_square = ep;
                hash ^= ZOBRIST_EP[file_of(ep_square)];
            }
        }

        PieceType promo = move_promo(m);
        if (promo != NO_PIECE_TYPE) {
            remove_piece(moved, to);
            put_piece(make_piece(us, promo), to);
        }
    }

    castling &= CASTLE_MASK[from] & CASTLE_MASK[to];
    hash ^= ZOBRIST_CASTLE[castling];

    side = them;
    hash ^= ZOBRIST_SIDE;
    if (us == BLACK) fullmove++;

    // Legality check
    if (is_square_attacked(king_sq(us), them)) {
        unmake_move(m, undo);
        return false;
    }
    return true;
}

void Board::unmake_move(Move m, const UndoInfo& undo) {
    side = ~side;
    if (side == BLACK) fullmove--;

    int from = move_from(m);
    int to = move_to(m);
    MoveFlag flag = move_flag(m);
    PieceType promo = move_promo(m);

    if (flag == FLAG_EP) {
        move_piece(mailbox[to], to, from);
        int cap_sq = (side == WHITE) ? (to - 8) : (to + 8);
        put_piece(undo.captured, cap_sq);
    } else if (flag == FLAG_CASTLE) {
        move_piece(mailbox[to], to, from);
        if (to == from + 2) {
            move_piece(make_piece(side, ROOK), from + 1, from + 3);
        } else {
            move_piece(make_piece(side, ROOK), from - 1, from - 4);
        }
    } else {
        if (promo != NO_PIECE_TYPE) {
            remove_piece(mailbox[to], to);
            put_piece(make_piece(side, PAWN), from);
        } else {
            move_piece(mailbox[to], to, from);
        }
        if (undo.captured != NO_PIECE) {
            put_piece(undo.captured, to);
        }
    }

    castling = undo.castling;
    ep_square = undo.ep_square;
    halfmove = undo.halfmove;
    hash = undo.hash;
    history.pop_back();
}

void Board::make_null_move(UndoInfo& undo) {
    undo.ep_square = ep_square;
    undo.halfmove = halfmove;
    undo.hash = hash;
    history.push_back(hash);

    if (ep_square != -1) hash ^= ZOBRIST_EP[file_of(ep_square)];
    ep_square = -1;
    halfmove = 0; // Do not cross null moves in repetition detection
    side = ~side;
    hash ^= ZOBRIST_SIDE;
}

void Board::unmake_null_move(const UndoInfo& undo) {
    side = ~side;
    ep_square = undo.ep_square;
    halfmove = undo.halfmove;
    hash = undo.hash;
    history.pop_back();
}

void Board::generate_pseudo_moves(MoveList& list, bool captures_only) const {
    list.count = 0;
    Color us = side;
    Color them = ~us;
    U64 empty = ~occ[2];
    U64 enemies = occ[them];

    // Pawns
    U64 pawns = pieces[make_piece(us, PAWN)];
    int push_dir = (us == WHITE) ? 8 : -8;
    U64 promo_rank = (us == WHITE) ? RANK_7 : RANK_2;
    U64 start_rank = (us == WHITE) ? RANK_2 : RANK_7;

    U64 p_copy = pawns;
    while (p_copy) {
        int from = pop_lsb(p_copy);
        bool is_promo = ((1ULL << from) & promo_rank) != 0;

        // Captures
        U64 caps = PAWN_ATTACKS[us][from] & enemies;
        while (caps) {
            int to = pop_lsb(caps);
            if (is_promo) {
                list.push(encode_move(from, to, QUEEN, FLAG_NONE, true));
                list.push(encode_move(from, to, ROOK, FLAG_NONE, true));
                list.push(encode_move(from, to, BISHOP, FLAG_NONE, true));
                list.push(encode_move(from, to, KNIGHT, FLAG_NONE, true));
            } else {
                list.push(encode_move(from, to, NO_PIECE_TYPE, FLAG_NONE, true));
            }
        }

        // En passant
        if (ep_square != -1 && (PAWN_ATTACKS[us][from] & (1ULL << ep_square))) {
            list.push(encode_move(from, ep_square, NO_PIECE_TYPE, FLAG_EP, true));
        }

        // Pushes
        int to1 = from + push_dir;
        if (empty & (1ULL << to1)) {
            if (is_promo) {
                list.push(encode_move(from, to1, QUEEN, FLAG_NONE, false));
                if (!captures_only) {
                    list.push(encode_move(from, to1, ROOK, FLAG_NONE, false));
                    list.push(encode_move(from, to1, BISHOP, FLAG_NONE, false));
                    list.push(encode_move(from, to1, KNIGHT, FLAG_NONE, false));
                }
            } else if (!captures_only) {
                list.push(encode_move(from, to1, NO_PIECE_TYPE, FLAG_NONE, false));
                if ((1ULL << from) & start_rank) {
                    int to2 = from + 2 * push_dir;
                    if (empty & (1ULL << to2)) {
                        list.push(encode_move(from, to2, NO_PIECE_TYPE, FLAG_DOUBLE_PUSH, false));
                    }
                }
            }
        }
    }

    U64 targets = captures_only ? enemies : ~occ[us];

    // Knights
    U64 knights = pieces[make_piece(us, KNIGHT)];
    while (knights) {
        int from = pop_lsb(knights);
        U64 att = KNIGHT_ATTACKS[from] & targets;
        while (att) {
            int to = pop_lsb(att);
            list.push(encode_move(from, to, NO_PIECE_TYPE, FLAG_NONE, (enemies & (1ULL << to)) != 0));
        }
    }

    // Bishops
    U64 bishops = pieces[make_piece(us, BISHOP)];
    while (bishops) {
        int from = pop_lsb(bishops);
        U64 att = bishop_attacks(from, occ[2]) & targets;
        while (att) {
            int to = pop_lsb(att);
            list.push(encode_move(from, to, NO_PIECE_TYPE, FLAG_NONE, (enemies & (1ULL << to)) != 0));
        }
    }

    // Rooks
    U64 rooks = pieces[make_piece(us, ROOK)];
    while (rooks) {
        int from = pop_lsb(rooks);
        U64 att = rook_attacks(from, occ[2]) & targets;
        while (att) {
            int to = pop_lsb(att);
            list.push(encode_move(from, to, NO_PIECE_TYPE, FLAG_NONE, (enemies & (1ULL << to)) != 0));
        }
    }

    // Queens
    U64 queens = pieces[make_piece(us, QUEEN)];
    while (queens) {
        int from = pop_lsb(queens);
        U64 att = queen_attacks(from, occ[2]) & targets;
        while (att) {
            int to = pop_lsb(att);
            list.push(encode_move(from, to, NO_PIECE_TYPE, FLAG_NONE, (enemies & (1ULL << to)) != 0));
        }
    }

    // King
    int ksq = king_sq(us);
    U64 katt = KING_ATTACKS[ksq] & targets;
    while (katt) {
        int to = pop_lsb(katt);
        list.push(encode_move(ksq, to, NO_PIECE_TYPE, FLAG_NONE, (enemies & (1ULL << to)) != 0));
    }

    // Castling
    if (!captures_only) {
        if (us == WHITE) {
            if ((castling & WK_CASTLE) && !(occ[2] & ((1ULL << 5) | (1ULL << 6)))) {
                if (!is_square_attacked(4, BLACK) && !is_square_attacked(5, BLACK) && !is_square_attacked(6, BLACK))
                    list.push(encode_move(4, 6, NO_PIECE_TYPE, FLAG_CASTLE, false));
            }
            if ((castling & WQ_CASTLE) && !(occ[2] & ((1ULL << 1) | (1ULL << 2) | (1ULL << 3)))) {
                if (!is_square_attacked(4, BLACK) && !is_square_attacked(3, BLACK) && !is_square_attacked(2, BLACK))
                    list.push(encode_move(4, 2, NO_PIECE_TYPE, FLAG_CASTLE, false));
            }
        } else {
            if ((castling & BK_CASTLE) && !(occ[2] & ((1ULL << 61) | (1ULL << 62)))) {
                if (!is_square_attacked(60, WHITE) && !is_square_attacked(61, WHITE) && !is_square_attacked(62, WHITE))
                    list.push(encode_move(60, 62, NO_PIECE_TYPE, FLAG_CASTLE, false));
            }
            if ((castling & BQ_CASTLE) && !(occ[2] & ((1ULL << 57) | (1ULL << 58) | (1ULL << 59)))) {
                if (!is_square_attacked(60, WHITE) && !is_square_attacked(59, WHITE) && !is_square_attacked(58, WHITE))
                    list.push(encode_move(60, 58, NO_PIECE_TYPE, FLAG_CASTLE, false));
            }
        }
    }
}

void Board::generate_legal_moves(MoveList& list, bool captures_only) {
    MoveList pseudo;
    generate_pseudo_moves(pseudo, captures_only);
    list.count = 0;
    UndoInfo undo;
    for (int i = 0; i < pseudo.count; ++i) {
        if (make_move(pseudo.moves[i], undo)) {
            unmake_move(pseudo.moves[i], undo);
            list.push(pseudo.moves[i]);
        }
    }
}

Move Board::parse_uci_move(const std::string& uci) {
    MoveList legal;
    generate_legal_moves(legal);
    for (int i = 0; i < legal.count; ++i) {
        if (move_to_uci(legal.moves[i]) == uci) return legal.moves[i];
    }
    return MOVE_NONE;
}

bool Board::see_ge(Move m, int threshold) const {
    if (move_flag(m) == FLAG_CASTLE) return 0 >= threshold;

    static constexpr int SEE_VAL[7] = {100, 320, 330, 500, 900, 20000, 0};

    int from = move_from(m);
    int to = move_to(m);
    PieceType promo = move_promo(m);
    MoveFlag flag = move_flag(m);

    PieceType next_victim = (promo != NO_PIECE_TYPE) ? promo : piece_type(mailbox[from]);
    PieceType captured = (flag == FLAG_EP) ? PAWN : piece_type(mailbox[to]);

    int swap = SEE_VAL[captured] - threshold;
    if (promo != NO_PIECE_TYPE) swap += SEE_VAL[promo] - SEE_VAL[PAWN];
    if (swap < 0) return false;

    swap = SEE_VAL[next_victim] - swap;
    if (swap <= 0) return true;

    U64 occupied = (occ[2] ^ (1ULL << from)) | (1ULL << to);
    if (flag == FLAG_EP) {
        int cap_sq = (side == WHITE) ? (to - 8) : (to + 8);
        occupied ^= (1ULL << cap_sq);
    }

    U64 diag_sliders = pieces[W_BISHOP] | pieces[B_BISHOP] | pieces[W_QUEEN] | pieces[B_QUEEN];
    U64 ortho_sliders = pieces[W_ROOK]  | pieces[B_ROOK]   | pieces[W_QUEEN] | pieces[B_QUEEN];
    U64 attackers = attackers_to(to, occupied);

    bool res = true;
    Color stm = side;

    while (true) {
        stm = ~stm;
        attackers &= occupied;
        U64 stm_att = attackers & occ[stm];
        if (!stm_att) break;

        PieceType pt = NO_PIECE_TYPE;
        U64 bb = 0;
        for (int p = PAWN; p <= KING; ++p) {
            bb = stm_att & pieces[make_piece(stm, PieceType(p))];
            if (bb) {
                pt = PieceType(p);
                break;
            }
        }

        if (pt == KING) {
            // King cannot capture if opponent still has attackers on the square
            if (attackers & occ[~stm]) break;
        }

        res = !res;
        swap = SEE_VAL[pt] - swap;
        if (swap < 0) break;

        occupied ^= (1ULL << lsb(bb));
        if (pt == PAWN || pt == BISHOP || pt == QUEEN)
            attackers |= bishop_attacks(to, occupied) & diag_sliders;
        if (pt == ROOK || pt == QUEEN)
            attackers |= rook_attacks(to, occupied) & ortho_sliders;
    }

    return res;
}

bool Board::is_repetition(int ply) const {
    int n = int(history.size());
    int limit = std::max(0, n - halfmove);
    int count = 0;
    for (int i = n - 2; i >= limit; i -= 2) {
        if (history[i] == hash) {
            if ((n - i) <= ply) return true;
            if (++count >= 2) return true;
        }
    }
    return false;
}

bool Board::is_insufficient_material() const {
    if (pieces[W_PAWN] || pieces[B_PAWN] || pieces[W_ROOK] || pieces[B_ROOK] ||
        pieces[W_QUEEN] || pieces[B_QUEEN]) return false;
    int wn = popcount(pieces[W_KNIGHT]), wb = popcount(pieces[W_BISHOP]);
    int bn = popcount(pieces[B_KNIGHT]), bb = popcount(pieces[B_BISHOP]);
    if (wn + wb <= 1 && bn + bb <= 1) return true;
    return false;
}

bool Board::has_non_pawn_material(Color c) const {
    return (pieces[make_piece(c, KNIGHT)] | pieces[make_piece(c, BISHOP)] |
            pieces[make_piece(c, ROOK)] | pieces[make_piece(c, QUEEN)]) != 0;
}

U64 Board::perft(int depth) {
    if (depth == 0) return 1;
    MoveList list;
    generate_pseudo_moves(list);
    U64 nodes = 0;
    UndoInfo undo;
    for (int i = 0; i < list.count; ++i) {
        if (make_move(list.moves[i], undo)) {
            nodes += perft(depth - 1);
            unmake_move(list.moves[i], undo);
        }
    }
    return nodes;
}

} // namespace titan
