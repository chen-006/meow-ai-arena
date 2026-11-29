// player.cpp —— 飞镖乱斗 v1.2：短距离预判投掷 + 避镖冲刺 + 不误伤 + 避坑
#include "dart.hpp"
using namespace dart;

struct Bot {
    i64 hx[MAXP]{}, hy[MAXP]{}, ht[MAXP]{};
    i64 evx[MAXP]{}, evy[MAXP]{};

    void init(const GameInfo& gi) { (void)gi; }

    static i64 seg2(i64 ax, i64 ay, i64 bx, i64 by, i64 px, i64 py) {
        i64 dx = bx - ax, dy = by - ay;
        i64 l2 = dx * dx + dy * dy;
        if (l2 == 0) { i64 ex = px - ax, ey = py - ay; return ex * ex + ey * ey; }
        i64 t = (px - ax) * dx + (py - ay) * dy;
        if (t < 0) t = 0;
        if (t > l2) t = l2;
        i64 qx = ax + rdiv(dx * t, l2), qy = ay + rdiv(dy * t, l2);
        i64 ex = px - qx, ey = py - qy;
        return ex * ex + ey * ey;
    }

    void track(const Obs& o) {
        for (int k = 0; k < o.n; ++k) {
            if (!o.p[k].vis) continue;
            if (ht[k] > 0 && o.t > ht[k]) {
                i64 dt = o.t - ht[k];
                i64 nvx = (o.p[k].x - hx[k]) / dt, nvy = (o.p[k].y - hy[k]) / dt;
                if (ilen(nvx, nvy) <= 700) { evx[k] = nvx; evy[k] = nvy; }
            }
            hx[k] = o.p[k].x; hy[k] = o.p[k].y; ht[k] = o.t;
        }
    }

    int pick_target(const Obs& o, const GameInfo& gi) {
        int best = -1, bestKing = -1;
        i64 bd = 0;
        i64 myTeam = gi.team[o.seat];
        int enemyKing = -1;
        for (int team = 0; team < 2; ++team)
            if (team != myTeam && gi.king[team] >= 0) enemyKing = gi.king[team];
        for (int i = 1; i < o.n; ++i) {
            int k = (o.seat + i) % o.n;
            if (is_mate(gi, k) || !o.p[k].alive || !o.p[k].vis) continue;
            i64 dd = ilen(o.p[k].x - o.me().x, o.p[k].y - o.me().y);
            if (k == enemyKing) bestKing = k;
            if (best < 0 || dd < bd) { best = k; bd = dd; }
        }
        if (bestKing >= 0) return bestKing;
        return best;
    }

    // 队友在这条射线上（镖会飞满全程，含队友都算命中）
    bool mate_on_ray(const Obs& o, const GameInfo& gi, i64 tx, i64 ty) {
        const Player& me = o.me();
        i64 dx = tx - me.x, dy = ty - me.y, len = ilen(dx, dy);
        if (len <= 0) return true;
        i64 ux = rdiv(dx * 1000, len), uy = rdiv(dy * 1000, len);
        i64 ex = me.x + rdiv(ux * (gi.cfg.range + 600), 1000);
        i64 ey = me.y + rdiv(uy * (gi.cfg.range + 600), 1000);
        for (int k = 0; k < o.n; ++k) {
            if (!is_mate(gi, k) || !o.p[k].alive || k == o.seat) continue;
            if (seg2(me.x, me.y, ex, ey, o.p[k].x, o.p[k].y) < 850LL * 850) return true;
        }
        return false;
    }

    i64 safe_walk(const Obs& o, const GameInfo& gi, i64 tx, i64 ty, i64& ox, i64& oy) {
        const Player& me = o.me();
        i64 wx, wy;
        if (!path_next(gi, me.x, me.y, tx, ty, o.t, wx, wy)) return 0;
        i64 mx = 0, my = 0;
        if (!scale_to(wx - me.x, wy - me.y, 1000, mx, my)) return 0;
        i64 st = gi.cfg.run_v;
        if (standable(gi, me.x + rdiv(mx * st, 1000), me.y + rdiv(my * st, 1000), o.t + 1)) {
            ox = mx; oy = my; return 1;
        }
        i64 alt[4][2] = {{-my, mx}, {my, -mx}, {-my, -mx}, {my, mx}};
        for (int i = 0; i < 4; ++i) {
            i64 ax = 0, ay = 0;
            if (!scale_to(alt[i][0], alt[i][1], 1000, ax, ay)) continue;
            if (standable(gi, me.x + rdiv(ax * st, 1000), me.y + rdiv(ay * st, 1000), o.t + 1)) {
                ox = ax; oy = ay; return 1;
            }
        }
        return 0;
    }

    Action decide(const Obs& o) {
        const GameInfo& gi = info();
        const Player& me = o.me();
        Action a;
        if (!me.alive) return a;
        track(o);
        if (!(me.st == S_FREE)) {
            // 硬直里也能移动（扔镖 50% 速、挥砍不能动），别站着当靶子
            int tgt0 = pick_target(o, gi);
            i64 gx0 = me.x, gy0 = me.y;
            if (tgt0 >= 0) {
                i64 ux = 0, uy = 0;
                if (scale_to(o.p[tgt0].x - me.x, o.p[tgt0].y - me.y, 1000, ux, uy)) {
                    gx0 = me.x - uy * 2500; gy0 = me.y + ux * 2500;
                }
            }
            i64 mx0 = 0, my0 = 0;
            if (safe_walk(o, gi, gx0, gy0, mx0, my0)) { a.mx = mx0; a.my = my0; }
            return a;
        }

        const Dart& md = o.my_dart();
        const i64 myTeam = gi.team[o.seat];
        int tgt = pick_target(o, gi);
        i64 tdist = (tgt >= 0) ? ilen(o.p[tgt].x - me.x, o.p[tgt].y - me.y) : 0;

        // 1) 找朝我飞来的镖
        int danger = -1;
        i64 dmin = 0;
        i64 ddx = 0, ddy = 0;
        for (int i = 0; i < o.n; ++i) {
            int k = (o.seat + 1 + i) % o.n;
            const Dart& d = o.d[k];
            if (k == o.seat) continue;
            if (d.st != D_OUT && d.st != D_BACK && d.st != D_CALL) continue;
            // 观察里的镖是 delay 步以前的，先往前推
            i64 px = d.x + d.vx * gi.cfg.delay, py = d.y + d.vy * gi.cfg.delay;
            i64 dd = ilen(px - me.x, py - me.y);
            if (dd > 4200) continue;
            i64 rx = me.x - px, ry = me.y - py;
            bool closing = (d.vx * rx + d.vy * ry) > 0;
            if (!closing) continue;
            // 未来 6 步里会不会擦到 900 以内
            i64 closest = 1LL << 60;
            for (int s = 0; s <= 6; ++s) {
                i64 q = seg2(px + d.vx * s, py + d.vy * s, px + d.vx * (s + 1), py + d.vy * (s + 1), me.x, me.y);
                if (q < closest) closest = q;
            }
            if (closest > 1100LL * 1100) continue;
            if (danger < 0 || dd < dmin) { danger = k; dmin = dd; ddx = px; ddy = py; }
        }

        // 2) 挡镖：手里有镖、镖在 720~1500、方向对得上就走挥砍（判定步要准）
        if (danger >= 0 && md.st == D_HAND) {
            i64 ux = 0, uy = 0;
            if (scale_to(ddx - me.x, ddy - me.y, 1000, ux, uy) && dmin >= 600 && dmin <= 1700) {
                a.act = A_MELEE;
                a.ax = ddx - me.x;
                a.ay = ddy - me.y;
                return a;
            }
        }

        // 3) 空手/来不及时：横向冲刺躲
        if (danger >= 0 && me.cd == 0 && dmin < 2400) {
            const Dart& d = o.d[danger];
            i64 vx = d.vx, vy = d.vy;
            i64 ax = 0, ay = 0;
            if (scale_to(-vy, vx, 1000, ax, ay)) {
                // 选远离镖行的方向
                i64 s1 = (ax * (me.x - d.x) + ay * (me.y - d.y));
                if (s1 < 0) { ax = -ax; ay = -ay; }
                a.act = A_DASH;
                a.ax = ax; a.ay = ay;
                return a;
            }
        }

        // 4) 投掷：近距离、预判、射线无队友
        i64 tlo = (o.mode == M_ELIM) ? 2800 : 1200;
        i64 thi = (o.mode == M_ELIM) ? 4600 : 4200;
        if (md.st == D_HAND && tgt >= 0 && tdist >= tlo && tdist <= thi) {
            const Player& tp = o.p[tgt];
            i64 flight = tdist / 700 + 3;
            i64 lead = flight + 4;
            i64 px = tp.x + evx[tgt] * lead - me.x;
            i64 py = tp.y + evy[tgt] * lead - me.y;
            if (ilen(px, py) < gi.cfg.range - 400 && !wall_between(gi.M(), me.x, me.y, me.x + px, me.y + py) &&
                !mate_on_ray(o, gi, me.x + px, me.y + py)) {
                a.act = A_THROW;
                a.ax = px; a.ay = py;
                return a;
            }
        }

        // 5) 空手近身：踢
        if (md.st != D_HAND && tgt >= 0 && tdist < 1350) {
            a.act = A_MELEE;
            a.ax = o.p[tgt].x - me.x;
            a.ay = o.p[tgt].y - me.y;
            return a;
        }

        // 6) 走位
        i64 gx = gi.M().width() / 2, gy = gi.M().height() / 2;

        bool wantPick = (md.st == D_GROUND);
        if (wantPick && tgt >= 0) {
            i64 dtw = ilen(me.x - md.x, me.y - md.y);
            if (tdist < dtw + 400) wantPick = false;
        }
        if (wantPick) { gx = md.x; gy = md.y; }
        else if (md.st == D_RISE || md.st == D_CALL) { }
        else if (o.mode == M_CONTROL) {
            int bi = -1; i64 bd = 0;
            for (int i = 0; i < int(gi.points.size()); ++i) {
                if (o.owner[i] == myTeam) continue;
                i64 dd = ilen(gi.points[i].x - me.x, gi.points[i].y - me.y);
                if (bi < 0 || dd < bd) { bi = i; bd = dd; }
            }
            if (bi < 0) {
                for (int i = 0; i < int(gi.points.size()); ++i) {
                    i64 dd = ilen(gi.points[i].x - me.x, gi.points[i].y - me.y);
                    if (bi < 0 || dd < bd) { bi = i; bd = dd; }
                }
            }
            if (bi >= 0) { gx = gi.points[bi].x; gy = gi.points[bi].y; }
        } else if (tgt >= 0) {
            const Player& tp = o.p[tgt];
            const Dart& ed = o.d[tgt];
            i64 ux = 0, uy = 0;
            if (md.st == D_HAND && ed.st != D_HAND && tdist < 3000 && tdist > 700) {
                // 对方空手：压上去砍
                gx = tp.x; gy = tp.y;
                i64 mmx = 0, mmy = 0;
                if (safe_walk(o, gi, gx, gy, mmx, mmy)) { a.mx = mmx; a.my = mmy; }
                return a;
            }
            if (scale_to(tp.x - me.x, tp.y - me.y, 1000, ux, uy)) {
                if (md.st == D_OUT || md.st == D_BACK || md.st == D_CALL) {
                    // 自己的镖在外面：全速横向跑，躲对方的预判
                    i64 s = (o.seat % 2 == 0) ? 1 : -1;
                    gx = me.x - uy * s * 3000;
                    gy = me.y + ux * s * 3000;
                    if (tdist > 3800) { gx += ux * 1500; gy += uy * 1500; }
                } else if (tdist > 3400) {
                    gx = tp.x; gy = tp.y;
                } else if (tdist < 2200) {
                    gx = me.x - (tp.x - me.x); gy = me.y - (tp.y - me.y);
                } else {
                    gx = me.x - uy * 1800; gy = me.y + ux * 1800;
                }
            }
        }
        // 开局散开（放在走位链之后，才不会被覆盖）
        if (o.t < 90) {
            i64 sx = gi.spx[o.seat], sy = gi.spy[o.seat];
            i64 cx = gi.M().width() / 2 - sx, cy = gi.M().height() / 2 - sy;
            i64 ux = 0, uy = 0;
            if (scale_to(cx, cy, 1000, ux, uy)) {
                i64 off = (i64(o.seat % 5) - 2) * 1700;
                i64 tx2 = sx + ux * 1200 - uy * off;
                i64 ty2 = sy + uy * 1200 + ux * off;
                if (ilen(me.x - tx2, me.y - ty2) > 500) { gx = tx2; gy = ty2; }
            }
        }

        i64 mx = 0, my = 0;
        if (safe_walk(o, gi, gx, gy, mx, my)) { a.mx = mx; a.my = my; }
        return a;
    }
};

DART_MAIN(Bot)









