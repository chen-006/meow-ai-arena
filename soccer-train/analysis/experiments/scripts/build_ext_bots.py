"""外卷盲测风格对手（A~G + X1~X4）及 Astra6Solo 单文件源码生成与编译脚本。

用法（在 soccer-train/analysis/experiments/ 下运行）：
    python scripts/build_ext_bots.py --out _ext_out [--only sty_A_sniper ext_X1_twin_bus] [--gen-only]

说明：
  - 依赖同目录上级 ../patches/external/ 中的公共头文件（fast_game.hpp、features.hpp、internal_styles.hpp）
    与 ext_astra6_solo.cpp，使用仓库 ../../../workspace/build.py 编译为独立可执行文件。
  - 主考 3 强中其余两支（D2RelayCues、CrossRoster）为赛后评测池外部程序，未随仓打包源码。
"""
import argparse
import importlib.util
import json
import re
import shutil
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
EXP = HERE.parent
REPO_EP13 = EXP.parents[1]
SRC_BOTLAB = EXP / 'patches' / 'external'
KIT = REPO_EP13 / 'workspace'


def _load_kit_build(cache_dir: Path):
    spec = importlib.util.spec_from_file_location('kit_build', KIT / 'build.py')
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    mod.BUILD = cache_dir
    return mod


def strip_local_includes(text: str) -> str:
    lines = []
    for line in text.splitlines():
        s = line.strip()
        if s == '#pragma once':
            continue
        if re.match(r'^#\s*include\s*"(soccer|fast_game|features|internal_styles)\.hpp"\s*$', s):
            continue
        lines.append(line)
    return '\n'.join(lines) + '\n'


def load_inlined_botlab_core() -> str:
    fg = strip_local_includes((SRC_BOTLAB / 'fast_game.hpp').read_text(encoding='utf-8'))
    ft = strip_local_includes((SRC_BOTLAB / 'features.hpp').read_text(encoding='utf-8'))
    st = strip_local_includes((SRC_BOTLAB / 'internal_styles.hpp').read_text(encoding='utf-8'))
    header = (
        '// Single-file packaged Bot-Lab StyleBot wrapper (External Exam)\n'
        '#include <algorithm>\n'
        '#include <cmath>\n'
        '#include <cstdint>\n'
        '#include <iostream>\n'
        '#include <string>\n'
        '#include "soccer.hpp"\n\n'
    )
    return header + fg + '\n' + ft + '\n' + st + '\n'


PROTOCOL_MAIN_STYLE = r'''
int main() {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    std::string magic;
    long long ver;
    long long W, H, GOAL, CHAMFER, RP, RB;
    long long ACC_MAX, PF_N, PF_D, BF_N, BF_D;
    long long KICK_MAX, KICK_REACH, KICK_COOLDOWN;
    long long ew_n, ew_d, eb_n, eb_d, ep_n, ep_d;
    long long STEPS, STALL, MSG_MAX;
    long long IDX, STEP_MS, FIRST_MS;
    if (!(std::cin >> magic >> ver)) return 0;
    std::cin >> W >> H >> GOAL >> CHAMFER >> RP >> RB;
    std::cin >> ACC_MAX >> PF_N >> PF_D >> BF_N >> BF_D;
    std::cin >> KICK_MAX >> KICK_REACH >> KICK_COOLDOWN;
    std::cin >> ew_n >> ew_d >> eb_n >> eb_d >> ep_n >> ep_d;
    std::cin >> STEPS >> STALL >> MSG_MAX;
    std::cin >> IDX >> STEP_MS >> FIRST_MS;

    fastsoccer::StyleParams params = make_exam_params();
    fastsoccer::StyleBot bot(params, 20261201ULL);

    soccer::Obs o;
    o.idx = static_cast<int>(IDX);
    long long last_kick_t = 0;
    long long prev_my = -1, prev_opp = -1;
    bool seeded = false;

    while (std::cin >> o.t >> o.left >> o.my_score >> o.opp_score >> o.mate_msg
                    >> o.bx >> o.by >> o.bvx >> o.bvy) {
        for (int i = 0; i < 4; ++i) {
            std::cin >> o.pl[i].x >> o.pl[i].y >> o.pl[i].vx >> o.pl[i].vy >> o.pl[i].cd;
        }
        if (o.t == 0 || o.my_score != prev_my || o.opp_score != prev_opp) {
            last_kick_t = o.t;
            prev_my = o.my_score;
            prev_opp = o.opp_score;
        } else {
            for (int i = 0; i < 4; ++i) {
                if (o.pl[i].cd == KICK_COOLDOWN) {
                    last_kick_t = o.t - 1;
                    break;
                }
            }
        }
        fastsoccer::FastState fs;
        fs.from_obs(o, last_kick_t, 0);
        if (!seeded) {
            // Canonical deterministic seed shared identically by both seats 0 and 1
            fastsoccer::u64 h = 0x9E3779B97F4A7C15ULL;
            auto mix = [&](long long v) {
                h ^= static_cast<fastsoccer::u64>(v) + 0x9E3779B97F4A7C15ULL + (h << 6) + (h >> 2);
            };
            mix(fs.bx); mix(fs.by);
            for (int i = 0; i < 4; ++i) { mix(fs.px[i]); mix(fs.py[i]); }
            bot.reset(h ? h : 1ULL);
            seeded = true;
        }
        fastsoccer::FastAct out[2];
        bot.act_team(fs, 0, out);
        const fastsoccer::FastAct& my = out[o.idx];
        std::cout << my.ax << ' ' << my.ay << ' ' << my.kx << ' ' << my.ky << ' ' << my.msg << '\n' << std::flush;
    }
    return 0;
}
'''


EXTREME_X1_TWIN_BUS = r'''
// Extreme Style X1: Twin-Keeper Ultra-Deep Bus (0-2-0 goal-line fortress + 48-dir last-tick save)
namespace exam_extreme {
using namespace fastsoccer;

struct TwinBusBot {
    KinematicsTables kin;
    i64 emerg_acc[49][2];

    TwinBusBot() {
        emerg_acc[0][0] = 0; emerg_acc[0][1] = 0;
        for (int k = 0; k < 48; ++k) {
            double ang = (2.0 * 3.14159265358979323846 * k) / 48.0;
            i64 ax = static_cast<i64>(std::llround(40.0 * std::cos(ang)));
            i64 ay = static_cast<i64>(std::llround(40.0 * std::sin(ang)));
            clamp_len_fast(ax, ay, ACC_MAX);
            emerg_acc[1 + k][0] = ax;
            emerg_acc[1 + k][1] = ay;
        }
    }

    static double dist_d(double x0, double y0, double x1, double y1) {
        return std::hypot(x1 - x0, y1 - y0);
    }

    void move_to(const FastState& s, int p, double tx, double ty, bool brake, i64& ax, i64& ay) const {
        tx = std::clamp(tx, double(RP + 20), double(W - RP - 20));
        ty = std::clamp(ty, double(RP + 20), double(H - RP - 20));
        double dx = tx - double(s.px[p]), dy = ty - double(s.py[p]);
        double d = std::hypot(dx, dy);
        double vx = 0.0, vy = 0.0;
        if (d > 1.0) {
            double vm = 400.0;
            if (brake) vm = std::min(400.0, kin.stop_v[std::min(4000, std::max(0, int(d)))]);
            vx = dx / d * vm; vy = dy / d * vm;
        }
        ax = static_cast<i64>(std::llround(vx - double(s.pvx[p])));
        ay = static_cast<i64>(std::llround(vy - double(s.pvy[p])));
        clamp_len_fast(ax, ay, ACC_MAX);
    }

    bool search_save(const FastState& s, int blocker, int mate, i64& bax, i64& bay) const {
        bool found = false;
        double best = -1e18;
        bax = 0; bay = 0;
        for (int d = 0; d < 49; ++d) {
            FastState st = s;
            bool conceded = false, scored = false;
            for (int step = 0; step < 3; ++step) {
                FastAct acts[4];
                acts[blocker].ax = emerg_acc[d][0];
                acts[blocker].ay = emerg_acc[d][1];
                acts[mate].ax = -20;
                int sc = st.step<false, false>(acts);
                if (sc == 1) { conceded = true; break; }
                if (sc == 0) { scored = true; break; }
            }
            if (conceded) continue;
            BallPt post[16]; int plen = 0;
            int pg = predict_ball_fast(st.bx, st.by, st.bvx, st.bvy, 14, post, plen);
            if (pg == -1) continue;
            double v = double(st.bvx) * 2.0 + double(st.bx) * 0.4 + std::fabs(double(st.by - 4000)) * 0.5 + (scored ? 5000.0 : 0.0);
            if (!found || v > best) { found = true; best = v; bax = emerg_acc[d][0]; bay = emerg_acc[d][1]; }
        }
        return found;
    }

    void choose_clear_kick(const FastState& s, i64& okx, i64& oky) const {
        double best = -1e18;
        okx = 800; oky = 0;
        // Scan 37 forward rays (-81 deg to +81 deg) at power 800
        for (int i = -18; i <= 18; ++i) {
            double ang = i * (3.14159265358979323846 / 40.0);
            i64 kx = static_cast<i64>(std::llround(800.0 * std::cos(ang)));
            i64 ky = static_cast<i64>(std::llround(800.0 * std::sin(ang)));
            clamp_len_fast(kx, ky, KICK_MAX);
            BallPt tr[26]; int len = 0;
            int g = predict_ball_fast(s.bx, s.by, kx, ky, 24, tr, len);
            if (g == -1) continue;
            double min_o = 9999.0;
            for (int k = 1; k <= std::min(len, 14); ++k) {
                for (int o = 2; o <= 3; ++o) {
                    double ox = double(s.px[o]) + kin.g_drift[k] * double(s.pvx[o]);
                    double oy = double(s.py[o]) + kin.g_drift[k] * double(s.pvy[o]);
                    double m = dist_d(ox, oy, double(tr[k - 1].x), double(tr[k - 1].y)) - (kin.r_exact[k] + 490.0);
                    if (m < min_o) min_o = m;
                }
            }
            double val = (g == 1 ? 8000.0 : 0.0) + min_o * 1.6 + (len > 0 ? double(tr[std::min(len - 1, 10)].x) * 0.6 : 0.0);
            if (val > best) { best = val; okx = kx; oky = ky; }
        }
    }

    void act_team0(const FastState& s, FastAct out[2]) const {
        out[0] = FastAct{}; out[1] = FastAct{};
        BallPt traj[28]; int tlen = 0;
        int bg = predict_ball_fast(s.bx, s.by, s.bvx, s.bvy, 24, traj, tlen);

        // Assign top keeper / bottom keeper based on y to minimize crossing
        int top_k = (s.py[0] <= s.py[1]) ? 0 : 1;
        int bot_k = 1 - top_k;

        // Predict ball y when approaching our goal (or current by)
        double focus_y = double(s.by);
        for (int k = 0; k < tlen; ++k) {
            if (traj[k].x < 1200) { focus_y = double(traj[k].y); break; }
        }
        double cy = std::clamp(4000.0 + 0.65 * (focus_y - 4000.0), 3420.0, 4580.0);
        // Two keepers welded tightly onto goal line (x=330..380) sealing top/bottom halves with zero stepping out
        double ty_top = std::clamp(cy - 340.0, 3120.0, 4150.0);
        double ty_bot = std::clamp(cy + 340.0, 3850.0, 4880.0);
        double tx_top = (focus_y < 4000.0) ? 340.0 : 380.0;
        double tx_bot = (focus_y >= 4000.0) ? 340.0 : 380.0;

        move_to(s, top_k, tx_top, ty_top, true, out[top_k].ax, out[top_k].ay);
        move_to(s, bot_k, tx_bot, ty_bot, true, out[bot_k].ax, out[bot_k].ay);

        // Emergency 48-dir body save for both keepers when ball is heading into goal!
        if (bg == -1 && tlen <= 14) {
            i64 eax, eay;
            if (search_save(s, top_k, bot_k, eax, eay)) { out[top_k].ax = eax; out[top_k].ay = eay; }
            if (search_save(s, bot_k, top_k, eax, eay)) { out[bot_k].ax = eax; out[bot_k].ay = eay; }
        }

        // Kick if in reach (clear full power, avoid own goal)
        for (int p = 0; p < 2; ++p) {
            i64 dx = s.bx - s.px[p], dy = s.by - s.py[p];
            if (s.cd[p] == 0 && dx * dx + dy * dy <= KICK_REACH2) {
                choose_clear_kick(s, out[p].kx, out[p].ky);
            }
        }
    }
};
}
'''


EXTREME_X2_FULL_PRESS = r'''
// Extreme Style X2: Full-Pitch Double Press (0 keepers, both players swarm ball & fire full power)
namespace exam_extreme {
using namespace fastsoccer;

struct FullPressBot {
    StyleBot helper;
    KinematicsTables kin;
    StyleParams P;

    FullPressBot() : helper(make_p(), 20261202ULL), P(make_p()) {}
    static StyleParams make_p() {
        StyleParams p = StyleParams::make_preset(STYLE_CLASH_COMPENSATOR);
        p.min_win_width = 115.0f;
        p.max_shot_range = 12000.0f;
        p.shot_power = 800;
        p.bank_bonus = 70.0f;
        p.keeper_depth = 3700.0f;
        p.press_mode = 2;
        p.enable_clash_comp = true;
        p.enable_double_kick = true;
        return p;
    }

    static double dist_d(double x0, double y0, double x1, double y1) {
        return std::hypot(x1 - x0, y1 - y0);
    }

    void intercept(const FastState& s, int p, const BallPt* traj, int tlen, double off_x, double off_y, i64& ax, i64& ay) const {
        double tx = double(s.bx) + off_x, ty = double(s.by) + off_y;
        for (int k = 1; k <= tlen && k <= 24; ++k) {
            double gx = double(s.px[p]) + kin.g_drift[k] * double(s.pvx[p]);
            double gy = double(s.py[p]) + kin.g_drift[k] * double(s.pvy[p]);
            double bxk = double(traj[k - 1].x) + off_x;
            double byk = double(traj[k - 1].y) + off_y;
            if (dist_d(gx, gy, bxk, byk) <= kin.r_exact[k] + 490.0 && k >= s.cd[p]) {
                double ex = bxk - gx, ey = byk - gy;
                double el = std::hypot(ex, ey);
                if (el > 1.0) {
                    ax = static_cast<i64>(std::llround(ex / el * 40.0));
                    ay = static_cast<i64>(std::llround(ey / el * 40.0));
                    clamp_len_fast(ax, ay, ACC_MAX);
                    return;
                }
                tx = bxk; ty = byk; break;
            }
        }
        double dx = std::clamp(tx, 320.0, double(W - 320)) - double(s.px[p]);
        double dy = std::clamp(ty, 320.0, double(H - 320)) - double(s.py[p]);
        double d = std::hypot(dx, dy);
        double vx = d > 1.0 ? dx / d * 400.0 : 0.0;
        double vy = d > 1.0 ? dy / d * 400.0 : 0.0;
        ax = static_cast<i64>(std::llround(vx - double(s.pvx[p])));
        ay = static_cast<i64>(std::llround(vy - double(s.pvy[p])));
        clamp_len_fast(ax, ay, ACC_MAX);
    }

    void act_team0(const FastState& s, FastAct out[2]) {
        // Use StyleBot clash/sniper kicking first
        helper.act_team(s, 0, out);

        // Override BOTH players' movement to relentless full-pitch double swarm!
        BallPt traj[28]; int tlen = 0;
        predict_ball_fast(s.bx, s.by, s.bvx, s.bvy, 26, traj, tlen);

        double d0 = dist_d(double(s.px[0]), double(s.py[0]), double(s.bx), double(s.by));
        double d1 = dist_d(double(s.px[1]), double(s.py[1]), double(s.bx), double(s.by));
        int first = (d0 <= d1) ? 0 : 1;
        int second = 1 - first;

        // First presser charges ball head-on; second presser cuts 320 units behind/flank to sandwich & catch rebounds
        intercept(s, first, traj, tlen, 0.0, 0.0, out[first].ax, out[first].ay);
        double flank_y = (s.by > 4000) ? -340.0 : 340.0;
        intercept(s, second, traj, tlen, -280.0, flank_y, out[second].ax, out[second].ay);

        // Force full-power aggressive kicks if StyleBot chose a soft kick
        for (int p = 0; p < 2; ++p) {
            i64 dx = s.bx - s.px[p], dy = s.by - s.py[p];
            if (s.cd[p] == 0 && dx * dx + dy * dy <= KICK_REACH2) {
                if (out[p].kx * out[p].kx + out[p].ky * out[p].ky < 600LL * 600LL) {
                    i64 aim_y = (s.py[2] + s.py[3] > 8000) ? 3350 : 4650;
                    scale_vec_exact(W - s.bx, aim_y - s.by, 800, out[p].kx, out[p].ky);
                }
            }
        }
    }
};
}
'''


EXTREME_X3_BANK_ONLY = r'''
// Extreme Style X3: Bank-Shot-Only Sniper (Zero direct shots! Exclusively top/bottom wall bounces & bank carries)
namespace exam_extreme {
using namespace fastsoccer;

struct BankOnlyBot {
    StyleBot base_bot;
    KinematicsTables kin;

    BankOnlyBot() : base_bot(make_p(), 20261203ULL) {}
    static StyleParams make_p() {
        StyleParams p = StyleParams::make_preset(STYLE_LAST_TICK_BLOCKER);
        p.keeper_depth = 1350.0f;
        p.enable_last_tick_block = true;
        p.enable_pred_intercept = true;
        return p;
    }

    static double dist_d(double x0, double y0, double x1, double y1) {
        return std::hypot(x1 - x0, y1 - y0);
    }

    void choose_bank_kick(const FastState& s, int kicker, i64& okx, i64& oky) const {
        double best = -1e18;
        okx = 0; oky = 0;
        bool found_goal = false;

        auto eval_cand = [&](i64 kx, i64 ky, double extra) {
            BallPt tr[30]; int len = 0;
            int g = predict_ball_fast(s.bx, s.by, kx, ky, 28, tr, len);
            if (g == -1) return; // never own-goal
            bool hit_tb = false;
            for (int k = 0; k < len; ++k) {
                if (tr[k].wall_hit & (4u | 8u | 16u | 32u | 64u | 128u)) { hit_tb = true; break; }
            }
            // STRICTLY forbid direct non-bouncing goal shots!
            if (g == 1 && !hit_tb) return;

            double min_o = 9999.0;
            int check_n = std::min(len, (g == 1 ? len : 10));
            for (int k = 1; k <= check_n; ++k) {
                for (int o = 2; o <= 3; ++o) {
                    double ox = double(s.px[o]) + kin.g_drift[k] * double(s.pvx[o]);
                    double oy = double(s.py[o]) + kin.g_drift[k] * double(s.pvy[o]);
                    double m = dist_d(ox, oy, double(tr[k - 1].x), double(tr[k - 1].y)) - (kin.r_exact[k] + 480.0);
                    if (m < min_o) min_o = m;
                }
            }
            if (g == 1 && hit_tb) {
                double val = 10000.0 + min_o * 2.0 - 20.0 * len + extra;
                if (!found_goal || val > best) { found_goal = true; best = val; okx = kx; oky = ky; }
                return;
            }
            if (found_goal || len <= 0) return;
            const BallPt& last = tr[std::min(len - 1, 9)];
            double wall_bonus = hit_tb ? 1200.0 : 0.0;
            double prog = (double(last.x) - double(s.bx)) * 0.5;
            double val = wall_bonus + prog + 1.2 * std::min(min_o, 1400.0) + extra;
            if (val > best) { best = val; okx = kx; oky = ky; }
        };

        // 1. Dense analytic 1-bounce bank shots (11 target points x top/bottom wall x {800, 720})
        for (int side = 0; side < 2; ++side) {
            bool top = (side == 0);
            for (int i = 0; i < 11; ++i) {
                i64 gy = 3150 + i * 170;
                for (i64 pwr : {800LL, 720LL}) {
                    i64 kx, ky;
                    analytic_bank_kick(s.bx, s.by, gy, top, pwr, kx, ky);
                    eval_cand(kx, ky, 200.0);
                }
            }
        }
        // 2. Sweep 48 high-angle bank rays (top & bottom walls + chamfers)
        for (int k = 0; k < 48; ++k) {
            double ang = -1.45 + (2.90 * k) / 47.0;
            if (std::fabs(ang) < 0.25) continue; // skip flat direct rays!
            i64 kx = static_cast<i64>(std::llround(800.0 * std::cos(ang)));
            i64 ky = static_cast<i64>(std::llround(800.0 * std::sin(ang)));
            clamp_len_fast(kx, ky, KICK_MAX);
            eval_cand(kx, ky, 0.0);
        }
        if (okx == 0 && oky == 0) {
            // Fallback angled wall bank
            i64 ky_dir = (s.by < 4000) ? -650 : 650;
            okx = 460; oky = ky_dir;
            clamp_len_fast(okx, oky, KICK_MAX);
        }
    }

    void act_team0(const FastState& s, FastAct out[2]) {
        base_bot.act_team(s, 0, out);
        // Replace ALL kicks with strict bank-only kicks!
        for (int p = 0; p < 2; ++p) {
            i64 dx = s.bx - s.px[p], dy = s.by - s.py[p];
            if (s.cd[p] == 0 && dx * dx + dy * dy <= KICK_REACH2) {
                choose_bank_kick(s, p, out[p].kx, out[p].ky);
            }
        }
    }
};
}
'''


EXTREME_X4_TIKI_KEEPAWAY = r'''
// Extreme Style X4: Ultra Tiki-Taka Keep-Away (Pass/hold from tick 0, refuses long shots, only tap-ins)
namespace exam_extreme {
using namespace fastsoccer;

struct TikiKeepAwayBot {
    StyleBot bot;

    TikiKeepAwayBot() : bot(make_p(), 20261204ULL) {}
    static StyleParams make_p() {
        StyleParams p = StyleParams::make_preset(STYLE_KEEPAWAY);
        p.keepaway_d_trig = -99;   // ALWAYS active even when tied or trailing!
        p.keepaway_t_trig = 1200;  // Active from tick 0!
        p.keepaway_hold_r = 1050.0f;
        p.min_win_width   = 600.0f; // Only shoots wide-open tap-ins
        p.max_shot_range  = 2800.0f;
        p.pass_bias       = 0.90f;
        p.dribble_power   = 260.0f;
        p.keeper_depth    = 2100.0f;
        p.press_mode      = 0;
        p.enable_last_tick_block = true;
        p.block_sim_horizon = 3;
        return p;
    }

    void act_team0(const FastState& s, FastAct out[2]) {
        bot.act_team(s, 0, out);
    }
};
}
'''


PROTOCOL_MAIN_EXTREME_TMPL = r'''
int main() {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    std::string magic;
    long long ver;
    long long W, H, GOAL, CHAMFER, RP, RB;
    long long ACC_MAX, PF_N, PF_D, BF_N, BF_D;
    long long KICK_MAX, KICK_REACH, KICK_COOLDOWN;
    long long ew_n, ew_d, eb_n, eb_d, ep_n, ep_d;
    long long STEPS, STALL, MSG_MAX;
    long long IDX, STEP_MS, FIRST_MS;
    if (!(std::cin >> magic >> ver)) return 0;
    std::cin >> W >> H >> GOAL >> CHAMFER >> RP >> RB;
    std::cin >> ACC_MAX >> PF_N >> PF_D >> BF_N >> BF_D;
    std::cin >> KICK_MAX >> KICK_REACH >> KICK_COOLDOWN;
    std::cin >> ew_n >> ew_d >> eb_n >> eb_d >> ep_n >> ep_d;
    std::cin >> STEPS >> STALL >> MSG_MAX;
    std::cin >> IDX >> STEP_MS >> FIRST_MS;

    exam_extreme::__BOT_CLASS__ bot;
    soccer::Obs o;
    o.idx = static_cast<int>(IDX);
    long long last_kick_t = 0;
    long long prev_my = -1, prev_opp = -1;

    while (std::cin >> o.t >> o.left >> o.my_score >> o.opp_score >> o.mate_msg
                    >> o.bx >> o.by >> o.bvx >> o.bvy) {
        for (int i = 0; i < 4; ++i) {
            std::cin >> o.pl[i].x >> o.pl[i].y >> o.pl[i].vx >> o.pl[i].vy >> o.pl[i].cd;
        }
        if (o.t == 0 || o.my_score != prev_my || o.opp_score != prev_opp) {
            last_kick_t = o.t;
            prev_my = o.my_score;
            prev_opp = o.opp_score;
        } else {
            for (int i = 0; i < 4; ++i) {
                if (o.pl[i].cd == KICK_COOLDOWN) {
                    last_kick_t = o.t - 1;
                    break;
                }
            }
        }
        fastsoccer::FastState fs;
        fs.from_obs(o, last_kick_t, 0);
        fastsoccer::FastAct out[2];
        bot.act_team0(fs, out);
        const fastsoccer::FastAct& my = out[o.idx];
        std::cout << my.ax << ' ' << my.ay << ' ' << my.kx << ' ' << my.ky << ' ' << my.msg << '\n' << std::flush;
    }
    return 0;
}
'''


def main():
    if hasattr(sys.stdout, 'reconfigure'):
        try:
            sys.stdout.reconfigure(encoding='utf-8')
        except Exception:
            pass
    ap = argparse.ArgumentParser(description='生成并编译外卷盲测 11 个风格对手与 Astra6Solo')
    ap.add_argument('--out', type=Path, default=Path('_ext_out'), help='输出目录')
    ap.add_argument('--only', nargs='+', help='仅生成/编译指定对手 ID')
    ap.add_argument('--gen-only', action='store_true', help='仅生成 .cpp 源码，不编译')
    args = ap.parse_args()

    src_out = args.out / 'src_ext'
    bin_out = args.out / 'bin_ext'
    src_out.mkdir(parents=True, exist_ok=True)
    bin_out.mkdir(parents=True, exist_ok=True)
    core = load_inlined_botlab_core()

    style_specs = [
        ('sty_A_sniper', 'STYLE_SNIPER', '风格对手 A：窗口狙击手 (Window Sniper)'),
        ('sty_B_keepaway', 'STYLE_KEEPAWAY', '风格对手 B：领先控球拖时间 (Lead Keep-Away)'),
        ('sty_C_keeper', 'STYLE_KEEPER_SWEEPER', '风格对手 C：深位门将+清道夫 (Keeper/Sweeper)'),
        ('sty_D_intercept', 'STYLE_PREDICTIVE_INTERCEPTOR', '风格对手 D：预判截断 (Predictive Interceptor)'),
        ('sty_E_clash', 'STYLE_CLASH_COMPENSATOR', '风格对手 E：对脚补偿+2v1双踢 (Clash Compensator)'),
        ('sty_F_switcher', 'STYLE_MIXED_SWITCHER', '风格对手 F：加噪+中场切风格 (Mixed Switcher)'),
        ('sty_G_blocker', 'STYLE_LAST_TICK_BLOCKER', '风格对手 G：末帧48向躯干扑救 (Last-Tick Blocker)'),
    ]
    extreme_specs = [
        ('ext_X1_twin_bus', 'TwinBusBot', EXTREME_X1_TWIN_BUS, '极端风格 X1：双门将极深铁桶 (Twin Bus)'),
        ('ext_X2_full_press', 'FullPressBot', EXTREME_X2_FULL_PRESS, '极端风格 X2：双人全场逼抢 (Full Press)'),
        ('ext_X3_bank_only', 'BankOnlyBot', EXTREME_X3_BANK_ONLY, '极端风格 X3：纯撞墙反弹狙击 (Bank Only)'),
        ('ext_X4_tiki_keepaway', 'TikiKeepAwayBot', EXTREME_X4_TIKI_KEEPAWAY, '极端风格 X4：全程只传不射控球 (Tiki Keep-Away)'),
    ]

    wanted = set(args.only) if args.only else None
    all_targets = []
    for bot_id, enum_name, label in style_specs:
        if wanted and bot_id not in wanted:
            continue
        src_code = (
            core
            + '\nstatic fastsoccer::StyleParams make_exam_params() {\n'
            + f'    return fastsoccer::StyleParams::make_preset(fastsoccer::{enum_name});\n'
            + '}\n'
            + PROTOCOL_MAIN_STYLE
        )
        (src_out / f'{bot_id}.cpp').write_text(src_code, encoding='utf-8')
        all_targets.append((bot_id, 'botlab_style', label))

    for bot_id, cls_name, body, label in extreme_specs:
        if wanted and bot_id not in wanted:
            continue
        src_code = core + '\n' + body + '\n' + PROTOCOL_MAIN_EXTREME_TMPL.replace('__BOT_CLASS__', cls_name)
        (src_out / f'{bot_id}.cpp').write_text(src_code, encoding='utf-8')
        all_targets.append((bot_id, 'extreme_style', label))

    if not wanted or 'ext_astra6_solo' in wanted:
        shutil.copy2(SRC_BOTLAB / 'ext_astra6_solo.cpp', src_out / 'ext_astra6_solo.cpp')
        all_targets.append(('ext_astra6_solo', 'eval_roster', '主考官 3：GPT-6 Astra 个人版'))

    kit_build = None if args.gen_only else _load_kit_build(args.out / '_build_cache')
    manifest = {}
    for bot_id, group, label in all_targets:
        src = src_out / f'{bot_id}.cpp'
        chars = len(src.read_text(encoding='utf-8'))
        if args.gen_only:
            print(f'[GEN] {bot_id:22s} ({group:13s}) | {chars:6d} chars -> {src}', flush=True)
            manifest[bot_id] = dict(id=bot_id, group=group, label=label, src=str(src), chars=chars)
        else:
            exe = bin_out / f'{bot_id}.exe'
            t0 = time.time()
            kit_build.compile_cpp(src, exe)
            dt = time.time() - t0
            print(f'[OK]  {bot_id:22s} ({group:13s}) | {chars:6d} chars | compiled in {dt:.2f}s -> {exe.name}', flush=True)
            manifest[bot_id] = dict(id=bot_id, group=group, label=label, src=str(src), exe=str(exe), chars=chars)

    (args.out / 'ext_manifest.json').write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print(f'完成：{len(manifest)} 个外卷对手处理完毕（输出目录：{args.out}）。')


if __name__ == '__main__':
    main()
