// player.cpp —— 武林大会选手程序
// 思路：每步先用"6 步前的完整局面"（敌人用当前观察里延迟的部分、自己/队友用自己记的历史）
// 重建精确快照，再对敌人在这 6 步里可能做的事用策略采样出若干粒子（粒子权重用延迟观测回溯加权），
// 得到"敌人现在大概在哪"的估计；然后对自己几十个候选动作，从粒子出发用同一份引擎 Game 推演
// 若干步（自己按启发式策略接招、敌人按启发式策略行动），按血量/能量/防御值/硬直/击倒加权评分，选最优。
#include "fight.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <immintrin.h>
#include <numeric>

using namespace fight;

namespace {

using clk = std::chrono::steady_clock;

struct CAct { int mx = 0, my = 0, act = 0, face = 0; };

inline bool super_air_ok(int sk) { return sk == K_BLINK || sk == K_CHAIN; }
inline bool skill_air_ok(int sk) { return sk == K_BLINK || sk == K_WAVE || sk == K_CHAIN || sk == K_MINE; }

inline CAct to_cact(const Action& a) { return CAct{(int)a.mx, (int)a.my, (int)a.act, (int)a.face}; }
inline Action to_action(const CAct& c) { Action a; a.mx = c.mx; a.my = c.my; a.act = c.act; a.face = c.face; return a; }

struct Particle {
    float w = 1.f;
    Game g;                                   // 估计的"当前"完整局面
    std::vector<std::array<CAct, MAXP>> ea;   // 窗口内每步对敌人的动作猜测（下标 = 窗口步）
    Particle() {}
    explicit Particle(const Game& gg) : g(gg) {}
};

std::string trunc_cp(const std::string& s, int n) {
    std::string r;
    int cnt = 0;
    for (size_t i = 0; i < s.size() && cnt < n;) {
        unsigned c = (unsigned char)s[i];
        int len = c < 128 ? 1 : (c >= 194 && c <= 223) ? 2 : (c >= 224 && c <= 239) ? 3 : (c >= 240 && c <= 244) ? 4 : 1;
        if (i + (size_t)len > s.size()) break;
        r.append(s, i, (size_t)len);
        i += (size_t)len;
        ++cnt;
    }
    return r;
}

struct Bot {
    std::vector<Obs> obsh;      // obsh[t] = 第 t 步收到的观察
    std::vector<CAct> myact;    // myact[t] = 我第 t 步实际出了什么
    std::vector<Particle> parts;
    int P = 12, PS = 5, H = 24; // 粒子数 / 搜索用粒子数 / 推演步数
    u64 rs = 0x243F6A8885A308D3ULL;
    double ema_ms = 4.0;
    int sim_budget = 3000, sim_used = 0; // 每步推演步数硬上限（防 CPU 超限）
    int n = 2, me = 0;
    bool dbg = false;
    double gbias[MAXP] = {}; // 每个敌人观察到的防御频率带来的模型偏置
    double cyc_per_ms = 3000.0;   // TSC 每毫秒周期数（init 里标定），与裁判的 CPU 计量同口径
    bool calibrated = false;
    u64 tsc() const { return __rdtsc(); }
    int focus = -1;
    i64 ko_say_cd = -1000;
    std::string last_words, victory;

    u64 rnd() { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return rs; }
    double r01() { return (double)(rnd() >> 11) / 9007199254740992.0; }
    static double ms_since(clk::time_point t0) {
        return std::chrono::duration<double, std::milli>(clk::now() - t0).count();
    }
    // 每步可用的"裁判口径毫秒"预算（TSC 周期 / cyc_per_ms）。人越多越收敛，防超时。
    double budget() const {
        double b = ema_ms > 5.0 ? 3.5 : (ema_ms < 2.5 ? 7.5 : 6.5);
        if (n >= 5) b = imin(b, 4.0);
        else if (n == 4) b = imin(b, 5.0);
        else if (n == 3) b = imin(b, 6.0);
        return b;
    }
    int sim_cap() const {
        if (n >= 5) return 800;
        if (n == 4) return 1100;
        if (n == 3) return 1800;
        return 4200;
    }

    int choose_skill(const GameInfo& gi) {
        if (gi.cf.mode == 0) return K_BLINK;                    // 一对一：瞬身绕后
        if (gi.cf.mode == 2 && gi.boss() == gi.me()) return K_MINE; // 当 Boss：地雷控场
        if (gi.cf.mode == 1) return K_CHAIN;                    // 混战：锁链拉人
        return K_CHAIN;                                          // 组队当打手：锁链
    }

    void init(const GameInfo& gi) {
        me = gi.me();
        n = gi.n;
        // 标定 TSC 频率（第 0 步有 1000ms 预算）：与裁判 QueryProcessCycleTime 同口径
        {
            const u64 c0 = tsc();
            const auto w0 = clk::now();
            volatile u64 sink = 0;
            while (ms_since(w0) < 40.0) sink += tsc();
            const u64 c1 = tsc();
            (void)sink;
            cyc_per_ms = (double)(c1 - c0) / 40.0;
            if (cyc_per_ms < 100.0) cyc_per_ms = 3000.0;
            calibrated = true;
        }
        int e0 = -1;
        for (int i = 0; i < gi.n; ++i)
            if (gi.team_of(i) != gi.team_of(me)) { e0 = i; break; }
        std::string nm = e0 >= 0 ? trunc_cp(gi.name[e0], 7) : "";
        victory = "「" + nm + "」败于我手";
        last_words = "技不如人，甘拜下风";
    }

    // 重建第 tau 步开始时的精确完整快照：敌人取 obs(tau+delay) 里延迟的部分，自己/队友取 obsh[tau]
    Game make_base(i64 tau) {
        const Config& cf = info().cf;
        i64 src = imin((i64)obsh.size() - 1, tau + cf.delay);
        const Obs& oe = obsh[(size_t)src];
        const Obs& oa = obsh[(size_t)tau];
        Game g(info(), oe);
        g.t = tau;
        for (int j = 0; j < g.n; ++j)
            if (oa.ally(j)) g.p[j] = oa.p[j];
        g.no = 0;
        for (const Obj& w : oa.objs)
            if (oa.ally((int)w.owner)) g.add_obj(w);
        for (const Obj& w : oe.objs)
            if (!oe.ally((int)w.owner)) g.add_obj(w);
        return g;
    }

    static double match(const Player& a, const Player& b) {
        double d = (double)(iabs(a.x - b.x) + iabs(a.y - b.y));
        double s = -d / 4000.0;
        if (a.st != b.st) s -= 2.0;
        s -= iabs(a.f - b.f) * 0.2;
        s -= iabs(a.hp - b.hp) * 0.01;
        if (a.st != b.st && (a.st == S_KO || b.st == S_KO)) s -= 6.0;
        return std::exp(s);
    }

    // 启发式策略：自己（isMe）和推演里的敌人都用它
    Action policy_core(Game& g, int i, bool isMe, double aggr) {
        const Config& cf = g.cf;
        Player& P = g.p[i];
        Action a;
        int k = g.nearest(i);
        // 残血敌人优先（击杀得分、少一个威胁）
        if (k >= 0) {
            const i64 dk = iabs(g.p[k].x - P.x) + iabs(g.p[k].y - P.y);
            for (int j = 0; j < g.n; ++j) {
                if (j == i || team(cf, j) == team(cf, i) || !g.alive(j)) continue;
                if (j == k) continue;
                const i64 d = iabs(g.p[j].x - P.x) + iabs(g.p[j].y - P.y);
                if (d < dk + 4000 && g.p[j].hp * 2 < info().max_hp(j)) { k = j; break; }
            }
        }
        Player* T = (k >= 0) ? &g.p[k] : nullptr;
        if (T) a.face = (T->x >= P.x) ? 1 : -1;
        const bool gr = g.ground(P);
        const i64 dx = T ? iabs(T->x - P.x) : (i64)1 << 60;
        const i64 dy = T ? (T->y - P.y) : 0;

        // 连段取消
        const int am = attack_move(P.st);
        if (am >= 0 && P.hit && P.f > g.mv(am).s) {
            if (P.st == S_L1 || P.st == S_L2) {
                if (P.hit == 1) {
                    if (P.en >= 3 * cf.en_bar && r01() < 0.45) { a.act = A_SUPER; return a; }
                    a.act = A_LIGHT;
                    return a;
                }
                double r = r01();
                if (P.en >= 3 * cf.en_bar && r < 0.3) { a.act = A_SUPER; return a; }
                if (r < 0.65) a.act = A_HEAVY;
                else a.act = A_LIGHT;
                return a;
            }
            if (P.st == S_AIRL) {
                a.act = (P.hit == 1) ? A_HEAVY : A_HEAVY; // 空轻 -> 空重
                if (P.hit == 2 && r01() < 0.5) { a.my = -1; } // 空轻被挡 -> 下砸
                return a;
            }
            if (P.hit == 1 && P.en >= 3 * cf.en_bar && r01() < 0.5) { a.act = A_SUPER; return a; }
            return a;
        }
        // 挑飞打中后跳起追打
        if (P.st == S_UPPER && P.hit == 1 && P.f > g.mv(M_UPPER).s + g.mv(M_UPPER).a) { a.my = 1; return a; }
        // 受击：替身（连段深 / 血少时积极，否则省能量攒大招）
        if (hurt_state(P.st)) {
            if ((P.st == S_HIT || P.st == S_AIRHIT || P.st == S_PULLED) && !P.kd && P.en >= cf.en_bar && P.combo >= 1) {
                double pb = (P.combo >= 3 || P.hp < 400) ? 0.9 : (isMe ? 0.12 : 0.08);
                if (r01() < pb) { a.act = A_BURST; return a; }
            }
            return a;
        }
        if (!can_act(P)) return a;
        if (P.st == S_GUARD) a.act = A_GUARD; // 默认保持防御

        if (!T) return a;

        // 大招
        if (P.en >= 3 * cf.en_bar && (gr || super_air_ok((int)P.skill))) {
            bool ok = false;
            if (hurt_state(T->st) || T->st == S_DOWN || T->st == S_GETUP || T->st == S_BREAK) ok = true;
            else if (dx < 3200 && iabs(dy) < 2400) ok = r01() < 0.7;
            else if (P.skill == K_CHAIN && dx < 12000 && iabs(dy) < 3000) ok = r01() < 0.4;
            if (ok && r01() < 0.9) { a.act = A_SUPER; return a; }
        }
        // 技能（优先攒大招：能量不满时只在必中/危急时用）
        if (P.en >= cf.en_bar && P.scd == 0 && (gr || skill_air_ok((int)P.skill))) {
            const bool rich = P.en >= 3 * cf.en_bar; // 只有满格才舍得花（优先大招）
            const bool punish = T && (hurt_state(T->st) || T->st == S_DOWN || T->st == S_GETUP || T->st == S_BREAK);
            if (!rich && !punish && P.hp > 350) { /* 省着攒大招 */ }
            else {
                bool use = false;
                const int sk = (int)P.skill;
                const bool teammate_mode = (cf.mode == 2);
                if (sk == K_WAVE && dx > 2200 && dx < 12000 && iabs(dy) < 900) use = r01() < 0.6;
                else if (sk == K_CHAIN && dx > 2200 && dx < 9200 && iabs(dy) < 3000) use = r01() < 0.65;
                else if (sk == K_BLINK && dx > 1000 && dx < 7000) use = r01() < 0.55;
                else if (sk == K_RUSH && dx > 1100 && dx < 6500 && iabs(dy) < 900) use = r01() < 0.55;
                else if (sk == K_MINE && dx < 4000 && iabs(dy) < 1200) use = r01() < (teammate_mode && cf.boss != i ? 0.12 : 0.4);
                else if (sk == K_COUNTER && dx < 1800 && iabs(dy) < 1800 &&
                         (is_attack(T->st) || T->st == S_THROW || (T->st == S_SKILL && T->skill == K_WAVE)))
                    use = r01() < 0.85;
                if (use) { a.act = A_SKILL; return a; }
            }
        }
        // 投破防
        if (gr && g.ground(*T) && dx <= 1100 && iabs(dy) <= 300 && T->tprot == 0 &&
            (g.guarding(*T) || T->st == S_GSTUN || T->st == S_BREAK)) {
            if (r01() < 0.1 + 0.8 * aggr) { a.act = A_THROW; return a; }
        }
        // 对方出招逼近：防御（判定框正活跃时几乎必防）
        if (is_attack(T->st) && dx < 1700 && iabs(dy) < 2000) {
            const int tm = attack_move(T->st);
            const bool active = T->f > g.mv(tm).s && T->f <= g.mv(tm).s + g.mv(tm).a;
            double pg = active ? 0.85 : (0.55 - 0.25 * (aggr - 1.0));
            if (!isMe) pg = imin(1.0, pg + 0.1 + 0.5 * gbias[i]);
            if (r01() < pg) { a.act = A_GUARD; return a; }
        }
        // 对方在空中扑过来：挑飞
        if (gr && T->plat == -2 && dx < 1300 && iabs(dy) < 2600) {
            if (r01() < 0.45) { a.act = A_HEAVY; a.my = 1; return a; }
        }
        // 敌方气功波飞过来：防 / 跳
        for (int oi = 0; oi < g.no; ++oi) {
            const Obj& w = g.o[oi];
            if (w.kind == O_WAVE && team(cf, (int)w.owner) != team(cf, i) &&
                iabs(w.y - (P.y + 1000)) < 900 && iabs(w.x - P.x) < 2200 &&
                ((w.vx > 0) == (P.x > w.x))) {
                if (r01() < 0.5) { a.act = A_GUARD; return a; }
                if (gr && r01() < 0.3) { a.my = 1; return a; }
            }
        }
        // 移动
        if (!gr) {
            a.mx = (T->x >= P.x) ? 1 : -1;
            if (dy < -900) { a.my = -1; a.act = A_HEAVY; return a; } // 下砸
            if (dx < 1200 && dy > -900 && dy < 900 && P.st == S_IDLE) {
                double r = r01();
                if (r < 0.5) { a.act = A_LIGHT; return a; }   // 空轻
                if (r < 0.65) { a.act = A_HEAVY; return a; }  // 空重
            }
            if (dy > 500 && P.jumps == 0 && P.jt >= cf.jump2_gap && P.vy < 250) a.my = 1;
            return a;
        }
        if (dy > 1500) { a.my = 1; a.mx = (T->x >= P.x) ? 1 : -1; return a; }
        if (dy < -1500 && P.plat >= 0) { a.my = -1; return a; }
        if (dx > 1400) {
            a.mx = (T->x >= P.x) ? 1 : -1;
            if (dx > 2600 && P.dcd == 0 && r01() < 0.10) a.act = A_DASH;
            return a;
        }
        // 贴身：rock-paper-scissors 混合（多出拳、多投；敌人爱防就多投少拳）
        double r = r01();
        double pL = 0.62 + 0.2 * (aggr - 1.0);
        double pG = isMe ? 0.06 : iclamp(0.16 + gbias[i], 0.02, 0.55);
        if (!isMe && gbias[i] > 0.12) pL = imax(0.35, pL - gbias[i]);
        if (r < pL) a.act = A_LIGHT;
        else if (r < pL + 0.12) a.act = A_HEAVY;
        else if (r < pL + 0.22) { a.act = A_HEAVY; a.my = 1; }
        else if (r < pL + 0.22 + (1.0 - pL - pG - 0.22)) a.act = A_THROW;
        else a.act = A_GUARD;
        return a;
    }

    // 推演评分
    double eval(const Game& g) {
        const Config& cf = g.cf;
        const int myteam = team(cf, me);
        const Player& M = g.p[me];
        if (!g.alive(me)) return -1e8;
        double s = 0;
        double myhp = 0, ehp = 0;
        int edead = 0, ealive = 0;
        for (int i = 0; i < g.n; ++i) {
            if (!g.alive(i)) {
                if (team(cf, i) != myteam) ++edead;
                continue;
            }
            if (team(cf, i) == myteam) myhp += g.p[i].hp;
            else { ehp += g.p[i].hp; ++ealive; }
        }
        // 敌人越多，自己的血越值钱（混战苟活 = 名次）
        s += (myhp * (1.0 + 0.22 * ealive) - ehp);
        s += edead * 500.0;
        s += M.en * 0.02;
        for (int i = 0; i < g.n; ++i)
            if (g.alive(i) && team(cf, i) != myteam) s -= g.p[i].en * 0.01;
        s -= (cf.guard_max - M.gd) * 0.02;
        if (hurt_state(M.st)) s -= 100;
        if (M.st == S_BREAK) s -= 150;
        for (int i = 0; i < g.n; ++i) {
            if (!g.alive(i) || team(cf, i) == myteam) continue;
            const Player& E = g.p[i];
            if (hurt_state(E.st)) s += 80;
            if (E.st == S_BREAK) s += 120;
            if (E.st == S_LOCKED || E.st == S_PULLED || E.st == S_THROWN) s += 200;
            s -= (cf.guard_max - E.gd) * 0.005;
        }
        const int k = g.nearest(me);
        if (k >= 0) {
            const double d = (double)(iabs(g.p[k].x - M.x) + iabs(g.p[k].y - M.y));
            if (d < 1400) s += 40;
            if ((M.x < g.xmin() + 700 || M.x > g.xmax() - 700) && d < 2500) s -= 80;
            if (M.y - g.p[k].y > 1500 && M.plat >= 0) s += 25;
        }
        if (g.over) {
            if (cf.mode == 2) {
                if (g.winner_team == myteam) s += 1e7;
                else if (g.winner_team >= 0) s -= 1e7;
            } else {
                if (g.winner == me) s += 1e7;
                else if (g.winner >= 0) s -= 1e7;
            }
        }
        return s;
    }

    double rollout(Game g, const Action& first, u64 seed, u64 deadline) {
        rs = seed;
        const Config& cf = g.cf;
        const int myteam = team(cf, me);
        double score = 0, disc = 1.0;
        Action acts[MAXP];
        for (int h = 0; h < H && !g.over; ++h) {
            if (sim_used >= sim_budget) break;
            for (int i = 0; i < g.n; ++i) {
                if (i == me) acts[i] = (h == 0 ? first : policy_core(g, i, true, 1.0));
                else if (team(cf, i) == myteam) acts[i] = policy_core(g, i, true, 0.9);
                else acts[i] = policy_core(g, i, false, 0.9 + 0.25 * r01());
            }
            g.step(acts);
            ++sim_used;
            score += disc * eval(g);
            disc *= 0.99;
            if (tsc() > deadline) break;
        }
        return score;
    }

    void sample_window(Particle& p, const Game& base, i64 tt, int W, u64 deadline) {
        const Config& cf = info().cf;
        const int myteam = team(cf, me);
        Game g = base;
        for (int k = 0; k < W; ++k) {
            if (sim_used >= sim_budget || tsc() > deadline) break;
            Action acts[MAXP];
            for (int i = 0; i < g.n; ++i) acts[i] = Action();
            acts[me] = to_action(myact[tt + k]);
            for (int i = 0; i < g.n; ++i) {
                if (i == me) continue;
                if (team(cf, i) == myteam) acts[i] = policy_core(g, i, true, 0.9);
                else {
                    acts[i] = policy_core(g, i, false, 0.9 + 0.25 * r01());
                    p.ea[k][i] = to_cact(acts[i]);
                }
            }
            g.step(acts);
            ++sim_used;
        }
        p.g = g;
    }

    void update_parts(i64 tt, const Obs& o, u64 deadline) {
        const Config& cf = info().cf;
        const int W = (int)(o.t - tt);
        if ((int)parts.size() != P) {
            parts.clear();
            Game b0 = make_base(tt);
            for (int i = 0; i < P; ++i) {
                parts.push_back(Particle(b0));
                parts.back().w = 1.f;
                parts.back().ea.assign(imax(W, 0), {});
                if (W > 0) sample_window(parts.back(), b0, tt, W, deadline);
            }
            return;
        }
        if (tt >= 1 && W >= 1) {
            Game bold = make_base(tt - 1);
            Game bnew = make_base(tt);
            double wsum = 0;
            for (auto& p : parts) {
                if (p.ea.empty()) { p.w = 1; continue; }
                Game gc = bold;
                Action acts[MAXP];
                for (int i = 0; i < gc.n; ++i) acts[i] = Action();
                acts[me] = to_action(myact[tt - 1]);
                for (int i = 0; i < gc.n; ++i) {
                    if (i == me) continue;
                    if (team(cf, i) == team(cf, me)) acts[i] = policy_core(gc, i, true, 0.9);
                    else acts[i] = to_action(p.ea[0][i]);
                }
                gc.step(acts);
                ++sim_used;
                double m = 1.0;
                for (int i = 0; i < gc.n; ++i) {
                    if (team(cf, i) == team(cf, me)) continue;
                    m *= match(gc.p[i], bnew.p[i]);
                }
                p.w *= (float)m;
                wsum += p.w;
            }
            if (wsum > 0)
                for (auto& p : parts) p.w = (float)(p.w / wsum * P);
        }
        for (auto& p : parts) {
            if (tt >= 1 && !p.ea.empty()) p.ea.erase(p.ea.begin());
            if ((int)p.ea.size() < W) p.ea.resize(W);
        }
        Game base = make_base(tt);
        for (auto& p : parts)
            if (W > 0) sample_window(p, base, tt, W, deadline);
            else p.g = base;
    }

    std::vector<Action> gen_cands(const Obs& o) {
        const Config& cf = info().cf;
        const Player& M = o.me();
        std::vector<Action> cs;
        auto add = [&](int mx, int my, int act, int face) {
            Action a; a.mx = mx; a.my = my; a.act = act; a.face = face;
            for (const Action& c : cs)
                if (c.mx == a.mx && c.my == a.my && c.act == a.act && c.face == a.face) return;
            cs.push_back(a);
        };
        int k = o.nearest();
        int dir = 1;
        if (k >= 0) dir = (o.p[k].x >= M.x) ? 1 : -1;
        if (focus >= 0 && !o.ally(focus) && o.alive(focus)) dir = (o.p[focus].x >= M.x) ? 1 : -1;
        const bool gr = M.plat >= -1;
        const i64 dy = k >= 0 ? o.p[k].y - M.y : 0;
        const i64 dx = k >= 0 ? iabs(o.p[k].x - M.x) : (i64)1 << 60;
        const bool canact = can_act(M);
        const int am = attack_move(M.st);
        const bool canc = am >= 0 && M.hit && M.f > cf.mv[am].s;
        const bool melee = dx <= 1500 && iabs(dy) < 2000;
        // 贴身时先列攻击类候选（万一超时先评的也是这些）
        if (canact || canc) {
            if ((gr || canc) && melee) add(0, 0, A_LIGHT, dir);
            if (gr && !canc && melee) add(0, 0, A_THROW, dir);
            if ((gr || canc) && melee) add(0, 0, A_HEAVY, dir);
            if ((gr || canc) && melee) add(0, 1, A_HEAVY, dir);
            if (M.en >= 3 * cf.en_bar && (gr || super_air_ok((int)M.skill)) && melee)
                add(0, 0, A_SUPER, dir);
            if (M.en >= cf.en_bar && M.scd == 0 && (gr || skill_air_ok((int)M.skill)) && melee)
                add(0, 0, A_SKILL, dir);
            add(0, 0, A_GUARD, dir);
        }
        if (canc) {
            if (M.st == S_L1 || M.st == S_L2) add(0, 0, A_LIGHT, dir);
            if (M.st == S_L1 || M.st == S_L2 || M.st == S_AIRL) add(0, 0, A_HEAVY, dir);
            if (M.en >= cf.en_bar && M.scd == 0) add(0, 0, A_SKILL, dir);
            if (M.en >= 3 * cf.en_bar) add(0, 0, A_SUPER, dir);
        }
        if ((M.st == S_HIT || M.st == S_AIRHIT || M.st == S_PULLED) && M.en >= cf.en_bar && !M.kd && M.combo >= 1)
            add(0, 0, A_BURST, dir);
        // 移动
        add(0, 0, 0, dir); add(dir, 0, 0, dir); add(-dir, 0, 0, dir);
        add(1, 0, 0, -dir); add(-1, 0, 0, -dir);
        if (gr) {
            add(dir, 1, 0, dir); add(0, 1, 0, dir);
            if (M.plat >= 0 && dy < -800) add(0, -1, 0, dir);
            if (k >= 0 && o.p[k].plat == -2 && dx < 1300) add(0, 1, A_HEAVY, dir); // 对空挑飞
        } else {
            add(dir, 0, 0, dir); add(dir, 1, 0, dir);
            if (dy < -800) add(dir, -1, A_HEAVY, dir); // 下砸
            if (dx < 1300) { add(0, 0, A_LIGHT, dir); add(0, 0, A_HEAVY, dir); } // 空中攻击
        }
        if (canact && !canc) {
            if (gr) add(0, 0, A_LIGHT, dir);
            if (gr) add(0, 0, A_HEAVY, dir);
            if (gr) add(0, 1, A_HEAVY, dir);
            if (gr) add(0, 0, A_THROW, dir);
            if (M.dcd == 0 && gr) { add(dir, 0, A_DASH, dir); add(-dir, 0, A_DASH, dir); }
            if (M.en >= cf.en_bar && M.scd == 0 && (gr || skill_air_ok((int)M.skill)))
                add(0, 0, A_SKILL, dir);
            if (M.en >= 3 * cf.en_bar && (gr || super_air_ok((int)M.skill)))
                add(0, 0, A_SUPER, dir);
        }
        return cs;
    }

    Action decide(const Obs& o) {
        auto t0 = clk::now();
        me = o.seat;
        n = o.n;
        const Config& cf = info().cf;
        if ((int)obsh.size() < o.t + 1) obsh.resize((size_t)o.t + 1);
        obsh[(size_t)o.t] = o;
        if ((int)myact.size() < o.t + 1) myact.resize((size_t)o.t + 1, CAct{});

        sim_used = 0;
        sim_budget = sim_cap();
        // 统计每个敌人近期观察到的防御频率（延迟观测，窗口 ~120 步），调整推演里敌人模型的防御倾向
        if (o.t >= 20) {
            const int W2 = imin(120, (int)o.t);
            for (int j = 0; j < n; ++j) {
                if (o.ally(j)) { gbias[j] = 0; continue; }
                int cnt = 0;
                for (int k = 0; k < W2; ++k) {
                    const Player& q = obsh[o.t - k].p[j];
                    if (q.st == S_GUARD || q.st == S_GSTUN) ++cnt;
                }
                const double rate = (double)cnt / W2;
                gbias[j] = iclamp((rate - 0.15) * 1.6, -0.12, 0.4);
            }
        }
        const i64 tt = imax(0, o.t - cf.delay);
        const u64 c0 = tsc();
        const u64 deadline = c0 + (u64)(budget() * cyc_per_ms);
        update_parts(tt, o, deadline);

        std::vector<Action> cands = gen_cands(o);
        std::vector<int> order(parts.size());
        std::iota(order.begin(), order.end(), 0);
        std::sort(order.begin(), order.end(), [&](int a, int b) { return parts[a].w > parts[b].w; });
        const int use = imin(PS, (int)order.size());

        Action bestA;
        double best = -1e300;
        const u64 seed0 = rs;
        for (size_t ci = 0; ci < cands.size(); ++ci) {
            double sc = 0, wsum = 0;
            for (int pi = 0; pi < use; ++pi) {
                Particle& p = parts[order[pi]];
                Game g = p.g;
                u64 seed = seed0 ^ (0x9E3779B97F4A7C15ULL * (u64)(ci + 1)) ^ (0xBF58476D1CE4E5B9ULL * (u64)(pi + 1));
                double r = rollout(g, cands[ci], seed, deadline);
                sc += (double)p.w * r;
                wsum += p.w;
            }
            if (wsum > 0) sc /= wsum;
            if (sc > best) { best = sc; bestA = cands[ci]; }
            if (ci > 2 && tsc() > deadline) break;
        }
        if (best == -1e300) {
            Game g0(info(), o);
            bestA = policy_core(g0, me, true, 1.0);
        }

        // 台词
        const Player& M = o.me();
        const int k = o.nearest();
        if (o.t == 0) {
            bestA.say = "武林大会，请指教";
            bestA.last_words = last_words;
            bestA.victory = victory;
        } else if (M.st == S_SUPER && M.f <= 2) {
            bestA.say = "接我一招！";
        } else if (M.st == S_COUNTER && M.f <= 2) {
            bestA.say = "以彼之道还施彼身";
        } else if (M.hit == 1 && k >= 0 && o.p[k].hp <= 170 && o.t - ko_say_cd > 90) {
            bestA.say = "这一击，送你归西";
            ko_say_cd = o.t;
        }
        // 组队消息
        if (o.grouped) {
            for (int j = 0; j < o.n; ++j) {
                if (j == me || !o.ally(j)) continue;
                const Message& m = o.inbox[j];
                if (m.intent == 1 && m.target >= 0 && !o.ally(m.target) && o.alive(m.target)) focus = m.target;
                if (m.intent == 3 && m.target >= 0 && !o.ally(m.target) && o.alive(m.target)) focus = m.target;
            }
            if (k >= 0) {
                if (focus < 0 || o.ally(focus) || !o.alive(focus)) focus = k;
                bestA.msg = Message{1, 0, focus};
            }
        }

        myact[(size_t)o.t] = to_cact(bestA);
        const double el = (double)(tsc() - c0) / cyc_per_ms;
        if (dbg) std::cerr << "t=" << o.t << " ms=" << el << " sims=" << sim_used << " H=" << H << " PS=" << PS << " P=" << P << " ema=" << ema_ms << "\n";
        ema_ms = 0.5 * ema_ms + 0.5 * el;
        if (ema_ms > 5.5 || sim_used >= sim_budget) { if (H > 14) --H; if (PS > 3) --PS; if (P > 8) --P; }
        else if (ema_ms < 2.5 && sim_used < sim_budget * 3 / 4) { if (H < 34) ++H; if (PS < 10) ++PS; if (P < 16) ++P; }
        return bestA;
    }
};

} // namespace

FIGHT_MAIN(Bot)
