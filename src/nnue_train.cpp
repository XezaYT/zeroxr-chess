#include "board.hpp"
#include "eval.hpp"
#include "nnue.hpp"
#include "search.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iostream>
#include <mutex>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

using namespace titan;

namespace {

constexpr int INPUT = nnue::INPUT_SIZE;       // 12288
constexpr int HIDDEN = nnue::HIDDEN_SIZE;     // 512
constexpr int OUT_B = nnue::OUTPUT_BUCKETS;   // 8
constexpr size_t W_SIZE = size_t(INPUT) * HIDDEN;
constexpr int L2_STRIDE = HIDDEN * 2;         // 1024

constexpr uint32_t MAGIC = 0x4E52585A; // "ZXRN"
constexpr uint32_t VERSION = 2;

#pragma pack(push, 1)
struct BinSample {
    uint8_t count;
    uint8_t stm;
    int16_t score_cp;
    uint8_t wdl;        // 0=loss, 1=draw, 2=win (STM)
    uint8_t out_bucket; // 0..7
    uint16_t wf[32];
    uint16_t bf[32];
};
#pragma pack(pop)

bool verify_acc_recursive(Board& b, nnue::Accumulator& acc, int depth, uint64_t& checked) {
    nnue::Accumulator ref;
    ref.refresh(b);
    if (std::memcmp(acc.colors, ref.colors, sizeof(ref.colors)) != 0) {
        std::cerr << "ACCUMULATOR MISMATCH at FEN: " << b.to_fen() << "\n";
        return false;
    }
    checked++;
    if (depth == 0) return true;

    MoveList list;
    b.generate_pseudo_moves(list);
    UndoInfo undo;
    for (int i = 0; i < list.count; ++i) {
        Move m = list.moves[i];
        Piece moved = b.mailbox[move_from(m)];
        if (!b.make_move(m, undo)) continue;
        nnue::Accumulator next = acc;
        next.update_move(b, m, moved, undo.captured);
        bool ok = verify_acc_recursive(b, next, depth - 1, checked);
        b.unmake_move(m, undo);
        if (!ok) return false;
    }
    return true;
}

int cmd_verify() {
    std::string tmp_net = "/data/user/0/ai.antigem/files/usr/tmp/verify_zeroxr.nnue";
    if (!nnue::load_weights("zeroxr.nnue")) {
        std::vector<int16_t> w1(W_SIZE);
        std::vector<int16_t> b1(HIDDEN, 10);
        std::vector<int16_t> w2(OUT_B * L2_STRIDE, 2);
        std::vector<int32_t> b2(OUT_B, 5);
        for (size_t i = 0; i < W_SIZE; ++i) w1[i] = int16_t((i * 17) % 97 - 48);

        std::ofstream out(tmp_net, std::ios::binary);
        uint32_t magic = MAGIC, ver = VERSION, nb = nnue::NUM_KING_BUCKETS, hid = HIDDEN, ob = OUT_B;
        out.write(reinterpret_cast<const char*>(&magic), 4);
        out.write(reinterpret_cast<const char*>(&ver), 4);
        out.write(reinterpret_cast<const char*>(&nb), 4);
        out.write(reinterpret_cast<const char*>(&hid), 4);
        out.write(reinterpret_cast<const char*>(&ob), 4);
        out.write(reinterpret_cast<const char*>(w1.data()), w1.size() * 2);
        out.write(reinterpret_cast<const char*>(b1.data()), b1.size() * 2);
        out.write(reinterpret_cast<const char*>(w2.data()), w2.size() * 2);
        out.write(reinterpret_cast<const char*>(b2.data()), b2.size() * 4);
        out.close();
        if (!nnue::load_weights(tmp_net)) {
            std::cerr << "Failed to load verification net\n";
            return 1;
        }
    }

    const char* fens[] = {
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
        "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
        "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
        "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1",
        "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8"
    };
    uint64_t checked = 0;
    Board b;
    for (const char* fen : fens) {
        b.set_fen(fen);
        nnue::Accumulator acc;
        acc.refresh(b);
        if (!verify_acc_recursive(b, acc, 3, checked)) return 1;
    }
    std::cout << "[PASS] Verified ZeroXR 16-bucket mirrored NNUE accumulator parity across "
              << checked << " positions!\n";
    return 0;
}

int cmd_gen(int target_positions, const std::string& out_path, int threads) {
    std::ofstream out(out_path);
    if (!out) {
        std::cerr << "Failed to open output: " << out_path << "\n";
        return 1;
    }
    std::mutex io_mtx;
    std::atomic<int> total_pos{0};
    std::atomic<int> total_games{0};

    auto worker_fn = [&](int tid) {
        std::mt19937_64 rng(0x9E3779B97F4A7C15ULL ^ uint64_t(tid * 1337 + std::time(nullptr)));
        SearchEngine eng;
        eng.set_hash_mb(4);
        eng.set_threads(1);
        eng.set_contempt(60);

        struct GamePos {
            std::string fen;
            Color stm;
        };

        while (total_pos.load(std::memory_order_relaxed) < target_positions) {
            Board b;
            eng.new_game();

            int rand_plies = 6 + int(rng() % 5);
            bool aborted = false;
            UndoInfo undo;
            for (int p = 0; p < rand_plies; ++p) {
                MoveList legal;
                b.generate_legal_moves(legal);
                if (legal.count == 0) { aborted = true; break; }
                b.make_move(legal.moves[rng() % legal.count], undo);
            }
            if (aborted) continue;

            std::vector<GamePos> game_fens;
            int white_result = 1;

            for (int ply = 0; ply < 180; ++ply) {
                MoveList legal;
                b.generate_legal_moves(legal);
                if (legal.count == 0) {
                    white_result = b.in_check() ? ((b.side == WHITE) ? 0 : 2) : 1;
                    break;
                }
                if (b.halfmove >= 100 || b.is_repetition(0) || b.is_insufficient_material()) {
                    white_result = 1;
                    break;
                }

                SearchLimits lim;
                lim.max_nodes = 2000;
                lim.depth = 12;
                Move m = eng.go(b, lim, true);
                if (m == MOVE_NONE) break;

                if (!b.in_check() && !move_is_capture(m) && move_promo(m) == NO_PIECE_TYPE && (rng() % 100) < 25) {
                    game_fens.push_back({b.to_fen(), b.side});
                }

                b.make_move(m, undo);

                if (ply > 20 && (ply % 4 == 0)) {
                    int ev = evaluate(b);
                    if (std::abs(ev) > 950) {
                        Color winner = (ev > 0) ? b.side : ~b.side;
                        white_result = (winner == WHITE) ? 2 : 0;
                        break;
                    }
                }
            }

            if (game_fens.empty()) continue;

            std::ostringstream buf;
            for (const auto& gp : game_fens) {
                int wdl = (gp.stm == WHITE) ? white_result : (2 - white_result);
                buf << gp.fen << "|" << wdl << "\n";
            }

            {
                std::lock_guard<std::mutex> lk(io_mtx);
                out << buf.str();
            }
            total_games.fetch_add(1, std::memory_order_relaxed);
            int cur = total_pos.fetch_add(int(game_fens.size()), std::memory_order_relaxed) + int(game_fens.size());
            if ((total_games.load() % 100) == 0 && tid == 0) {
                std::cout << "Generated " << cur << "/" << target_positions
                          << " positions (" << total_games.load() << " games)...\n" << std::flush;
            }
        }
    };

    std::vector<std::thread> workers;
    for (int t = 0; t < threads; ++t) workers.emplace_back(worker_fn, t);
    for (auto& th : workers) th.join();
    std::cout << "Done! Generated " << total_pos.load() << " positions in " << out_path << "\n";
    return 0;
}

int cmd_pack(const std::string& in_txt, const std::string& out_bin) {
    std::ifstream in(in_txt);
    std::ofstream out(out_bin, std::ios::binary);
    if (!in || !out) {
        std::cerr << "Failed to open files for packing\n";
        return 1;
    }

    Board b;
    std::string line;
    size_t count = 0;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        auto p1 = line.find('|');
        auto p2 = line.find('|', p1 + 1);
        if (p1 == std::string::npos || p2 == std::string::npos) continue;

        std::string fen = line.substr(0, p1);
        int score_cp = std::stoi(line.substr(p1 + 1, p2 - p1 - 1));
        int wdl = std::stoi(line.substr(p2 + 1));

        b.set_fen(fen);
        BinSample s{};
        s.stm = uint8_t(b.side);
        s.score_cp = int16_t(std::clamp(score_cp, -3000, 3000));
        s.wdl = uint8_t(std::clamp(wdl, 0, 2));
        s.out_bucket = uint8_t(nnue::output_bucket(b));

        int wksq = b.king_sq(WHITE);
        int bksq = b.king_sq(BLACK);
        U64 occ = b.occ[2];
        uint8_t n = 0;
        while (occ && n < 32) {
            int sq = pop_lsb(occ);
            Piece p = b.mailbox[sq];
            s.wf[n] = uint16_t(nnue::feature_index(WHITE, wksq, p, sq));
            s.bf[n] = uint16_t(nnue::feature_index(BLACK, bksq, p, sq));
            n++;
        }
        s.count = n;
        out.write(reinterpret_cast<const char*>(&s), sizeof(s));
        count++;
    }
    std::cout << "Packed " << count << " ZeroXR binary samples to " << out_bin << "\n";
    return 0;
}

inline float sigmoid(float x) {
    return 1.0f / (1.0f + std::exp(-std::clamp(x, -15.0f, 15.0f)));
}

int cmd_train(const std::string& bin_path, const std::string& out_nnue, int epochs, int threads) {
    std::ifstream in(bin_path, std::ios::binary | std::ios::ate);
    if (!in) {
        std::cerr << "Failed to open dataset: " << bin_path << "\n";
        return 1;
    }
    size_t fsize = size_t(in.tellg());
    in.seekg(0);
    size_t total_samples = fsize / sizeof(BinSample);
    std::vector<BinSample> samples(total_samples);
    in.read(reinterpret_cast<char*>(samples.data()), total_samples * sizeof(BinSample));
    std::cout << "Loaded " << total_samples << " samples (" << (fsize / (1024 * 1024)) << " MB)\n";

    std::mt19937 rng(42);
    std::shuffle(samples.begin(), samples.end(), rng);

    size_t val_n = std::max<size_t>(500, total_samples / 20);
    size_t train_n = total_samples - val_n;

    std::vector<float> w1(W_SIZE), b1(HIDDEN, 0.0f);
    std::vector<float> w2(OUT_B * L2_STRIDE), b2(OUT_B, 0.0f);

    std::normal_distribution<float> init_w1(0.0f, 1.0f / std::sqrt(24.0f));
    std::normal_distribution<float> init_w2(0.0f, 1.0f / std::sqrt(float(L2_STRIDE)));
    for (float& x : w1) x = init_w1(rng);
    for (float& x : w2) x = init_w2(rng);

    std::vector<float> m_w1(W_SIZE, 0.0f), v_w1(W_SIZE, 0.0f);
    std::vector<float> m_b1(HIDDEN, 0.0f), v_b1(HIDDEN, 0.0f);
    std::vector<float> m_w2(OUT_B * L2_STRIDE, 0.0f), v_w2(OUT_B * L2_STRIDE, 0.0f);
    std::vector<float> m_b2(OUT_B, 0.0f), v_b2(OUT_B, 0.0f);

    std::vector<float> best_w1 = w1, best_b1 = b1, best_w2 = w2, best_b2 = b2;
    double best_val_loss = 1e9;

    struct GradBuf {
        std::vector<float> gw1, gb1, gw2, gb2;
        double loss_sum = 0.0;
        GradBuf() : gw1(W_SIZE, 0.0f), gb1(HIDDEN, 0.0f), gw2(OUT_B * L2_STRIDE, 0.0f), gb2(OUT_B, 0.0f) {}
        void zero() {
            std::fill(gw1.begin(), gw1.end(), 0.0f);
            std::fill(gb1.begin(), gb1.end(), 0.0f);
            std::fill(gw2.begin(), gw2.end(), 0.0f);
            std::fill(gb2.begin(), gb2.end(), 0.0f);
            loss_sum = 0.0;
        }
    };
    std::vector<GradBuf> tgrads(threads);

    const int batch_size = 1024;
    const float wdl_blend = 0.85f;
    const float wd = 1e-4f;
    const float beta1 = 0.9f, beta2 = 0.999f, eps = 1e-8f;
    int adam_step = 0;

    std::vector<size_t> order(train_n);
    for (size_t i = 0; i < train_n; ++i) order[i] = i;

    auto adamw_vec = [&](std::vector<float>& w, const std::vector<float>& g,
                         std::vector<float>& m, std::vector<float>& v,
                         float lr, float bc1, float bc2, float inv_bs, float clamp_lim) {
        for (size_t i = 0; i < w.size(); ++i) {
            float gi = g[i] * inv_bs;
            m[i] = beta1 * m[i] + (1.0f - beta1) * gi;
            v[i] = beta2 * v[i] + (1.0f - beta2) * gi * gi;
            float mh = m[i] / bc1;
            float vh = v[i] / bc2;
            w[i] = w[i] * (1.0f - lr * wd) - lr * mh / (std::sqrt(vh) + eps);
            w[i] = std::clamp(w[i], -clamp_lim, clamp_lim);
        }
    };

    for (int ep = 1; ep <= epochs; ++ep) {
        std::shuffle(order.begin(), order.end(), rng);
        float progress = float(ep - 1) / std::max(1, epochs - 1);
        float lr = 0.0001f + 0.5f * (0.002f - 0.0001f) * (1.0f + std::cos(3.14159265f * progress));
        double train_loss_sum = 0.0;

        for (size_t start = 0; start < train_n; start += batch_size) {
            size_t end = std::min(train_n, start + batch_size);
            size_t cur_bs = end - start;

            std::vector<std::thread> pool;
            for (int t = 0; t < threads; ++t) {
                tgrads[t].zero();
                size_t t0 = start + (cur_bs * t) / threads;
                size_t t1 = start + (cur_bs * (t + 1)) / threads;
                pool.emplace_back([&, t, t0, t1]() {
                    auto& gb = tgrads[t];
                    float h0[HIDDEN], h1[HIDDEN], gh0[HIDDEN], gh1[HIDDEN];
                    for (size_t idx = t0; idx < t1; ++idx) {
                        const BinSample& s = samples[order[idx]];
                        const uint16_t* f_stm = (s.stm == WHITE) ? s.wf : s.bf;
                        const uint16_t* f_nstm = (s.stm == WHITE) ? s.bf : s.wf;
                        int ob = s.out_bucket;
                        const float* cw2 = &w2[size_t(ob) * L2_STRIDE];
                        float* gw2_ptr = &gb.gw2[size_t(ob) * L2_STRIDE];

                        std::memcpy(h0, b1.data(), sizeof(h0));
                        std::memcpy(h1, b1.data(), sizeof(h1));
                        for (int k = 0; k < s.count; ++k) {
                            const float* p0 = &w1[size_t(f_stm[k]) * HIDDEN];
                            const float* p1 = &w1[size_t(f_nstm[k]) * HIDDEN];
                            for (int i = 0; i < HIDDEN; ++i) {
                                h0[i] += p0[i];
                                h1[i] += p1[i];
                            }
                        }

                        float raw = b2[ob];
                        for (int i = 0; i < HIDDEN; ++i) {
                            float a0 = std::clamp(h0[i], 0.0f, 1.0f);
                            float a1 = std::clamp(h1[i], 0.0f, 1.0f);
                            raw += (a0 * a0) * cw2[i] + (a1 * a1) * cw2[HIDDEN + i];
                        }

                        float pred = sigmoid(raw);
                        float sf_wdl = sigmoid(float(s.score_cp) / 400.0f);
                        float target = wdl_blend * sf_wdl + (1.0f - wdl_blend) * (float(s.wdl) * 0.5f);
                        float diff = pred - target;
                        gb.loss_sum += double(diff * diff);

                        float g_out = 2.0f * diff * pred * (1.0f - pred);
                        gb.gb2[ob] += g_out;

                        for (int i = 0; i < HIDDEN; ++i) {
                            float a0 = std::clamp(h0[i], 0.0f, 1.0f);
                            float a1 = std::clamp(h1[i], 0.0f, 1.0f);
                            gw2_ptr[i] += g_out * (a0 * a0);
                            gw2_ptr[HIDDEN + i] += g_out * (a1 * a1);

                            gh0[i] = (h0[i] > 0.0f && h0[i] < 1.0f) ? (g_out * cw2[i] * 2.0f * h0[i]) : 0.0f;
                            gh1[i] = (h1[i] > 0.0f && h1[i] < 1.0f) ? (g_out * cw2[HIDDEN + i] * 2.0f * h1[i]) : 0.0f;
                            gb.gb1[i] += gh0[i] + gh1[i];
                        }

                        for (int k = 0; k < s.count; ++k) {
                            float* g0 = &gb.gw1[size_t(f_stm[k]) * HIDDEN];
                            float* g1 = &gb.gw1[size_t(f_nstm[k]) * HIDDEN];
                            for (int i = 0; i < HIDDEN; ++i) {
                                g0[i] += gh0[i];
                                g1[i] += gh1[i];
                            }
                        }
                    }
                });
            }
            for (auto& th : pool) th.join();

            for (int t = 1; t < threads; ++t) {
                for (size_t i = 0; i < W_SIZE; ++i) tgrads[0].gw1[i] += tgrads[t].gw1[i];
                for (int i = 0; i < HIDDEN; ++i) tgrads[0].gb1[i] += tgrads[t].gb1[i];
                for (int i = 0; i < OUT_B * L2_STRIDE; ++i) tgrads[0].gw2[i] += tgrads[t].gw2[i];
                for (int i = 0; i < OUT_B; ++i) tgrads[0].gb2[i] += tgrads[t].gb2[i];
                tgrads[0].loss_sum += tgrads[t].loss_sum;
            }
            train_loss_sum += tgrads[0].loss_sum;

            adam_step++;
            float bc1 = 1.0f - std::pow(beta1, float(adam_step));
            float bc2 = 1.0f - std::pow(beta2, float(adam_step));
            float inv_bs = 1.0f / float(cur_bs);

            adamw_vec(w1, tgrads[0].gw1, m_w1, v_w1, lr, bc1, bc2, inv_bs, 1.98f);
            adamw_vec(b1, tgrads[0].gb1, m_b1, v_b1, lr, bc1, bc2, inv_bs, 1.98f);
            adamw_vec(w2, tgrads[0].gw2, m_w2, v_w2, lr, bc1, bc2, inv_bs, 7.98f);
            adamw_vec(b2, tgrads[0].gb2, m_b2, v_b2, lr, bc1, bc2, inv_bs, 7.98f);
        }

        double val_loss = 0.0;
        for (size_t idx = train_n; idx < total_samples; ++idx) {
            const BinSample& s = samples[idx];
            const uint16_t* f_stm = (s.stm == WHITE) ? s.wf : s.bf;
            const uint16_t* f_nstm = (s.stm == WHITE) ? s.bf : s.wf;
            int ob = s.out_bucket;
            const float* cw2 = &w2[size_t(ob) * L2_STRIDE];
            float h0[HIDDEN], h1[HIDDEN];
            std::memcpy(h0, b1.data(), sizeof(h0));
            std::memcpy(h1, b1.data(), sizeof(h1));
            for (int k = 0; k < s.count; ++k) {
                const float* p0 = &w1[size_t(f_stm[k]) * HIDDEN];
                const float* p1 = &w1[size_t(f_nstm[k]) * HIDDEN];
                for (int i = 0; i < HIDDEN; ++i) {
                    h0[i] += p0[i];
                    h1[i] += p1[i];
                }
            }
            float raw = b2[ob];
            for (int i = 0; i < HIDDEN; ++i) {
                float a0 = std::clamp(h0[i], 0.0f, 1.0f);
                float a1 = std::clamp(h1[i], 0.0f, 1.0f);
                raw += (a0 * a0) * cw2[i] + (a1 * a1) * cw2[HIDDEN + i];
            }
            float pred = sigmoid(raw);
            float sf_wdl = sigmoid(float(s.score_cp) / 400.0f);
            float target = wdl_blend * sf_wdl + (1.0f - wdl_blend) * (float(s.wdl) * 0.5f);
            float diff = pred - target;
            val_loss += double(diff * diff);
        }

        double tr = train_loss_sum / double(train_n);
        double vl = val_loss / double(val_n);
        if (vl < best_val_loss) {
            best_val_loss = vl;
            best_w1 = w1;
            best_b1 = b1;
            best_w2 = w2;
            best_b2 = b2;
        }
        std::cout << "Epoch " << ep << "/" << epochs
                  << " | lr=" << lr
                  << " | train_loss=" << tr
                  << " | val_loss=" << vl
                  << (vl == best_val_loss ? " *" : "") << "\n" << std::flush;
    }

    std::vector<int16_t> qw1(W_SIZE), qb1(HIDDEN), qw2(OUT_B * L2_STRIDE);
    std::vector<int32_t> qb2(OUT_B);
    for (size_t i = 0; i < W_SIZE; ++i) qw1[i] = int16_t(std::round(best_w1[i] * nnue::QA));
    for (int i = 0; i < HIDDEN; ++i) qb1[i] = int16_t(std::round(best_b1[i] * nnue::QA));
    for (size_t i = 0; i < qw2.size(); ++i) qw2[i] = int16_t(std::round(best_w2[i] * nnue::QB));
    for (int i = 0; i < OUT_B; ++i) qb2[i] = int32_t(std::round(best_b2[i] * 254.0f * nnue::QB));

    std::ofstream out(out_nnue, std::ios::binary);
    uint32_t magic = MAGIC, ver = VERSION, nb = nnue::NUM_KING_BUCKETS, hid = HIDDEN, ob = OUT_B;
    out.write(reinterpret_cast<const char*>(&magic), 4);
    out.write(reinterpret_cast<const char*>(&ver), 4);
    out.write(reinterpret_cast<const char*>(&nb), 4);
    out.write(reinterpret_cast<const char*>(&hid), 4);
    out.write(reinterpret_cast<const char*>(&ob), 4);
    out.write(reinterpret_cast<const char*>(qw1.data()), qw1.size() * 2);
    out.write(reinterpret_cast<const char*>(qb1.data()), qb1.size() * 2);
    out.write(reinterpret_cast<const char*>(qw2.data()), qw2.size() * 2);
    out.write(reinterpret_cast<const char*>(qb2.data()), qb2.size() * 4);
    out.close();

    std::cout << "Saved ZeroXR NNUE weights to " << out_nnue
              << " (best_val_loss=" << best_val_loss << ")\n";
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    init_tables();
    init_eval();

    if (argc < 2) {
        std::cout << "Usage:\n"
                  << "  nnue_train --verify\n"
                  << "  nnue_train --gen <num_positions> <out.txt> [threads=6]\n"
                  << "  nnue_train --pack <labeled.txt> <dataset.bin>\n"
                  << "  nnue_train --train <dataset.bin> <out.nnue> [epochs=25] [threads=6]\n";
        return 0;
    }

    std::string mode = argv[1];
    if (mode == "--verify") {
        return cmd_verify();
    } else if (mode == "--gen" && argc >= 4) {
        int n = std::stoi(argv[2]);
        std::string out = argv[3];
        int th = (argc >= 5) ? std::stoi(argv[4]) : 6;
        return cmd_gen(n, out, th);
    } else if (mode == "--pack" && argc >= 4) {
        return cmd_pack(argv[2], argv[3]);
    } else if (mode == "--train" && argc >= 4) {
        int ep = (argc >= 5) ? std::stoi(argv[4]) : 25;
        int th = (argc >= 6) ? std::stoi(argv[5]) : 6;
        return cmd_train(argv[2], argv[3], ep, th);
    }
    return 1;
}
