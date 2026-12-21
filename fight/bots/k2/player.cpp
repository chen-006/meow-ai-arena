// player.cpp ——《格斗对决》选手程序 v1（可跑版本）
// 思路：带瞬身（K_BLINK）。核心是一个“估计敌人现在在干什么”的预测模块：
//   敌人只被看到 6 步以前的状态。带帧数的状态（出招/受击/倒地/架势）直接把帧数 +6，
//   就知道他现在大概在哪一帧、是否仍在硬直；空闲/防御则按看到的位移速度外推 6 步。
//   由此，对“看得见的后招”（重、挑飞、突进斩等）能算出第几步会打到我，按步数差
//   安置冲刺（前 4 帧无敌）闪避；看不到的快招（轻攻击/投技）靠间距 plus 对方最近
//   的出招倾向（防得多就投、乱投就打）应对。
//   进攻：确认命中走轻1→轻2→（有大招）大招/轻3；空中轻→空重；瞬身绕到敌人身后
//         投技（投破防御）或轻1；大招横向 ≤7 米锁人，对空档/刚收招/防御过不了的
//         敌人放大；挨打要替身。组队局给队友发进攻消息。
// 读 info().cf 数值，不写死；所有形式（对战/混战/组队/Boss）都用同一套逻辑。
#include "fight.hpp"
using namespace fight;
#include <chrono>
using Clock = std::chrono::steady_clock;

struct Bot {
    static const int SKILL = K_BLINK;

    const Config* c = nullptr;
    const Map* md = nullptr;
    int seat = 0, n = 2, mode = 0, skill = 0, boss = -1;
    Player oh[MAXP][20];   // oh[p][r]: r=0 是上一步收到的 p 号那格（t-7 的状态），往后更老
    int ohn = 0;
    i64 blink_at = -1000;
    i64 guard_until = -1;
    std::string last_words, victory, open_say;

    void init(const GameInfo& gi) {
        c = &gi.cf;
        md = &gi.M();
        seat = gi.me(); n = gi.n; mode = gi.cf.mode; skill = SKILL; boss = gi.boss();
        open_say = "江湖后会有期";
        last_words = "好战";
        victory = "败军之将";
    }
    i64 floor_y(i64 x) const {
        i64 best = 0;
        for (const Plat& q : md->plats)
            if (x >= q.x0 && x <= q.x1 && q.y > best) best = q.y;
        return best;
    }
    i64 wall_lo(i64 t) const { return shrink_lo(*c, md->w, t) + c->half_w; }
    i64 wall_hi(i64 t) const { return md->w - shrink_lo(*c, md->w, t) - c->half_w; }
    bool can_jump_to(i64 x, i64 ty) const { return ty - floor_y(x) <= 2950; }
    double pr(i64 t, int a, int b) const {
        u64 h = (u64)(t + seat * 31) * 0x9E3779B97F4A7C15ULL ^ (u64)(a * 131 + b * 17 + 7);
        h ^= h >> 29; h *= 0xBF58476D1CE4E5B9ULL; h ^= h >> 32;
        return (h & 0xFFFFFFFFULL) / 4294967296.0;
    }

    // 在 (x) 处、攻击者面朝 direction、脚底 y、判定框 (x0..x1, y0..y1) 时能打到 me 吗
    bool box(const Player& me, i64 x, int dir, i64 y, i64 x0, i64 x1, i64 y0, i64 y1) const {
        i64 ax0 = x + dir * x0, ax1 = x + dir * x1;
        if (ax0 > ax1) std::swap(ax0, ax1);
        return ax0 <= me.x + c->half_w && me.x - c->half_w <= ax1 &&
               y + y0 <= me.y + c->body_h && me.y <= y + y1;
    }

    struct E {
        i64 x = 0, y = 0;
        int st = S_IDLE;
        i64 f = 1;              // 估计的现在帧
        bool busy = false;      // 仍在硬直/出招/技能里
        bool aerial = false;
        bool dead = false;
        i64 grd = 0, idn = 0, thw = 0, atk = 0;
        bool stance = false;    // 架势反击状态
        int sk = 0;
        i64 rec = 0;            // busy 结束到现在约几格（0 = 仍在 busy）
    };

    E est_enemy(const Obs& o, int j) const {
        E e;
        const Player& b6 = o.p[j];
        e.sk = (int)b6.skill;
        if (b6.st == S_KO || b6.hp <= 0) { e.dead = true; e.st = S_KO; return e; }
        const Player& b7 = (ohn > 0 ? oh[j][0] : b6);
        i64 dxo = b6.x - b7.x, dyo = b6.y - b7.y;
        bool idleLike = (b6.st == S_IDLE || b6.st == S_GUARD);
        e.x = iclamp(b6.x + iclamp(dxo, idleLike ? -330 : -660, idleLike ? 330 : 660),
                     wall_lo(o.t + 2), wall_hi(o.t + 2));
        e.y = iclamp(b6.y + iclamp(dyo, -1800, idleLike ? 800 : 600), 0, md->h - c->body_h);
        e.f = b6.f + c->delay;
        e.st = b6.st;
        if (idleLike) {
            e.busy = false; e.rec = 0; e.aerial = b6.plat == -2;
        } else {
            switch (b6.st) {
                case S_JUMPSQ: e.busy = false; e.aerial = e.f > c->jump_pre; break;
                case S_LAND: e.busy = e.f <= c->jump_land; e.rec = e.f > c->jump_land ? e.f - c->jump_land : 0; break;
                case S_THROW: e.busy = e.f <= b6.len; e.rec = e.f > b6.len ? e.f - b6.len : 0; e.thw += 2; break;
                case S_THROWING: e.busy = true; e.thw += 2; break;
                case S_THROWN: e.busy = e.f <= 24 + c->down_t; e.aerial = e.f <= 24; break;
                case S_DASH: e.busy = b6.len > 0 && e.f <= b6.len; e.rec = (b6.len > 0 && e.f > b6.len) ? e.f - b6.len : 0; break;
                case S_GSTUN: e.busy = b6.len > 0 && e.f <= b6.len; e.rec = (b6.len > 0 && e.f > b6.len) ? e.f - b6.len : 0; break;
                case S_BREAK: e.busy = e.f <= c->break_t; e.rec = e.f > c->break_t ? e.f - c->break_t : 0; break;
                case S_DOWN: e.busy = e.f <= c->down_t + c->getup_t; break;
                case S_GETUP: e.busy = e.f <= c->getup_t; e.rec = e.f > c->getup_t ? e.f - c->getup_t : 0; break;
                case S_COUNTER: e.busy = e.f <= c->mv[M_COUNTER].rh + 2; break;
                case S_BURST: e.busy = e.f <= c->burst_t; e.rec = e.f > c->burst_t ? e.f - c->burst_t : 0; break;
                default: {
                    e.busy = b6.len > 0 && e.f <= b6.len;
                    if (hurt_state(b6.st)) e.busy = b6.len == 0 || e.f <= b6.len + 2;
                    e.rec = e.busy ? 0 : (b6.len > 0 ? e.f - b6.len : 0);
                    if (b6.st == S_SKILL && e.sk == K_COUNTER) {
                        const MoveData& m = c->mv[M_COUNTER];
                        e.stance = b6.f > m.s && b6.f <= m.s + m.a + 2;
                    }
                    if (b6.st == S_SUPER && e.sk == K_COUNTER) {
                        const MoveData& m = c->mv[M_XCOUNTER];
                        e.stance = b6.f > m.s && b6.f <= m.s + m.a + 2;
                    }
                    e.aerial = b6.plat == -2 && !is_attack(b6.st);
                }
            }
        }
        int cnt = 0;
        for (int r = 0; r < ohn && cnt < 18; ++r, ++cnt) {
            int st = oh[j][r].st;
            if (st == S_GUARD || st == S_GSTUN) ++e.grd;
            else if (st == S_IDLE) ++e.idn;
            else if (st == S_THROW) ++e.thw;
            else if (is_attack(st)) ++e.atk;
        }
        if (e.grd + e.idn + e.thw + e.atk == 0) { e.idn = 1; }
        return e;
    }

    // 威胁: k=1 冲刺无敌躲招 / k=2 起跳躲东西 / k=3 就地防 / k=4 别动(架势/大招起手) / k=5 转身面对
    struct Thr { int k = 0; i64 at = -1; i64 dir = 1; };

    Thr threat(const Obs& o, int j, const E& e, const Player& me) const {
        Thr r;
        const Player& b6 = o.p[j];
        int mk = attack_move(b6.st);
        auto hit_at = [&](i64 S0, const MoveData& mv)->std::pair<i64,i64> {
            return { S0 + mv.s, S0 + mv.s + mv.a - 1 };   // 首/末命中格
        };
        auto away = [&](const Player& targetPos) { return isign(me.x - targetPos.x) ? isign(me.x - targetPos.x) : -b6.face; };
        if (mk >= 0) {
            const MoveData& m = c->mv[mk];
            i64 S = o.t - b6.f - 5;
            auto [h0, h1] = hit_at(S, m);
            if (h1 < o.t) return r;
            i64 T = imax(h0, o.t);
            if (T > o.t + 12) return r;
            if (box(me, e.x, (int)b6.face, e.y, m.x0, m.x1, m.y0, m.y1)) {
                r.k = 1; r.at = T; r.dir = away_safe(me, e);
                return r;
            }
            return r;
        }
        if (b6.st == S_SKILL) {
            if (e.sk == K_RUSH) {
                const MoveData& m = c->mv[M_RUSH];
                i64 S = o.t - b6.f - 5;
                auto [h0, h1] = hit_at(S, m);
                if (h1 < o.t) return r;
                i64 T = imax(h0, o.t);
                if (T > o.t + 14) return r;
                i64 xT = iclamp(e.x + (int)b6.face * iclamp(650 * iclamp(T - o.t, 0, 14), 0, 1980), wall_lo(T), wall_hi(T));
                if (box(me, xT, (int)b6.face, e.y, m.x0, m.x1, m.y0, m.y1)) {
                    r.k = 1; r.at = T; r.dir = away_safe(me, e);
                    return r;
                }
                return r;
            }
            if (e.sk == K_COUNTER && e.stance) { r.k = 4; r.at = o.t + 2; return r; }
            if (e.sk == K_BLINK && iabs(e.x - me.x) <= 1600)
                { r.k = 5; r.at = o.t; r.dir = isign(e.x - me.x); return r; }
        }
        if (b6.st == S_SUPER) {
            r.k = 4; r.at = o.t + 2; r.dir = -b6.face;
            return r;
        }
        return r;
    }
    i64 away_safe(const Player& me, const E& e) const { return isign(me.x - e.x) ? isign(me.x - e.x) : 1; }

    Action decide(const Obs& o) {
        Action a;
        const Player& me = o.me();
        E es[MAXP];
        for (int j = 0; j < n; ++j) if (j != seat && o.alive(j) && !o.ally(j)) es[j] = est_enemy(o, j);

        if (o.t == 0) { a.say = open_say; a.last_words = last_words; a.victory = victory; }
        if (me.st == S_KO) return a;

        // 历史进栈
        for (int j = 0; j < n; ++j) {
            for (int r = ohn; r > 0; --r) oh[j][r] = oh[j][r - 1];
            if (ohn < 19) ++ohn;
            oh[j][0] = o.p[j];
        }

        // 1) 挨打且有一格能量：替身
        if ((me.st == S_HIT || me.st == S_AIRHIT || me.st == S_PULLED) && !me.kd && me.en >= c->en_bar && me.combo >= 1) {
            a.act = A_BURST;
            return a;
        }

        // 2) 连段确认（自己的 hit 是实时的）
        if (me.hit >= 1) {
            int nxt = combo_link(me);
            if (nxt > 0) { a.act = nxt; return a; }
        }

        // 3) 地面自由：先处理威胁
        if (me.st == S_IDLE) {
            if (threat_response(o, me, es, a)) return a;
            if (proj_threat(o, me, es, a)) return a;
        }

        // 4) 进攻
        if (me.st == S_IDLE) return offense(o, me, es, a);
        if (me.plat == -2 && airborne_act(o, me, es, a)) return a;
        return a;
    }

    int combo_link(const Player& me) const {
        int st = (int)me.st;
        if (st == S_L1) return A_LIGHT;
        if (st == S_L2) return me.en >= 3 * c->en_bar ? A_SUPER : A_LIGHT;
        if (st == S_L3) return me.en >= 3 * c->en_bar ? A_SUPER : 0;
        if (st == S_AIRL) return A_HEAVY;
        return 0;
    }

    bool threat_response(const Obs& o, const Player& me, const E* es, Action& a) {
        Thr best; best.k = 0; best.at = o.t + 100;
        for (int j = 0; j < n; ++j) if (j != seat && o.alive(j) && !o.ally(j)) {
            Thr r = threat(o, j, es[j], me);
            if (r.k && (r.at < best.at || (r.at == best.at && r.k > best.k))) best = r;
        }
        if (!best.k) return false;
        if (best.k == 4) {                 // 架势 / 大招起手：退一小步，不出招
            a.mx = -best.dir;
            a.face = -best.dir;
            return true;
        }
        if (best.k == 5) {
            a.face = best.dir; a.mx = best.dir;
            return true;
        }
        // 慢招抵达：冲刺无敌
        if (me.dcd == 0) {
            if (o.t >= best.at - 1) {
                a.act = A_DASH;
                a.mx = best.dir;
                a.face = best.dir;
                guard_until = best.at + 2;
                return true;
            }
            a.mx = -best.dir;              // 提前后退
            a.face = best.dir;
            return true;
        }
        a.face = best.dir;                  // 冷却中：就位
        return true;
    }

    bool proj_threat(const Obs& o, const Player& me, const E* es, Action& a) {
        for (const Obj& w : o.objs) {
            if (w.kind != O_WAVE || w.owner == seat || o.ally((int)w.owner)) continue;
            i64 nx = w.x + c->delay * w.vx;
            i64 dist = iabs(nx - me.x) - c->half_w - c->mv[M_WAVE].rng;
            i64 arr = dist > 0 ? (dist + c->mv[M_WAVE].v - 1) / c->mv[M_WAVE].v : 0;
            if (me.plat >= -1 && w.y >= me.y + 350 && w.y <= me.y + 1500 && arr <= 4) {
                a.my = 1; a.mx = 0;
                return true;
            }
            if (arr <= 1 && me.plat >= -1) {
                a.act = A_GUARD;
                a.face = isign(w.x - w.vx - me.x);
                return true;
            }
        }
        for (const Obj& w : o.objs) {
            if (w.kind != O_CHAIN || w.owner == seat || o.ally((int)w.owner)) continue;
            i64 nx = w.x + c->delay * w.vx;
            i64 d1 = iabs(nx - me.x);
            if (w.y >= me.y - 600 && w.y <= me.y + 1600 && d1 <= 1300 && me.plat >= -1) {
                i64 arr = d1 / 900 + 1;
                if (arr <= 2) { a.act = A_DASH; a.mx = isign(me.x - nx); a.face = isign(me.x - nx); return true; }
                a.my = 1; a.mx = 0; return true;
            }
        }
        for (const Obj& w : o.objs) {
            if (w.kind != O_MINE || w.owner == seat || o.ally((int)w.owner)) continue;
            if (w.arg == 0) continue;
            i64 d = iabs(w.x - me.x);
            bool toward = o.alive((int)w.owner) && !o.ally((int)w.owner) && isign(me.x - w.x) * isign(me.x - es[w.owner].x) < 0;
            if ((d <= 500 || (d <= 900 && toward)) && me.plat >= -1) {
                a.my = 1; a.mx = 0;
                if (d <= 500) return true;
            }
        }
        return false;
    }

    // --------------- 进攻
    Action offense(const Obs& o, const Player& me, const E* es, Action a) {
        if (o.grouped) {
            int tg = -1; i64 bd = 1 << 60;
            for (int j = 0; j < n; ++j)
                if (!o.ally(j) && o.alive(j)) {
                    i64 d = iabs(es[j].x - me.x) + iabs(es[j].y - me.y);
                    if (d < bd) { bd = d; tg = j; }
                }
            if (tg >= 0) a.msg = Message{1, 0, tg};
        }
        bool boss_mode = (mode == 2 && boss >= 0 && boss == seat);

        int tj = -1; i64 bd = 1 << 60;
        for (int j = 0; j < n; ++j)
            if (!o.ally(j) && o.alive(j) && !es[j].dead) {
                i64 d = iabs(es[j].x - me.x) + iabs(es[j].y - me.y);
                if (d < bd) { bd = d; tj = j; }
            }
        if (tj < 0) return a;
        const E& e = es[tj];

        i64 dir = isign(e.x - me.x);
        if (dir == 0) dir = 1;
        a.face = dir;
        i64 dx = e.x - me.x, dy = e.y - me.y;
        bool grd = me.plat >= -1;

        // --- 大招
        if (me.en >= 3 * c->en_bar && grd && !e.dead) {
            bool free_to_act = !e.busy && (e.st == S_IDLE || e.st == S_GUARD) && !e.stance;
            bool rec_ok = !e.busy && e.st != S_IDLE && e.st != S_GUARD && e.rec >= 1 && e.rec <= 40 && !e.stance;
            if ((free_to_act || rec_ok) && iabs(dx) <= 5200 && iabs(dx) >= 600 && iabs(dy) <= 5100) {
                a.act = A_SUPER;
                return a;
            }
        }

        // --- 贴身
        if (grd && iabs(dy) <= 500 && iabs(dx) <= 1300) {
            return close_mix(o, me, e, tj, a);
        }
        // 贴得极近：以投为主
        if (grd && iabs(dy) <= 500 && iabs(dx) <= 800 && pr(o.t, seat, tj) < 0.5) {
            a.act = A_THROW; return a;
        }
        if (grd && iabs(dy) <= 500 && iabs(dx) <= 800) {
            a.act = A_LIGHT; return a;
        }
        // 跳上高台
        if (grd && dy > 1400 && dy <= 5100) {
            if (can_jump_to(me.x + dir * iclamp(iabs(dx) > 1500 ? 300 : 100, 50, 300), e.y)) { a.my = 1; a.mx = dir; return a; }
            if (boss_mode && e.y <= 5000) { a.my = 1; a.mx = dir; return a; }  // Boss 拼了
        }
        // 跳台下砸（敌人正下方低一点）
        if (grd && dy < -1400 && me.plat >= 0) {
            a.my = -1; a.mx = dir; return a;
        }
        // 走近 / 瞬身抄近道
        if (grd && iabs(dx) > 1300) {
            a.mx = dir;
            // 敌人正往同一平台上爬：先对齐高度再追
            if (dy > 2500 && can_jump_to(me.x + dir * 150, e.y)) { a.my = 1; a.mx = dir; return a; }
            if (me.scd == 0 && me.en >= c->en_bar && !e.busy && iabs(dx) <= 5200 && iabs(dy) <= 2000 &&
                iabs(dy) <= 2500 && pr(o.t, seat, tj) < 0.6) {
                a.act = A_SKILL; a.mx = 0;
                blink_at = o.t;
                return a;
            }
            // 低血或被围：别追得太散
            return a;
        }
        return a;
    }

    Action close_mix(const Obs& o, const Player& me, const E& e, int tj, Action a) {
        // 刚瞬身到身后 13~20 格的专属第一招
        if (o.t - blink_at >= 13 && o.t - blink_at <= 20) {
            if (iabs(e.x - me.x) <= 1200 && !e.aerial) {
                if (e.st == S_GUARD || e.st == S_GSTUN || pr(o.t, seat, tj) < 0.55 || est_guard_ratio_high(e))
                    { a.act = A_THROW; a.face = isign(e.x - me.x); blink_at = -1000; return a; }
                a.act = A_LIGHT; a.face = isign(e.x - me.x); blink_at = -1000; return a;
            }
            blink_at = -1000;
        }
        // 对方刚收招完/起身不久：正补
        if (!e.busy && e.rec >= 1 && e.rec <= 16 && iabs(e.x - me.x) <= 1300) {
            if (e.rec <= 6 && pr(o.t, seat, tj) < 0.55) { a.act = A_THROW; return a; }
            a.act = A_LIGHT; return a;
        }
        // 对方破防中（50 格不能动）：走过去投
        if (e.st == S_BREAK && iabs(e.x - me.x) <= 1100) { a.act = A_THROW; return a; }
        // 比例化
        i64 tot = e.grd + e.idn + e.thw + e.atk + 4;
        double g = (double)e.grd / tot, t = (double)e.thw / tot, at = (double)e.atk / tot;
        if (t > 0.18 || at > 0.5) {
            a.act = A_LIGHT;
            // 对方刚挨过打可能替身闪——看他估计位置再补
            return a;
        }
        double p = pr(o.t, seat, tj);
        if (g > 0.5) {
            if (iabs(e.x - me.x) <= 1100 && p < 0.62) { a.act = A_THROW; return a; }
            if (iabs(e.x - me.x) <= 1000 && p < 0.55) { a.act = A_THROW; return a; }
        }
        if (p < 0.48) { a.act = A_LIGHT; return a; }
        if (p < 0.76 && iabs(e.x - me.x) <= 1100 && !e.aerial) { a.act = A_THROW; return a; }
        a.act = A_LIGHT;
        return a;
    }
    bool est_guard_ratio_high(const E& e) const { return e.grd > e.idn + 2; }

    bool airborne_act(const Obs& o, const Player& me, const E* es, Action& a) {
        int tj = -1; i64 bd = 1 << 60;
        for (int j = 0; j < n; ++j)
            if (!o.ally(j) && o.alive(j) && !es[j].dead) {
                i64 d = iabs(es[j].x - me.x) + iabs(es[j].y - me.y);
                if (d < bd) { bd = d; tj = j; }
            }
        if (tj < 0) return false;
        const E& e = es[tj];
        i64 dir = isign(e.x - me.x);
        a.mx = dir ? dir : 1;
        a.face = dir ? dir : me.face;
        i64 dy = e.y - me.y;
        // 敌人在下方快落地：下砸
        bool falling = ohn > 0 && (o.p[tj].plat == -2) && (o.p[tj].y - oh[tj][0].y) < -400;
        if (dy < -400 && iabs(e.x - me.x) <= 1150 && (falling || !e.aerial || o.p[tj].plat >= 0))
            { a.act = A_HEAVY; a.my = -1; return true; }
        // 敌人空中在我头上方一层之内：空重反打
        if (e.aerial && !falling && dy < 1400 && iabs(e.x - me.x) <= 1000) {
            double p = pr(o.t, seat, tj);
            if (p < 0.55) { a.act = A_HEAVY; return true; }
            a.mx = dir; return true;
        }
        // 二段跳上高台
        if (dy > 1600 && me.jt >= c->jump2_gap && !me.jumps && me.vy >= 100) {
            a.my = 1; a.mx = dir; return true;
        }
        return true;
    }
};
FIGHT_MAIN(Bot)
