// player.cpp —— 回旋镖大作战（飞镖乱斗）参赛程序
//
// 总体思路（详见 NOTES.md）：
//   * 我看到别人是 0.2 秒（DELAY 步）以前的样子，别人看到我也是。所以核心有两件事：
//     把别人的真实位置估出来，以及让自己的走法在对手眼里不可预测。
//   * 信念重建：把观察塞进 dart::Game，把自己标成 unknown、镖收回手里，空推 DELAY 步，
//     让规则引擎把别人的位置、状态、计时和镖的飞行推进到"现在"，再放回自己的精确状态。
//   * 候选动作：16 个跑动方向、冲刺（贴脸/后撤/侧闪/捡镖）、扔镖（提前量瞄准）、近战、
//     冲刺接刀、格挡（用挥砍打落飞来的镖）、召回、走向地上的镖。
//   * 每个候选按两部分打分：
//       1) 物理推演（规则引擎，11～15 步）：会不会被已经在飞的镖打中、这一刀能不能砍到、
//          我的镖能不能打中、会不会掉坑。推演里我是"见镖就闪、能砍就砍"的反应式策略，
//          对手按"保持当前速度 + 见镖就闪"移动。推演里的判定全部是引擎原样的。
//       2) 假想出手威胁：对手手里的镖如果现在/下一步/下两步朝我扔（他看到的我是 DELAY 步
//          以前的，只会按我旧速度加提前量），这条走法会不会中镖。
//   * 局面项（距离窗口、持镖优势、脚下塌陷、贴脸风险）也在 eval 里。
//
// 规则见 RULES.md；dart.hpp 末尾有可用的工具函数。
#include "dart.hpp"

#include <algorithm>
#include <chrono>

using namespace dart;

namespace {

inline double wall_ms() {
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}

struct Dir {
    i64 x, y;
};
// 16 个方向的整数向量（长度约 1000，引擎自己缩放）
const Dir DIRS16[16] = {
    {1000, 0},   {924, 383},   {707, 707},   {383, 924},   {0, 1000},    {-383, 924},
    {-707, 707}, {-924, 383},  {-1000, 0},   {-924, -383}, {-707, -707}, {-383, -924},
    {0, -1000},  {383, -924},  {707, -707},  {924, -383},
};

enum CandKind { CK_MOVE = 0, CK_DASH = 1, CK_THROW = 2, CK_MELEE = 3, CK_RECALL = 4, CK_WAIT = 5, CK_BLOCK = 6 };

struct Cand {
    Action a;
    int kind = CK_MOVE;
    double heuristic = 0;
};

constexpr int LOOK = 9;   // 镖的威胁向前推演的步数
constexpr int HIST = 8;   // 自己的历史长度（要覆盖 DELAY）
constexpr int MAXC = 1024;
constexpr int TRAJ = 12;  // 假想出手威胁推演的步数

}  // namespace

struct Bot {
    // ---- 本局固定信息 ----
    Config C;
    int N = 2, SEAT = 0;
    i64 TEAM[MAXP] = {0};
    i64 MAPW = 0, MAPH = 0;
    int NX = 0, NY = 0;
    bool inited = false;
    double budget_ms = 7.0;

    // 本步地形表：0 可站、1 墙、2 坑 / 场外
    unsigned char terr[MAXC];

    // 我自己的历史（位置、速度、状态），用来复现"对手眼里的我"
    struct HistEntry {
        i64 x = 0, y = 0, vx = 0, vy = 0, st = 0, t = -1;
    };
    HistEntry hist[HIST];

    void init(const GameInfo& gi) {
        C = gi.cfg;
        N = gi.n;
        SEAT = gi.seat;
        for (int k = 0; k < MAXP; ++k) TEAM[k] = gi.team[k];
        MAPW = gi.M().width();
        MAPH = gi.M().height();
        NX = gi.M().nx;
        NY = gi.M().ny;
        for (auto& h : hist) h = HistEntry();
        build_terr(0);
        inited = true;
    }

    inline bool mate(int k) const { return k != SEAT && TEAM[k] == TEAM[SEAT]; }

    // ------------------------------------------------------------ 地形表

    void build_terr(i64 t) {
        const Map& M = info().M();
        for (int y = 0; y < NY; ++y)
            for (int x = 0; x < NX; ++x) {
                const int c = cell_at_step(C, M, x, y, t);
                terr[y * NX + x] = (unsigned char)(c == C_FLOOR || c == C_GRASS ? 0 : c == C_WALL ? 1 : 2);
            }
    }

    inline int cell_val(int cx, int cy) const {
        if (cx < 0 || cy < 0 || cx >= NX || cy >= NY) return 2;
        return terr[cy * NX + cx];
    }

    // 圆心所在的格子全是地面 / 草丛才能站（同 cell_of_point 的规则）
    inline bool passable(i64 x, i64 y) const {
        const int c0 = int(fdiv(x, CELL)), c1 = int(fdiv(x - 1, CELL));
        const int r0 = int(fdiv(y, CELL)), r1 = int(fdiv(y - 1, CELL));
        if (c0 != c1 && r0 != r1)
            return !cell_val(c0, r0) && !cell_val(c1, r0) && !cell_val(c0, r1) && !cell_val(c1, r1);
        if (c0 != c1) return !cell_val(c0, r0) && !cell_val(c1, r0);
        if (r0 != r1) return !cell_val(c0, r0) && !cell_val(c0, r1);
        return cell_val(c0, r0) == 0;
    }

    inline bool body_hits_wall(i64 x, i64 y) const {
        const i64 r = C.body_r - 1;
        const int xs[2] = {int(fdiv(x - r, CELL)), int(fdiv(x + r, CELL))};
        const int ys[2] = {int(fdiv(y - r, CELL)), int(fdiv(y + r, CELL))};
        for (int i = 0; i < 2; ++i)
            for (int j = 0; j < 2; ++j)
                if (cell_val(xs[i], ys[j]) == 1) return true;
        return false;
    }

    // 朝 (dx, dy) 走，被墙 / 坑挡住就顺着转；不会自己走进坑
    Action safe_move(i64 x, i64 y, i64 dx, i64 dy) const {
        Action a;
        if (!dx && !dy) return a;
        i64 ux, uy;
        if (!scale_to(dx, dy, 1000, ux, uy)) return a;
        int best = -1;
        i64 bestdot = -1000000;
        for (int i = 0; i < 16; ++i) {
            const i64 dot = DIRS16[i].x * ux + DIRS16[i].y * uy;
            bool ok = true;
            for (int s = 1; s <= 3 && ok; ++s) {
                const i64 nx = x + rdiv(DIRS16[i].x * C.run_v * i64(s), 1000);
                const i64 ny = y + rdiv(DIRS16[i].y * C.run_v * i64(s), 1000);
                if (!passable(nx, ny)) ok = false;
                if (s == 1 && body_hits_wall(nx, ny)) ok = false;
            }
            if (ok && dot > bestdot) {
                bestdot = dot;
                best = i;
            }
        }
        if (best >= 0) {
            a.mx = DIRS16[best].x;
            a.my = DIRS16[best].y;
        }
        return a;
    }

    // ------------------------------------------------------------ 镖的时间表

    inline i64 out_len(int n) const { return imax(C.dart_vmin, C.dart_v - i64(n) * C.dart_dec); }

    int out_steps_for(i64 dist) const {
        if (dist <= 0) return 0;
        i64 cover = 0;
        int n = 0;
        while (cover < dist && n < 64) {
            cover += out_len(n);
            ++n;
            if (cover >= C.range) break;
        }
        return n;
    }

    // ------------------------------------------------------------ 提前量瞄准

    struct Aim {
        bool ok = false;
        i64 ax = 0, ay = 0;
        int arrive = 0;
        i64 px = 0, py = 0;
    };

    Aim aim_lead(i64 fx, i64 fy, i64 tx, i64 ty, i64 tvx, i64 tvy, int view_lag) const {
        Aim r;
        i64 px = tx, py = ty;
        int arrive = 6;
        for (int it = 0; it < 4; ++it) {
            const i64 dx = px - fx, dy = py - fy;
            const i64 d = ilen(dx, dy);
            if (d < 80) break;
            const int n = out_steps_for(d);
            i64 len = 0;
            for (int i = 0; i < n; ++i) len += out_len(i);
            if (len > C.range) {
                i64 ux, uy;
                if (!scale_to(dx, dy, 1000, ux, uy)) break;
                px = fx + ux * (C.range / 1000);
                py = fy + uy * (C.range / 1000);
                arrive = 2 + out_steps_for(C.range);
                break;
            }
            arrive = 2 + n;
            const i64 nx = tx + tvx * i64(arrive - view_lag);
            const i64 ny = ty + tvy * i64(arrive - view_lag);
            if (nx < -1000 || ny < -1000 || nx > MAPW + 1000 || ny > MAPH + 1000) break;
            if (iabs(nx - px) < 40 && iabs(ny - py) < 40) {
                px = nx;
                py = ny;
                break;
            }
            px = nx;
            py = ny;
        }
        const i64 dx = px - fx, dy = py - fy;
        if (ilen(dx, dy) < 100) return r;
        r.ok = true;
        r.ax = dx;
        r.ay = dy;
        r.arrive = arrive;
        r.px = px;
        r.py = py;
        return r;
    }

    // ------------------------------------------------------------ 信念重建

    Game rebuild(const Obs& o) const {
        const GameInfo& gi = info();
        Game g(gi, o);
        g.p[SEAT].unknown = 1;
        g.d[SEAT].st = D_HAND;
        g.d[SEAT].x = o.me().x;
        g.d[SEAT].y = o.me().y;
        g.over = false;
        Action acts[MAXP];
        const int steps = int(iclamp(C.delay, 0, MAX_DELAY));
        const i64 back = imin(i64(steps), o.t);
        g.t = o.t - back;
        for (int i = 0; i < steps; ++i) {
            for (int k = 0; k < N; ++k) {
                acts[k] = Action();
                const Player& P = g.p[k];
                if (k == SEAT || !P.alive || P.unknown) continue;
                if (P.vx || P.vy) acts[k] = safe_move(P.x, P.y, P.vx, P.vy);
            }
            g.step(acts);
            if (g.over) g.over = false;
        }
        Player& P = g.p[SEAT];
        P = o.me();
        P.unknown = 0;
        P.team = TEAM[SEAT];
        P.px = P.x;
        P.py = P.y;
        g.d[SEAT] = o.my_dart();
        g.t = o.t;
        g.over = false;
        return g;
    }

    // ------------------------------------------------------------ 镖的未来轨迹

    int predict_dart(const Game& g, int k, i64 out[LOOK + 1][2]) const {
        const Dart& D = g.d[k];
        if (!dart_flying(D.st)) return 0;
        i64 x = D.x, y = D.y, age = D.age, left = D.left, st = D.st;
        i64 ux = D.vx, uy = D.vy;
        out[0][0] = x;
        out[0][1] = y;
        int n = 0;
        for (int i = 1; i <= LOOK; ++i) {
            if (st == D_OUT) {
                i64 d = ilen(ux, uy);
                if (d <= 0) {
                    ux = 1000;
                    uy = 0;
                    d = 1000;
                }
                i64 len = imax(C.dart_vmin, C.dart_v - age * C.dart_dec);
                if (left > 0 && len > left) len = left;
                x += rdiv(ux * len, d);
                y += rdiv(uy * len, d);
                left -= len;
                ++age;
                if (left <= 0) {
                    st = D_BACK;
                    age = 0;
                }
            } else if (st == D_BACK || st == D_CALL) {
                const Player& own = g.p[k];
                const i64 dx = own.x - x, dy = own.y - y;
                const i64 d = ilen(dx, dy);
                const i64 len = (st == D_BACK)
                                    ? (age < C.dart_hang ? 0 : imin(C.ret_v, C.ret_v0 + (age - C.dart_hang) * C.ret_acc))
                                    : imin(C.recall_v, C.ret_v0 + age * C.ret_acc);
                if (d <= len || d == 0) {
                    for (int j = i; j <= LOOK; ++j) {
                        out[j][0] = own.x;
                        out[j][1] = own.y;
                    }
                    return i;
                }
                x += rdiv(dx * len, d);
                y += rdiv(dy * len, d);
                ++age;
            } else {
                break;
            }
            out[i][0] = x;
            out[i][1] = y;
            n = i;
        }
        return n;
    }

    struct DartField {
        int n = 0;
        i64 pos[4][LOOK + 1][2];
        int valid[4] = {0, 0, 0, 0};
    };

    void build_dart_field(const Game& g, int viewer, DartField& F) const {
        F.n = 0;
        for (int k = 0; k < N && F.n < 4; ++k) {
            if (k == viewer || !g.p[k].alive) continue;
            if (TEAM[k] == TEAM[viewer]) continue;
            if (!dart_flying(g.d[k].st)) continue;
            const int m = predict_dart(g, k, F.pos[F.n]);
            if (m <= 0) continue;
            F.valid[F.n] = m;
            ++F.n;
        }
    }

    i64 clearance(const DartField& F, i64 x, i64 y, i64 dx, i64 dy, int steps) const {
        i64 best = 1000000;
        for (int i = 0; i < F.n; ++i) {
            const int m = F.valid[i];
            for (int s = 0; s <= steps && s <= m; ++s) {
                const i64 px = x + rdiv(dx * C.run_v * i64(s), 1000);
                const i64 py = y + rdiv(dy * C.run_v * i64(s), 1000);
                const i64 d = ilen(px - F.pos[i][s][0], py - F.pos[i][s][1]);
                if (d < best) best = d;
            }
        }
        return best;
    }

    i64 standing_clearance(const Game& g, const DartField& F) const {
        const Player& me = g.p[SEAT];
        i64 best = 1000000;
        for (int i = 0; i < F.n; ++i)
            for (int s = 0; s <= F.valid[i]; ++s) {
                const i64 d = ilen(me.x - F.pos[i][s][0], me.y - F.pos[i][s][1]);
                if (d < best) best = d;
            }
        return best;
    }

    bool pick_dodge(const Game& g, const DartField& F, i64& ox, i64& oy) const {
        const Player& me = g.p[SEAT];
        const i64 need = C.body_r + C.dart_r + 100;
        i64 best = -1;
        for (int i = 0; i < 16; ++i) {
            const i64 nx = me.x + DIRS16[i].x, ny = me.y + DIRS16[i].y;
            if (!passable(nx, ny)) continue;
            const i64 c = clearance(F, me.x, me.y, DIRS16[i].x, DIRS16[i].y, 7);
            if (c > best) {
                best = c;
                ox = DIRS16[i].x;
                oy = DIRS16[i].y;
            }
        }
        return best > need;
    }

    // ------------------------------------------------------------ 假想出手威胁
    // 对手手里的镖如果现在 / 下一步 / 下两步朝我扔，而他的画面里我是 DELAY 步以前的样子
    // （只会按我旧速度加提前量），沿 (dx, dy) 走会不会被打中。返回 <= 0 的分数。
    double throw_threat(const Game& g, i64 dx, i64 dy) const {
        const Player& me = g.p[SEAT];
        i64 traj[TRAJ][2];
        const bool still = (!dx && !dy);
        for (int i = 0; i < TRAJ; ++i) {
            traj[i][0] = still ? me.x : me.x + rdiv(dx * C.run_v * i64(i), 1000);
            traj[i][1] = still ? me.y : me.y + rdiv(dy * C.run_v * i64(i), 1000);
        }
        const int lag = int(iclamp(C.delay, 0, MAX_DELAY));
        i64 ox = me.x, oy = me.y, ovx = me.vx, ovy = me.vy;
        const HistEntry* he = nullptr;
        for (const auto& h : hist)
            if (h.t == g.t - lag) he = &h;
        if (he) {
            ox = he->x;
            oy = he->y;
            ovx = he->vx;
            ovy = he->vy;
        }
        const double hit_r = (double)(C.body_r + C.dart_r) + 240.0;
        double worst = 0;
        for (int k = 0; k < N; ++k) {
            if (k == SEAT || !g.p[k].alive || g.p[k].unknown || mate(k)) continue;
            if (g.d[k].st != D_HAND) continue;
            const Player& P = g.p[k];
            if (ilen(me.x - P.x, me.y - P.y) > C.range + 500) continue;
            for (int spawn = 0; spawn < 3; ++spawn) {
                const Aim ai = aim_lead(P.x, P.y, ox + ovx * i64(spawn), oy + ovy * i64(spawn), ovx, ovy, lag - spawn);
                if (!ai.ok) continue;
                i64 ux, uy;
                if (!scale_to(ai.ax, ai.ay, 1000, ux, uy)) continue;
                i64 px = P.x, py = P.y;
                double best_d = 1e9;
                int hit_step = 99;
                for (int i = 0; i < 16; ++i) {
                    const i64 len = out_len(i);
                    px += rdiv(ux * len, 1000);
                    py += rdiv(uy * len, 1000);
                    const int ts = 2 + spawn + i;
                    if (ts < 0 || ts >= TRAJ) continue;
                    const i64 dd = ilen(px - traj[ts][0], py - traj[ts][1]);
                    if ((double)dd < best_d) {
                        best_d = (double)dd;
                        hit_step = ts;
                    }
                }
                if (best_d < hit_r) {
                    double w = 1.0 - best_d / hit_r;
                    if (hit_step <= 6) w *= 1.6;
                    if (w * 2600.0 > worst) worst = w * 2600.0;
                }
            }
        }
        return -worst;
    }

    // ------------------------------------------------------------ 对手模型（推演用）
    // 会做的事：看到飞镖就闪；手里有镖就按"他看到的我"（DELAY 步以前的位置 + 提前量）扔；
    // 贴近了就挥砍/踢；有冲刺就在中距离冲刺接刀。这是"假设对手也会正常还手"的下界。
    Action opp_action_m(const Game& g, int k) const {
        Action a;
        const Player& P = g.p[k];
        if (!P.alive || P.unknown) return a;
        const Player& me = g.p[SEAT];
        const int lag = int(iclamp(C.delay, 0, MAX_DELAY));
        // 他眼里的我
        const i64 mx = me.x - me.vx * i64(lag);
        const i64 my = me.y - me.vy * i64(lag);
        const bool hostile = !mate(k);
        const i64 d = ilen(me.x - P.x, me.y - P.y);
        const bool armed = (g.d[k].st == D_HAND);

        if (P.st == S_DASH) {
            if (C.dash_slash && hostile && P.timer > C.dash_post && P.timer <= C.dash_t + C.dash_post) {
                const i64 dd = ilen(mx - P.x, my - P.y);
                if (dd <= C.slash_reach + 900) {
                    a.act = A_MELEE;
                    a.ax = mx - P.x;
                    a.ay = my - P.y;
                }
            }
            return a;
        }
        if (P.st != S_FREE) return a;

        // 闪镖
        DartField F;
        build_dart_field(g, k, F);
        if (F.n > 0) {
            i64 best = -1;
            Action besta;
            for (int i = 0; i < 16; ++i) {
                const i64 nx = P.x + DIRS16[i].x, ny = P.y + DIRS16[i].y;
                if (!passable(nx, ny)) continue;
                i64 cl = 1000000;
                for (int fi = 0; fi < F.n; ++fi)
                    for (int s = 2; s <= F.valid[fi] && s <= 6; ++s) {
                        const i64 px = P.x + rdiv(DIRS16[i].x * C.run_v * i64(s), 1000);
                        const i64 py = P.y + rdiv(DIRS16[i].y * C.run_v * i64(s), 1000);
                        const i64 dd = ilen(px - F.pos[fi][s][0], py - F.pos[fi][s][1]);
                        if (dd < cl) cl = dd;
                    }
                if (cl > best) {
                    best = cl;
                    besta.mx = DIRS16[i].x;
                    besta.my = DIRS16[i].y;
                }
            }
            i64 cur = 1000000;
            for (int fi = 0; fi < F.n; ++fi)
                for (int s = 2; s <= F.valid[fi] && s <= 6; ++s) {
                    const i64 px = P.x + rdiv(P.vx * i64(s), 1000);
                    const i64 py = P.y + rdiv(P.vy * i64(s), 1000);
                    const i64 dd = ilen(px - F.pos[fi][s][0], py - F.pos[fi][s][1]);
                    if (dd < cur) cur = dd;
                }
            if (cur < (i64)(C.body_r + C.dart_r + 500) && best > cur) return besta;
        }

        if (hostile) {
            // 贴身挥砍 / 踢
            if (d <= C.slash_reach - 100) {
                a.act = A_MELEE;
                a.ax = mx - P.x;
                a.ay = my - P.y;
                return a;
            }
            // 扔镖：按他看到的位置加提前量
            if (armed) {
                const Aim ai = aim_lead(P.x, P.y, mx, my, me.vx, me.vy, lag);
                if (ai.ok && ai.arrive <= 9) {
                    a.act = A_THROW;
                    a.ax = ai.ax;
                    a.ay = ai.ay;
                    return a;
                }
            }
            // 中距离冲刺接刀
            if (armed && P.cd <= 0 && d > 1700 && d < 4200) {
                i64 ux, uy;
                if (scale_to(mx - P.x, my - P.y, 1000, ux, uy)) {
                    a.mx = ux;
                    a.my = uy;
                    a.act = A_DASH;
                    a.ax = ux;
                    a.ay = uy;
                    return a;
                }
            }
        }
        // 走位：保持自己的射击距离
        const i64 want = armed ? 3000 : 1600;
        i64 tx = P.x, ty = P.y;
        if (g.d[k].st == D_GROUND) {
            tx = g.d[k].x;
            ty = g.d[k].y;
        } else if (d > want + 600) {
            tx = me.x;
            ty = me.y;
        } else if (d < want - 600) {
            tx = P.x - (me.x - P.x);
            ty = P.y - (me.y - P.y);
        } else {
            const i64 s = (k % 2) ? 1 : -1;
            tx = P.x - (me.y - P.y) * s;
            ty = P.y + (me.x - P.x) * s;
        }
        return safe_move(P.x, P.y, tx - P.x, ty - P.y);
    }

    int nearest_enemy(const Game& g, i64 maxd) const {
        const Player& me = g.p[SEAT];
        int tgt = -1;
        i64 bd = 0;
        for (int k = 0; k < N; ++k) {
            if (k == SEAT || !g.p[k].alive || g.p[k].unknown || mate(k)) continue;
            const i64 dd = ilen(g.p[k].x - me.x, g.p[k].y - me.y);
            if (dd > maxd) continue;
            if (tgt < 0 || dd < bd) {
                tgt = k;
                bd = dd;
            }
        }
        return tgt;
    }

    // ------------------------------------------------------------ 我的续走策略（推演里用）
    // 注意：这里不自动扔镖。否则"这一帧先走一步、下一帧再扔"会永远比"现在就扔"看着更好，
    // 于是每一步都往后拖，实际一镖都不扔。
    Action my_continue(const Game& g, i64 mvx, i64 mvy) const {
        Action a;
        const Player& me = g.p[SEAT];
        if (!me.alive) return a;
        if (me.st == S_DASH && C.dash_slash && me.timer > C.dash_post && me.timer <= C.dash_t + C.dash_post) {
            const int tgt = nearest_enemy(g, C.slash_reach + 900);
            if (tgt >= 0) {
                a.act = A_MELEE;
                a.ax = g.p[tgt].x - me.x;
                a.ay = g.p[tgt].y - me.y;
                return a;
            }
        }
        if (me.st == S_FREE) {
            DartField F;
            build_dart_field(g, SEAT, F);
            if (F.n > 0) {
                const i64 cl = standing_clearance(g, F);
                if (cl < C.body_r + C.dart_r + 450) {
                    i64 ox = 0, oy = 0;
                    if (pick_dodge(g, F, ox, oy)) return safe_move(me.x, me.y, ox, oy);
                }
            }
            if (g.d[SEAT].st == D_HAND) {
                const int near = nearest_enemy(g, C.slash_reach);
                if (near >= 0) {
                    a.act = A_MELEE;
                    a.ax = g.p[near].x - me.x;
                    a.ay = g.p[near].y - me.y;
                    return a;
                }
            }
        }
        if (mvx || mvy) return safe_move(me.x, me.y, mvx, mvy);
        return a;
    }

    // ------------------------------------------------------------ 评分

    double dart_val(i64 st) const {
        switch (st) {
            case D_HAND: return 900;
            case D_OUT: return 430;
            case D_BACK: return 320;
            case D_GROUND: return -150;
            case D_RISE: return -200;
            case D_CALL: return 260;
            case D_GONE: return -500;
            default: return 0;
        }
    }

    int count_dead(const Game& g) const {
        int d = 0;
        for (int k = 0; k < N; ++k)
            if (k != SEAT && !mate(k) && !g.p[k].alive) ++d;
        return d;
    }

    double dist_value(i64 d) const {
        if (d < 900) return -900;
        if (d < 1700) return -350;
        if (d <= 4300) return 420;
        if (d <= 6000) return 180;
        if (d <= 8500) return -120;
        return -450;
    }

    double eval_state(const Game& g, const DartField& F) const {
        const Player& me = g.p[SEAT];
        const int dead = count_dead(g);
        if (!me.alive) return -100000 + 40000.0 * dead;
        double s = 20000 + 60000.0 * dead;
        const i64 myd = g.d[SEAT].st;
        s += dart_val(myd);
        int near = -1;
        i64 nd = 0;
        for (int k = 0; k < N; ++k) {
            if (k == SEAT || mate(k) || !g.p[k].alive) continue;
            s -= 0.6 * dart_val(g.d[k].st);
            const i64 dd = ilen(g.p[k].x - me.x, g.p[k].y - me.y);
            if (near < 0 || dd < nd) {
                near = k;
                nd = dd;
            }
        }
        if (near >= 0) {
            s += dist_value(nd);
            const bool he_armed = (g.d[near].st == D_HAND);
            if (myd == D_HAND && !he_armed) s += 520;
            if (myd != D_HAND && he_armed) s -= 520;
            if (nd < C.slash_reach + 250) s -= 260;
            if (myd == D_HAND && nd > 1700 && nd < 3600) s += 220;
        }
        const i64 fall = cell_fall_step(info(), cell_index(me.x), cell_index(me.y));
        if (fall >= 0) {
            const i64 left = fall - g.t;
            if (left < 0)
                s -= 4000;
            else if (left < 25)
                s -= 1200;
            else if (left < 60)
                s -= 350;
        }
        if (F.n > 0) {
            const i64 cl = standing_clearance(g, F) - (C.body_r + C.dart_r);
            if (cl < 0)
                s -= 2500;
            else if (cl < 300)
                s -= 700;
        }
        return s;
    }

    // ------------------------------------------------------------ 推演

    struct RollResult {
        double score = -1e18;
    };

    RollResult roll(const Game& base, const Action& mine, int horizon, double deadline) const {
        RollResult r;
        Game g = base;
        Action acts[MAXP];
        const i64 mvx = mine.mx, mvy = mine.my;
        for (int step = 0; step < horizon; ++step) {
            for (int k = 0; k < N; ++k)
                acts[k] = (k == SEAT) ? ((step == 0) ? mine : my_continue(g, mvx, mvy)) : opp_action_m(g, k);
            g.step(acts);
            if (!g.p[SEAT].alive || g.over) break;
            if ((step & 7) == 7 && wall_ms() > deadline) break;
        }
        DartField F;
        build_dart_field(g, SEAT, F);
        r.score = eval_state(g, F);
        return r;
    }

    // ------------------------------------------------------------ 候选动作

    void add_move(std::vector<Cand>& v, i64 mx, i64 my, int kind, double hv) const {
        Cand c;
        c.a.mx = mx;
        c.a.my = my;
        c.kind = kind;
        c.heuristic = hv;
        v.push_back(c);
    }

    std::vector<Cand> gen_candidates(const Game& g) const {
        std::vector<Cand> v;
        v.reserve(48);
        const Player& me = g.p[SEAT];
        if (!me.alive) return v;

        int tgt = -1;
        i64 bd = 0;
        for (int k = 0; k < N; ++k) {
            if (k == SEAT || !g.p[k].alive || g.p[k].unknown || mate(k)) continue;
            const i64 dd = ilen(g.p[k].x - me.x, g.p[k].y - me.y);
            if (tgt < 0 || dd < bd) {
                tgt = k;
                bd = dd;
            }
        }
        const bool can_act = (me.st == S_FREE);
        const bool can_dash_melee =
            C.dash_slash && C.dash_t > 0 && me.st == S_DASH && me.timer > C.dash_post && me.timer <= C.dash_t + C.dash_post;
        const Dart& md = g.d[SEAT];
        const Player* T = tgt >= 0 ? &g.p[tgt] : nullptr;
        const bool armed = (md.st == D_HAND);

        // 走法
        for (int i = 0; i < 16; ++i) {
            const i64 sx = me.x + DIRS16[i].x, sy = me.y + DIRS16[i].y;
            double hv = passable(sx, sy) && !body_hits_wall(sx, sy) ? 0.0 : -900.0;
            if (T) {
                const i64 dot = ((T->x - me.x) * DIRS16[i].x + (T->y - me.y) * DIRS16[i].y) / 1000;
                const bool he_armed = (g.d[tgt].st == D_HAND);
                double want = 3200.0;
                if (armed && !he_armed)
                    want = 2300.0;
                else if (!armed && he_armed)
                    want = 5200.0;
                else if (armed && he_armed)
                    want = 4000.0;
                if ((double)bd > want + 900)
                    hv += (double)dot * 0.30;
                else if ((double)bd < want - 900)
                    hv -= (double)dot * 0.30;
                else
                    hv += (double)(-dot) * 0.05 + 20;
            }
            add_move(v, DIRS16[i].x, DIRS16[i].y, CK_MOVE, hv);
        }

        if (md.st == D_GROUND) add_move(v, md.x - me.x, md.y - me.y, CK_MOVE, 200);

        // 冲刺
        if (can_act && me.cd <= 0) {
            if (T && bd < 4600) {
                i64 ux, uy;
                const i64 px = T->x + T->vx * 4, py = T->y + T->vy * 4;
                if (scale_to(px - me.x, py - me.y, 1000, ux, uy)) add_move(v, ux, uy, CK_DASH, 700 - (double)bd / 40);
            }
            if (T && bd < 2600) {
                i64 ux, uy;
                if (scale_to(T->x - me.x, T->y - me.y, 1000, ux, uy)) add_move(v, -ux, -uy, CK_DASH, -60);
            }
            if (T) {
                i64 ux, uy;
                if (scale_to(T->x - me.x, T->y - me.y, 1000, ux, uy)) {
                    add_move(v, -uy, ux, CK_DASH, -40);
                    add_move(v, uy, -ux, CK_DASH, -40);
                }
            }
            if (md.st == D_GROUND) {
                i64 ux, uy;
                if (scale_to(md.x - me.x, md.y - me.y, 1000, ux, uy)) add_move(v, ux, uy, CK_DASH, 120);
            }
        }

        // 扔镖
        if (can_act && armed) {
            for (int k = 0; k < N; ++k) {
                if (k == SEAT || !g.p[k].alive || mate(k)) continue;
                const Player& Q = g.p[k];
                const i64 qd = ilen(Q.x - me.x, Q.y - me.y);
                if (qd > C.range - 300) continue;
                if (qd > C.range - 300) continue;
                const Aim ai = aim_lead(me.x, me.y, Q.x, Q.y, Q.vx, Q.vy, 0);
                if (!ai.ok) continue;
                if (wall_between(info().M(), me.x, me.y, ai.px, ai.py)) continue;
                Cand c;
                c.a.act = A_THROW;
                c.a.ax = ai.ax;
                c.a.ay = ai.ay;
                c.kind = CK_THROW;
                double hv = 260;
                if (Q.st != S_FREE) hv += 320;
                if (Q.st == S_STUN || Q.st == S_SLASHED || Q.st == S_RECALL) hv += 220;
                hv -= (double)ai.arrive * 12;
                c.heuristic = hv;
                v.push_back(c);
            }
        }

        // 近战
        if (can_act && T && bd <= C.slash_reach + 300) {
            Cand c;
            c.a.act = A_MELEE;
            c.a.ax = T->x - me.x;
            c.a.ay = T->y - me.y;
            c.kind = CK_MELEE;
            c.heuristic = 540 - (double)bd / 10;
            v.push_back(c);
        }
        // 冲刺接刀
        if (can_dash_melee && T && bd <= C.slash_reach + 900) {
            Cand c;
            c.a.act = A_MELEE;
            c.a.ax = T->x - me.x;
            c.a.ay = T->y - me.y;
            c.kind = CK_MELEE;
            c.heuristic = 900 - (double)bd / 10;
            v.push_back(c);
        }

        // 格挡：正前方有别人的镖，算好起手两步后判定那一步的镖位置
        if (can_act && armed && C.block) {
            for (int k = 0; k < N; ++k) {
                if (k == SEAT || !g.p[k].alive || mate(k)) continue;
                i64 pp[LOOK + 1][2];
                const int m = predict_dart(g, k, pp);
                if (m <= 0) continue;
                const int j = int(C.slash_pre);
                if (j < 1 || j > m) continue;
                const i64 dx = pp[j][0] - me.x, dy = pp[j][1] - me.y;
                const i64 d = ilen(dx, dy);
                if (d > C.slash_reach - 100) continue;
                if (d > 200 && !wall_between(info().M(), me.x, me.y, pp[j][0], pp[j][1])) {
                    Cand c;
                    c.a.act = A_MELEE;
                    c.a.ax = dx;
                    c.a.ay = dy;
                    c.kind = CK_BLOCK;
                    c.heuristic = 640 - (double)d / 10;
                    v.push_back(c);
                    break;
                }
            }
        }

        // 召回
        if (can_act && C.recall && md.st == D_GROUND) {
            const i64 dd = ilen(md.x - me.x, md.y - me.y);
            if (dd > C.pick_r + 300) {
                Cand c;
                c.a.act = A_RECALL;
                c.kind = CK_RECALL;
                c.heuristic = -260 + (double)dd / 40;
                v.push_back(c);
            }
        }

        add_move(v, 0, 0, CK_WAIT, -260);
        return v;
    }

    // ------------------------------------------------------------ 主决策

    Action decide(const Obs& o) {
        const GameInfo& gi = info();
        if (!inited) init(gi);
        const Player& me = o.me();
        HistEntry& hs = hist[o.t % HIST];
        hs.t = o.t;
        hs.x = me.x;
        hs.y = me.y;
        hs.vx = me.vx;
        hs.vy = me.vy;
        hs.st = me.st;
        if (!me.alive) return Action();
        build_terr(o.t);

        const double t0 = wall_ms();
        const double deadline = t0 + budget_ms;

        Game belief = rebuild(o);
        std::vector<Cand> cands = gen_candidates(belief);
        if (cands.empty()) return Action();

        for (auto& c : cands) c.heuristic += throw_threat(belief, c.a.mx, c.a.my) * 0.25;
        std::stable_sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.heuristic > b.heuristic; });

        struct Scored {
            int idx;
            double score;
        };
        std::vector<Scored> scored;
        scored.reserve(cands.size());
        const int H1 = 11;
        for (size_t i = 0; i < cands.size(); ++i) {
            const RollResult r = roll(belief, cands[i].a, H1, deadline + 1.0);
            scored.push_back({int(i), r.score + throw_threat(belief, cands[i].a.mx, cands[i].a.my)});
            if (i >= 12 && wall_ms() > deadline) break;
        }
        std::stable_sort(scored.begin(), scored.end(), [](const Scored& a, const Scored& b) { return a.score > b.score; });
        const size_t refine = std::min<size_t>(scored.size(), 5);
        const int H2 = 15;
        double best = -1e18;
        Action best_a = cands[scored[0].idx].a;
        for (size_t i = 0; i < refine; ++i) {
            const Cand& c = cands[scored[i].idx];
            const RollResult r = roll(belief, c.a, H2, deadline + 1.6);
            const double s = r.score + throw_threat(belief, c.a.mx, c.a.my);
            if (s > best) {
                best = s;
                best_a = c.a;
            }
            if (i >= 2 && wall_ms() > deadline) break;
        }
#ifdef BOT_DEBUG
        {
            DartField F;
            build_dart_field(belief, SEAT, F);
            const i64 cl = F.n ? standing_clearance(belief, F) : 999999;
            const int ne = nearest_enemy(belief, 100000);
            std::fprintf(stderr, "t=%lld me(%lld,%lld) st=%lld md=%lld | ne=%d d=%lld est=%lld ndarts=%d clr=%lld\n",
                         (long long)o.t, (long long)me.x, (long long)me.y, (long long)me.st,
                         (long long)belief.d[SEAT].st, ne,
                         (long long)(ne >= 0 ? ilen(belief.p[ne].x - me.x, belief.p[ne].y - me.y) : -1),
                         (long long)(ne >= 0 ? belief.p[ne].st : -1), F.n, (long long)cl);
            std::fprintf(stderr, "   ALL:");
            for (size_t i = 0; i < scored.size(); ++i) {
                const Cand& c = cands[scored[i].idx];
                std::fprintf(stderr, " [%d %lld,%lld a%lld %.0f]", c.kind, (long long)c.a.mx, (long long)c.a.my,
                             (long long)c.a.act, scored[i].score);
            }
            std::fprintf(stderr, "\n   PICK kind=%d mv=(%lld,%lld) act=%lld score=%.0f\n", cands[scored[0].idx].kind,
                         (long long)best_a.mx, (long long)best_a.my, (long long)best_a.act, best);
        }
#endif
        return best_a;
    }
};

DART_MAIN(Bot)
