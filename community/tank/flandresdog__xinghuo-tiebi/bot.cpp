// DeepSeek Flash — meow-ai-arena tank entry.
// Heuristic multi-goal planner with a one-turn adversarial search.
#include "tank.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <queue>
#include <utility>
#include <vector>

using namespace tank;

namespace {

constexpr int INF = 100000000;
constexpr int MAXC = 25;          // candidates kept per tank (all legal commands)
constexpr int OWN_KEEP = 160;     // our joint actions kept after prefilter

struct RootInfo {
    int atk_cell[2][3];
    int atk_field[2][3][CELLS];
    int sup_cell[3];
    int sup_field[3][CELLS];
    int slot[2][3];
    int role[2][3];               // 0 = attack, 1 = collect stars, 2 = defend
    int role_supply[2];
    int collector[2];
    int def_cell[2];
    int def_field[2][CELLS];
    uint64_t wall_hash;
};

struct CmdList {
    Cmd c[MAXC];
    int n = 0;
};

struct Combo {
    Orders o;
    int score = 0;
};

RootInfo R;

inline int role_target_cell(const RootInfo& r, int seat, int type) {
    if (r.role[seat][type] == 2) return r.def_cell[seat];
    if (r.role[seat][type] == 1) {
        int k = r.role_supply[seat];
        return k >= 0 ? r.sup_cell[k] : -1;
    }
    return r.atk_cell[seat][r.slot[seat][type]];
}

inline int role_field_dist(const RootInfo& r, int seat, int type, int cell) {
    if (cell < 0) return 30;
    if (r.role[seat][type] == 2) return r.def_field[seat][cell];
    if (r.role[seat][type] == 1) {
        int k = r.role_supply[seat];
        return k >= 0 ? r.sup_field[k][cell] : 30;
    }
    return r.atk_field[seat][r.slot[seat][type]][cell];
}

// A rough movement cost: walking through a brick means shooting it first.
inline int cell_cost(uint8_t g) {
    if (g == EMPTY) return 1;
    if (g == BRICK) return 2;
    return INF;
}

void make_field(const State& s, int target, int* dist) {
    for (int i = 0; i < CELLS; ++i) dist[i] = INF;
    if (target < 0) return;
    using P = std::pair<int, int>;
    std::priority_queue<P, std::vector<P>, std::greater<P>> pq;
    dist[target] = 0;
    pq.push({0, target});
    while (!pq.empty()) {
        auto [du, c] = pq.top();
        pq.pop();
        if (du != dist[c]) continue;
        for (int d = 0; d < 4; ++d) {
            int nc = c + DIR_DELTA[d];
            int w = cell_cost(s.grid[nc]);
            if (w >= INF) continue;
            int nd = du + w;
            if (nd < dist[nc]) {
                dist[nc] = nd;
                pq.push({nd, nc});
            }
        }
    }
}

int dynamic_distance(const State& s, int target, int pos) {
    if (target < 0 || pos < 0) return 30;
    static int dist[CELLS];
    make_field(s, target, dist);
    return std::min(dist[pos], 30);
}

int next_supply_turn(const State& s) {
    if (s.turn < s.P.supply_first) return s.P.supply_first;
    int last = s.P.supply_first + ((s.turn - s.P.supply_first) / s.P.supply_period) * s.P.supply_period;
    return last + s.P.supply_period;
}

void assign_slots(const State& s, RootInfo& r, int seat) {
    bool reachable[3] = {};
    for (int k = 0; k < 3; ++k) {
        for (int t = 0; t < 3; ++t) {
            if (r.atk_field[seat][k][s.spawn[tank_id(seat, t)]] < INF) {
                reachable[k] = true;
                break;
            }
        }
    }
    int best_cost = INF;
    int best_perm[3] = {0, 1, 2};
    for (int a = 0; a < 3; ++a) {
        if (!reachable[a]) continue;
        for (int b = 0; b < 3; ++b) {
            if (!reachable[b]) continue;
            for (int c = 0; c < 3; ++c) {
                if (!reachable[c]) continue;
                int perm[3] = {a, b, c};
                int cost = 0;
                bool ok = true;
                for (int type = 0; type < 3; ++type) {
                    int i = tank_id(seat, type);
                    int cell = s.tank[i].alive ? s.tank[i].pos : s.spawn[i];
                    int d = r.atk_field[seat][perm[type]][cell];
                    if (d >= INF) { ok = false; break; }
                    cost += std::min(d, 30);
                }
                if (!ok) continue;
                // 尽量分到不同侧翼；只有两个方向可达时，第三辆作为同一侧的后备。
                if (a == b || a == c || b == c) cost += 8;
                if (cost < best_cost) {
                    best_cost = cost;
                    for (int t = 0; t < 3; ++t) best_perm[t] = perm[t];
                }
            }
        }
    }
    for (int t = 0; t < 3; ++t) r.slot[seat][t] = best_perm[t];
}

void compute_root_info(const State& s, RootInfo& r) {
    r.wall_hash = s.wall_hash;
    // 0 号方基地在下方，进攻上方基地；1 号方反之。
    r.atk_cell[0][0] = cell_of(5, 0);
    r.atk_cell[0][1] = cell_of(9, 0);
    r.atk_cell[0][2] = cell_of(7, 2);
    r.atk_cell[1][0] = cell_of(5, 14);
    r.atk_cell[1][1] = cell_of(9, 14);
    r.atk_cell[1][2] = cell_of(7, 12);

    for (int seat = 0; seat < 2; ++seat)
        for (int k = 0; k < 3; ++k)
            make_field(s, r.atk_cell[seat][k], r.atk_field[seat][k]);

    for (int k = 0; k < 3; ++k) {
        r.sup_cell[k] = s.supply[k];
        make_field(s, r.sup_cell[k], r.sup_field[k]);
    }

    for (int seat = 0; seat < 2; ++seat) {
        assign_slots(s, r, seat);
        for (int t = 0; t < 3; ++t) r.role[seat][t] = 0;
        r.role_supply[seat] = -1;
        r.collector[seat] = -1;

        int nsu = static_cast<int>(s.star_mask);
        int nx = next_supply_turn(s);
        bool has_star = false;
        for (int k = 0; k < s.n_supply; ++k)
            has_star |= ((s.star_mask >> k) & 1) != 0;
        bool upcoming = (nx - s.turn) <= 10;

        int pick = -1;
        if (false && (has_star || upcoming)) {
            // 快速型只拿第一颗星（升到 1 级），随后立刻参与进攻。
            int i = tank_id(seat, 0);
            if (s.tank[i].alive && s.tank[i].level < 1) pick = 0;
        }
        if (pick >= 0) {
            int supply_idx = -1;
            int best = INF;
            if (has_star) {
                for (int k = 0; k < s.n_supply; ++k) {
                    if (!((s.star_mask >> k) & 1)) continue;
                    int i = tank_id(seat, pick);
                    int d = r.sup_field[k][s.tank[i].alive ? s.tank[i].pos : s.spawn[i]];
                    if (d < best) { best = d; supply_idx = k; }
                }
            } else {
                for (int k = 0; k < s.n_supply; ++k) {
                    int i = tank_id(seat, pick);
                    int d = r.sup_field[k][s.tank[i].alive ? s.tank[i].pos : s.spawn[i]];
                    if (d < best) { best = d; supply_idx = k; }
                }
            }
            if (supply_idx >= 0) {
                r.role[seat][pick] = 1;
                r.role_supply[seat] = supply_idx;
                r.collector[seat] = pick;
            }
        }
        (void)nsu;
    }

    // 防守：当敌方接近我方基地时，让快速型回防追击最有威胁的敌车。
    for (int seat = 0; seat < 2; ++seat) {
        r.def_cell[seat] = -1;
        for (int c = 0; c < CELLS; ++c) r.def_field[seat][c] = INF;
        int opp = 1 - seat;
        int best_threat = 100;
        int victim = -1;
        for (int i = 0; i < 3; ++i) {
            int ei = tank_id(opp, i);
            if (!s.tank[ei].alive) continue;
            int d = 100;
            for (int k = 0; k < 3; ++k)
                d = std::min(d, r.atk_field[opp][k][s.tank[ei].pos]);
            if (d < best_threat) {
                best_threat = d;
                victim = i;
            }
        }
        bool need_defend = victim >= 0 && (best_threat <= 6 ||
                                           (s.base_hp[seat] < s.P.base_hp && best_threat <= 10));
        if (!need_defend) continue;
        int def_type = -1;
        const int pref[3] = {2, 0, 1};
        for (int k = 0; k < 3; ++k) {
            int t = pref[k];
            int i = tank_id(seat, t);
            if (s.tank[i].alive && r.collector[seat] != t) {
                def_type = t;
                break;
            }
        }
        if (def_type >= 0) {
            r.role[seat][def_type] = 2;
            r.def_cell[seat] = s.tank[tank_id(opp, victim)].pos;
            make_field(s, r.def_cell[seat], r.def_field[seat]);
        }
    }
}

inline int bullet_line_to_base(const State& s, const Bullet& b, int target_seat) {
    int c = b.pos + DIR_DELTA[b.dir];
    for (int n = 1; n <= 15; ++n, c += DIR_DELTA[b.dir]) {
        if (c == s.base_pos[target_seat]) return n;
        uint8_t g = s.grid[c];
        if (g == OUTSIDE) return -1;
        if (g == BRICK || g == STEEL || g == BASE0 || g == BASE1) return -1;
        // EMPTY and WATER let the bullet through.
    }
    return -1;
}

int ring_cells[2][5];

void init_rings() {
    ring_cells[0][0] = cell_of(6, 14);
    ring_cells[0][1] = cell_of(8, 14);
    ring_cells[0][2] = cell_of(6, 13);
    ring_cells[0][3] = cell_of(7, 13);
    ring_cells[0][4] = cell_of(8, 13);
    ring_cells[1][0] = cell_of(6, 0);
    ring_cells[1][1] = cell_of(8, 0);
    ring_cells[1][2] = cell_of(6, 1);
    ring_cells[1][3] = cell_of(7, 1);
    ring_cells[1][4] = cell_of(8, 1);
}

// Static evaluation from `seat`'s point of view.
int evaluate(const State& s, int seat, const RootInfo& r) {
    if (s.done) {
        if (s.winner == seat) return 100000000;
        if (s.winner < 0) return 0;
        return -100000000;
    }
    const int opp = 1 - seat;
    long long v = 0;
    v += 1200LL * (s.base_hp[seat] - s.base_hp[opp]);
    v += 80LL * (s.kills[seat] - s.kills[opp]);
    v += 250LL * (s.stars_eaten[seat] - s.stars_eaten[opp]);

    int lv[2] = {0, 0};
    int hp[2] = {0, 0};
    for (int i = 0; i < 6; ++i) {
        int st = seat_of(i);
        if (s.tank[i].alive) {
            lv[st] += s.tank[i].level;
            hp[st] += std::max(0, static_cast<int>(s.tank[i].hp));
        } else {
            int w = respawn_in(s, i);
            v += (st == seat ? -50LL : 50LL) * w;
        }
    }
    v += 1500LL * (lv[seat] - lv[opp]);
    v += 25LL * (hp[seat] - hp[opp]);

    // Progress of each living tank towards its role target.
    for (int i = 0; i < 6; ++i) {
        if (!s.tank[i].alive) continue;
        int st = seat_of(i);
        int c = s.tank[i].pos;
        int d = role_field_dist(r, st, type_of(i), c);
        d = std::min(d, 30);
        int p = 6 * (30 - d);
        v += (st == seat) ? p : -p;
    }

    // Proximity to the currently available stars.
    for (int k = 0; k < s.n_supply; ++k) {
        if (!((s.star_mask >> k) & 1)) continue;
        for (int i = 0; i < 6; ++i) {
            if (!s.tank[i].alive || s.tank[i].level >= s.P.max_level) continue;
            int d = std::min(r.sup_field[k][s.tank[i].pos], 6);
            int p = 9 * (6 - d);
            v += (seat_of(i) == seat) ? p : -p;
        }
    }

    // Destroyed wall cells in the base ring.
    int removed[2] = {0, 0};
    for (int st = 0; st < 2; ++st)
        for (int k = 0; k < 5; ++k)
            if (s.grid[ring_cells[st][k]] != BRICK) ++removed[st];
    v += 60LL * (removed[opp] - removed[seat]);

    // Bullets that already have a clear line to a base are worth a lot.
    for (int k = 0; k < s.n_bullets; ++k) {
        const Bullet& b = s.bullet[k];
        int owner_seat = seat_of(b.owner);
        if (owner_seat == seat) {
            int steps = bullet_line_to_base(s, b, opp);
            if (steps > 0) v += std::max(40, 260 - 35 * ((steps + 1) / 2));
        } else {
            int steps = bullet_line_to_base(s, b, seat);
            if (steps > 0) v -= std::max(40, 260 - 35 * ((steps + 1) / 2));
        }
    }
    return static_cast<int>(v);
}

// Ranking score for a single-tank candidate: dynamic path cost for that tank.
int quick_score(const State& s, int seat, const RootInfo& r, int i) {
    int v = evaluate(s, seat, r);
    if (s.tank[i].alive) {
        int type = type_of(i);
        int target = role_target_cell(r, seat, type);
        int dyn = dynamic_distance(s, target, s.tank[i].pos);
        int old = role_field_dist(r, seat, type, s.tank[i].pos);
        old = std::min(old, 30);
        dyn = std::min(dyn, 30);
        v -= 6 * (30 - old);
        v += 6 * (30 - dyn);
    }
    return v;
}

void build_cmd_lists(const State& s, int seat, const RootInfo& r, CmdList out[3]) {
    for (int type = 0; type < 3; ++type) {
        int i = tank_id(seat, type);
        Cmd legal[N_CMDS];
        int n = legal_commands(s, i, legal);
        std::vector<std::pair<int, Cmd>> scored;
        scored.reserve(n);
        for (int k = 0; k < n; ++k) {
            Cmd c = legal[k];
            Orders mine, theirs;
            if (seat == 0) mine.cmd[type] = c;
            else theirs.cmd[type] = c;
            State t = s;
            step(t, mine, theirs);
            int sc = quick_score(t, seat, r, i);
            scored.push_back({sc, c});
        }
        std::sort(scored.begin(), scored.end(), [](const auto& a, const auto& b) {
            if (a.first != b.first) return a.first > b.first;
            return a.second < b.second;
        });
        int keep = std::min<int>(MAXC, static_cast<int>(scored.size()));
        out[type].n = keep;
        bool has_stay = false;
        for (int k = 0; k < keep; ++k) {
            out[type].c[k] = scored[k].second;
            if (out[type].c[k] == STAY) has_stay = true;
        }
        if (!has_stay && keep > 0) out[type].c[keep - 1] = STAY;
    }
}

std::vector<Combo> make_combos(const CmdList lists[3], int limit_per_tank = 25) {
    std::vector<Combo> res;
    int na = std::min(lists[0].n, limit_per_tank);
    int nb = std::min(lists[1].n, limit_per_tank);
    int nc = std::min(lists[2].n, limit_per_tank);
    res.reserve(na * nb * nc);
    for (int a = 0; a < na; ++a)
        for (int b = 0; b < nb; ++b)
            for (int c = 0; c < nc; ++c) {
                Combo x;
                x.o.cmd[0] = lists[0].c[a];
                x.o.cmd[1] = lists[1].c[b];
                x.o.cmd[2] = lists[2].c[c];
                res.push_back(x);
            }
    return res;
}

void step_with(const State& s, int seat, const Orders& o, State& out) {
    out = s;
    if (seat == 0) step(out, o, Orders{});
    else step(out, Orders{}, o);
}

void step_both(const State& s, int seat, const Orders& mine, const Orders& theirs, State& out) {
    out = s;
    if (seat == 0) step(out, mine, theirs);
    else step(out, theirs, mine);
}

Orders build_default(const CmdList lists[3]) {
    Orders o;
    for (int t = 0; t < 3; ++t) o.cmd[t] = lists[t].c[0];
    return o;
}

}  // namespace

void init(const State& s, int me) {
    (void)s;
    (void)me;
    init_rings();
}

Orders decide(const State& s, int me) {
    init_rings();
    if (s.done) return Orders{};

    compute_root_info(s, R);

    CmdList mine_l[3], opp_l[3];
    build_cmd_lists(s, me, R, mine_l);
    build_cmd_lists(s, 1 - me, R, opp_l);

    std::vector<Combo> my = make_combos(mine_l);
    std::vector<Combo> op = make_combos(opp_l, 4);
    Orders my_default = build_default(mine_l);
    Orders op_default = build_default(opp_l);

    // Prefilter our actions against the opponent's default move.
    State tmp;
    for (auto& c : my) {
        step_both(s, me, c.o, op_default, tmp);
        c.score = evaluate(tmp, me, R);
    }
    std::sort(my.begin(), my.end(), [](const Combo& a, const Combo& b) {
        if (a.score != b.score) return a.score > b.score;
        if (a.o.cmd[0] != b.o.cmd[0]) return a.o.cmd[0] < b.o.cmd[0];
        if (a.o.cmd[1] != b.o.cmd[1]) return a.o.cmd[1] < b.o.cmd[1];
        return a.o.cmd[2] < b.o.cmd[2];
    });
    if (my.empty()) return Orders{};
    Orders my_best_default = my[0].o;
    return my_best_default;

    // Order opponent replies by how badly they hurt us against our default.
    for (auto& c : op) {
        step_both(s, me, my_best_default, c.o, tmp);
        c.score = evaluate(tmp, me, R);
    }
    std::sort(op.begin(), op.end(), [](const Combo& a, const Combo& b) {
        if (a.score != b.score) return a.score < b.score;
        if (a.o.cmd[0] != b.o.cmd[0]) return a.o.cmd[0] < b.o.cmd[0];
        if (a.o.cmd[1] != b.o.cmd[1]) return a.o.cmd[1] < b.o.cmd[1];
        return a.o.cmd[2] < b.o.cmd[2];
    });

    int keep = std::min<int>(OWN_KEEP, static_cast<int>(my.size()));
    int best_val = std::numeric_limits<int>::min();
    Orders best = my[0].o;

    for (int a = 0; a < keep; ++a) {
        int worst = std::numeric_limits<int>::max();
        for (const auto& c : op) {
            State t;
            step_both(s, me, my[a].o, c.o, t);
            int v = evaluate(t, me, R);
            if (v < worst) worst = v;
            if (worst <= best_val) break;
        }
        if (worst > best_val) {
            best_val = worst;
            best = my[a].o;
        }
        // Safety valve for unexpected load. Fixed work counts normally decide first.
        if ((a & 31) == 31 && tank::budget_left() < 2.0) break;
    }
    return best;
}
