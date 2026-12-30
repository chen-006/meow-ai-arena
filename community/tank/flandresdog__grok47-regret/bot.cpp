#define P_POS 0.7
#define P_IT 1
#ifndef P_TB
#define P_TB 5
#endif
#ifndef P_ID
#define P_ID 0
#endif
#ifndef P_IW
#define P_IW 5
#endif
#ifndef P_IT
#define P_IT 0
#endif
#ifndef P_PLY3
#define P_PLY3 0
#endif
#define P_PLY2 10
#ifndef P_PLY2
#define P_PLY2 0
#endif
#ifndef P_AGG2
#define P_AGG2 0
#endif
#ifndef P_AR
#define P_AR 3
#endif
#ifndef P_AW
#define P_AW 0
#endif
#define P_AGG 1
#ifndef P_DNG
#define P_DNG 0
#endif
#ifndef P_MIX
#define P_MIX 0
#endif
#ifndef P_AGG
#define P_AGG 0
#endif
#ifndef P_NB
#define P_NB 12
#endif
#ifndef P_NA
#define P_NA 16
#endif
#define P_SW 8
#define P_RNG 4
#ifndef P_RNG
#define P_RNG 7
#endif
#ifndef P_BRNG
#define P_BRNG 30
#endif
#ifndef P_FAR
#define P_FAR 2
#endif
#ifndef P_SW
#define P_SW 11
#endif
#ifndef P_KILL
#define P_KILL 0.8
#endif
#ifndef P_BUL
#define P_BUL 0.7
#endif
#ifndef P_BASE
#define P_BASE 40.0
#endif
#ifndef P_ALIVE
#define P_ALIVE 2.0
#endif
#ifndef P_HP
#define P_HP 3.2
#endif
#ifndef P_LV
#define P_LV 3.0
#endif
#ifndef P_POS
#define P_POS 0.45
#endif
#ifndef P_SUP
#define P_SUP 13.5
#endif
#ifndef P_DEF
#define P_DEF 6
#endif
#ifndef P_DEPTH
#define P_DEPTH 2
#endif
#ifndef P_RISK
#define P_RISK 0.15
#endif
#ifndef P_THR
#define P_THR 7
#endif
#ifndef P_EQ
#define P_EQ 0.7
#endif
#ifndef P_READY
#define P_READY 0.8
#endif
#ifndef P_RING
#define P_RING 0.6
#endif
#ifndef P_EXP
#define P_EXP 0.35
#endif
#include "tank.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

using namespace tank;

#ifndef FIXED_NODES
#define FIXED_NODES 0
#endif

namespace {

constexpr int INF = 30000;
int ME = 0;
long nodes = 0;
double stopAt = 4.0;
uint64_t rs = 88172645463325252ULL;
inline uint32_t rnd() { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return uint32_t(rs >> 11); }
inline double frand() { return (rnd() & 0xffffff) / double(0x1000000); }

inline int manh(int a, int b) { return std::abs(cell_x(a) - cell_x(b)) + std::abs(cell_y(a) - cell_y(b)); }

struct Field { int16_t d[CELLS]; };

Field atkF[2][2];      // [seat attacking][steel breaker]
Field supF[MAX_SUPPLY];
Field defF[6];         // per tank defense field
uint64_t cachedHash = ~0ULL;

// Dijkstra on small integer costs. Sources already placed in f.
void dijkstra(const State& s, Field& f, bool steel) {
    // bucket queue
    static std::vector<int> bk[400];
    for (auto& b : bk) b.clear();
    int maxc = 0;
    for (int c = 0; c < CELLS; ++c) if (f.d[c] < 400) { bk[f.d[c]].push_back(c); maxc = std::max(maxc, (int)f.d[c]); }
    for (int cost = 0; cost <= maxc && cost < 400; ++cost) {
        for (size_t q = 0; q < bk[cost].size(); ++q) {
            int c = bk[cost][q];
            if (f.d[c] != cost) continue;
            uint8_t g = s.grid[c];
            int w = 2;
            if (g == BRICK || g == STEEL) w = 6;
            for (int d = 0; d < 4; ++d) {
                int n = c + DIR_DELTA[d];
                uint8_t h = s.grid[n];
                if (h != EMPTY && h != BRICK && !(steel && h == STEEL)) continue;
                int nc = cost + w;
                if (nc < f.d[n] && nc < 400) {
                    f.d[n] = nc;
                    bk[nc].push_back(n);
                    if (nc > maxc) maxc = nc;
                }
            }
        }
    }
}

void clearF(Field& f) { for (int c = 0; c < CELLS; ++c) f.d[c] = INF; }

void buildAttack(const State& s, int seat, int steel) {
    Field& f = atkF[seat][steel];
    clearF(f);
    int b = s.base_pos[1 - seat];
    for (int d = 0; d < 4; ++d) {
        int walls = 0, k = 0;
        for (int c = b + DIR_DELTA[d];; c += DIR_DELTA[d]) {
            ++k;
            uint8_t g = s.grid[c];
            if (g == OUTSIDE || g == BASE0 || g == BASE1) break;
            if (g == STEEL && !steel) break;
            if (g == EMPTY || g == BRICK || g == STEEL) {
                int cost = walls * 5 + std::max(0, k - 2) * P_FAR;
                if (g != EMPTY) cost += 3;
                f.d[c] = std::min<int>(f.d[c], cost);
            }
            if (g == BRICK || g == STEEL) ++walls;
        }
    }
    dijkstra(s, f, steel);
}

void buildMaps(const State& s) {
    if (s.wall_hash == cachedHash) return;
    cachedHash = s.wall_hash;
    for (int seat = 0; seat < 2; ++seat) { buildAttack(s, seat, 0); buildAttack(s, seat, 1); }
    for (int k = 0; k < s.n_supply; ++k) {
        clearF(supF[k]);
        supF[k].d[s.supply[k]] = 0;
        dijkstra(s, supF[k], false);
    }
}

enum { G_ATK = 0, G_SUP = 1, G_DEF = 10 };
int goal[6];
int rootPos[6];

inline const Field& fieldOf(const State& s, int i) {
    int g = goal[i];
    if (g >= G_DEF) return defF[i];
    if (g >= G_SUP) return supF[g - G_SUP];
    return atkF[seat_of(i)][s.tank[i].level >= 2];
}

int turnsToSupply(const State& s) {
    int t = s.turn;
    if (t < s.P.supply_first) return s.P.supply_first - t;
    int r = (t - s.P.supply_first) % s.P.supply_period;
    return s.P.supply_period - r;
}

inline int tpos(const State& s, int i) { return s.tank[i].alive ? s.tank[i].pos : s.spawn[i]; }
inline double travel(const State& s, int i, int cost) {
    double t = cost / 2.0;
    if (type_of(i) == FAST) t *= 0.55;
    if (!s.tank[i].alive) t += respawn_in(s, i);
    return t;
}

void buildDef(const State& s, int i, int e) {
    Field& f = defF[i];
    clearF(f);
    int ep = tpos(s, e);
    int b = s.base_pos[seat_of(i)];
    // Intercept: cells with line of fire onto the attacker, and cells on the attacker's path to base.
    for (int d = 0; d < 4; ++d) {
        int k = 0;
        for (int c = ep + DIR_DELTA[d]; k < 4; c += DIR_DELTA[d]) {
            ++k;
            uint8_t g = s.grid[c];
            if (g != EMPTY && g != WATER) break;
            if (g == EMPTY) f.d[c] = std::min<int>(f.d[c], k <= 2 ? 0 : (k - 2) * 2);
        }
    }
    if (f.d[ep] == INF) f.d[ep] = 4;
    // block the line between attacker and base if aligned
    int bx = cell_x(b), by = cell_y(b), ex = cell_x(ep), ey = cell_y(ep);
    if (bx == ex || by == ey) {
        int dir = bx == ex ? (ey > by ? DOWN : UP) : (ex > bx ? RIGHT : LEFT);
        for (int c = b + DIR_DELTA[dir]; c != ep; c += DIR_DELTA[dir]) {
            if (s.grid[c] == EMPTY) f.d[c] = 0;
            else if (s.grid[c] != WATER && s.grid[c] != BRICK) break;
        }
    }
    dijkstra(s, f, false);
}

void assignGoals(const State& s, int seat) {
    int opp = 1 - seat;
    int ts = turnsToSupply(s);
    int left = s.P.max_turns - s.turn;

    // threats
    int threat[3]; int nt = 0;
    double thr[3];
    for (int k = 0; k < 3; ++k) {
        int e = tank_id(opp, k);
        thr[k] = 0;
        if (!s.tank[e].alive) continue;
        double t = travel(s, e, atkF[opp][s.tank[e].level >= 2].d[s.tank[e].pos]);
        thr[k] = t;
        if (t <= P_THR) threat[nt++] = e;
    }
    std::sort(threat, threat + nt, [&](int a, int b) { return thr[type_of(a)] < thr[type_of(b)]; });

    // options per tank
    struct Opt { int g; double v; };
    std::vector<Opt> opts[3];
    for (int k = 0; k < 3; ++k) {
        int i = tank_id(seat, k);
        int p = tpos(s, i);
        int lv = s.tank[i].level;
        double ta = travel(s, i, atkF[seat][lv >= 2].d[p]);
        double atkW = k == FIRE ? 1.25 : k == ARMOR ? 1.05 : 0.9;
        if (lv >= 1) atkW += 0.25;
        double av = atkW * 10 - ta * 0.35;
        if (ta > left) av -= 10;
        opts[k].push_back({G_ATK, av});
        if (lv < 2) {
            for (int q = 0; q < s.n_supply; ++q) {
                bool has = (s.star_mask >> q) & 1;
                double t = travel(s, i, supF[q].d[p]);
                double avail = has ? 0 : ts + 1;
                double when = std::max(t, avail);
                if (when > P_SW || when >= left) continue;
                double best = 1e9;
                for (int e = 0; e < 3; ++e) {
                    int j = tank_id(opp, e);
                    if (s.tank[j].level >= 2) continue;
                    best = std::min(best, travel(s, j, supF[q].d[tpos(s, j)]));
                }
                double v = P_SUP - when * 0.45;
                if (best + 1.5 < t && best <= avail + 0.5) v -= 6;
                if (k == FAST && lv == 0) v += 1.5;
                if (lv == 1) v -= 1.5;
                opts[k].push_back({G_SUP + q, v});
            }
        }
        for (int z = 0; z < nt; ++z) {
            int e = threat[z];
            double t = manh(p, s.tank[e].pos) * (k == FAST ? 0.55 : 1.0);
            if (!s.tank[i].alive) t += respawn_in(s, i);
            if (t > 10) continue;
            double urgency = P_THR - thr[type_of(e)];
            double v = P_DEF + urgency * 1.3 - t * 0.5;
            if (s.base_hp[seat] < 10) v += 2;
            opts[k].push_back({G_DEF + e, v});
        }
    }
    double bestv = -1e18; int pick[3] = {0, 0, 0};
    for (auto& a : opts[0]) for (auto& b : opts[1]) for (auto& c : opts[2]) {
        int gs[3] = {a.g, b.g, c.g};
        double v = a.v + b.v + c.v;
        bool bad = false;
        for (int x = 0; x < 3; ++x) for (int y = x + 1; y < 3; ++y)
            if (gs[x] != G_ATK && gs[x] == gs[y]) bad = true;
        if (bad) continue;
        int na = (a.g == G_ATK) + (b.g == G_ATK) + (c.g == G_ATK);
        if (na == 0) v -= 8;
        if (v > bestv) { bestv = v; pick[0] = a.g; pick[1] = b.g; pick[2] = c.g; }
    }
    for (int k = 0; k < 3; ++k) {
        int i = tank_id(seat, k);
        goal[i] = pick[k];
        if (pick[k] >= G_DEF) buildDef(s, i, pick[k] - G_DEF);
    }
}

// ---------- evaluation ----------
double tankValue(const State& s, int i) {
    const Tank& t = s.tank[i];
    if (!t.alive) return -1.2 * respawn_in(s, i);
    double v = P_ALIVE + P_HP * t.hp + P_LV * t.level;
    if (t.level >= 1 && type_of(i) == FIRE) v += 1.0;
    return v;
}

int ringCount(const State& s, int seat) {
    int b = s.base_pos[seat];
    int bx = cell_x(b), by = cell_y(b);
    int n = 0;
    for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
        int c = cell_of(bx + dx, by + dy);
        if (s.grid[c] == BRICK) ++n;
    }
    return n;
}

// exposure of base along rays: number of bricks before open
double exposure(const State& s, int seat) {
    int b = s.base_pos[seat];
    double e = 0;
    for (int d = 0; d < 4; ++d) {
        int c = b + DIR_DELTA[d];
        if (s.grid[c] == OUTSIDE) continue;
        int open = 0;
        for (; open < 8; c += DIR_DELTA[d]) {
            uint8_t g = s.grid[c];
            if (g != EMPTY && g != WATER) break;
            ++open;
        }
        e += open;
    }
    return e;
}

double sideScore(const State& s, int seat) {
    double v = 0;
    v += P_BASE * s.base_hp[seat];
    v += P_KILL * s.kills[seat];
    v += 0.25 * s.stars_eaten[seat];
    v += P_RING * ringCount(s, seat);
    v -= P_EXP * exposure(s, seat);
    for (int k = 0; k < 3; ++k) {
        int i = tank_id(seat, k);
        const Tank& t = s.tank[i];
        v += tankValue(s, i);
        int p = tpos(s, i);
        if (!t.alive && rootPos[i] != NO_CELL) p = rootPos[i];
        const Field& f = fieldOf(s, i);
        int dc = std::min<int>(f.d[p], 120);
        double w = goal[i] == G_ATK ? P_POS : P_POS+0.1;
        if (goal[i] >= G_SUP && goal[i] < G_DEF) {
            int q = goal[i] - G_SUP;
            if (t.level >= 2) w = 0;
            (void)q;
        }
        v -= w * dc;
        int ac = std::min<int>(atkF[seat][t.level >= 2].d[p], 120);
        v -= 0.12 * ac;
        if (t.alive) {
            if (can_fire(s, i)) v += P_READY;
            // standing on a live star
            if (t.level < 2 && star_at(s, t.pos)) v += 6.0;
            if (P_DNG > 0) {
                bool rdy = can_fire(s, i);
                for (int e = 0; e < 3; ++e) {
                    int j = tank_id(1 - seat, e);
                    const Tank& o = s.tank[j];
                    if (!o.alive) continue;
                    int dx = cell_x(o.pos) - cell_x(t.pos), dy = cell_y(o.pos) - cell_y(t.pos);
                    if (dx && dy) continue;
                    int dist = std::abs(dx) + std::abs(dy);
                    if (dist > 3 || !can_fire(s, j)) continue;
                    int dd = dx ? (dx > 0 ? 1 : -1) : (dy > 0 ? STRIDE : -STRIDE);
                    bool ok = true;
                    for (int c = t.pos + dd; c != o.pos; c += dd) if ((s.grid[c] != EMPTY && s.grid[c] != WATER) || tank_at(s, c) >= 0) { ok = false; break; }
                    if (!ok) continue;
                    double pen = P_DNG * (dist <= 2 ? 1.0 : 0.5) * (rdy ? 0.5 : 1.0);
                    if (t.hp <= 1) pen *= 1.5;
                    v -= pen;
                }
            }
            // spawn danger
            for (int e = 0; e < 3; ++e) {
                int j = tank_id(1 - seat, e);
                if (!s.tank[j].alive && s.spawn[j] == t.pos && respawn_in(s, j) <= 1) v -= 3;
            }
        }
    }
    return v;
}

double evalState(const State& s) {
    if (s.done) {
        if (s.winner < 0) return 0;
        return s.winner == ME ? 10000 : -10000;
    }
    double v = sideScore(s, ME) - sideScore(s, 1 - ME);
    // bullets in flight
    for (int b = 0; b < s.n_bullets; ++b) {
        const Bullet& bl = s.bullet[b];
        int k = 0;
        for (int c = bl.pos + DIR_DELTA[bl.dir];; c += DIR_DELTA[bl.dir]) {
            ++k;
            uint8_t g = s.grid[c];
            if (g == OUTSIDE) break;
            if (g == BASE0 || g == BASE1) {
                int seat = g - BASE0;
                v += (seat == ME ? -1 : 1) * P_BASE * P_BUL;
                break;
            }
            if (g == BRICK || g == STEEL) {
                if (g == BRICK || bl.steel) {
                    for (int seat = 0; seat < 2; ++seat) {
                        int bp = s.base_pos[seat];
                        if (manh(bp, c) <= 2) v += seat == ME ? -0.8 : 0.8;
                    }
                }
                break;
            }
            if (g == EMPTY) {
                int j = tank_at(s, c);
                if (j >= 0) {
                    double w = k <= 2 ? 2.0 : k <= 4 ? 0.8 : 0.3;
                    v += seat_of(j) == ME ? -w : w;
                    break;
                }
            }
        }
    }
    // threat pressure: enemies near base
    return v;
}

// ---------- cheap policy ----------
inline int endPos(const State& s, int i, Cmd c) {
    int p = s.tank[i].pos;
    if (is_move(c)) {
        int n = p + DIR_DELTA[c - 1];
        return s.grid[n] == EMPTY ? n : p;
    }
    if (is_move2(c)) {
        int d1 = (c - 9) >> 2, d2 = (c - 9) & 3;
        int n = p + DIR_DELTA[d1];
        if (s.grid[n] == EMPTY) p = n;
        n = p + DIR_DELTA[d2];
        if (s.grid[n] == EMPTY) p = n;
    }
    return p;
}

// value of firing in direction d
double fireValue(const State& s, int i, int d) {
    int seat = seat_of(i);
    int p = s.tank[i].pos;
    const Field& f = fieldOf(s, i);
    int k = 0;
    // incoming bullet
    for (int b = 0; b < s.n_bullets; ++b) {
        const Bullet& bl = s.bullet[b];
        if (bl.dir != (d ^ 1)) continue;
        for (int q = 1; q <= 6; ++q) if (p + DIR_DELTA[d] * q == bl.pos) return 8.0;
    }
    for (int c = p + DIR_DELTA[d];; c += DIR_DELTA[d]) {
        ++k;
        uint8_t g = s.grid[c];
        if (g == OUTSIDE) return -2;
        if (g == BASE0 || g == BASE1) {
            if (g - BASE0 == seat) return -20;
            return k > P_BRNG ? -1 : 14 - k * 0.3;
        }
        if (g == BRICK || g == STEEL) {
            if (g == STEEL && s.tank[i].level < 2) return -2;
            double v = -1.0;
            // opening path
            if (k <= 3 && f.d[c] < f.d[p]) v = 6.0 - k;
            // toward enemy base
            int eb = s.base_pos[1 - seat], mb = s.base_pos[seat];
            int cc = c;
            for (; ; cc += DIR_DELTA[d]) {
                uint8_t h = s.grid[cc];
                if (cc == eb) { if (k <= P_BRNG) v = std::max(v, 10.0 - k * 0.3); break; }
                if (cc == mb) { v = -8; break; }
                if (h == OUTSIDE || (h == STEEL && s.tank[i].level < 2)) break;
            }
            if (manh(c, mb) <= 1) v = -10;
            return v;
        }
        if (g == EMPTY) {
            int j = tank_at(s, c);
            if (j >= 0) {
                if (seat_of(j) == seat) return k <= 6 ? -10 : -2;
                double v = k <= 2 ? 9 : k <= 4 ? 5 : k <= P_RNG ? 2 : -1;
                if (s.tank[j].hp <= 1) v += 1;
                return v;
            }
            // enemy about to step in
            if (k <= 3) {
                for (int e = 0; e < 3; ++e) {
                    int o = tank_id(1 - seat, e);
                    if (s.tank[o].alive && manh(s.tank[o].pos, c) == 1) return 2.0;
                }
            }
        }
    }
}

// danger of cell c over next turn from existing bullets
int bulletDanger(const State& s, int c) {
    int r = 0;
    for (int b = 0; b < s.n_bullets; ++b) {
        const Bullet& bl = s.bullet[b];
        int dd = DIR_DELTA[bl.dir];
        if (bl.pos + dd == c || bl.pos + 2 * dd == c) r += 2;
        else if (bl.pos + 3 * dd == c || bl.pos + 4 * dd == c) r += 1;
    }
    return r;
}

double cmdScore(const State& s, int i, Cmd c) {
    const Tank& t = s.tank[i];
    const Field& f = fieldOf(s, i);
    int p = t.pos;
    int np = endPos(s, i, c);
    double v = (f.d[p] - f.d[np]) * 1.5;
    if (np != p && tank_at(s, np) >= 0) v -= 2;
    v -= bulletDanger(s, np) * 5.0;
    if (is_move2(c)) {
        int mid = p + DIR_DELTA[(c - 9) >> 2];
        if (s.grid[mid] != EMPTY) v -= 1.0;
        else v -= bulletDanger(s, mid) * 1.5;
    }
    if (is_fire(c)) v += fireValue(s, i, c - 5);
    if (c == STAY) v -= 0.2;
    if (t.level < 2 && star_at(s, np)) v += 8;
    // avoid enemy spawn
    for (int e = 0; e < 3; ++e) {
        int j = tank_id(1 - seat_of(i), e);
        if (!s.tank[j].alive && s.spawn[j] == np && respawn_in(s, j) <= 1) v -= 30;
        int o = tank_id(seat_of(i), e);
        if (o != i && !s.tank[o].alive && s.spawn[o] == np && respawn_in(s, o) <= 1) v -= 4;
    }
    return v;
}

int candidates(const State& s, int i, Cmd* out, double* sc) {
    Cmd list[N_CMDS];
    int n = legal_commands(s, i, list);
    int m = 0;
    for (int q = 0; q < n; ++q) {
        Cmd c = list[q];
        if (is_move2(c)) {
            int d1 = (c - 9) >> 2, d2 = (c - 9) & 3;
            int p = s.tank[i].pos;
            int a = p + DIR_DELTA[d1];
            if (s.grid[a] != EMPTY) {
                if (s.grid[p + DIR_DELTA[d2]] != EMPTY) continue;
            } else if (s.grid[a + DIR_DELTA[d2]] != EMPTY) continue;
            if (d2 == (d1 ^ 1)) continue;
        }
        if (is_fire(c)) {
            double fv = fireValue(s, i, c - 5);
            if (fv < 0) continue;
        }
        out[m] = c; sc[m] = cmdScore(s, i, c); ++m;
    }
    // sort desc
    for (int a = 1; a < m; ++a) {
        Cmd c = out[a]; double v = sc[a]; int b = a - 1;
        while (b >= 0 && sc[b] < v) { out[b + 1] = out[b]; sc[b + 1] = sc[b]; --b; }
        out[b + 1] = c; sc[b + 1] = v;
    }
    return m;
}

Cmd greedyCmd(const State& s, int i) {
    const Tank& t = s.tank[i];
    if (!t.alive) return STAY;
    const Field& f = fieldOf(s, i);
    int p = t.pos;
    Cmd best = STAY;
    double bv = -bulletDanger(s, p) * 5.0;
    if (t.level < 2 && star_at(s, p)) bv += 8;
    if (can_fire(s, i)) {
        for (int d = 0; d < 4; ++d) {
            double fv = fireValue(s, i, d);
            if (fv > 2.5) {
                double v = fv - bulletDanger(s, p) * 5.0;
                if (v > bv) { bv = v; best = cmd_fire(d); }
            }
        }
    }
    for (int d = 0; d < 4; ++d) {
        int n = p + DIR_DELTA[d];
        if (s.grid[n] != EMPTY || tank_at(s, n) >= 0) continue;
        Cmd c = cmd_move(d);
        int e = n;
        if (type_of(i) == FAST) {
            int bd = -1, bvv = f.d[n];
            for (int d2 = 0; d2 < 4; ++d2) {
                int m = n + DIR_DELTA[d2];
                if (s.grid[m] == EMPTY && f.d[m] < bvv && tank_at(s, m) < 0) { bvv = f.d[m]; bd = d2; }
            }
            if (bd >= 0) { c = cmd_move2(d, bd); e = n + DIR_DELTA[bd]; }
        }
        double v = (f.d[p] - f.d[e]) * 1.5 - bulletDanger(s, e) * 5.0;
        if (t.level < 2 && star_at(s, e)) v += 8;
        if (v > bv) { bv = v; best = c; }
    }
    return best;
}

Orders greedy(const State& s, int seat) {
    Orders o;
    for (int k = 0; k < 3; ++k) o.cmd[k] = greedyCmd(s, tank_id(seat, k));
    return o;
}

inline void sim(State& s, const Orders& a, const Orders& b) { step_as(s, ME, a, b); ++nodes; }

double rollout(State s, int depth) {
    for (int d = 0; d < depth && !s.done; ++d) {
        Orders a = greedy(s, ME), b = greedy(s, 1 - ME);
        sim(s, a, b);
    }
    return evalState(s);
}

bool timeUp() {
    if (FIXED_NODES) return nodes >= FIXED_NODES;
    return budget_left() < stopAt;
}

struct Cand {
    Cmd c[3][N_CMDS];
    double v[3][N_CMDS];
    int n[3];
};

void genCand(const State& s, int seat, Cand& cd) {
    for (int k = 0; k < 3; ++k) cd.n[k] = candidates(s, tank_id(seat, k), cd.c[k], cd.v[k]);
}

// Coordinate descent for one side given the other side's fixed order.
Orders improve(const State& s, int seat, Orders mine, const Orders& theirs, const Cand& cd, int depth, int passes, int width) {
    auto ev = [&](const Orders& o) {
        State t = s;
        if (seat == ME) sim(t, o, theirs); else sim(t, theirs, o);
        double v = rollout(t, depth);
        return seat == ME ? v : -v;
    };
    double best = ev(mine);
    for (int p = 0; p < passes; ++p) {
        bool ch = false;
        for (int k = 0; k < 3; ++k) {
            int lim = std::min(cd.n[k], k == FAST ? width + 6 : width);
            for (int q = 0; q < lim; ++q) {
                Cmd c = cd.c[k][q];
                if (c == mine.cmd[k]) continue;
                Orders o = mine; o.cmd[k] = c;
                double v = ev(o);
                if (v > best + 1e-6) { best = v; mine = o; ch = true; }
            }
            if (timeUp()) return mine;
        }
        if (!ch) break;
    }
    return mine;
}

} // namespace

void init(const State& s, int me) {
    ME = me;
    cachedHash = ~0ULL;
    rs ^= s.wall_hash + me * 7919;
    if (!rs) rs = 1;
    for (int i = 0; i < 6; ++i) goal[i] = G_ATK;
}

Orders decide(const State& s, int me) {
    ME = me;
    nodes = 0;
    stopAt = s.turn == 0 ? std::max(4.0, budget_left() - 150) : 4.0;
    buildMaps(s);
    for (int i = 0; i < 6; ++i) rootPos[i] = s.tank[i].alive ? s.tank[i].pos : NO_CELL;
    assignGoals(s, 0);
    assignGoals(s, 1);
    int op = 1 - me;

    Cand cm, co;
    genCand(s, me, cm);
    genCand(s, op, co);

    Orders m0, o0;
    for (int k = 0; k < 3; ++k) { m0.cmd[k] = cm.c[k][0]; o0.cmd[k] = co.c[k][0]; }

    // iterative best responses
    std::vector<Orders> A, B;
    auto add = [](std::vector<Orders>& v, const Orders& o) {
        for (auto& x : v) if (x == o) return;
        v.push_back(o);
    };
    Orders o = improve(s, op, o0, m0, co, 1, 1, 8);
    Orders m = improve(s, me, m0, o, cm, 1, 2, 9);
    add(A, m); add(B, o);
    add(B, o0);
    for (int it = 0; it < 3 && !timeUp(); ++it) {
        o = improve(s, op, o, m, co, 1, 1, 8);
        add(B, o);
        m = improve(s, me, m, o, cm, 1, 1, 9);
        add(A, m);
    }

    // expand sets with single-tank deviations
    auto expand = [&](std::vector<Orders>& V, const Cand& cd, int per) {
        Orders base = V.back();
        for (int k = 0; k < 3; ++k) {
            int lim = std::min(cd.n[k], k == FAST ? per + 4 : per);
            for (int q = 0; q < lim; ++q) {
                Orders x = base; x.cmd[k] = cd.c[k][q];
                add(V, x);
            }
        }
    };
    expand(A, cm, 6);
    expand(B, co, 5);

    // Prune with a cheap evaluation against the main responses
    auto prune = [&](std::vector<Orders>& V, const std::vector<Orders>& W, bool mineSide, int keep) {
        std::vector<std::pair<double, int>> sc;
        int nw = std::min<int>(3, W.size());
        for (int a = 0; a < (int)V.size(); ++a) {
            double tot = 0, worst = 1e18;
            for (int b = 0; b < nw; ++b) {
                State t = s;
                if (mineSide) sim(t, V[a], W[b]); else sim(t, W[b], V[a]);
                double v = rollout(t, 1);
                if (!mineSide) v = -v;
                tot += v; worst = std::min(worst, v);
            }
            sc.push_back({tot / nw * 0.6 + worst * 0.4, a});
        }
        std::sort(sc.begin(), sc.end(), [](auto& x, auto& y) { return x.first > y.first; });
        std::vector<Orders> R;
        for (int q = 0; q < (int)sc.size() && q < keep; ++q) R.push_back(V[sc[q].second]);
        V.swap(R);
    };
    prune(B, A, false, P_NB);
    if (P_AGG) {
        Orders ag = B[0];
        for (int k = 0; k < 3; ++k) {
            int e = tank_id(op, k);
            if (!can_fire(s, e)) continue;
            for (int d = 0; d < 4; ++d) {
                int c = s.tank[e].pos;
                for (int q = 1; q <= P_AR; ++q) {
                    c += DIR_DELTA[d];
                    if (s.grid[c] != EMPTY && s.grid[c] != WATER) break;
                    int j = tank_at(s, c);
                    if (j >= 0) { if (seat_of(j) == me) ag.cmd[k] = cmd_fire(d); break; }
                }
            }
        }
        add(B, ag);
        if (P_AGG2) {
            for (int k = 0; k < 3; ++k) {
                if (ag.cmd[k] != B[0].cmd[k]) { Orders x = B[0]; x.cmd[k] = ag.cmd[k]; add(B, x); }
                int e = tank_id(op, k);
                if (!can_fire(s, e)) continue;
                // anticipate my tanks stepping into line
                for (int d = 0; d < 4; ++d) {
                    int c = s.tank[e].pos;
                    for (int q = 1; q <= 2; ++q) {
                        c += DIR_DELTA[d];
                        if (s.grid[c] != EMPTY && s.grid[c] != WATER) break;
                        bool hit = false;
                        for (int m = 0; m < 3; ++m) {
                            int j = tank_id(me, m);
                            if (s.tank[j].alive && manh(s.tank[j].pos, c) == 1) hit = true;
                        }
                        if (hit) { Orders x = ag; x.cmd[k] = cmd_fire(d); add(B, x); break; }
                    }
                }
            }
        }
    }
    prune(A, B, true, P_NA);

    // matrix
    int na = A.size(), nb = B.size();
    std::vector<double> M(na * nb, 0.0);
    int depth = P_DEPTH;
    for (int a = 0; a < na; ++a) for (int b = 0; b < nb; ++b) {
        State t = s;
        sim(t, A[a], B[b]);
        M[a * nb + b] = rollout(t, timeUp() ? 0 : depth);
    }

    // regret matching+
    std::vector<double> ra(na, 0), rb(nb, 0), sa(na, 0), sb(nb, 0), pa(na), pb(nb);
    for (int it = 0; it < 600; ++it) {
        double za = 0, zb = 0;
        for (int a = 0; a < na; ++a) za += ra[a];
        for (int b = 0; b < nb; ++b) zb += rb[b];
        for (int a = 0; a < na; ++a) pa[a] = za > 0 ? ra[a] / za : 1.0 / na;
        for (int b = 0; b < nb; ++b) pb[b] = zb > 0 ? rb[b] / zb : 1.0 / nb;
        double val = 0;
        std::vector<double> ua(na, 0), ub(nb, 0);
        for (int a = 0; a < na; ++a) for (int b = 0; b < nb; ++b) {
            double x = M[a * nb + b];
            ua[a] += pb[b] * x; ub[b] -= pa[a] * x;
        }
        for (int a = 0; a < na; ++a) val += pa[a] * ua[a];
        for (int a = 0; a < na; ++a) { ra[a] = std::max(0.0, ra[a] + ua[a] - val); sa[a] += pa[a] * (it + 1); }
        for (int b = 0; b < nb; ++b) { rb[b] = std::max(0.0, rb[b] + ub[b] + val); sb[b] += pb[b] * (it + 1); }
    }
    double za = 0, zb = 0;
    for (double x : sa) za += x;
    for (double x : sb) zb += x;
    // Opponent model: blend equilibrium with uniform over plausible responses
    std::vector<double> q(nb);
    for (int b = 0; b < nb; ++b) q[b] = P_EQ * sb[b] / zb + (1-P_EQ) / nb;
    if (P_AW > 0) {
        double z = 0;
        for (int b = 0; b < nb; ++b) {
            for (int k = 0; k < 3; ++k) if (is_fire(B[b].cmd[k])) q[b] += P_AW / nb;
            z += q[b];
        }
        for (int b = 0; b < nb; ++b) q[b] /= z;
    }
    int bi = 0; double bv = -1e18;
    for (int a = 0; a < na; ++a) {
        double e = 0, w = 1e18;
        for (int b = 0; b < nb; ++b) { e += q[b] * M[a * nb + b]; w = std::min(w, M[a * nb + b]); }
        double v = e * (1-P_RISK) + w * P_RISK + 2.0 * sa[a] / za;
        if (v > bv) { bv = v; bi = a; }
    }
    if (P_MIX > 0) {
        double r = frand() * za;
        for (int a = 0; a < na; ++a) { r -= sa[a]; if (r <= 0) { bi = a; break; } }
    }
    if (P_PLY2) {
        // rank top actions
        std::vector<std::pair<double,int>> rk;
        for (int a = 0; a < na; ++a) {
            double e = 0, w = 1e18;
            for (int b = 0; b < nb; ++b) { e += q[b] * M[a * nb + b]; w = std::min(w, M[a * nb + b]); }
            rk.push_back({e * (1-P_RISK) + w * P_RISK + 2.0 * sa[a] / za, a});
        }
        std::sort(rk.begin(), rk.end(), [](auto& x, auto& y){ return x.first > y.first; });
        std::vector<std::pair<double,int>> ob;
        for (int b = 0; b < nb; ++b) ob.push_back({q[b], b});
        std::sort(ob.begin(), ob.end(), [](auto& x, auto& y){ return x.first > y.first; });
        int topA = std::min<int>(P_PLY2, na), topB = std::min<int>(P_TB, nb);
        double best2 = -1e18; int bi2 = bi;
        for (int ia = 0; ia < topA && !timeUp(); ++ia) {
            int a = rk[ia].second;
            double tot = 0, z = 0;
            for (int ib = 0; ib < topB; ++ib) {
                int b = ob[ib].second;
                State t = s; sim(t, A[a], B[b]);
                double v;
                if (t.done) v = evalState(t);
                else {
                    Orders g1 = greedy(t, me), g2 = greedy(t, op);
                    Cand c2; genCand(t, me, c2);
                    Cand d2; genCand(t, op, d2);
                    Orders o2 = improve(t, op, g2, g1, d2, P_ID, 1, P_IW);
                    Orders m2 = improve(t, me, g1, o2, c2, P_ID, 1, P_IW);
                    if (P_IT) { o2 = improve(t, op, o2, m2, d2, P_ID, 1, P_IW); m2 = improve(t, me, m2, o2, c2, P_ID, 1, P_IW); }
                    State u = t; sim(u, m2, o2);
                    if (P_PLY3 && !u.done) {
                        Orders h1 = greedy(u, me), h2 = greedy(u, op);
                        Cand c3; genCand(u, me, c3);
                        Cand d3; genCand(u, op, d3);
                        Orders o3 = improve(u, op, h2, h1, d3, 0, 1, 4);
                        Orders m3 = improve(u, me, h1, o3, c3, 0, 1, 4);
                        sim(u, m3, o3);
                    }
                    v = rollout(u, 1);
                }
                tot += ob[ib].first * v; z += ob[ib].first;
            }
            double v2 = 0.5 * rk[ia].first + 0.5 * tot / z;
            if (v2 > best2) { best2 = v2; bi2 = a; }
        }
        bi = bi2;
    }
    Orders res = A[bi];
    for (int k = 1; k < 3; ++k) if (is_move2(res.cmd[k])) res.cmd[k] = STAY;
    return res;
}
