#include "fight.hpp"
#include <array>
#include <algorithm>
#include <cmath>
#include <chrono>

using namespace fight;

struct Bot {
    static const int SKILL = K_WAVE;

    static constexpr int MAXT = 1805;
    std::array<Player, MAXT> hist[MAXP];
    std::array<bool, MAXT> have[MAXP]{};
    std::array<Action, MAXT> past{};
    std::array<int, MAXT> objNum{};
    std::array<std::array<Obj, MAXOBJ>, MAXT> objHist{};
    int seat = 0, n = 2;

    void init(const GameInfo& gi) {
        seat = gi.me();
        n = gi.n;
    }

    static int sgn(i64 x) { return (x > 0) - (x < 0); }
    static bool airOk(int sk, bool sup) {
        return sup ? (sk == K_BLINK || sk == K_CHAIN)
                   : (sk == K_BLINK || sk == K_WAVE || sk == K_CHAIN || sk == K_MINE);
    }

    bool canBurst(const Player& p) const {
        return (p.st == S_HIT || p.st == S_AIRHIT || p.st == S_PULLED) &&
               !p.kd && p.en >= 1000 && p.combo >= 1 && p.hp > 0;
    }

    Action comboAction(const Game& g, int i) const {
        const Player& p = g.p[i];
        Action a;
        if (canBurst(p) && (p.combo >= 2 || p.hp < 450 || g.cf.mode != 0)) { a.act = A_BURST; return a; }
        if (p.st == S_UPPER && p.hit == 1 && p.f > g.mv(M_UPPER).s + g.mv(M_UPPER).a) {
            int q = g.nearest(i);
            if (q >= 0) a.mx = sgn(g.p[q].x - p.x);
            a.my = 1;
            return a;
        }
        if (!g.can_cancel(p)) return a;
        if (p.st == S_L1 || p.st == S_L2) {
            int q = g.nearest(i);
            if (q >= 0) a.face = sgn(g.p[q].x - p.x);
            const i64 need = 3 * g.cf.en_bar;
            if (p.en >= need && q >= 0 && g.p[q].hp > 0 && p.hit == 1) {
                // 轻攻击确认后的大招连段，对手无法靠普通防御躲开。
                a.act = A_SUPER;
            } else {
                a.act = A_LIGHT;
            }
            return a;
        }
        if (p.st == S_AIRL) {
            a.act = A_HEAVY;
            int q = g.nearest(i);
            if (q >= 0) a.face = sgn(g.p[q].x - p.x);
            return a;
        }
        return a;
    }

    // 用于过去六步的假设，以及候选动作之后的短推演。风格：0 猛攻，1 稳健，2 混合。
    Action policy(Game& g, int i, int style) const {
        Action a;
        if (!g.alive(i)) return a;
        const Player& p = g.p[i];
        a.face = p.face;
        Action c = comboAction(g, i);
        if (c.act || c.my) return c;
        if (p.st != S_IDLE && p.st != S_GUARD) return a;

        int q = g.nearest(i);
        if (q < 0) return a;
        const Player& e = g.p[q];
        const i64 dx = iabs(e.x - p.x), dy = iabs(e.y - p.y);
        const int dir = sgn(e.x - p.x);
        a.face = dir;
        const bool ground = p.plat >= -1;

        // 看到慢招就防、闪或用快招打断；投技不能靠防。
        bool threat = false, throwThreat = false, lowThreat = false;
        for (int j = 0; j < g.n; ++j) {
            if (j == i || !g.alive(j)) continue;
            if (g.cf.mode == 2 && team(g.cf, i) == team(g.cf, j)) continue;
            const Player& z = g.p[j];
            i64 d = iabs(z.x - p.x);
            if (d > 2600 || iabs(z.y - p.y) > 2200) continue;
            if (z.st == S_THROW && z.f <= g.mv(M_THROW).s + 1 && d < 1400 && ground) throwThreat = true;
            if (is_attack(z.st)) {
                int m = attack_move(z.st);
                const MoveData& md = g.mv(m);
                if (z.f <= md.s + md.a + 2 && d < md.x1 + 800) {
                    threat = true;
                    if (m == M_L1 || m == M_L2 || m == M_AIRL) lowThreat = true;
                }
            }
            if ((z.st == S_SKILL && z.skill == K_RUSH) ||
                (z.st == S_SUPER && (z.skill == K_RUSH || z.skill == K_BLINK || z.skill == K_CHAIN))) {
                if (z.f < 20) threat = true;
            }
        }

        if (throwThreat && p.dcd == 0 && ground) {
            a.act = A_DASH;
            a.mx = dir;
            return a;
        }
        if (threat && ground && p.skill == K_BLINK && p.en >= g.cf.en_bar && p.scd == 0 &&
            (style == 0 || g.t % 4 != 0)) {
            a.act = A_SKILL;
            return a;
        }
        if (threat && ground) {
            if (p.gd < 260 && p.dcd == 0 && (style == 1 || g.n >= 4)) {
                a.act = A_DASH;
                a.mx = -dir;
                return a;
            }
            // 重攻击起手慢，轻拳可以抢先打断。
            if (style == 0 && e.st == S_HEAVY && dx < 1250 && p.st == S_IDLE) {
                a.act = A_LIGHT;
                return a;
            }
            if (style != 0 || lowThreat || dx > 1150) {
                a.act = A_GUARD;
                a.mx = 0;
                return a;
            }
        }

        const int counterStance = e.skill == K_COUNTER ? g.stance(e) : 0;
        if (counterStance == 2 && ground && dx < 2200) {
            if (p.dcd == 0) { a.act=A_DASH; a.mx=-dir; }
            else a.mx=-dir;
            return a;
        }
        if (ground && dx < 1120 && dy < 500 && !g.invul(e)) {
            if (e.st == S_GUARD || e.st == S_GSTUN || counterStance == 1) {
                if (e.tprot <= 0 || counterStance == 1) {
                    a.act = A_THROW;
                    a.mx = dir;
                } else {
                    a.act = A_GUARD;
                }
                return a;
            }
            if (e.st == S_BREAK || e.st == S_HIT || e.st == S_AIRHIT) {
                if (p.en >= 3 * g.cf.en_bar && dx < 1000) a.act = A_SUPER;
                else a.act = (dx < 950 ? A_LIGHT : A_HEAVY);
                return a;
            }
            if (e.st == S_DOWN || e.st == S_GETUP) {
                a.act = A_GUARD;
                return a;
            }
            if (p.en >= 3 * g.cf.en_bar && (e.st == S_L1 || e.st == S_L2 || e.st == S_HEAVY) && dx < 1050) {
                a.act = A_SUPER;
                return a;
            }
            int cadence = int((g.t + i * 13 + style * 7) % 11);
            if (style == 1 && cadence < 4) {
                a.act = A_GUARD;
            } else if (cadence == 0 && e.tprot <= 0) {
                a.act = A_THROW;
                a.mx = dir;
            } else if (cadence == 5 && p.dcd == 0) {
                a.act = A_DASH;
                a.mx = dir;
            } else {
                a.act = A_LIGHT;
                a.mx = 0;
            }
            return a;
        }

        if (!ground) {
            if (dy > 900 && p.jumps == 0 && p.jt >= g.cf.jump2_gap && p.vy < 160) {
                a.my = 1;
                a.mx = dir;
                return a;
            }
            if (dx < 1150 && dy < 1200) {
                if (e.y + g.cf.body_h < p.y - 200) {
                    a.my = -1; a.act = A_HEAVY;
                } else if (dx < 1000) {
                    a.act = A_LIGHT;
                }
            }
            a.mx = dir;
            return a;
        }

        if (dy > 1250) {
            if (p.plat >= 0 && e.y < p.y - 1100 && dx < 1800) {
                a.my = -1;
            } else {
                a.my = 1;
                a.mx = dir;
            }
            return a;
        }
        if (p.plat >= 0 && e.y < p.y - 1250) {
            a.my = -1;
            return a;
        }

        if (dx > 1450) {
            bool execution = e.hp <= 220 || p.hp <= 300;
            if (p.en >= g.cf.en_bar && p.scd == 0 && execution) {
                int sk = (int)p.skill;
                bool ok = (sk == K_BLINK || sk == K_WAVE || sk == K_CHAIN || sk == K_RUSH);
                if (ok) {
                    if (sk == K_WAVE && iabs(e.y - p.y) > 650) ok = false;
                    if (sk == K_CHAIN && (dx > 9500 || dy > 2300)) ok = false;
                    if (sk == K_BLINK && dx + dy > 6800) ok = false;
                    if (sk == K_RUSH && dx > 6500) ok = false;
                    if (ok && (sk != K_RUSH || dx > 1700)) {
                        a.act = A_SKILL;
                        a.mx = 0;
                        return a;
                    }
                }
            }
            if (dx > 2300 && p.dcd == 0 && (style == 0 || (g.t % 90) < 30)) {
                a.act = A_DASH;
                a.mx = dir;
                return a;
            }
            a.mx = dir;
            return a;
        }

        // 中距离：优先用锁链 / 瞬身起手，否则逼近或挑飞。
        if (p.en >= g.cf.en_bar && p.scd == 0 && p.en >= 3*g.cf.en_bar && (p.skill == K_BLINK || p.skill == K_CHAIN) &&
            (p.skill != K_BLINK || dx + dy < 6500) && (p.skill != K_CHAIN || dx < 8500)) {
            if ((g.t + i) % 5 != 0) {
                a.act = A_SKILL;
                a.mx = 0;
                return a;
            }
        }
        if (dx > 1050 && dx < 1500 && ground && dy < 800 && (g.t % 13) < 5) {
            a.my = 1;
            a.act = A_HEAVY;
            return a;
        }
        a.mx = dir;
        return a;
    }

    void record(int t, const Obs& o) {
        if (t < 0 || t >= MAXT) return;
        for (int j = 0; j < n; ++j) {
            if (j == seat || o.ally(j)) {
                hist[j][t] = o.p[j];
                have[j][t] = true;
            }
        }
        int no = std::min<int>(MAXOBJ, (int)o.objs.size());
        objNum[t] = no;
        for (int k = 0; k < no; ++k) objHist[t][k] = o.objs[k];
    }

    static constexpr int NH = 6;

    Action hiddenFirst(Game& g, int j, int h) const {
        Action a;
        if (!g.alive(j)) return a;
        const Player& p = g.p[j];
        if (p.st != S_IDLE && p.st != S_GUARD) return policy(g, j, 2);
        int q = g.nearest(j);
        if (q < 0) return a;
        const Player& e = g.p[q];
        int dir = sgn(e.x - p.x);
        a.face = dir;
        i64 d = iabs(e.x-p.x)+iabs(e.y-p.y);
        if (h == 0) {
            if (d < 1300 && e.tprot <= 0 && (g.t+j)%9==0) a.act=A_THROW;
            else if (d < 1600 && e.y > p.y-500) a.act=A_LIGHT;
            else a.mx=dir;
        } else if (h == 1) {
            if (d < 1900) a.act=(d<1250 && (g.t&3)==0 ? A_LIGHT : A_HEAVY);
            else a.mx=dir;
        } else if (h == 2) {
            a.act=A_GUARD;
        } else if (h == 3) {
            if (p.plat >= -1) { a.my=1; a.mx=dir; }
            else a.act=A_LIGHT;
        } else if (h == 4) {
            if (p.dcd==0 && p.plat>=-1) { a.act=A_DASH; a.mx=(d<900 && (g.t&1)?-dir:dir); }
            else a.mx=dir;
        } else {
            if (p.en>=g.cf.en_bar && p.scd==0) a.act=A_SKILL;
            else a.mx=dir;
        }
        return a;
    }

    std::array<Game, NH> makeWorlds(const Obs& o) {
        std::array<Game, NH> worlds;
        const i64 delay = std::max<i64>(0, o.t - info().cf.delay);
        for (int h = 0; h < NH; ++h) {
            Game& g = worlds[h];
            g = Game(info(), o);
            g.t = delay;
            g.no = 0;
            for (const Obj& ob : o.objs) {
                if (ob.owner >= 0 && ob.owner < n && !(o.grouped && o.ally(ob.owner))) g.add_obj(ob);
            }
            if (delay >= 0 && delay < MAXT) {
                for (int k = 0; k < objNum[delay]; ++k) {
                    const Obj& ob = objHist[delay][k];
                    if (ob.owner >= 0 && ob.owner < n && o.grouped && o.ally(ob.owner)) g.add_obj(ob);
                }
            }
            for (int j = 0; j < n; ++j) {
                if ((j == seat || o.ally(j)) && have[j][delay]) g.p[j] = hist[j][delay];
            }
            for (i64 s = delay; s < o.t && !g.over; ++s) {
                Action aa[MAXP];
                for (int j = 0; j < n; ++j) {
                    if (j == seat) {
                        if (s >= 0 && s < MAXT) aa[j] = past[s];
                    } else if (o.ally(j)) {
                        aa[j] = Action();
                    } else if (g.alive(j)) {
                        if (s == delay) aa[j] = hiddenFirst(g, j, h);
                        else aa[j] = policy(g, j, h == 0 ? 0 : (h == 1 ? 1 : 2));
                    }
                }
                g.step(aa);
            }
            for (int j = 0; j < n; ++j) {
                if (j == seat || o.ally(j)) g.p[j] = o.p[j];
            }
            for (int k = 0; k < g.no; ++k) {
                int ow = (int)g.o[k].owner;
                if (ow >= 0 && ow < n && (ow == seat || o.ally(ow))) {
                    g.del_obj(k--);
                }
            }
            for (const Obj& ob : o.objs) {
                if (ob.owner >= 0 && ob.owner < n && (ob.owner == seat || o.ally(ob.owner))) g.add_obj(ob);
            }
            g.t = o.t;
            g.over = false; // 六步推演中的短暂结束不用于当前决策；正常终局不会继续收到观察
            g.winner = -1;
            g.winner_team = -1;
        }
        return worlds;
    }

    double evalWorld(Game& g, int h, const std::array<i64, MAXP>& startHp, i64 myHp0) const {
        const int me = seat;
        if (!g.alive(me)) return -100000.0;
        const Player& before = g.p[me];
        int q = g.nearest(me);
        i64 dist0 = q >= 0 ? iabs(g.p[q].x - before.x) + 2 * iabs(g.p[q].y - before.y) : 0;
        int H = (oTime > 1400 ? 32 : 28);
        for (int k = 0; k < H && !g.over; ++k) {
            Action aa[MAXP];
            for (int j = 0; j < n; ++j) {
                if (!g.alive(j)) continue;
                if (j == me) aa[j] = policy(g, j, 2);
                else if (g.cf.mode == 2 && team(g.cf, j) == team(g.cf, me)) aa[j] = Action();
                else aa[j] = policy(g, j, h == 0 ? 0 : (h == 1 ? 1 : 2));
            }
            g.step(aa);
        }
        double score = 0;
        // 直接统计血量变化；组队友伤按更重的权重惩罚。
        for (int j = 0; j < n; ++j) {
            if (j == me) continue;
            i64 loss = std::max<i64>(0, startHp[j] - g.p[j].hp);
            bool enemy = g.cf.mode != 2 || team(g.cf, j) != team(g.cf, me);
            if (enemy) {
                double damageWeight = 1.05;
                if (g.cf.mode == 2 && giBoss == me && g.n == 2 && myHp0 < g.cf.hp * 6 / 10)
                    damageWeight = 1.30;
                score += double(loss) * damageWeight;
                if (startHp[j] > 0 && g.p[j].st == S_KO) score += 900;
            } else {
                score -= double(loss) * 3.2;
                if (startHp[j] > 0 && g.p[j].st == S_KO) score -= 1400;
            }
        }
        i64 myLoss = std::max<i64>(0, myHp0 - g.p[me].hp);
        double defenseWeight = (oTime > 1200 ? 1.7 : 1.25);
        if (g.cf.mode == 2 && giBoss == me) defenseWeight *= 1.12;
        if (g.cf.mode == 2 && giBoss == me && g.n == 2 && myHp0 < g.cf.hp * 6 / 10)
            defenseWeight *= 0.72;
        score -= double(myLoss) * defenseWeight;
        if (g.p[me].st == S_KO) score -= 5000;
        score += double(g.p[me].en - before.en) * 0.006;
        if (g.over) {
            if (g.cf.mode == 2) {
                if (g.winner_team == team(g.cf, me)) score += 6000;
                else if (g.winner_team >= 0) score -= 6000;
            } else if (g.winner == me) score += 6000;
            else if (g.winner >= 0) score -= 3500;
        }
        q = g.nearest(me);
        if (q >= 0) {
            i64 dist1 = iabs(g.p[q].x - g.p[me].x) + 2 * iabs(g.p[q].y - g.p[me].y);
            score += double(dist0 - dist1) * 0.004;
            // 不要无意义地站在墙角或和多人挤成一团。
            if (g.cf.mode != 0) {
                int closeEnemies = 0;
                for (int j = 0; j < n; ++j)
                    if (j != me && g.alive(j) && (g.cf.mode != 2 || team(g.cf,j) != team(g.cf,me)) &&
                        iabs(g.p[j].x-g.p[me].x)+iabs(g.p[j].y-g.p[me].y) < 2200) ++closeEnemies;
                score -= closeEnemies * 3.0;
            }
        }
        if (oTime > 1350) {
            i64 wallLo = shrink_lo(g.cf, g.M().w, g.t) + g.cf.half_w;
            i64 wallHi = g.M().w - shrink_lo(g.cf, g.M().w, g.t) - g.cf.half_w;
            i64 edge = std::min(g.p[me].x-wallLo, wallHi-g.p[me].x);
            if (edge < 500) score -= (500-edge)*0.02;
        }
        return score;
    }

    i64 oTime = 0;
    int giBoss = -1;

    Action decide(const Obs& o) {
        const auto begin = std::chrono::steady_clock::now();
        oTime = o.t;
        giBoss = info().boss();
        n = o.n;
        record(o.t, o);

        Action out;
        out.victory = "承让，这一届我做主。";
        out.last_words = "胜负未定，下局再来。";
        if (o.t == 0) out.say = "武林大会，请赐教。";

        if (!o.alive(seat)) return finish(o, out);
        const Player& me = o.me();
        Action immediate = comboActionFromObs(o);
        if (immediate.act || immediate.my) return finish(o, mergeLines(out, immediate));

        // 敌方飞行道具的直接警报：近距离优先闪避 / 防御。
        if (me.st == S_IDLE || me.st == S_GUARD) {
            Action dodge = projectileRule(o);
            if (dodge.act || dodge.my) return finish(o, mergeLines(out, dodge));
        }

        if (me.st != S_IDLE && me.st != S_GUARD) {
            out.face = me.face;
            return finish(o, out);
        }

        std::array<Game, NH> worlds = makeWorlds(o);
        int q = worlds[0].nearest(seat);
        if (q < 0) q = o.nearest();
        int dir = q >= 0 ? sgn(worlds[0].p[q].x - me.x) : me.face;
        if (dir == 0) dir = me.face;

        struct Cand { Action a; const char* name; };
        std::vector<Cand> cs;
        auto add = [&](Action a, const char* nm) {
            if (q >= 0 && a.face == 0) a.face = dir;
            cs.push_back({a, nm});
        };
        Action a;
        add(a, "wait");
        a.mx = dir; add(a, "walk");
        a = Action(); a.mx = -dir; add(a, "back");
        a = Action(); a.act = A_GUARD; add(a, "guard");
        const Player* qe = q >= 0 ? &worlds[0].p[q] : nullptr;
        i64 cdx = 0, cdy = 0;
        for (int wh = 0; wh < NH; ++wh) if (q >= 0) {
            cdx = std::max<i64>(cdx, iabs(worlds[wh].p[q].x - me.x));
            cdy = std::max<i64>(cdy, iabs(worlds[wh].p[q].y - me.y));
        }
        if (o.n >= 3) for (int j = 0; j < n; ++j) {
            if (j == seat || !worlds[0].alive(j)) continue;
            if (o.grouped && o.ally(j)) continue;
            const Player& z = worlds[0].p[j];
            if (iabs(z.x-me.x) < 2300 && iabs(z.y-me.y) < 1800) {
                a = Action(); a.act=A_GUARD; a.face=sgn(z.x-me.x); add(a,"guard_side");
            }
        }
        if (me.plat >= -1) {
            if (cdx < 1550 && cdy < 1700) { a = Action(); a.act = A_LIGHT; add(a, "light"); }
            if (cdx < 1900 && cdy < 1800) { a = Action(); a.act = A_HEAVY; add(a, "heavy"); }
            if (cdx < 1650 && cdy < 2800) { a = Action(); a.my = 1; a.act = A_HEAVY; add(a, "upper"); }
            if (cdx < 1250 && cdy < 450) { a = Action(); a.act = A_THROW; a.mx = dir; add(a, "throw"); }
            if (me.dcd == 0) {
                a = Action(); a.act = A_DASH; a.mx = -dir; add(a, "dash_back");
                a = Action(); a.act = A_DASH; a.mx = dir; add(a, "dash_fwd");
            }
            a = Action(); a.my = 1; a.mx = -dir; add(a, "jump_back");
            a = Action(); a.my = 1; a.mx = dir; add(a, "jump");
            if (me.plat >= 0) { a = Action(); a.my = -1; add(a, "drop"); }
        } else {
            if (cdx < 1450 && cdy < 1500) { a = Action(); a.act = A_LIGHT; add(a, "airlight"); }
            if (cdx < 1700 && cdy < 1600) { a = Action(); a.act = A_HEAVY; add(a, "airheavy"); }
            if (cdx < 1500 && me.y > (qe ? qe->y : me.y) + 500) {
                a = Action(); a.my = -1; a.act = A_HEAVY; add(a, "slam");
            }
            if (me.jumps == 0) { a = Action(); a.my = 1; a.mx = dir; add(a, "jump2"); }
        }
        if (me.en >= info().cf.en_bar && me.scd == 0 &&
            (me.hp <= 300 || (q >= 0 && worlds[0].p[q].hp <= 220)) &&
            (me.plat >= -1 || airOk((int)me.skill, false))) {
            a = Action(); a.act = A_SKILL; add(a, "skill");
        }
        if (me.en >= 3 * info().cf.en_bar &&
            (me.plat >= -1 || airOk((int)me.skill, true))) {
            a = Action(); a.act = A_SUPER; add(a, "super");
        }

        double best = -1e100;
        Action bestAct = cs[0].a;
        int evaluated = 0;
        for (size_t ci = 0; ci < cs.size(); ++ci) {
            if (ci > 2 && evaluated >= 4 && std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - begin).count() > 4.2) break;
            double sum = 0, mn = 1e100;
            bool okay = true;
            for (int h = 0; h < NH; ++h) {
                Game g = worlds[h];
                std::array<i64, MAXP> hp0{};
                for (int j = 0; j < n; ++j) hp0[j] = g.p[j].hp;
                i64 myHp0 = g.p[seat].hp;
                Action aa[MAXP];
                for (int j = 0; j < n; ++j) aa[j] = Action();
                aa[seat] = cs[ci].a;
                g.step(aa);
                double sc = evalWorld(g, h, hp0, myHp0);
                sum += sc;
                mn = std::min(mn, sc);
                if (sc < -90000) { okay = false; break; }
            }
            if (!okay) continue;
            double score = 0.55 * (sum / NH) + 0.45 * mn;
            if (o.grouped && cs[ci].a.act == A_SKILL && me.skill == K_WAVE) {
                for (int j = 0; j < n; ++j) {
                    if (j == seat || !o.ally(j) || !worlds[0].alive(j)) continue;
                    const Player& z = worlds[0].p[j];
                    i64 forward = (z.x-me.x) * cs[ci].a.face;
                    if (forward > 250 && forward < 9000 && iabs(z.y-me.y-1000) < 1000) {
                        score -= 650;
                        break;
                    }
                }
            }
            // 微小的先验，避免距离完全相同时频繁发呆。
            score += (cs[ci].a.act == A_LIGHT ? 0.15 : 0.0);
            if (score > best) { best = score; bestAct = cs[ci].a; }
            ++evaluated;
        }
        out = mergeLines(out, bestAct);

        // 组队通信：只发合法、简短且对队友有意义的目标。
        if (o.grouped && q >= 0) {
            if (me.hp < info().cf.hp * 30 / 100) out.msg = Message{2, 0, q};
            else out.msg = Message{1, sgn(worlds[0].p[q].x - me.x), q};
        }
        return finish(o, out);
    }

    Action comboActionFromObs(const Obs& o) const {
        const Player& p = o.me();
        Action a;
        if (canBurst(p) && (p.combo >= 2 || p.hp < 450 || info().cf.mode != 0)) { a.act = A_BURST; return a; }
        if (p.st == S_UPPER && p.hit == 1 && p.f > info().cf.mv[M_UPPER].s + info().cf.mv[M_UPPER].a) {
            int q = o.nearest();
            if (q >= 0) a.mx = sgn(o.p[q].x - p.x);
            a.my = 1;
            return a;
        }
        if (!canCancelObs(p)) return a;
        if (p.st == S_L1 || p.st == S_L2) {
            int q = o.nearest();
            if (q >= 0) a.face = sgn(o.p[q].x - p.x);
            if (p.en >= 3 * info().cf.en_bar && p.hit == 1) a.act = A_SUPER;
            else a.act = A_LIGHT;
            return a;
        }
        if (p.st == S_AIRL) { a.act = A_HEAVY; return a; }
        return a;
    }

    bool canCancelObs(const Player& p) const {
        int m = attack_move(p.st);
        return m >= 0 && p.hit && p.f > info().cf.mv[m].s;
    }

    Action projectileRule(const Obs& o) const {
        Action a;
        const Player& me = o.me();
        if (me.plat < -1) return a;
        for (const Obj& w : o.objs) {
            if (w.owner == seat) continue;
            bool enemyObj = true;
            if (o.grouped && w.owner >= 0 && w.owner < n && o.ally(w.owner)) enemyObj = false;
            if (!enemyObj) continue;
            if (w.kind == O_WAVE) {
                i64 dx = w.x - me.x;
                i64 toward = -sgn(w.vx) * dx; // >0: 波正在接近
                if (toward > -500 && toward < 2200 && iabs(w.y - (me.y + 1000)) < 1000) {
                    if (me.dcd == 0 && toward < 1300) {
                        a.act = A_DASH;
                        a.mx = -sgn(w.vx);
                        return a;
                    }
                    if (me.st == S_IDLE && toward < 1800) { a.act = A_GUARD; a.face = sgn(w.x-me.x); return a; }
                }
            }
            if (w.kind == O_CHAIN && w.arg == 0 && iabs(w.y - (me.y + 1100)) < 1000 &&
                iabs(w.x - me.x) < 2600) {
                if (me.dcd == 0) { a.act = A_DASH; a.mx = sgn(me.x-w.x); return a; }
                if (me.st == S_IDLE) { a.my = 1; a.mx = sgn(me.x-w.x); return a; }
            }
        }
        return a;
    }

    Action mergeLines(const Action& lines, Action act) const {
        act.victory = lines.victory;
        act.last_words = lines.last_words;
        if (act.act == A_SUPER) act.say = "三叠浪，镇八方！";
        else if (!lines.say.empty()) act.say = lines.say;
        return act;
    }

    Action finish(const Obs& o, Action a) {
        if (o.t >= 0 && o.t < MAXT) past[o.t] = a;
        return a;
    }
};

FIGHT_MAIN(Bot)
