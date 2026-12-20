#include "fight.hpp"
using namespace fight;
struct Bot {
    static const int SKILL = K_COUNTER;
    static int stored_mode;
    static int stored_boss;
    static int stored_n;
    static int stored_skill[6];
    void init(const GameInfo& gi) {
        stored_mode = gi.cf.mode;
        stored_boss = gi.boss();
        stored_n = gi.n;
        for (int i = 0; i < 6; ++i) stored_skill[i] = gi.skill[i];
    }
    Action decide(const Obs& o) {
        const Config& cf = info().cf;
        const Player& me = o.me();
        const int t = o.t;
        const int total = o.n;
        bool hasAlly = false;
        for (int j = 0; j < total; ++j)
            if (j != o.seat && o.side[j] == o.side[o.seat]) { hasAlly = true; break; }
        const bool isTeam = hasAlly;
        int target = o.nearest();
        if (stored_mode == 2 && stored_boss >= 0 && stored_boss != o.seat) {
            for (int j = 0; j < total; ++j)
                if (!o.ally(j) && o.alive(j) && j == stored_boss) { target = j; break; }
        }
        const Player* opp = (target >= 0) ? &o.p[target] : &me;
        const bool onGround = me.plat >= -1 && me.plat != -2;
        Action a;
        a.mx = 0; a.my = 0; a.act = A_NONE; a.face = 0;
        if (me.st == S_L1 || me.st == S_L2 || me.st == S_L3) {
            a.act = A_LIGHT; a.mx = 0; a.my = 0;
        } else if (me.st == S_HEAVY) {
            a.act = A_NONE; a.mx = 0; a.my = 0;
        } else if (me.st == S_UPPER) {
            a.act = A_NONE; a.mx = 0; a.my = 0;
        } else if (me.st == S_AIRL) {
            a.act = A_LIGHT; a.mx = 0; a.my = 1;
        } else if (me.st == S_AIRH) {
            a.act = A_HEAVY; a.mx = 0; a.my = 1;
        } else if (me.st == S_SLAM) {
            a.act = A_HEAVY; a.mx = 0; a.my = -1;
        } else if (me.st == S_THROW || me.st == S_THROWING || me.st == S_THROWN) {
            a.act = A_NONE; a.mx = 0; a.my = 0;
        } else if (me.st == S_DASH) {
            a.act = A_NONE; a.mx = 0; a.my = 0;
        } else if (me.st == S_HIT || me.st == S_AIRHIT) {
            a.act = A_GUARD;
            a.face = (me.x < opp->x ? 1 : -1);
        } else if (me.st == S_GSTUN || me.st == S_BREAK) {
            if (me.st == S_BREAK && me.en >= cf.en_bar) a.act = A_BURST;
            else a.act = A_NONE;
            a.mx = 0; a.my = 0;
        } else if (me.st == S_SKILL || me.st == S_SUPER || me.st == S_COUNTER || me.st == S_BURST) {
            a.act = A_NONE; a.mx = 0; a.my = 0;
        } else if (me.st == S_IDLE || me.st == S_GUARD) {
            a.mx = 0; a.my = 0;
            i64 dx_val = iabs(opp->x - me.x);
            i64 dy_val = opp->y - me.y;
            if (me.gd <= 0) {
                a.act = A_GUARD;
                a.face = (me.x < opp->x ? 1 : -1);
            } else if (dx_val < 800) {
                a.act = A_GUARD;
                a.face = (me.x < opp->x ? 1 : -1);
            } else if (me.en < 1200 && dx_val < 1500) {
                a.act = A_GUARD;
                a.face = (me.x < opp->x ? 1 : -1);
            } else if (!o.ally(target) && onGround) {
                if (dy_val > 1800) {
                    a.my = 1;
                    a.mx = (opp->x >= me.x ? 1 : -1);
                    a.face = (opp->x >= me.x ? 1 : -1);
                } else if (dy_val < -1800 && me.plat >= 0) {
                    a.my = -1;
                    a.mx = 0;
                } else if (dx_val < 800 && me.en >= cf.en_bar) {
                    a.act = A_LIGHT;
                    a.face = (opp->x >= me.x ? 1 : -1);
                } else if (dx_val < 1200 && me.en >= cf.en_bar) {
                    a.act = A_DASH;
                    a.mx = (opp->x >= me.x ? 1 : -1);
                    a.face = (opp->x >= me.x ? 1 : -1);
                } else if (dx_val < 1800 && me.en >= cf.en_bar) {
                    a.act = A_LIGHT;
                    a.face = (opp->x >= me.x ? 1 : -1);
                } else if (dx_val < 2500 && me.en >= cf.en_bar * 2 && me.scd == 0) {
                    a.act = A_SKILL;
                    a.mx = 0;
                } else if (dx_val < 3000 && iabs(dy_val) < 1500) {
                    a.act = A_THROW;
                    a.face = (opp->x >= me.x ? 1 : -1);
                } else {
                    a.mx = (opp->x >= me.x ? 1 : -1);
                    a.face = (opp->x >= me.x ? 1 : -1);
                }
            } else if (!onGround && me.vy > 0) {
                a.mx = 0;
            } else {
                a.mx = (opp->x >= me.x ? 1 : -1);
                a.face = (opp->x >= me.x ? 1 : -1);
            }
        } else {
            a.act = A_NONE; a.mx = 0; a.my = 0; a.face = 0;
        }
        if (isTeam && target >= 0 && !o.ally(target)) {
            a.msg = Message{1, 0, target};
        }
        if (t == 0) {
            a.say = "武林大会开打";
        }
        return a;
    }
};
int Bot::stored_mode = 0;
int Bot::stored_boss = 0;
int Bot::stored_n = 0;
int Bot::stored_skill[6] = {0};
FIGHT_MAIN(Bot)
