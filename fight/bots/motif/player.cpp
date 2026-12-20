// player.cpp —— 格斗对决 选手程序
#include "fight.hpp"
using namespace fight;

static const i64 DELAY = 6;

struct Bot {
    enum Fsm { F_FREE, F_CHAIN, F_RUSH, F_SUPER, F_GUARD, F_THROW, F_DASH, F_JUMP };
    static const int SKILL = K_RUSH;
    Fsm fsm = F_FREE;
    int chain = 0;
    int rush_sub = 0;
    int super_sub = 0;
    i64 rush_cd = 0, super_cd = 0, dash_cd = 0;
    i64 guard_t = -1;
    i64 last_hit = -1000;

    void reset() {
        fsm = F_FREE; chain = 0; rush_sub = 0; super_sub = 0;
        rush_cd = 0; super_cd = 0; dash_cd = 0; guard_t = -1; last_hit = -1000;
    }

    void init(const GameInfo& gi) {
        reset();
        (void)gi;
    }

    Action decide(const Obs& o) {
        Action a;
        const Config& cf = info().cf;
        const Player& me = o.me();
        const i64 t = o.t;
        a.face = me.face;
        a.ok = true;

        int near = o.nearest();
        bool has = near >= 0;
        if (!has) { a.act = A_NONE; return a; }
        const Player* e = &o.p[near];
        bool ally = o.ally(near);
        i64 dx = e->x - me.x, dy = e->y - me.y;
        i64 adx = iabs(dx), ady = iabs(dy);
        bool fme = (dx >= 0 && me.face == 1) || (dx < 0 && me.face == -1);

        int e_act = 0;
        if (e->st == S_L1 || e->st == S_L2 || e->st == S_L3 || e->st == S_HEAVY ||
            e->st == S_UPPER || e->st == S_AIRL || e->st == S_AIRH || e->st == S_SLAM) {
            i64 mk = attack_move(e->st);
            i64 rem = info().cf.mv[mk].s + info().cf.mv[mk].a - e->f;
            if (rem >= 0 && rem < 6) e_act = 1;
            else if (rem >= 0) e_act = 2;
        } else if (e->st == S_SKILL) e_act = 3;
        else if (e->st == S_SUPER) e_act = 4;
        else if (e->st == S_GUARD || e->st == S_GSTUN || e->st == S_BREAK) e_act = 5;
        else if (e->st == S_THROW || e->st == S_THROWING) e_act = 6;

        // SUPER: when energy full and enemy in range
        if (me.en >= 3 * cf.en_bar && fsm == F_FREE && fme && adx < 2600 && ady < 1600) {
            a.act = A_SUPER; a.mx = 0; a.my = 0; super_sub = 1;
            return a;
        }

        // RUSH_CHAIN: when energy >= bar and rush ready
        if (me.en >= cf.en_bar && rush_cd <= t && me.scd <= 0 && fsm == F_FREE && fme && adx < 9000) {
            a.act = A_SKILL; a.mx = fme ? 1 : -1; a.face = fme ? 1 : -1;
            rush_sub = 1; rush_cd = t + info().cf.mv[M_RUSH].cd;
            return a;
        }

        // During rush active frames (sub 1 = startup done, in active)
        if (fsm == F_RUSH && rush_sub == 1 && me.hit == 0 && fme && adx < 9000) {
            // Continue rush if we hit (chain)
            if (me.hit == 1) {
                a.act = A_SKILL; a.mx = fme ? 1 : -1; a.face = fme ? 1 : -1;
                return a;
            }
            // Otherwise wait (rush recovery)
            if (me.f >= info().cf.mv[M_RUSH].s + info().cf.mv[M_RUSH].a) {
                rush_sub = 3;
            }
            a.act = A_NONE; return a;
        }

        // Rush recovery complete -> free
        if (fsm == F_RUSH && rush_sub == 3) {
            if (me.f >= info().cf.mv[M_RUSH].s + info().cf.mv[M_RUSH].r) {
                fsm = F_FREE; rush_sub = 0;
            }
            a.act = A_NONE; return a;
        }

        // GUARD: when energy low and enemy is attacking
        if (has && (me.en < cf.en_bar || me.scd > 0) && adx < 2200) {
            if (e_act == 1 || e_act == 2 || e_act == 5) { a.act = A_GUARD; a.mx = 0; a.my = 0; guard_t = t; return a; }
            a.act = A_GUARD; a.mx = 0; a.my = 0; guard_t = t; return a;
        }

        // THROW: when enemy is guarding and close
        if (fsm == F_FREE && has && fme && adx < 1500 && ady < 400 && me.st == S_IDLE) {
            if (e_act == 5) { a.act = A_THROW; a.mx = 0; a.my = 0; return a; }
        }

        // DASH: when enemy far and energy available
        if (me.en >= cf.en_bar && rush_cd <= t && dash_cd <= t && me.scd <= 0 && fsm == F_FREE) {
            if (fme && adx > 800 && ady < 1000) {
                a.act = A_DASH; a.mx = 1; a.face = 1;
                dash_cd = t + cf.dash_cd; return a;
            }
            if (!fme && adx > 800 && ady < 1000) {
                a.act = A_DASH; a.mx = -1; a.face = -1;
                dash_cd = t + cf.dash_cd; return a;
            }
        }

        // LIGHT_CHAIN: standard combo when close
        if (fsm == F_FREE && has && fme && adx < 1500 && ady < 700) {
            if (chain == 0) { a.act = A_LIGHT; chain = 1; fsm = F_CHAIN; return a; }
            if (chain == 1 && me.hit == 0 && me.st == S_L1 && me.f >= info().cf.mv[M_L1].s + info().cf.mv[M_L1].a) {
                a.act = A_LIGHT; chain = 2; return a;
            }
            if (chain == 2 && me.hit == 0 && me.st == S_L2 && me.f >= info().cf.mv[M_L2].s + info().cf.mv[M_L2].a) {
                a.act = A_LIGHT; chain = 0; fsm = F_FREE; return a;
            }
            if (chain == 2 && me.hit == 1 && me.st == S_L2) {
                a.act = A_LIGHT; chain = 0; fsm = F_FREE; last_hit = t; return a;
            }
            if (fsm == F_CHAIN && chain == 2) fsm = F_FREE;
        }

        // HEAVY: when energy and enemy in range
        if (fsm == F_FREE && has && fme && me.en >= 200 && me.scd <= 0 && me.hp > info().initial_hp(0) / 2 && adx < 1500 && ady < 700) {
            a.act = A_HEAVY; a.my = 0; return a;
        }

        // JUMP: when enemy far above
        if (ady > 1500 && me.st == S_IDLE) { a.my = 1; a.mx = fme ? 1 : -1; return a; }

        // Move toward enemy
        if (fme && adx > 300) a.mx = 1;
        else if (!fme && adx > 300) a.mx = -1;
        else if (ady > 500 && me.st == S_IDLE) a.my = 1;

        // Reset chain on hit
        if (me.hit == 1 && me.st == S_HIT && fme && adx < 1500 && ady < 700 && me.f >= info().cf.mv[M_L1].s + info().cf.mv[M_L1].a) {
            a.act = A_LIGHT; chain = 0; fsm = F_CHAIN; last_hit = t; return a;
        }

        a.act = A_NONE;
        return a;
    }
};

FIGHT_MAIN(Bot)