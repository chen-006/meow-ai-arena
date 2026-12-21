#include "fight.hpp"
#include <algorithm>
#include <chrono>
#include <deque>
#include <vector>
using namespace fight;

// ============================================================ helpers

static inline bool same_action(const Action& a, const Action& b) {
    return a.mx == b.mx && a.my == b.my && a.act == b.act && a.face == b.face;
}

static bool same_player_exact(const Player& a, const Player& b) {
    i64 va[P_FIELDS], vb[P_FIELDS];
    player_fields(a, va);
    player_fields(b, vb);
    for (int k = 0; k < P_FIELDS; ++k)
        if (va[k] != vb[k]) return false;
    return true;
}

static int player_err(const Player& a, const Player& b) {
    i64 va[P_FIELDS], vb[P_FIELDS];
    player_fields(a, va);
    player_fields(b, vb);
    int e = 0;
    for (int k = 0; k < P_FIELDS; ++k) e += (va[k] != vb[k]);
    // big visible mismatches
    if (a.hp != b.hp) e += 20;
    if (a.st != b.st) e += 8;
    if (iabs(a.x - b.x) > 1 || iabs(a.y - b.y) > 1) e += 8;
    return e;
}

static void sort_objs(Game& g) {
    std::sort(g.o, g.o + g.no, [](const Obj& a, const Obj& b) {
        if (a.age != b.age) return a.age > b.age;
        if (a.owner != b.owner) return a.owner < b.owner;
        return a.kind < b.kind;
    });
}

static bool is_enemy_team(const Game& g, int a, int b) {
    return team(g.cf, a) != team(g.cf, b);
}
static bool is_ally_cast(const Game& g, int observer, int idx) {
    return team(g.cf, observer) == team(g.cf, idx);
}

// distance metric to a player (horizontal + vertical)
static i64 dist_to(const Player& a, const Player& b) {
    return iabs(a.x - b.x) + iabs(a.y - b.y);
}

struct PlanCtx {
    int me = 0;
    int mode = 0;
    int n = 0;
};

// Lightweight mutable part of a Game, for fast branch-and-restore simulation.
struct Mini {
    Player p[MAXP];
    Obj o[MAXOBJ];
    int no = 0;
    i64 t = 0;
    bool over = false;
    int winner = -1, winner_team = -1, reason = 0;
    int lasthit[MAXP];
    i64 dead_t[MAXP];
    int killer[MAXP];
};

static void mini_save(const Game& g, Mini& m) {
    for (int j = 0; j < g.n; ++j) m.p[j] = g.p[j];
    m.no = g.no;
    for (int k = 0; k < g.no; ++k) m.o[k] = g.o[k];
    m.t = g.t;
    m.over = g.over;
    m.winner = g.winner;
    m.winner_team = g.winner_team;
    m.reason = g.reason;
    for (int j = 0; j < g.n; ++j) {
        m.lasthit[j] = g.lasthit[j];
        m.dead_t[j] = g.dead_t[j];
        m.killer[j] = g.killer[j];
    }
}
static void mini_load(Game& g, const Mini& m) {
    for (int j = 0; j < g.n; ++j) g.p[j] = m.p[j];
    g.no = m.no;
    for (int k = 0; k < m.no; ++k) g.o[k] = m.o[k];
    g.t = m.t;
    g.over = m.over;
    g.winner = m.winner;
    g.winner_team = m.winner_team;
    g.reason = m.reason;
    for (int j = 0; j < g.n; ++j) {
        g.lasthit[j] = m.lasthit[j];
        g.dead_t[j] = m.dead_t[j];
        g.killer[j] = m.killer[j];
    }
}

static bool nearest_enemy(const Game& g, int actor, int& out, i64* outd = nullptr) {
    int best = -1;
    i64 bd = 0;
    for (int j = 0; j < g.n; ++j) {
        if (j == actor || !g.alive(j)) continue;
        if (!is_enemy_team(g, actor, j)) continue;
        i64 d = dist_to(g.p[actor], g.p[j]);
        if (best < 0 || d < bd) best = j, bd = d;
    }
    out = best;
    if (outd) *outd = bd;
    return best >= 0;
}

static bool skill_air_ok_cfg(int sk, bool super) {
    if (super) return sk == K_BLINK || sk == K_CHAIN;
    return sk == K_BLINK || sk == K_WAVE || sk == K_CHAIN || sk == K_MINE;
}

// Does the actor currently have a usable skill / super?
static bool can_skill_now(const Game& g, const Player& P, bool super) {
    i64 need = super ? 3 * g.cf.en_bar : g.cf.en_bar;
    if (P.en < need || P.scd != 0) return false;
    if (super && P.scd != 0) return false;
    bool gr = P.plat >= -1;
    return gr || skill_air_ok_cfg((int)P.skill, super);
}

static bool in_front(const Player& A, const Player& B, i64 margin = 0) {
    return (B.x - A.x) * A.face >= -margin;
}

// Attack box reach check with current positions and facing.
static bool box_would_hit_now(const Game& g, const Player& A, const Player& B, const MoveData& m, i64 extra_x = 0) {
    i64 ax0 = A.x + A.face * m.x0;
    i64 ax1 = A.x + A.face * m.x1;
    if (ax0 > ax1) std::swap(ax0, ax1);
    if (A.face > 0) ax1 += extra_x; else ax0 -= extra_x;
    i64 ay0 = A.y + m.y0, ay1 = A.y + m.y1;
    return ax0 <= B.x + g.cf.half_w && B.x - g.cf.half_w <= ax1 &&
           ay0 <= B.y + g.cf.body_h && B.y <= ay1;
}

// ---- friendly-fire safety checks (only active when actor actually has allies)
static bool has_living_ally(const Game& g, int actor) {
    for (int j = 0; j < g.n; ++j)
        if (j != actor && g.alive(j) && team(g.cf, actor) == team(g.cf, j)) return true;
    return false;
}

static bool ally_hit_by_box(const Game& g, int actor, int mk, i64 extra_x = 0) {
    if (!has_living_ally(g, actor)) return false;
    const Player& P = g.p[actor];
    const MoveData& m = g.mv(mk);
    for (int j = 0; j < g.n; ++j) {
        if (j == actor || !g.alive(j) || team(g.cf, actor) != team(g.cf, j)) continue;
        if (box_would_hit_now(g, P, g.p[j], m, extra_x)) return true;
    }
    return false;
}

static bool ally_in_corridor(const Game& g, int actor, i64 max_along, i64 ylo_rel, i64 yhi_rel, i64 min_along = -350) {
    if (!has_living_ally(g, actor)) return false;
    const Player& P = g.p[actor];
    for (int j = 0; j < g.n; ++j) {
        if (j == actor || !g.alive(j) || team(g.cf, actor) != team(g.cf, j)) continue;
        const Player& Q = g.p[j];
        i64 along = (Q.x - P.x) * P.face;
        if (along < min_along || along > max_along) continue;
        i64 ylo = P.y + ylo_rel, yhi = P.y + yhi_rel;
        if (ylo <= Q.y + g.cf.body_h && Q.y <= yhi) return true;
    }
    return false;
}

static bool melee_unsafe_ally(const Game& g, int actor, int mk) {
    return ally_hit_by_box(g, actor, mk, 180);
}

static bool throw_unsafe_ally(const Game& g, int actor) {
    if (!has_living_ally(g, actor)) return false;
    const Player& P = g.p[actor];
    const MoveData& m = g.mv(M_THROW);
    for (int j = 0; j < g.n; ++j) {
        if (j == actor || !g.alive(j) || team(g.cf, actor) != team(g.cf, j)) continue;
        const Player& Q = g.p[j];
        if (iabs(Q.x - P.x) <= m.x1 + 40 && iabs(Q.y - P.y) <= 300 && Q.plat >= -1 &&
            (Q.st == S_IDLE || Q.st == S_GUARD || Q.st == S_LAND || Q.st == S_BREAK || Q.st == S_DASH ||
             Q.st == S_JUMPSQ || g.stance(Q) != 0) && Q.tprot == 0)
            return true;
    }
    return false;
}

static bool skill_unsafe_ally(const Game& g, int actor, bool super) {
    if (!has_living_ally(g, actor)) return false;
    const Player& P = g.p[actor];
    int sk = (int)P.skill;
    if (!super) {
        if (sk == K_BLINK) return false;
        if (sk == K_RUSH) {
            // range 0..6500, box x 0..900 + half width
            return ally_in_corridor(g, actor, 6500 + 900 + 350, 300, 1700);
        }
        if (sk == K_CHAIN) {
            return ally_in_corridor(g, actor, 9600 + 650, -1300, 1700);
        }
        if (sk == K_WAVE) {
            // wave hits first body in its path; unsafe if an ally is in front before any enemy
            const MoveData& m = g.mv(M_WAVE);
            i64 best_enemy = 1 << 60;
            for (int j = 0; j < g.n; ++j) {
                if (j == actor || !g.alive(j) || team(g.cf, actor) == team(g.cf, j)) continue;
                const Player& E = g.p[j];
                i64 along = (E.x - P.x) * P.face;
                if (along < -350) continue;
                // wave vertical range P.y+1000 +/- 300 intersects enemy body
                if (P.y + 700 <= E.y + g.cf.body_h && E.y <= P.y + 1300) best_enemy = imin(best_enemy, imax(0, along));
            }
            for (int j = 0; j < g.n; ++j) {
                if (j == actor || !g.alive(j) || team(g.cf, actor) != team(g.cf, j)) continue;
                const Player& A = g.p[j];
                i64 along = (A.x - P.x) * P.face;
                if (along < -350) continue;
                if (P.y + 700 <= A.y + g.cf.body_h && A.y <= P.y + 1300 && along <= best_enemy + 350) return true;
            }
            return false;
        }
        if (sk == K_MINE) return true; // teammates can trigger mines; don't use in team fights
        if (sk == K_COUNTER) return true;
    } else {
        if (sk == K_RUSH || sk == K_BLINK) return false; // target-only super
        if (sk == K_CHAIN) {
            return ally_in_corridor(g, actor, 13250, -1300, 1700);
        }
        if (sk == K_WAVE) {
            return ally_in_corridor(g, actor, 40000, 200, 1700, -350);
        }
        if (sk == K_MINE) return true;
        if (sk == K_COUNTER) return true;
    }
    return false;
}

static bool immediate_ally_risk(const Game& g, int actor, const Action& a) {
    const Player& P = g.p[actor];
    bool gr = P.plat >= -1;
    if (a.act == A_LIGHT) {
        int mk = M_L1;
        if (P.st == S_L1 && g.can_cancel(P)) mk = M_L2;
        else if (P.st == S_L2 && g.can_cancel(P)) mk = M_L3;
        else if (!gr || P.st == S_AIRL) mk = M_AIRL;
        return ally_hit_by_box(g, actor, mk, 100);
    }
    if (a.act == A_HEAVY) {
        int mk;
        if (!gr || P.st == S_AIRL) mk = (a.my < 0) ? M_SLAM : M_AIRH;
        else mk = (a.my > 0) ? M_UPPER : M_HEAVY;
        return ally_hit_by_box(g, actor, mk, 100);
    }
    if (a.act == A_THROW) return throw_unsafe_ally(g, actor);
    if (a.act == A_SKILL) return skill_unsafe_ally(g, actor, false);
    if (a.act == A_SUPER) return skill_unsafe_ally(g, actor, true);
    return false;
}

// ============================================================ fast full-information policy (opponent model / rollout)

struct DefenseResult { bool acted = false; Action a; };

static bool defend_objects(const Game& g, int i, i64 dir, Action& out, int style = 0) {
    const Player& P = g.p[i];
    const bool gr = P.plat >= -1;
    // incoming projectiles
    for (int k = 0; k < g.no; ++k) {
        const Obj& w = g.o[k];
        if (style == 1 && w.age < 7) continue;
        if (w.kind == O_WAVE) {
            const MoveData& m = g.mv(M_WAVE);
            i64 side = isign(P.x - w.x);
            if (side == 0) side = w.vx > 0 ? 1 : -1;
            // vertical overlap with our body if it arrives
            bool yov = (w.y - m.rng <= P.y + g.cf.body_h) && (w.y + m.rng >= P.y);
            i64 dx = iabs(w.x - P.x);
            bool toward = (w.vx > 0 && w.x < P.x) || (w.vx < 0 && w.x > P.x);
            if (toward && yov && dx <= 1050) {
                if (gr) {
                    out = Action(); out.act = A_GUARD; out.face = (int)(-isign(w.vx)); out.mx = 0;
                    return true;
                }
            }
        } else if (w.kind == O_MINE) {
            const MoveData& m = g.mv(M_MINE);
            if (w.arg == 1 && gr && iabs(P.x - w.x) <= 850 && P.y <= w.y + 500 && P.y >= w.y - 100) {
                i64 away = P.x >= w.x ? 1 : -1;
                if (iabs(P.x - w.x) <= 480 && P.dcd == 0 && P.st == S_IDLE) {
                    out = Action(); out.act = A_DASH; out.mx = (int)away; out.face = (int)dir;
                } else {
                    out = Action(); out.mx = (int)away; out.face = (int)dir;
                }
                return true;
            }
        } else if (w.kind == O_BEAM) {
            const Player& A = g.p[w.owner];
            if (A.st != S_SUPER || A.skill != K_WAVE) continue;
            const MoveData& bm = g.mv(M_XWAVE);
            int bf = w.vx > 0 ? 1 : -1;
            i64 x0 = imin(w.x, w.arg), x1 = imax(w.x, w.arg);
            i64 y0 = A.y + bm.y0, y1 = A.y + bm.y1;
            bool inside_x = (P.x + g.cf.half_w >= x0 && P.x - g.cf.half_w <= x1);
            bool inside_y = (P.y <= y1 && P.y + g.cf.body_h >= y0);
            if (inside_x && inside_y) {
                bool behind = (P.x - A.x) * bf < 0;
                if (!behind && gr && (P.st == S_IDLE || P.st == S_GUARD)) {
                    i64 dx = iabs(P.x - A.x);
                    if (P.dcd == 0 && dx <= 3400) {
                        out = Action(); out.act = A_DASH; out.mx = (P.x <= A.x ? 1 : -1); out.face = (int)dir;
                        return true;
                    }
                    if (dx < 800) {
                        out = Action(); out.mx = (P.x <= A.x ? 1 : -1); out.face = (int)dir;
                        return true;
                    }
                }
            }
        }
    }
    // enemy super moves / dangerous skills
    for (int j = 0; j < g.n; ++j) {
        if (j == i || !g.alive(j) || !is_enemy_team(g, i, j)) continue;
        const Player& Q = g.p[j];
        if (style == 1 && Q.f <= 7 && Q.st != S_IDLE && Q.st != S_GUARD) continue;
        if (Q.st == S_SUPER) {
            int sk = (int)Q.skill;
            const MoveData& m = g.mv(M_XBLINK + sk);
            i64 dx = iabs(Q.x - P.x);
            i64 dyr = Q.y - P.y;
            // Counter super: just don't attack into it; handled in offense.
            if (sk == K_COUNTER) continue;
            if (sk == K_BLINK) {
                if (Q.f <= m.s + 1 && dx <= m.rng + 150) {
                    // lock happens at f=s+1. dash timing around s-2..s+1
                    if (Q.f >= m.s - 2 && Q.f <= m.s + 1 && P.dcd == 0 && gr && (P.st == S_IDLE || P.st == S_GUARD)) {
                        out = Action(); out.act = A_DASH; out.mx = (int)((P.x <= Q.x) ? -1 : 1);
                        if (dx < 2500) out.mx = -out.mx; // dash through is usually safer
                        out.face = (int)dir;
                        return true;
                    }
                }
                continue;
            }
            if (sk == K_RUSH) {
                if (Q.f <= m.s + m.a && dx <= 7800 && iabs(dyr) <= 1600) {
                    bool in_front = (P.x - Q.x) * Q.face >= -300;
                    if (in_front && Q.f <= m.s + 5) {
                        if (P.dcd == 0 && gr && (P.st == S_IDLE || P.st == S_GUARD) && Q.f <= m.s + 1) {
                            out = Action(); out.act = A_DASH; out.mx = (int)dir; out.face = (int)dir;
                            return true;
                        }
                        if (gr && (P.st == S_IDLE || P.st == S_GUARD) && Q.f <= m.s - 4) {
                            out = Action(); out.my = 1; out.mx = (int)((P.x >= Q.x) ? 1 : -1); out.face = (int)dir;
                            return true;
                        }
                    }
                }
                continue;
            }
            if (sk == K_WAVE) {
                bool in_beam = (P.x - Q.x) * Q.face >= -500 && P.y <= Q.y + m.y1 && P.y + g.cf.body_h >= Q.y + m.y0;
                if (!in_beam) continue;
                if (Q.f <= m.s + 1) {
                    if (Q.f <= 4 && gr && (P.st == S_IDLE || P.st == S_GUARD)) {
                        out = Action(); out.my = 1; out.mx = 0; out.face = (int)dir;
                        return true;
                    }
                    if (P.dcd == 0 && gr && (P.st == S_IDLE || P.st == S_GUARD) && dx <= 3600 && Q.f >= m.s - 3) {
                        out = Action(); out.act = A_DASH; out.mx = (int)dir; out.face = (int)dir;
                        return true;
                    }
                    if (P.dcd == 0 && gr && (P.st == S_IDLE || P.st == S_GUARD) && dx <= 2500 && Q.f <= m.s) {
                        out = Action(); out.act = A_DASH; out.mx = (int)dir; out.face = (int)dir;
                        return true;
                    }
                } else if (Q.f <= m.s + m.a) {
                    // beam firing: try get behind quickly
                    if (P.dcd == 0 && gr && dx <= 3200 && (P.st == S_IDLE || P.st == S_GUARD)) {
                        out = Action(); out.act = A_DASH; out.mx = (int)dir; out.face = (int)dir;
                        return true;
                    }
                }
                continue;
            }
            if (sk == K_CHAIN) {
                bool yband = P.y >= Q.y - 1200 && P.y <= Q.y + 1750;
                bool front = (P.x - Q.x) * Q.face >= -150;
                if (yband && front && dx <= 13500 && Q.f <= m.s + 8) {
                    if (P.dcd == 0 && gr && (P.st == S_IDLE || P.st == S_GUARD) && dx <= 4300 && Q.f <= m.s + 2) {
                        out = Action(); out.act = A_DASH; out.mx = (int)dir; out.face = (int)dir;
                        return true;
                    }
                    if (Q.f <= m.s && gr && (P.st == S_IDLE || P.st == S_GUARD) && P.plat == -1) {
                        out = Action(); out.my = 1; out.mx = (int)dir; out.face = (int)dir;
                        return true;
                    }
                }
                continue;
            }
            if (sk == K_MINE) {
                bool yband = P.y >= Q.y - 300 && P.y <= Q.y + 2300;
                bool front = (P.x - Q.x) * Q.face >= -150;
                i64 along = (P.x - Q.x) * Q.face;
                if (yband && front && along >= 750 && along <= 10200 && Q.f <= m.s + 4) {
                    if (P.dcd == 0 && gr && (P.st == S_IDLE || P.st == S_GUARD) && along <= 3600) {
                        out = Action(); out.act = A_DASH; out.mx = (int)dir; out.face = (int)dir;
                        return true;
                    }
                    if (Q.f <= 4 && gr && (P.st == S_IDLE || P.st == S_GUARD) && P.plat <= 0) {
                        out = Action(); out.my = 1; out.mx = (int)dir; out.face = (int)dir;
                        return true;
                    }
                }
                continue;
            }
        } else if (Q.st == S_SKILL) {
            int sk = (int)Q.skill;
            const MoveData& m = g.mv(M_BLINK + sk);
            i64 dx = iabs(Q.x - P.x);
            if (sk == K_RUSH) {
                bool yband = (Q.y + m.y0 <= P.y + g.cf.body_h) && (Q.y + m.y1 >= P.y);
                bool front = (P.x - Q.x) * Q.face >= -200;
                i64 extra = (Q.f <= m.s ? (m.s + 1 - Q.f) * m.v + m.v : 0);
                if (yband && front && dx <= m.x1 + g.cf.half_w + extra + 400 && Q.f <= m.s + m.a + 1) {
                    bool active_or_soon = (Q.f > m.s && Q.f <= m.s + m.a + 1) || (m.s + 1 - Q.f <= 3);
                    if (active_or_soon && gr) {
                        out = Action(); out.act = A_GUARD; out.face = (int)(Q.x >= P.x ? 1 : -1); out.mx = 0;
                        return true;
                    }
                }
            } else if (sk == K_CHAIN) {
                bool yband = P.y >= Q.y - 1300 && P.y <= Q.y + 1750;
                bool front = (P.x - Q.x) * Q.face >= -150;
                if (yband && front && dx <= 10200 && Q.f <= m.s + 7) {
                    if (P.dcd == 0 && gr && (P.st == S_IDLE || P.st == S_GUARD) && dx <= 4200 && Q.f <= m.s + 1) {
                        out = Action(); out.act = A_DASH; out.mx = (int)dir; out.face = (int)dir;
                        return true;
                    }
                    if (Q.f <= m.s && gr && (P.st == S_IDLE || P.st == S_GUARD) && P.plat == -1 && dx > 1500) {
                        out = Action(); out.my = 1; out.mx = (int)dir; out.face = (int)dir;
                        return true;
                    }
                }
            } else if (sk == K_COUNTER) {
                // normal counter stance: don't swing into it; throw if close and ground
                if (g.stance(Q) == 1) {
                    if (gr && P.plat >= -1 && Q.plat >= -1 && dx <= 1050 && iabs(P.y - Q.y) <= 300 && Q.tprot == 0 &&
                        !throw_unsafe_ally(g, i)) {
                        out = Action(); out.act = A_THROW; out.face = (int)(Q.x >= P.x ? 1 : -1); out.mx = 0;
                        return true;
                    }
                }
            }
        }
        // active/soon melee attacks (blockable)
        if (is_attack(Q.st) || Q.st == S_SKILL) {
            int mk = -1;
            if (is_attack(Q.st)) mk = attack_move(Q.st);
            else if (Q.st == S_SKILL && Q.skill == K_RUSH) mk = M_RUSH;
            if (mk >= 0) {
                const MoveData& m = g.mv(mk);
                i64 extra = (mk == M_RUSH) ? (m.a * m.v) : 0;
                bool yband = (Q.y + m.y0 <= P.y + g.cf.body_h) && (Q.y + m.y1 >= P.y);
                bool front = (P.x - Q.x) * Q.face >= -g.cf.half_w;
                bool active = (Q.st == S_SLAM) ? (Q.f > m.s) : (Q.f > m.s && Q.f <= m.s + m.a + 3);
                bool soon = (Q.f <= m.s && m.s + 1 - Q.f <= 3);
                if (yband && front && (active || soon) && iabs(Q.x - P.x) <= m.x1 + g.cf.half_w + extra + 300) {
                    if (gr) {
                        out = Action(); out.act = A_GUARD; out.face = (int)(Q.x >= P.x ? 1 : -1); out.mx = 0;
                        return true;
                    }
                }
            }
        }
    }
    return false;
}

static Action air_policy(const Game& g, int i, int e, i64 dir, int style) {
    Action a;
    const Player& P = g.p[i];
    const Player& E = g.p[e];
    a.face = (int)dir;
    i64 dx = E.x - P.x, dy = E.y - P.y;
    i64 adx = iabs(dx);
    // attack if target is in range
    if (adx <= 1150 && E.y <= P.y + 1300 && E.y + g.cf.body_h >= P.y - 350 &&
        !ally_hit_by_box(g, i, M_AIRL, 100)) {
        // avoid counter stance
        if (g.stance(E) == 0) {
            a.act = A_LIGHT;
            return a;
        }
    }
    if (P.vy < 0 && adx <= 780 && P.y > E.y + 650 && P.y < E.y + 2600 && g.stance(E) == 0 &&
        !ally_hit_by_box(g, i, M_SLAM, 120)) {
        a.act = A_HEAVY; a.my = -1;
        return a;
    }
    // steer horizontally
    if (adx > 180) a.mx = (int)dir;
    // double jump for height
    if (dy > 700 && P.vy < 80 && !P.jumps && P.jt >= g.cf.jump2_gap) {
        a.my = 1; a.mx = (int)dir;
    } else if (dy > 300 && !P.jumps && P.vy < -60 && P.jt >= g.cf.jump2_gap) {
        a.my = 1; a.mx = (int)dir;
    }
    return a;
}

static Action fast_policy(const Game& g, int i, int style = 0) {
    Action a;
    const Player& P = g.p[i];
    if (P.st == S_KO || P.hp <= 0) return a;
    if (g.over) return a;

    // Burst out of combos / grabs
    if ((P.st == S_HIT || P.st == S_AIRHIT || P.st == S_PULLED) && !P.kd &&
        P.en >= g.cf.en_bar && P.combo >= 1 && P.hp > 0) {
        a.act = A_BURST;
        return a;
    }

    int e = -1;
    i64 dir = 1;
    int tf = 1;
    auto find_target = [&]() -> bool {
        if (e >= 0) return true;
        if (!nearest_enemy(g, i, e)) return false;
        const Player& E0 = g.p[e];
        dir = E0.x >= P.x ? 1 : -1;
        if (E0.x == P.x) dir = P.face;
        tf = (int)dir;
        return true;
    };

    // ---- combo cancels
    if (g.can_cancel(P)) {
        if (!find_target()) return a;
        const Player& E = g.p[e];
        const int mk = attack_move(P.st);
        const MoveData& m = g.mv(mk);
        a.face = tf;
        bool hit = (P.hit == 1);
        bool blk = (P.hit == 2);
        // Air light -> air heavy
        if (P.st == S_AIRL) {
            if ((hit || blk) && !melee_unsafe_ally(g, i, M_AIRH)) {
                a.act = A_HEAVY; // air heavy
                return a;
            }
            return a;
        }
        if (P.st == S_L1) {
            if (hit) { if (!melee_unsafe_ally(g, i, M_L2)) { a.act = A_LIGHT; return a; } return a; }
            if (blk) {
                if ((E.st == S_GUARD || E.st == S_GSTUN || E.st == S_BREAK) && !melee_unsafe_ally(g, i, M_L2)) {
                    a.act = A_LIGHT; return a;
                }
            }
            return a;
        }
        if (P.st == S_L2) {
            if (hit) {
                // super cancel if full
                if (P.en >= 3 * g.cf.en_bar) {
                    int sk = (int)P.skill;
                    bool ok = false;
                    if (sk == K_BLINK || sk == K_RUSH || sk == K_CHAIN) ok = true;
                    if (sk == K_WAVE) ok = true;
                    if (sk == K_MINE) ok = (iabs(E.x - P.x) >= 700 || g.no > 0);
                    if (ok && g.stance(E) == 0 && !skill_unsafe_ally(g, i, true)) {
                        a.act = A_SUPER; return a;
                    }
                }
                if (!melee_unsafe_ally(g, i, M_L3)) { a.act = A_LIGHT; return a; }
                return a;
            }
            if (blk) {
                if ((E.st == S_GUARD || E.st == S_GSTUN || E.st == S_BREAK) && !melee_unsafe_ally(g, i, M_L3)) {
                    a.act = A_LIGHT; return a;
                }
            }
            return a;
        }
        if (P.st == S_L3) {
            if (hit && P.en >= 3 * g.cf.en_bar && g.stance(E) == 0) {
                int sk = (int)P.skill;
                if ((sk == K_BLINK || sk == K_RUSH || sk == K_CHAIN || sk == K_WAVE) && !skill_unsafe_ally(g, i, true)) {
                    a.act = A_SUPER; return a;
                }
            }
            return a;
        }
        if (P.st == S_HEAVY || P.st == S_AIRH) {
            if (hit && P.en >= 3 * g.cf.en_bar && g.stance(E) == 0) {
                int sk = (int)P.skill;
                if ((sk == K_BLINK || sk == K_RUSH || sk == K_CHAIN) && !skill_unsafe_ally(g, i, true)) {
                    a.act = A_SUPER; return a;
                }
            }
            return a;
        }
        return a;
    }

    // upper jump-cancel chase
    if (P.st == S_UPPER && P.hit == 1) {
        if (!find_target()) return a;
        const MoveData& m = g.mv(M_UPPER);
        if (P.f > m.s + m.a) { a.my = 1; a.mx = (int)dir; a.face = tf; return a; }
    }

    if (!(P.st == S_IDLE || P.st == S_GUARD)) return a;
    if (!find_target()) return a;
    const Player& E = g.p[e];
    a.face = tf;
    bool gr = P.plat >= -1;

    // ---- emergency defense (objects, supers, unblockables, active melee)
    {
        Action d;
        if (defend_objects(g, i, dir, d, style)) return d;
    }

    // ---- air
    if (!gr) return air_policy(g, i, e, dir, style);

    // ---- counter-skill reactions (used by own future policy and opponent model)
    if (P.skill == K_COUNTER && P.scd == 0 && P.en >= g.cf.en_bar && (P.st == S_IDLE || P.st == S_GUARD)) {
        for (int j = 0; j < g.n; ++j) {
            if (j == i || !g.alive(j) || !is_enemy_team(g, i, j)) continue;
            const Player& Q = g.p[j];
            if (style == 1 && Q.f <= 7 && Q.st != S_IDLE && Q.st != S_GUARD) continue;
            i64 qdx = iabs(Q.x - P.x), qdy = iabs(Q.y - P.y);
            if (qdx > 6500 || qdy > 1800) continue;
            bool grab_threat = false;
            if (Q.st == S_THROW) {
                const MoveData& tm = g.mv(M_THROW);
                if (Q.f <= tm.s - 1 && qdx <= 1300 && iabs(Q.y - P.y) <= 400) grab_threat = true;
            } else if (Q.st == S_SKILL && Q.skill == K_CHAIN) {
                const MoveData& cm = g.mv(M_CHAIN);
                if (Q.f <= cm.s + 2 && qdx <= 10000 && P.y >= Q.y - 1300 && P.y <= Q.y + 1750) grab_threat = true;
            } else if (Q.st == S_SUPER && Q.skill == K_CHAIN) {
                const MoveData& cm = g.mv(M_XCHAIN);
                if (Q.f <= cm.s + 2 && qdx <= 13200 && P.y >= Q.y - 1300 && P.y <= Q.y + 1750) grab_threat = true;
            }
            if (grab_threat && P.en >= 3 * g.cf.en_bar) {
                a.act = A_SUPER; a.face = tf; a.mx = 0; return a;
            }
            bool melee_threat = false;
            if (is_attack(Q.st)) {
                const MoveData& qm = g.mv(attack_move(Q.st));
                if (Q.f <= qm.s - 1 && qdx <= qm.x1 + g.cf.half_w + 400 && P.y <= Q.y + qm.y1 && P.y + g.cf.body_h >= Q.y + qm.y0)
                    melee_threat = true;
            } else if (Q.st == S_SKILL && Q.skill == K_RUSH) {
                const MoveData& qm = g.mv(M_RUSH);
                if (Q.f <= qm.s - 1 && iabs(Q.y - P.y) <= 1600 && qdx <= qm.x1 + g.cf.half_w + qm.a * qm.v + 300)
                    melee_threat = true;
            } else if (Q.st == S_SUPER && (Q.skill == K_BLINK || Q.skill == K_RUSH)) {
                const MoveData& qm = g.mv(M_XBLINK + Q.skill);
                if (Q.f <= qm.s - 1 && (Q.skill == K_RUSH ? (iabs(Q.y - P.y) <= 1800 && qdx <= 12800) : (qdx <= qm.rng + 200)))
                    melee_threat = true;
            }
            if (melee_threat && P.en >= g.cf.en_bar) {
                a.act = A_SKILL; a.face = tf; a.mx = 0; return a;
            }
        }
    }

    // ---- vertical navigation
    i64 dxs = E.x - P.x, dys = E.y - P.y;
    i64 adx = iabs(dxs), ady = iabs(dys);
    if (dys > 550) {
        // enemy above: jump / steer toward
        a.mx = tf;
        if (P.plat >= -1) { a.my = 1; return a; }
    } else if (dys < -650) {
        if (P.plat >= 0) { a.my = -1; a.mx = 0; return a; }
    }

    // ---- choose target-side orientation and neutral decisions
    i64 adx2 = adx;
    bool same_y = ady <= 450;
    bool enemy_bad = (E.st == S_HIT || E.st == S_AIRHIT || E.st == S_DOWN || E.st == S_GETUP ||
                      E.st == S_LAND || E.st == S_BREAK || E.st == S_THROW || E.st == S_GSTUN);
    bool enemy_down_inv = (E.st == S_DOWN || E.st == S_GETUP) || g.invul(E);
    bool enemy_recover = false;
    if (is_attack(E.st)) {
        const MoveData& em = g.mv(attack_move(E.st));
        if (E.f > em.s + em.a) enemy_recover = true;
    } else if (E.st == S_SKILL) {
        if (E.skill != K_RUSH && E.f > g.mv(M_BLINK + E.skill).s + 1) enemy_recover = true;
    } else if (E.st == S_LAND || E.st == S_THROW && E.f > 6) {
        enemy_recover = true;
    }

    if (enemy_down_inv) {
        // don't swing into invulnerable wakeup; small spacing / wait
        if (adx2 < 900 && P.plat >= -1) { a.mx = (int)(-dir); return a; }
        a.mx = 0; return a;
    }

    // Enemy counter stances: avoid melee/throw into super stance
    int est = g.stance(E);
    if (est == 2) {
        // back off and wait unless beam/mine can punish; keep distance
        if (adx2 < 1800) { a.mx = (int)(-dir); return a; }
        a.mx = 0; return a;
    }
    if (est == 1) {
        if (adx2 <= 1000 && iabs(dys) <= 300 && E.tprot == 0 && P.plat >= -1 && E.plat >= -1 && !throw_unsafe_ally(g, i)) {
            a.act = A_THROW; a.face = tf; a.mx = 0; return a;
        }
        if (adx2 < 1500) { a.mx = (int)(-dir); return a; }
        a.mx = 0; return a;
    }

    // Combat range calculations
    bool in_l1 = (adx2 <= 1280) && (P.y + 500 <= E.y + g.cf.body_h) && (P.y + 1600 >= E.y);
    bool very_close = (adx2 <= 1040) && iabs(dys) <= 300;

    // punish / combo starter
    if (enemy_bad || enemy_recover) {
        if (in_l1) {
            if (E.y > P.y + 450) {
                if (!melee_unsafe_ally(g, i, M_UPPER)) { a.act = A_HEAVY; a.my = 1; a.face = tf; return a; }
            } else if (!melee_unsafe_ally(g, i, M_L1)) {
                a.act = A_LIGHT; a.face = tf; return a;
            }
            a.mx = (int)(-dir); a.face = tf; return a;
        }
        if (adx2 <= 1800 && can_skill_now(g, P, false) && P.skill == K_RUSH && iabs(dys) <= 500 && !skill_unsafe_ally(g, i, false)) {
            a.act = A_SKILL; a.face = tf; return a;
        }
    }

    // Super usage on vulnerable / close target
    if (P.en >= 3 * g.cf.en_bar && P.scd == 0) {
        int sk = (int)P.skill;
        bool use = false;
        if (sk == K_RUSH) use = (adx2 <= 8200 && iabs(dys) <= 1000);
        else if (sk == K_BLINK) use = (adx2 <= 6800);
        else if (sk == K_CHAIN) use = (adx2 <= 12000 && dys >= -1200 && dys <= 1600);
        else if (sk == K_WAVE) use = (in_front(P, E, 0) && adx2 <= 9000 && P.y + 200 <= E.y + g.cf.body_h && P.y + 1700 >= E.y);
        else if (sk == K_MINE) use = (adx2 >= 800 && adx2 <= 8500 && iabs(dys) <= 300);
        if (use) {
            bool confident = enemy_bad || enemy_recover || adx2 <= 1900 ||
                             (P.hp < E.hp - 150) || (E.hp <= 350);
            if (confident && !skill_unsafe_ally(g, i, true)) { a.act = A_SUPER; a.face = tf; return a; }
        }
    }

    // Enemy guarding: throw beats guard; attacks break low guard
    bool Eguard = (E.st == S_GUARD || E.st == S_GSTUN);
    if (Eguard) {
        if (P.plat >= -1 && E.plat >= -1 && very_close && E.tprot == 0 && iabs(P.y - E.y) <= 300 && E.st == S_GUARD && !throw_unsafe_ally(g, i)) {
            a.act = A_THROW; a.mx = 0; a.face = tf; return a;
        }
        if (in_l1) {
            if (!melee_unsafe_ally(g, i, M_L1)) { a.act = A_LIGHT; a.face = tf; return a; }
            a.mx = (int)(-dir); a.face = tf; return a;
        }
    }

    // Close neutral
    if (in_l1) {
        // If enemy is throwing already and close, try interrupt only if very early
        if (E.st == S_THROW && E.f == 1 && very_close && !melee_unsafe_ally(g, i, M_L1)) { a.act = A_LIGHT; a.face = tf; return a; }
        if (E.y > P.y + 450) {
            if (!melee_unsafe_ally(g, i, M_UPPER)) { a.act = A_HEAVY; a.my = 1; a.face = tf; return a; }
        } else if (!melee_unsafe_ally(g, i, M_L1)) {
            a.act = A_LIGHT; a.face = tf; return a;
        }
        a.mx = (int)(-dir); a.face = tf; return a;
    }

    // Slightly out of range: anti-air / jump-in / mid-range skills
    if (E.plat == -2 && dys > 250 && dys < 1900 && adx2 <= 1500) {
        if (!melee_unsafe_ally(g, i, M_UPPER)) { a.act = A_HEAVY; a.my = 1; a.face = tf; return a; }
    }

    // Skill usage at range
    if (P.scd == 0 && P.en >= g.cf.en_bar) {
        int sk = (int)P.skill;
        if (sk == K_CHAIN && adx2 <= 9400 && dys >= -1000 && dys <= 1600 && in_front(P, E, 0) && !skill_unsafe_ally(g, i, false)) {
            a.act = A_SKILL; a.face = tf; return a;
        }
        if (sk == K_RUSH && adx2 <= 6300 && adx2 >= 1000 && iabs(dys) <= 500 && !skill_unsafe_ally(g, i, false)) {
            a.act = A_SKILL; a.face = tf; return a;
        }
        if (sk == K_BLINK && adx2 + ady <= 6700 && adx2 >= 900) {
            a.act = A_SKILL; a.face = tf; return a;
        }
        if (sk == K_WAVE && adx2 >= 2000 && iabs(dys) <= 500 && in_front(P, E, 0) && !skill_unsafe_ally(g, i, false)) {
            a.act = A_SKILL; a.face = tf; return a;
        }
        if (sk == K_MINE && adx2 >= 900 && adx2 <= 2400 && iabs(dys) <= 350 && iabs(E.x - P.x) > 500 && !skill_unsafe_ally(g, i, false)) {
            // only occasionally place: avoid infinite mine loop when already own mine nearby
            bool near_mine = false;
            for (int k = 0; k < g.no; ++k)
                if (g.o[k].kind == O_MINE && g.o[k].owner == i && iabs(g.o[k].x - (P.x + P.face * 400)) < 900) near_mine = true;
            if (!near_mine) { a.act = A_SKILL; a.face = tf; return a; }
        }
    }

    // Mid range approach / dash / jump in
    if (adx2 > 1000) {
        if (P.plat >= -1 && P.dcd == 0 && adx2 > 2600 && adx2 <= 5200 && iabs(dys) <= 300 && P.st == S_IDLE) {
            // dash forward for closing, unless enemy just guarding far and we can walk
            if (E.st != S_GUARD && E.st != S_GSTUN) {
                a.act = A_DASH; a.mx = tf; a.face = tf; return a;
            }
        }
        a.mx = tf; a.face = tf; return a;
    }

    a.face = tf; a.mx = 0;
    return a;
}

// ============================================================ candidate generation

static void add_cand(std::vector<Action>& v, Action a) {
    for (const auto& x : v)
        if (same_action(x, a)) return;
    v.push_back(a);
}

static void gen_hidden_cands(const Game& g, int actor, std::vector<Action>& out) {
    out.clear();
    const Player& P = g.p[actor];
    int e = -1;
    if (!nearest_enemy(g, actor, e)) { out.push_back(Action()); return; }
    const Player& E = g.p[e];
    int dir = E.x >= P.x ? 1 : -1;
    if (E.x == P.x) dir = (int)P.face;
    int tf = dir;
    int away = -dir;

    auto push = [&](int mx, int my, int act, int face) {
        Action a; a.mx = mx; a.my = my; a.act = act; a.face = face;
        add_cand(out, a);
    };

    if (P.st == S_KO) { push(0, 0, 0, 0); return; }

    // Burst option
    if ((P.st == S_HIT || P.st == S_AIRHIT || P.st == S_PULLED) && !P.kd &&
        P.en >= g.cf.en_bar && P.combo >= 1 && P.hp > 0) {
        push(0, 0, A_BURST, 0);
        push(0, 0, 0, 0);
        return;
    }

    bool gr = P.plat >= -1;
    if (g.can_cancel(P)) {
        push(0, 0, 0, 0);
        if (P.st == S_L1 || P.st == S_L2) push(0, 0, A_LIGHT, tf);
        if (P.st == S_L1 || P.st == S_L2 || P.st == S_AIRL || P.st == S_L3 || P.st == S_HEAVY || P.st == S_AIRH) {
            if (P.st == S_AIRL) {
                push(0, 0, A_HEAVY, tf);
                push(0, -1, A_HEAVY, tf);
            } else if (P.st == S_AIRH || P.st == S_AIRL) {
            } else {
                push(0, 0, A_HEAVY, tf);
                push(0, 1, A_HEAVY, tf);
            }
        }
        if (can_skill_now(g, P, false)) push(0, 0, A_SKILL, tf);
        if (P.en >= 3 * g.cf.en_bar) push(0, 0, A_SUPER, tf);
        return;
    }

    if (is_attack(P.st)) {
        push(0, 0, 0, 0);
        if (P.st == S_UPPER && P.hit == 1) push(dir, 1, 0, tf);
        return;
    }
    if (!(P.st == S_IDLE || P.st == S_GUARD)) {
        push(0, 0, 0, 0);
        return;
    }

    push(0, 0, 0, tf);
    push(0, 0, 0, 0);
    if (gr) {
        push(0, 0, A_GUARD, tf);
        push(dir, 0, 0, tf);
        push(away, 0, 0, tf);
        push(0, 1, 0, tf);
        push(dir, 1, 0, tf);
        push(away, 1, 0, tf);
        if (P.plat >= 0) push(0, -1, 0, tf);
        if (P.dcd == 0) {
            push(dir, 0, A_DASH, tf);
            push(away, 0, A_DASH, tf);
        }
        push(0, 0, A_LIGHT, tf);
        push(0, 0, A_HEAVY, tf);
        push(0, 1, A_HEAVY, tf);
        push(0, 0, A_THROW, tf);
    } else {
        push(dir, 0, 0, tf);
        push(away, 0, 0, tf);
        if (!P.jumps && P.jt >= g.cf.jump2_gap) {
            push(0, 1, 0, tf);
            push(dir, 1, 0, tf);
            push(away, 1, 0, tf);
        }
        push(0, 0, A_LIGHT, tf);
        push(0, 0, A_HEAVY, tf);
        push(0, -1, A_HEAVY, tf);
    }
    if (can_skill_now(g, P, false)) push(0, 0, A_SKILL, tf);
    if (P.en >= 3 * g.cf.en_bar) push(0, 0, A_SUPER, tf);
}

// ---- compact hidden-action plans for the 6-frame opponent predictor
enum PlanType {
    HP_POLICY = 0,
    HP_NONE, HP_GUARD, HP_WALK_TO, HP_WALK_AWAY,
    HP_DASH_TO, HP_DASH_AWAY,
    HP_JUMP_NEUTRAL, HP_JUMP_AIRL, HP_JUMP_AIRH, HP_JUMP_SLAM,
    HP_ATTACK1, HP_ATTACK_STR,
    HP_HEAVY, HP_UPPER, HP_THROW, HP_SKILL, HP_SUPER, HP_DROP, HP_BURST,
    HP_TYPE_N
};
enum PlanPre { PRE_STAND = 0, PRE_WALK = 1, PRE_GUARD = 2 };
struct HiddenPlan {
    unsigned char type = HP_NONE, trig = 0, pre = PRE_STAND;
};

static Action hidden_plan_action(const Game& g, int actor, const HiddenPlan& pl, int k) {
    if (pl.type == HP_POLICY) return fast_policy(g, actor, 0);
    Action a;
    const Player& P = g.p[actor];
    if (P.st == S_KO || P.hp <= 0) return a;
    int e = -1;
    if (!nearest_enemy(g, actor, e)) return a;
    const Player& E = g.p[e];
    int dir = E.x >= P.x ? 1 : -1;
    if (E.x == P.x) dir = (int)P.face;
    int tf = dir, away = -dir;
    bool gr = P.plat >= -1;
    bool can = (P.st == S_IDLE || P.st == S_GUARD);
    a.face = tf;

    // pre-trigger behavior
    if (pl.type != HP_NONE && pl.type != HP_GUARD && pl.type != HP_WALK_TO && pl.type != HP_WALK_AWAY &&
        k < (int)pl.trig) {
        if (pl.pre == PRE_WALK) {
            if (can) {
                if (gr) a.mx = dir;
                else if (iabs(E.x - P.x) > 150) a.mx = dir;
                else a.mx = 0;
            }
        } else if (pl.pre == PRE_GUARD) {
            if (can && gr) a.act = A_GUARD;
        }
        return a;
    }

    switch (pl.type) {
        case HP_NONE:
            return a;
        case HP_GUARD:
            if (can && gr) { a.act = A_GUARD; a.mx = 0; }
            return a;
        case HP_WALK_TO:
            if (can) a.mx = gr ? dir : (iabs(E.x - P.x) > 150 ? dir : 0);
            return a;
        case HP_WALK_AWAY:
            if (can) a.mx = gr ? away : (iabs(E.x - P.x) > 150 ? away : 0);
            return a;
        case HP_ATTACK1:
        case HP_ATTACK_STR: {
            if (g.can_cancel(P)) {
                if (pl.type == HP_ATTACK_STR) {
                    if (P.st == S_L1 || P.st == S_L2) { a.act = A_LIGHT; return a; }
                    if (P.st == S_AIRL) { a.act = A_HEAVY; return a; }
                }
                return a;
            }
            if (can) {
                if (gr) a.act = A_LIGHT;
                else a.act = A_LIGHT;
            }
            return a;
        }
        case HP_DASH_TO:
        case HP_DASH_AWAY:
            if (can && gr && P.dcd == 0) {
                a.act = A_DASH;
                a.mx = (pl.type == HP_DASH_TO) ? dir : away;
            }
            return a;
        case HP_DROP:
            if (can && P.plat >= 0) { a.my = -1; a.mx = 0; }
            return a;
        case HP_BURST:
            if ((P.st == S_HIT || P.st == S_AIRHIT || P.st == S_PULLED) && !P.kd &&
                P.en >= g.cf.en_bar && P.combo >= 1 && P.hp > 0)
                a.act = A_BURST;
            return a;
        case HP_JUMP_NEUTRAL:
        case HP_JUMP_AIRL:
        case HP_JUMP_AIRH:
        case HP_JUMP_SLAM: {
            if (gr) {
                if (can) {
                    a.my = 1;
                    a.mx = (pl.type == HP_JUMP_NEUTRAL) ? 0 : dir;
                }
                return a;
            }
            // airborne
            if (g.can_cancel(P) && P.st == S_AIRL) { a.act = A_HEAVY; return a; }
            if (P.st == S_IDLE) {
                i64 dx = iabs(E.x - P.x), dy = E.y - P.y;
                if (pl.type == HP_JUMP_AIRL) {
                    if (P.jt >= 2 && dx <= 1150 && E.y <= P.y + 1200 && E.y + g.cf.body_h >= P.y - 300) {
                        a.act = A_LIGHT; return a;
                    }
                } else if (pl.type == HP_JUMP_AIRH) {
                    if ((P.jt >= 4 || P.vy <= 0) && dx <= 1100 && E.y <= P.y + 1300 && E.y + g.cf.body_h >= P.y - 300) {
                        a.act = A_HEAVY; return a;
                    }
                } else if (pl.type == HP_JUMP_SLAM) {
                    if (P.vy <= 0 && dx <= 820 && P.y > E.y + 500 && P.y < E.y + 3000) {
                        a.act = A_HEAVY; a.my = -1; return a;
                    }
                }
                if (pl.type != HP_JUMP_NEUTRAL) a.mx = (E.x > P.x ? 1 : -1);
                if (dy > 700 && P.vy < 80 && !P.jumps && P.jt >= g.cf.jump2_gap) a.my = 1;
            }
            return a;
        }
        case HP_HEAVY:
            if (can) { if (gr) { a.act = A_HEAVY; a.my = 0; } else a.act = A_HEAVY; }
            return a;
        case HP_UPPER:
            if (can && gr) { a.act = A_HEAVY; a.my = 1; }
            return a;
        case HP_THROW:
            if (can && gr) { a.act = A_THROW; a.mx = 0; }
            return a;
        case HP_SKILL:
            if (can && P.scd == 0 && P.en >= g.cf.en_bar && (gr || skill_air_ok_cfg((int)P.skill, false))) {
                a.act = A_SKILL; a.mx = 0;
            }
            return a;
        case HP_SUPER:
            if (can && P.en >= 3 * g.cf.en_bar && (gr || skill_air_ok_cfg((int)P.skill, true))) {
                a.act = A_SUPER; a.mx = 0;
            }
            return a;
        default: return a;
    }
}

static void gen_root_cands(const Game& g, int actor, std::vector<Action>& out) {
    // richer/leaner set for our own one-step candidates
    out.clear();
    const Player& P = g.p[actor];
    int e = -1;
    if (!nearest_enemy(g, actor, e)) { out.push_back(Action()); return; }
    const Player& E = g.p[e];
    int dir = E.x >= P.x ? 1 : -1;
    if (E.x == P.x) dir = (int)P.face;
    int tf = dir;
    int away = -dir;
    auto push = [&](int mx, int my, int act, int face) {
        Action a; a.mx = mx; a.my = my; a.act = act; a.face = face;
        add_cand(out, a);
    };
    if (P.st == S_KO) { push(0, 0, 0, 0); return; }
    if ((P.st == S_HIT || P.st == S_AIRHIT || P.st == S_PULLED) && !P.kd &&
        P.en >= g.cf.en_bar && P.combo >= 1 && P.hp > 0) {
        push(0, 0, A_BURST, 0);
        push(0, 0, 0, 0);
        return;
    }
    bool gr = P.plat >= -1;
    if (g.can_cancel(P)) {
        push(0, 0, 0, 0);
        if (P.st == S_L1 || P.st == S_L2) push(0, 0, A_LIGHT, tf);
        if (P.st == S_AIRL) {
            push(0, 0, A_HEAVY, tf);
            push(0, -1, A_HEAVY, tf);
        } else if (P.st == S_L1 || P.st == S_L2) {
            push(0, 0, A_HEAVY, tf);
            push(0, 1, A_HEAVY, tf);
        }
        if (can_skill_now(g, P, false)) push(0, 0, A_SKILL, tf);
        if (P.en >= 3 * g.cf.en_bar) push(0, 0, A_SUPER, tf);
        return;
    }
    if (is_attack(P.st)) {
        push(0, 0, 0, 0);
        if (P.st == S_UPPER && P.hit == 1) push(dir, 1, 0, tf);
        return;
    }
    if (!(P.st == S_IDLE || P.st == S_GUARD)) {
        push(0, 0, 0, 0);
        return;
    }
    push(0, 0, 0, tf);
    if (gr) {
        push(0, 0, A_GUARD, tf);
        if (g.n > 2 && P.face != tf) push(0, 0, A_GUARD, (int)P.face);
        push(dir, 0, 0, tf);
        push(away, 0, 0, tf);
        if (P.dcd == 0) {
            push(dir, 0, A_DASH, tf);
            push(away, 0, A_DASH, tf);
        }
        push(0, 1, 0, tf);
        push(dir, 1, 0, tf);
        if (P.plat >= 0) push(0, -1, 0, tf);
        push(0, 0, A_LIGHT, tf);
        push(0, 0, A_HEAVY, tf);
        push(0, 1, A_HEAVY, tf);
        push(0, 0, A_THROW, tf);
        // throw facing reverse (towards wall for positioning) not needed
    } else {
        push(dir, 0, 0, tf);
        push(away, 0, 0, tf);
        if (!P.jumps && P.jt >= g.cf.jump2_gap) {
            push(0, 1, 0, tf);
            push(dir, 1, 0, tf);
            push(away, 1, 0, tf);
        }
        push(0, 0, A_LIGHT, tf);
        push(0, 0, A_HEAVY, tf);
        push(0, -1, A_HEAVY, tf);
    }
    if (can_skill_now(g, P, false)) push(0, 0, A_SKILL, tf);
    if (P.en >= 3 * g.cf.en_bar) push(0, 0, A_SUPER, tf);
    // make sure the model policy's choice is represented
    Action pa = fast_policy(g, actor, 0);
    add_cand(out, pa);
}

// ============================================================ evaluation

static double eval_state(const Game& g, int me, const PlanCtx& ctx) {
    const int n = g.n;
    if (g.over) {
        if (ctx.mode == 2) {
            int mt = team(g.cf, me);
            if (g.winner_team == mt) return 1000000.0;
            if (g.winner_team == -1) return 0.0;
            return -1000000.0;
        } else {
            if (g.winner == me) return 1000000.0;
            if (g.winner == -1) return 0.0;
            return -1000000.0;
        }
    }
    const Player& P = g.p[me];
    if (ctx.mode == 0) {
        int opp = 1 - me;
        double sc = (double)(P.hp - g.p[opp].hp);
        sc += 0.04 * (double)(P.en - g.p[opp].en);
        sc += 0.02 * (double)(P.gd - g.p[opp].gd);
        // prefer opponent being in a bad state
        if (g.p[opp].st == S_HIT || g.p[opp].st == S_AIRHIT) sc += 8.0;
        if (g.p[opp].st == S_DOWN) sc += 3.0;
        return sc;
    } else if (ctx.mode == 1) {
        double sc = 0.0;
        if (P.st == S_KO || P.hp <= 0) sc -= 1500.0;
        sc += (double)P.hp;
        int alive_n = 0;
        for (int j = 0; j < n; ++j) {
            if (j == me) continue;
            const Player& Q = g.p[j];
            if (Q.st == S_KO || Q.hp <= 0) sc += 250.0;
            else { alive_n++; sc -= 0.22 * (double)Q.hp; }
        }
        sc += 0.03 * (double)P.en;
        if (alive_n == 0) sc += 500.0;
        return sc;
    } else {
        // team: compare team hp totals
        int mt = team(g.cf, me);
        i64 mytot = 0, best_other = -1;
        for (int j = 0; j < n; ++j) {
            if (g.p[j].st == S_KO || g.p[j].hp <= 0) continue;
            int tj = team(g.cf, j);
            if (tj == mt) mytot += g.p[j].hp;
            else if (g.p[j].hp > best_other) best_other = g.p[j].hp;
        }
        // per-team totals
        i64 teamtot[MAXP] = {};
        for (int j = 0; j < n; ++j) {
            if (g.p[j].st == S_KO || g.p[j].hp <= 0) continue;
            int tj = team(g.cf, j);
            teamtot[tj] += g.p[j].hp;
        }
        i64 other_best = 0;
        for (int k = 0; k < n; ++k)
            if (k != mt && teamtot[k] > other_best) other_best = teamtot[k];
        double sc = (double)(mytot - other_best);
        if (P.st == S_KO || P.hp <= 0) sc -= 800.0;
        return sc;
    }
}

// ============================================================ Bot

struct Bot {
    int choose_skill(const GameInfo& gi) {
        // rush is a strong all-round pick for the aggressive simulation bot
        (void)gi;
        return K_RUSH;
    }

    struct Rec {
        i64 t = -1;
        Player p[MAXP];
        std::vector<Obj> objs;
        Action act;
    };
    std::deque<Rec> hist;
    bool grouped = false;
    int my_team = 0;
    int step_counter = 0;

    void init(const GameInfo& gi) {
        hist.clear();
        grouped = (gi.cf.mode == 2);
        my_team = gi.team_of(gi.me());
    }

    const Rec* rec_at(i64 t) const {
        if (hist.empty()) return nullptr;
        i64 base = hist.front().t;
        if (t < base || t >= base + (i64)hist.size()) return nullptr;
        return &hist[(size_t)(t - base)];
    }
    Rec* rec_at_mut(i64 t) {
        if (hist.empty()) return nullptr;
        i64 base = hist.front().t;
        if (t < base || t >= base + (i64)hist.size()) return nullptr;
        return &hist[(size_t)(t - base)];
    }

    // build exact full state at tb = max(0, t - delay)
    Game build_base(const Obs& o, i64 tb, int delay) {
        Game g(info(), o);
        g.t = tb;
        g.over = false;
        g.winner = -1;
        g.winner_team = -1;
        g.reason = 0;
        g.no = 0;
        g.events.clear();
        g.hits.clear();
        const bool at_start = (o.t == 0);
        // players
        for (int j = 0; j < o.n; ++j) {
            if (at_start) g.p[j] = o.p[j];
            else if (o.ally(j)) {
                const Rec* r = rec_at(tb);
                if (r) g.p[j] = r->p[j];
                else g.p[j] = o.p[j];
            } else {
                g.p[j] = o.p[j];
            }
        }
        // objects: ally-owned at tb from history; enemy-owned at tb from current delayed obs
        std::vector<Obj> ob;
        if (at_start) {
            for (const auto& w : o.objs) ob.push_back(w);
        } else {
            const Rec* r = rec_at(tb);
            if (r) {
                for (const auto& w : r->objs)
                    if (o.ally((int)w.owner)) ob.push_back(w);
            }
            for (const auto& w : o.objs)
                if (!o.ally((int)w.owner)) ob.push_back(w);
        }
        for (const auto& w : ob) if (g.no < MAXOBJ) g.o[g.no++] = w;
        sort_objs(g);
        return g;
    }

    // Duel particle filter / beam over hidden 6 frames (fast Mini state copies)
    struct MiniPart { Mini m; double w; };
    void predict_duel(const Obs& o, const Game& base, i64 tb, Game& scratch, std::vector<MiniPart>& beliefs) {
        beliefs.clear();
        int me = o.seat;
        int en = 1 - me;
        int hidden = (int)(o.t - tb);
        Mini root;
        mini_save(base, root);
        if (hidden <= 0) {
            beliefs.push_back({root, 1.0});
            return;
        }
        // Build compact plan set
        std::vector<HiddenPlan> plans;
        plans.reserve(240);
        const Player& ep0 = root.p[en];
        const Config& cfp = base.cf;
        int ep_rem = ep0.len > 0 ? (int)(ep0.len - ep0.f + 1) : 999;
        bool burst_ok = (ep0.st == S_HIT || ep0.st == S_AIRHIT || ep0.st == S_PULLED) && !ep0.kd &&
                        ep0.en >= cfp.en_bar && ep0.combo >= 1 && ep0.hp > 0;
        bool choice = (ep0.st == S_IDLE || ep0.st == S_GUARD || is_attack(ep0.st) ||
                       (ep0.st == S_UPPER && ep0.hit == 1) || burst_ok ||
                       (ep0.len > 0 && ep_rem <= hidden + 1));
        plans.push_back({HP_POLICY, 0, PRE_STAND});
        if (!choice) {
            // No meaningful hidden choice: policy simulation single plan is enough.
        } else {
        plans.push_back({HP_NONE, 0, PRE_STAND});
        plans.push_back({HP_GUARD, 0, PRE_STAND});
        plans.push_back({HP_WALK_TO, 0, PRE_STAND});
        plans.push_back({HP_WALK_AWAY, 0, PRE_STAND});
        bool ep_gr = ep0.plat >= -1;
        bool may_skill = ep0.scd <= hidden + 1 && ep0.en + 6 * hidden >= cfp.en_bar &&
                         (ep_gr || skill_air_ok_cfg((int)ep0.skill, false));
        bool may_super = ep0.en + 6 * hidden >= 3 * cfp.en_bar &&
                         (ep_gr || skill_air_ok_cfg((int)ep0.skill, true));
        for (int trig = 0; trig < hidden; ++trig) {
            auto add = [&](int t, int pre) { plans.push_back({(unsigned char)t, (unsigned char)trig, (unsigned char)pre}); };
            // pre: standing
            add(HP_DASH_TO, PRE_STAND); add(HP_DASH_AWAY, PRE_STAND);
            add(HP_JUMP_NEUTRAL, PRE_STAND); add(HP_JUMP_AIRL, PRE_STAND);
            add(HP_JUMP_AIRH, PRE_STAND); add(HP_JUMP_SLAM, PRE_STAND);
            add(HP_ATTACK1, PRE_STAND); add(HP_ATTACK_STR, PRE_STAND);
            add(HP_HEAVY, PRE_STAND); add(HP_UPPER, PRE_STAND);
            add(HP_THROW, PRE_STAND);
            if (may_skill) add(HP_SKILL, PRE_STAND);
            if (may_super) add(HP_SUPER, PRE_STAND);
            add(HP_DROP, PRE_STAND);
            if (burst_ok) add(HP_BURST, PRE_STAND);
            // pre: walking in
            add(HP_DASH_TO, PRE_WALK); add(HP_DASH_AWAY, PRE_WALK);
            add(HP_JUMP_AIRL, PRE_WALK); add(HP_JUMP_AIRH, PRE_WALK);
            add(HP_JUMP_SLAM, PRE_WALK);
            add(HP_ATTACK1, PRE_WALK); add(HP_ATTACK_STR, PRE_WALK);
            add(HP_HEAVY, PRE_WALK); add(HP_UPPER, PRE_WALK);
            add(HP_THROW, PRE_WALK);
            if (may_skill) add(HP_SKILL, PRE_WALK);
            if (may_super) add(HP_SUPER, PRE_WALK);
            add(HP_DROP, PRE_WALK);
            // pre: guarding
            add(HP_JUMP_AIRL, PRE_GUARD);
            add(HP_ATTACK1, PRE_GUARD); add(HP_ATTACK_STR, PRE_GUARD);
            add(HP_THROW, PRE_GUARD);
            if (may_skill) add(HP_SKILL, PRE_GUARD);
            if (may_super) add(HP_SUPER, PRE_GUARD);
        }
        }

        mini_load(scratch, root);
        Action pol0 = fast_policy(scratch, en, 0);
        std::vector<MiniPart> accepted;
        accepted.reserve(plans.size());
        auto plan_prior = [&](const HiddenPlan& pl) -> double {
            double w = 1.0;
            switch (pl.type) {
                case HP_POLICY: w = 4.5; break;
                case HP_NONE: w = 0.75; break;
                case HP_GUARD: w = 0.95; break;
                case HP_WALK_TO: w = 1.10; break;
                case HP_WALK_AWAY: w = 0.55; break;
                case HP_DASH_TO: w = 0.55; break;
                case HP_DASH_AWAY: w = 0.40; break;
                case HP_JUMP_NEUTRAL: w = 0.45; break;
                case HP_JUMP_AIRL: w = 0.55; break;
                case HP_JUMP_AIRH: w = 0.45; break;
                case HP_JUMP_SLAM: w = 0.40; break;
                case HP_ATTACK1: w = 0.75; break;
                case HP_ATTACK_STR: w = 1.25; break;
                case HP_HEAVY: w = 0.80; break;
                case HP_UPPER: w = 0.40; break;
                case HP_THROW: w = 0.75; break;
                case HP_SKILL: w = 1.15; break;
                case HP_SUPER: w = 1.55; break;
                case HP_DROP: w = 0.50; break;
                case HP_BURST: w = 0.90; break;
                default: break;
            }
            if (pl.pre == PRE_WALK) w *= 0.90;
            else if (pl.pre == PRE_GUARD) w *= 0.75;
            if (pl.type != HP_POLICY) {
                const Player& ep = root.p[en];
                if (pl.type == HP_BURST) {
                    if (!((ep.st == S_HIT || ep.st == S_AIRHIT || ep.st == S_PULLED) && !ep.kd && ep.en >= g_cf_bar())) w *= 0.15;
                } else if (pl.type == HP_SUPER) {
                    if (ep.en + 6 * (int)hidden < 3 * (int)g_cf_bar()) w *= 0.15;
                } else if (pl.type == HP_SKILL) {
                    if (ep.en + 6 * (int)hidden < (int)g_cf_bar()) w *= 0.2;
                }
            }
            return w;
        };

        // Simulate each plan, rejecting it if our observed own-state trajectory mismatches.
        for (const HiddenPlan& pl : plans) {
            mini_load(scratch, root);
            Action pa0 = hidden_plan_action(scratch, en, pl, 0);
            double w = plan_prior(pl);
            if (pl.type != HP_POLICY) {
                bool same_all = (pa0.act == pol0.act && pa0.mx == pol0.mx && pa0.my == pol0.my);
                bool same_act = (pa0.act == pol0.act && pa0.act != 0);
                bool same_move = (pa0.act == 0 && pol0.act == 0 && pa0.mx == pol0.mx && pa0.my == pol0.my);
                if (same_all) w *= 1.8;
                else if (same_act) w *= 1.15;
                else if (same_move) w *= 1.10;
                else w *= 0.78;
            }
            bool ok = true;
            for (int k = 0; k < hidden; ++k) {
                i64 step_t = tb + k;
                const Rec* r = rec_at(step_t);
                Action mya;
                if (r) mya = r->act;
                Action ea = hidden_plan_action(scratch, en, pl, k);
                Action acts[MAXP];
                acts[me] = mya;
                acts[en] = ea;
                scratch.step(acts);
                step_counter += 2;
                Player actualMe;
                if (step_t + 1 < o.t) {
                    const Rec* r2 = rec_at(step_t + 1);
                    actualMe = r2 ? r2->p[me] : o.p[me];
                } else {
                    actualMe = o.p[me];
                }
                if (player_err(scratch.p[me], actualMe) != 0) { ok = false; break; }
            }
            if (!ok) continue;
            MiniPart mp;
            mini_save(scratch, mp.m);
            mp.w = w;
            accepted.push_back(std::move(mp));
        }
        if (accepted.empty()) {
            // Fallback: advance with policy model, ignoring validation
            mini_load(scratch, root);
            for (int k = 0; k < hidden; ++k) {
                const Rec* r = rec_at(tb + k);
                Action acts[MAXP];
                if (r) acts[me] = r->act;
                acts[en] = fast_policy(scratch, en, 0);
                scratch.step(acts);
                step_counter += 2;
            }
            MiniPart mp;
            mini_save(scratch, mp.m);
            mp.w = 1.0;
            accepted.push_back(std::move(mp));
        }
        // Cluster final beliefs by enemy state.
        struct Clus { Mini m; double w; };
        std::vector<Clus> cls;
        for (auto& p : accepted) {
            const Player& ep = p.m.p[en];
            int found = -1;
            for (int c = 0; c < (int)cls.size(); ++c) {
                const Player& q = cls[c].m.p[en];
                if (ep.st == q.st && ep.f == q.f && ep.hit == q.hit && ep.hp == q.hp &&
                    iabs(ep.x - q.x) <= 120 && iabs(ep.y - q.y) <= 120 && ep.face == q.face) {
                    found = c; break;
                }
            }
            if (found >= 0) cls[found].w += p.w;
            else cls.push_back({p.m, p.w});
        }
        std::sort(cls.begin(), cls.end(), [](const Clus& a, const Clus& b) { return a.w > b.w; });
        int keep = imin((int)cls.size(), 8);
        double sumw = 0;
        for (int c = 0; c < keep; ++c) sumw += cls[c].w;
        if (sumw <= 0) sumw = 1;
        for (int c = 0; c < keep; ++c) {
            beliefs.push_back({cls[c].m, cls[c].w / sumw});
        }
    }

    static i64 g_cf_bar() { return info().cf.en_bar; }

    // FFA multi-player hidden-plan particle filter (validated against our exact own-state history)
    void predict_ffa(const Obs& o, const Game& base, i64 tb, Game& scratch, std::vector<MiniPart>& beliefs) {
        beliefs.clear();
        int me = o.seat;
        int hidden = (int)(o.t - tb);
        Mini root;
        mini_save(base, root);
        if (hidden <= 0) {
            beliefs.push_back({root, 1.0});
            return;
        }
        const Config& cf = base.cf;
        auto repair_own_objs = [&](Mini& m) {
            Obj tmp[MAXOBJ];
            int cnt = 0;
            for (int k = 0; k < m.no; ++k)
                if (!o.ally((int)m.o[k].owner) && cnt < MAXOBJ) tmp[cnt++] = m.o[k];
            for (const auto& w : o.objs)
                if (o.ally((int)w.owner) && cnt < MAXOBJ) tmp[cnt++] = w;
            m.no = cnt;
            for (int k = 0; k < cnt; ++k) m.o[k] = tmp[k];
            std::sort(m.o, m.o + m.no, [](const Obj& a, const Obj& b) {
                if (a.age != b.age) return a.age > b.age;
                if (a.owner != b.owner) return a.owner < b.owner;
                return a.kind < b.kind;
            });
            m.t = o.t;
            m.over = false;
            m.winner = -1;
            m.winner_team = -1;
            m.reason = 0;
        };
        struct Acc { Mini m; double w; };
        std::vector<Acc> acc;
        acc.reserve(96);
        auto try_job = [&](const HiddenPlan* pj, double w) -> bool {
            Mini cur = root;
            for (int k = 0; k < hidden; ++k) {
                Action acts[MAXP];
                for (int j = 0; j < o.n; ++j) {
                    if (j == me) {
                        const Rec* r = rec_at(tb + k);
                        acts[j] = r ? r->act : Action();
                    } else {
                        mini_load(scratch, cur);
                        // compute against the same pre-step state cur, not modified history
                        acts[j] = hidden_plan_action(scratch, j, pj[j], k);
                    }
                }
                mini_load(scratch, cur);
                scratch.step(acts);
                step_counter += o.n;
                Player actualMe;
                if (tb + k + 1 < o.t) {
                    const Rec* r2 = rec_at(tb + k + 1);
                    actualMe = r2 ? r2->p[me] : o.p[me];
                } else actualMe = o.p[me];
                if (player_err(scratch.p[me], actualMe) != 0) return false;
                mini_save(scratch, cur);
            }
            repair_own_objs(cur);
            acc.push_back({cur, w});
            return true;
        };
        HiddenPlan basepj[MAXP];
        for (int j = 0; j < o.n; ++j) basepj[j] = HiddenPlan{HP_POLICY, 0, PRE_STAND};
        try_job(basepj, 1.5);
        // per-actor alternative hypotheses
        for (int j = 0; j < o.n; ++j) {
            if (j == me || !o.alive(j) || !is_enemy_team(base, me, j)) continue;
            const Player& ep = root.p[j];
            int rem = ep.len > 0 ? (int)(ep.len - ep.f + 1) : 999;
            bool burst_ok = (ep.st == S_HIT || ep.st == S_AIRHIT || ep.st == S_PULLED) && !ep.kd &&
                            ep.en >= cf.en_bar && ep.combo >= 1 && ep.hp > 0;
            bool freeA = (ep.st == S_IDLE || ep.st == S_GUARD || is_attack(ep.st) ||
                          (ep.st == S_UPPER && ep.hit == 1) || burst_ok || (ep.len > 0 && rem <= hidden + 1));
            if (!freeA) continue;
            bool gr = ep.plat >= -1;
            bool mayS = ep.scd <= hidden + 1 && ep.en + 6 * hidden >= cf.en_bar &&
                        (gr || skill_air_ok_cfg((int)ep.skill, false));
            bool mayX = ep.en + 6 * hidden >= 3 * cf.en_bar &&
                        (gr || skill_air_ok_cfg((int)ep.skill, true));
            HiddenPlan alts[16]; double aw[16]; int na = 0;
            auto addAlt = [&](int t, int trig, int pre, double w) {
                if (na < 16) { alts[na] = HiddenPlan{(unsigned char)t, (unsigned char)trig, (unsigned char)pre}; aw[na] = w; ++na; }
            };
            addAlt(HP_NONE, 0, PRE_STAND, 0.45);
            addAlt(HP_GUARD, 0, PRE_STAND, 0.45);
            addAlt(HP_WALK_TO, 0, PRE_STAND, 0.60);
            addAlt(HP_WALK_AWAY, 0, PRE_STAND, 0.40);
            addAlt(HP_ATTACK_STR, 0, PRE_STAND, 0.65);
            if (hidden >= 3) addAlt(HP_ATTACK_STR, 2, PRE_WALK, 0.65);
            addAlt(HP_DASH_TO, 0, PRE_STAND, 0.45);
            addAlt(HP_JUMP_AIRL, 1, PRE_WALK, 0.40);
            addAlt(HP_JUMP_SLAM, 1, PRE_WALK, 0.35);
            if (mayS) {
                addAlt(HP_SKILL, 0, PRE_STAND, 0.75);
                if (hidden >= 3) addAlt(HP_SKILL, 2, PRE_WALK, 0.65);
            }
            if (mayX) addAlt(HP_SUPER, 0, PRE_STAND, 1.05);
            if (ep.plat >= 0) addAlt(HP_DROP, 0, PRE_STAND, 0.35);
            for (int a = 0; a < na; ++a) {
                HiddenPlan pj[MAXP];
                for (int q = 0; q < o.n; ++q) pj[q] = basepj[q];
                pj[j] = alts[a];
                try_job(pj, aw[a]);
            }
        }
        // a few correlated scenarios
        {
            HiddenPlan pj[MAXP];
            for (int q = 0; q < o.n; ++q) pj[q] = HiddenPlan{HP_WALK_TO, 0, PRE_STAND};
            try_job(pj, 0.35);
            for (int q = 0; q < o.n; ++q) pj[q] = HiddenPlan{HP_GUARD, 0, PRE_STAND};
            try_job(pj, 0.25);
            for (int q = 0; q < o.n; ++q) pj[q] = HiddenPlan{HP_ATTACK_STR, 0, PRE_STAND};
            try_job(pj, 0.25);
            for (int q = 0; q < o.n; ++q) pj[q] = HiddenPlan{HP_ATTACK_STR, 2, PRE_WALK};
            try_job(pj, 0.25);
        }
        if (acc.empty()) {
            mini_load(scratch, root);
            predict_multi(o, scratch, tb, scratch, beliefs);
            return;
        }
        // cluster by complete enemy configuration
        struct Cl { Mini m; double w; };
        std::vector<Cl> cls;
        auto same_cfg = [&](const Mini& a, const Mini& b) {
            for (int j = 0; j < o.n; ++j) {
                if (j == me || o.ally(j)) continue;
                const Player& x = a.p[j];
                const Player& y = b.p[j];
                if (x.st != y.st || x.f != y.f || x.hit != y.hit || x.hp != y.hp ||
                    iabs(x.x - y.x) > 140 || iabs(x.y - y.y) > 140 || x.face != y.face) return false;
            }
            return true;
        };
        for (auto& p : acc) {
            int found = -1;
            for (int c = 0; c < (int)cls.size(); ++c) if (same_cfg(p.m, cls[c].m)) { found = c; break; }
            if (found >= 0) cls[found].w += p.w;
            else cls.push_back({p.m, p.w});
        }
        std::sort(cls.begin(), cls.end(), [](const Cl& a, const Cl& b) { return a.w > b.w; });
        int keep = imin((int)cls.size(), 6);
        double sumw = 0;
        for (int c = 0; c < keep; ++c) sumw += cls[c].w;
        if (sumw <= 0) sumw = 1;
        for (int c = 0; c < keep; ++c) {
            // keep the highest-weight representative, but merge weights
            beliefs.push_back({cls[c].m, cls[c].w / sumw});
        }
    }

    // Multi-player approximate prediction: simulate hidden frames with policy, then repair current ally data
    void predict_multi(const Obs& o, const Game& base, i64 tb, Game& g, std::vector<MiniPart>& beliefs) {
        beliefs.clear();
        int me = o.seat;
        int hidden = (int)(o.t - tb);
        Mini root;
        mini_save(base, root);
        mini_load(g, root);
        for (int k = 0; k < hidden; ++k) {
            Action acts[MAXP];
            for (int j = 0; j < g.n; ++j) acts[j] = Action();
            const Rec* r = rec_at(tb + k);
            if (r) acts[me] = r->act;
            for (int j = 0; j < g.n; ++j)
                if (j != me) acts[j] = fast_policy(g, j, 0);
            g.step(acts);
            step_counter += g.n;
        }
        // repair actual current own/ally player states and ally-owned objects
        g.t = o.t;
        g.over = false;
        g.winner = -1;
        g.winner_team = -1;
        for (int j = 0; j < g.n; ++j) {
            if (o.ally(j)) g.p[j] = o.p[j];
        }
        // rebuild objects: keep predicted enemy-owned objects, use current ally-owned objects
        Obj no[MAXOBJ]; int cnt = 0;
        for (int k = 0; k < g.no; ++k)
            if (!o.ally((int)g.o[k].owner) && cnt < MAXOBJ) no[cnt++] = g.o[k];
        for (const auto& w : o.objs)
            if (o.ally((int)w.owner) && cnt < MAXOBJ) no[cnt++] = w;
        g.no = cnt;
        for (int k = 0; k < cnt; ++k) g.o[k] = no[k];
        sort_objs(g);
        Mini m;
        mini_save(g, m);
        beliefs.push_back({m, 1.0});
    }

    Action decide(const Obs& o) {
        const Config& cf = info().cf;
        const int me = o.seat;
        step_counter = 0;

        // record current observation
        Rec rc;
        rc.t = o.t;
        for (int j = 0; j < o.n; ++j) rc.p[j] = o.p[j];
        rc.objs = o.objs;
        hist.push_back(std::move(rc));
        while (hist.size() > 48) hist.pop_front();

        // If game over or we are KO, none
        if (o.p[me].st == S_KO || o.p[me].hp <= 0) return Action();

        // Fast paths: when our input has no meaningful choice, skip prediction entirely.
        {
            const Player& P0 = o.p[me];
            if (P0.st == S_HIT || P0.st == S_AIRHIT || P0.st == S_PULLED) {
                Action a;
                if (!P0.kd && P0.en >= cf.en_bar && P0.combo >= 1 && P0.hp > 0) a.act = A_BURST;
                if (auto* rr = rec_at_mut(o.t)) rr->act = a;
                return a;
            }
            bool cancelable = g_can_cancel_state(P0, cf);
            bool upper_chase = (P0.st == S_UPPER && P0.hit == 1 &&
                                P0.f > cf.mv[M_UPPER].s + cf.mv[M_UPPER].a);
            if (!(P0.st == S_IDLE || P0.st == S_GUARD || cancelable || upper_chase)) {
                Action a;
                if (auto* rr = rec_at_mut(o.t)) rr->act = a;
                return a;
            }
        }

        i64 tb = imax(0, o.t - cf.delay);
        Game sim = build_base(o, tb, (int)cf.delay);

        std::vector<MiniPart> beliefs;
        int alive_enemies = 0;
        for (int j = 0; j < o.n; ++j)
            if (j != me && o.alive(j) && team(cf, me) != team(cf, j)) ++alive_enemies;
        if (o.n == 2 && alive_enemies == 1) {
            predict_duel(o, sim, tb, sim, beliefs);
        } else if (cf.mode == 1 && o.n > 2) {
            predict_ffa(o, sim, tb, sim, beliefs);
        } else {
            predict_multi(o, sim, tb, sim, beliefs);
        }
        if (beliefs.empty()) {
            Mini m;
            mini_save(sim, m);
            beliefs.push_back({m, 1.0});
        }

        // If our state cannot act, still use quick policy (handles burst, cancels, upper jump)
        const Player& P0 = o.p[me];
        bool flexible = (P0.st == S_IDLE || P0.st == S_GUARD || g_can_cancel_state(P0, cf) ||
                         (P0.st == S_HIT || P0.st == S_AIRHIT || P0.st == S_PULLED) ||
                         P0.st == S_UPPER);
        if (!flexible) {
            mini_load(sim, beliefs[0].m);
            Action best = fast_policy(sim, me, 0);
            if (o.grouped) {
                int k = o.nearest();
                if (k >= 0 && o.alive(k)) best.msg = Message{1, 0, k};
            }
            if (auto* rr = rec_at_mut(o.t)) rr->act = best;
            return best;
        }

        // root candidates based on predicted current representative
        std::vector<Action> cands;
        mini_load(sim, beliefs[0].m);
        gen_root_cands(sim, me, cands);
        if (cands.empty()) cands.push_back(Action());

        PlanCtx ctx;
        ctx.me = me;
        ctx.mode = (int)cf.mode;
        ctx.n = o.n;

        // Evaluate with rollout.  Budget-aware.
        const int H = (o.n == 2 ? 22 : (cf.mode == 1 ? 18 : 16));
        const int maxBel = (o.n == 2 ? 6 : (cf.mode == 1 ? 4 : 1));
        int nb = imin((int)beliefs.size(), maxBel);
        double wsum = 0;
        for (int b = 0; b < nb; ++b) wsum += beliefs[b].w;
        if (wsum <= 0) wsum = 1;

        // policy fallback value
        mini_load(sim, beliefs[0].m);
        Action pol_act = fast_policy(sim, me, 0);
        Action best = pol_act;
        double best_score = -1e18;
        bool timed_out = false;

        std::vector<Action> eval_cands;
        // always include policy action first
        add_cand(eval_cands, pol_act);
        for (const auto& a : cands) add_cand(eval_cands, a);
        if (o.grouped) {
            std::vector<Action> safe_cands;
            for (const auto& ra : eval_cands) {
                mini_load(sim, beliefs[0].m);
                if (!immediate_ally_risk(sim, me, ra)) safe_cands.push_back(ra);
            }
            if (!safe_cands.empty()) eval_cands.swap(safe_cands);
        }

        for (int ci = 0; ci < (int)eval_cands.size(); ++ci) {
            const int step_limit = (o.n == 2 ? 7600 : (o.n == 3 ? 4600 : (o.n == 4 ? 4400 : (o.n == 5 ? 5200 : 6000))));
            if (ci > 0 && step_counter > step_limit) { timed_out = true; break; }
            const Action& ra = eval_cands[ci];
            double total = 0;
            for (int b = 0; b < nb; ++b) {
                mini_load(sim, beliefs[b].m);
                Action acts[MAXP];
                // step 0: our candidate, others policy
                for (int j = 0; j < sim.n; ++j) {
                    if (j == me) acts[j] = ra;
                    else acts[j] = fast_policy(sim, j, 1);
                }
                sim.step(acts);
                step_counter += sim.n;
                for (int h = 1; h < H && !sim.over; ++h) {
                    for (int j = 0; j < sim.n; ++j) acts[j] = fast_policy(sim, j, j == me ? 0 : 1);
                    sim.step(acts);
                    step_counter += sim.n;
                }
                double val = eval_state(sim, me, ctx);
                total += beliefs[b].w * val;
            }
            double score = total / wsum;
            // small tie-break: prefer model policy action
            if (same_action(ra, pol_act)) score += 0.001;
            if (score > best_score) { best_score = score; best = ra; }
            (void)timed_out;
        }
        if (o.grouped) {
            int k = o.nearest();
            if (k >= 0 && o.alive(k)) best.msg = Message{1, 0, k};
        }
        // Lines shown in replays (valid UTF-8, each <= 20 scalars, total line <= 200 bytes)
        if (o.t == 0) {
            best.say = "武林大会，请赐教！";
            best.last_words = "技不如人，来日再战！";
            best.victory = "天下武功，唯快不破！";
        } else if (best.act == A_SUPER) {
            best.say = "流光突进，破阵！";
        } else {
            bool near_ko = false;
            for (int j = 0; j < o.n; ++j)
                if (j != me && o.alive(j) && !o.ally(j) && o.p[j].hp <= 180) near_ko = true;
            if (near_ko) best.say = "倒下吧！";
        }
        if (auto* rr = rec_at_mut(o.t)) rr->act = best;
        return best;
    }

    static bool g_can_cancel_state(const Player& P, const Config& cf) {
        if (!(is_attack(P.st) && P.hit && P.f > 0)) return false;
        int mk = attack_move(P.st);
        if (mk < 0) return false;
        return P.f > cf.mv[mk].s;
    }
};

FIGHT_MAIN(Bot)
