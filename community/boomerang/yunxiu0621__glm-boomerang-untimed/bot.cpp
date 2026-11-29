// player.cpp —— 飞镖乱斗 选手程序
// 思路：每步用裁判同款引擎做"信念状态 + 多情景推演"：
//   1. 信念：把自己的历史动作回放 DELAY 步，把延迟的对手视图推到"现在"。
//   2. 安全：每个候选走法在若干威胁情景（已在飞的镖、看不见的 4 步里出手的镖、对手现在出手、近身）下推演，会死的扣分。
//   3. 进攻：朝预判点扔镖前，先让模拟里的对手闪 / 挡 / 对扔，看能不能稳中。
#include "dart.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <vector>

using namespace dart;

namespace {

constexpr i64 INF_I = i64(1) << 40;
constexpr int NAVR = 100;  // 导航格 100 毫米
constexpr int FALL_INF = 1 << 30;  // 永不塌
constexpr i64 THR_HIT = 5;      // 对手 6 种闪法里至少几种躲不开才值得扔
constexpr i64 THROW_BLK = 15000;  // 对手能挡下时仍然扔的加分（逼它硬直）
constexpr int STANDOFF = 650;    // 对手拿着镖时保持的距离（导航单位：500 = 5 米）
constexpr i64 RET_LAT = 1100;   // 回程镖：离"镖 → 主人"这条道这么近就不走（命中半径 720 + 主人位置有误差）
constexpr i64 RET_K = 10;       // 每近 1 毫米扣的分
constexpr i64 EXP_R = 5400;      // 我手里没镖时，离拿着镖的自由身对手这么近就是靶子（这么近看见起手也躲不开）
constexpr i64 HID_R = 7000;   // 对手藏在草丛里拿着镖：离他够得着的草格这么近就不进（镖飞 8 步以上，看见之后还来得及横跑）
constexpr i64 HID_K = 20;    // 每近 1 毫米扣的分（走一步 250 毫米 = 3000 分，压过朝目标走的进度分）
constexpr i64 EXP_K = 40;        // 每近 1 毫米扣多少分
constexpr i64 ARM_R = 6000;      // 我也拿着镖时，离拿着镖的对手这么近（直线距离，没隔墙）他扔过来我躲不开（p104）
constexpr i64 ARM_K = 0;        // 每近 1 毫米扣的分（p104）
constexpr int RECALL_R = 7000;   // 召回时机：这么近有人马上能拿到镖就先等等（p81）
constexpr int RECALL_T = 16;   // "马上" = 这么多步内拿到镖
constexpr int RECALL_WAIT = 80; // 最多等多少步
constexpr i64 SOON_R = 2500;      // 他的镖马上（SOON_T 步内）回到手里：空手的我不站进这么近（p80）
constexpr int SOON_T = 5;      // 多少步内算"马上"
constexpr int DASH_ARM = 12;       // 他这么多步内能拿到镖：我离能冲刺的他就别进 4.2 米
constexpr i64 DASH_K = 20;         // 每近 1 毫米扣的分
constexpr i64 DASH_PICK = 15000;     // 冲刺捡镖的加分
constexpr int DAMP_K = 2;         // 信念推演里自由身的对手照看到的速度走几步
constexpr int LATE_W = 45;        // 情景 6（她一能动就扔）的权重
constexpr int LATE_LEAD = 3;     // 情景 6 里她朝我预判几步后的位置扔
constexpr i64 DMELEE_MARGIN = 0;    // 冲刺中近战：推演结束时她得在挥砍范围里、再留这么多余量
constexpr int ARM_DASH = 2;        // 她能冲刺时：回程镖剩余距离按 ARM_DASH/4 算
constexpr int ARM_RUN = 3;         // 她能跑时：回程镖剩余距离按 ARM_RUN/4 算
constexpr i64 NEAR_DART_R = 1500;   // 我的镖这么近的地方有敌人的镖：不冲过去捡
constexpr i64 FF_R = 900;        // 队友离我的镖路不到这么远：不扔
constexpr int LIFE_NEAR = 0;       // 脚下这块地的余寿不到这么多步：往塌得晚的地上挪（0 = 不要）
constexpr i64 COLL_K = 40;          // 余寿每多 1 步加的分
constexpr i64 MARGIN = 0;          // 保守规则走不到安全格时，余量改成这么多再算一次
constexpr int FLEE_LOOK = 200;     // 脚下这格这么多步内要塌：每步算到安全格的路（p103）
constexpr int FLEE_SLACK = 40;    // 余量（剩的时间 − 要走的时间）不到这么多步就逃，不再和对手周旋（p103）
constexpr i64 FLEE_K1 = 6000;      // 余量不到 FLEE_S1 步：朝安全格走的进度分按这个权重算（原来的 40）（p103）
constexpr i64 FLEE_K2 = 30000;      // 余量不到 FLEE_S2 步：必死之前什么都盖得过（p103）
constexpr int FLEE_S1 = 25;
constexpr int FLEE_S2 = 10;
constexpr int PASSIVE_T = 150;     // 对手这么多步没出手 / 挥砍 / 冲刺（而且站着不动）：不再和他保持距离，绕过去打
constexpr int PROBE_T = 150;       // 对手这么多步没出手、而且一直站着：朝他扔一支试探，也不防他"可能出手"
constexpr int LONG_R = 3500;          // 自由身的目标离我这么远以外不扔（他会躲，见 p77）
constexpr int PROBE_R = 4500;          // 试探镖只在这个距离以内扔（再远他看到我起手来得及躲开）
constexpr int SIT_T = 8;         // 他连着这么多次观察站着不动：是"站着打"的人，不会躲（p82）
constexpr int PROBE_R0 = 8000;      // 从没出过手的站着的人：第一次试探从这么远就可以扔（p82；p83：只要镖飞得到就扔）
constexpr int WALK_T = 8;         // 他连着这么多次观察朝同一个方向走、而且没镖：直着走的人，也不会躲（p83）
constexpr int WALK_V = 40;         // 速度不到这么多算没在走
constexpr int MELEE_SAFE_T = 6;      // 他这么多步内就能拿到镖时，位置不准的踢不出手（踢空了收势 5 步，p92）
constexpr i64 PIT_KICK = 60000;        // 踢中后他滑进坑：必杀（p109）
constexpr i64 KICK_BONUS = 15000;    // 直接起脚踢晕对手的加分（我空手时的近战是踢：他 12 步动不了）
constexpr i64 PLAN_BONUS = 60000;     // "上前一步、下一步踢"踢晕对手的加分：只对硬直里的他用，位置是准的（p89）
constexpr i64 STILL_PEN = 30000;     // 拿着镖的对手就在跟前："停"要是已经在某个威胁情景里会死，再多扣这么多（p84）
constexpr int STILL_R = 4500;      // "就在跟前" = 这么近（没隔墙）
constexpr int WALK_TAN = 364;      // 方向夹角的正切（千分比）
constexpr int STAND_T = 60;        // 连着这么多次观察站着不动才算"一直站着"
constexpr int PROBE_GAP = 400;    // 两次试探至少隔这么多步
constexpr i64 PROBE_BONUS = 60000;  // 试探的加分
constexpr i64 PIT_PEN = 500000;          // 所有走法在被动推演里都会死时：第一步本身就是掉坑 / 被砍的再扣这么多
constexpr i64 STUN_ARMED = 70000;  // 推演里被踢晕、而他 10 步内能拿到镖：扣这么多
constexpr i64 STUN_OPEN = 20000;   // 被踢晕、他一时拿不到镖
constexpr int WAIT_W = 60;         // 情景 7（他空着手等我进身再踢）的权重（p114）
constexpr int WAIT_R = 5200;        // 情景 7：我离他这么近才生成（p114）
constexpr int CONT_K = 4;      // 评一个走法时，先假设照这个方向连走几步（真打起来每步都在重选方向，躲镖要靠这个才会一直躲）
// 时间预算（微秒，墙钟）。裁判量的是 CPU，墙钟只会比它长，所以按墙钟卡是保守的；裁判的上限是 10 毫秒
constexpr i64 T_MOV_END = 4200;  // 走法候选：过了这一刻不再加威胁情景
constexpr i64 T_ACT_END = 5800;  // 带动作的候选：过了这一刻不再评估新的
constexpr i64 T_STOP = 6200;     // 硬停

inline Action mk_move(i64 dx, i64 dy) {
    Action a;
    if (dx || dy) scale_to(dx, dy, 1000, a.mx, a.my);
    return a;
}
inline Action cont_act(const Player& p) { return mk_move(p.vx, p.vy); }
inline i64 d2(i64 ax, i64 ay, i64 bx, i64 by) {
    const i64 dx = ax - bx, dy = ay - by;
    return dx * dx + dy * dy;
}
inline i64 d2p(const Player& a, const Player& b) { return d2(a.x, a.y, b.x, b.y); }
inline i64 ipow2(i64 v) { return v * v; }

// ------------------------------------------------------------------ 导航格（100 毫米，桶式 Dijkstra）
struct Nav {
    int gw = 0, gh = 0, runv = 250;
    std::vector<signed char> terr, ok;
    std::vector<int> fall, dist;
    std::vector<int> bk[15];
    int fallen = -1;
    const GameInfo* gi = nullptr;

    void init(const GameInfo& g) {
        gi = &g;
        runv = int(std::max<i64>(1, g.cfg.run_v));
        const Map& M = g.M();
        gw = int(M.nx * CELL / NAVR) + 1;
        gh = int(M.ny * CELL / NAVR) + 1;
        const int n = gw * gh;
        terr.assign(n, 0);
        ok.assign(n, 0);
        fall.assign(n, 0);
        dist.assign(n, -1);
        for (int j = 0; j < gh; ++j)
            for (int i = 0; i < gw; ++i) {
                int gx[4], gy[4];
                const int k = point_cells(i64(i) * NAVR, i64(j) * NAVR, gx, gy);
                bool good = true;
                int f = 0;
                for (int q = 0; q < k; ++q) {
                    const int c = M.at(gx[q], gy[q]);
                    if (c != C_FLOOR && c != C_GRASS) {
                        good = false;
                        break;
                    }
                    const int w = M.wave(gx[q], gy[q]);
                    if (w < 0) f = FALL_INF;
                    else f = std::max(f, int(wave_fall_step(g.cfg, w)));
                }
                const int v = j * gw + i;
                terr[v] = good;
                fall[v] = good ? f : 0;
            }
        fallen = -1;
    }
    void refresh(i64 t) {
        i64 fn, warn;
        collapse_state(gi->cfg, gi->M(), t, fn, warn);
        if (fn == fallen) return;
        fallen = int(fn);
        Map live = live_map(gi->cfg, gi->M(), t);
        const i64 r = gi->cfg.body_r + 20;
        for (int j = 0; j < gh; ++j)
            for (int i = 0; i < gw; ++i) {
                const int v = j * gw + i;
                ok[v] = terr[v] && !circle_hits_wall(live, r, i64(i) * NAVR, i64(j) * NAVR);
            }
    }
    int nearest(i64 x, i64 y, int rad) const {
        const int cx = int(iclamp(x / NAVR, 0, gw - 1)), cy = int(iclamp(y / NAVR, 0, gh - 1));
        int best = -1;
        i64 bd = -1;
        for (int dy = -rad; dy <= rad; ++dy)
            for (int dx = -rad; dx <= rad; ++dx) {
                const int a = cx + dx, b = cy + dy;
                if (a < 0 || b < 0 || a >= gw || b >= gh) continue;
                if (!ok[b * gw + a]) continue;
                const i64 dd = d2(i64(a) * NAVR, i64(b) * NAVR, x, y);
                if (best < 0 || dd < bd) {
                    best = b * gw + a;
                    bd = dd;
                }
            }
        return best;
    }
    // (x,y) 这一点踩到的格子最晚哪一步塌（压在格线上：碰到的格子全塌了才掉）；永不塌 = FALL_INF
    int lifeAt(i64 x, i64 y) const {
        int gx[4], gy[4];
        const int k = point_cells(x, y, gx, gy);
        i64 f = 0;
        for (int q = 0; q < k; ++q) {
            const int w = gi->M().wave(gx[q], gy[q]);
            f = std::max(f, w < 0 ? i64(FALL_INF) : wave_fall_step(gi->cfg, w));
        }
        return int(std::min<i64>(f, i64(FALL_INF)));
    }
    i64 mrg = 8;  // 路过的格子：我到达之后至少还要剩这么多步才塌
    void dijkstra(const std::vector<int>& srcs, i64 t, int cap) {
        std::fill(dist.begin(), dist.end(), -1);
        for (auto& b : bk) b.clear();
        for (int s : srcs) {
            if (dist[s] == 0) continue;
            dist[s] = 0;
            bk[0].push_back(s);
        }
        const i64 rv = std::max<i64>(1, runv);
        for (int d = 0; d <= cap; ++d) {
            auto& B = bk[d % 15];
            while (!B.empty()) {
                const int v = B.back();
                B.pop_back();
                if (dist[v] != d) continue;
                const int x = v % gw, y = v / gw;
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx) {
                        if (!dx && !dy) continue;
                        const int a = x + dx, b = y + dy;
                        if (a < 0 || b < 0 || a >= gw || b >= gh) continue;
                        const int u = b * gw + a;
                        if (!ok[u]) continue;
                        if (dx && dy && (!ok[y * gw + a] || !ok[b * gw + x])) continue;
                        const int nd = d + ((dx && dy) ? 14 : 10);
                        if (nd > cap) continue;
                        if ((fall[u] - t - mrg) * rv <= nd * 10) continue;  // 到达那一步（步数 = 距离 / 速度）时还没塌
                        if (dist[u] < 0 || nd < dist[u]) {
                            dist[u] = nd;
                            bk[nd % 15].push_back(u);
                        }
                    }
            }
        }
    }
    int get(i64 x, i64 y) const {
        const int cx = int(iclamp(x / NAVR, 0, gw - 1)), cy = int(iclamp(y / NAVR, 0, gh - 1));
        int best = -1;
        for (int dy = -2; dy <= 2; ++dy)
            for (int dx = -2; dx <= 2; ++dx) {
                const int a = cx + dx, b = cy + dy;
                if (a < 0 || b < 0 || a >= gw || b >= gh) continue;
                const int dv = dist[b * gw + a];
                if (dv < 0) continue;
                const int cand = dv + 14 * std::max(std::abs(dx), std::abs(dy));
                if (best < 0 || cand < best) best = cand;
            }
        return best;
    }
};

// 沿距离场往低处走 steps 个格，返回该走的方向
inline bool nav_dir(const Nav& nav, i64 x, i64 y, int steps, i64& dx, i64& dy) {
    int v = nav.nearest(x, y, 2);
    if (v < 0 || nav.dist[v] < 0) return false;
    int cx = v % nav.gw, cy = v / nav.gw;
    for (int it = 0; it < steps; ++it) {
        int bd = nav.dist[cy * nav.gw + cx], bx = cx, by = cy;
        for (int ddy = -1; ddy <= 1; ++ddy)
            for (int ddx = -1; ddx <= 1; ++ddx) {
                if (!ddx && !ddy) continue;
                const int a = cx + ddx, b = cy + ddy;
                if (a < 0 || b < 0 || a >= nav.gw || b >= nav.gh) continue;
                const int u = b * nav.gw + a;
                if (!nav.ok[u] || nav.dist[u] < 0) continue;
                if (ddx && ddy && (!nav.ok[cy * nav.gw + a] || !nav.ok[b * nav.gw + cx])) continue;
                if (nav.dist[u] < bd) {
                    bd = nav.dist[u];
                    bx = a;
                    by = b;
                }
            }
        if (bx == cx && by == cy) break;
        cx = bx;
        cy = by;
    }
    dx = i64(cx) * NAVR - x;
    dy = i64(cy) * NAVR - y;
    return dx || dy;
}

// ------------------------------------------------------------------ 推演
struct Scn {
    int who = -1;      // 发起威胁的对手；-1 = 无（被动情景）
    int kind = 0;      // 1 镖已在飞（新镖或平移） 2 现在扔 3 现在近战 4 冲刺接近战 5 回程镖最坏情况 6 一能动就扔 7 等我进身再近战
    int delay = 0;     // 情景 6：她还有几步才能动
    i64 ax = 0, ay = 0;
    i64 px = 0, py = 0;
    i64 ox = 0, oy = 0;
    int age = 0;
    i64 left = 0;
    int launch = 0;
    bool newdart = false;
    bool dashing = false;  // 冲刺接近战：他已经在冲了（脚本不再起冲，接着冲、够得着就出手）（p108）
    bool moved = false;  // 出手的人其实已经挪到了别处：推演前先把他放到 (mx,my)
    i64 mx = 0, my = 0;
    int w = 100;  // 权重（百分比）
};

struct Res {
    int myd = -1, oppd = -1, oppStun = 0;
    int mycause = 0;        // 推演里我的死因
    int mystun = 0;          // 推演里我被踢晕
    i64 x = 0, y = 0;      // 推演结束时我的位置
    i64 ox = 0, oy = 0;    // 推演结束时对手（情景里那个人）的位置
    int dartst = 0;
    int pick = -1;         // 我的镖第几步回到手里（开局就在手里、或推演里没捡到就是 -1）
    i64 dmin = -1;         // 结束时我离最近的敌方镖（飞着 / 召回引导中）多远，没有就是 -1
    i64 opx[MAXP], opy[MAXP];  // 结束时各个对手的位置（不在场 / 看不出的为 -1）
    int odst[MAXP];           // 结束时各个对手的镖的状态（-1 = 不知道）（p110）
};

struct Sim {
    const GameInfo* gi = nullptr;
    const Nav* nav = nullptr;  // 给了就按距离场走（否则照原方向直走）
    int me = 0;
    i64 t0 = 0;

    static void put_at(Player& P, i64 x, i64 y) {
        P.unknown = 0;
        P.x = x;
        P.y = y;
        P.px = x;
        P.py = y;
        P.vx = P.vy = 0;
    }
    void prep(Game& g, const Scn& s) const {
        if (s.kind == 5) {  // 回程镖最坏情况：主人已经挪到能把镖"带"到我身上的位置，站在那儿等镖
            g.p[s.who].unknown = 0;
            Player& P = g.p[s.who];
            P.x = s.px;
            P.y = s.py;
            P.px = P.x;
            P.py = P.y;
            P.vx = P.vy = 0;
            return;
        }
        if (s.kind == 2 || s.kind == 6) {
            if (s.moved) put_at(g.p[s.who], s.mx, s.my);
            else g.p[s.who].unknown = 0;  // 推演里 unknown 的人不会出手：藏在草丛里的对手要按正常人处理
            return;
        }
        if (s.kind == 4 && s.dashing) {  // 他已经在冲：冲刺方向按看到的速度（p108）
            Player& P = g.p[s.who];
            if (P.vx || P.vy) scale_to(P.vx, P.vy, 1000, P.ax, P.ay);
            return;
        }
        if (s.kind != 1) return;
        g.p[s.who].unknown = 0;  // 藏在草丛里的对手：推演里按正常人处理
        Dart& D = g.d[s.who];
        Player& P = g.p[s.who];
        if (s.moved) put_at(P, s.mx, s.my);
        if (s.newdart) {
            if (s.launch == t0 - 1) {
                D.st = D_HAND;
                D.x = P.x;
                D.y = P.y;
                P.st = S_THROW;
                P.timer = 1;
            } else {
                D.st = D_OUT;
                D.x = s.px;
                D.y = s.py;
                D.vx = s.ax;
                D.vy = s.ay;
                D.left = s.left;
                D.age = s.age;
                P.st = S_THROWN;
                P.timer = std::max<i64>(0, std::min<i64>(2, 4 - (t0 - s.launch)));  // 出手后第 2、3、4 步：硬直还剩 2、1、0
                if (s.launch <= t0 - 3) {
                    P.x = s.ox;
                    P.y = s.oy;
                    P.px = P.x;
                    P.py = P.y;
                }
            }
            P.ax = s.ax;
            P.ay = s.ay;
        } else {
            D.x += s.ox;
            D.y += s.oy;
        }
    }

    // 威胁情景里对手的脚本动作
    Action script(const Game& g, const Scn& s, int i) const {
        const Player& P = g.p[s.who];
        Action a = cont_act(P);
        const Config& cf = g.cf;
        if (i == s.delay && (s.kind == 2 || s.kind == 3 || s.kind == 6)) {
            a.act = s.kind == 3 ? A_MELEE : A_THROW;
            if (s.kind == 6) {  // 一能动就扔：朝我那时候的位置（照我现在的速度预判几步）
                const Player& M = g.p[me];
                a.ax = M.x + M.vx * LATE_LEAD - P.x;
                a.ay = M.y + M.vy * LATE_LEAD - P.y;
            } else {
                a.ax = s.ax;
                a.ay = s.ay;
            }
            return a;
        }
        if (s.kind == 7) {  // 等我进身：这一步起脚、下一步末判定。我下一步末的位置：冲刺中按冲刺速度再走一步（方向定死，很好猜），否则按现在的速度走一步
            const Player& M = g.p[me];
            if (P.st == S_FREE && M.alive && M.st != S_DEAD) {
                i64 nx = M.x + M.vx, ny = M.y + M.vy;
                if (M.st == S_DASH && M.timer > cf.dash_post + 1) {
                    nx += rdiv(M.ax * cf.dash_v, 1000);
                    ny += rdiv(M.ay * cf.dash_v, 1000);
                }
                const i64 reach = (g.d[s.who].st == D_HAND ? cf.slash_reach : cf.kick_reach) - 60;
                const i64 kx = nx - (P.x + P.vx), ky = ny - (P.y + P.vy);
                if (kx * kx + ky * ky <= ipow2(reach)) {
                    a.act = A_MELEE;
                    a.ax = nx - P.x;
                    a.ay = ny - P.y;
                }
            }
            return a;
        }
        if (s.kind == 4) {
            if (i == 0 && !s.dashing) {
                a.act = A_DASH;
                a.ax = s.ax;
                a.ay = s.ay;
                return a;
            }
            if (P.st == S_DASH && P.timer > cf.dash_post && P.timer <= cf.dash_t + cf.dash_post) {
                const Player& M = g.p[me];
                // 这一步起脚、下一步末判定：他下一步还会顺着冲刺方向滑出去（还剩冲刺移动步就是 750），按那时的位置算够不够得着（p107）
                const i64 extra = P.timer > cf.dash_post + 1 ? cf.dash_v : 0;
                const i64 kx = P.x + rdiv(P.ax * extra, 1000) - (M.x + M.vx), ky = P.y + rdiv(P.ay * extra, 1000) - (M.y + M.vy);
                if (kx * kx + ky * ky <= ipow2(cf.kick_reach - 60)) {
                    a.act = A_MELEE;
                    a.ax = M.x + M.vx - P.x;
                    a.ay = M.y + M.vy - P.y;
                }
            }
        }
        return a;
    }

    // 我在推演里的后续走法：有敌方的镖要飞到身边，就往垂直于镖路、离镖路远的那一侧躲；否则继续朝 (mvx,mvy)
    Action follow_act(const Game& g, i64 mvx, i64 mvy) const {
        const Player& M = g.p[me];
        if (M.st != S_FREE) return mk_move(mvx, mvy);
        if (nav) {  // 默认走法：朝目标走，有镖飞来才躲
            i64 nx = 0, ny = 0;
            if (nav_dir(*nav, M.x, M.y, 4, nx, ny)) {
                // pass
            } else if (standable(*gi, M.x + rdiv(mvx * g.cf.run_v, 1000), M.y + rdiv(mvy * g.cf.run_v, 1000), g.t + 1)) {
                nx = mvx; ny = mvy;  // 距离场在这儿没值：朝候选方向走一步站得住才走，站不住就停（p107：原来一直走，坑边就是自己走进坑）
            }
            const Action a = mk_move(nx, ny);
            const Dart* danger = incoming(g);
            if (!danger) return a;
            return dodge(g, *danger);
        }
        const Dart* danger = incoming(g);
        if (!danger) return mk_move(mvx, mvy);
        return dodge(g, *danger);
    }
    // 接下来几步会飞到我身边的敌方镖（最快到我身边的那把），没有返回空。
    // 判得早：镖 3 步之内能到我身边（离镖的路不到 1 米、而且是朝我这边来的）就算，留出 3 步横跑的余地
    const Dart* incoming(const Game& g) const {
        const Player& M = g.p[me];
        const Dart* best = nullptr;
        int bs = 99;
        for (int k = 0; k < g.n; ++k) {
            if (k == me) continue;  // 自己的镖不伤自己（队友的镖伤人，照算）
            const Dart& D = g.d[k];
            if (D.st == D_RISE) {  // 召回引导中的镖：一起飞就伤人，离它近就是危险
                if (g.p[k].alive && d2(D.x, D.y, M.x, M.y) <= ipow2(1000) && bs > 0) {
                    best = &D;
                    bs = 0;
                }
                continue;
            }
            if (D.st != D_OUT && D.st != D_BACK && D.st != D_CALL) continue;
            i64 ux = 0, uy = 0;
            if (D.st == D_OUT) {
                const i64 spd = dart_step_len(g.cf, D);
                ux = rdiv(D.vx * spd, 1000);
                uy = rdiv(D.vy * spd, 1000);
            } else {
                ux = D.vx;
                uy = D.vy;
            }
            int st;
            if (!ux && !uy) {  // 停在最远点
                if (d2(D.x, D.y, M.x, M.y) > ipow2(900)) continue;
                st = 0;
            } else {
                const i64 ul = ilen(ux, uy);
                const i64 mx = M.x - D.x, my = M.y - D.y;
                const i64 along = (ux * mx + uy * my) / ul;        // 我在镖前进方向上多远
                const i64 lateral = iabs(ux * my - uy * mx) / ul;   // 我离镖的路多远
                if (along <= 0 || lateral > 1000 || along > 950 + 3 * ul) continue;
                st = int((std::max<i64>(0, along - lateral) + ul - 1) / ul);
            }
            if (st < bs) {
                best = &D;
                bs = st;
            }
        }
        return best;
    }
    // 躲一把镖：往垂直于镖路、离镖路远的那一侧走；那边站不住就背离镖
    Action dodge(const Game& g, const Dart& D) const {
        const Player& M = g.p[me];
        i64 ux = 0, uy = 0;
        if (D.st == D_OUT) {
            const i64 spd = dart_step_len(g.cf, D);
            ux = rdiv(D.vx * spd, 1000);
            uy = rdiv(D.vy * spd, 1000);
        } else {
            ux = D.vx;
            uy = D.vy;
        }
        i64 dx = M.x - D.x, dy = M.y - D.y;  // 镖停着不动：背离它
        if (ux || uy) {
            dx = -uy;
            dy = ux;
            i64 cross = ux * (M.y - D.y) - uy * (M.x - D.x);
            // 离镖路不到 350 毫米时分不清在哪一侧：顺着现在的速度那一侧躲（别上一步往左、这一步往右）
            const i64 vm = ux * M.vy - uy * M.vx;
            if (iabs(cross) < ilen(ux, uy) * 350 && vm != 0) cross = vm;
            if (cross < 0) {
                dx = -dx;
                dy = -dy;
            }
        }
        scale_to(dx, dy, 1000, ux, uy);
        const i64 t1 = g.t + 1;
        if (!standable(*gi, M.x + rdiv(ux * g.cf.run_v, 1000), M.y + rdiv(uy * g.cf.run_v, 1000), t1)) {
            const i64 tx = M.x - D.x, ty = M.y - D.y;
            if (tx || ty) scale_to(tx, ty, 1000, ux, uy);
        }
        return mk_move(ux, uy);
    }

    // 只走一步、不算别人的飞镖（镖的路线只是推算，坑和砍是确定的）：这一步本身是不是就会死
    bool step1_dead_nodart(const Game& base, const Action& a0) const {
        Game g = base;
        for (int k = 0; k < g.n; ++k)
            if (k != me && g.d[k].st != D_HAND && g.d[k].st != D_GONE) g.d[k].st = D_GONE;
        Action acts[MAXP];
        for (int k = 0; k < g.n; ++k) acts[k] = cont_act(g.p[k]);
        acts[me] = a0;
        g.step(acts);
        return !g.p[me].alive;
    }
    // 推演：第 0 步我用 a0，之后按 follow_act 躲镖 / 继续走；对手按情景脚本
    Res run(const Game& base, const Action& a0, i64 mvx, i64 mvy, int H, const Scn& s, int follow = 0) const {
        Res r;
        for (int q = 0; q < MAXP; ++q) { r.opx[q] = -1; r.odst[q] = -1; }
        Game g = base;
        if (s.who >= 0) g.p[s.who].unknown = 0;  // 藏在草丛里的对手：情景推演里按正常人处理
        prep(g, s);
        Action acts[MAXP];
        for (int i = 0; i < H; ++i) {
            for (int k = 0; k < g.n; ++k) acts[k] = cont_act(g.p[k]);
            acts[me] = i == 0 ? a0 : ((follow == 1 || (follow == 2 && i < CONT_K)) ? mk_move(mvx, mvy) : follow_act(g, mvx, mvy));
            if (follow == 3 && i == 1 && s.who >= 0 && g.p[me].st == S_FREE && g.p[s.who].alive) {  // 上前一步再近战：第 2 步出手（朝他下一步的位置）
                const Player& P = g.p[me];
                const Player& T = g.p[s.who];
                acts[me] = Action();
                acts[me].act = A_MELEE;
                acts[me].ax = T.x + T.vx - P.x;
                acts[me].ay = T.y + T.vy - P.y;
            }
            if (follow == 1 && i > 0 && s.who >= 0) {  // 冲刺中进入近战距离就接近战
                const Player& P = g.p[me];
                if (P.st == S_DASH && P.timer > g.cf.dash_post && P.timer <= g.cf.dash_t + g.cf.dash_post && d2p(P, g.p[s.who]) <= ipow2(1250)) {
                    acts[me] = Action();
                    acts[me].act = A_MELEE;
                    acts[me].ax = g.p[s.who].x - P.x;
                    acts[me].ay = g.p[s.who].y - P.y;
                }
            }
            if (s.who >= 0) acts[s.who] = script(g, s, i);
            g.step(acts);
            g.over = false;
            const bool meDead = !g.p[me].alive;
            // 对手自己走进坑里不算我的功劳（推演里他只是照旧速度走，真人会停下来）
            const bool opDead = s.who >= 0 && !g.p[s.who].alive && (g.p[s.who].cause != K_FALL || g.p[s.who].killer == me);
            if (meDead) { r.myd = i + 1; r.mycause = g.p[me].cause; }
            if (opDead) r.oppd = i + 1;
            if (s.who >= 0 && g.p[s.who].alive && g.p[s.who].st == S_STUN) r.oppStun = 1;
            if (g.p[me].st == S_STUN) r.mystun = 1;
            {   // 每一步都先记下结束位置（p112：原来在循环末尾才记，中途因为有人出局 / 早停而中断的那一步没记，留在 0）
                r.x = g.p[me].x;
                r.y = g.p[me].y;
                r.dartst = int(g.d[me].st);
                if (r.pick < 0 && base.d[me].st != D_HAND && g.d[me].st == D_HAND) r.pick = i + 1;
                if (s.who >= 0) {
                    r.ox = g.p[s.who].x;
                    r.oy = g.p[s.who].y;
                }
            }
            // 近战 / 冲刺踢没踢中我：后面的和被动情景一样，不用再算；踢中了就接着看滑进不进坑
            if (s.kind == 3 && i >= 2 && !r.mystun) break;
            if (s.kind == 4 && i >= 8 && !r.mystun) break;
            if (s.kind == 7 && !r.mystun && i >= 1) {  // 没在冲、不是朝他走、已经在够得着的地方外面：后面不会再挨这一脚
                const Player& Mn = g.p[me];
                const Player& Pn = g.p[s.who];
                const bool rushing = Mn.st == S_DASH && Mn.timer > g.cf.dash_post;
                const bool closing = Mn.vx * (Pn.x - Mn.x) + Mn.vy * (Pn.y - Mn.y) > 0;
                if (!rushing && !closing && d2p(Mn, Pn) > ipow2(g.cf.kick_reach + 2 * g.cf.run_v)) break;
            }
            if (meDead || opDead) break;
            // 情景里那把镖已经伤不到我了（落地 / 被接住 / 剩下的步数里飞不到我这儿）：后面的不用算
            if (s.who >= 0 && (s.kind == 1 || s.kind == 2 || s.kind == 5 || (s.kind == 6 && i > s.delay + 1)) && i + 1 < H) {
                const Dart& D = g.d[s.who];
                if (D.st == D_GONE || D.st == D_GROUND) break;
                if (i >= 2 && D.st == D_HAND) break;
                const i64 reach = (H - 1 - i) * (950 + g.cf.run_v) + 800;
                if (d2(D.x, D.y, g.p[me].x, g.p[me].y) > reach * reach) break;
            }
        }
        // 结束时各人的位置、我离最近的敌方镖多远（死了也一样记：死得越晚、离镖越远越好）
        {
            i64 dm = -1;
            for (int q = 0; q < g.n; ++q) {
                if (q == me) continue;
                if (g.p[q].alive && !g.p[q].unknown) {
                    r.opx[q] = g.p[q].x;
                    r.opy[q] = g.p[q].y;
                    r.odst[q] = int(g.d[q].st);
                }
                const Dart& Q = g.d[q];
                if (q != me && g.p[q].alive && (Q.st == D_OUT || Q.st == D_BACK || Q.st == D_CALL || Q.st == D_RISE)) {
                    const i64 dd = d2(Q.x, Q.y, g.p[me].x, g.p[me].y);
                    if (dm < 0 || dd < dm) dm = dd;
                }
            }
            r.dmin = dm < 0 ? -1 : isqrt(dm);
        }
        return r;
    }
};

// ------------------------------------------------------------------ 选手
struct Bot {
    Nav nav;
    Sim sim;
    struct Frame {
        i64 t = -1;
        Player me;
        Dart md;
        Action a;
    };
    Frame fr[64];
    Player lastMe;
    Dart lastDart;
    Action lastAct;
    i64 lastT = -1;
    int dbgTE[5] = {0, 0, 0, 0, 0};  // 最近一次出手评估（调试用）
    int dbgTe = 0;
    bool dashRisk = false;  // 目标能冲过来踢我（见 decide）
    bool stillPen = false;  // 拿着镖的对手就在跟前：别站着不动（见 decide、p84）
    i64 collK = 0;         // 大于 0：脚下这块地 LIFE_NEAR 步内要塌，往塌得晚的地上走（见 eval_passive）
    i64 fleeK = 0;         // 大于 0：到安全格的时间很紧，朝安全格走的进度分另按这个权重加（见 eval_passive、p103）
    int life0 = 0;         // 我脚下这块地的余寿 = min(塌陷步 - 现在, LIFE_NEAR)
    bool armedFree[MAXP] = {};  // 这个对手拿着镖、马上能扔
    bool pasvQ[MAXP] = {};     // 这个对手拿着镖但一直站着、很久没动手：不和他保持距离，贴上去打（p104）
    i64 soonR[MAXP] = {};      // 他还没拿到镖、但马上拿到：空手的我离他这么近就是靶子（0 = 不管）
    bool threwMove = false;  // 上一步我出了手：出手前这一步照当时的方向走（见 decide）
    i64 expK = 0;         // 大于 0：被动情景里离拿着镖的对手太近要扣分（见 decide）
    i64 hidK = 0, hidR = 0, hidX = 0, hidY = 0;  // 对手藏在草丛里拿着镖：离他够得着的草格 (hidX,hidY) 不到 hidR 毫米，每毫米扣 hidK 分
    i64 seenX[MAXP] = {}, seenY[MAXP] = {};
    Player seenP[MAXP];   // 最后一次看到时的状态
    Dart seenD[MAXP];     // 最后一次看到时他的镖
    i64 seenT[MAXP];      // 最后一次看到是哪一步（-1 = 从没看到）
    i64 hideT[MAXP];      // 哪一步开始看不见的
    i64 agroT[MAXP] = {};  // 他最近一次出手 / 挥砍 / 冲刺 / 镖离手是哪一步（按观察的时间）
    int stillN[MAXP] = {};  // 连着多少次观察他都是站着不动（速度 < 30）；看不见就清零
    i64 probeT[MAXP] = {};  // 上一次对他试探是哪一步
    bool probed[MAXP] = {};  // 对他试探过没有
    int recallHold = -1;    // 从哪一步开始为了等安全时机没召回（-1 = 没在等）
    int actN[MAXP] = {};    // 看到他出手 / 挥砍 / 冲刺 / 镖离手过多少次（0 = 从没出过手）
    int walkN[MAXP] = {};    // 他连着多少次观察朝同一个方向走
    i64 pVx[MAXP] = {}, pVy[MAXP] = {};  // 上一次看到他时的速度
    bool sniper[MAXP] = {}; // 我朝他扔过试探、40 步后他还活着：他会躲。这种人不靠近，照常防他出手
    // 对手看不见但最近看到过（藏在草丛里）：照样要防他
    bool hiddenKnown(const Game& g, int k, i64 t) const {
        if (!g.p[k].unknown) return false;
        if (seenT[k] < 0 || !seenP[k].alive) return false;
        const i64 dt = t - seenT[k];
        if (dt <= 20) return true;
        return g.d[k].st == D_HAND;  // 藏了很久但镖还在手里：多半是在等我靠近（蹲多久都防，p106）
    }
    bool usable(const Game& g, int k, i64 t) const { return !g.p[k].unknown || hiddenKnown(g, k, t); }
    // 回程镖从停稳起第 j 步末一共飞了多远（每步 150、230、310…最多 900）
    static i64 ret_cum(int j) {
        static const i64 c[14] = {0, 150, 380, 690, 1080, 1550, 2100, 2730, 3440, 4230, 5100, 6000, 6900, 7800};
        return c[std::min<int>(std::max<int>(j, 0), 13)];
    }
    static int ret_steps(i64 d) {
        int j = 1;
        while (j < 13 && ret_cum(j) < d) ++j;
        return j;
    }
    // 对手 k 多少步之后能扔镖（镖在手、人能动手）；估不准就往多了算，上限 60
    int steps_to_armed(const Game& g, int k) const {
        const Config& cf = gi->cfg;
        const Player& P = g.p[k];
        const Dart& D = g.d[k];
        const int busy = (P.st == S_FREE || P.unknown) ? 0 : int(std::max<i64>(P.timer, 1));
        const i64 dp = std::max<i64>(0, ilen(D.x - P.x, D.y - P.y) - 500);  // 接镖半径 600
        // 她能跑：按她迎着镖跑过去接算（镖 900 + 人 250 → 距离 × 3/4），还能冲刺就 × ARM_DASH/4
        const i64 dpw = (P.st == S_FREE || P.unknown) ? dp * (P.cd <= cf.delay ? ARM_DASH : ARM_RUN) / 4 : dp;
        switch (D.st) {
            case D_HAND: return busy;
            case D_BACK: return busy + int(std::max<i64>(0, cf.dart_hang - D.age)) + ret_steps(dpw);
            case D_CALL: return busy + ret_steps(dpw);
            case D_RISE: return int(std::max<i64>(P.timer, 0)) + ret_steps(dp);
            case D_OUT: {
                const i64 spd = std::max<i64>(200, dart_step_len(cf, D));
                const int outn = int(D.left / std::max<i64>(150, spd - 50)) + 1;
                const i64 ul = std::max<i64>(1, ilen(D.vx, D.vy));
                const i64 fx = D.x + rdiv(D.vx * D.left, ul), fy = D.y + rdiv(D.vy * D.left, ul);
                return busy + outn + int(cf.dart_hang) + ret_steps(std::max<i64>(0, ilen(fx - P.x, fy - P.y) - 500));
            }
            case D_GROUND: return busy + int(std::min<i64>(dp / std::max<i64>(1, cf.run_v) + 2, (cf.recall ? cf.recall_pre : 60) + ret_steps(dp)));
            default: return 60;
        }
    }
    // 看不见的对手最远可能挪到离"最后看见的位置"多远（他一直在全速跑）
    i64 hideReach(int k, i64 t) const { return std::min<i64>(3000, 250 * std::max<i64>(0, t - seenT[k]) + 400); }
    u64 rs = 0x9E3779B97F4A7C15ULL;
    std::chrono::steady_clock::time_point w0;  // 这一步开始决策的时刻
    const GameInfo* gi = nullptr;

    void init(const GameInfo& g) {
        gi = &g;
        sim.gi = &g;
        sim.nav = &nav;
        for (int k = 0; k < MAXP; ++k) seenT[k] = -1;
        nav.init(g);
        rs = 0x2545F4914F6CDD1DULL ^ u64(g.spx[g.seat] * 1000003 + g.spy[g.seat] * 7919 + g.seat * 31);
    }
    u64 rnd() {
        rs ^= rs << 13;
        rs ^= rs >> 7;
        rs ^= rs << 17;
        return rs;
    }
    // 这一步已经用了多少微秒（墙钟）。不用 thread_cpu_100ns()：本机上它 15.6 毫秒才跳一次，等于量不出东西
    bool time_up(i64 lim) const { return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - w0).count() > lim; }

    // ------------------------------------------------------------ 信念：把延迟的观察推到现在
    struct Bel {
        Game g;
        Player pAt[MAXP][8];
        Dart dAt[MAXP][8];
        i64 tb = 0;
    };
    void belief(const Obs& o, Bel& B) {
        const Config& cf = gi->cfg;
        const int me = o.seat, n = o.n;
        const i64 t = o.t, D = cf.delay;
        const i64 tb = std::max<i64>(0, t - D);
        B.tb = tb;
        Game& g = B.g;
        g = Game(*gi, o);
        g.t = tb;
        const Frame& F = fr[tb & 63];
        if (F.t == tb) {
            g.p[me] = F.me;
            g.d[me] = F.md;
        }
        g.p[me].px = g.p[me].x;
        g.p[me].py = g.p[me].y;
        for (int k = 0; k < n; ++k) {
            if (k == me || !o.p[k].alive) continue;
            if (o.p[k].vis) {
                seenX[k] = o.p[k].x;
                seenY[k] = o.p[k].y;
                seenP[k] = o.p[k];
                seenD[k] = o.d[k];
                seenT[k] = tb;  // 这份观察对应的时间
                stillN[k] = ilen(o.p[k].vx, o.p[k].vy) < 30 ? stillN[k] + 1 : 0;
                if (ilen(o.p[k].vx, o.p[k].vy) >= WALK_V) {
                    const i64 dot = pVx[k] * o.p[k].vx + pVy[k] * o.p[k].vy, crs = iabs(pVx[k] * o.p[k].vy - pVy[k] * o.p[k].vx);
                    walkN[k] = (walkN[k] > 0 && ilen(pVx[k], pVy[k]) >= WALK_V && dot > 0 && crs * 1000 <= WALK_TAN * dot) ? walkN[k] + 1 : 1;
                } else walkN[k] = 0;
                pVx[k] = o.p[k].vx;
                pVy[k] = o.p[k].vy;
                if (o.p[k].st == S_THROW || o.p[k].st == S_THROWN || o.p[k].st == S_SLASH || o.p[k].st == S_SLASHED ||
                    o.p[k].st == S_KICK || o.p[k].st == S_KICKED || o.p[k].st == S_DASH || (o.d[k].st != D_HAND && o.d[k].st != D_GONE)) {
                    agroT[k] = tb;
                    ++actN[k];
                }
            } else {
                stillN[k] = 0;
                walkN[k] = 0;
                agroT[k] = o.t;  // 看不见的时候他干了什么不知道：重新数
                // 看不见（在草丛里）：位置、状态、镖都用最后一次看到的；unknown 保留，推演里他不动
                const i64 al = g.p[k].alive, un = g.p[k].unknown;
                g.p[k] = seenP[k];
                g.d[k] = seenD[k];
                g.p[k].alive = al;
                g.p[k].unknown = un;
                g.p[k].x = seenX[k];
                g.p[k].y = seenY[k];
            }
            g.p[k].px = g.p[k].x;
            g.p[k].py = g.p[k].y;
        }
        for (int k = 0; k < n; ++k) {
            B.pAt[k][0] = g.p[k];
            B.dAt[k][0] = g.d[k];
        }
        Action acts[MAXP];
        for (i64 s = tb; s < t; ++s) {
            // 自由身的对手：先照看到的速度走 DAMP_K 步，之后当作停下（她乱走，直推 4 步偏得更远）
            for (int k = 0; k < n; ++k) acts[k] = (k != me && g.p[k].st == S_FREE && s - tb >= DAMP_K) ? Action() : cont_act(g.p[k]);
            const Frame& Fs = fr[s & 63];
            acts[me] = (Fs.t == s) ? Fs.a : Action();
            g.step(acts);
            g.over = false;
            const int j = int(s - tb) + 1;
            for (int k = 0; k < n; ++k) {
                B.pAt[k][j] = g.p[k];
                B.dAt[k][j] = g.d[k];
            }
        }
        g.p[me] = o.me();
        g.p[me].px = g.p[me].x;
        g.p[me].py = g.p[me].y;
        g.p[me].unknown = 0;
        g.d[me] = o.my_dart();
        for (int k = 0; k < n; ++k) {
            if (k == me) continue;
            if (o.p[k].alive && !g.p[k].alive) {
                g.p[k].alive = 1;
                g.p[k].st = S_FREE;
                g.p[k].timer = 0;
            }
            if (!o.p[k].alive) g.p[k].alive = 0;
        }
        g.over = false;
    }

    // 藏在草丛里的对手 k：他够得着、朝我这边最近的草格（从最后看见的位置朝我走，碰到草就算）；没有返回 false
    bool hiddenNear(const Game& g, int k, i64 t, i64& nx, i64& ny) const {
        const Config& cf = gi->cfg;
        const Map& M0 = gi->M();
        const Player& P = g.p[k];
        const Player& M = g.p[gi->seat];
        const i64 ex = M.x - P.x, ey = M.y - P.y, el = ilen(ex, ey);
        const i64 rh = hideReach(k, t);
        if (el <= 2700 || rh <= 0) return false;
        i64 rr = std::min(rh, el - 2700);  // 离我 2.5 米以内我就看得见他了
        for (int q = 0; q < 12 && rr > 0; ++q, rr -= 200) {
            nx = P.x + rdiv(ex * rr, el);
            ny = P.y + rdiv(ey * rr, el);
            if (cell_of_point(cf, M0, nx, ny, std::max<i64>(0, t - cf.delay)) == C_GRASS) return true;
        }
        return false;
    }

    // 从 (fx,fy) 出的镖（第 t+1 步末出手）打以 (vx,vy) 移动的 (tx,ty)：off = 目标参考位置距出手步之间隔几步
    bool aim_lead(i64 fx, i64 fy, i64 tx, i64 ty, i64 vx, i64 vy, i64 off, i64& ax, i64& ay) const {
        static const i64 cum[12] = {900, 1750, 2550, 3300, 4000, 4650, 5250, 5800, 6300, 6750, 7150, 7200};
        ax = tx - fx;
        ay = ty - fy;
        if (vx == 0 && vy == 0) return true;
        const i64 maxlead = gi->cfg.delay + 1;  // 对手看到我起手后就不会照原样走，预判最多到它能反应的那一刻
        for (int j = 0; j < 12; ++j) {
            const i64 lead = std::min(off + 1 + j, maxlead);
            const i64 px = tx + vx * lead, py = ty + vy * lead;
            if (ilen(px - fx, py - fy) <= cum[j]) {
                ax = px - fx;
                ay = py - fy;
                return true;
            }
        }
        return false;
    }

    // 情景的紧急程度（大的先算）：挨着的近战最急，然后是真在飞的镖、看不见的那几步里出的镖、现在扔、回程镖最坏情况、冲刺踢
    static i64 urg(const Scn& s) {
        if (s.kind == 1) return s.w + (s.newdart ? 30 : 40);
        if (s.kind == 6) return s.w + 15;
        if (s.kind == 3) return s.w >= 100 ? 160 : s.w;
        if (s.kind == 4) return s.w + 5;
        if (s.kind == 7) return s.w + 3;
        return s.w;
    }

    // ------------------------------------------------------------ 威胁情景
    void gen_scn(const Obs& o, const Bel& B, std::vector<Scn>& out) const {
        const Game& g = B.g;
        const Config& cf = gi->cfg;
        const int me = o.seat, n = o.n;
        const i64 t = o.t, D = cf.delay, tb = B.tb;
        const Player& M = g.p[me];
        const Map& M0 = gi->M();
        Scn pas;
        pas.who = -1;
        out.push_back(pas);
        std::vector<std::pair<i64, int>> en;
        for (int k = 0; k < n; ++k) {
            if (k == me || !g.p[k].alive || !usable(g, k, t) || is_mate(*gi, k)) continue;
            en.push_back({d2p(g.p[k], M), k});
        }
        std::sort(en.begin(), en.end());
        for (size_t e = 0; e < en.size(); ++e) {
            const int k = en[e].second;
            const Player& P = g.p[k];
            const Dart& Dk = g.d[k];
            const i64 dd = en[e].first;
            const i64 ddD = d2(Dk.x, Dk.y, M.x, M.y);  // 镖自己离我多远（在飞的镖按这个算）
            const i64 ddF = std::min(dd, ddD);
            // 看不见（草丛里）而且镖在手里：他其实一直在走。N = 他够得着、离我最近、还藏在草里的位置
            bool hasN = false;
            i64 nx0 = 0, ny0 = 0;
            if (P.unknown && Dk.st == D_HAND) {
                const i64 ex = M.x - P.x, ey = M.y - P.y, el = ilen(ex, ey);
                const i64 rh = hideReach(k, t);
                if (el > 2700 && rh > 0) {
                    i64 rr = std::min(rh, el - 2700);  // 离我 2.5 米以内我就看得见他了
                    for (int q = 0; q < 12 && rr > 0; ++q, rr -= 200) {
                        nx0 = P.x + rdiv(ex * rr, el);
                        ny0 = P.y + rdiv(ey * rr, el);
                        if (cell_of_point(cf, M0, nx0, ny0, tb) == C_GRASS) {
                            hasN = true;
                            break;
                        }
                    }
                }
            }
            {  // 不只算最近两个对手：四人局里远处两个人对扔，流镖也会经过我。情景太多时按紧急程度截断（见 decide）
                // 已在飞的去程镖：出手点有约 ±250 的不确定
                if (Dk.st == D_OUT && Dk.age >= 1 && ddF < 81000000LL) {
                    for (int sg = -1; sg <= 1; sg += 2) {
                        Scn s;
                        s.who = k;
                        s.kind = 1;
                        s.ox = -sg * Dk.vy / 4;
                        s.oy = sg * Dk.vx / 4;
                        s.w = 60;
                        out.push_back(s);
                    }
                }
                // 回程 / 召回飞行中的镖：主人这 4 步怎么走不知道，路线有偏差
                // 回程 / 召回飞行中的镖：主人这 4 步怎么走不知道，路线有偏差；
                // 停在最远点（还没速度）的镖马上会朝主人飞回，方向按"指向主人"算
                if ((Dk.st == D_BACK || Dk.st == D_CALL) && ddF < 64000000LL) {
                    i64 ux = Dk.vx, uy = Dk.vy;
                    if (!ux && !uy) {
                        ux = P.x - Dk.x;
                        uy = P.y - Dk.y;
                    }
                    if (ux || uy) {
                        scale_to(ux, uy, 1000, ux, uy);
                        for (int sg = -1; sg <= 1; sg += 2) {
                            Scn s;
                            s.who = k;
                            s.kind = 1;
                            s.ox = -sg * uy * 2 / 5;
                            s.oy = sg * ux * 2 / 5;
                            s.w = 50;
                            out.push_back(s);
                        }
                    }
                }
                // 最坏情况：主人这 4 步里往旁边挪（跑最多 1 米，可能冲刺过就 2.5 米），把回程镖"带"到我身上。
                // 把主人放到"镖 → 我"这条射线上他够得着的位置，镖就一直朝我飞
                if ((Dk.st == D_BACK || Dk.st == D_CALL) && (Dk.vx || Dk.vy) && ddF < 81000000LL) {
                    const i64 dm = ilen(M.x - Dk.x, M.y - Dk.y), od = ilen(P.x - Dk.x, P.y - Dk.y);
                    if (dm > 700 && od > 0) {
                        i64 shift = 300;
                        if (P.st == S_FREE) shift = P.cd <= 0 ? 2500 : 1000;
                        const i64 tx = Dk.x + rdiv((M.x - Dk.x) * od, dm), ty = Dk.y + rdiv((M.y - Dk.y) * od, dm);
                        i64 sx = tx - P.x, sy = ty - P.y;
                        const i64 sl = ilen(sx, sy);
                        if (sl > shift) {
                            sx = rdiv(sx * shift, sl);
                            sy = rdiv(sy * shift, sl);
                        }
                        Scn s;
                        s.who = k;
                        s.kind = 5;
                        s.px = P.x + sx;
                        s.py = P.y + sy;
                        s.w = 45;
                        out.push_back(s);
                    }
                }
                // 召回引导中（还没起飞）的镖：引擎会按正确的时间让它起飞，多看几步
                if (Dk.st == D_RISE && P.st == S_RECALL && dd < 64000000LL) {
                    Scn s;
                    s.who = k;
                    s.kind = 1;
                    s.w = 90;
                    out.push_back(s);
                }
                // 地上 / 悬停的镖主人正在召回：它马上会朝主人飞过去，路过谁谁出局
                if ((Dk.st == D_GROUND || (Dk.st == D_CALL && !Dk.vx && !Dk.vy)) && P.st == S_RECALL && dd < 64000000LL) {
                    i64 ux = 0, uy = 0;
                    scale_to(P.x - Dk.x, P.y - Dk.y, 1000, ux, uy);
                    for (int v = 0; v < 2; ++v) {
                        Scn s;
                        s.who = k;
                        s.kind = 1;
                        s.newdart = true;
                        s.launch = int(t);
                        s.px = Dk.x;
                        s.py = Dk.y;
                        i64 nx = ux + (v ? uy / 4 : -uy / 4), ny = uy + (v ? -ux / 4 : ux / 4);
                        scale_to(nx, ny, 1000, s.ax, s.ay);
                        s.left = std::max<i64>(0, ilen(P.x - Dk.x, P.y - Dk.y) - 120);
                        s.w = 90;
                        out.push_back(s);
                    }
                }
            }
            // 他看得见、拿着镖、很久没出手也没挥砍 / 冲刺、而且一直站着不动：多半根本不出手。
            // 不给他造"可能出手"的情景（现在就扔 / 看不见的几步里已经出手 / 一能动就扔 / 冲刺接近战），
            // 不然我没法靠近、试探的镖在推演里也总是"他同时扔过来、我先死"。在飞的镖、贴身的近战照旧防
            const bool pasv = !P.unknown && !sniper[k] && stillN[k] >= STAND_T && o.t - agroT[k] >= PROBE_T;
            if (dd < ipow2(cf.range + 1800) && !pasv) {
                // 看不见的几步里已经出的镖。出手点取两种：照旧速度推到的位置，和"看见的那一步之后就停下"的位置
                // （对手一减速，前者能偏出一米，镖其实比我想的早一步到）
                for (int pos = 0; pos < (P.unknown ? 1 : 2); ++pos) {  // 看不见的对手只有『最后看见的位置』一个出手点
                    for (i64 s = tb; s < t; ++s) {  // 第 tb 步的动作也在快照之后，同样看不见
                        const int j = int(s - tb);
                        if (B.pAt[k][j].st != S_FREE || B.dAt[k][j].st != D_HAND) continue;
                        const i64 seen = std::max<i64>(0, s - D);
                        const Frame& F = fr[seen & 63];
                        if (F.t != seen) continue;
                        const int j2 = std::min(j + 2, int(t - tb));  // 最后填上的是第 D 格
                        i64 rx = B.pAt[k][j].x + (B.pAt[k][j2].x - B.pAt[k][j].x) / 2;
                        i64 ry = B.pAt[k][j].y + (B.pAt[k][j2].y - B.pAt[k][j].y) / 2;
                        if (pos == 1) {
                            const i64 ox = o.p[k].vis ? o.p[k].x : seenX[k], oy = o.p[k].vis ? o.p[k].y : seenY[k];
                            if (d2(rx, ry, ox, oy) < ipow2(350)) continue;
                            rx = ox;
                            ry = oy;
                        }
                        if (d2(rx, ry, M.x, M.y) > ipow2(cf.range + 1800)) continue;
                        if (wall_between(M0, rx, ry, F.me.x, F.me.y)) continue;
                        for (int v = 0; v < 2; ++v) {
                            Scn sc;
                            sc.who = k;
                            sc.kind = 1;
                            sc.newdart = true;
                            sc.launch = int(s);
                            if (v == 0) {
                                if (!aim_lead(rx, ry, F.me.x, F.me.y, F.me.vx, F.me.vy, s - seen, sc.ax, sc.ay)) continue;
                            } else {
                                sc.ax = F.me.x - rx;
                                sc.ay = F.me.y - ry;
                            }
                            i64 ux = 0, uy = 0;
                            scale_to(sc.ax, sc.ay, 1000, ux, uy);
                            const int flew = int(t - s - 2);
                            if (flew >= 1) {  // 已经飞了 flew 步：每步 900、850、800… 越飞越慢
                                static const i64 fcum[12] = {900, 1750, 2550, 3300, 4000, 4650, 5250, 5800, 6300, 6750, 7150, 7200};
                                const i64 fd = fcum[std::min<int>(flew, 12) - 1];
                                sc.px = rx + rdiv(ux * fd, 1000);
                                sc.py = ry + rdiv(uy * fd, 1000);
                                sc.age = flew;
                                sc.left = cf.range - fd;
                                sc.ox = P.x - P.vx * flew / 2;  // 出手后他是半速走的，往回退一点
                                sc.oy = P.y - P.vy * flew / 2;
                            } else {
                                sc.px = rx;
                                sc.py = ry;
                                sc.age = 0;
                                sc.left = cf.range;
                            }
                            sc.ax = ux;
                            sc.ay = uy;
                            sc.w = (pos == 0 ? 100 : 60) / (P.unknown ? 2 : 1);  // 看不见的对手多半已经不在那儿了
                            out.push_back(sc);
                        }
                    }
                }
                // 从 N 出手的三种镖：0 = 最早可能已经出手的那一步，1 = 最晚，2 = 现在才出手
                if (hasN && d2(nx0, ny0, M.x, M.y) < ipow2(cf.range + 1200) && !wall_between(M0, nx0, ny0, M.x, M.y)) {
                    for (int v = 0; v < 3; ++v) {
                        Scn sc;
                        sc.who = k;
                        sc.kind = v == 2 ? 2 : 1;
                        sc.w = 50;
                        sc.moved = true;
                        sc.mx = nx0;
                        sc.my = ny0;
                        const i64 s = v == 0 ? tb + 1 : t - 1;
                        if (!aim_lead(nx0, ny0, M.x, M.y, M.vx, M.vy, v == 2 ? 0 : D, sc.ax, sc.ay)) continue;
                        if (v < 2) {
                            if (s >= t) continue;
                            sc.newdart = true;
                            sc.launch = int(s);
                            i64 ux = 0, uy = 0;
                            scale_to(sc.ax, sc.ay, 1000, ux, uy);
                            sc.ox = nx0;
                            sc.oy = ny0;
                            if (t - s - 2 >= 1) {
                                sc.px = nx0 + rdiv(ux * 900, 1000);
                                sc.py = ny0 + rdiv(uy * 900, 1000);
                                sc.age = 1;
                                sc.left = cf.range - 900;
                            } else {
                                sc.px = nx0;
                                sc.py = ny0;
                                sc.age = 0;
                                sc.left = cf.range;
                            }
                            sc.ax = ux;
                            sc.ay = uy;
                        }
                        out.push_back(sc);
                    }
                }
                // 现在就扔
                if (P.st == S_FREE && Dk.st == D_HAND && dd < ipow2(cf.range + 1200) && !wall_between(M0, P.x, P.y, M.x, M.y)) {
                    Scn sc;
                    sc.who = k;
                    sc.kind = 2;
                    sc.w = P.unknown ? 35 : 70;
                    aim_lead(P.x, P.y, M.x, M.y, M.vx, M.vy, 0, sc.ax, sc.ay);
                    out.push_back(sc);
                }
            }
            // 拿着镖、现在动不了（冲刺 / 硬直 / 晕）：一能动就扔。我这时候近战、扔镖，收势没完她的镖就到了
            if (!pasv && P.st != S_FREE && P.st != S_RECALL && P.st != S_DEAD && Dk.st == D_HAND && dd < ipow2(cf.range + 1200) &&
                !wall_between(M0, P.x, P.y, M.x, M.y)) {
                Scn sc;
                sc.who = k;
                sc.kind = 6;
                sc.delay = int(std::max<i64>(P.timer, 1));
                sc.w = P.unknown ? 20 : LATE_W;
                out.push_back(sc);
            }
            // 现在就近战
            if (P.st == S_FREE && dd < ipow2(cf.slash_reach + 350)) {
                Scn sc;
                sc.who = k;
                sc.kind = 3;
                sc.ax = M.x + M.vx - P.x;
                sc.ay = M.y + M.vy - P.y;
                sc.w = Dk.st == D_HAND ? 100 : 40;
                out.push_back(sc);
            }
            // 等我进身再出手（p114）：他自由身、我够近。我冲过去踢 / 砍的那一下还没到，他先起脚
            if (P.st == S_FREE && !pasv && dd < ipow2(WAIT_R) && !wall_between(M0, P.x, P.y, M.x, M.y)) {
                Scn sc;
                sc.who = k;
                sc.kind = 7;
                sc.w = Dk.st == D_HAND ? 100 : WAIT_W;
                out.push_back(sc);
            }
            // 冲刺接近战
            const bool toward = P.vx * (M.x - P.x) + P.vy * (M.y - P.y) > 0;  // 在冲、而且是大致朝我冲（p108）
            if (!pasv && ((P.st == S_FREE && P.cd == 0) || (P.st == S_DASH && toward)) && dd < ipow2(5200)) {
                Scn sc;
                sc.who = k;
                sc.kind = 4;
                sc.dashing = P.st == S_DASH;
                sc.ax = M.x - P.x;
                sc.ay = M.y - P.y;
                sc.w = Dk.st == D_HAND ? 80 : 30;
                out.push_back(sc);
            }
        }
    }

    static Action mk_act(i64 dx, i64 dy, int act, i64 ax, i64 ay) {
        Action a = mk_move(dx, dy);
        a.act = act;
        a.ax = ax;
        a.ay = ay;
        return a;
    }
    // ------------------------------------------------------------ 扔镖评估：模拟对手的每种应对
    struct TE {
        int hit = 0, nopt = 0;
        int standHit = 0;    // 『不动的两种应对』里被打中的种数（试探镖要求 2）
        bool blocked = false, counterRisk = false, clash = false, counterHit = false;
        bool clashNear = false;  // 对扔相撞、落点离他近：他马上捡回镖，我的镖躺在她脚边
        bool trunc = false;  // 没算完就没时间了（这样的结果不能用）
    };
    // 对手在"我扔镖"推演里的应对脚本（第 0..7 号：闪 6 种、挡、对扔）。rearm = 她的镖在回程 / 召回途中：
    // 推演里她自己会接住，接住之后照样能挡 / 对扔
    Action def_act(const Game& g, int k, int i, int opt, i64 ux, i64 uy, i64 cax, i64 cay, bool rearm) const {
        const Player& P = g.p[k];
        const Config& cf = g.cf;
        Action a = cont_act(P);
        const int me0 = sim.me;
        // 对扔：手里已经有镖就同时扔；回程镖到手、能动手的那一步马上朝我现在的位置扔
        if (opt == 7 && P.st == S_FREE && g.d[k].st == D_HAND && (i == 0 || rearm))
            return mk_act(a.mx, a.my, A_THROW, i == 0 ? cax : g.p[me0].x - P.x, i == 0 ? cay : g.p[me0].y - P.y);
        if (i < int(cf.delay) || P.st != S_FREE) return a;
        const int me = sim.me;
        if (opt == 6) {  // 挡镖：回程 / 召回飞行中的镖再飞一步就到手，也算马上能挡（引擎会照实判挡没挡下）
            const bool willHold = g.d[k].st == D_HAND ||
                                  ((g.d[k].st == D_BACK || g.d[k].st == D_CALL) && d2(g.d[k].x, g.d[k].y, P.x, P.y) < ipow2(2 * 900 + cf.catch_r));
            if (!willHold) return a;
            const Dart& D = g.d[me];
            if (D.st != D_OUT) return a;
            const i64 spd = dart_step_len(cf, D);
            const i64 nx = D.x + rdiv(D.vx * spd, 1000), ny = D.y + rdiv(D.vy * spd, 1000);
            if (d2(nx, ny, P.x, P.y) <= ipow2(cf.slash_reach - 60)) return mk_act(a.mx, a.my, A_MELEE, nx - P.x, ny - P.y);
            return a;
        }
        switch (opt) {
            case 0: return mk_move(-uy, ux);
            case 1: return mk_move(uy, -ux);
            case 2: return mk_move(g.p[me].x - P.x, g.p[me].y - P.y);
            case 3: return mk_move(P.x - g.p[me].x, P.y - g.p[me].y);
            case 4: return Action();
            default: return a;
        }
    }
    TE eval_throw(const Game& base, int k, i64 ax, i64 ay, i64 mvx, i64 mvy) const {
        TE te;
        const int me = sim.me;
        const Player& P = base.p[k];
        const bool armed = base.d[k].st == D_HAND;
        const bool rearm = base.d[k].st == D_BACK || base.d[k].st == D_CALL || base.d[k].st == D_RISE;
        i64 ux = 0, uy = 0;
        scale_to(ax, ay, 1000, ux, uy);
        i64 cax = base.p[me].x - P.x, cay = base.p[me].y - P.y;
        aim_lead(P.x, P.y, base.p[me].x, base.p[me].y, base.p[me].vx, base.p[me].vy, 0, cax, cay);
        for (int opt = 0; opt < 8; ++opt) {
            if ((opt == 6 || opt == 7) && !armed && !rearm) continue;
            if (opt == 7 && P.st != S_FREE) continue;
            if (time_up(T_ACT_END)) { te.trunc = true; break; }
            Game g = base;
            const Action a0 = mk_act(mvx, mvy, A_THROW, ax, ay);
            Action acts[MAXP];
            int hit = 0, myd = 0;
            for (int i = 0; i < 16; ++i) {
                for (int q = 0; q < g.n; ++q) acts[q] = cont_act(g.p[q]);
                acts[me] = i == 0 ? a0 : (opt == 7 ? Action() : mk_move(mvx, mvy));
                acts[k] = def_act(g, k, i, opt, ux, uy, cax, cay, rearm);
                g.step(acts);
                g.over = false;
                // 对手躲的时候自己掉坑不算我打中（真人会在坑边停下，再想别的办法）
                if (!g.p[k].alive && (g.p[k].cause != K_FALL || g.p[k].killer == me)) hit = 1;
                if (!g.p[me].alive) myd = 1;
#ifdef DBG
                if (hit && dbgTe)
                    std::cerr << "     te opt" << opt << " i" << i << " cause" << g.p[k].cause << " killer" << g.p[k].killer << " P(" << g.p[k].px << "," << g.p[k].py << ") st" << g.p[k].st << " Dme" << g.d[me].st << "(" << g.d[me].x << "," << g.d[me].y
                              << ") act(mx" << acts[k].mx << ",my" << acts[k].my << ")\n";
#endif
                if (hit || myd) break;
            }
            if (opt <= 5) {
                ++te.nopt;
                if (hit) ++te.hit;
                if (hit && opt >= 4) ++te.standHit;
            } else if (opt == 6) {
                if (!hit && g.d[me].st == D_GROUND) te.blocked = true;
            } else {
                if (myd && !hit) te.counterRisk = true;
                if (hit && !myd) te.counterHit = true;
                if (!myd && !hit && g.d[me].st == D_GROUND && g.d[k].st == D_GROUND) {
                    te.clash = true;
                    if (ilen(g.d[me].x - g.p[k].x, g.d[me].y - g.p[k].y) + 1000 < ilen(g.d[me].x - g.p[me].x, g.d[me].y - g.p[me].y)) te.clashNear = true;
                }
            }
        }
        return te;
    }

    // ------------------------------------------------------------ 候选打分：被动情景算进度，威胁情景里会死就扣分
    struct Cand {
        i64 dx = 0, dy = 0;
        int act = 0;
        i64 ax = 0, ay = 0;
        i64 score = 0;
        int kind = 0;  // 0 走 1 扔 2 近战 3 冲刺接近战 4 召回 5 上前一步、下一步近战
    bool probe = false;  // 这一支是试探
    };
    // 一个候选的累计得分
    struct Eval {
        i64 sc = 0, dw = 0;  // 分数；我死掉的那些威胁情景的权重之和
        bool pdead = false;  // 被动情景里就会死
        bool pstun = false, pkill = false;  // 被动情景里"上前一步再出手"踢晕 / 砍中了他（加分明细在生成它的地方给）
        bool pfall = false;   // 而且第一步本身就是死（掉坑 / 塌陷 / 被砍），不是『被镖打中』——都死时排在最后
        int pmyd = 0;
        i64 pdmin = 0;
    };
    int follow_mode(const Cand& c) const { return c.kind == 3 ? 1 : (c.kind == 5 ? 3 : (c.kind == 0 ? 2 : 0)); }
    // 被动情景（没人特意攻击我）：算朝目标的进度
    void eval_passive(const Game& g, const Cand& c, Eval& e, i64 f0, int tgt) const {
        const int me = sim.me;
        Scn s2;
        s2.who = tgt;  // 被动情景也看着目标（记砍中 / 踢中）
        int H = 7;  // 脚下这块地快塌了：算到塌之后（p111）
        {
            const i64 life = nav.lifeAt(g.p[me].x, g.p[me].y);
            if (life < FALL_INF) {
                const i64 rem = life - sim.t0;
                if (rem < H + 10 && rem + 2 > H) H = int(rem + 2);
            }
        }
        const Res r = sim.run(g, mk_act(c.dx, c.dy, c.act, c.ax, c.ay), c.dx, c.dy, H, s2, follow_mode(c));
        if (r.myd > 0) {  // 都会死的时候：死得晚一点、离镖远一点的那个走法好
            e.pdead = true;
            e.pfall = r.mycause == K_FALL || (r.myd == 1 && r.mycause != K_DART) ||
                      (r.myd == 1 && sim.step1_dead_nodart(g, mk_act(c.dx, c.dy, c.act, c.ax, c.ay)));
            e.pmyd = r.myd;
            e.pdmin = r.dmin;
            return;
        }
        const int f1 = nav.get(r.x, r.y);
        e.sc += (f0 >= 0 && f1 >= 0) ? i64(f0 - f1) * (40 + fleeK) : 0;
        if (collK > 0) {  // 脚下这块地快塌了：推演结束时站的那块地塌得越晚越好（余寿 ≥ LIFE_NEAR 的都算一样）
            const int v1 = int(std::min<i64>(std::max<i64>(0, i64(nav.lifeAt(r.x, r.y)) - sim.t0), i64(LIFE_NEAR)));
            e.sc += i64(v1 - life0) * collK;
        }
        if (g.d[me].st != D_HAND && r.pick > 0) e.sc += (8 - std::min<int>(r.pick, 7)) * 1500;  // 越早把镖拿回手里越好
        if (expK > 0) {  // 我手里没镖：别站在拿着镖的对手的射程里（隔墙不算）
            const Map& M0 = gi->M();
            for (int q = 0; q < g.n; ++q) {
                if (q == me || !armedFree[q] || r.opx[q] < 0) continue;
                if (r.dartst == D_HAND && r.odst[q] == D_GROUND) continue;  // 推演完我拿着镖、他的还躺在地上：是他该怕我（p110）
                i64 dd = ilen(r.x - r.opx[q], r.y - r.opy[q]);
                i64 rr = g.d[q].st == D_HAND ? EXP_R : soonR[q];
                if (g.p[q].unknown) {  // 藏在草丛里的：他可能已经挪到离我近 hideReach 的地方，而且我看不见他起手
                    dd = std::max<i64>(0, dd - hideReach(q, sim.t0));
                    rr = gi->cfg.range + 300;
                }
                if (dd < rr && !wall_between(M0, r.x, r.y, r.opx[q], r.opy[q])) e.sc -= (rr - dd) * expK;
            }
        }
        if (g.d[me].st == D_HAND) {  // 我也拿着镖（p104）：离拿着镖 / 马上拿到镖、又不是"贴上去打"那种的对手 ARM_R 以内（直线距离，没隔墙）就是互相都躲不开的距离，往退
            const Map& M0 = gi->M();
            for (int q = 0; q < g.n; ++q) {
                if (q == me || !armedFree[q] || pasvQ[q] || r.opx[q] < 0) continue;
                i64 dd = ilen(r.x - r.opx[q], r.y - r.opy[q]);
                const i64 rr = g.d[q].st == D_HAND ? ARM_R : std::min<i64>(soonR[q], ARM_R);
                if (dd < rr && !wall_between(M0, r.x, r.y, r.opx[q], r.opy[q])) e.sc -= (rr - dd) * ARM_K;
            }
        }
        if (hidK > 0) {  // 对手藏在草丛里、手里有镖：镖飞过来之前我一直看不见他，太近了躲不开（按直线距离算，隔墙不算）
            const i64 dd = ilen(r.x - hidX, r.y - hidY);
            if (dd < hidR && !wall_between(gi->M(), r.x, r.y, hidX, hidY)) e.sc -= (hidR - dd) * hidK;
        }
        for (int q = 0; q < g.n; ++q) {  // 回程 / 召回飞行中的敌镖：它在加速，我在它和主人之间就别走在它的道上
            if (q == me || !g.p[q].alive || is_mate(*gi, q)) continue;
            const Dart& D = g.d[q];
            if (D.st != D_BACK && D.st != D_CALL) continue;
            const Player& O = g.p[q];
            i64 ux = O.x - D.x, uy = O.y - D.y;
            const i64 ul = ilen(ux, uy);
            if (ul < 500) continue;
            const i64 mx = r.x - D.x, my = r.y - D.y;
            const i64 along = (ux * mx + uy * my) / ul;          // 推演结束时我在镖前进方向上多远
            const i64 lateral = iabs(ux * my - uy * mx) / ul;    // 离它的道多远
            if (along <= 0 || along > ul + RET_LAT) continue;    // 不在镖和主人之间
            if (lateral < RET_LAT) e.sc -= (RET_LAT - lateral) * RET_K;
        }
        if (dashRisk) {  // 被动情景：离能冲踢的对手太近就扣分
            const i64 dd = ilen(r.x - r.ox, r.y - r.oy);
            if (dd < 4200) e.sc -= (4200 - dd) * DASH_K;
        }
        if (c.act == A_MELEE && r.oppd > 0) e.sc += 30000;
        if (c.act == A_MELEE && r.oppStun > 0) e.sc += KICK_BONUS;
        if (c.kind == 5) {
            e.pstun = r.oppStun > 0;
            e.pkill = r.oppd > 0;
        }
        if (c.act == A_DASH && r.oppd > 0) e.sc += 40000;
    }
    // 一个威胁情景：会死就扣分（死得越晚、离镖越远扣得越少），能反杀加分
    void eval_scn(const Game& g, const Cand& c, Eval& e, const Scn& s) const {
        int H = 7;
        if (s.kind == 6) H = 11 + s.delay;
        else if (s.kind == 1 || s.kind == 2 || s.kind == 5) H = 11;
        else if (s.kind == 3) H = 14;  // 踢晕 12 步、滑出去 3 米：看会不会滑进坑（没踢中在 run 里早停）
        else if (s.kind == 4) H = 21;  // 踢中在第 6～7 步、滑行 12 步后的最后一步判落坑：至少要 19 步才看得到（p107）
        else if (s.kind == 7) H = 21;  // 同上（p114）
        if (c.kind == 4) H = 14;
        const Res r = sim.run(g, mk_act(c.dx, c.dy, c.act, c.ax, c.ay), c.dx, c.dy, H, s, follow_mode(c));
        if (r.myd > 0) {
            if (!(r.oppd > 0 && r.oppd <= r.myd)) {
                e.sc -= 100000LL * s.w / 100;
                e.sc += (r.myd * 1500 + std::max<i64>(0, std::min<i64>(r.dmin, 2000)) * 25) * s.w / 100;
                e.dw += s.w;
            }
        } else if (r.oppd > 0) {
            e.sc += 30000LL * s.w / 100;
        }
        if (r.mystun && r.myd < 0)  // 被踢晕 12 步：他这期间能拿到镖就是死
            e.sc -= (steps_to_armed(g, s.who) <= 10 ? STUN_ARMED : STUN_OPEN) * s.w / 100;
    }
    i64 finish(const Eval& e) const {
        if (e.pdead) return -1000000000LL + e.pmyd * 1000000LL + std::max<i64>(0, std::min<i64>(e.pdmin, 2000)) * 400 - (e.pfall ? PIT_PEN : 0);
        return e.sc;
    }
    // 带动作的候选：被动 + 在用的全部威胁情景
    i64 scen_score(const Game& g, const Cand& c, const std::vector<Scn>& scns, i64 f0, int tgt, Eval& e) const {
        eval_passive(g, c, e, f0, tgt);
        if (e.pdead) return finish(e);
        for (size_t si = 1; si < scns.size(); ++si) {
            if (time_up(T_STOP)) break;
            eval_scn(g, c, e, scns[si]);
        }
        return finish(e);
    }

    // 直接近战够不够得着：他真实的位置可能和推算的差不少（我看到的是 4 步前的他）。按几种可能的位置各推一遍，
    // 都要够得着才出手（p90）
    bool meleeSure(const Game& g, const Obs& o, int tgt, const Cand& c) const {
        const int me = sim.me;
        const Player& T = g.p[tgt];
        if (T.unknown) return true;  // 藏在草里：本来就没有准位置，照旧
        const bool seenFree = o.p[tgt].st == S_FREE;
        const i64 ov = ilen(o.p[tgt].vx, o.p[tgt].vy);
        if (!seenFree && T.st != S_FREE) return true;  // 看见的那一步他就在硬直里、现在还在：位置是准的
        const Player& M = g.p[me];
        i64 hx[3], hy[3];
        int n = 0;
        if (seenFree && ov >= 30) {
            hx[n] = o.p[tgt].x;
            hy[n] = o.p[tgt].y;
            ++n;  // 看见的那一步之后就停下
            hx[n] = o.p[tgt].x + 4 * o.p[tgt].vx;
            hy[n] = o.p[tgt].y + 4 * o.p[tgt].vy;
            ++n;  // 一直照看到的速度走满 4 步
        }
        if (T.st == S_FREE) {  // 推算的位置上再退一步
            i64 ux = 0, uy = 0;
            scale_to(T.x - M.x, T.y - M.y, 1000, ux, uy);
            hx[n] = T.x + rdiv(ux * g.cf.run_v, 1000);
            hy[n] = T.y + rdiv(uy * g.cf.run_v, 1000);
            ++n;
        }
        Scn st;
        st.who = tgt;
        for (int i = 0; i < n; ++i) {
            Game gb = g;
            Player& P = gb.p[tgt];
            P.x = hx[i];
            P.y = hy[i];
            P.px = hx[i];
            P.py = hy[i];
            P.vx = P.vy = 0;
            const Res r = sim.run(gb, mk_act(c.dx, c.dy, c.act, c.ax, c.ay), c.dx, c.dy, 3, st);
            if (!(r.oppd > 0 || r.oppStun > 0) || r.myd > 0) {
                // 不一定够得着：看他踢空之后我挨不挨打（p92）
                return g.d[me].st == D_HAND || (g.d[tgt].st != D_HAND && steps_to_armed(g, tgt) > MELEE_SAFE_T);
            }
        }
        return true;
    }

    Action decide(const Obs& o) {
        w0 = std::chrono::steady_clock::now();
        const Config& cf = gi->cfg;
        const int me = o.seat;
        sim.me = me;
        sim.t0 = o.t;
        if (lastT >= 0 && lastT + 1 == o.t) {
            Frame& F = fr[lastT & 63];
            F.t = lastT;
            F.me = lastMe;
            F.md = lastDart;
            F.a = lastAct;
        }
        lastMe = o.me();
        lastDart = o.my_dart();
        lastT = o.t;
        nav.refresh(o.t);
        if (threwMove) {  // 出手前这一步：和出手评估的假设一致（照候选方向走一步，镖从那里飞出去）
            threwMove = false;
            if (o.me().st == S_THROW && o.my_dart().st == D_HAND) {
                lastAct = mk_act(lastAct.mx, lastAct.my, 0, 0, 0);
                return lastAct;
            }
        }
        Action out;
        if (!o.me().alive) {
            lastAct = out;
            return out;
        }
        Bel B;
        belief(o, B);
        Game& g = B.g;
        const Player& M = g.p[me];
        const Dart& MD = g.d[me];
        int tgt = -1;
        i64 bestd = -1;
        for (int k = 0; k < o.n; ++k) {
            if (k == me || !g.p[k].alive || !usable(g, k, o.t) || is_mate(*gi, k)) continue;
            const i64 dd = d2p(g.p[k], M);
            if (tgt < 0 || dd < bestd) {
                tgt = k;
                bestd = dd;
            }
        }
        // 藏了很久（已经不防他了）、手里还有镖的对手：没有别的目标时拿他当"离远点"的目标（p94）
        int hidT = -1;
        i64 besth = -1;
        for (int k = 0; k < o.n; ++k) {
            if (k == me || k == tgt || !g.p[k].alive || !g.p[k].unknown || g.d[k].st != D_HAND || is_mate(*gi, k)) continue;
            const i64 dd = d2p(g.p[k], M);
            if (hidT < 0 || dd < besth) {
                hidT = k;
                besth = dd;
            }
        }
        // 冲刺移动中进入近战距离：先推演（她照现在的速度走，冲刺中的拐不了弯），2 步后挥出去那一下够得着才出手
        if (M.st == S_DASH && M.timer > cf.dash_post && M.timer <= cf.dash_t + cf.dash_post && tgt >= 0 && bestd <= ipow2(1250)) {
            Scn st;
            st.who = tgt;
            const Res rp = sim.run(g, mk_act(0, 0, A_MELEE, g.p[tgt].x - M.x, g.p[tgt].y - M.y), 0, 0, 3, st);
            bool ok = rp.myd < 0 && (rp.oppd > 0 || rp.oppStun > 0);
            if (ok) {  // 挥出去那一步（第 2 步末）她还在不在够得着的地方，多留 DMELEE_MARGIN 的余量
                const i64 dd = d2p(g.p[tgt], g.p[me]);
                ok = dd <= ipow2(cf.slash_reach - DMELEE_MARGIN);
            }
            if (ok) {
                Cand c;
                c.act = A_MELEE;
                c.ax = g.p[tgt].x - M.x;
                c.ay = g.p[tgt].y - M.y;
                ok = meleeSure(g, o, tgt, c);  // 换几种他可能的位置也都够得着（p90）
            }
            if (ok && MD.st != D_HAND) {  // 空手的近战是踢：他要是同时起脚，我也被踢晕、可能滑进坑（p91）
                Scn s3;
                s3.who = tgt;
                s3.kind = 3;
                s3.w = 40;
                s3.ax = M.x + M.vx - g.p[tgt].x;
                s3.ay = M.y + M.vy - g.p[tgt].y;
                const Res r3 = sim.run(g, mk_act(0, 0, A_MELEE, g.p[tgt].x - M.x, g.p[tgt].y - M.y), 0, 0, 14, s3);
                if (r3.myd > 0) ok = false;
            }
            if (ok) {
                lastAct = mk_act(0, 0, A_MELEE, g.p[tgt].x - M.x, g.p[tgt].y - M.y);
                return lastAct;
            }
        }
        // ---- 目标：塌陷要来了先逃；镖不在手先去捡 / 接；否则找最近的对手
        const Map& M0 = gi->M();
        const int myNode = nav.nearest(M.x, M.y, 2);
        const i64 myFall = myNode >= 0 ? nav.fall[myNode] : INF_I;
        collK = (myFall < FALL_INF && myFall - o.t < LIFE_NEAR) ? COLL_K : 0;
        life0 = int(std::min<i64>(std::max<i64>(0, myFall - o.t), i64(LIFE_NEAR)));
        i64 gx = M0.width() / 2, gy = M0.height() / 2;
        bool flee = false;
        bool dartReach = true;
        bool tgtPassive = false;  // 目标拿着镖但很久没动手、一直站着：贴上去打的那种
        fleeK = 0;      // 每步重新判断（第一版忘了复位：逃过一次之后整局都按 30000 的权重直线冲向目标，被当靶子打）
        stillPen = false;  // 同样每步重新判断（原来一旦置真就再也不复位）
        // 站的地方要塌了：每步算一次到安全格（永久地面 / 240 步内不塌）的路。余量不多就逃，不再和对手周旋（p103）
        if (myFall < FALL_INF && myFall - o.t < FLEE_LOOK) {
            std::vector<int> srcs;
            for (int v = 0; v < int(nav.ok.size()); ++v)
                if (nav.ok[v] && nav.fall[v] > o.t + 240) srcs.push_back(v);
            nav.dijkstra(srcs, o.t, 6000);
            i64 fs = nav.get(M.x, M.y);
            if (fs < 0) {  // 按保守规则走不到安全格：不留 8 步余量再算一次（到达时还没塌就行）
                nav.mrg = MARGIN;
                nav.dijkstra(srcs, o.t, 6000);
                nav.mrg = 8;
                fs = nav.get(M.x, M.y);
            }
            if (fs < 0 || (fs / 25) + FLEE_SLACK > myFall - o.t) flee = true;
            if (fs >= 0) {
                const i64 slack = (myFall - o.t) - fs / 25;  // 到了安全格之后还能剩几步
                if (slack < FLEE_S2) fleeK = FLEE_K2;
                else if (slack < FLEE_S1) fleeK = FLEE_K1;
            }
        }
        if (!flee) {
            const bool pickDart = (MD.st == D_GROUND || MD.st == D_BACK);
            if (pickDart) {
                gx = MD.x;
                gy = MD.y;
            } else if (tgt >= 0 || hidT >= 0) {  // 藏了很久的那个也算：目标是"离他远一点"，不是地图中心（p94）
                gx = g.p[tgt >= 0 ? tgt : hidT].x;
                gy = g.p[tgt >= 0 ? tgt : hidT].y;
            }
            int gn = nav.nearest(gx, gy, 5);
            if (gn >= 0) {
                const i64 adx = iabs(gx - M.x) / NAVR, ady = iabs(gy - M.y) / NAVR;
                const i64 oct = 10 * std::max(adx, ady) + 4 * std::min(adx, ady);
                // 只算离目标 oct + 6 米以内的格子（我周围用得上的都有正确距离）；我这边够不着再算全图
                nav.dijkstra(std::vector<int>{gn}, o.t, int(oct + 600));
                if (nav.get(M.x, M.y) < 0) nav.dijkstra(std::vector<int>{gn}, o.t, 7000);
                const int tg = tgt >= 0 ? tgt : hidT;  // 没有别的目标时，藏了很久的那个也算（p94）
                if (!pickDart && tg >= 0) {
                    // 对手拿着镖又是自由身：保持 STANDOFF 游走等机会；
                    // 对手空手 / 被锁住：我手里有镖就贴上去打；我自己空手就离远点（别吃冲刺踢）
                    // 藏在草丛里看不见、镖还在手里：他随时可能从够得着的地方扔，离"最后看见的位置"更远一点
                    const bool hidArmed = g.p[tg].unknown && g.d[tg].st == D_HAND;
                    const bool armed = g.d[tg].st == D_HAND && (g.p[tg].st == S_FREE || g.p[tg].unknown);
                    // 他拿着镖、很久什么都没做、而且一直站着：多半不会出手，贴上去打
                    const bool passive = armed && !g.p[tg].unknown && !sniper[tg] && stillN[tg] >= STAND_T && o.t - agroT[tg] >= PASSIVE_T;
                    tgtPassive = passive;
                    int band = (armed && !passive) ? STANDOFF : (MD.st == D_HAND ? 120 : STANDOFF + 60);
                    if (hidArmed) band = int((cf.range + 500 + hideReach(tg, o.t)) / 100);
                    for (int v = 0; v < int(nav.dist.size()); ++v)
                        if (nav.dist[v] >= 0) nav.dist[v] = iabs(nav.dist[v] - band);
                }
            }
            // 对手能冲过来踢我、而且踢完还能马上接上镖：别站进冲刺接近战的范围（约 4.2 米）
            dashRisk = false;
            if (tgt >= 0 && !pickDart) {
                const Player& T = g.p[tgt];
                const Dart& TD = g.d[tgt];
                const bool free = T.st == S_FREE, canDash = T.cd <= cf.delay;
                const bool followUp = steps_to_armed(g, tgt) <= DASH_ARM;
                dashRisk = free && canDash && followUp && !tgtPassive;  // 贴上去打的那种：不扣（p82）
            }
            // 拿着镖、马上能动、不是"贴上去打"那种的对手离我 STILL_R 以内、没隔墙：站着不动就是靶子（p84）
            for (int k = 0; k < o.n; ++k) {
                if (k == me || !g.p[k].alive || !usable(g, k, o.t) || is_mate(*gi, k) || g.d[k].st != D_HAND) continue;
                const Player& P = g.p[k];
                const bool soonFree = P.st == S_FREE || P.unknown || ((P.st == S_THROWN || P.st == S_SLASHED || P.st == S_KICKED) && P.timer <= 2);
                const bool pasv = !P.unknown && !sniper[k] && stillN[k] >= STAND_T && o.t - agroT[k] >= PROBE_T;
                if (!soonFree || pasv) continue;
                if (d2p(P, M) < ipow2(STILL_R) && !wall_between(M0, P.x, P.y, M.x, M.y)) stillPen = true;
            }
            if ((MD.st == D_GROUND || MD.st == D_BACK) && nav.get(M.x, M.y) < 0) {  // 走过去捡不到
                dartReach = false;
                gn = nav.nearest(M.x, M.y, 3);
                if (gn >= 0) nav.dijkstra(std::vector<int>{gn}, o.t, 300);
            }
        }
        // 目标藏在草丛里、镖还在手里：他可能已经挪到离我最近的草格 N；离 N 太近，他从那儿扔过来我看不见起手、躲不开
        hidK = 0;
        if (tgt >= 0 && !flee && g.p[tgt].unknown && g.d[tgt].st == D_HAND) {
            i64 nx = 0, ny = 0;
            if (hiddenNear(g, tgt, o.t, nx, ny)) {
                hidX = nx;
                hidY = ny;
                hidR = HID_R;
            } else {  // 朝我这边没有够得着的草格：就按最后看见的位置算
                hidX = g.p[tgt].x;
                hidY = g.p[tgt].y;
                hidR = HID_R - 500;
            }
            hidK = HID_K;
        } else if (tgt < 0 && hidT >= 0 && !flee) {
            // 藏了很久、手里还有镖：他可能在任何一块草里。离我最近的、没隔墙的草格 HID_R 以内不进（p94）
            i64 bx = 0, by = 0;
            i64 bd = ipow2(HID_R + 500);
            for (int y = 0; y < M0.ny; ++y)
                for (int x = 0; x < M0.nx; ++x) {
                    if (cell_at_step(cf, M0, x, y, o.t) != C_GRASS) continue;
                    const i64 cx = cell_center(x) - M.x, cy = cell_center(y) - M.y, dd = cx * cx + cy * cy;
                    if (dd < bd) {
                        bd = dd;
                        bx = cell_center(x);
                        by = cell_center(y);
                    }
                }
            if (bd < ipow2(HID_R + 500) && !wall_between(M0, M.x, M.y, bx, by)) {
                hidX = bx;
                hidY = by;
                hidR = HID_R;
                hidK = HID_K;
            }
        }
        // 我手里没镖、对手拿着镖马上能扔：离他 EXP_R 以内就是靶子（躲不开、也挡不了）
        expK = 0;
        for (int k = 0; k < MAXP; ++k) {
            armedFree[k] = false;
            pasvQ[k] = false;
        }
        {  // 不管我手里有没有镖都算（p104：我拿着镖时也要和他保持 ARM_R）
            for (int k = 0; k < o.n; ++k) {
                const Player& P = g.p[k];
                const bool soon = P.unknown || P.st == S_FREE || ((P.st == S_THROWN || P.st == S_SLASHED || P.st == S_KICKED) && P.timer <= 2);
                armedFree[k] = k != me && P.alive && !is_mate(*gi, k) && g.d[k].st == D_HAND && soon;
                soonR[k] = EXP_R;
                pasvQ[k] = k != me && P.alive && !is_mate(*gi, k) && !P.unknown && !sniper[k] && stillN[k] >= STAND_T && o.t - agroT[k] >= PROBE_T;
                // 他的镖不在手里、但 SOON_T 步内能拿到（回程 / 躺在脚边）：我现在站进 SOON_R 以内，等他拿到镖就来不及退出去
                if (k != me && P.alive && !is_mate(*gi, k) && g.d[k].st != D_HAND && steps_to_armed(g, k) <= SOON_T) {
                    armedFree[k] = true;
                    soonR[k] = SOON_R;
                }
            }
            expK = MD.st != D_HAND ? EXP_K : 0;
        }
        const i64 f0 = nav.get(M.x, M.y);
        for (int k = 0; k < o.n; ++k)  // 试探的镖早该到了、他还活着：他会躲
            if (probeT[k] > 0 && o.t - probeT[k] == 40 && g.p[k].alive) sniper[k] = true;
        std::vector<Scn> scns;
        gen_scn(o, B, scns);
        B.g.LM();  // 这一步的地图先建好，推演里的拷贝共用它
        std::stable_sort(scns.begin() + 1, scns.end(), [](const Scn& a, const Scn& b) { return urg(a) > urg(b); });
        std::vector<Cand> cands;
        for (int i = 0; i < 16; ++i) {
            Cand c;
            const i64 ang = i64(i) * 2250;
            c.dx = Game::icos_face(ang);
            c.dy = Game::isin_face(ang);
            cands.push_back(c);
        }
        cands.push_back(Cand());
        {
            i64 nx = 0, ny = 0;
            if (nav_dir(nav, M.x, M.y, 4, nx, ny) && (nx || ny)) {
                Cand c;
                scale_to(nx, ny, 1000, c.dx, c.dy);
                cands.push_back(c);
            }
        }
        std::vector<Eval> ev(cands.size());
        for (size_t i = 0; i < cands.size(); ++i) eval_passive(g, cands[i], ev[i], f0, tgt);
        // 威胁情景按紧急程度从高到低，一次给所有走法加同一个情景；时间用完就停 —— 每个走法比的是同一批情景
        size_t used = 1;
        for (size_t si = 1; si < scns.size(); ++si) {
            if (time_up(T_MOV_END) && si >= 2) break;
            for (size_t i = 0; i < cands.size(); ++i)
                if (!ev[i].pdead) eval_scn(g, cands[i], ev[i], scns[si]);
            used = si + 1;
        }
        scns.resize(used);  // 之后带动作的候选也只用这些情景
        for (size_t i = 0; i < cands.size(); ++i) cands[i].score = finish(ev[i]);
        if (stillPen)
            for (size_t i = 0; i < cands.size(); ++i)
                if (!cands[i].dx && !cands[i].dy && ev[i].dw > 0) cands[i].score -= STILL_PEN;
        std::stable_sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.score > b.score; });
        if (int(cands.size()) > 12) cands.resize(12);
        std::vector<Cand> extra;
        const bool freeNow = M.st == S_FREE;
        if (M.st == S_RECALL) {  // 召回中：不动就是继续引导；只有真的有镖飞来才值得打断
            Cand stop = cands[0];
            bool has = false;
            for (const Cand& c : cands)
                if (!c.dx && !c.dy) {
                    stop = c;
                    has = true;
                }
            if (has) {
                stop.score = 0;
                for (const Scn& s : scns) {
                    if (time_up(T_STOP)) break;
                    if (s.kind == 1) {
                        const Res r = sim.run(g, Action(), 0, 0, 11, s);
                        if (r.myd > 0) stop.score -= 100000LL * s.w / 100;
                    } else if (s.kind == 2 || s.kind == 6) {
                        const Res r = sim.run(g, Action(), 0, 0, 11 + s.delay, s);
                        if (r.myd > 0) stop.score -= 60000LL * s.w / 100;
                    }
                }
                // 召回中：有人离我 3.5 米内、6 步内能拿到镖 —— 他一拿到镖走两步就能扔，站着不动就是靶子
                for (int k = 0; k < o.n; ++k)
                    if (k != me && g.p[k].alive && !is_mate(*gi, k) && g.d[k].st != D_HAND && d2p(g.p[k], M) < ipow2(3500) &&
                        steps_to_armed(g, k) <= 6) stop.score -= 60000;
                stop.score += 45000;
                cands.push_back(stop);
            }
        }
        // ---- 带动作的候选：只接在最好的几种走法上
        const int K = std::min<int>(3, int(cands.size()));
        for (int i = 0; i < K && freeNow && !time_up(T_ACT_END); ++i) {
            const Cand base = cands[i];
            // 扔镖
            if (MD.st == D_HAND && tgt >= 0) {
                const Player& T = g.p[tgt];
                const i64 rx = M.x + base.dx / 4, ry = M.y + base.dy / 4;
                if (!wall_between(M0, rx, ry, T.x, T.y) && d2(rx, ry, T.x, T.y) < ipow2(cf.range + 300)) {
                    i64 lx = 0, ly = 0;
                    aim_lead(rx, ry, T.x, T.y, T.vx, T.vy, 0, lx, ly);
                    const i64 nx = T.x - rx, ny = T.y - ry;
                    const i64 aims[3][2] = {{lx, ly}, {nx, ny}, {(lx + nx) / 2, (ly + ny) / 2}};
                    TE bt;
                    int bi = -1;
                    for (int a = 0; a < 3; ++a) {
                        const TE te = eval_throw(g, tgt, aims[a][0], aims[a][1], base.dx, base.dy);
                        const bool better = bi < 0 || te.hit > bt.hit || (te.hit == bt.hit && (te.blocked < bt.blocked || te.counterRisk < bt.counterRisk));
                        if (better) {
                            bt = te;
                            bi = a;
                        }
                    }
                    // 试探：他很久没出手、而且一直站着不动 —— 朝他现在站的位置扔一支，不要求"稳中"
                    // 他要是会挡：模拟里"挡"的脚本按最准的时机砍，这一镖总是被挡下来。他很久没砍过就不算挡
                    const bool pasvT = !T.unknown && !sniper[tgt] && stillN[tgt] >= STAND_T && o.t - agroT[tgt] >= PROBE_T;
                    if (pasvT) bt.blocked = 0;
                    bool probe = pasvT && (!probed[tgt] || o.t - probeT[tgt] >= PROBE_GAP);
                    if (probe) {
                        const TE bt0 = bt;
                        const int bi0 = bi;
                        bi = 1;  // 三种瞄准里的第 1 种：不预判，朝他现在的位置
                        bt = eval_throw(g, tgt, aims[1][0], aims[1][1], base.dx, base.dy);
                        const i64 probeR = actN[tgt] == 0 ? PROBE_R0 : PROBE_R;  // 从没出过手的站着的人：远一点也打（p82）
                        if (bt.standHit < 2 || bt.trunc || bt.counterRisk || d2(T.x, T.y, M.x, M.y) >= ipow2(probeR)) {  // 飞不到不动的他那儿（撞墙等）、或者太远他来得及躲：不算试探
                            probe = false;
                            bt = bt0;
                            bi = bi0;
                        }
                    }
#ifdef DBG
                    if (pasvT) std::cerr << "   pasvT probe" << probe << " bi" << bi << " hit " << bt.hit << "/" << bt.nopt << " blk" << bt.blocked << " cr" << bt.counterRisk << " tr" << bt.trunc << " ch" << bt.clashNear << " stillN " << stillN[tgt] << " ago " << (o.t - agroT[tgt]) << " sn" << sniper[tgt] << " d" << ilen(T.x - M.x, T.y - M.y) << "\n";
#endif
                    i64 bonus = 0;
                    dbgTE[0] = bt.hit; dbgTE[1] = bt.nopt; dbgTE[2] = bt.blocked; dbgTE[3] = bt.counterRisk; dbgTE[4] = bt.counterHit;
                    bool mateOnPath = false;  // 队友在镖的路上（我去瞄准点的那一段）：不扔
                    if (bi >= 0) {
                        for (int q = 0; q < o.n; ++q) {
                            if (q == me || !g.p[q].alive || !is_mate(*gi, q)) continue;
                            const i64 ux = aims[bi][0], uy = aims[bi][1], ul2 = ux * ux + uy * uy;
                            if (ul2 <= 0) continue;
                            const i64 wx = g.p[q].x - rx, wy = g.p[q].y - ry;
                            const i64 along = ux * wx + uy * wy, lat = iabs(ux * wy - uy * wx);
                            if (along > 0 && along < ul2 && lat * lat < ul2 * ipow2(FF_R)) mateOnPath = true;
                        }
                    }
                    // 自由身、看得见的目标在远处：躲得开，不扔（试探镖除外 —— 那是专门打站着不动的人的）
                    const bool sitT = !T.unknown && stillN[tgt] >= SIT_T;  // 一直站着不动的：不会躲，远一点也扔（p82）
                    const bool walkT = !T.unknown && g.d[tgt].st != D_HAND && walkN[tgt] >= WALK_T;  // 没镖、直着走的：也不会躲（p83）
                    const bool longFree = !probe && !T.unknown && T.st == S_FREE && !sitT && !walkT &&
                                         d2(T.x, T.y, M.x, M.y) >= ipow2(LONG_R);
                    if (bi >= 0 && !bt.counterRisk && !bt.trunc && !mateOnPath && !longFree) {
                        if (bt.hit == bt.nopt) bonus = bt.blocked ? THROW_BLK : 60000;
                        else if (bt.hit >= THR_HIT && ilen(g.p[tgt].x - M.x, g.p[tgt].y - M.y) < 4000) bonus = bt.blocked ? THROW_BLK / 2 : 25000;  // 近距离才肯赌一把
                        if (bt.clashNear) bonus = 0;  // 她对扔把我的镖撞落在她脚边：我空手她拿镖，等于白扔
                        if (bt.blocked) bonus = 0;
                        if (probe) bonus = PROBE_BONUS;
                    }
                    if (bonus > 0) {
#ifdef DBG
                        std::cerr << "   THROW? base(" << base.dx << "," << base.dy << ") aim" << bi << " hit " << bt.hit << "/" << bt.nopt << " blk" << bt.blocked << " cr" << bt.counterRisk << " bonus " << bonus << " dist " << ilen(g.p[tgt].x - M.x, g.p[tgt].y - M.y) << "\n";
#endif
                        Cand c = base;
                        c.act = A_THROW;
                        c.ax = aims[bi][0];
                        c.ay = aims[bi][1];
                        c.kind = 1;
                        c.probe = probe;
                        Eval e;
                        const i64 ssc = scen_score(g, c, scns, f0, tgt, e);
                        // 这个走法本身会在某个威胁情景里死掉：加分不能盖过死亡（稳中只是模拟里的稳中）
                        if (e.dw > 0) bonus = 0;
                        c.score = ssc + bonus;
                        extra.push_back(c);
                    }
                }
            }
            // 近战：目标在范围内、模拟里砍 / 踢得到
            if (tgt >= 0 && bestd <= ipow2(cf.slash_reach + 300) && !time_up(T_ACT_END)) {
                Cand c = base;
                c.act = A_MELEE;
                c.ax = g.p[tgt].x + g.p[tgt].vx - M.x;
                c.ay = g.p[tgt].y + g.p[tgt].vy - M.y;
                c.kind = 2;
                Scn st = scns[0];
                st.who = tgt;
                const Res rp = sim.run(g, mk_act(c.dx, c.dy, c.act, c.ax, c.ay), c.dx, c.dy, 3, st);
                if ((rp.oppd > 0 || rp.oppStun > 0) && rp.myd < 0 && meleeSure(g, o, tgt, c)) {  // 换几种他可能的位置也都够得着（p90）
                    Eval e;
                    i64 kickBonus = 0;
                    if (rp.oppd <= 0 && MD.st != D_HAND) {  // 空手的近战是踢：接着看他滑出去落不落坑（p109）
                        const Res rk = sim.run(g, mk_act(c.dx, c.dy, c.act, c.ax, c.ay), c.dx, c.dy, 15, st, 0);
                        if (rk.oppd > 0 && rk.myd < 0) kickBonus = PIT_KICK;
                    }
                    c.score = scen_score(g, c, scns, f0, tgt, e);
                    if (e.dw > 0) kickBonus = 0;  // 这个走法本身会在某个威胁情景里死掉：加分不能盖过死亡
                    c.score += kickBonus;
                    extra.push_back(c);
                }
            }
            // 近战（上前一步再出手）：他刚好在够得着的地方外一点、这两步动不了（砍完 / 踢完 / 扔完的硬直里）——
            // 朝他走一步、下一步就砍 / 踢。推演里第 2 步出手（follow = 3），和别的带动作的候选一样过全部情景（p87）
            if (freeNow && i == 0 && tgt >= 0 && !time_up(T_ACT_END)) {
                const Player& T = g.p[tgt];
                const i64 td = ilen(T.x - M.x, T.y - M.y);
                const bool frozen = (T.st == S_SLASHED || T.st == S_KICKED) && T.timer >= 2;  // 这两步动不了（p88）
                if (frozen && !T.unknown && td > cf.kick_reach && td <= cf.kick_reach + cf.run_v && !wall_between(M0, M.x, M.y, T.x, T.y)) {
                    Cand c;
                    scale_to(T.x + T.vx - M.x, T.y + T.vy - M.y, 1000, c.dx, c.dy);
                    c.kind = 5;
                    Scn st = scns[0];
                    st.who = tgt;
                    const Res rp = sim.run(g, mk_act(c.dx, c.dy, 0, 0, 0), c.dx, c.dy, 3, st, 3);
                    if ((rp.oppd > 0 || rp.oppStun > 0) && rp.myd < 0 && !time_up(T_ACT_END)) {
                        Eval e;
                        c.score = scen_score(g, c, scns, f0, tgt, e);
                        if (e.dw == 0) {  // 这个走法在某个威胁情景里会死：加分不能盖过死亡（和扔镖一样）
                            if (e.pstun) c.score += PLAN_BONUS;
                            if (e.pkill) c.score += 30000;
                        }
                        extra.push_back(c);
                    }
                }
            }
            // 挡镖：对飞来的对手的镖挥砍
            if (MD.st == D_HAND && !time_up(T_ACT_END)) {
                for (const Scn& s : scns) {
                    if (s.kind != 1 || s.newdart || s.who < 0) continue;  // 去程镖的情景带 ±250 的出手点偏差：都挡（原来把这些排除了，挡镖候选从不出现）
                    const Dart& D = g.d[s.who];
                    const i64 spd = dart_step_len(cf, D);
                    const i64 nx = D.x + rdiv(D.vx * spd, 1000), ny = D.y + rdiv(D.vy * spd, 1000);
                    if (d2(nx, ny, M.x, M.y) > ipow2(cf.slash_reach - 60) || d2(nx, ny, M.x, M.y) < ipow2(500)) continue;
                    Cand c = base;
                    c.act = A_MELEE;
                    c.ax = nx - M.x;
                    c.ay = ny - M.y;
                    c.kind = 2;
                    Eval e;
                    c.score = scen_score(g, c, scns, f0, tgt, e);
                    extra.push_back(c);
                    break;
                }
            }
            // 这里原来还有一个"冲刺接近战"候选（冲过去砍 / 踢）。推演不看着目标，它从来不出现；修好之后实测更差
            // （踢空后硬直 5 步、贴脸被反踢进坑），整段删了，见说明第 6 节（p113）。

        }
        // 召回：镖在地上、周围没人、走过去很远
        if (freeNow && cf.recall && MD.st == D_GROUND && !time_up(T_ACT_END)) {
            bool quiet = true;  // 周围没有拿着镖、够得着我的对手
            for (int k = 0; k < o.n; ++k)
                if (k != me && g.p[k].alive && !is_mate(*gi, k) && g.d[k].st == D_HAND && d2p(g.p[k], M) < ipow2(6000)) quiet = false;
            const int fn = nav.nearest(MD.x, MD.y, 5);
            const bool walkFar = dartReach && fn >= 0 && nav.dist[fn] > 1500;
            // 召回要站着不动 12 步：有人 RECALL_T 步内能拿到镖、又离我 RECALL_R 以内，就先等一等（最多等 RECALL_WAIT 步）
            bool safeRecall = true;
            for (int k = 0; k < o.n; ++k)
                if (k != me && g.p[k].alive && !is_mate(*gi, k) && d2p(g.p[k], M) < ipow2(RECALL_R) && steps_to_armed(g, k) <= RECALL_T) safeRecall = false;
            if (recallHold > o.t) recallHold = -1;  // 新的一局（步数从头数）
            if (!safeRecall) {
                if (recallHold < 0) recallHold = o.t;
            } else recallHold = -1;
            const bool waited = recallHold >= 0 && o.t - recallHold >= RECALL_WAIT;
            const bool wantRecall = (quiet && walkFar) || (!dartReach && (safeRecall || waited));
            if (wantRecall) {
                Cand c;
                c.kind = 4;
                c.act = A_RECALL;
                Eval e;
                const i64 ssc = scen_score(g, c, scns, f0, tgt, e);
                c.score = ssc + (e.dw > 0 ? 0 : (dartReach ? 12000 : 40000));  // 召回要站 12 步：有情景会死就先不召回
                extra.push_back(c);
            }
        }
        // 冲刺捡镖：镖在地上 1.8～3.5 米、正对着（冲刺 4 步 3 米，路过就捡）
        if (freeNow && M.cd == 0 && MD.st == D_GROUND && !time_up(T_ACT_END)) {
            const i64 ddx = MD.x - M.x, ddy = MD.y - M.y;
            const i64 dl = ilen(ddx, ddy);
            bool foeDart = false;  // 我的镖旁边有敌人的镖（地上的可能被召回起飞）
        for (int k = 0; k < o.n; ++k) {
            if (k == me || !g.p[k].alive || is_mate(*gi, k)) continue;
            if (g.d[k].st != D_HAND && g.d[k].st != D_GONE && d2(g.d[k].x, g.d[k].y, MD.x, MD.y) < ipow2(NEAR_DART_R)) foeDart = true;
        }
        if (dl >= 1800 && dl <= 3500 && !foeDart) {
                Cand c;
                c.kind = 3;
                c.act = A_DASH;
                c.ax = ddx;
                c.ay = ddy;
                const Res rp = sim.run(g, mk_act(0, 0, c.act, c.ax, c.ay), 0, 0, 9, scns[0], 1);
                if (rp.pick > 0 && rp.myd < 0) {
                    Eval e;
                    c.score = scen_score(g, c, scns, f0, tgt, e) + (e.dw > 0 ? 0 : DASH_PICK);
                    extra.push_back(c);
                }
            }
        }
        Cand best = cands[0];
        for (const Cand& c : cands)
            if (c.score > best.score) best = c;
        for (const Cand& c : extra)
            if (c.score > best.score) best = c;
        if (best.probe && tgt >= 0) {
            probeT[tgt] = o.t;
            probed[tgt] = true;
        }
        lastAct = mk_act(best.dx, best.dy, best.act, best.ax, best.ay);
        if (best.act == A_THROW) threwMove = true;
#ifdef DBG
        {
            std::cerr << "t" << o.t << " me(" << M.x << "," << M.y << ") st" << M.st << " d" << MD.st << "(" << MD.x << "," << MD.y << ")"
                      << " goal(" << gx << "," << gy << ") f0=" << f0 << " flee=" << flee << " reach=" << dartReach;
            for (int k = 0; k < o.n; ++k)
                if (k != me && g.p[k].alive)
                    std::cerr << " | P" << k << " obs(" << o.p[k].x << "," << o.p[k].y << ")st" << o.p[k].st << "/" << o.p[k].timer << " bel(" << g.p[k].x << "," << g.p[k].y << ")v(" << g.p[k].vx
                              << "," << g.p[k].vy << ")st" << g.p[k].st << " d" << g.d[k].st << "(" << g.d[k].x << "," << g.d[k].y << ")a" << g.d[k].age << "l" << g.d[k].left;
            std::cerr << "\n   best score " << best.score << " act" << best.act << " mv(" << best.dx << "," << best.dy << ") ax(" << best.ax << "," << best.ay << ") nscn=" << scns.size() << "\n";
            for (const Scn& s : scns) std::cerr << " [w" << s.who << " k" << s.kind << " L" << s.launch << " " << s.w << "]";
            std::cerr << "\n";
            for (size_t i = 0; i < cands.size() && i < 5; ++i) std::cerr << "   c" << i << " s" << cands[i].score << " mv(" << cands[i].dx << "," << cands[i].dy << ")a" << cands[i].act;
            for (const Cand& c : extra) std::cerr << " | X s" << c.score << " k" << c.kind << " mv(" << c.dx << "," << c.dy << ")";
            std::cerr << " | TE hit" << dbgTE[0] << "/" << dbgTE[1] << " blk" << dbgTE[2] << " cr" << dbgTE[3] << " ch" << dbgTE[4] << "\n";
        }
#endif
        return lastAct;
    }
};

}  // namespace

DART_MAIN(Bot)
