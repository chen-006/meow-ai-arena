#include "fight.hpp"
#include <algorithm>
using namespace fight;

struct Bot {
    struct Frame { Obs o; Action a; };
    std::vector<Frame> hist;
    int focus = -1, called = -1;
    int blocked_recent = 0;

    int choose_skill(const GameInfo& gi) {
        // 单挑利用地雷控制地面，多人战用气功波保持远程压力。
        if (gi.cf.mode == 0) return K_MINE;
        return K_WAVE;
    }
    void init(const GameInfo& gi) {
        (void)gi;
        hist.clear(); focus = -1; called = -1; blocked_recent = 0;
    }

    Action model_action(const Game& g, int i) {
        Action a;
        const Player& p = g.p[i];
        int k = g.nearest(i);
        if (k < 0 || p.st == S_KO) return a;
        const Player& q = g.p[k];
        a.face = q.x >= p.x ? 1 : -1;
        // 重建延迟时只延续已经观察到的动作，不替敌人凭空新增出招。
        if (p.st == S_GUARD) a.act = A_GUARD;
        else if (p.st == S_IDLE) {
            if (p.plat == -2) a.mx = isign(p.vx);
            else if (iabs(p.vx) > 20) a.mx = isign(p.vx);
        }
        return a;
    }

    Game estimate(const Obs& o) {
        const GameInfo& gi = info();
        int d = (int)imin(gi.cf.delay, o.t);
        if (d <= 0 || hist.empty()) return Game(gi, o);
        i64 oldt = o.t - d;
        if (oldt < hist.front().o.t || oldt > hist.back().o.t) return Game(gi, o);
        const Frame& f = hist[(size_t)(oldt - hist.front().o.t)];
        Obs b = o;
        b.t = oldt;
        for (int j = 0; j < o.n; ++j) b.p[j] = o.ally(j) ? f.o.p[j] : o.p[j];
        b.objs.clear();
        for (const Obj& w : o.objs) if (!o.ally((int)w.owner)) b.objs.push_back(w);
        for (const Obj& w : f.o.objs) if (o.ally((int)w.owner)) b.objs.push_back(w);
        Game g(gi, b);
        for (i64 s = oldt; s < o.t; ++s) {
            Action act[MAXP];
            for (int j = 0; j < o.n; ++j) {
                if (j == o.seat) act[j] = hist[(size_t)(s - hist.front().o.t)].a;
                else act[j] = model_action(g, j);
            }
            g.step(act);
        }
        return g;
    }

    int pick_target(const Game& g, const Obs& o) {
        int me = o.seat, best = -1;
        i64 bs = 0;
        for (int j = 0; j < g.n; ++j) {
            if (j == me || o.ally(j) || !g.alive(j)) continue;
            const Player& q = g.p[j];
            i64 d = iabs(q.x - g.p[me].x) + iabs(q.y - g.p[me].y);
            i64 s = d + q.hp / 2;
            if (is_attack(q.st) && d < 2600) s -= 1300;
            if (g.cf.mode == 2 && g.cf.boss >= 0 && j == g.cf.boss && g.cf.boss != me) s -= 1800;
            if (j == called) s -= 1400;
            if (j == focus) s -= 500;
            if (best < 0 || s < bs) best = j, bs = s;
        }
        return best;
    }

    bool ally_in_line(const Game& g, int seat, int target, i64 range, i64 ytol) const {
        const Player& me = g.p[seat];
        const Player& q = g.p[target];
        int dir = q.x >= me.x ? 1 : -1;
        for (int j = 0; j < g.n; ++j) {
            if (j == seat || j == target || !g.alive(j) || team(g.cf, j) != team(g.cf, seat)) continue;
            const Player& a = g.p[j];
            i64 dx = (a.x - me.x) * dir;
            if (dx >= -200 && dx <= range + g.cf.half_w && iabs(a.y - me.y) <= ytol) return true;
        }
        return false;
    }

    bool super_ok(const Game& g, int seat, int k) const {
        if (k < 0 || !g.alive(k)) return false;
        const Player& me = g.p[seat], &q = g.p[k];
        i64 dx = iabs(q.x - me.x), dy = iabs(q.y - me.y);
        if (g.invul(q)) return false;
        switch (me.skill) {
            case K_CHAIN: return dx < 12500 && dy < 2300 && !ally_in_line(g, seat, k, 12500, 2200);
            case K_BLINK: return dx < 6800;
            case K_RUSH: return dx < 7000 && dy < 1800 && !ally_in_line(g, seat, k, 7000, 1700);
            case K_WAVE: return dy < 1300 && !ally_in_line(g, seat, k, 30000, 1500);
            case K_MINE: return dx < 8500 && dy < 1000 && !ally_in_line(g, seat, k, 9000, 1800);
            case K_COUNTER: return dx < 2400 && dy < 1500;
        }
        return false;
    }

    Action decide(const Obs& o) {
        Action out;
        if (o.t == 0) {
            out.say = "武林大会";
            out.last_words = "再来";
            out.victory = "天下武功唯快不破";
        }
        called = -1;
        for (int j = 0; j < o.n; ++j) {
            const Message& m = o.inbox[j];
            if (m.intent >= 1 && m.target >= 0 && m.target < o.n && !o.ally(m.target)) called = m.target;
        }
        Game g = estimate(o);
        int me = o.seat;
        Player& p = g.p[me];
        int k = pick_target(g, o);
        if (k < 0) { hist.push_back({o, out}); return out; }
        focus = k;
        Player& q = g.p[k];
        const Config& cf = g.cf;
        i64 dx = iabs(q.x - p.x), dy = q.y - p.y;
        int dir = q.x >= p.x ? 1 : -1;
        out.face = dir;
        if (o.grouped) out.msg = Message{1, 0, k};
        if (is_attack(p.st) && p.hit == 2) blocked_recent = 10;
        else if (blocked_recent > 0) --blocked_recent;

        // 受击时优先用替身脱离连段；倒地和必倒地状态不能替身。
        if ((p.st == S_HIT || p.st == S_AIRHIT || p.st == S_PULLED) && !p.kd && p.en >= cf.en_bar &&
            (p.st == S_PULLED || (p.combo >= 2 && (p.hp < 700 || p.en >= 2 * cf.en_bar)))) {
            out.act = A_BURST; out.face = 0;
            hist.push_back({o, out}); return out;
        }
        // 自己的 hit 是实时信息：命中后才续招，满能量优先接大招。
        int am = attack_move(p.st);
        if (am >= 0 && p.hit && p.f > g.mv(am).s) {
            if (p.en >= 3 * cf.en_bar && super_ok(g, me, k)) {
                out.act = A_SUPER; out.say = p.skill == K_MINE ? "地裂乾坤" : (p.skill == K_WAVE ? "气贯长虹" : "武林绝响");
            } else if (p.st == S_L1 || p.st == S_L2) {
                out.act = A_LIGHT;
                if (p.hit == 2 && p.st == S_L2 && p.en >= cf.en_bar && p.scd == 0) out.act = A_SKILL;
            } else if (p.st == S_AIRL) out.act = A_HEAVY;
            else if (p.st == S_UPPER && p.hit == 1 && p.f > g.mv(M_UPPER).s + g.mv(M_UPPER).a) {
                out.act = A_NONE; out.my = 1; out.mx = dir;
            } else if ((p.st == S_L1 || p.st == S_L2) && p.en >= cf.en_bar && p.scd == 0 && super_ok(g, me, k)) out.act = A_SKILL;
            hist.push_back({o, out}); return out;
        }
        if (p.st != S_IDLE && p.st != S_GUARD) {
            hist.push_back({o, out}); return out;
        }

        // 延迟画面还在倒地/起身时，不假设对手已经可以安全集火。
        const Player& seen = o.p[k];
        if ((seen.st == S_DOWN || seen.st == S_GETUP || seen.tprot > 0) && dx < 3600) {
            out.mx = -dir; out.face = dir;
            if (p.dcd == 0 && (p.hp < 600 || info().skill[k] == K_CHAIN)) out.act = A_DASH;
            hist.push_back({o, out}); return out;
        }

        // 对已经推演到当前帧的慢招做反应；快招则靠下面的投防混淆。
        bool threatened = false, super_threat = false, throw_threat = false;
        bool counter_normal = false, counter_super = false, counter_user = false;
        for (int j = 0; j < g.n; ++j) {
            if (j == me || o.ally(j) || !g.alive(j)) continue;
            const Player& e = g.p[j];
            i64 d = iabs(e.x - p.x) + iabs(e.y - p.y);
            if (d > 3000) continue;
            if (e.st == S_SUPER && e.skill != K_COUNTER && e.f <= g.mv(M_XBLINK + e.skill).s + 2) super_threat = true;
            if (is_attack(e.st) || (e.st == S_SKILL && e.skill == K_RUSH)) threatened = true;
            if (e.st == S_SKILL && e.skill == K_COUNTER) counter_normal = true;
            if (e.st == S_SUPER && e.skill == K_COUNTER) counter_super = true;
            if (info().skill[j] == K_COUNTER && e.scd == 0 && d < 2800) counter_user = true;
            if (e.st == S_THROW && d < 1800) throw_threat = true;
        }
        // 敌方物件也按类型处理：波可防，光束/锁链/地裂要位移，地雷不要踩。
        for (int z = 0; z < g.no; ++z) {
            const Obj& w = g.o[z];
            if (w.owner == me || o.ally((int)w.owner)) continue;
            i64 ox = iabs(w.x - p.x), oy = iabs(w.y - p.y);
            int away = p.x >= w.x ? 1 : -1;
            if (w.kind == O_WAVE && ox < 2800 && oy < 1500) {
                if (p.plat >= -1) {
                    out.act = A_GUARD; out.mx = 0; out.face = w.x >= p.x ? 1 : -1;
                } else { out.mx = away; }
                hist.push_back({o, out}); return out;
            }
            if ((w.kind == O_BEAM || w.kind == O_ERUPT) && ox < 3600 && oy < 2200) {
                if (p.dcd == 0 && p.plat >= -1) { out.act = A_DASH; out.mx = away; }
                else { out.my = 1; out.mx = away; }
                hist.push_back({o, out}); return out;
            }
            if (w.kind == O_MINE && ox < 1100 && oy < 800) {
                if (p.plat >= -1) { out.my = 1; out.mx = away; }
                else out.mx = away;
                hist.push_back({o, out}); return out;
            }
            if (w.kind == O_CHAIN && ox < 1700 && oy < 1400) {
                if (p.dcd == 0 && p.plat >= -1) { out.act = A_DASH; out.mx = away; }
                else { out.my = 1; out.mx = away; }
                hist.push_back({o, out}); return out;
            }
        }
        if (super_threat && p.dcd == 0 && p.plat >= -1) {
            out.act = A_DASH; out.mx = -dir; out.face = dir;
            hist.push_back({o, out}); return out;
        }
        if (throw_threat && dx < 1500 && iabs(dy) < 500) {
            out.act = A_LIGHT; out.mx = 0;
            hist.push_back({o, out}); return out;
        }
        if (threatened && p.plat >= -1 && dx < 2300 && iabs(dy) < 1800) {
            out.act = A_GUARD; out.mx = 0; out.face = dir;
            hist.push_back({o, out}); return out;
        }

        // 满能量大招只在目标高度、距离和友伤检查都合适时释放。
        if (p.en >= 3 * cf.en_bar && super_ok(g, me, k) && p.plat >= -1) {
            bool many = false;
            for (int j = 0; j < g.n; ++j) if (j != me && !o.ally(j) && g.alive(j) &&
                iabs(g.p[j].x - p.x) < 4200 && iabs(g.p[j].y - p.y) < 1800) many = true;
            if (p.skill != K_COUNTER || threatened || many || dx < 1800) {
                out.act = A_SUPER; out.say = p.skill == K_MINE ? "地裂乾坤" : (p.skill == K_WAVE ? "气贯长虹" : "武林绝响"); out.mx = 0;
                hist.push_back({o, out}); return out;
            }
        }

        // 普通架势怕投，大招架势连投也接；地雷和光束不要去触碰近身架势。
        if ((counter_normal || counter_super) && dx < 2400 && iabs(dy) < 1000) {
            if (counter_normal && dx < 1450 && iabs(dy) < 500) {
                out.act = A_THROW; out.mx = dir;
            } else if (p.skill == K_MINE && p.en >= cf.en_bar && p.scd == 0) {
                out.act = A_SKILL; out.mx = 0;
            } else if (p.dcd == 0 && p.plat >= -1) {
                out.act = A_DASH; out.mx = -dir;
            } else out.mx = -dir;
            hist.push_back({o, out}); return out;
        }

        // 普通技能按当前携带类型选择距离，并避开队友站位。
        if (p.en >= cf.en_bar && p.scd == 0 && p.plat >= -1) {
            bool use = false;
            if (p.skill == K_CHAIN) use = dx > 1050 && dx < 9700 && iabs(dy) < 2100 && !ally_in_line(g, me, k, 9800, 2000);
            else if (p.skill == K_RUSH) use = dx > 1500 && dx < 6500 && iabs(dy) < 1000 && !ally_in_line(g, me, k, 6500, 1200);
            else if (p.skill == K_BLINK) use = dx > 1800 && dx < 6800;
            else if (p.skill == K_WAVE) use = dx > 2600 && iabs(dy) < 700 && !ally_in_line(g, me, k, 30000, 1000);
            else if (p.skill == K_MINE) use = dx < 3500 && iabs(dy) < 700 && !ally_in_line(g, me, k, 1800, 1000);
            else if (p.skill == K_COUNTER) use = threatened && dx < 2200;
            if (use && !g.invul(q)) {
                out.act = A_SKILL; out.mx = 0;
                hist.push_back({o, out}); return out;
            }
        }

        // 空中追打与下砸。
        if (p.plat == -2) {
            if (dx < 1500 && iabs(dy) < 1900) {
                if (dy < -500 && p.vy < 100) { out.act = A_HEAVY; out.my = -1; }
                else out.act = A_LIGHT;
            } else {
                out.mx = dir;
                if (dy > 500 && !p.jumps && p.jt >= cf.jump2_gap) out.my = 1;
            }
            hist.push_back({o, out}); return out;
        }

        if (info().skill[k] == K_COUNTER && q.scd == 0 && dx < 1450 && iabs(dy) < 500 &&
            (q.st == S_IDLE || q.st == S_GUARD) && q.tprot == 0 && (o.t / 8 + me) % 3 == 0) {
            out.act = A_THROW; out.mx = dir;
            hist.push_back({o, out}); return out;
        }

        // 挑飞专打跳进来的敌人；命中后的追跳在上面的连段分支处理。
        if (q.plat == -2 && dx < 1700 && dy > -1200 && dy < 2700 && p.plat >= -1 && !counter_user) {
            out.act = A_HEAVY; out.my = 1; out.mx = 0;
            hist.push_back({o, out}); return out;
        }
        if (q.st == S_BREAK && dx < 1800 && iabs(dy) < 700) {
            out.act = A_HEAVY; out.mx = 0;
            hist.push_back({o, out}); return out;
        }

        // 地面近身：防御者用投，其他情况以轻攻为主，被挡后才混入投技。
        if (dx < 1450 && iabs(dy) < 600) {
            if (ally_in_line(g, me, k, 1500, 700)) {
                out.mx = -dir; // 队友挡在身前时先错开，不盲目友伤。
            } else if (q.st == S_GUARD || q.st == S_GSTUN || q.st == S_BREAK) {
                out.act = A_THROW; out.mx = dir;
            } else if (q.st == S_DOWN || q.st == S_GETUP || g.invul(q)) {
                out.mx = -dir;
            } else if (blocked_recent > 0 && q.tprot == 0) {
                out.act = A_THROW; out.mx = dir; blocked_recent = 0;
            } else {
                out.act = A_LIGHT; out.mx = 0;
            }
            hist.push_back({o, out}); return out;
        }

        // 中距离用冲刺缩短距离；远距离读取平台高度，跳上或落下。
        if (dx < 3400 && iabs(dy) < 700 && p.dcd == 0 && !ally_in_line(g, me, k, 2500, 800)) {
            out.act = A_DASH; out.mx = dir;
        } else if (dy > 900) {
            out.my = 1; out.mx = dir;
        } else if (dy < -900 && p.plat >= 0 && dx < 3600) {
            out.my = -1; out.mx = dir;
        } else {
            out.mx = dx > 850 ? dir : 0;
            if (p.plat >= 0 && q.plat != p.plat && dx > 1300 && (o.t % 17 == 0)) out.my = 1;
        }
        // Boss 被围时不恋战，满能量优先打近处多人，平时保持机动。
        if (g.cf.mode == 2 && g.cf.boss == me && g.n > 2 && dx < 1200 && p.dcd == 0 && (o.t % 23 == 0)) {
            out.act = A_DASH; out.mx = -dir;
        }
        hist.push_back({o, out}); return out;
    }
};
FIGHT_MAIN(Bot)
