#include "fight.hpp"
#include <chrono>
#include <algorithm>
using namespace fight;

struct Bot {
    int choose_skill(const GameInfo& gi) {
        return gi.cf.mode == 1 && gi.n >= 3 ? K_WAVE : K_CHAIN;
    }
    static const int H = 128;
    Obs hist[H];
    Action acts[H];
    bool valid[H]{};
    bool seen[H]{};
    int seat = 0;
    int focus = -1;

    void init(const GameInfo& gi) {
        seat = gi.me();
        focus = -1;
        for (int i = 0; i < H; ++i) valid[i] = seen[i] = false;
    }

    int target(const Game& g, int who) const {
        if (who == seat && focus >= 0 && focus < g.n && g.alive(focus) && team(g.cf, focus) != team(g.cf, who)) return focus;
        int b = -1;
        i64 bs = 0;
        for (int j = 0; j < g.n; ++j) {
            if (j == who || !g.alive(j) || team(g.cf, j) == team(g.cf, who)) continue;
            i64 d = iabs(g.p[j].x - g.p[who].x) + iabs(g.p[j].y - g.p[who].y);
            i64 score = d + (g.cf.mode == 1 ? g.p[j].hp * 2 : g.p[j].hp / 3);
            if (b < 0 || score < bs) b = j, bs = score;
        }
        return b;
    }

    Action model(const Game& g, int who, int style, bool mine) {
        Action a;
        const Player& p = g.p[who];
        if (!g.alive(who)) return a;
        const Config& cf = g.cf;
        if ((p.st == S_HIT || p.st == S_AIRHIT || p.st == S_PULLED) && !p.kd && p.en >= cf.en_bar && p.combo >= (mine ? ((cf.mode == 1 || p.hp < 350) ? 2 : 3) : 3)) {
            a.act = A_BURST;
            return a;
        }
        const int m = attack_move(p.st);
        if (m >= 0 && p.hit && p.f > cf.mv[m].s) {
            if (p.st == S_L1 || p.st == S_L2) {
                if (p.st == S_L2 && p.hit == 1 && p.en >= 3 * cf.en_bar) a.act = A_SUPER;
                else a.act = A_LIGHT;
            } else if (p.st == S_AIRL) a.act = A_HEAVY;
            else if (p.hit == 2 && p.en >= cf.en_bar && p.scd == 0 && p.skill == K_CHAIN) a.act = A_SKILL;
            return a;
        }
        if (p.st != S_IDLE && p.st != S_GUARD) return a;
        int k = target(g, who);
        if (k < 0) return a;
        const Player& q = g.p[k];
        i64 dir = q.x >= p.x ? 1 : -1;
        i64 dx = iabs(q.x - p.x), dy = q.y - p.y;
        a.face = dir;
        bool gr = p.plat >= -1, qgr = q.plat >= -1;
        if (!gr) {
            a.mx = dir;
            if (dy > 900 && !p.jumps && p.jt >= cf.jump2_gap) a.my = 1;
            if (dx < 1200 && dy < 700 && dy > -1800) a.act = A_LIGHT;
            if (dy < -1000 && dx < 1000) a.act = A_HEAVY, a.my = -1;
            if (p.skill == K_BLINK && p.en >= cf.en_bar && p.scd == 0 && dx + iabs(dy) < 6500 && dx > 1800) a.act = A_SKILL;
            return a;
        }
        if (dy > 1250) {
            a.mx = dir;
            a.my = 1;
            return a;
        }
        if (dy < -1250 && p.plat >= 0) {
            a.my = -1;
            a.mx = dir;
            return a;
        }
        if (q.plat == -2 && (q.st == S_AIRL || q.st == S_AIRH) && q.vy <= 0 && dy > 200 && dy < 2200 && dx < 1150) {
            a.act = A_HEAVY;
            a.my = 1;
            return a;
        }
        if (q.st == S_GSTUN && p.skill == K_CHAIN && p.en >= cf.en_bar && p.scd == 0 && dx < 9000 && iabs(dy) < 1400) {
            a.act = A_SKILL;
            return a;
        }
        if ((q.st == S_GUARD || q.st == S_BREAK || q.st == S_LAND || q.st == S_JUMPSQ || g.stance(q) == 1) &&
            dx <= cf.mv[M_THROW].x1 && iabs(dy) <= 300 && qgr && q.tprot == 0) {
            a.act = A_THROW;
            return a;
        }
        if (q.st == S_THROW && dx < 1350) {
            a.act = A_LIGHT;
            return a;
        }
        if (q.st == S_SUPER && q.f <= cf.mv[M_XBLINK + q.skill].s + 2 && p.dcd == 0 && dx < 5000) {
            a.act = A_DASH;
            a.mx = -dir;
            return a;
        }
        if ((is_attack(q.st) || (q.st == S_SKILL && q.skill == K_RUSH)) && dx < 1800 && iabs(dy) < 1500 && style != 2) {
            a.act = A_GUARD;
            return a;
        }
        if (q.st == S_BREAK && dx < 1600) {
            a.act = A_HEAVY;
            return a;
        }
        if (dx <= 1220 && iabs(dy) < 700) {
            if (style == 1) a.act = A_GUARD;
            else if (style == 2) a.act = qgr && q.tprot == 0 ? A_THROW : A_LIGHT;
            else a.act = A_LIGHT;
            return a;
        }
        if (!mine && dx <= 1650 && dx > 1150 && iabs(dy) < 700 && style != 2) {
            a.act = A_HEAVY;
            return a;
        }
        if (p.en >= 3 * cf.en_bar) {
            bool ok = false;
            if (p.skill == K_CHAIN) ok = dx < 11500 && iabs(dy) < 1500;
            if (p.skill == K_BLINK) ok = dx < 6500;
            if (p.skill == K_RUSH) ok = dx < 6500 && iabs(dy) < 900;
            if (p.skill == K_WAVE) ok = dx > 500 && iabs(dy) < 700;
            if (p.skill == K_MINE) ok = dx < 6500 && iabs(dy) < 700;
            if (p.skill == K_COUNTER) ok = dx < 1500 || (dx < 10000 && busy_attacking(q));
            if (ok) {
                a.act = A_SUPER;
                int near = g.nearest(who);
                if (near >= 0) a.face = g.p[near].x >= p.x ? 1 : -1;
                return a;
            }
        }
        if (p.en >= cf.en_bar && p.scd == 0) {
            bool ok = false;
            if (p.skill == K_CHAIN) ok = dx > 1500 && dx < 9000 && iabs(dy) < 1400;
            if (p.skill == K_BLINK) ok = dx + iabs(dy) < 6500 && dx > 1600;
            if (p.skill == K_RUSH) ok = dx > 1700 && dx < 5800 && iabs(dy) < 800;
            if (p.skill == K_WAVE) ok = dx > 2600 && iabs(dy) < 600;
            if (p.skill == K_MINE) ok = dx > 1300 && dx < 3500 && iabs(dy) < 700;
            if (p.skill == K_COUNTER) ok = dx < 1400 && (is_attack(q.st) || q.st == S_THROW);
            if (ok) {
                a.act = A_SKILL;
                a.mx = 0;
                int near = g.nearest(who);
                if (near >= 0) a.face = g.p[near].x >= p.x ? 1 : -1;
                return a;
            }
        }
        if (dx > 1700 && dx < 3300 && p.dcd == 0 && iabs(dy) < 600 && style == 0) {
            a.act = A_DASH;
            a.mx = dir;
            return a;
        }
        a.mx = dx > 900 ? dir : 0;
        if (style == 1 && dx < 2200) a.act = A_GUARD, a.mx = 0;
        return a;
    }

    Game estimate(const Obs& o) {
        int d = (int)imin(info().cf.delay, o.t);
        int start = (int)o.t - d;
        Game g(info(), o);
        g.t = start;
        g.no = 0;
        if (seen[start % H]) {
            const Obs& old = hist[start % H];
            for (int j = 0; j < o.n; ++j) g.p[j] = o.ally(j) ? old.p[j] : o.p[j];
            for (const Obj& w : o.objs) if (!o.ally((int)w.owner)) g.add_obj(w);
            for (const Obj& w : old.objs) if (old.ally((int)w.owner)) g.add_obj(w);
        }
        for (int t = start; t < o.t && !g.over; ++t) {
            Action aa[MAXP];
            for (int j = 0; j < g.n; ++j) {
                if (j == seat && valid[t % H]) aa[j] = acts[t % H];
                else aa[j] = model(g, j, (j + t) % 5 == 0 ? 1 : 0, o.ally(j));
            }
            g.step(aa);
        }
        for (int j = 0; j < o.n; ++j) if (o.ally(j)) g.p[j] = o.p[j];
        for (int k = 0; k < g.no; ++k)
            if (o.ally((int)g.o[k].owner)) g.del_obj(k--);
        for (const Obj& w : o.objs) if (o.ally((int)w.owner)) g.add_obj(w);
        g.t = o.t;
        g.over = false;
        g.winner = g.winner_team = -1;
        return g;
    }

    i64 evaluate(const Game& before, const Game& g, int k) {
        const Config& cf = g.cf;
        i64 s = 0;
        for (int j = 0; j < g.n; ++j) {
            if (!before.alive(j)) continue;
            i64 loss = before.p[j].hp - g.p[j].hp;
            bool al = team(cf, j) == team(cf, seat);
            if (j == seat) s -= loss * (cf.mode == 1 ? 145 : 115) / 100;
            else if (al) s -= loss * 70 / 100;
            else s += loss;
            if (before.alive(j) && !g.alive(j)) {
                if (j == seat) s -= cf.mode == 1 ? 1800 : 1100;
                else if (al) s -= 450;
                else s += cf.mode == 1 ? 500 : 800;
            }
        }
        if (cf.mode == 1) s += g.sts[seat].kills * 350;
        if (g.alive(seat)) {
            s += g.p[seat].en / 250;
            if (hurt_state(g.p[seat].st)) s -= 35;
            if (g.p[seat].st == S_GUARD) s += 4;
            if (k >= 0 && g.alive(k)) {
                i64 dx = iabs(g.p[k].x - g.p[seat].x);
                i64 dy = iabs(g.p[k].y - g.p[seat].y);
                s -= imax(0LL, dx - 1100) / 120;
                s -= imax(0LL, dy - 1000) / 180;
                if (hurt_state(g.p[k].st)) s += 30;
            }
            if (cf.mode == 1) {
                int close = 0;
                bool left = false, right = false;
                for (int j = 0; j < g.n; ++j) if (j != seat && g.alive(j)) {
                    i64 dx = g.p[j].x - g.p[seat].x;
                    if (iabs(dx) < 2400 && iabs(g.p[j].y - g.p[seat].y) < 1400) {
                        ++close;
                        if (dx < 0) left = true; else right = true;
                    }
                }
                s -= imax(0, close - 1) * 55;
                if (left && right) s -= 90;
            }
        }
        if (g.over) {
            if (cf.mode == 2) {
                if (g.winner_team == team(cf, seat)) s += 1000;
                else if (g.winner_team >= 0) s -= 1000;
            } else if (g.winner == seat) s += 1200;
            else if (g.winner >= 0) s -= 1000;
        }
        return s;
    }

    bool urgent(const Obs& o, Action& a) {
        const Player& me = o.me();
        if (me.st != S_IDLE && me.st != S_GUARD) return false;
        const Config& cf = info().cf;
        int delay = (int)cf.delay;
        for (int j = 0; j < o.n; ++j) {
            if (o.ally(j) || !o.alive(j)) continue;
            const Player& q = o.p[j];
            i64 dir = q.x >= me.x ? 1 : -1;
            i64 dx = iabs(q.x - me.x), dy = iabs(q.y - me.y);
            bool facing = (me.x - q.x) * q.face >= 0;
            int mk = attack_move(q.st);
            if (mk >= 0 && facing && dx < 1900 && dy < 1500 && q.f + delay <= cf.mv[mk].s + cf.mv[mk].a &&
                (cf.mv[mk].s >= 6 || q.st == S_L3)) {
                a = Action();
                a.act = A_GUARD;
                a.face = dir;
                return me.plat >= -1;
            }
            if (q.st == S_SKILL && q.skill == K_RUSH && facing && dy < 900 && dx < 7000 && q.f <= cf.mv[M_RUSH].s + 3) {
                a = Action();
                a.act = A_GUARD;
                a.face = dir;
                return me.plat >= -1;
            }
            if (q.st == S_SKILL && q.skill == K_CHAIN && dx < 6500 && dy < 1500 && q.f <= 3 && me.dcd == 0) {
                a = Action();
                a.act = A_DASH;
                a.mx = dx < 2800 ? dir : -dir;
                a.face = dir;
                return me.plat >= -1;
            }
            if (q.st == S_SUPER) {
                int sm = M_XBLINK + q.skill;
                i64 actualF = q.f + delay;
                if (q.skill == K_BLINK && actualF >= cf.mv[sm].s - 2 && actualF <= cf.mv[sm].s && me.dcd == 0 && dx < 7500) {
                    a = Action();
                    a.act = A_DASH;
                    a.mx = -dir;
                    a.face = dir;
                    return me.plat >= -1;
                }
                if (q.skill == K_WAVE && q.f <= 3 && dx < 1800 && me.plat >= -1) {
                    a = Action();
                    a.face = dir;
                    if (actualF < cf.mv[sm].s - 2) {
                        a.mx = dir;
                        return true;
                    }
                    if (me.dcd == 0) {
                        a.act = A_DASH;
                        a.mx = dir;
                        return true;
                    }
                }
                if ((q.skill == K_WAVE || q.skill == K_MINE || q.skill == K_CHAIN) && q.f <= 3 && dx < 11000) {
                    a = Action();
                    a.my = 1;
                    a.mx = dir;
                    a.face = dir;
                    return true;
                }
                if (q.skill == K_COUNTER && q.f <= 3 && dx < 1800) {
                    a = Action();
                    a.mx = -dir;
                    a.face = dir;
                    return true;
                }
            }
        }
        if (me.plat >= -1) {
            for (const Obj& w : o.objs) {
                if (o.ally((int)w.owner) || w.kind != O_WAVE) continue;
                i64 px = w.x + w.vx * delay;
                bool coming = (me.x - px) * w.vx > 0;
                if (coming && iabs(me.x - px) < 1900 && me.y + 400 <= w.y + 300 && me.y + 1800 >= w.y - 300) {
                    a = Action();
                    a.act = A_GUARD;
                    a.face = w.x >= me.x ? 1 : -1;
                    return true;
                }
            }
        }
        return false;
    }

    Action decide(const Obs& o) {
        hist[o.t % H] = o;
        seen[o.t % H] = true;
        Action answer;
        if (o.t == 0) {
            answer.say = "一念万法，只取一胜";
            answer.last_words = "此招未竟，来日再战";
            answer.victory = "武林之巅，不过如此";
        }
        if (!o.alive(seat)) {
            acts[o.t % H] = answer;
            valid[o.t % H] = true;
            return answer;
        }
        focus = -1;
        Game g = estimate(o);
        int k = target(g, seat);
        if (o.grouped) {
            int votes[MAXP]{};
            for (int j = 0; j < o.n; ++j) if (j != seat && o.ally(j)) {
                const Message& m = o.inbox[j];
                if (m.intent != 1 && m.intent != 3 && m.intent != 4) continue;
                int q = m.target;
                if (q >= 0 && q < o.n && !o.ally(q) && o.alive(q)) ++votes[q];
            }
            int wish = -1;
            i64 wishDist = 0;
            for (int q = 0; q < o.n; ++q) if (votes[q] && g.alive(q)) {
                i64 d = iabs(g.p[q].x - o.me().x) + iabs(g.p[q].y - o.me().y);
                if (wish < 0 || votes[q] > votes[wish] || (votes[q] == votes[wish] && d < wishDist)) wish = q, wishDist = d;
            }
            if (wish >= 0) {
                i64 oldDist = k < 0 ? 1000000 : iabs(g.p[k].x - o.me().x) + iabs(g.p[k].y - o.me().y);
                if (wishDist <= oldDist) focus = wish;
            }
            k = target(g, seat);
        }
        Action base = model(g, seat, 0, true);
        const Player& me = o.me();
        Action reaction = base;
        if (urgent(o, reaction)) {
            answer = reaction;
        } else if (me.st != S_IDLE && me.st != S_GUARD) {
            answer.mx = base.mx;
            answer.my = base.my;
            answer.act = base.act;
            answer.face = base.face;
        } else {
            std::vector<Action> cand;
            auto add = [&](Action a) {
                if (k >= 0) a.face = g.p[k].x >= me.x ? 1 : -1;
                if (a.act == A_SKILL || a.act == A_SUPER) {
                    int near = g.nearest(seat);
                    if (near >= 0) a.face = g.p[near].x >= me.x ? 1 : -1;
                }
                for (const Action& b : cand)
                    if (a.mx == b.mx && a.my == b.my && a.act == b.act && a.face == b.face) return;
                cand.push_back(a);
            };
            add(base);
            i64 dir = k >= 0 && g.p[k].x >= me.x ? 1 : -1;
            Action z;
            z.mx = dir; add(z);
            z.mx = -dir; add(z);
            z.mx = 0; add(z);
            z.act = A_LIGHT; add(z);
            z.act = A_THROW; add(z);
            z.act = A_GUARD; add(z);
            z.act = A_HEAVY; add(z);
            z.my = 1; z.act = A_HEAVY; add(z);
            z.my = 0; z.act = A_DASH; z.mx = dir; add(z);
            z.mx = -dir; add(z);
            z.mx = dir; z.my = 1; z.act = A_NONE; add(z);
            if (me.plat >= 0) { z.my = -1; add(z); }
            z.my = 0; z.mx = 0;
            if (me.en >= info().cf.en_bar && me.scd == 0) { z.act = A_SKILL; add(z); }
            if (me.en >= 3 * info().cf.en_bar) { z.act = A_SUPER; add(z); }
            auto begin = std::chrono::steady_clock::now();
            i64 bestScore = -1000000000;
            answer = base;
            int scenarios = o.n >= 5 ? 2 : 3;
            for (size_t ci = 0; ci < cand.size(); ++ci) {
                i64 total = 0;
                for (int sc = 0; sc < scenarios; ++sc) {
                    Game q = g;
                    int kk = target(q, seat);
                    for (int step = 0; step < 22 && !q.over; ++step) {
                        Action aa[MAXP];
                        for (int j = 0; j < q.n; ++j) {
                            if (j == seat) aa[j] = step == 0 ? cand[ci] : model(q, j, 0, true);
                            else aa[j] = model(q, j, sc, o.ally(j));
                        }
                        q.step(aa);
                    }
                    i64 v = evaluate(g, q, kk);
                    total += sc == 0 ? v * 2 : v;
                }
                total /= scenarios + 1;
                if (total > bestScore) bestScore = total, answer = cand[ci];
                if (ci >= 3 && std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count() > 5.5) break;
            }
        }
        if (answer.act == A_SUPER) answer.say = "天工百裂，胜负已定";
        if (o.grouped && k >= 0) answer.msg = Message{1, 0, k};
        if (o.t == 0) {
            answer.say = "一念万法，只取一胜";
            answer.last_words = "此招未竟，来日再战";
            answer.victory = "武林之巅，不过如此";
        }
        acts[o.t % H] = answer;
        valid[o.t % H] = true;
        return answer;
    }
};
FIGHT_MAIN(Bot)
