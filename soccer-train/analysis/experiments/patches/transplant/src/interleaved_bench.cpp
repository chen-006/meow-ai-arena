#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <vector>

#include "../donors/astra_configurable.hpp"
#include "../donors/donor_opus.hpp"
#include "../donors/donor_neon.hpp"

static const soccer::Config G_CFG;

static pitch::V opus_H_move(const pitch::State& s, pitch::V* out5, int* out_n) {
    long long r[30], ax, ay, kx, ky;
    pitch::raw_from_state(s, r);
    double ax5[5], ay5[5];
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

static pitch::V opus_opt_move(const pitch::State& s, pitch::V* out5, int* out_n) {
    long long r[30], ax, ay;
    pitch::raw_from_state(s, r);
    double ax5[5], ay5[5];
    bot_opus::infer_move_opt(r, ax, ay, out5 ? ax5 : nullptr, out5 ? ay5 : nullptr,
                             &pitch::PROF.move_feat_ns, &pitch::PROF.move_nn_ns);
    if (out5 && out_n) {
        for (int i = 0; i < 5; ++i) out5[i] = {ax5[i], ay5[i]};
        *out_n = 5;
    }
    return {double(ax), double(ay)};
}

static pitch::V neon_H_move(const pitch::State& s, pitch::V* out5, int* out_n) {
    soccer::Obs o = pitch::obs_from_state(s);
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

static bool G_LUT = false;
static pitch::V neon_opt_move(const pitch::State& s, pitch::V* out5, int* out_n) {
    soccer::Obs o = pitch::obs_from_state(s);
    long long ax, ay;
    double ax5[5], ay5[5];
    bot_neon::infer_move_opt(G_CFG, o, G_LUT, ax, ay, out5 ? ax5 : nullptr, out5 ? ay5 : nullptr,
                             &pitch::PROF.move_feat_ns, &pitch::PROF.move_nn_ns);
    if (out5 && out_n) {
        for (int i = 0; i < 5; ++i) out5[i] = {ax5[i], ay5[i]};
        *out_n = 5;
    }
    return {double(ax), double(ay)};
}

int main() {
    bot_opus::init_opt();
    bot_neon::init_opt();
    // Generate 2400 real frames (1 full Astra-vs-Astra game, both players 0 & 1)
    std::vector<std::array<int64_t, 30>> frames;
    pitch::HOOKS = {}; pitch::SCFG = {}; pitch::PROF.enabled = false;
    soccer::Game g(G_CFG, 1988146626u, 0, false);
    for (int step = 0; step < 1200; ++step) {
        soccer::Action acts[4];
        for (int p = 0; p < 4; ++p) {
            int64_t r[30], a[5];
            pitch::game_raw(g, p, r);
            if (p < 2) { std::array<int64_t, 30> fr; std::memcpy(fr.data(), r, sizeof(r)); frames.push_back(fr); }
            pitch::act(r, a);
            acts[p] = {a[0], a[1], a[2], a[3], 0, true};
        }
        g.step(acts);
    }

    // 1. Interleaved single-call microbenchmark (10 rounds x 400 states, round-robin)
    const int NS = 400;
    std::vector<pitch::State> st(NS);
    std::vector<soccer::Obs> obs(NS);
    std::vector<std::array<long long, 30>> raws(NS);
    for (int i = 0; i < NS; ++i) {
        st[i].load(frames[i * 6].data()); st[i].setup(2);
        obs[i] = pitch::obs_from_state(st[i]);
        pitch::raw_from_state(st[i], raws[i].data());
    }
    volatile double sink = 0;
    const char* mnames[12] = {
        "Astra State::setup(2)", "Astra MoveNet policy(s)", "Astra ShotNet best_kick(128)", "Astra FieldNet est(move=T)",
        "Opus H ft::features", "Opus H forward(170)", "Opus OPT features_fast", "Opus OPT fwd_move(25)",
        "Neon H extract_feat", "Neon H NET.forward(126)", "Neon OPT extract_fast", "Neon OPT fwd_LUT(40)"
    };
    double m_ns[12] = {};
    int64_t m_cnt[12] = {};
    for (int round = 0; round < 6; ++round) {
        auto run_m = [&](int idx, int reps, auto fn) {
            int64_t t0 = pitch::now_ns();
            for (int r = 0; r < reps; ++r) for (int i = 0; i < NS; ++i) fn(i);
            m_ns[idx] += double(pitch::now_ns() - t0);
            m_cnt[idx] += int64_t(reps) * NS;
        };
        run_m(0, 2, [&](int i){ pitch::State s; s.load(frames[i*6].data()); s.setup(2); sink += s.attackrun[0].x; });
        run_m(1, 4, [&](int i){ sink += pitch::policy(st[i]); });
        run_m(2, 1, [&](int i){ sink += pitch::orig_best_kick(st[i]).value; });
        run_m(3, 2, [&](int i){ soccer::Game gg = pitch::game_from(st[i]); sink += pitch::orig_estimate(gg, 0, true); });
        run_m(4, 2, [&](int i){ float f[102]; bot_opus::ft::features(raws[i].data(), f); sink += f[0]; });
        run_m(5, 3, [&](int i){ float f[102]={}, z[170]; bot_opus::forward(f, z); sink += z[0]; });
        run_m(6, 2, [&](int i){ float f[102]; bot_opus::features_fast(raws[i].data(), f); sink += f[0]; });
        run_m(7, 4, [&](int i){ float f[102]={}, z[25]; bot_opus::forward_move_opt(f, z); sink += z[0]; });
        run_m(8, 2, [&](int i){ float f[144]; bot_neon::agent::extract_features(G_CFG, obs[i], f); sink += f[0]; });
        run_m(9, 1, [&](int i){ float f[144]={}, z[126]; bot_neon::agent::NET.forward(f, z); sink += z[0]; });
        run_m(10, 2, [&](int i){ float f[144]; bot_neon::extract_features_fast(G_CFG, obs[i], f); sink += f[0]; });
        run_m(11, 3, [&](int i){ float f[144]={}, z[40]; bot_neon::forward_move_opt(f, z, true); sink += z[0]; });
    }
    std::printf("=== INTERLEAVED Single-Call Microbenchmark (Official -O2) ===\n");
    for (int i = 0; i < 12; ++i)
        std::printf("  %-30s : %8.2f us/call\n", mnames[i], m_ns[i] / (m_cnt[i] * 1000.0));

    // 2. Interleaved per-frame breakdown across all 2400 frames (all 6 variants per frame!)
    const int NV = 6;
    const char* vnames[NV] = {"Astra_orig", "T05_H_raw", "T05_opt", "T06_H_raw", "T06_opt_exact", "T06_opt_lut"};
    struct Agg {
        std::vector<double> tot;
        double sum_tot=0, sum_mf=0, sum_mn=0, sum_sh=0, sum_fi=0, sum_ot=0;
        double sum_mc=0, sum_kc=0, sum_ec=0;
        int max_mc=0, max_kc=0, max_ec=0, over10=0;
        double pk=0, pk_mf=0, pk_mn=0, pk_sh=0, pk_fi=0, pk_ot=0;
        int pk_mc=0, pk_kc=0, pk_ec=0;
    } ag[NV];

    pitch::PROF.enabled = true;
    for (size_t fi = 0; fi < frames.size(); ++fi) {
        for (int v = 0; v < NV; ++v) {
            pitch::HOOKS = {}; pitch::SCFG = {};
            if (v == 1) { pitch::HOOKS.move_fn = opus_H_move; }
            else if (v == 2) { pitch::HOOKS.move_fn = opus_opt_move; pitch::SCFG.skip_dead_tactics = true; }
            else if (v == 3) { pitch::HOOKS.move_fn = neon_H_move; }
            else if (v == 4) { G_LUT = false; pitch::HOOKS.move_fn = neon_opt_move; pitch::SCFG.skip_dead_tactics = true; }
            else if (v == 5) { G_LUT = true; pitch::HOOKS.move_fn = neon_opt_move; pitch::SCFG.skip_dead_tactics = true; }
            pitch::PROF.reset();
            int64_t a[5];
            pitch::act(frames[fi].data(), a);
            double t = pitch::PROF.total_ns * 1e-6;
            double mf = pitch::PROF.move_feat_ns * 1e-6;
            double mn = pitch::PROF.move_nn_ns * 1e-6;
            double sh = pitch::PROF.shot_ns * 1e-6;
            double f_ = pitch::PROF.field_ns * 1e-6;
            double ot = std::max(0.0, t - (mf + mn + sh + f_));
            auto& u = ag[v];
            u.tot.push_back(t);
            u.sum_tot += t; u.sum_mf += mf; u.sum_mn += mn; u.sum_sh += sh; u.sum_fi += f_; u.sum_ot += ot;
            u.sum_mc += pitch::PROF.move_calls; u.sum_kc += pitch::PROF.kick_calls; u.sum_ec += pitch::PROF.est_calls;
            u.max_mc = std::max(u.max_mc, pitch::PROF.move_calls);
            u.max_kc = std::max(u.max_kc, pitch::PROF.kick_calls);
            u.max_ec = std::max(u.max_ec, pitch::PROF.est_calls);
            if (t > 10.0) u.over10++;
            if (t > u.pk) {
                u.pk = t; u.pk_mf = mf; u.pk_mn = mn; u.pk_sh = sh; u.pk_fi = f_; u.pk_ot = ot;
                u.pk_mc = pitch::PROF.move_calls; u.pk_kc = pitch::PROF.kick_calls; u.pk_ec = pitch::PROF.est_calls;
            }
        }
    }
    std::printf("\n=== INTERLEAVED Per-Frame Breakdown (2400 real frames, Official -O2) ===\n");
    for (int v = 0; v < NV; ++v) {
        auto& u = ag[v];
        std::sort(u.tot.begin(), u.tot.end());
        double N = double(u.tot.size());
        auto qp = [&](double q){ return u.tot[std::min(u.tot.size()-1, size_t(q*(u.tot.size()-1)))]; };
        std::printf("%-15s | mean=%6.3f p50=%6.3f p95=%6.3f p99=%6.3f max=%7.3f (>10:%3d) | "
                    "avg[MF=%5.3f MN=%5.3f Sh=%5.3f Fi=%5.3f Ot=%5.3f] | calls[M=%.1f/%d K=%.2f/%d E=%.1f/%d]\n",
                    vnames[v], u.sum_tot/N, qp(0.50), qp(0.95), qp(0.99), u.pk, u.over10,
                    u.sum_mf/N, u.sum_mn/N, u.sum_sh/N, u.sum_fi/N, u.sum_ot/N,
                    u.sum_mc/N, u.max_mc, u.sum_kc/N, u.max_kc, u.sum_ec/N, u.max_ec);
        std::printf("   peak frame   | %7.3f ms -> MF=%5.3f MN=%6.3f Sh=%5.3f Fi=%5.3f Ot=%5.3f (M=%d K=%d E=%d)\n",
                    u.pk, u.pk_mf, u.pk_mn, u.pk_sh, u.pk_fi, u.pk_ot, u.pk_mc, u.pk_kc, u.pk_ec);
    }
    (void)sink;
    return 0;
}
