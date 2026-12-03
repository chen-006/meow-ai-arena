#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <numeric>
#include <vector>

#include "../donors/astra_configurable.hpp"
#include "../donors/donor_opus.hpp"
#include "../donors/donor_neon.hpp"

static const soccer::Config G_CFG;

// H-style wrappers (with timing accumulation)
static pitch::V opus_H_move(const pitch::State& s, pitch::V* out5, int* out_n) {
    long long r[30], ax, ay, kx, ky;
    pitch::raw_from_state(s, r);
    double ax5[5], ay5[5];
    if (pitch::PROF.enabled) {
        bot_opus::init_once();
        const bot_opus::ft::Tables& TB = bot_opus::ft::tables();
        float f[bot_opus::ft::NF], z[bot_opus::ft::N_OUT];
        int64_t t0 = pitch::now_ns();
        bot_opus::ft::features(r, f);
        int64_t t1 = pitch::now_ns();
        bot_opus::forward(f, z);
        int mv = 0;
        for (int i = 1; i < bot_opus::ft::N_MOVE; ++i) if (z[i] > z[mv]) mv = i;
        if (out5 && out_n) {
            int ord[bot_opus::ft::N_MOVE];
            for (int i = 0; i < bot_opus::ft::N_MOVE; ++i) ord[i] = i;
            std::partial_sort(ord, ord + 5, ord + bot_opus::ft::N_MOVE, [&](int a, int b) { return z[a] > z[b]; });
            for (int i = 0; i < 5; ++i) out5[i] = {double(TB.mv[ord[i]][0]), double(TB.mv[ord[i]][1])};
            *out_n = 5;
        }
        int64_t t2 = pitch::now_ns();
        pitch::PROF.move_feat_ns += (t1 - t0);
        pitch::PROF.move_nn_ns += (t2 - t1);
        return {double(TB.mv[mv][0]), double(TB.mv[mv][1])};
    }
    bot_opus::infer(r, ax, ay, kx, ky, false, out5 ? ax5 : nullptr, out5 ? ay5 : nullptr);
    if (out5 && out_n) {
        for (int i = 0; i < 5; ++i) out5[i] = {ax5[i], ay5[i]};
        *out_n = 5;
    }
    return {double(ax), double(ay)};
}

static pitch::V opus_opt_move(const pitch::State& s, pitch::V* out5, int* out_n) {
    long long r[30], ax, ay;
    pitch::raw_from_state(s, r);
    double ax5[5], ay5[5];
    bot_opus::infer_move_opt(
        r, ax, ay,
        out5 ? ax5 : nullptr, out5 ? ay5 : nullptr,
        pitch::PROF.enabled ? &pitch::PROF.move_feat_ns : nullptr,
        pitch::PROF.enabled ? &pitch::PROF.move_nn_ns : nullptr
    );
    if (out5 && out_n) {
        for (int i = 0; i < 5; ++i) out5[i] = {ax5[i], ay5[i]};
        *out_n = 5;
    }
    return {double(ax), double(ay)};
}

static pitch::V neon_H_move(const pitch::State& s, pitch::V* out5, int* out_n) {
    soccer::Obs o = pitch::obs_from_state(s);
    if (pitch::PROF.enabled) {
        bot_neon::init_once();
        float feat[bot_neon::agent::OBS_DIM], logits[bot_neon::agent::N_LOGITS];
        int64_t t0 = pitch::now_ns();
        bot_neon::agent::extract_features(G_CFG, o, feat);
        int64_t t1 = pitch::now_ns();
        bot_neon::agent::NET.forward(feat, logits);
        soccer::Action a = bot_neon::agent::decode_greedy(G_CFG, o, logits);
        if (out5 && out_n) {
            int mmag = bot_neon::agent::argmax_slice(logits, bot_neon::agent::N_MMAG);
            int mfine = bot_neon::agent::argmax_slice(logits + bot_neon::agent::N_MMAG + bot_neon::agent::N_MDIR, bot_neon::agent::N_MFINE);
            int ord[bot_neon::agent::N_MDIR];
            for (int i = 0; i < bot_neon::agent::N_MDIR; ++i) ord[i] = i;
            const float* md = logits + bot_neon::agent::N_MMAG;
            std::partial_sort(ord, ord + 5, ord + bot_neon::agent::N_MDIR, [&](int x, int y) { return md[x] > md[y]; });
            for (int i = 0; i < 5; ++i)
                out5[i] = {double(bot_neon::agent::MOVE_TBL[mmag][ord[i]][mfine][0]),
                           double(bot_neon::agent::MOVE_TBL[mmag][ord[i]][mfine][1])};
            *out_n = 5;
        }
        int64_t t2 = pitch::now_ns();
        pitch::PROF.move_feat_ns += (t1 - t0);
        pitch::PROF.move_nn_ns += (t2 - t1);
        return {double(a.ax), double(a.ay)};
    }
    double ax5[5], ay5[5];
    soccer::Action a = bot_neon::infer(G_CFG, o, false, false, false, out5 ? ax5 : nullptr, out5 ? ay5 : nullptr);
    if (out5 && out_n) {
        for (int i = 0; i < 5; ++i) out5[i] = {ax5[i], ay5[i]};
        *out_n = 5;
    }
    return {double(a.ax), double(a.ay)};
}

static bool G_NEON_LUT = false;
static pitch::V neon_opt_move(const pitch::State& s, pitch::V* out5, int* out_n) {
    soccer::Obs o = pitch::obs_from_state(s);
    long long ax, ay;
    double ax5[5], ay5[5];
    bot_neon::infer_move_opt(
        G_CFG, o, G_NEON_LUT, ax, ay,
        out5 ? ax5 : nullptr, out5 ? ay5 : nullptr,
        pitch::PROF.enabled ? &pitch::PROF.move_feat_ns : nullptr,
        pitch::PROF.enabled ? &pitch::PROF.move_nn_ns : nullptr
    );
    if (out5 && out_n) {
        for (int i = 0; i < 5; ++i) out5[i] = {ax5[i], ay5[i]};
        *out_n = 5;
    }
    return {double(ax), double(ay)};
}

struct FrameRec {
    int64_t r[30];
};

static std::vector<FrameRec> generate_frames() {
    pitch::HOOKS = {};
    pitch::SCFG = {};
    pitch::PROF.enabled = false;
    std::vector<FrameRec> frames;
    uint32_t seeds[2] = {1988146626u, 947566205u};
    for (int si = 0; si < 2; ++si) {
        soccer::Game g(G_CFG, seeds[si], 0, false);
        for (int step = 0; step < 1200; ++step) {
            soccer::Action acts[4];
            for (int p = 0; p < 4; ++p) {
                int64_t r[30], a[5];
                pitch::game_raw(g, p, r);
                if (p == 0 || p == 1) {
                    FrameRec fr;
                    std::memcpy(fr.r, r, sizeof(r));
                    frames.push_back(fr);
                }
                pitch::act(r, a);
                acts[p] = {a[0], a[1], a[2], a[3], 0, true};
            }
            g.step(acts);
        }
    }
    return frames;
}

static double pct(std::vector<double>& v, double p) {
    if (v.empty()) return 0;
    std::sort(v.begin(), v.end());
    size_t idx = std::min(v.size() - 1, size_t(p * (v.size() - 1)));
    return v[idx];
}

struct RunSummary {
    std::vector<std::array<int64_t, 4>> actions;
    double mean_ms, p50_ms, p95_ms, p99_ms, max_ms;
    double feat_ms, nn_ms, dead_tac_ms, shot_ms, field_ms, other_ms;
    double avg_move_calls, max_move_calls, avg_kick_calls, max_kick_calls, avg_est_calls, max_est_calls;
    double peak_feat_ms, peak_nn_ms, peak_tac_ms, peak_shot_ms, peak_field_ms, peak_other_ms;
    int peak_move_calls, peak_kick_calls, peak_est_calls;
    int over10_cnt;
};

static RunSummary profile_variant(const char* name, const std::vector<FrameRec>& frames,
                                  pitch::V (*mfn)(const pitch::State&, pitch::V*, int*),
                                  bool skip_dead_tac, bool is_donor) {
    pitch::HOOKS = {};
    pitch::HOOKS.move_fn = mfn;
    pitch::SCFG = {};
    pitch::SCFG.skip_dead_tactics = skip_dead_tac;
    pitch::PROF.enabled = true;

    // Warmup 20 frames
    for (int i = 0; i < 20; ++i) {
        int64_t a[5];
        pitch::PROF.reset();
        pitch::act(frames[i].r, a);
    }

    RunSummary rs{};
    rs.actions.resize(frames.size());
    std::vector<double> tot_ms_v;
    tot_ms_v.reserve(frames.size());

    double sum_tot = 0, sum_feat = 0, sum_nn = 0, sum_tac = 0, sum_shot = 0, sum_field = 0;
    double sum_mc = 0, sum_kc = 0, sum_ec = 0;
    int max_mc = 0, max_kc = 0, max_ec = 0;
    double best_peak = -1.0;
    int over10 = 0;

    for (size_t i = 0; i < frames.size(); ++i) {
        pitch::PROF.reset();
        int64_t a[5];
        pitch::act(frames[i].r, a);
        rs.actions[i] = {a[0], a[1], a[2], a[3]};

        double t_ms = pitch::PROF.total_ns * 1e-6;
        double f_ms = pitch::PROF.move_feat_ns * 1e-6;
        double n_ms = pitch::PROF.move_nn_ns * 1e-6;
        double tc_ms = pitch::PROF.astra_tactics_ns * 1e-6;
        double s_ms = pitch::PROF.shot_ns * 1e-6;
        double e_ms = pitch::PROF.field_ns * 1e-6;
        // Note: astra_tactics_ns inside estimate() is already included inside field_ns!
        // For clean non-overlapping breakdown:
        // Total = Move(feat+nn) + Shot + Field + Other(incl. non-estimate tactics, setup, g.step, hand_kick)
        // Wait: if !is_donor, move_feat+move_nn is ONLY from brain(s, nullptr) (not inside estimate where value!=nullptr)!
        // For dead tactics measurement, we can measure separately, or report astra_tactics_ns inside vs outside.
        double o_ms = std::max(0.0, t_ms - (f_ms + n_ms + s_ms + e_ms));

        tot_ms_v.push_back(t_ms);
        sum_tot += t_ms; sum_feat += f_ms; sum_nn += n_ms; sum_tac += tc_ms; sum_shot += s_ms; sum_field += e_ms;
        sum_mc += pitch::PROF.move_calls; sum_kc += pitch::PROF.kick_calls; sum_ec += pitch::PROF.est_calls;
        max_mc = std::max(max_mc, pitch::PROF.move_calls);
        max_kc = std::max(max_kc, pitch::PROF.kick_calls);
        max_ec = std::max(max_ec, pitch::PROF.est_calls);
        if (t_ms > 10.0) over10++;
        if (t_ms > best_peak) {
            best_peak = t_ms;
            rs.peak_feat_ms = f_ms; rs.peak_nn_ms = n_ms; rs.peak_tac_ms = tc_ms;
            rs.peak_shot_ms = s_ms; rs.peak_field_ms = e_ms; rs.peak_other_ms = o_ms;
            rs.peak_move_calls = pitch::PROF.move_calls;
            rs.peak_kick_calls = pitch::PROF.kick_calls;
            rs.peak_est_calls = pitch::PROF.est_calls;
        }
    }
    double N = double(frames.size());
    rs.mean_ms = sum_tot / N;
    rs.p50_ms = pct(tot_ms_v, 0.50);
    rs.p95_ms = pct(tot_ms_v, 0.95);
    rs.p99_ms = pct(tot_ms_v, 0.99);
    rs.max_ms = tot_ms_v.back();
    rs.feat_ms = sum_feat / N;
    rs.nn_ms = sum_nn / N;
    rs.dead_tac_ms = sum_tac / N;
    rs.shot_ms = sum_shot / N;
    rs.field_ms = sum_field / N;
    rs.other_ms = std::max(0.0, rs.mean_ms - (rs.feat_ms + rs.nn_ms + rs.shot_ms + rs.field_ms));
    rs.avg_move_calls = sum_mc / N; rs.max_move_calls = max_mc;
    rs.avg_kick_calls = sum_kc / N; rs.max_kick_calls = max_kc;
    rs.avg_est_calls = sum_ec / N; rs.max_est_calls = max_ec;
    rs.over10_cnt = over10;

    std::printf("%-16s | mean=%6.3f p50=%6.3f p95=%6.3f p99=%6.3f max=%7.3f (>10ms:%4d) | "
                "avg[MFeat=%5.3f MNN=%5.3f Shot=%5.3f Field=%5.3f Oth=%5.3f] | "
                "calls[M=%.1f/%d K=%.2f/%d E=%.1f/%d]\n",
                name, rs.mean_ms, rs.p50_ms, rs.p95_ms, rs.p99_ms, rs.max_ms, rs.over10_cnt,
                rs.feat_ms, rs.nn_ms, rs.shot_ms, rs.field_ms, rs.other_ms,
                rs.avg_move_calls, int(rs.max_move_calls), rs.avg_kick_calls, int(rs.max_kick_calls),
                rs.avg_est_calls, int(rs.max_est_calls));
    std::printf("   peak frame    | total=%7.3f ms -> MFeat=%6.3f MNN=%6.3f Shot=%6.3f Field=%6.3f Oth=%6.3f (calls M=%d K=%d E=%d)\n",
                rs.max_ms, rs.peak_feat_ms, rs.peak_nn_ms, rs.peak_shot_ms, rs.peak_field_ms, rs.peak_other_ms,
                rs.peak_move_calls, rs.peak_kick_calls, rs.peak_est_calls);
    return rs;
}

static void run_microbench(const std::vector<FrameRec>& frames) {
    pitch::PROF.enabled = false;
    bot_opus::init_opt();
    bot_neon::init_opt();
    const int N = std::min(1000, int(frames.size()));
    std::vector<pitch::State> st(N);
    std::vector<soccer::Obs> obs(N);
    std::vector<std::array<long long, 30>> raws(N);
    for (int i = 0; i < N; ++i) {
        st[i].load(frames[i].r);
        st[i].setup(2);
        obs[i] = pitch::obs_from_state(st[i]);
        pitch::raw_from_state(st[i], raws[i].data());
    }
    volatile double sink = 0;

    auto bench = [&](const char* label, int reps, auto fn) {
        int64_t t0 = pitch::now_ns();
        for (int r = 0; r < reps; ++r)
            for (int i = 0; i < N; ++i) fn(i);
        double us = double(pitch::now_ns() - t0) / (double(reps) * N * 1000.0);
        std::printf("  %-38s : %8.2f us/call\n", label, us);
    };

    std::printf("\n=== Single-Call Microbenchmark (N=%d real match states) ===\n", N);
    bench("Astra State::setup(0) [phys only]", 5, [&](int i) {
        pitch::State s; s.load(frames[i].r); s.setup(0); sink += s.chase.x;
    });
    bench("Astra State::setup(2) [+tactics+atk]", 5, [&](int i) {
        pitch::State s; s.load(frames[i].r); s.setup(2); sink += s.attackrun[0].x;
    });
    bench("Astra MoveNet features(192) only", 20, [&](int i) {
        float x[pitch::F]; st[i].features(x); sink += x[0];
    });
    bench("Astra MoveNet policy(s) [feat+NN]", 20, [&](int i) {
        sink += pitch::policy(st[i]);
    });
    bench("Astra ShotNet best_kick (128 cands)", 2, [&](int i) {
        sink += pitch::orig_best_kick(st[i]).value;
    });
    bench("Astra FieldNet estimate(move=true)", 5, [&](int i) {
        soccer::Game g = pitch::game_from(st[i]);
        sink += pitch::orig_estimate(g, 0, true);
    });
    bench("Astra FieldNet estimate(move=false)", 5, [&](int i) {
        soccer::Game g = pitch::game_from(st[i]);
        sink += pitch::orig_estimate(g, 0, false);
    });
    bench("Opus H ft::features(102) only", 5, [&](int i) {
        float f[bot_opus::ft::NF]; bot_opus::ft::features(raws[i].data(), f); sink += f[0];
    });
    bench("Opus H forward(170) [AVX2 dot]", 10, [&](int i) {
        float f[bot_opus::ft::NF]={}, z[bot_opus::ft::N_OUT]; bot_opus::forward(f, z); sink += z[0];
    });
    bench("Opus H full infer (feat+fwd170)", 5, [&](int i) {
        long long ax,ay,kx,ky; bot_opus::infer(raws[i].data(), ax, ay, kx, ky, false); sink += ax;
    });
    bench("Opus OPT features_fast(102) only", 5, [&](int i) {
        float f[bot_opus::ft::NF]; bot_opus::features_fast(raws[i].data(), f); sink += f[0];
    });
    bench("Opus OPT forward_move_opt(25) [tiled]", 20, [&](int i) {
        float f[bot_opus::ft::NF]={}, z[25]; bot_opus::forward_move_opt(f, z); sink += z[0];
    });
    bench("Opus OPT full infer_move_opt", 10, [&](int i) {
        long long ax,ay; bot_opus::infer_move_opt(raws[i].data(), ax, ay); sink += ax;
    });
    bench("Neon H extract_features(144) only", 5, [&](int i) {
        float f[144]; bot_neon::agent::extract_features(G_CFG, obs[i], f); sink += f[0];
    });
    bench("Neon H NET.forward(126) [AVX2 dot]", 5, [&](int i) {
        float f[144]={}, z[126]; bot_neon::agent::NET.forward(f, z); sink += z[0];
    });
    bench("Neon H full infer (feat+fwd126)", 3, [&](int i) {
        auto a = bot_neon::infer(G_CFG, obs[i], false, false, false); sink += a.ax;
    });
    bench("Neon OPT extract_features_fast(144)", 5, [&](int i) {
        float f[144]; bot_neon::extract_features_fast(G_CFG, obs[i], f); sink += f[0];
    });
    bench("Neon OPT fwd_move_opt(40, exact exp)", 10, [&](int i) {
        float f[144]={}, z[40]; bot_neon::forward_move_opt(f, z, false); sink += z[0];
    });
    bench("Neon OPT fwd_move_opt(40, LUT SiLU)", 10, [&](int i) {
        float f[144]={}, z[40]; bot_neon::forward_move_opt(f, z, true); sink += z[0];
    });
    bench("Neon OPT full infer (exact exp)", 5, [&](int i) {
        long long ax,ay; bot_neon::infer_move_opt(G_CFG, obs[i], false, ax, ay); sink += ax;
    });
    bench("Neon OPT full infer (LUT SiLU)", 5, [&](int i) {
        long long ax,ay; bot_neon::infer_move_opt(G_CFG, obs[i], true, ax, ay); sink += ax;
    });
    (void)sink;
}

int main() {
    auto frames = generate_frames();
    std::printf("Generated %zu real match frames from 2 full Astra-vs-Astra games.\n", frames.size());
    run_microbench(frames);

    std::printf("\n=== Full Per-Frame Latency Breakdown (%zu frames) ===\n", frames.size());
    auto r_ast = profile_variant("Astra_orig", frames, nullptr, false, false);
    auto r_t05h = profile_variant("T05_H_raw", frames, opus_H_move, false, true);
    auto r_t05o = profile_variant("T05_opt", frames, opus_opt_move, true, true);
    auto r_t06h = profile_variant("T06_H_raw", frames, neon_H_move, false, true);
    G_NEON_LUT = false;
    auto r_t06e = profile_variant("T06_opt_exact", frames, neon_opt_move, true, true);
    G_NEON_LUT = true;
    auto r_t06l = profile_variant("T06_opt_lut", frames, neon_opt_move, true, true);

    auto cmp = [&](const char* label, const RunSummary& a, const RunSummary& b) {
        int same = 0, same_mv = 0, same_kk = 0;
        for (size_t i = 0; i < a.actions.size(); ++i) {
            bool mv = (a.actions[i][0] == b.actions[i][0] && a.actions[i][1] == b.actions[i][1]);
            bool kk = (a.actions[i][2] == b.actions[i][2] && a.actions[i][3] == b.actions[i][3]);
            same_mv += mv; same_kk += kk; same += (mv && kk);
        }
        std::printf("  Equiv %-24s : exact=%d/%zu (%.2f%%), move=%d, kick=%d\n",
                    label, same, a.actions.size(), 100.0 * same / a.actions.size(), same_mv, same_kk);
    };
    std::printf("\n=== Action Equivalence Check (Lossless Verification) ===\n");
    cmp("T05_H vs T05_opt", r_t05h, r_t05o);
    cmp("T06_H vs T06_opt_exact", r_t06h, r_t06e);
    cmp("T06_H vs T06_opt_lut", r_t06h, r_t06l);
    return 0;
}
