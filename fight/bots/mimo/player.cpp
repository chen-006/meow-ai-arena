// player.cpp —— 「白猿」格斗程序：预判 + 连段确认 + 攻防投三角 + 瞬身技能
#include "fight.hpp"
using namespace fight;

struct Bot {
    static const int SKILL = K_BLINK;

    i64 mGuard[MAXP] = {}, mAtk[MAXP] = {}, mTot[MAXP] = {};
    i64 lastSuperT = -1000, lastBlinkT = -1000;
    i64 rng = 12345;
    int guardHold = 0;

    const GameInfo* G = nullptr;

    void init(const GameInfo& gi) {
        G = &gi;
        for (int i = 0; i < MAXP; i++) { mGuard[i] = mAtk[i] = mTot[i] = 0; }
        guardHold = 0;
    }

    i64 rnd() { rng = rng * 6364136223846793005ULL + 1442695040888963407ULL; return (i64)((rng >> 33) & 0x7fffffff); }

    struct Ev {
        i64 x = 0, y = 0, vx = 0, vy = 0, st = 0, f = 0, len = 0, hp = 0, tprot = 0, plat = -1, hit = 0;
        int skill = 0;
        bool stuck = false, vuln = false, canBlk = false, guardish = false;
        bool stance = false, invulnNow = false;
        i64 vulnLeft = 0;          // 还会保持可打状态几步
        i64 threatIn = 999;
        bool throwThreat = false;
    };

    Ev est(const Obs& o, int k) const {
        const Config& cf = G->cf;
        const Player& E = o.p[k];
        Ev v;
        v.x = E.x; v.y = E.y; v.vx = E.vx; v.vy = E.vy;
        v.st = E.st; v.f = E.f; v.len = E.len; v.hp = E.hp;
        v.tprot = E.tprot; v.plat = E.plat; v.hit = E.hit; v.skill = E.skill;
        const i64 D = cf.delay;
        {
            i64 dx = E.vx * D;
            v.x = iclamp(E.x + dx, cf.half_w, G->M().w - cf.half_w);
            if (E.plat == -2 && E.st != S_SLAM && E.st != S_LOCKED && E.st != S_PULLED &&
                E.st != S_AIRHIT && E.st != S_THROWN) {
                i64 vy = E.vy, y = E.y;
                for (i64 s = 0; s < D; ++s) { vy -= cf.grav; y += vy; if (y < 0) { y = 0; vy = 0; break; } }
                v.y = y; v.vy = vy;
            } else if (E.plat == -2) {
                v.y = iclamp(E.y + E.vy * D, 0, G->M().h);
            }
        }
        const i64 f2 = E.f + D;
        const MoveData* M = cf.mv;
        switch (E.st) {
            case S_IDLE: case S_GUARD:
                v.canBlk = true; v.guardish = (E.st == S_GUARD); break;
            case S_L1: case S_L2: case S_L3: case S_HEAVY: case S_UPPER:
            case S_AIRL: case S_AIRH: case S_SLAM: {
                const int mk = attack_move(E.st);
                const MoveData& m = M[mk];
                if (E.len == 0 || f2 <= E.len) {
                    v.stuck = true;
                    if (E.len == 0 || f2 > m.s + m.a) { v.vuln = true; v.vulnLeft = E.len - f2; }
                    else { i64 tin = (m.s + 1) - f2; v.threatIn = tin <= 0 ? 0 : tin; }
                } else if (E.hit) {
                    v.threatIn = 4;
                } else {
                    v.vuln = true; v.canBlk = true; v.vulnLeft = 8;
                }
                break;
            }
            case S_THROW: {
                const MoveData& m = M[M_THROW];
                if (f2 <= E.len) {
                    v.stuck = true;
                    if (f2 <= m.s) { v.threatIn = (m.s + 1) - f2; v.throwThreat = true; }
                    else { v.vuln = true; v.vulnLeft = E.len - f2; }
                } else v.canBlk = true;
                break;
            }
            case S_THROWING: v.stuck = true; v.invulnNow = true; break;
            case S_THROWN: v.stuck = true; v.invulnNow = true; break;
            case S_DASH:
                if (f2 <= E.len) {
                    v.stuck = true;
                    if (f2 > cf.dash_inv) { v.vuln = true; v.vulnLeft = E.len - f2; }
                    else v.invulnNow = true;
                } else v.canBlk = true;
                break;
            case S_HIT: v.stuck = true; v.vuln = true; v.vulnLeft = E.len - f2; break;
            case S_AIRHIT: v.stuck = true; v.vuln = true; v.vulnLeft = E.len > 0 ? E.len - f2 : 40; break;
            case S_PULLED: v.stuck = true; v.vuln = true; v.vulnLeft = 20; break;
            case S_LOCKED: v.stuck = true; v.invulnNow = true; break;
            case S_DOWN: v.stuck = true; v.invulnNow = true; break;
            case S_GETUP: v.stuck = true; v.invulnNow = true; break;
            case S_GSTUN: v.stuck = true; v.guardish = true; break;
            case S_BREAK: v.stuck = true; v.vuln = true; v.vulnLeft = E.len - f2; break;
            case S_SKILL: {
                v.stuck = true;
                const int sk = E.skill;
                const MoveData& m = M[M_BLINK + sk];
                if (f2 <= E.len) {
                    if (sk == K_COUNTER) {
                        v.stance = (f2 > m.s && f2 <= m.s + m.a);
                        if (!v.stance && f2 > m.s + m.a) { v.vuln = true; v.vulnLeft = E.len - f2; }
                    } else if (sk == K_BLINK) {
                        if (f2 <= m.s) v.invulnNow = true;
                        else if (f2 > m.s + m.a) { v.vuln = true; v.vulnLeft = E.len - f2; }
                    } else if (f2 > m.s + m.a) {
                        v.vuln = true; v.vulnLeft = E.len - f2;
                    } else if (sk == K_RUSH || sk == K_CHAIN) {
                        i64 tin = (m.s + 1) - f2; v.threatIn = tin <= 0 ? 0 : tin;
                    }
                } else v.canBlk = true;
                break;
            }
            case S_SUPER: {
                v.stuck = true;
                const MoveData& m = M[M_XBLINK + E.skill];
                if (f2 <= E.len) {
                    if (E.skill == K_COUNTER) {
                        v.stance = (f2 > m.s && f2 <= m.s + m.a);
                        if (!v.stance && f2 > m.s + m.a) { v.vuln = true; v.vulnLeft = E.len - f2; }
                    } else if (f2 > m.s + m.a) {
                        v.vuln = true; v.vulnLeft = E.len - f2;
                    } else {
                        if (f2 <= m.s) v.invulnNow = true;
                        i64 tin = (m.s + 1) - f2; v.threatIn = tin <= 0 ? 0 : tin;
                    }
                } else v.canBlk = true;
                break;
            }
            case S_COUNTER: v.stuck = true; v.invulnNow = true; break;
            case S_BURST: v.stuck = true; v.invulnNow = true; break;
            case S_JUMPSQ: v.stuck = true; v.vuln = true; v.vulnLeft = E.len - f2; break;
            case S_LAND: v.stuck = true; v.vuln = true; v.vulnLeft = E.len - f2; break;
            default: v.canBlk = true; break;
        }
        return v;
    }

    i64 wakeupIn(const Obs& o, int k) const {
        const Player& E = o.p[k];
        const i64 D = G->cf.delay;
        const i64 f2 = E.f + D;
        if (E.st == S_DOWN) return E.len - f2 + G->cf.getup_t + 1;
        if (E.st == S_GETUP) return E.len - f2 + 1;
        return -1;
    }

    bool reach(const Config& cf, int mk, i64 mx, i64 my, i64 face, i64 ex, i64 ey) const {
        const MoveData& m = cf.mv[mk];
        i64 ax0 = mx + face * (face > 0 ? m.x0 : -m.x1);
        i64 ax1 = mx + face * (face > 0 ? m.x1 : -m.x0);
        if (ax0 > ax1) { i64 t = ax0; ax0 = ax1; ax1 = t; }
        if (ex + cf.half_w < ax0 || ex - cf.half_w > ax1) return false;
        i64 ay0 = my + m.y0, ay1 = my + m.y1;
        if (ay0 > ay1) { i64 t = ay0; ay0 = ay1; ay1 = t; }
        return !(ey + cf.body_h < ay0 || ey > ay1);
    }

    bool allyInWay(const Obs& o, int mk, i64 face) const {
        if (!o.grouped) return false;
        const Config& cf = G->cf;
        const Player& me = o.me();
        for (int j = 0; j < o.n; j++) {
            if (j == o.seat || !o.ally(j) || !o.alive(j)) continue;
            if (reach(cf, mk, me.x, me.y, face, o.p[j].x, o.p[j].y)) return true;
        }
        return false;
    }

    // 出招 mk（起手 s 帧后判定）现在按，能否打中（按敌人当前速度外推）
    bool willHit(const Obs& o, int tgt, int mk, i64 face) const {
        const Config& cf = G->cf;
        const Ev e = est(o, tgt);
        const Player& me = o.me();
        const MoveData& m = cf.mv[mk];
        i64 lead = m.s + 1;
        i64 ex = iclamp(e.x + e.vx * lead, cf.half_w, G->M().w - cf.half_w);
        if (mk == M_THROW) {
            return iabs(ex - me.x) <= m.x1 && iabs(e.y - me.y) <= 300 && me.plat >= -1;
        }
        return reach(cf, mk, me.x, me.y, face, ex, e.y);
    }

    int pick(const Obs& o) const {
        const Player& me = o.me();
        int best = -1; i64 bs = 0;
        for (int j = 0; j < o.n; j++) {
            if (o.ally(j) || !o.alive(j)) continue;
            i64 sc = iabs(o.p[j].x - me.x) + iabs(o.p[j].y - me.y) * 3 / 2;
            if (o.p[j].hp <= 220) sc -= 2600;
            if (best < 0 || sc < bs) best = j, bs = sc;
        }
        return best;
    }

    Action decide(const Obs& o) {
        const Config& cf = G->cf;
        const Player& me = o.me();
        Action a;

        if (o.t == 0) {
            a.say = "请指教！";
            a.last_words = "技不如人……";
            a.victory = "武林至尊，白猿在此";
        }

        for (int j = 0; j < o.n; j++) {
            if (o.ally(j)) continue;
            mTot[j] = mTot[j] * 62 / 64 + 1;
            i64 st = o.p[j].st;
            if (st == S_GUARD || st == S_GSTUN) mGuard[j] = mGuard[j] * 62 / 64 + 2;
            else mGuard[j] = mGuard[j] * 62 / 64;
            if (is_attack(st) || st == S_THROW || st == S_SKILL || st == S_SUPER)
                mAtk[j] = mAtk[j] * 62 / 64 + 2;
            else mAtk[j] = mAtk[j] * 62 / 64;
        }

        int tgt = pick(o);
        if (o.grouped && tgt >= 0) a.msg = Message{1, 0, tgt};

        // ---- 替身 ----
        if ((me.st == S_HIT || me.st == S_AIRHIT || me.st == S_PULLED) && !me.kd &&
            me.en >= cf.en_bar && me.combo >= 2 && me.hp < 450) {
            a.act = A_BURST;
            return a;
        }

        // ---- 连段取消 ----
        if (is_attack(me.st) && me.hit && me.f > cf.mv[attack_move(me.st)].s) {
            const i64 dx = tgt >= 0 ? iabs(o.p[tgt].x - me.x) : 99999;
            const Ev e = tgt >= 0 ? est(o, tgt) : Ev();
            const bool superOK = me.en >= 3 * cf.en_bar && o.t - lastSuperT > 80 && dx < 6800 &&
                                 !e.stance && !e.invulnNow;
            if (me.st == S_L1 || me.st == S_L2) {
                if (superOK) {
                    a.act = A_SUPER; a.say = "锁魂！"; lastSuperT = o.t;
                    return a;
                }
                // 被挡的轻拳取消成瞬身：无敌脱身绕后，躲开对方的反击
                if (me.hit == 2 && me.scd == 0 && me.en >= cf.en_bar && dx < 7000 &&
                    o.t - lastBlinkT > 150 && !e.stance) {
                    a.act = A_SKILL; lastBlinkT = o.t;
                    return a;
                }
                if (me.hit == 1) {
                    if (!allyInWay(o, M_HEAVY, me.face)) { a.act = A_HEAVY; return a; }
                    a.act = A_LIGHT; return a;
                }
                a.act = A_LIGHT;
                return a;
            }
            if (me.st == S_AIRL) {
                if (me.hit == 1) { a.act = A_HEAVY; return a; }
                a.act = A_LIGHT; return a;
            }
            return a;
        }
        if (me.st == S_UPPER && me.hit == 1 && me.f > cf.mv[M_UPPER].s + cf.mv[M_UPPER].a) {
            a.my = 1;
            return a;
        }
        if (!can_act(me)) return a;

        if (tgt < 0) { a.face = me.face; return a; }
        const Ev e = est(o, tgt);

        i64 dir = e.x >= me.x ? 1 : -1;
        a.face = dir;
        const i64 dx = e.x - me.x, adx = iabs(dx), dy = e.y - me.y;
        const bool ground = me.plat >= -1;
        const bool sameLevel = iabs(dy) < 1400;
        i64 atkR = mTot[tgt] ? mAtk[tgt] * 100 / mTot[tgt] : 0;
        i64 grdR = mTot[tgt] ? mGuard[tgt] * 100 / mTot[tgt] : 0;

        // ---- 敌方大招躲避 ----
        if (e.st == S_SUPER && e.threatIn <= 6 && e.threatIn >= 0 && !e.stance) {
            if (ground && me.dcd == 0 && e.threatIn <= 3 && adx < 6000) {
                a.act = A_DASH; a.mx = (adx > 2200 ? dir : -dir);
                return a;
            }
            if (ground && e.threatIn <= 2) { a.my = 1; a.mx = -dir; return a; }
        }
        // ---- 飞行道具 / 地雷 ----
        for (const Obj& w : o.objs) {
            if (w.kind == O_WAVE && !o.ally((int)w.owner)) {
                i64 tth = 999;
                if (w.vx > 0 && me.x > w.x && me.x - w.x < 4200) tth = (me.x - w.x) / w.vx;
                if (w.vx < 0 && me.x < w.x && w.x - me.x < 4200) tth = (w.x - me.x) / (-w.vx);
                if (tth <= 3 && iabs(w.y - (me.y + 900)) < 1500) {
                    if (me.dcd == 0 && ground) { a.act = A_DASH; a.mx = dir; return a; }
                    if (ground) { a.act = A_GUARD; return a; }
                }
            }
            if (w.kind == O_MINE && !o.ally((int)w.owner) && iabs(w.x - me.x) < 900 &&
                iabs(w.y - me.y) < 800 && ground) {
                a.mx = -dir; a.my = 1;
                return a;
            }
        }

        // ---- 对空挑飞：挑飞期间空中攻击打不到我（引擎保证），专打跳进来的人 ----
        if (ground && e.plat == -2 && dy > -200 && dy < 2600 && adx < 1250 && e.vy < 250 &&
            !e.invulnNow && willHit(o, tgt, M_UPPER, dir) && !allyInWay(o, M_UPPER, dir)) {
            a.act = A_HEAVY; a.my = 1;
            return a;
        }

        // ---- 对手锁链：瞬身闪或跳起躲 ----
        if (e.st == S_SKILL && e.skill == K_CHAIN && e.threatIn <= 4 && !e.invulnNow) {
            if (me.scd == 0 && me.en >= cf.en_bar) { a.act = A_SKILL; lastBlinkT = o.t; return a; }
            if (me.dcd == 0 && ground) { a.act = A_DASH; a.mx = -dir; return a; }
            if (ground) { a.my = 1; a.mx = dir; return a; }
        }
        if (o.p[tgt].skill == K_CHAIN && o.p[tgt].scd == 0 && adx > 2600 && adx < 11500 && sameLevel && ground) {
            if (me.scd == 0 && me.en >= cf.en_bar && o.t - lastBlinkT > 60) {
                a.act = A_SKILL; lastBlinkT = o.t; return a;
            }
            a.my = 1; a.mx = dir;      // 跳进躲锁链
            return a;
        }

        // ---- 威胁防御 ----
        if (e.threatIn <= 2 && e.threatIn >= 0 && adx < 2100 && sameLevel) {
            if (e.throwThreat) { a.act = A_LIGHT; return a; }
            if (ground) { a.act = A_GUARD; guardHold = 8; return a; }
        }

        // ---- 架势：不打，投或等 ----
        if (e.stance) {
            if (adx < 1150 && sameLevel && ground && e.tprot == 0 &&
                o.p[tgt].st != S_SUPER && willHit(o, tgt, M_THROW, dir)) {
                a.act = A_THROW; return a;
            }
            if (adx < 1800) { a.mx = -dir; return a; }
            a.mx = 0;
            return a;
        }

        // ---- 敌人无敌：压起身用轻拳盖住起身瞬间，其余先贴近 ----
        if (e.invulnNow) {
            i64 wu = wakeupIn(o, tgt);
            if (adx < 1300 && wu >= 0 && wu <= 7) {
                a.act = A_LIGHT;
                return a;
            }
            a.mx = (adx > 1300 ? dir : 0);
            return a;
        }

        // ---- 可惩罚：白打 ----
        if (e.vuln && adx < 10300 && sameLevel) {
            // 大招惩罚（长时间硬直）：大招锁人 7 米内必中
            if (e.vulnLeft >= 14 && me.en >= 3 * cf.en_bar && o.t - lastSuperT > 80 &&
                adx < 6800 && ground && !e.stance) {
                a.act = A_SUPER; a.say = "中计了！"; lastSuperT = o.t;
                return a;
            }
            if (adx >= 1300) {
                if (me.scd == 0 && me.en >= cf.en_bar && adx < 6800 && o.t - lastBlinkT > 100) {
                    a.act = A_SKILL; lastBlinkT = o.t;
                    return a;
                }
                if (!ground) { a.mx = dir; return a; }
                if (me.dcd == 0 && adx < 5200) { a.act = A_DASH; a.mx = dir; return a; }
                a.mx = dir;
                return a;
            }
            if (!ground) {
                a.act = A_LIGHT; return a;
            }
            if (!allyInWay(o, M_L1, dir)) { a.act = A_LIGHT; return a; }
            a.mx = dir;
            return a;
        }

        // 空中攻击
        if (!ground) {
            if (e.plat == -2 && adx < 1250 && sameLevel && !e.invulnNow) {
                a.act = A_LIGHT; return a;
            }
            a.mx = dir;
            if (dy > 1200 && me.jumps == 0 && me.jt >= cf.jump2_gap) a.my = 1;
            return a;
        }

        // ---- 高度差处理 ----
        if (!sameLevel) {
            if (dy > 1200) { a.my = 1; a.mx = dir; return a; }
            if (dy < -1200 && me.plat >= 0) { a.my = -1; return a; }
            if (dy < -1200) { a.mx = dir; return a; }
        }

        // ---- 远距离：瞬身近身（出现在对手背后）----
        if (adx > 1300) {
            if (me.scd == 0 && me.en >= cf.en_bar && adx > 2800 && adx < 6800 &&
                sameLevel && !e.stance && o.t - lastBlinkT > 150 &&
                o.p[tgt].st != S_DOWN && o.p[tgt].st != S_GETUP) {
                a.act = A_SKILL; lastBlinkT = o.t;
                return a;
            }
            if (me.dcd == 0 && adx > 2000 && adx < 5200 && sameLevel && e.threatIn > 3) {
                a.act = A_DASH; a.mx = dir;
                return a;
            }
            a.mx = dir;
            return a;
        }

        // ---- 贴身：轻拳为主，穿插投和防 ----
        i64 r = rnd() % 100;
        if (e.guardish && e.tprot == 0 && iabs(o.p[tgt].x - me.x) < 1150) { a.act = A_THROW; return a; }
        if (iabs(o.p[tgt].x - me.x) < 1300 && !allyInWay(o, M_L1, dir)) {
            a.act = A_LIGHT;
            return a;
        }
        if (e.tprot == 0 && iabs(o.p[tgt].x - me.x) < 1150 && r < 25) { a.act = A_THROW; return a; }
        if (grdR > 30 && e.tprot == 0 && r < 55 && iabs(o.p[tgt].x - me.x) < 1150) { a.act = A_THROW; return a; }
        a.mx = dir;
        return a;
    }
};

FIGHT_MAIN(Bot)
