#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <queue>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using namespace std;

// Directions: 0=U, 1=D, 2=L, 3=R, 4=S
static constexpr int DX[5] = {0, 0, -1, 1, 0};
static constexpr int DY[5] = {-1, 1, 0, 0, 0};
static constexpr char MOVE_CH[5] = {'U', 'D', 'L', 'R', 'S'};
static constexpr uint8_t INF_DIST = 250;

struct Unit {
    int id = 0, team = 0, x = -1, y = -1, hp = 0, flag = -1, respawn_at = -1;
};

struct Flag {
    int id = 0;
    string status;
    int x = -1, y = -1, holder = -1, return_at = -1;
};

struct Event {
    string type;
    vector<int> args;
};

struct Game {
    int teams = 0, me = 0, size = 0, turns = 400;
    int max_hp = 100, damage = 34, respawn = 10, flag_return = 15, flag_cooldown = 8;
    vector<string> map;
    vector<pair<int, int>> bases;
    vector<pair<int, int>> spots;

    int turn = 0;
    vector<int> score;
    vector<Unit> units;
    vector<Flag> flags;
    vector<Event> events;
};

static bool read_turn(Game& g) {
    string w;
    while (cin >> w) {
        if (w == "INIT") {
            cin >> g.teams >> g.me >> g.size >> g.turns >> g.max_hp >> g.damage
                >> g.respawn >> g.flag_return >> g.flag_cooldown;
        } else if (w == "MAP") {
            g.map.assign(g.size, "");
            for (auto& row : g.map) cin >> row;
        } else if (w == "BASES") {
            int k; cin >> k; g.bases.resize(k);
            for (auto& b : g.bases) cin >> b.first >> b.second;
        } else if (w == "SPOTS") {
            int k; cin >> k; g.spots.resize(k);
            for (auto& s : g.spots) cin >> s.first >> s.second;
        } else if (w == "TURN") {
            cin >> g.turn;
        } else if (w == "SCORE") {
            g.score.resize(g.teams);
            for (auto& s : g.score) cin >> s;
        } else if (w == "UNITS") {
            int k; cin >> k; g.units.resize(k);
            for (auto& u : g.units) {
                string tag;
                cin >> tag >> u.id >> u.team >> u.x >> u.y >> u.hp >> u.flag >> u.respawn_at;
            }
        } else if (w == "FLAGS") {
            int k; cin >> k; g.flags.resize(k);
            for (auto& f : g.flags) {
                string tag;
                cin >> tag >> f.id >> f.status >> f.x >> f.y >> f.holder >> f.return_at;
            }
        } else if (w == "EVENTS") {
            int k; cin >> k; g.events.assign(k, {});
            string line;
            getline(cin, line);
            for (auto& e : g.events) {
                getline(cin, line);
                istringstream in(line);
                string tag;
                in >> tag >> e.type;
                for (int v; in >> v;) e.args.push_back(v);
            }
        } else if (w == "END") {
            return true;
        }
    }
    return false;
}

struct BotEngine {
    bool initialized = false;
    int S = 0, N = 0, T = 0, me = 0;
    int cx = 0, cy = 0;
    vector<uint8_t> wall;                // N
    vector<uint8_t> all_dist;            // N * N exact BFS distance
    vector<vector<uint8_t>> dist_base;   // T x N distance to nearest cell of team's 3x3 base
    vector<vector<uint8_t>> in_base;     // T x N
    vector<array<int, 9>> spawn_order;   // T x 9 exact spawn order
    vector<int> spot_cell;               // num_spots
    vector<int> base_center_cell;        // T
    vector<int> is_spot_idx;             // N -> spot index or -1
    vector<int> neighbor_teams;          // teams sorted by distance to my base
    int home_corridor_hub = -1;          // mid-corridor staging point for 10p-15p
    vector<double> static_base_halo;     // mild carrier hazard near enemy bases

    // Persistent across turns
    vector<int> prev_pos;                // 3*T
    vector<int> prev_dir;                // 3*T (0..4)
    array<array<int, 6>, 3> carrier_hist;
    array<int, 3> carrier_hist_flag = {-1, -1, -1};
    array<int, 3> carrier_hist_len = {0, 0, 0};

    inline bool in_carrier_hist(int k, int cell) const {
        int len = carrier_hist_len[k];
        for (int i = 0; i < len; ++i) {
            if (carrier_hist[k][i] == cell) return true;
        }
        return false;
    }

    inline int cell_of(int x, int y) const { return y * S + x; }
    inline int cx_of(int c) const { return c % S; }
    inline int cy_of(int c) const { return c / S; }
    inline int dist(int a, int b) const { return all_dist[a * N + b]; }

    inline int step_cell(int c, int dir) const {
        int nx = cx_of(c) + DX[dir];
        int ny = cy_of(c) + DY[dir];
        if (nx < 0 || nx >= S || ny < 0 || ny >= S) return c;
        int nc = ny * S + nx;
        return wall[nc] ? c : nc;
    }

    inline bool can_attack(int a, int b) const {
        int ax = cx_of(a), ay = cy_of(a);
        int bx = cx_of(b), by = cy_of(b);
        int dx = bx - ax, dy = by - ay;
        int d = abs(dx) + abs(dy);
        if (d > 2) return false;
        if (abs(dx) == 2 && dy == 0) return !wall[ay * S + (ax + dx / 2)];
        if (abs(dy) == 2 && dx == 0) return !wall[(ay + dy / 2) * S + ax];
        if (abs(dx) == 1 && abs(dy) == 1) {
            return !wall[ay * S + bx] || !wall[by * S + ax];
        }
        return true;
    }

    int nearest_open_cell(int tx, int ty) const {
        tx = max(1, min(S - 2, tx));
        ty = max(1, min(S - 2, ty));
        int best = -1, best_d = 999;
        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -2; dx <= 2; ++dx) {
                int x = tx + dx, y = ty + dy;
                if (x <= 0 || x >= S - 1 || y <= 0 || y >= S - 1) continue;
                int c = cell_of(x, y);
                if (!wall[c] && abs(dx) + abs(dy) < best_d) {
                    best_d = abs(dx) + abs(dy);
                    best = c;
                }
            }
        }
        return best >= 0 ? best : spot_cell[me];
    }

    void init(const Game& g) {
        initialized = true;
        S = g.size;
        N = S * S;
        T = g.teams;
        me = g.me;
        cx = S / 2;
        cy = S / 2;

        wall.assign(N, 0);
        for (int y = 0; y < S; ++y) {
            for (int x = 0; x < S; ++x) {
                wall[y * S + x] = (g.map[y][x] == '#') ? 1 : 0;
            }
        }

        // Precompute all-pairs exact BFS shortest path distances
        all_dist.assign(N * N, INF_DIST);
        vector<int> q(N);
        for (int src = 0; src < N; ++src) {
            if (wall[src]) continue;
            uint8_t* drow = &all_dist[src * N];
            int head = 0, tail = 0;
            drow[src] = 0;
            q[tail++] = src;
            while (head < tail) {
                int u = q[head++];
                uint8_t nd = drow[u] + 1;
                int ux = u % S, uy = u / S;
                if (uy > 0) {
                    int v = u - S;
                    if (!wall[v] && drow[v] == INF_DIST) { drow[v] = nd; q[tail++] = v; }
                }
                if (uy + 1 < S) {
                    int v = u + S;
                    if (!wall[v] && drow[v] == INF_DIST) { drow[v] = nd; q[tail++] = v; }
                }
                if (ux > 0) {
                    int v = u - 1;
                    if (!wall[v] && drow[v] == INF_DIST) { drow[v] = nd; q[tail++] = v; }
                }
                if (ux + 1 < S) {
                    int v = u + 1;
                    if (!wall[v] && drow[v] == INF_DIST) { drow[v] = nd; q[tail++] = v; }
                }
            }
        }

        // Bases, dist_base, exact spawn_order
        dist_base.assign(T, vector<uint8_t>(N, INF_DIST));
        in_base.assign(T, vector<uint8_t>(N, 0));
        spawn_order.resize(T);
        base_center_cell.resize(T);
        for (int t = 0; t < T; ++t) {
            int bx = g.bases[t].first, by = g.bases[t].second;
            base_center_cell[t] = cell_of(bx, by);
            vector<pair<int, int>> cells;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    int x = bx + dx, y = by + dy;
                    int c = cell_of(x, y);
                    in_base[t][c] = 1;
                    cells.push_back({x, y});
                }
            }
            stable_sort(cells.begin(), cells.end(), [&](const pair<int, int>& a, const pair<int, int>& b) {
                int da = abs(a.first - cx) + abs(a.second - cy);
                int db = abs(b.first - cx) + abs(b.second - cy);
                if (da != db) return da < db;
                int ka = abs(a.first - bx) + 2 * abs(a.second - by);
                int kb = abs(b.first - bx) + 2 * abs(b.second - by);
                return ka < kb;
            });
            for (int i = 0; i < 9; ++i) spawn_order[t][i] = cell_of(cells[i].first, cells[i].second);

            int head = 0, tail = 0;
            for (int i = 0; i < 9; ++i) {
                int c = spawn_order[t][i];
                dist_base[t][c] = 0;
                q[tail++] = c;
            }
            while (head < tail) {
                int u = q[head++];
                uint8_t nd = dist_base[t][u] + 1;
                int ux = u % S, uy = u / S;
                for (int dir = 0; dir < 4; ++dir) {
                    int nx = ux + DX[dir], ny = uy + DY[dir];
                    if (nx >= 0 && nx < S && ny >= 0 && ny < S) {
                        int v = ny * S + nx;
                        if (!wall[v] && dist_base[t][v] == INF_DIST) {
                            dist_base[t][v] = nd;
                            q[tail++] = v;
                        }
                    }
                }
            }
        }

        static_base_halo.assign(N, 0.0);
        for (int t = 0; t < T; ++t) {
            if (t == me) continue;
            for (int c = 0; c < N; ++c) {
                if (wall[c]) continue;
                int d = dist_base[t][c];
                if (d == 0) static_base_halo[c] += 0.65;
                else if (d == 1) static_base_halo[c] += 0.42;
                else if (d == 2) static_base_halo[c] += 0.18;
            }
        }

        is_spot_idx.assign(N, -1);
        spot_cell.resize(g.spots.size());
        for (int i = 0; i < (int)g.spots.size(); ++i) {
            spot_cell[i] = cell_of(g.spots[i].first, g.spots[i].second);
            is_spot_idx[spot_cell[i]] = i;
        }

        neighbor_teams.clear();
        for (int t = 0; t < T; ++t) {
            if (t != me) neighbor_teams.push_back(t);
        }
        sort(neighbor_teams.begin(), neighbor_teams.end(), [&](int a, int b) {
            return dist(base_center_cell[me], base_center_cell[a]) <
                   dist(base_center_cell[me], base_center_cell[b]);
        });

        int mbx = g.bases[me].first, mby = g.bases[me].second;
        int msx = g.spots[me].first, msy = g.spots[me].second;
        home_corridor_hub = nearest_open_cell((mbx + 2 * msx) / 3, (mby + 2 * msy) / 3);

        prev_pos.assign(3 * T, -1);
        prev_dir.assign(3 * T, 4);
        for (int k = 0; k < 3; ++k) {
            carrier_hist[k].fill(-1);
            carrier_hist_flag[k] = -1;
            carrier_hist_len[k] = 0;
        }
    }

    struct EffUnit {
        int id = 0, team = 0, pos = -1, hp = 0, flag = -1, respawn_at = -1;
        bool alive = false;
        bool immune = false;
        int hits_left = 0;
    };

    struct EffFlag {
        int id = 0;
        int pos = -1;
        int holder = -1;
        int return_at = -1;
        bool on_ground = false;
        bool carried = false;
        bool cooldown_or_returning = false;
    };

    enum TaskType {
        TASK_NONE = 0,
        TASK_CARRY_HOME,
        TASK_GRAB,
        TASK_INTERCEPT,
        TASK_ESCORT,
        TASK_CAMP,
        TASK_SKIRMISH
    };

    struct Task {
        TaskType type = TASK_NONE;
        int target_id = -1;
        int target_cell = -1;
        double base_val = 0.0;
        bool contested = false;
        int extra_info = 0;
    };

    struct TeamCmd {
        array<int, 3> mv = {4, 4, 4};
        array<int, 3> act = {-1, -1, -1};
        double prior_score = -1e18;
        bool operator==(const TeamCmd& o) const {
            return mv == o.mv && act == o.act;
        }
    };

    // Direction-Aware Risk-Aware Carrier Dijkstra from our 3x3 base:
    vector<double> build_carrier_field(int carrier_pos,
                                       int hits_left,
                                       const vector<EffUnit>& units,
                                       const vector<int>& live_enemies,
                                       const Game& g) const {
        vector<double> danger(N, 0.0);
        int c_dhome = dist_base[me][carrier_pos];
        for (int eid : live_enemies) {
            const auto& e = units[eid];
            if (e.flag >= 0 || e.immune) continue;
            int d_ec = dist(e.pos, carrier_pos);
            int e_dhome = dist_base[me][e.pos];
            double dir_scale = 1.0;
            if (d_ec >= 3 && e_dhome >= c_dhome + 2) {
                dir_scale = 0.12;
            } else if (e_dhome <= c_dhome) {
                dir_scale = 1.25;
            }
            int ex = cx_of(e.pos), ey = cy_of(e.pos);
            for (int dy = -3; dy <= 3; ++dy) {
                int ny = ey + dy;
                if (ny <= 0 || ny >= S - 1) continue;
                int remx = 3 - abs(dy);
                for (int dx = -remx; dx <= remx; ++dx) {
                    int nx = ex + dx;
                    if (nx <= 0 || nx >= S - 1) continue;
                    int c = ny * S + nx;
                    if (wall[c]) continue;
                    int d = dist(e.pos, c);
                    if (d <= 2) danger[c] += 1.75 * dir_scale;
                    else if (d == 3) danger[c] += 0.58 * dir_scale;
                }
            }
        }
        const int U_CNT = 3 * T;
        for (int i = 0; i < U_CNT; ++i) {
            const auto& u = units[i];
            if (u.team != me && !u.alive && u.respawn_at != -1 && u.respawn_at - g.turn <= 2) {
                int bc = base_center_cell[u.team];
                int bx = cx_of(bc), by = cy_of(bc);
                for (int dy = -2; dy <= 2; ++dy) {
                    for (int dx = -2; dx <= 2; ++dx) {
                        int nx = bx + dx, ny = by + dy;
                        if (nx > 0 && nx < S - 1 && ny > 0 && ny < S - 1 && abs(dx) + abs(dy) <= 2) {
                            int c = ny * S + nx;
                            if (!wall[c]) danger[c] += 0.35;
                        }
                    }
                }
            }
        }

        // Size-calibrated risk multiplier:
        // - 2p-5p: crisp sprints, pick safest shortest path
        // - 6p-10p: balanced flank evasion around blocking enemies ahead
        // - 11p-15p (49x49): tight HP-scaled radius-2 flank evasion (stay at dist==3, never ping-pong!)
        if (T >= 11) {
            fill(danger.begin(), danger.end(), 0.0);
            double w2 = (hits_left == 1) ? 7.8  : (hits_left == 2 ? 3.6  : 2.0);
            double w3 = (hits_left == 1) ? 1.15 : (hits_left == 2 ? 0.55 : 0.25);
            for (int eid : live_enemies) {
                const auto& e = units[eid];
                if (e.flag >= 0 || e.immune) continue;
                int d_ec = dist(e.pos, carrier_pos);
                int e_dhome = dist_base[me][e.pos];
                double dir_scale = 1.0;
                if (d_ec >= 3 && e_dhome >= c_dhome + 2) dir_scale = 0.10;
                else if (e_dhome <= c_dhome) dir_scale = 1.25;
                int ex = cx_of(e.pos), ey = cy_of(e.pos);
                for (int dy = -3; dy <= 3; ++dy) {
                    int ny = ey + dy;
                    if (ny <= 0 || ny >= S - 1) continue;
                    int remx = 3 - abs(dy);
                    for (int dx = -remx; dx <= remx; ++dx) {
                        int nx = ex + dx;
                        if (nx <= 0 || nx >= S - 1) continue;
                        int c = ny * S + nx;
                        if (wall[c]) continue;
                        int d = dist(e.pos, c);
                        if (d <= 2) danger[c] += w2 * dir_scale;
                        else if (d == 3) danger[c] += w3 * dir_scale;
                    }
                }
            }
            for (int i = 0; i < U_CNT; ++i) {
                const auto& u = units[i];
                if (u.team != me && !u.alive && u.respawn_at != -1 && u.respawn_at - g.turn <= 2) {
                    int bc = base_center_cell[u.team];
                    int bx = cx_of(bc), by = cy_of(bc);
                    for (int dy = -2; dy <= 2; ++dy) {
                        for (int dx = -2; dx <= 2; ++dx) {
                            int nx = bx + dx, ny = by + dy;
                            if (nx > 0 && nx < S - 1 && ny > 0 && ny < S - 1 && abs(dx) + abs(dy) <= 2) {
                                int c = ny * S + nx;
                                if (!wall[c]) danger[c] += 1.2;
                            }
                        }
                    }
                }
            }
            double cap_r = (hits_left == 1) ? 14.0 : 8.5;
            vector<double> cost(N, 1e9);
            using P = pair<double, int>;
            priority_queue<P, vector<P>, greater<P>> pq;
            for (int i = 0; i < 9; ++i) {
                int c = spawn_order[me][i];
                double c0 = (hits_left == 1 ? 0.45 : 0.15) * min(10.0, danger[c]);
                cost[c] = c0;
                pq.push({c0, c});
            }
            while (!pq.empty()) {
                auto [d, u] = pq.top();
                pq.pop();
                if (d > cost[u] + 1e-9) continue;
                int ux = u % S, uy = u / S;
                for (int dir = 0; dir < 4; ++dir) {
                    int nx = ux + DX[dir], ny = uy + DY[dir];
                    if (nx < 0 || nx >= S || ny < 0 || ny >= S) continue;
                    int v = ny * S + nx;
                    if (wall[v]) continue;
                    double step_risk = min(cap_r, danger[v] + 1.15 * static_base_halo[v]);
                    double nd = d + 1.0 + step_risk;
                    if (nd + 1e-9 < cost[v]) {
                        cost[v] = nd;
                        pq.push({nd, v});
                    }
                }
            }
            return cost;
        }

        double size_boost = (T >= 10) ? 1.85 : (T >= 6 ? 1.35 : 1.0);
        double dmult = ((hits_left == 1) ? 1.50 : (hits_left == 2 ? 1.05 : 0.70)) * size_boost;
        double cap_risk = (T >= 10) ? 8.0 : 4.8;

        vector<double> cost(N, 1e9);
        using P = pair<double, int>;
        priority_queue<P, vector<P>, greater<P>> pq;
        for (int i = 0; i < 9; ++i) {
            int c = spawn_order[me][i];
            double c0 = (hits_left == 1 ? 0.55 : 0.20) * dmult * min(3.5, danger[c]);
            cost[c] = c0;
            pq.push({c0, c});
        }
        while (!pq.empty()) {
            auto [d, u] = pq.top();
            pq.pop();
            if (d > cost[u] + 1e-9) continue;
            int ux = u % S, uy = u / S;
            for (int dir = 0; dir < 4; ++dir) {
                int nx = ux + DX[dir], ny = uy + DY[dir];
                if (nx < 0 || nx >= S || ny < 0 || ny >= S) continue;
                int v = ny * S + nx;
                if (wall[v]) continue;
                double step_risk = min(cap_risk, dmult * danger[v] + static_base_halo[v]);
                double nd = d + 1.0 + step_risk;
                if (nd + 1e-9 < cost[v]) {
                    cost[v] = nd;
                    pq.push({nd, v});
                }
            }
        }
        return cost;
    }

    double denial_relevance(const Game& g, int opp) const {
        int my_s = g.score[me];
        int op_s = g.score[opp];
        int diff = op_s - my_s;
        int rem_turns = g.turns - g.turn + 1;

        if (T == 2) return 0.98;

        double base_rel = 1.0 / (double)(T - 1);
        double closeness = 1.0;
        if (diff == 0) closeness = 1.9;
        else if (diff == 1 || diff == -1) closeness = 1.55;
        else if (diff == 2 || diff == -2) closeness = 1.15;
        else if (diff >= 3) closeness = 0.7;
        else closeness = 0.45;

        if (rem_turns <= 45 && abs(diff) <= 2) closeness *= 1.85;
        return min(0.85, base_rel * closeness * 1.45);
    }

    struct InterceptInfo {
        int hits_possible = 0;
        int block_bonus = 0;
        int first_hit_k = 999;
        int kill_cell = -1;
        int enemy_home_d = 999;
        int best_aim_cell = -1;
    };

    InterceptInfo analyze_intercept(int u_pos, const EffUnit& e) const {
        InterceptInfo info;
        int et = e.team;
        int epos = e.pos;
        int d_home = dist_base[et][epos];
        info.enemy_home_d = d_home;
        if (d_home == 0) {
            info.best_aim_cell = epos;
            return info;
        }
        vector<int> path;
        path.reserve(d_home + 1);
        int cur = epos;
        path.push_back(cur);
        for (int step = 0; step < d_home; ++step) {
            int best_nc = -1;
            int best_score = -999999;
            for (int dir = 0; dir < 4; ++dir) {
                int nc = step_cell(cur, dir);
                if (nc != cur && dist_base[et][nc] == dist_base[et][cur] - 1) {
                    int sc = dist(u_pos, nc) * 10 - (int)dist_base[me][nc];
                    if (sc > best_score) {
                        best_score = sc;
                        best_nc = nc;
                    }
                }
            }
            if (best_nc == -1) break;
            cur = best_nc;
            path.push_back(cur);
        }

        int hits = 0;
        int first_k = 999;
        int best_aim = path.back();
        int can_block = 0;
        for (int k = 1; k < (int)path.size(); ++k) {
            int du = dist(u_pos, path[k]);
            if (du <= k && k < (int)path.size() - 1) can_block = 1;
            if (du <= k + 2) {
                if (first_k == 999) {
                    first_k = k;
                    best_aim = path[k];
                }
                hits++;
            }
        }
        if (first_k == 999) {
            int best_slack = 999;
            for (int k = 1; k < (int)path.size(); ++k) {
                int slack = dist(u_pos, path[k]) - k;
                if (slack < best_slack) {
                    best_slack = slack;
                    best_aim = path[k];
                }
            }
        }
        info.hits_possible = hits;
        info.block_bonus = can_block;
        info.first_hit_k = first_k;
        info.best_aim_cell = best_aim;
        int kill_k = min((int)path.size() - 1, first_k + max(0, e.hits_left - 1));
        info.kill_cell = (first_k < 999) ? path[kill_k] : path.back();
        return info;
    }

    // ----------------------------------------------------------------------
    // Exact 1-Step Simultaneous-Move Simulator + Zero-Sum Evaluator for T == 2!
    // ----------------------------------------------------------------------
    double sim_and_eval_2p(
        const Game& g,
        const vector<EffUnit>& units,
        const vector<EffFlag>& flags,
        const TeamCmd& my_cmd,
        const TeamCmd& en_cmd,
        int min_return_eta,
        int spawning_now,
        const vector<uint8_t>& spot_has_home_flag,
        int empty_spots
    ) const {
        const int opp = 1 - me;
        const int rem_turns = g.turns - g.turn;

        bool alive[6], immune[6];
        int team[6], start_p[6], want_p[6], pos_a[6], hp_a[6], flag_a[6], resp_a[6], act_a[6];

        for (int u = 0; u < 6; ++u) {
            alive[u] = units[u].alive;
            immune[u] = units[u].immune;
            team[u] = units[u].team;
            start_p[u] = units[u].pos;
            hp_a[u] = units[u].hp;
            flag_a[u] = units[u].flag;
            resp_a[u] = units[u].respawn_at;
            int slot = u % 3;
            int mv = (team[u] == me) ? my_cmd.mv[slot] : en_cmd.mv[slot];
            act_a[u] = (team[u] == me) ? my_cmd.act[slot] : en_cmd.act[slot];
            want_p[u] = alive[u] ? step_cell(start_p[u], mv) : -1;
            pos_a[u] = start_p[u];
        }

        bool blocked[6] = {false, false, false, false, false, false};
        for (int a = 0; a < 6; ++a) {
            if (!alive[a]) continue;
            for (int b = a + 1; b < 6; ++b) {
                if (!alive[b]) continue;
                if (want_p[a] == want_p[b]) blocked[a] = blocked[b] = true;
                if (team[a] != team[b] && want_p[a] == start_p[b] && want_p[b] == start_p[a]) {
                    blocked[a] = blocked[b] = true;
                }
            }
        }
        for (int iter = 0; iter < 6; ++iter) {
            bool changed = false;
            for (int a = 0; a < 6; ++a) {
                if (!alive[a] || blocked[a] || want_p[a] == start_p[a]) continue;
                for (int b = 0; b < 6; ++b) {
                    if (a == b || !alive[b]) continue;
                    if (want_p[a] == start_p[b] && (blocked[b] || want_p[b] == start_p[b])) {
                        blocked[a] = true;
                        changed = true;
                        break;
                    }
                }
            }
            if (!changed) break;
        }
        for (int u = 0; u < 6; ++u) {
            if (alive[u]) pos_a[u] = blocked[u] ? start_p[u] : want_p[u];
        }

        const int F_CNT = (int)flags.size();
        bool f_ground[4], f_carried[4];
        int f_pos[4], f_holder[4], f_ret[4];
        for (int i = 0; i < F_CNT; ++i) {
            f_ground[i] = flags[i].on_ground;
            f_carried[i] = flags[i].carried;
            f_pos[i] = flags[i].pos;
            f_holder[i] = flags[i].holder;
            f_ret[i] = flags[i].return_at;
        }

        int dmg_taken[6] = {0, 0, 0, 0, 0, 0};
        for (int u = 0; u < 6; ++u) {
            if (!alive[u] || flag_a[u] >= 0 || immune[u]) continue;
            int t = act_a[u];
            if (t >= 0 && t < 6 && alive[t] && team[t] != team[u] && !immune[t]) {
                if (can_attack(pos_a[u], pos_a[t])) dmg_taken[t] += g.damage;
            }
        }
        for (int u = 0; u < 6; ++u) {
            if (!alive[u]) continue;
            hp_a[u] -= dmg_taken[u];
            if (hp_a[u] <= 0) {
                alive[u] = false;
                hp_a[u] = 0;
                if (flag_a[u] >= 0) {
                    int fi = flag_a[u];
                    f_ground[fi] = true;
                    f_carried[fi] = false;
                    f_pos[fi] = pos_a[u];
                    f_holder[fi] = -1;
                    f_ret[fi] = g.turn + g.flag_return;
                    flag_a[u] = -1;
                }
                pos_a[u] = -1;
                resp_a[u] = g.turn + g.respawn;
            }
        }

        for (int u = 0; u < 6; ++u) {
            if (!alive[u] || flag_a[u] >= 0 || act_a[u] != -2) continue;
            for (int fi = 0; fi < F_CNT; ++fi) {
                if (f_ground[fi] && f_pos[fi] == pos_a[u]) {
                    flag_a[u] = fi;
                    f_ground[fi] = false;
                    f_carried[fi] = true;
                    f_pos[fi] = -1;
                    f_holder[fi] = u;
                    f_ret[fi] = -1;
                    break;
                }
            }
        }

        for (int u = 0; u < 6; ++u) {
            if (!alive[u] || flag_a[u] < 0 || act_a[u] != -3) continue;
            int fi = flag_a[u];
            f_ground[fi] = true;
            f_carried[fi] = false;
            f_pos[fi] = pos_a[u];
            f_holder[fi] = -1;
            f_ret[fi] = g.turn + g.flag_return;
            flag_a[u] = -1;
        }

        double eval = 0.0;
        for (int u = 0; u < 6; ++u) {
            if (!alive[u] || flag_a[u] < 0) continue;
            if (in_base[team[u]][pos_a[u]]) {
                int fi = flag_a[u];
                eval += (team[u] == me) ? 420.0 : -420.0;
                f_ground[fi] = false;
                f_carried[fi] = false;
                f_pos[fi] = -1;
                f_holder[fi] = -1;
                f_ret[fi] = g.turn + g.flag_cooldown;
                flag_a[u] = -1;
            }
        }

        static constexpr double HP_VAL[4] = {0.0, 44.0, 78.0, 108.0};

        if (spawning_now > 0 && empty_spots > 0) {
            double p_sp = 1.0 - pow(max(0.0, 1.0 - 1.0 / (double)empty_spots), spawning_now);
            for (int u = 0; u < 6; ++u) {
                if (!alive[u] || flag_a[u] >= 0 || act_a[u] != -2) continue;
                int sidx = is_spot_idx[pos_a[u]];
                if (sidx >= 0 && !spot_has_home_flag[sidx]) {
                    double v = p_sp * (1850.0 / (double)(dist_base[team[u]][pos_a[u]] + 7.0));
                    eval += (team[u] == me) ? v : -v;
                }
            }
        }

        int hits_a[6];
        for (int u = 0; u < 6; ++u) {
            hits_a[u] = alive[u] ? ((hp_a[u] + g.damage - 1) / g.damage) : 0;
        }

        for (int u = 0; u < 6; ++u) {
            double sgn = (team[u] == me) ? 1.0 : -1.0;
            if (!alive[u]) {
                int wait_t = max(0, resp_a[u] - g.turn);
                eval += sgn * (10.0 - wait_t) * 3.0;
                continue;
            }
            eval += sgn * HP_VAL[min(3, hits_a[u])];

            int d_home = dist_base[team[u]][pos_a[u]];
            int opp_d2 = 0, opp_ahead_d3 = 0, ally_d2 = 0, ally_d3 = 0;
            for (int v = 0; v < 6; ++v) {
                if (v == u || !alive[v]) continue;
                int d = dist(pos_a[u], pos_a[v]);
                if (team[v] != team[u]) {
                    if (flag_a[v] == -1) {
                        if (d <= 2) opp_d2++;
                        else if (d == 3 && dist_base[team[u]][pos_a[v]] <= d_home + 1) opp_ahead_d3++;
                    }
                } else {
                    if (flag_a[v] == -1) {
                        if (d <= 2) ally_d2++;
                        else if (d == 3) ally_d3++;
                    }
                }
            }

            if (flag_a[u] >= 0) {
                if (d_home > rem_turns) {
                    eval += sgn * 15.0;
                } else {
                    double pursuers = (double)opp_d2 + (d_home >= 3 ? 0.72 * (double)opp_ahead_d3 : 0.15 * (double)opp_ahead_d3);
                    double eff_p = max(0.0, pursuers - 0.55 * (double)ally_d2 - 0.25 * (double)ally_d3);
                    double turns_live = (eff_p <= 0.1) ? 99.0 : ((double)hits_a[u] / eff_p);

                    double full_cap_val = 395.0 * (10.0 / (double)(d_home + 10.0));
                    if (turns_live > (double)d_home - 0.15) {
                        eval += sgn * full_cap_val;
                        eval -= sgn * eff_p * 14.0;
                    } else {
                        double frac = max(0.0, turns_live / (double)max(1, d_home));
                        double adv_val = 75.0 * frac * (8.0 / (double)(d_home + 8.0));
                        double death_loss = (ally_d2 > 0) ? 55.0 : 105.0;
                        eval += sgn * (adv_val - death_loss);
                    }
                }
            } else {
                if (opp_d2 >= 2 && ally_d2 == 0) {
                    int h_after_next = max(0, hits_a[u] - opp_d2);
                    double next_loss = HP_VAL[min(3, hits_a[u])] - HP_VAL[h_after_next];
                    eval -= sgn * next_loss * 0.52;
                } else if (opp_d2 >= 1 && hits_a[u] == 1 && ally_d2 == 0) {
                    eval -= sgn * 16.0;
                }
                for (int v = 0; v < 6; ++v) {
                    if (alive[v] && team[v] != team[u] && flag_a[v] >= 0) {
                        int d = dist(pos_a[u], pos_a[v]);
                        if (d <= 1) eval += sgn * 28.0;
                        else if (d == 2) eval += sgn * 14.0;
                    }
                }
            }
        }

        for (int fi = 0; fi < F_CNT; ++fi) {
            if (!f_ground[fi]) continue;
            int fp = f_pos[fi];
            int d_me = 99, d_opp = 99;
            int me_on = -1, opp_on = -1;
            int me_near = 0, opp_near = 0;
            for (int u = 0; u < 6; ++u) {
                if (!alive[u] || flag_a[u] >= 0) continue;
                int d = dist(pos_a[u], fp);
                if (team[u] == me) {
                    if (d < d_me) d_me = d;
                    if (d == 0) me_on = u;
                    if (d <= 3) me_near++;
                } else {
                    if (d < d_opp) d_opp = d;
                    if (d == 0) opp_on = u;
                    if (d <= 3) opp_near++;
                }
            }
            double dh_me = (double)dist_base[me][fp];
            double dh_opp = (double)dist_base[opp][fp];

            if (me_on >= 0) eval += 115.0 * (10.0 / (dh_me + 10.0));
            if (opp_on >= 0) eval -= 115.0 * (10.0 / (dh_opp + 10.0));
            if (d_me < 99) eval += (195.0 / (double)(d_me + dh_me + 6.0));
            if (d_opp < 99) eval -= (195.0 / (double)(d_opp + dh_opp + 6.0));
            eval += 16.0 * (double)(me_near - opp_near);
        }

        int min_d_my_spot = 99, min_d_opp_spot = 99;
        int min_d_my_ctr = 99, min_d_opp_ctr = 99;
        for (int u = 0; u < 6; ++u) {
            if (!alive[u] || flag_a[u] >= 0) continue;
            int dc = dist(pos_a[u], spot_cell[2]);
            int ds = dist(pos_a[u], spot_cell[team[u]]);
            if (team[u] == me) {
                min_d_my_spot = min(min_d_my_spot, ds);
                min_d_my_ctr = min(min_d_my_ctr, dc);
                if (hits_a[u] == 1 && !spot_has_home_flag[me] && min_return_eta <= 6) {
                    eval += max(0, 6 - ds) * 3.0;
                }
            } else {
                min_d_opp_spot = min(min_d_opp_spot, ds);
                min_d_opp_ctr = min(min_d_opp_ctr, dc);
            }
        }
        if (!spot_has_home_flag[me] && min_return_eta <= 6) {
            eval += max(0, 8 - min_d_my_spot) * (min_return_eta <= 2 ? 7.0 : 3.5);
        }
        if (!spot_has_home_flag[opp] && min_return_eta <= 6) {
            eval -= max(0, 8 - min_d_opp_spot) * (min_return_eta <= 2 ? 7.0 : 3.5);
        }
        eval += (min_d_opp_ctr - min_d_my_ctr) * 3.5;

        for (int a = 0; a < 3; ++a) {
            int ua = 3 * me + a;
            if (!units[ua].alive) continue;
            for (int b = a + 1; b < 3; ++b) {
                int ub = 3 * me + b;
                if (units[ub].alive && want_p[ua] == want_p[ub]) eval -= 25.0;
            }
        }
        return eval;
    }

    // ----------------------------------------------------------------------
    // Exact Local 1-Step Simultaneous-Move Refiner for FFA (T >= 3)!
    // Supports up to 8 closest enemies (11 total units), unified carrier value!
    // ----------------------------------------------------------------------
    struct LocalScenario {
        int en_cnt = 0;
        int en_ids[8];
        int en_mv[8];
        int en_act[8];
        double weight = 0.0;
    };

    double sim_and_eval_ffa(
        const Game& g,
        const vector<EffUnit>& units,
        const vector<EffFlag>& flags,
        const TeamCmd& my_cmd,
        const LocalScenario& sc,
        const array<Task, 3>& unit_goal,
        const array<vector<double>, 3>& carrier_field,
        const array<double, 4>& my_hp_val,
        const vector<array<double, 4>>& e_hp_val,
        int spawning_now,
        const vector<uint8_t>& spot_has_home_flag,
        int empty_spots
    ) const {
        const int rem_turns = g.turns - g.turn;
        const int M_U = 3 + sc.en_cnt; // 0..2 = our 3 units, 3..M_U-1 = local enemies (<= 11)

        bool alive[11], immune[11];
        int uid_map[11], team[11], start_p[11], want_p[11], pos_a[11], hp_a[11], flag_a[11], act_a[11];
        int hits_before[11];

        for (int i = 0; i < 3; ++i) {
            int uid = 3 * me + i;
            uid_map[i] = uid;
            alive[i] = units[uid].alive;
            immune[i] = units[uid].immune;
            team[i] = me;
            start_p[i] = units[uid].pos;
            hp_a[i] = units[uid].hp;
            hits_before[i] = units[uid].hits_left;
            flag_a[i] = units[uid].flag;
            act_a[i] = my_cmd.act[i];
            want_p[i] = alive[i] ? step_cell(start_p[i], my_cmd.mv[i]) : -1;
            pos_a[i] = start_p[i];
        }
        for (int j = 0; j < sc.en_cnt; ++j) {
            int idx = 3 + j;
            int uid = sc.en_ids[j];
            uid_map[idx] = uid;
            alive[idx] = units[uid].alive;
            immune[idx] = units[uid].immune;
            team[idx] = units[uid].team;
            start_p[idx] = units[uid].pos;
            hp_a[idx] = units[uid].hp;
            hits_before[idx] = units[uid].hits_left;
            flag_a[idx] = units[uid].flag;
            act_a[idx] = sc.en_act[j];
            want_p[idx] = alive[idx] ? step_cell(start_p[idx], sc.en_mv[j]) : -1;
            pos_a[idx] = start_p[idx];
        }

        // Step 2: Exact Simultaneous Movement & Collisions
        bool blocked[11] = {};
        for (int a = 0; a < M_U; ++a) {
            if (!alive[a]) continue;
            for (int b = a + 1; b < M_U; ++b) {
                if (!alive[b]) continue;
                if (want_p[a] == want_p[b]) blocked[a] = blocked[b] = true;
                if (team[a] != team[b] && want_p[a] == start_p[b] && want_p[b] == start_p[a]) {
                    blocked[a] = blocked[b] = true;
                }
            }
        }
        for (int iter = 0; iter < M_U; ++iter) {
            bool changed = false;
            for (int a = 0; a < M_U; ++a) {
                if (!alive[a] || blocked[a] || want_p[a] == start_p[a]) continue;
                for (int b = 0; b < M_U; ++b) {
                    if (a == b || !alive[b]) continue;
                    if (want_p[a] == start_p[b] && (blocked[b] || want_p[b] == start_p[b])) {
                        blocked[a] = true;
                        changed = true;
                        break;
                    }
                }
            }
            if (!changed) break;
        }
        for (int i = 0; i < M_U; ++i) {
            if (alive[i]) pos_a[i] = blocked[i] ? start_p[i] : want_p[i];
        }

        const int F_CNT = (int)flags.size();
        bool f_ground[16];
        int f_pos[16];
        for (int i = 0; i < F_CNT; ++i) {
            f_ground[i] = flags[i].on_ground;
            f_pos[i] = flags[i].pos;
        }

        // Step 3: Exact Simultaneous Attacks & Deaths
        int dmg_taken[11] = {};
        for (int i = 0; i < M_U; ++i) {
            if (!alive[i] || flag_a[i] >= 0 || immune[i]) continue;
            int target_uid = act_a[i];
            if (target_uid < 0) continue;
            for (int j = 0; j < M_U; ++j) {
                if (uid_map[j] == target_uid && alive[j] && team[j] != team[i] && !immune[j]) {
                    if (can_attack(pos_a[i], pos_a[j])) dmg_taken[j] += g.damage;
                    break;
                }
            }
        }
        double eval = 0.0;
        for (int i = 0; i < M_U; ++i) {
            if (!alive[i]) continue;
            hp_a[i] -= dmg_taken[i];
            if (hp_a[i] <= 0) {
                alive[i] = false;
                hp_a[i] = 0;
                if (flag_a[i] >= 0) {
                    int fi = flag_a[i];
                    f_ground[fi] = true;
                    f_pos[fi] = pos_a[i];
                    flag_a[i] = -1;
                }
                pos_a[i] = -1;
            }
        }

        // Step 4: Pickup
        for (int i = 0; i < M_U; ++i) {
            if (!alive[i] || flag_a[i] >= 0 || act_a[i] != -2) continue;
            for (int fi = 0; fi < F_CNT; ++fi) {
                if (f_ground[fi] && f_pos[fi] == pos_a[i]) {
                    flag_a[i] = fi;
                    f_ground[fi] = false;
                    f_pos[fi] = -1;
                    break;
                }
            }
        }

        // Step 5: Drop
        for (int i = 0; i < M_U; ++i) {
            if (!alive[i] || flag_a[i] < 0 || act_a[i] != -3) continue;
            int fi = flag_a[i];
            f_ground[fi] = true;
            f_pos[fi] = pos_a[i];
            flag_a[i] = -1;
        }

        // Step 6: Capture
        for (int i = 0; i < M_U; ++i) {
            if (!alive[i] || flag_a[i] < 0) continue;
            if (in_base[team[i]][pos_a[i]]) {
                int fi = flag_a[i];
                if (team[i] == me) eval += 450.0;
                else eval -= 410.0 * denial_relevance(g, team[i]);
                f_ground[fi] = false;
                f_pos[fi] = -1;
                flag_a[i] = -1;
            }
        }

        // ------------------------------------------------------------------
        // Asymmetric FFA Post-Step Evaluation (Unified Carry Value!)
        // ------------------------------------------------------------------
        int hits_a[11];
        for (int i = 0; i < M_U; ++i) {
            hits_a[i] = alive[i] ? ((hp_a[i] + g.damage - 1) / g.damage) : 0;
        }

        // 1) Value of damage / kills dealt to local enemies (carriers = HUGE, random non-carriers = tiny!)
        for (int idx = 3; idx < M_U; ++idx) {
            int eid = uid_map[idx];
            int hb = min(3, hits_before[idx]);
            int ha = min(3, hits_a[idx]);
            if (ha < hb) {
                eval += (e_hp_val[eid][hb] - e_hp_val[eid][ha]);
            }
            if (units[eid].flag >= 0 && alive[idx] && blocked[idx]) {
                eval += 34.0;
            }
            if (units[eid].flag == -1 && flag_a[idx] >= 0) {
                int d_my_b = dist_base[me][pos_a[idx]];
                eval -= (1400.0 / (double)(d_my_b + 8.0)) * 0.45;
            }
        }

        // 2) Our 3 units
        for (int k = 0; k < 3; ++k) {
            if (!units[uid_map[k]].alive) continue;
            if (blocked[k]) {
                bool mate_block = false;
                for (int b = 0; b < 3; ++b) {
                    if (b != k && units[uid_map[b]].alive && (want_p[k] == want_p[b] || want_p[k] == start_p[b])) {
                        mate_block = true;
                    }
                }
                if (mate_block) eval -= 45.0;
            }
            int hb = min(3, hits_before[k]);
            int ha = min(3, hits_a[k]);
            if (!alive[k]) {
                if (units[uid_map[k]].flag >= 0) {
                    int d_drop = dist_base[me][start_p[k]];
                    eval -= (d_drop <= 2 ? 95.0 : 165.0);
                } else {
                    eval -= my_hp_val[hb];
                }
                continue;
            }
            eval -= (my_hp_val[hb] - my_hp_val[ha]);

            int pk = pos_a[k];
            int my_dhome = dist_base[me][pk];
            int en_d2 = 0, en_ahead_d3 = 0, ally_d2 = 0, ally_d3 = 0;
            for (int idx = 3; idx < M_U; ++idx) {
                if (!alive[idx] || flag_a[idx] >= 0) continue;
                int d = dist(pk, pos_a[idx]);
                if (d <= 2) en_d2++;
                else if (d == 3 && dist_base[me][pos_a[idx]] <= my_dhome + 1) en_ahead_d3++;
            }
            for (int j = 0; j < 3; ++j) {
                if (j == k || !alive[j] || flag_a[j] >= 0) continue;
                int d = dist(pk, pos_a[j]);
                if (d <= 2) ally_d2++;
                else if (d == 3) ally_d3++;
            }

            if (flag_a[k] >= 0) {
                // UNIFIED CARRIER VALUE (both fresh pickup and continuing carrier on the exact same scale!)
                if (my_dhome <= rem_turns) {
                    double pursuers = (double)en_d2 + (my_dhome >= 3 ? 0.72 * (double)en_ahead_d3 : 0.15 * (double)en_ahead_d3);
                    double eff_p = max(0.0, pursuers - 0.52 * (double)ally_d2 - 0.22 * (double)ally_d3);
                    double turns_live = (eff_p <= 0.1) ? 99.0 : ((double)ha / eff_p);

                    double full_v = 390.0 * (8.5 / (double)(my_dhome + 8.5));
                    if (turns_live > (double)my_dhome - 0.2) {
                        eval += full_v;
                        eval -= eff_p * 12.0;
                    } else {
                        double frac = max(0.0, turns_live / (double)max(1, my_dhome));
                        if (units[uid_map[k]].flag == -1) {
                            // Fresh pickup into guaranteed death -> heavily discount so Clear-Before-Pickup wins!
                            if (en_d2 >= 2 && my_dhome >= 4) eval += full_v * 0.10;
                            else if (ha == 1 && en_d2 >= 1 && my_dhome >= 3) eval += full_v * 0.14;
                            else eval += full_v * (0.25 + 0.55 * frac);
                        } else {
                            // Already carrying: still value advancing toward base & avoiding instant death!
                            eval += full_v * (0.35 + 0.50 * frac) - (en_d2 >= ha ? 58.0 : 14.0 * en_d2);
                        }
                    }
                }
                // Direction-aware Dijkstra flank-evasion guidance for continuing carriers!
                if (units[uid_map[k]].flag >= 0) {
                    int d0 = dist_base[me][start_p[k]];
                    double cur_c = carrier_field[k][start_p[k]];
                    double new_c = carrier_field[k][pk];
                    if (d0 >= rem_turns) {
                        eval += (d0 - my_dhome) * 48.0;
                    } else if (T >= 11) {
                        double gain = max(-12.0, min(12.0, cur_c - new_c));
                        eval += gain * 30.0 + (d0 - my_dhome) * 14.0;
                        if (my_dhome > d0 && ha >= 2 && gain < 2.2) eval -= 24.0;
                    } else {
                        double wd = (T >= 10) ? 30.0 : (T >= 6 ? 24.0 : 18.0);
                        double wr = (T >= 10) ? 10.0 : (T >= 6 ? 16.0 : 22.0);
                        eval += (cur_c - new_c) * wd + (d0 - my_dhome) * wr;
                    }
                    if (pk != start_p[k] && in_carrier_hist(k, pk) && !(ha == 1 && en_d2 == 0)) {
                        eval -= 30.0;
                    }
                }
            } else {
                // Non-carrier after this step
                if (spawning_now > 0 && act_a[k] == -2 && is_spot_idx[pk] >= 0 && !spot_has_home_flag[is_spot_idx[pk]]) {
                    double p_sp = 1.0 - pow(max(0.0, 1.0 - 1.0 / (double)max(1, empty_spots)), spawning_now);
                    eval += p_sp * (1550.0 / (double)(my_dhome + 8.0));
                }
                for (int fi = 0; fi < F_CNT; ++fi) {
                    if (f_ground[fi] && f_pos[fi] == pk && my_dhome <= rem_turns - 1) {
                        eval += 88.0 * (9.0 / (double)(my_dhome + 9.0));
                        break;
                    }
                }
                // Strong next-turn 2v1 exposure penalty in FFA (don't feed non-carrier deaths!)
                if (en_d2 >= 2 && ally_d2 == 0) {
                    int h_after_next = max(0, ha - en_d2);
                    eval -= (my_hp_val[ha] - my_hp_val[h_after_next]) * 0.55;
                }
                const auto& goal = unit_goal[k];
                if (goal.target_cell >= 0 && goal.type != TASK_CARRY_HOME) {
                    int d0 = dist(start_p[k], goal.target_cell);
                    int d1 = dist(pk, goal.target_cell);
                    double wp = (goal.type == TASK_GRAB ? 21.0 :
                                (goal.type == TASK_INTERCEPT ? 21.0 :
                                (goal.type == TASK_ESCORT ? 16.0 : 11.0)));
                    eval += (d0 - d1) * wp;
                }
                for (int idx = 3; idx < M_U; ++idx) {
                    if (alive[idx] && flag_a[idx] >= 0) {
                        int d = dist(pk, pos_a[idx]);
                        if (d <= 1) eval += 30.0;
                        else if (d == 2) eval += 14.0;
                    }
                }
            }
        }
        return eval;
    }

    vector<LocalScenario> build_ffa_scenarios(
        const vector<EffUnit>& units,
        const vector<EffFlag>& flags,
        const vector<int>& ground_flag_at,
        const vector<int>& local_en,
        const vector<array<double, 5>>& enemy_move_prob
    ) const {
        const int K = (int)local_en.size();
        auto best_en_atk = [&](int eid, int enc, int force_my_slot, bool allow_third_party) -> int {
            const auto& e = units[eid];
            if (e.flag >= 0 || e.immune) return -1;
            if (force_my_slot >= 0) {
                int tid = 3 * me + force_my_slot;
                if (units[tid].alive && !units[tid].immune && dist(enc, units[tid].pos) <= 3) return tid;
            }
            int best_t = -1;
            double best_s = -1.0;
            for (int k = 0; k < 3; ++k) {
                int tid = 3 * me + k;
                const auto& mu = units[tid];
                if (!mu.alive || mu.immune) continue;
                int dm = dist(enc, mu.pos);
                if (dm > 3) continue;
                double s = (mu.flag >= 0 ? 105.0 : (mu.hits_left == 1 ? 75.0 : 32.0)) - dm * 12.0;
                if (s > best_s) { best_s = s; best_t = tid; }
            }
            if (allow_third_party) {
                // Realistic FFA: third-party enemy non-carriers ALSO shoot other teams' carriers!
                for (int oid : local_en) {
                    if (units[oid].team == e.team || !units[oid].alive || units[oid].immune) continue;
                    int dm = dist(enc, units[oid].pos);
                    if (dm > 3) continue;
                    double s = (units[oid].flag >= 0 ? 115.0 : (units[oid].hits_left == 1 ? 65.0 : 22.0)) - dm * 12.0;
                    if (s > best_s) { best_s = s; best_t = oid; }
                }
            }
            if (best_t >= 0) return best_t;
            return -2;
        };

        int prio_slot = -1;
        for (int k = 0; k < 3; ++k) {
            if (units[3 * me + k].alive && units[3 * me + k].flag >= 0) prio_slot = k;
        }
        if (prio_slot == -1) {
            int low_h = 99;
            for (int k = 0; k < 3; ++k) {
                if (units[3 * me + k].alive && units[3 * me + k].hits_left < low_h) {
                    low_h = units[3 * me + k].hits_left;
                    prio_slot = k;
                }
            }
        }

        vector<LocalScenario> out;
        out.reserve(9);
        const double weights[9] = {0.34, 0.12, 0.08, 0.08, 0.08, 0.09, 0.07, 0.06, 0.08};

        for (int mode = 0; mode < 9; ++mode) {
            LocalScenario sc;
            sc.en_cnt = K;
            sc.weight = weights[mode];
            for (int j = 0; j < K; ++j) {
                int eid = local_en[j];
                sc.en_ids[j] = eid;
                const auto& e = units[eid];

                int chosen_dir = 4;
                int chosen_act = -2;

                if (e.flag >= 0) {
                    int cur_d = dist_base[e.team][e.pos];
                    int best_d1 = 4, best_d2 = 4;
                    double b1 = -1e9, b2 = -1e9;
                    for (int dir = 0; dir < 5; ++dir) {
                        int nc = step_cell(e.pos, dir);
                        if (dir < 4 && nc == e.pos) continue;
                        int nd = dist_base[e.team][nc];
                        double val = (cur_d - nd) * 30.0;
                        for (int k = 0; k < 3; ++k) {
                            const auto& mu = units[3 * me + k];
                            if (mu.alive && mu.flag == -1 && !mu.immune) {
                                int dm = dist(mu.pos, nc);
                                if (dm <= 2) val -= (mode == 5 ? 25.0 : 12.0);
                            }
                        }
                        if (val > b1) { b2 = b1; best_d2 = best_d1; b1 = val; best_d1 = dir; }
                        else if (val > b2) { b2 = val; best_d2 = dir; }
                    }
                    chosen_dir = (mode == 6 && best_d2 != 4) ? best_d2 : best_d1;
                    chosen_act = -1;
                } else {
                    if (mode == 0) {
                        double bp = -1.0;
                        for (int dir = 0; dir < 5; ++dir) {
                            if (enemy_move_prob[eid][dir] > bp) { bp = enemy_move_prob[eid][dir]; chosen_dir = dir; }
                        }
                        int nc = step_cell(e.pos, chosen_dir);
                        chosen_act = (ground_flag_at[nc] >= 0) ? -2 : best_en_atk(eid, nc, -1, true);
                    } else if (mode >= 1 && mode <= 4) {
                        int target_slot = (mode == 1) ? prio_slot : (mode - 2);
                        if (target_slot < 0 || !units[3 * me + target_slot].alive) target_slot = prio_slot;
                        int tpos = (target_slot >= 0) ? units[3 * me + target_slot].pos : e.pos;
                        int best_d = 4;
                        double best_v = -1e9;
                        for (int dir = 0; dir < 5; ++dir) {
                            int nc = step_cell(e.pos, dir);
                            if (dir < 4 && nc == e.pos) continue;
                            int dm = dist(nc, tpos);
                            double v = (dm <= 1 ? 45.0 : (dm == 2 ? 32.0 : -dm * 5.0));
                            if (v > best_v) { best_v = v; best_d = dir; }
                        }
                        chosen_dir = best_d;
                        chosen_act = best_en_atk(eid, step_cell(e.pos, chosen_dir), target_slot, false);
                    } else if (mode == 5) {
                        int best_d = 4;
                        double best_v = -1e9;
                        for (int dir = 0; dir < 5; ++dir) {
                            int nc = step_cell(e.pos, dir);
                            if (dir < 4 && nc == e.pos) continue;
                            double v = 0.0;
                            for (int k = 0; k < 3; ++k) {
                                const auto& mu = units[3 * me + k];
                                if (mu.alive && mu.flag == -1 && !mu.immune) {
                                    v += min(4, dist(nc, mu.pos)) * 10.0;
                                }
                            }
                            if (v > best_v) { best_v = v; best_d = dir; }
                        }
                        chosen_dir = best_d;
                        chosen_act = best_en_atk(eid, step_cell(e.pos, chosen_dir), -1, true);
                    } else if (mode == 7) {
                        chosen_dir = 4;
                        chosen_act = best_en_atk(eid, e.pos, prio_slot, true);
                    } else {
                        int best_fpos = -1, best_fd = 999;
                        for (const auto& f : flags) {
                            if (f.on_ground && dist(e.pos, f.pos) < best_fd) {
                                best_fd = dist(e.pos, f.pos);
                                best_fpos = f.pos;
                            }
                        }
                        if (best_fpos >= 0) {
                            int best_d = 4, best_nd = 999;
                            for (int dir = 0; dir < 5; ++dir) {
                                int nc = step_cell(e.pos, dir);
                                if (dir < 4 && nc == e.pos) continue;
                                int nd = dist(nc, best_fpos);
                                if (nd < best_nd) { best_nd = nd; best_d = dir; }
                            }
                            chosen_dir = best_d;
                            int nc = step_cell(e.pos, chosen_dir);
                            chosen_act = (ground_flag_at[nc] >= 0) ? -2 : best_en_atk(eid, nc, -1, true);
                        } else {
                            chosen_dir = 4;
                            chosen_act = best_en_atk(eid, e.pos, -1, true);
                        }
                    }
                }
                sc.en_mv[j] = chosen_dir;
                sc.en_act[j] = chosen_act;
            }
            out.push_back(sc);
        }
        return out;
    }

    vector<TeamCmd> generate_enemy_2p_cmds(
        const Game& g,
        const vector<EffUnit>& units,
        const vector<EffFlag>& flags,
        const vector<int>& ground_flag_at,
        int opp
    ) const {
        const int my_team = 1 - opp;
        struct UnitOpt { int mv; int act; double sc; };
        array<vector<UnitOpt>, 3> opts;

        for (int k = 0; k < 3; ++k) {
            int uid = 3 * opp + k;
            const auto& eu = units[uid];
            if (!eu.alive) {
                opts[k].push_back({4, -1, 0.0});
                continue;
            }
            if (eu.flag >= 0) {
                int cur_d = dist_base[opp][eu.pos];
                for (int dir = 0; dir < 5; ++dir) {
                    int nc = step_cell(eu.pos, dir);
                    if (dir < 4 && nc == eu.pos) continue;
                    int nd = dist_base[opp][nc];
                    double sc = (cur_d - nd) * 30.0;
                    for (int j = 0; j < 3; ++j) {
                        const auto& mu = units[3 * my_team + j];
                        if (mu.alive && mu.flag == -1 && !mu.immune) {
                            int dm = dist(mu.pos, nc);
                            if (dm <= 2) sc -= 18.0;
                            else if (dm == 3) sc -= 7.0;
                        }
                    }
                    opts[k].push_back({dir, -1, sc});
                }
                sort(opts[k].begin(), opts[k].end(), [](const UnitOpt& a, const UnitOpt& b) { return a.sc > b.sc; });
                if (opts[k].size() > 3) opts[k].resize(3);
            } else {
                vector<UnitOpt> all_o;
                for (int dir = 0; dir < 5; ++dir) {
                    int nc = step_cell(eu.pos, dir);
                    if (dir < 4 && nc == eu.pos) continue;

                    double pos_sc = 0.0;
                    for (const auto& f : flags) {
                        if (f.on_ground) pos_sc = max(pos_sc, 35.0 - 5.0 * dist(nc, f.pos));
                    }
                    for (int j = 0; j < 3; ++j) {
                        const auto& mu = units[3 * my_team + j];
                        if (mu.alive && mu.flag >= 0) pos_sc = max(pos_sc, 48.0 - 7.0 * dist(nc, mu.pos));
                    }
                    int danger_d2 = 0, danger_d3 = 0;
                    for (int j = 0; j < 3; ++j) {
                        const auto& mu = units[3 * my_team + j];
                        if (mu.alive && mu.flag == -1 && !mu.immune) {
                            int dm = dist(mu.pos, nc);
                            if (dm <= 2) danger_d2++;
                            else if (dm == 3) danger_d3++;
                        }
                    }
                    double safety = (eu.hits_left == 1)
                                    ? (-28.0 * danger_d2 - 12.0 * danger_d3)
                                    : (-10.0 * danger_d2 - 3.0 * danger_d3);

                    double p_bonus = (ground_flag_at[nc] >= 0) ? 55.0 : 0.0;
                    all_o.push_back({dir, -2, pos_sc + safety + p_bonus});

                    if (!eu.immune) {
                        for (int j = 0; j < 3; ++j) {
                            int tid = 3 * my_team + j;
                            const auto& mu = units[tid];
                            if (!mu.alive || mu.immune) continue;
                            int dm = dist(nc, mu.pos);
                            if (dm > 3) continue;
                            double atk_v = (mu.flag >= 0 ? 72.0 : (mu.hits_left == 1 ? 60.0 : 28.0));
                            if (dm <= 1) atk_v *= 1.15;
                            else if (dm == 2) atk_v *= 0.85;
                            else atk_v *= 0.35;
                            all_o.push_back({dir, tid, pos_sc + safety + atk_v});
                        }
                    }
                }
                sort(all_o.begin(), all_o.end(), [](const UnitOpt& a, const UnitOpt& b) { return a.sc > b.sc; });
                for (const auto& o : all_o) {
                    bool dup = false;
                    for (const auto& ex : opts[k]) {
                        if (ex.mv == o.mv && ex.act == o.act) { dup = true; break; }
                    }
                    if (!dup) opts[k].push_back(o);
                    if (opts[k].size() >= 3) break;
                }
                if (opts[k].empty()) opts[k].push_back({4, -2, 0.0});
            }
        }

        vector<TeamCmd> out;
        out.reserve(28);
        for (const auto& o0 : opts[0]) {
            for (const auto& o1 : opts[1]) {
                for (const auto& o2 : opts[2]) {
                    TeamCmd tc;
                    tc.mv = {o0.mv, o1.mv, o2.mv};
                    tc.act = {o0.act, o1.act, o2.act};
                    tc.prior_score = o0.sc + o1.sc + o2.sc;
                    if (o0.act >= 0 && (o0.act == o1.act || o0.act == o2.act)) tc.prior_score += 22.0;
                    if (o1.act >= 0 && o1.act == o2.act) tc.prior_score += 22.0;
                    out.push_back(tc);
                }
            }
        }
        sort(out.begin(), out.end(), [](const TeamCmd& a, const TeamCmd& b) { return a.prior_score > b.prior_score; });
        if (out.size() > 24) out.resize(24);
        return out;
    }

    // Coordinate-descent exact counter-command by enemy `opp` against a specific `my_cmd`!
    TeamCmd find_enemy_counter_2p(
        const Game& g,
        const vector<EffUnit>& units,
        const vector<EffFlag>& flags,
        const vector<int>& ground_flag_at,
        const TeamCmd& my_cmd,
        const TeamCmd& seed_en,
        int min_return_eta,
        int spawning_now,
        const vector<uint8_t>& spot_has_home_flag,
        int empty_spots
    ) const {
        const int opp = 1 - me;
        TeamCmd cur = seed_en;
        double cur_v = sim_and_eval_2p(g, units, flags, my_cmd, cur,
                                       min_return_eta, spawning_now, spot_has_home_flag, empty_spots);
        for (int k = 0; k < 3; ++k) {
            int uid = 3 * opp + k;
            const auto& eu = units[uid];
            if (!eu.alive) continue;
            int best_m = cur.mv[k], best_a = cur.act[k];
            for (int dir = 0; dir < 5; ++dir) {
                int nc = step_cell(eu.pos, dir);
                if (dir < 4 && nc == eu.pos) continue;
                int acts[5];
                int na = 0;
                if (eu.flag >= 0) {
                    acts[na++] = -1;
                } else {
                    acts[na++] = -2;
                    if (!eu.immune) {
                        for (int j = 0; j < 3; ++j) {
                            int tid = 3 * me + j;
                            if (units[tid].alive && !units[tid].immune && dist(nc, units[tid].pos) <= 3) {
                                acts[na++] = tid;
                            }
                        }
                    }
                }
                for (int ai = 0; ai < na; ++ai) {
                    TeamCmd trial = cur;
                    trial.mv[k] = dir;
                    trial.act[k] = acts[ai];
                    double v = sim_and_eval_2p(g, units, flags, my_cmd, trial,
                                               min_return_eta, spawning_now, spot_has_home_flag, empty_spots);
                    if (v < cur_v) {
                        cur_v = v;
                        best_m = dir;
                        best_a = acts[ai];
                    }
                }
            }
            cur.mv[k] = best_m;
            cur.act[k] = best_a;
        }
        return cur;
    }

    string decide(const Game& g) {
        if (!initialized) init(g);
        const int U_CNT = 3 * T;
        const int rem_turns = g.turns - g.turn + 1;

        // ------------------------------------------------------------------
        // 1. Exact Step-1 Simulation
        // ------------------------------------------------------------------
        int spawning_now = 0;
        int spawning_soon = 0;
        int min_return_eta = 999;
        vector<EffFlag> flags(g.flags.size());
        vector<int> ground_flag_at(N, -1);
        vector<uint8_t> spot_has_home_flag(g.spots.size(), 0);

        for (int i = 0; i < (int)g.flags.size(); ++i) {
            const auto& f = g.flags[i];
            EffFlag ef;
            ef.id = f.id;
            ef.return_at = f.return_at;
            if (f.status == "home") {
                ef.on_ground = true;
                ef.pos = cell_of(f.x, f.y);
                int sidx = is_spot_idx[ef.pos];
                if (sidx >= 0) spot_has_home_flag[sidx] = 1;
            } else if (f.status == "dropped") {
                if (f.return_at <= g.turn) {
                    ef.cooldown_or_returning = true;
                    spawning_now++;
                    min_return_eta = 0;
                } else {
                    ef.on_ground = true;
                    ef.pos = cell_of(f.x, f.y);
                    int eta = f.return_at - g.turn;
                    min_return_eta = min(min_return_eta, eta);
                    if (eta <= 4) spawning_soon++;
                }
            } else if (f.status == "carried") {
                ef.carried = true;
                ef.holder = f.holder;
            } else {
                ef.cooldown_or_returning = true;
                int eta = max(0, f.return_at - g.turn);
                min_return_eta = min(min_return_eta, eta);
                if (eta == 0) spawning_now++;
                else if (eta <= 4) spawning_soon++;
            }
            if (ef.on_ground) {
                if (ground_flag_at[ef.pos] == -1 || ef.id < ground_flag_at[ef.pos]) {
                    ground_flag_at[ef.pos] = ef.id;
                }
            }
            flags[i] = ef;
        }

        vector<uint8_t> occupied_step1(N, 0);
        vector<EffUnit> units(U_CNT);
        for (int i = 0; i < U_CNT; ++i) {
            const auto& u = g.units[i];
            EffUnit eu;
            eu.id = u.id;
            eu.team = u.team;
            eu.hp = u.hp;
            eu.flag = u.flag;
            eu.respawn_at = u.respawn_at;
            if (u.x >= 0) {
                eu.alive = true;
                eu.pos = cell_of(u.x, u.y);
                eu.hits_left = (eu.hp + g.damage - 1) / g.damage;
                occupied_step1[eu.pos] = 1;
            }
            units[i] = eu;
        }
        for (int i = 0; i < U_CNT; ++i) {
            auto& eu = units[i];
            if (!eu.alive && eu.respawn_at != -1 && g.turn >= eu.respawn_at) {
                for (int k = 0; k < 9; ++k) {
                    int sc = spawn_order[eu.team][k];
                    if (!occupied_step1[sc]) {
                        eu.alive = true;
                        eu.pos = sc;
                        eu.hp = g.max_hp;
                        eu.hits_left = (eu.hp + g.damage - 1) / g.damage;
                        eu.immune = true;
                        occupied_step1[sc] = 1;
                        break;
                    }
                }
            }
        }

        for (int i = 0; i < U_CNT; ++i) {
            if (units[i].alive && prev_pos[i] >= 0 && !units[i].immune) {
                int dx = cx_of(units[i].pos) - cx_of(prev_pos[i]);
                int dy = cy_of(units[i].pos) - cy_of(prev_pos[i]);
                int d = 4;
                if (dx == 0 && dy == -1) d = 0;
                else if (dx == 0 && dy == 1) d = 1;
                else if (dx == -1 && dy == 0) d = 2;
                else if (dx == 1 && dy == 0) d = 3;
                prev_dir[i] = d;
            } else {
                prev_dir[i] = 4;
            }
        }

        for (const auto& f : flags) {
            if (f.carried && f.holder >= 0 && units[f.holder].alive) {
                int cap_eta = dist_base[units[f.holder].team][units[f.holder].pos];
                min_return_eta = min(min_return_eta, cap_eta + g.flag_cooldown);
            }
        }

        array<int, 3> my_ids = {3 * me, 3 * me + 1, 3 * me + 2};
        int my_alive_cnt = 0;
        for (int k = 0; k < 3; ++k) if (units[my_ids[k]].alive) my_alive_cnt++;

        // ------------------------------------------------------------------
        // 2. Smart Enemy Intent Prediction & Risk Fields
        // ------------------------------------------------------------------
        vector<array<double, 5>> enemy_move_prob(U_CNT, {0.0, 0.0, 0.0, 0.0, 1.0});
        vector<int> live_enemies;
        live_enemies.reserve(U_CNT);
        for (int i = 0; i < U_CNT; ++i) {
            if (units[i].team != me && units[i].alive) live_enemies.push_back(i);
        }

        for (int eid : live_enemies) {
            const auto& e = units[eid];
            array<double, 5> w = {0.0, 0.0, 0.0, 0.0, 0.0};
            if (e.flag >= 0) {
                int cur_d = dist_base[e.team][e.pos];
                for (int dir = 0; dir < 5; ++dir) {
                    int nc = step_cell(e.pos, dir);
                    if (dir < 4 && nc == e.pos) { w[dir] = 0.0; continue; }
                    int nd = dist_base[e.team][nc];
                    double sc = 0.04;
                    if (nd < cur_d) {
                        sc = 3.8;
                        for (int k = 0; k < 3; ++k) {
                            const auto& mu = units[my_ids[k]];
                            if (mu.alive && mu.flag == -1 && !mu.immune) {
                                int dm = dist(mu.pos, nc);
                                if (dm <= 2) sc *= 0.65;
                                else if (dm == 3) sc *= 0.85;
                            }
                        }
                    } else if (nd == cur_d) {
                        sc = 0.16;
                    }
                    if (dir == prev_dir[eid] && nd < cur_d) sc *= 1.15;
                    w[dir] = sc;
                }
            } else {
                int goal_cell = -1;
                double best_goal_score = -1e9;
                for (const auto& f : flags) {
                    if (!f.on_ground) continue;
                    int d = dist(e.pos, f.pos);
                    double sc = 100.0 - d * 6.0 - dist_base[e.team][f.pos] * 1.5;
                    if (sc > best_goal_score) { best_goal_score = sc; goal_cell = f.pos; }
                }
                for (int uid = 0; uid < U_CNT; ++uid) {
                    if (!units[uid].alive || units[uid].team == e.team || units[uid].flag == -1) continue;
                    int d = dist(e.pos, units[uid].pos);
                    if (d <= 6) {
                        double sc = 122.0 - d * 9.0;
                        if (sc > best_goal_score) { best_goal_score = sc; goal_cell = units[uid].pos; }
                    }
                }
                int near_my = -1, near_my_d = 999;
                bool can_finish_ally = false;
                for (int k = 0; k < 3; ++k) {
                    const auto& mu = units[my_ids[k]];
                    if (!mu.alive || mu.immune) continue;
                    int d = dist(e.pos, mu.pos);
                    if (d < near_my_d) { near_my_d = d; near_my = mu.pos; }
                    if (d <= 3 && (mu.hits_left == 1 || mu.flag >= 0)) can_finish_ally = true;
                }
                if (goal_cell == -1) {
                    goal_cell = (e.hits_left == 1) ? spot_cell[e.team] : ((near_my_d <= 5) ? near_my : spot_cell[T]);
                }

                int cur_gd = dist(e.pos, goal_cell);
                for (int dir = 0; dir < 5; ++dir) {
                    int nc = step_cell(e.pos, dir);
                    if (dir < 4 && nc == e.pos) { w[dir] = 0.0; continue; }
                    int nd = dist(nc, goal_cell);
                    double sc = 0.18;
                    if (nd < cur_gd) sc = 2.4;
                    else if (nd == cur_gd) sc = 0.45;

                    int healthy_my_d2 = 0;
                    for (int k = 0; k < 3; ++k) {
                        const auto& mu = units[my_ids[k]];
                        if (!mu.alive || mu.immune) continue;
                        int dm0 = dist(e.pos, mu.pos);
                        int dm1 = dist(nc, mu.pos);
                        if (mu.flag == -1 && mu.hits_left >= 2 && dm1 <= 2) healthy_my_d2++;
                        if (dm0 <= 3 && dm1 <= 2) {
                            if (mu.flag >= 0) sc += 3.0;
                            else if (mu.hits_left == 1) sc += 2.2;
                            else if (T == 2 && e.hits_left >= 2) sc += 1.2;
                        }
                    }
                    if (e.hits_left == 1 && !can_finish_ally) {
                        if (healthy_my_d2 > 0) sc *= 0.15;
                        else sc += 2.2;
                    }
                    if (dir == prev_dir[eid]) sc *= 1.1;
                    w[dir] = sc;
                }
            }
            double sum = 0.0;
            for (int dir = 0; dir < 5; ++dir) sum += w[dir];
            if (sum <= 1e-9) {
                enemy_move_prob[eid] = {0, 0, 0, 0, 1.0};
            } else {
                for (int dir = 0; dir < 5; ++dir) enemy_move_prob[eid][dir] = w[dir] / sum;
            }
        }

        vector<double> cell_threat_now(N, 0.0);
        vector<int> cell_max_atk(N, 0);
        vector<int> cell_close_en2(N, 0);
        vector<double> cell_route_danger(N, 0.0);

        for (int eid : live_enemies) {
            const auto& e = units[eid];
            if (e.flag >= 0 || e.immune) continue;
            int ex = cx_of(e.pos), ey = cy_of(e.pos);
            for (int dy = -3; dy <= 3; ++dy) {
                int ny = ey + dy;
                if (ny <= 0 || ny >= S - 1) continue;
                int remx = 3 - abs(dy);
                for (int dx = -remx; dx <= remx; ++dx) {
                    int nx = ex + dx;
                    if (nx <= 0 || nx >= S - 1) continue;
                    int c = ny * S + nx;
                    if (wall[c]) continue;
                    int d = dist(e.pos, c);
                    if (d <= 2) {
                        cell_close_en2[c] += 1;
                        cell_route_danger[c] += 1.65;
                    } else if (d == 3) {
                        cell_route_danger[c] += 0.65;
                    }
                    double p_hit = 0.0;
                    bool can_any = false;
                    for (int dir = 0; dir < 5; ++dir) {
                        if (enemy_move_prob[eid][dir] <= 0.0) continue;
                        int enc = step_cell(e.pos, dir);
                        if (can_attack(enc, c)) {
                            p_hit += enemy_move_prob[eid][dir];
                            can_any = true;
                        }
                    }
                    if (can_any) {
                        cell_threat_now[c] += p_hit;
                        cell_max_atk[c] += 1;
                    }
                }
            }
        }

        for (int k = 0; k < 3; ++k) {
            const auto& mu = units[my_ids[k]];
            if (!mu.alive || mu.flag == -1 || mu.flag != carrier_hist_flag[k]) {
                carrier_hist[k].fill(-1);
                carrier_hist_flag[k] = mu.alive ? mu.flag : -1;
                carrier_hist_len[k] = 0;
            }
        }

        array<vector<double>, 3> carrier_field;
        for (int k = 0; k < 3; ++k) {
            const auto& mu = units[my_ids[k]];
            if (mu.alive && mu.flag >= 0) {
                carrier_field[k] = build_carrier_field(mu.pos, mu.hits_left, units, live_enemies, g);
            }
        }

        // ------------------------------------------------------------------
        // 3. Layer 2: Global Joint 3-Unit Task Assignment
        // ------------------------------------------------------------------
        vector<Task> tasks;
        tasks.reserve(32);

        vector<int> my_carrier_ks;
        array<int, 3> carrier_threat_enemy = {-1, -1, -1};
        array<int, 3> carrier_threat_cnt = {0, 0, 0};
        for (int k = 0; k < 3; ++k) {
            const auto& mu = units[my_ids[k]];
            if (!mu.alive || mu.flag == -1) continue;
            my_carrier_ks.push_back(k);
            int d_home = dist_base[me][mu.pos];
            int best_threat_e = -1;
            int best_threat_d = 999;
            for (int eid : live_enemies) {
                const auto& e = units[eid];
                if (e.flag >= 0) continue;
                int de = dist(e.pos, mu.pos);
                bool along_corridor = (dist_base[me][e.pos] <= d_home + 1 && de <= d_home + 2);
                if (de <= 8 && (de <= d_home + 2 || along_corridor)) {
                    carrier_threat_cnt[k]++;
                    if (de < best_threat_d) {
                        best_threat_d = de;
                        best_threat_e = eid;
                    }
                }
            }
            carrier_threat_enemy[k] = best_threat_e;
            if (carrier_threat_cnt[k] > 0) {
                Task tk;
                tk.type = TASK_ESCORT;
                tk.target_id = k;
                tk.target_cell = units[best_threat_e].pos;
                double urgency = (mu.hits_left == 1) ? 1.55 : (mu.hits_left == 2 ? 1.18 : 0.85);
                if (d_home <= 2 && mu.hits_left >= carrier_threat_cnt[k] + 1) urgency *= 0.20;
                if (T >= 5 && d_home >= 3) urgency *= 1.30;
                if (T == 2 && d_home >= 3) urgency *= 1.20;
                tk.base_val = 134.0 * urgency;
                tk.extra_info = best_threat_e;
                tasks.push_back(tk);
            }
        }

        int active_ground_flags = 0;
        for (const auto& f : flags) {
            if (!f.on_ground) continue;
            int fpos = f.pos;
            int d_home = dist_base[me][fpos];
            int min_en_d = 999;
            int near_en_cnt = 0;
            int closest_en_id = -1;
            for (int eid : live_enemies) {
                const auto& e = units[eid];
                if (e.flag >= 0) continue;
                int de = dist(e.pos, fpos);
                if (de < min_en_d) { min_en_d = de; closest_en_id = eid; }
                if (de <= 6) near_en_cnt++;
            }
            bool any_ok = false;
            for (int k = 0; k < 3; ++k) {
                const auto& mu = units[my_ids[k]];
                if (!mu.alive || mu.flag >= 0) continue;
                int du = dist(mu.pos, fpos);
                int cap_turns = (du == 0) ? (d_home == 0 ? 0 : d_home + 1) : (du + d_home);
                bool before_end = (cap_turns <= rem_turns);
                bool before_ret = (f.return_at == -1) || (du < f.return_at - g.turn) || (du == 0 && g.turn < f.return_at);
                if (before_end && before_ret) any_ok = true;
            }
            if (!any_ok) continue;
            active_ground_flags++;

            Task tk;
            tk.type = TASK_GRAB;
            tk.target_id = f.id;
            tk.target_cell = fpos;
            tk.contested = (near_en_cnt > 0 || (T == 2 && is_spot_idx[fpos] != me));
            tk.extra_info = (min_en_d << 12) | (closest_en_id >= 0 ? closest_en_id : 4095);
            tk.base_val = 192.0;
            tasks.push_back(tk);
        }

        // Enemy carriers -> HIGH-PRIORITY INTERCEPT / VULTURE tasks!
        vector<InterceptInfo> intercept_cache(3 * U_CNT);
        for (int eid : live_enemies) {
            const auto& e = units[eid];
            if (e.flag == -1) continue;
            int ed_home = dist_base[e.team][e.pos];
            if (ed_home > rem_turns && dist_base[me][e.pos] > rem_turns - 3) continue;

            int total_hits_all = 0;
            int best_aim = e.pos;
            int best_kill_cell = e.pos;
            int min_first_k = 999;
            for (int k = 0; k < 3; ++k) {
                const auto& mu = units[my_ids[k]];
                if (!mu.alive || mu.flag >= 0) continue;
                auto info = analyze_intercept(mu.pos, e);
                intercept_cache[k * U_CNT + eid] = info;
                total_hits_all += info.hits_possible + info.block_bonus;
                if (info.first_hit_k < min_first_k) {
                    min_first_k = info.first_hit_k;
                    best_aim = info.best_aim_cell;
                    best_kill_cell = info.kill_cell;
                }
            }
            int third_party_help = 0;
            for (int oid : live_enemies) {
                if (units[oid].team == e.team || units[oid].flag >= 0) continue;
                if (dist(units[oid].pos, e.pos) <= 3) third_party_help++;
            }
            if (total_hits_all + third_party_help == 0) continue;
            double rel = denial_relevance(g, e.team);
            int d_my_base_to_kill = dist_base[me][best_kill_cell];
            bool stealable = (best_kill_cell != -1 && !in_base[e.team][best_kill_cell] &&
                              min_first_k + 1 + d_my_base_to_kill <= rem_turns);
            if (T >= 6 && !stealable && rel < 0.35) continue;
            if (T >= 6 && d_my_base_to_kill > 23 && min_first_k > 5) continue;

            Task tk;
            tk.type = TASK_INTERCEPT;
            tk.target_id = eid;
            tk.target_cell = best_aim;
            // Supercharge nearby stealable carrier hunts!
            tk.base_val = 165.0 + (stealable ? (1600.0 / (double)(d_my_base_to_kill + min_first_k + 5.0)) : 0.0);
            tk.extra_info = third_party_help;
            tasks.push_back(tk);
        }

        // Empty Flag Spots (instant-spawn spots + home corridor hub for 10p-15p!)
        int empty_spots = 0;
        for (int s = 0; s < (int)g.spots.size(); ++s) {
            if (!spot_has_home_flag[s]) empty_spots++;
        }
        if (empty_spots > 0) {
            vector<int> cand_spots;
            auto add_spot = [&](int s) {
                if (s >= 0 && s < (int)g.spots.size() && !spot_has_home_flag[s]) {
                    if (find(cand_spots.begin(), cand_spots.end(), s) == cand_spots.end()) {
                        cand_spots.push_back(s);
                    }
                }
            };
            add_spot(me);
            if (T <= 9) add_spot(T);
            for (int idx = 0; idx < min(2, (int)neighbor_teams.size()); ++idx) {
                add_spot(neighbor_teams[idx]);
            }
            for (int s : cand_spots) {
                int sc = spot_cell[s];
                int d_home = dist_base[me][sc];
                if (d_home + 2 > rem_turns) continue;
                Task tk;
                tk.type = TASK_CAMP;
                tk.target_id = s;
                tk.target_cell = sc;
                double p_spawn_soon = min(0.88, (1.0 * spawning_now + 0.60 * spawning_soon +
                                                 (T >= 6 ? 0.14 * (double)flags.size() : 0.08 * (double)flags.size()))
                                                / (double)max(1, empty_spots));
                double spot_mult = (s == me) ? 1.45 : (s == T ? 1.12 : 0.88);
                if (T == 2 && s == T) spot_mult = 1.45;
                if (T == 2 && s == me) {
                    if (min_return_eta <= 4) spot_mult = 1.85;
                    else if (min_return_eta <= 7) spot_mult = 1.10;
                    else spot_mult = 0.35;
                }
                tk.base_val = p_spawn_soon * spot_mult * (950.0 / (double)(d_home + 8.0));
                double floor_v = (T == 2 && s == T) ? 30.0 : (s == me ? (T == 2 && min_return_eta > 6 ? 12.0 : 28.0) : 16.0);
                tk.base_val = max(tk.base_val, floor_v);
                tasks.push_back(tk);
            }
        }
        if (T >= 10 && home_corridor_hub >= 0 && dist_base[me][home_corridor_hub] + 2 <= rem_turns) {
            Task tk;
            tk.type = TASK_CAMP;
            tk.target_id = 100;
            tk.target_cell = home_corridor_hub;
            tk.base_val = 28.0;
            tasks.push_back(tk);
        }

        // SKIRMISH tasks ONLY for 2p (and 1-shot finishes in 3p)!
        // NEVER chase random non-carriers in 4p-15p FFA (anti-brawling discipline)!
        int enemy_alive_cnt = (int)live_enemies.size();
        if (T <= 3) {
            for (int eid : live_enemies) {
                const auto& e = units[eid];
                if (e.flag >= 0 || e.immune) continue;
                int min_my_d = 999;
                for (int k = 0; k < 3; ++k) {
                    if (units[my_ids[k]].alive && units[my_ids[k]].flag == -1) {
                        min_my_d = min(min_my_d, dist(units[my_ids[k]].pos, e.pos));
                    }
                }
                if (T == 3 && (e.hits_left > 1 || min_my_d > 3)) continue;
                if (T == 2 && min_my_d > 5) continue;
                if (T == 2 && dist_base[e.team][e.pos] <= 4 && my_alive_cnt <= enemy_alive_cnt) continue;
                bool near_our_zone = (dist(e.pos, spot_cell[me]) <= 3 || dist_base[me][e.pos] <= 6);
                Task tk;
                tk.type = TASK_SKIRMISH;
                tk.target_id = eid;
                tk.target_cell = e.pos;
                double v = (T == 2 ? 48.0 : 28.0);
                if (T == 2 && my_alive_cnt > enemy_alive_cnt) v *= 1.25;
                if (e.hits_left == 1) v *= 1.65;
                else if (e.hits_left == 2) v *= 1.20;
                if (near_our_zone) v *= 1.35;
                tk.base_val = v;
                tasks.push_back(tk);
            }
        }

        if (tasks.empty()) {
            Task fb;
            fb.type = TASK_CAMP;
            fb.target_id = me;
            fb.target_cell = spot_cell[me];
            fb.base_val = 5.0;
            tasks.push_back(fb);
        }

        if ((int)tasks.size() > 15) {
            sort(tasks.begin(), tasks.end(), [](const Task& a, const Task& b) {
                if (a.type != b.type && (a.type == TASK_ESCORT || b.type == TASK_ESCORT))
                    return a.type == TASK_ESCORT;
                return a.base_val > b.base_val;
            });
            tasks.resize(15);
        }

        int K_TASKS = (int)tasks.size();
        auto unit_task_value = [&](int k, int ti) -> double {
            const auto& mu = units[my_ids[k]];
            const auto& tk = tasks[ti];
            if (!mu.alive || mu.flag >= 0) return 0.0;
            if (tk.type == TASK_GRAB) {
                int fid = tk.target_id;
                const auto& f = flags[fid];
                int fpos = f.pos;
                int du = dist(mu.pos, fpos);
                int d_home = dist_base[me][fpos];
                int cap_turns = (du == 0) ? (d_home == 0 ? 0 : d_home + 1) : (du + d_home);
                if (cap_turns > rem_turns) return -50.0;
                if (f.return_at != -1 && du >= f.return_at - g.turn && !(du == 0 && g.turn < f.return_at)) {
                    return -50.0;
                }
                if (T >= 11 && d_home > 26 && du > 6) return -25.0;
                else if (T == 10 && d_home > 21 && du > 6) return -25.0;

                int min_en_d = tk.extra_info >> 12;
                int closest_en = tk.extra_info & 4095;

                double win_prob = 1.0;
                if (du < min_en_d - 1) win_prob = 1.0;
                else if (du == min_en_d - 1) win_prob = 0.94;
                else if (du == min_en_d) {
                    win_prob = 0.65;
                    if (closest_en < U_CNT && mu.hits_left > units[closest_en].hits_left) win_prob = 0.78;
                } else {
                    int behind = du - min_en_d;
                    if (closest_en < U_CNT) {
                        int en_team = units[closest_en].team;
                        int en_home_d = dist_base[en_team][fpos];
                        if (behind <= en_home_d - 2 && behind <= (T == 2 ? 7 : 5)) {
                            double steal_factor = (d_home <= 14) ? 0.58 : 0.40;
                            win_prob = steal_factor / (double)behind;
                        } else {
                            win_prob = 0.06 / (double)(behind + 1);
                        }
                    } else {
                        win_prob = 0.08;
                    }
                }
                if (T == 2 && my_alive_cnt > enemy_alive_cnt && is_spot_idx[fpos] == (1 - me)) {
                    win_prob = max(win_prob, 0.55);
                }
                double denom = (double)(du + d_home + (T <= 3 ? 5.0 : 7.0));
                double score = 2680.0 * win_prob / denom;
                if (d_home <= 6) score *= 1.38;
                else if (is_spot_idx[fpos] == me) score *= 1.24;
                if (!tk.contested && is_spot_idx[fpos] == me && mu.hits_left == 1) score *= 1.12;
                if (tk.contested && mu.hits_left == 1) score *= 0.84;
                if (mu.immune && du <= 2) score *= 1.15;
                score -= min(4.0, cell_route_danger[fpos]) * (T >= 10 ? 5.5 : 2.5);
                return score;
            }
            if (tk.type == TASK_INTERCEPT) {
                int eid = tk.target_id;
                const auto& e = units[eid];
                const auto& info = intercept_cache[k * U_CNT + eid];
                if (info.hits_possible + info.block_bonus == 0) return -30.0;
                double rel = denial_relevance(g, e.team);
                int d_my_base = dist_base[me][info.kill_cell];
                bool stealable = !in_base[e.team][info.kill_cell] &&
                                 (info.first_hit_k + 1 + d_my_base <= rem_turns);
                double steal_val = 0.0;
                if (stealable) {
                    steal_val = 2850.0 / (double)(info.first_hit_k + 1.8 + d_my_base + 5.0);
                    if (T >= 5 && d_my_base <= 10) steal_val *= 1.28;
                }
                double deny_val = 160.0 * rel;
                int eff_hits = info.hits_possible + info.block_bonus + tk.extra_info;
                double kill_frac = (eff_hits >= e.hits_left) ? 1.0 :
                                   (0.26 * (double)(info.hits_possible + info.block_bonus) / (double)e.hits_left);
                return (steal_val + deny_val) * kill_frac - info.first_hit_k * 1.8;
            }
            if (tk.type == TASK_ESCORT) {
                int ck = tk.target_id;
                const auto& cunit = units[my_ids[ck]];
                int teid = tk.extra_info;
                int dt = dist(mu.pos, units[teid].pos);
                int dc = dist(mu.pos, cunit.pos);
                if (dt > 9 && dc > 9) return -10.0;
                double sc = tk.base_val - 4.8 * min(dt, dc + 1);
                if (mu.hits_left >= 2) sc += 12.0;
                return sc;
            }
            if (tk.type == TASK_CAMP) {
                int scell = tk.target_cell;
                int du = dist(mu.pos, scell);
                double v = tk.base_val;
                if (T == 2 && tk.target_id == me) {
                    if (mu.hits_left == 1) v += 24.0;
                    if (min_return_eta > du + 4 && mu.hits_left >= 2) v *= 0.45;
                }
                return v - 1.6 * du;
            }
            if (tk.type == TASK_SKIRMISH) {
                int eid = tk.target_id;
                int du = dist(mu.pos, units[eid].pos);
                double hp_adv = (mu.hits_left - units[eid].hits_left) * 8.0;
                if (mu.immune) hp_adv -= 25.0;
                return tk.base_val + hp_adv - 5.5 * du;
            }
            return 0.0;
        };

        vector<array<double, 16>> uval(3);
        for (int k = 0; k < 3; ++k) {
            for (int ti = 0; ti < K_TASKS; ++ti) uval[k][ti] = unit_task_value(k, ti);
        }

        array<bool, 3> is_free = {false, false, false};
        for (int k = 0; k < 3; ++k) {
            is_free[k] = units[my_ids[k]].alive && (units[my_ids[k]].flag == -1);
        }

        array<int, 3> best_assign = {-1, -1, -1};
        double best_assign_score = -1e18;

        int lim0 = is_free[0] ? K_TASKS : 1;
        int lim1 = is_free[1] ? K_TASKS : 1;
        int lim2 = is_free[2] ? K_TASKS : 1;

        for (int t0 = 0; t0 < lim0; ++t0) {
            int a0 = is_free[0] ? t0 : -1;
            for (int t1 = 0; t1 < lim1; ++t1) {
                int a1 = is_free[1] ? t1 : -1;
                for (int t2 = 0; t2 < lim2; ++t2) {
                    int a2 = is_free[2] ? t2 : -1;
                    int asg[3] = {a0, a1, a2};
                    double total = 0.0;
                    int cnt[16] = {0};
                    for (int k = 0; k < 3; ++k) {
                        if (asg[k] >= 0) cnt[asg[k]]++;
                    }
                    for (int ti = 0; ti < K_TASKS; ++ti) {
                        if (cnt[ti] == 0) continue;
                        const auto& tk = tasks[ti];
                        int uk[3], un = 0;
                        for (int k = 0; k < 3; ++k) if (asg[k] == ti) uk[un++] = k;
                        if (un >= 2 && uval[uk[1]][ti] > uval[uk[0]][ti]) swap(uk[0], uk[1]);
                        if (un == 3) {
                            if (uval[uk[2]][ti] > uval[uk[1]][ti]) swap(uk[1], uk[2]);
                            if (uval[uk[1]][ti] > uval[uk[0]][ti]) swap(uk[0], uk[1]);
                        }

                        if (tk.type == TASK_GRAB) {
                            total += uval[uk[0]][ti];
                            if (un >= 2) {
                                if (tk.contested) {
                                    int du2 = dist(units[my_ids[uk[1]]].pos, tk.target_cell);
                                    double sup = max(0.0, (T == 2 ? 98.0 : 72.0) - 5.0 * du2);
                                    total += sup;
                                } else {
                                    total -= 45.0;
                                }
                            }
                            if (un == 3) {
                                if (T == 2 && tk.contested && active_ground_flags == 1 && min_return_eta > 4) {
                                    int du3 = dist(units[my_ids[uk[2]]].pos, tk.target_cell);
                                    total += max(0.0, 56.0 - 5.0 * du3);
                                } else {
                                    total -= 70.0;
                                }
                            }
                        } else if (tk.type == TASK_INTERCEPT) {
                            int eid = tk.target_id;
                            const auto& e = units[eid];
                            int comb_hits = tk.extra_info;
                            int best_first_k = 999;
                            int best_kill_cell = e.pos;
                            for (int j = 0; j < un; ++j) {
                                const auto& info = intercept_cache[uk[j] * U_CNT + eid];
                                comb_hits += info.hits_possible + info.block_bonus;
                                if (info.first_hit_k < best_first_k) {
                                    best_first_k = info.first_hit_k;
                                    best_kill_cell = info.kill_cell;
                                }
                            }
                            double rel = denial_relevance(g, e.team);
                            int d_my_base = dist_base[me][best_kill_cell];
                            bool stealable = !in_base[e.team][best_kill_cell] &&
                                             (best_first_k + 1 + d_my_base <= rem_turns);
                            double steal_val = stealable ? (2900.0 / (double)(best_first_k + 1.8 + d_my_base + 5.0)) : 0.0;
                            if (T >= 5 && stealable && d_my_base <= 10) steal_val *= 1.28;
                            double deny_val = 160.0 * rel;
                            double kill_frac = (comb_hits >= e.hits_left) ? 1.0 :
                                               (0.24 * (double)comb_hits / (double)e.hits_left);
                            double cost_extra = (un - 1) * (T == 2 ? 10.0 : 16.0);
                            total += (steal_val + deny_val) * kill_frac - best_first_k * 1.8 - cost_extra;
                            if (un >= 2 && comb_hits >= e.hits_left + 1) total += 20.0;
                        } else if (tk.type == TASK_ESCORT) {
                            total += uval[uk[0]][ti];
                            if (un >= 2) {
                                int ck = tk.target_id;
                                if (carrier_threat_cnt[ck] >= 2 || (T == 2 && units[my_ids[ck]].hits_left <= 2)) {
                                    total += 0.55 * uval[uk[1]][ti];
                                } else {
                                    total -= 30.0;
                                }
                            }
                            if (un == 3) total -= 60.0;
                        } else if (tk.type == TASK_CAMP) {
                            total += uval[uk[0]][ti];
                            if (T == 2 && tk.target_id == T && active_ground_flags == 0 && un == 2) {
                                total += 0.55 * uval[uk[1]][ti];
                            } else if (un >= 2) {
                                total -= 35.0 * (un - 1);
                            }
                        } else if (tk.type == TASK_SKIRMISH) {
                            total += uval[uk[0]][ti];
                            if (un >= 2) {
                                int eid = tk.target_id;
                                double bonus = (T == 2 ? 42.0 : 18.0);
                                if (units[eid].hits_left >= 2) bonus += 16.0;
                                total += 0.72 * uval[uk[1]][ti] + bonus;
                            }
                            if (un == 3) total += (T == 2 ? 12.0 : -18.0);
                        }
                    }

                    if (total > best_assign_score) {
                        best_assign_score = total;
                        best_assign = {a0, a1, a2};
                    }
                }
            }
        }

        array<Task, 3> unit_goal;
        for (int k = 0; k < 3; ++k) {
            const auto& mu = units[my_ids[k]];
            if (!mu.alive) {
                unit_goal[k].type = TASK_NONE;
            } else if (mu.flag >= 0) {
                unit_goal[k].type = TASK_CARRY_HOME;
                unit_goal[k].target_id = mu.flag;
                unit_goal[k].target_cell = base_center_cell[me];
            } else if (best_assign[k] >= 0) {
                unit_goal[k] = tasks[best_assign[k]];
                if (unit_goal[k].type == TASK_INTERCEPT) {
                    const auto& info = intercept_cache[k * U_CNT + unit_goal[k].target_id];
                    unit_goal[k].target_cell = info.best_aim_cell;
                }
            }
        }

        // ------------------------------------------------------------------
        // 4. Layer 3: Joint 3-Unit Tactical Micro-Search (5^3 = 125 moves)
        //    with FFA Anti-Brawling Discipline & Carrier-Assassin Focus!
        // ------------------------------------------------------------------
        vector<int> near_enemies;
        int min_team_dist = 999;
        for (int eid : live_enemies) {
            int min_d = 999;
            for (int k = 0; k < 3; ++k) {
                if (units[my_ids[k]].alive) min_d = min(min_d, dist(units[my_ids[k]].pos, units[eid].pos));
            }
            min_team_dist = min(min_team_dist, min_d);
            if (min_d <= 5) near_enemies.push_back(eid);
        }

        // Select up to 8 local enemies fairly covering ALL 3 of our units for Layer 4 FFA refiner!
        vector<int> local_en_ffa;
        if (T >= 3 && !near_enemies.empty()) {
            vector<uint8_t> picked(U_CNT, 0);
            // Pass 1: closest 2 enemies (dist <= 4) to EACH of our live units
            for (int k = 0; k < 3; ++k) {
                if (!units[my_ids[k]].alive) continue;
                vector<pair<int, int>> per_u;
                for (int eid : near_enemies) {
                    int d = dist(units[my_ids[k]].pos, units[eid].pos);
                    if (d <= 4) per_u.push_back({d * 10 - (units[eid].flag >= 0 ? 25 : 0), eid});
                }
                sort(per_u.begin(), per_u.end());
                for (int i = 0; i < min(2, (int)per_u.size()); ++i) {
                    int eid = per_u[i].second;
                    if (!picked[eid] && (int)local_en_ffa.size() < 8) {
                        picked[eid] = 1;
                        local_en_ffa.push_back(eid);
                    }
                }
            }
            // Pass 2: fill up to 8 with any remaining enemies within dist <= 4
            vector<pair<int, int>> rest;
            for (int eid : near_enemies) {
                if (picked[eid]) continue;
                int min_d = 999;
                for (int k = 0; k < 3; ++k) {
                    if (units[my_ids[k]].alive) min_d = min(min_d, dist(units[my_ids[k]].pos, units[eid].pos));
                }
                if (min_d <= 4) rest.push_back({min_d * 10 - (units[eid].flag >= 0 ? 25 : 0), eid});
            }
            sort(rest.begin(), rest.end());
            for (const auto& p : rest) {
                if ((int)local_en_ffa.size() >= 8) break;
                local_en_ffa.push_back(p.second);
            }
        }

        array<double, 4> my_hp_val;
        if (T == 2)      my_hp_val = {0.0, 36.0, 64.0, 90.0};
        else if (T <= 5) my_hp_val = {0.0, 36.0, 66.0, 94.0};
        else             my_hp_val = {0.0, 40.0, 74.0, 104.0}; // Strong anti-death discipline in 6p-15p!

        vector<array<double, 4>> e_hp_val(U_CNT, {0.0, 0.0, 0.0, 0.0});
        for (int eid : near_enemies) {
            const auto& e = units[eid];
            if (e.immune) continue;
            if (e.flag >= 0) {
                // ENEMY CARRIER = TOP PRIORITY TARGET (0 return damage, drops flag for instant steal!)
                double rel = denial_relevance(g, e.team);
                int d_my_base = dist_base[me][e.pos];
                bool stealable = !in_base[e.team][e.pos] && (d_my_base + 2 <= rem_turns);
                double steal_v = stealable ? (2600.0 / (double)(d_my_base + 7.0)) : 0.0;
                double deny_v = 165.0 * rel;
                double kv = steal_v + deny_v + 60.0;
                e_hp_val[eid] = {0.0, kv, kv * 1.46, kv * 1.82};
            } else {
                // Non-carrier enemy: SHARP FFA ANTI-BRAWLING CALIBRATION!
                // Never trade 1v1 with random non-carriers in 4p-15p; DO crush threats to our carriers!
                double base_h1, base_h2, base_h3;
                if (T == 2)      { base_h1 = 68.0; base_h2 = 96.0; base_h3 = 122.0; }
                else if (T == 3) { base_h1 = 38.0; base_h2 = 49.0; base_h3 = 58.0;  }
                else if (T <= 5) { base_h1 = 26.0; base_h2 = 33.0; base_h3 = 39.0;  } // chip = +6 vs our -28!
                else             { base_h1 = 18.0; base_h2 = 22.0; base_h3 = 25.0;  } // chip = +3 vs our -30!

                double extra_kv = 0.0;
                // Threatening OUR carrier -> MASSIVE escort priority!
                for (int ck : my_carrier_ks) {
                    int dc = dist(e.pos, units[my_ids[ck]].pos);
                    if (dc <= 4) {
                        double boost = (dc <= 2) ? 120.0 : 65.0;
                        if (units[my_ids[ck]].hits_left == 1) boost *= 1.45;
                        extra_kv += boost;
                    }
                }
                // Contesting a ground flag right next to us
                for (const auto& f : flags) {
                    if (f.on_ground && dist(e.pos, f.pos) <= 2) {
                        extra_kv += (T == 2 ? 48.0 : (T <= 5 ? 24.0 : 18.0));
                        break;
                    }
                }
                if (T <= 3 && dist(e.pos, spot_cell[me]) <= 2) extra_kv += 20.0;

                e_hp_val[eid] = {
                    0.0,
                    base_h1 + extra_kv,
                    base_h2 + extra_kv * 1.36,
                    base_h3 + extra_kv * 1.65
                };
            }
        }

        TeamCmd best_choice;
        vector<TeamCmd> top_my_cmds;
        const bool use_2p_matrix = (T == 2 && min_team_dist <= 5 && my_alive_cnt > 0 && !live_enemies.empty());
        const bool use_ffa_refiner = (T >= 3 && !local_en_ffa.empty() && my_alive_cnt > 0);
        if (use_2p_matrix || use_ffa_refiner) top_my_cmds.reserve(180);

        array<int, 3> m_lo = {4, 4, 4}, m_hi = {4, 4, 4};
        for (int k = 0; k < 3; ++k) {
            if (units[my_ids[k]].alive) { m_lo[k] = 0; m_hi[k] = 4; }
        }

        array<int, 3> start_pos = {-1, -1, -1};
        for (int k = 0; k < 3; ++k) start_pos[k] = units[my_ids[k]].pos;

        auto enemy_atk_prob_on = [&](int eid, int target_c, bool high_priority_target) -> double {
            const auto& e = units[eid];
            int d0 = dist(e.pos, target_c);
            if (d0 > 3) return 0.0;
            double ph = 0.0;
            bool can_any = false;
            for (int edir = 0; edir < 5; ++edir) {
                int enc = step_cell(e.pos, edir);
                if (can_attack(enc, target_c)) {
                    ph += enemy_move_prob[eid][edir];
                    can_any = true;
                }
            }
            if (!can_any) return 0.0;
            double floor_p = 0.0;
            if (d0 <= 2) {
                floor_p = (T == 2 || high_priority_target) ? 0.85 : 0.65;
            } else {
                floor_p = (T == 2 || high_priority_target) ? 0.62 : 0.40;
            }
            return max(ph, floor_p);
        };

        for (int m0 = m_lo[0]; m0 <= m_hi[0]; ++m0) {
            int w0 = units[my_ids[0]].alive ? step_cell(start_pos[0], m0) : -1;
            if (m0 < 4 && units[my_ids[0]].alive && w0 == start_pos[0]) continue;
            for (int m1 = m_lo[1]; m1 <= m_hi[1]; ++m1) {
                int w1 = units[my_ids[1]].alive ? step_cell(start_pos[1], m1) : -1;
                if (m1 < 4 && units[my_ids[1]].alive && w1 == start_pos[1]) continue;
                for (int m2 = m_lo[2]; m2 <= m_hi[2]; ++m2) {
                    int w2 = units[my_ids[2]].alive ? step_cell(start_pos[2], m2) : -1;
                    if (m2 < 4 && units[my_ids[2]].alive && w2 == start_pos[2]) continue;

                    int want[3] = {w0, w1, w2};
                    bool blocked[3] = {false, false, false};

                    for (int a = 0; a < 3; ++a) {
                        if (!units[my_ids[a]].alive) continue;
                        for (int b = a + 1; b < 3; ++b) {
                            if (!units[my_ids[b]].alive) continue;
                            if (want[a] == want[b]) blocked[a] = blocked[b] = true;
                        }
                    }
                    for (int iter = 0; iter < 3; ++iter) {
                        for (int a = 0; a < 3; ++a) {
                            if (!units[my_ids[a]].alive || blocked[a] || want[a] == start_pos[a]) continue;
                            for (int b = 0; b < 3; ++b) {
                                if (a == b || !units[my_ids[b]].alive) continue;
                                if (want[a] == start_pos[b] && (blocked[b] || want[b] == start_pos[b])) {
                                    blocked[a] = true;
                                }
                            }
                        }
                    }

                    double move_score = 0.0;
                    int pos[3] = {-1, -1, -1};
                    for (int k = 0; k < 3; ++k) {
                        if (!units[my_ids[k]].alive) continue;
                        if (blocked[k]) {
                            pos[k] = start_pos[k];
                            move_score -= 48.0;
                        } else {
                            pos[k] = want[k];
                        }
                    }

                    array<double, 3> p_bounce = {0.0, 0.0, 0.0};
                    for (int k = 0; k < 3; ++k) {
                        if (!units[my_ids[k]].alive || pos[k] == start_pos[k]) continue;
                        double p_no_col = 1.0;
                        for (int eid : near_enemies) {
                            const auto& e = units[eid];
                            if (dist(e.pos, pos[k]) > 1) continue;
                            double p_col = 0.0;
                            for (int edir = 0; edir < 5; ++edir) {
                                double ep = enemy_move_prob[eid][edir];
                                if (ep <= 0.0) continue;
                                int enc = step_cell(e.pos, edir);
                                if (enc == pos[k] || (e.pos == pos[k] && enc == start_pos[k]) ||
                                    (e.pos == pos[k] && enc == e.pos)) {
                                    p_col += ep;
                                }
                            }
                            p_no_col *= (1.0 - p_col);
                            if (e.flag >= 0 && units[my_ids[k]].flag == -1 && p_col > 0.25) {
                                if (dist_base[e.team][pos[k]] < dist_base[e.team][e.pos] || pos[k] == e.pos) {
                                    move_score += 28.0 * p_col;
                                }
                            }
                        }
                        p_bounce[k] = 1.0 - p_no_col;
                    }
                    for (int k = 0; k < 3; ++k) {
                        if (!units[my_ids[k]].alive || units[my_ids[k]].flag >= 0) continue;
                        if (pos[k] != start_pos[k]) continue;
                        for (int eid : near_enemies) {
                            const auto& e = units[eid];
                            if (e.flag >= 0 && dist(e.pos, pos[k]) == 1 &&
                                dist_base[e.team][pos[k]] < dist_base[e.team][e.pos]) {
                                move_score += 22.0;
                            }
                        }
                    }

                    array<array<double, 4>, 3> dp_inc;
                    array<double, 3> p_survive = {1.0, 1.0, 1.0};
                    array<double, 3> exp_hits_inc = {0.0, 0.0, 0.0};

                    for (int k = 0; k < 3; ++k) {
                        dp_inc[k] = {1.0, 0.0, 0.0, 0.0};
                        const auto& mu = units[my_ids[k]];
                        if (!mu.alive || mu.immune) continue;
                        double pb = p_bounce[k];
                        bool hi_prio = (mu.flag >= 0 || mu.hits_left == 1);

                        if (cell_max_atk[pos[k]] == 0 && (pb <= 1e-6 || cell_max_atk[start_pos[k]] == 0)) {
                            continue;
                        }

                        for (int eid : near_enemies) {
                            const auto& e = units[eid];
                            if (e.flag >= 0 || e.immune) continue;
                            if (dist(e.pos, pos[k]) > 3 && dist(e.pos, start_pos[k]) > 3) continue;
                            double ph = (1.0 - pb) * enemy_atk_prob_on(eid, pos[k], hi_prio);
                            if (pb > 0.0) ph += pb * enemy_atk_prob_on(eid, start_pos[k], hi_prio);
                            if (ph <= 1e-6) continue;

                            int better_ally_targets = 0;
                            int equal_ally_targets = 0;
                            for (int j = 0; j < 3; ++j) {
                                if (j == k || !units[my_ids[j]].alive || units[my_ids[j]].immune) continue;
                                if (dist(e.pos, pos[j]) <= 2) {
                                    const auto& aj = units[my_ids[j]];
                                    if ((aj.flag >= 0 && mu.flag == -1) ||
                                        (aj.flag == mu.flag && aj.hits_left < mu.hits_left)) {
                                        better_ally_targets++;
                                    } else if (aj.flag == mu.flag && aj.hits_left == mu.hits_left) {
                                        equal_ally_targets++;
                                    }
                                }
                            }
                            if (better_ally_targets > 0) ph *= 0.35;
                            else if (equal_ally_targets > 0) ph *= (1.0 / (1.0 + 0.55 * equal_ally_targets));

                            exp_hits_inc[k] += ph;
                            double ndp[4] = {0, 0, 0, 0};
                            for (int h = 0; h < 4; ++h) {
                                ndp[h] += dp_inc[k][h] * (1.0 - ph);
                                ndp[min(3, h + 1)] += dp_inc[k][h] * ph;
                            }
                            for (int h = 0; h < 4; ++h) dp_inc[k][h] = ndp[h];
                        }
                        double ps = 0.0;
                        for (int h = 0; h < min(4, mu.hits_left); ++h) ps += dp_inc[k][h];
                        p_survive[k] = ps;
                    }

                    // Position & strategic progress score
                    for (int k = 0; k < 3; ++k) {
                        const auto& mu = units[my_ids[k]];
                        if (!mu.alive) continue;
                        double pb = p_bounce[k];
                        int pk = pos[k];
                        const auto& goal = unit_goal[k];

                        if (goal.type == TASK_CARRY_HOME) {
                            if (in_base[me][pk]) {
                                double p_cap = (1.0 - pb) * p_survive[k];
                                move_score += 365.0 * p_cap;
                                move_score += 50.0 * (1.0 - pb) * (1.0 - p_survive[k]);
                            } else {
                                int d0 = dist_base[me][start_pos[k]];
                                int d1 = dist_base[me][pk];
                                double cur_c = carrier_field[k][start_pos[k]];
                                double new_c = carrier_field[k][pk];
                                if (d0 >= rem_turns - 1) {
                                    move_score += (1.0 - pb) * (d0 - d1) * 55.0;
                                    if (d1 > rem_turns - 1) move_score -= 180.0;
                                } else if (T >= 11) {
                                    // Crisp HP-scaled radius-2 flank evasion + strong forward progress!
                                    double gain = max(-12.0, min(12.0, cur_c - new_c));
                                    move_score += (1.0 - pb) * gain * 30.0;
                                    move_score += (1.0 - pb) * (d0 - d1) * 14.0;
                                    if (d1 > d0 && mu.hits_left >= 2 && cell_close_en2[start_pos[k]] == 0 && gain < 2.2) {
                                        move_score -= 24.0;
                                    }
                                } else {
                                    double w_dijk = (T >= 10) ? 32.0 : (T >= 6 ? 24.0 : 18.0);
                                    double w_raw  = (T >= 10) ? 14.0 : (T >= 6 ? 26.0 : 38.0);
                                    move_score += (1.0 - pb) * (cur_c - new_c) * w_dijk;
                                    move_score += (1.0 - pb) * (d0 - d1) * w_raw;
                                    if (d1 > d0 && T < 10) move_score -= 42.0;
                                }
                                if (pk != start_pos[k] && in_carrier_hist(k, pk) && !(mu.hits_left == 1 && cell_close_en2[pk] == 0)) {
                                    move_score -= 30.0;
                                }
                                if (pk == prev_pos[my_ids[k]] && cur_c - new_c < 0.25) move_score -= 18.0;
                            }
                            double die_prob = 1.0 - p_survive[k];
                            move_score -= die_prob * 98.0;
                            if (!in_base[me][pk]) {
                                double hit_w = (mu.hits_left == 1) ? 16.0 : (mu.hits_left == 2 ? 12.0 : 9.0);
                                move_score -= exp_hits_inc[k] * hit_w;
                            }
                        } else {
                            int tcell = goal.target_cell;
                            if (tcell >= 0) {
                                int d0 = dist(start_pos[k], tcell);
                                int d1 = dist(pk, tcell);
                                double w_prog = 12.0;
                                if (goal.type == TASK_GRAB) w_prog = 22.0;
                                else if (goal.type == TASK_INTERCEPT) w_prog = 21.0;
                                else if (goal.type == TASK_ESCORT) w_prog = 16.0;
                                else if (goal.type == TASK_CAMP) w_prog = 11.0;
                                else if (goal.type == TASK_SKIRMISH) w_prog = 14.0;

                                move_score += (1.0 - pb) * (d0 - d1) * w_prog;

                                if (pk == prev_pos[my_ids[k]] && d1 >= d0 && pk != tcell) {
                                    move_score -= 3.5;
                                }

                                if (goal.type == TASK_GRAB) {
                                    move_score -= 0.40 * dist_base[me][pk];
                                    if (pk != tcell) move_score -= 0.65 * min(3.0, cell_route_danger[pk]);
                                } else if (goal.type == TASK_CAMP) {
                                    move_score -= 0.60 * min(3.0, cell_route_danger[pk]);
                                } else if (goal.type == TASK_ESCORT) {
                                    int ck = goal.target_id;
                                    int cpos = pos[ck];
                                    if (cpos >= 0 && !in_base[me][cpos]) {
                                        if (dist(pk, cpos) <= 2 && dist_base[me][pk] < dist_base[me][cpos]) {
                                            if (dist(pk, tcell) > 2) move_score -= 4.5;
                                        }
                                        if (units[my_ids[ck]].hits_left == 1) {
                                            move_score -= 4.5 * dist(pk, cpos);
                                        }
                                    }
                                }
                            }

                            int h_now = min(3, mu.hits_left);
                            double hp_loss = 0.0;
                            for (int h = 1; h <= 3; ++h) {
                                int h_after = max(0, h_now - h);
                                hp_loss += dp_inc[k][h] * (my_hp_val[h_now] - my_hp_val[h_after]);
                            }
                            move_score -= hp_loss;
                        }
                    }

                    // Joint Action Optimizer
                    struct CandAct { int code; double solo_val; double hit_p; };
                    array<vector<CandAct>, 3> cands;
                    for (int k = 0; k < 3; ++k) {
                        const auto& mu = units[my_ids[k]];
                        if (!mu.alive) {
                            cands[k].push_back({-1, 0.0, 0.0});
                            continue;
                        }
                        int pk = pos[k];
                        double pb = p_bounce[k];
                        if (mu.flag >= 0) {
                            cands[k].push_back({-1, 0.0, 0.0});

                            if (!in_base[me][pk] && p_survive[k] > 0.75) {
                                int d_home = dist_base[me][pk];
                                int close_pursuers = 0;
                                int solo_pursuer = -1;
                                for (int eid : near_enemies) {
                                    const auto& e = units[eid];
                                    if (e.flag >= 0 || e.immune) continue;
                                    if (dist(e.pos, pk) <= 2) {
                                        close_pursuers++;
                                        solo_pursuer = eid;
                                    }
                                }
                                bool has_relay_mate = false;
                                if (mu.hits_left == 1 && d_home >= 4 && close_pursuers >= 1) {
                                    for (int j = 0; j < 3; ++j) {
                                        if (j == k || !units[my_ids[j]].alive || units[my_ids[j]].flag >= 0) continue;
                                        if (units[my_ids[j]].hits_left >= 2 && dist(pos[j], pk) == 1 && p_survive[j] > 0.8) {
                                            has_relay_mate = true;
                                        }
                                    }
                                }
                                if (has_relay_mate) {
                                    cands[k].push_back({-3, 30.0, 0.0});
                                } else if (close_pursuers == 1 && d_home >= mu.hits_left + 3) {
                                    const auto& pe = units[solo_pursuer];
                                    if (pe.hits_left == 1 && mu.hits_left >= 2) {
                                        cands[k].push_back({-3, 42.0, 0.0});
                                    }
                                }
                            }
                        } else {
                            int gfid = ground_flag_at[pk];
                            if (gfid >= 0) {
                                int d_home = dist_base[me][pk];
                                bool can_cap = (d_home <= rem_turns - 1) || in_base[me][pk];
                                double p_val = 0.0;
                                if (can_cap) {
                                    double p_ok = (1.0 - pb) * p_survive[k];
                                    if (in_base[me][pk]) {
                                        p_val = 385.0 * p_ok;
                                    } else {
                                        p_val = (1960.0 / (double)(d_home + 7.5)) * p_ok;

                                        int en_d2 = cell_close_en2[pk];
                                        int en_ahead_d3 = 0;
                                        for (int eid : near_enemies) {
                                            const auto& e = units[eid];
                                            if (e.flag == -1 && !e.immune && dist(e.pos, pk) == 3 &&
                                                dist_base[me][e.pos] <= d_home + 1) {
                                                en_ahead_d3++;
                                            }
                                        }
                                        int ally_escorts = 0;
                                        for (int j = 0; j < 3; ++j) {
                                            if (j == k || !units[my_ids[j]].alive || units[my_ids[j]].flag >= 0) continue;
                                            if (dist(pos[j], pk) <= 3) ally_escorts++;
                                        }
                                        double d3_w = (d_home >= 4) ? 0.85 : 0.45;
                                        double eff_pursuers = (double)en_d2 + d3_w * (double)en_ahead_d3 - 0.45 * (double)ally_escorts;
                                        double rem_hits_after = (double)mu.hits_left - exp_hits_inc[k];

                                        bool can_reach_home = (eff_pursuers <= 0.15) ||
                                                              (rem_hits_after > eff_pursuers * (double)(d_home - 1));
                                        if (!can_reach_home && !mu.immune) {
                                            if (en_d2 >= 2) {
                                                p_val *= (d_home <= 3 ? 0.45 : 0.10);
                                            } else if (mu.hits_left == 1 && (en_d2 >= 1 || en_ahead_d3 >= 1)) {
                                                p_val *= (d_home <= 2 ? 0.65 : 0.14);
                                            } else if ((en_d2 == 1 || (en_ahead_d3 >= 1 && d_home >= 5)) && d_home >= 4) {
                                                if (T >= 6 && mu.hits_left >= 2 && en_d2 <= 1) {
                                                    // Healthy 66-100 HP units in large FFA should grab & sprint instead of letting 3rd parties steal!
                                                    p_val *= (mu.hits_left == 3 ? 0.92 : 0.78);
                                                } else {
                                                    bool weak_close_enemy = false;
                                                    for (int eid : near_enemies) {
                                                        if (units[eid].flag == -1 && !units[eid].immune &&
                                                            dist(units[eid].pos, pk) <= 3 && units[eid].hits_left <= 2) {
                                                            weak_close_enemy = true;
                                                        }
                                                    }
                                                    if (weak_close_enemy) p_val *= 0.20;
                                                    else if (T == 2 && ally_escorts == 0) p_val *= 0.28;
                                                    else p_val *= 0.62;
                                                }
                                            }
                                        }
                                    }
                                }
                                cands[k].push_back({-2, p_val, 0.0});
                            } else if (spawning_now > 0 && is_spot_idx[pk] >= 0 && !spot_has_home_flag[is_spot_idx[pk]]) {
                                double p_spawn = 1.0 - pow(max(0.0, 1.0 - 1.0 / max(1, empty_spots)), spawning_now);
                                double p_val = p_spawn * (1550.0 / (double)(dist_base[me][pk] + 8.0)) * (1.0 - pb) * p_survive[k];
                                cands[k].push_back({-2, p_val, 0.0});
                            }

                            if (!mu.immune) {
                                vector<CandAct> atk_list;
                                for (int eid : near_enemies) {
                                    const auto& e = units[eid];
                                    if (e.immune) continue;
                                    int d_pk_e = dist(pk, e.pos);
                                    if (d_pk_e > 3 && dist(start_pos[k], e.pos) > 3) continue;

                                    double ph = 0.0;
                                    bool all_moves_hit = true;
                                    for (int edir = 0; edir < 5; ++edir) {
                                        int enc = step_cell(e.pos, edir);
                                        if (edir < 4 && enc == e.pos) continue;
                                        bool col_ek = (enc == pk) ||
                                                      (e.pos == pk && enc == start_pos[k]) ||
                                                      (e.pos == pk && enc == e.pos);
                                        int k_final = col_ek ? start_pos[k] : pk;
                                        int e_final = col_ek ? e.pos : enc;
                                        bool hit_this = can_attack(k_final, e_final);
                                        if (!hit_this) all_moves_hit = false;

                                        double ep = enemy_move_prob[eid][edir];
                                        if (ep <= 0.0) continue;
                                        if (hit_this) ph += ep * (1.0 - pb);
                                        if (pb > 0.0) {
                                            int e_alt = (enc == start_pos[k]) ? e.pos : enc;
                                            if (can_attack(start_pos[k], e_alt)) ph += ep * pb;
                                        }
                                    }

                                    double eff_p = ph;
                                    if (all_moves_hit && pb < 0.05) {
                                        eff_p = 1.0;
                                    } else if (d_pk_e == 2) {
                                        if (e.flag == -1) {
                                            if (e.hits_left == 1) eff_p = min(eff_p, 0.32);
                                            else eff_p *= 0.80;
                                        } else {
                                            eff_p *= 0.92;
                                        }
                                    } else if (d_pk_e >= 3) {
                                        eff_p = min(eff_p * 0.42, (e.hits_left == 1 ? 0.08 : 0.22));
                                    }

                                    if (eff_p > 0.05) {
                                        int eh = min(3, e.hits_left);
                                        double rel_bonus = (all_moves_hit && pb < 0.05) ? 1.08 : 1.0;
                                        double est = eff_p * rel_bonus * (e_hp_val[eid][eh] - e_hp_val[eid][eh - 1]);
                                        atk_list.push_back({eid, est, min(1.0, eff_p * rel_bonus)});
                                    }
                                }
                                if (atk_list.size() > 4) {
                                    sort(atk_list.begin(), atk_list.end(), [](const CandAct& a, const CandAct& b) {
                                        return a.solo_val > b.solo_val;
                                    });
                                    atk_list.resize(4);
                                }
                                for (const auto& ca : atk_list) cands[k].push_back(ca);
                            }

                            if (cands[k].empty()) {
                                cands[k].push_back({(gfid == -1 ? -2 : -1), 0.0, 0.0});
                            }
                        }
                    }

                    double best_act_score = -1e18;
                    array<int, 3> best_act = {-1, -1, -1};
                    double second_act_score = -1e18;
                    array<int, 3> second_act = {-1, -1, -1};

                    for (const auto& ca0 : cands[0]) {
                        for (const auto& ca1 : cands[1]) {
                            for (const auto& ca2 : cands[2]) {
                                const CandAct* ca[3] = {&ca0, &ca1, &ca2};
                                double ascore = 0.0;
                                int atk_targets[3];
                                double atk_probs[3];
                                int natk = 0;
                                for (int k = 0; k < 3; ++k) {
                                    if (ca[k]->code < 0) {
                                        ascore += ca[k]->solo_val;
                                    } else {
                                        atk_targets[natk] = ca[k]->code;
                                        atk_probs[natk] = ca[k]->hit_p;
                                        natk++;
                                    }
                                }
                                bool done_t[3] = {false, false, false};
                                for (int i = 0; i < natk; ++i) {
                                    if (done_t[i]) continue;
                                    int tid = atk_targets[i];
                                    double p_list[3];
                                    int cnt = 0;
                                    for (int j = i; j < natk; ++j) {
                                        if (atk_targets[j] == tid) {
                                            done_t[j] = true;
                                            p_list[cnt++] = min(1.0, atk_probs[j]);
                                        }
                                    }
                                    double hprob[4] = {1.0, 0.0, 0.0, 0.0};
                                    for (int j = 0; j < cnt; ++j) {
                                        double p = p_list[j];
                                        for (int h = j + 1; h >= 1; --h) {
                                            hprob[h] = hprob[h] * (1.0 - p) + hprob[h - 1] * p;
                                        }
                                        hprob[0] *= (1.0 - p);
                                    }
                                    int eh = min(3, units[tid].hits_left);
                                    for (int h = 1; h <= cnt; ++h) {
                                        int eh_after = max(0, eh - h);
                                        ascore += hprob[h] * (e_hp_val[tid][eh] - e_hp_val[tid][eh_after]);
                                    }
                                }

                                if (ascore > best_act_score) {
                                    second_act_score = best_act_score;
                                    second_act = best_act;
                                    best_act_score = ascore;
                                    best_act = {ca0.code, ca1.code, ca2.code};
                                } else if (ascore > second_act_score) {
                                    second_act_score = ascore;
                                    second_act = {ca0.code, ca1.code, ca2.code};
                                }
                            }
                        }
                    }

                    double total_score = move_score + best_act_score;
                    if (total_score > best_choice.prior_score) {
                        best_choice.prior_score = total_score;
                        best_choice.mv = {m0, m1, m2};
                        best_choice.act = best_act;
                    }
                    if (use_2p_matrix || use_ffa_refiner) {
                        top_my_cmds.push_back({{m0, m1, m2}, best_act, total_score});
                        if (second_act_score > -1e17 && second_act != best_act &&
                            best_act_score - second_act_score < 60.0) {
                            top_my_cmds.push_back({{m0, m1, m2}, second_act, move_score + second_act_score});
                        }
                    }
                }
            }
        }

        // ------------------------------------------------------------------
        // 5A. Layer 4 (T == 2): EXACT 2-PLAYER MATRIX SOLVER + COUNTER COLUMN!
        // ------------------------------------------------------------------
        if (use_2p_matrix && !top_my_cmds.empty()) {
            sort(top_my_cmds.begin(), top_my_cmds.end(), [](const TeamCmd& a, const TeamCmd& b) {
                return a.prior_score > b.prior_score;
            });
            vector<TeamCmd> my_cands;
            my_cands.reserve(28);
            for (const auto& tc : top_my_cmds) {
                bool dup = false;
                for (const auto& ex : my_cands) if (ex == tc) { dup = true; break; }
                if (!dup) my_cands.push_back(tc);
                if (my_cands.size() >= 28) break;
            }
            vector<TeamCmd> en_cands = generate_enemy_2p_cmds(g, units, flags, ground_flag_at, 1 - me);
            // Augment with exact enemy counter-response against our #1 prior command!
            if (!en_cands.empty()) {
                TeamCmd counter = find_enemy_counter_2p(
                    g, units, flags, ground_flag_at, my_cands[0], en_cands[0],
                    min_return_eta, spawning_now, spot_has_home_flag, empty_spots
                );
                bool dup = false;
                for (const auto& ex : en_cands) if (ex == counter) { dup = true; break; }
                if (!dup) en_cands.push_back(counter);
            }

            int M = (int)my_cands.size();
            int E = (int)en_cands.size();
            if (M >= 2 && E >= 1) {
                vector<double> mat(M * E, 0.0);
                for (int i = 0; i < M; ++i) {
                    for (int j = 0; j < E; ++j) {
                        mat[i * E + j] = sim_and_eval_2p(
                            g, units, flags, my_cands[i], en_cands[j],
                            min_return_eta, spawning_now, spot_has_home_flag, empty_spots
                        );
                    }
                }

                vector<double> row_sum(M, 0.0), col_sum(E, 0.0);
                int cur_i = 0;
                for (int it = 0; it < 45; ++it) {
                    for (int j = 0; j < E; ++j) col_sum[j] += mat[cur_i * E + j];
                    int best_j = 0;
                    for (int j = 1; j < E; ++j) {
                        if (col_sum[j] < col_sum[best_j]) best_j = j;
                    }
                    for (int i = 0; i < M; ++i) row_sum[i] += mat[i * E + best_j];
                    cur_i = 0;
                    for (int i = 1; i < M; ++i) {
                        if (row_sum[i] > row_sum[cur_i]) cur_i = i;
                    }
                }

                int best_idx = 0;
                double best_val = -1e18;
                for (int i = 0; i < M; ++i) {
                    double nash_ev = row_sum[i] / 45.0;
                    double worst = 1e18;
                    for (int j = 0; j < E; ++j) worst = min(worst, mat[i * E + j]);
                    double combined = 0.62 * nash_ev + 0.38 * worst + 0.03 * my_cands[i].prior_score;
                    if (combined > best_val) {
                        best_val = combined;
                        best_idx = i;
                    }
                }
                best_choice = my_cands[best_idx];
            }
        }
        // ------------------------------------------------------------------
        // 5B. Layer 4 (T >= 3): EXACT LOCAL FFA SIMULTANEOUS-MOVE REFINER!
        // ------------------------------------------------------------------
        else if (use_ffa_refiner && !top_my_cmds.empty()) {
            sort(top_my_cmds.begin(), top_my_cmds.end(), [](const TeamCmd& a, const TeamCmd& b) {
                return a.prior_score > b.prior_score;
            });
            vector<TeamCmd> my_cands;
            my_cands.reserve(24);
            for (const auto& tc : top_my_cmds) {
                bool dup = false;
                for (const auto& ex : my_cands) if (ex == tc) { dup = true; break; }
                if (!dup) my_cands.push_back(tc);
                if (my_cands.size() >= 24) break;
            }
            vector<LocalScenario> scenarios = build_ffa_scenarios(units, flags, ground_flag_at, local_en_ffa, enemy_move_prob);

            int M = (int)my_cands.size();
            if (M >= 2 && !scenarios.empty()) {
                int best_idx = 0;
                double best_val = -1e18;
                for (int i = 0; i < M; ++i) {
                    double ev = 0.0;
                    double worst = 1e18;
                    for (const auto& sc : scenarios) {
                        double v = sim_and_eval_ffa(
                            g, units, flags, my_cands[i], sc, unit_goal, carrier_field,
                            my_hp_val, e_hp_val, spawning_now, spot_has_home_flag, empty_spots
                        );
                        ev += sc.weight * v;
                        worst = min(worst, v);
                    }
                    double combined = 0.74 * ev + 0.26 * worst + 0.05 * my_cands[i].prior_score;
                    if (combined > best_val) {
                        best_val = combined;
                        best_idx = i;
                    }
                }
                best_choice = my_cands[best_idx];
            }
        }

        for (int i = 0; i < U_CNT; ++i) {
            prev_pos[i] = units[i].alive ? units[i].pos : -1;
        }
        for (int k = 0; k < 3; ++k) {
            const auto& mu = units[my_ids[k]];
            if (mu.alive && mu.flag >= 0) {
                int len = carrier_hist_len[k];
                if (len < 6) {
                    carrier_hist[k][len] = mu.pos;
                    carrier_hist_len[k] = len + 1;
                } else {
                    for (int i = 0; i < 5; ++i) carrier_hist[k][i] = carrier_hist[k][i + 1];
                    carrier_hist[k][5] = mu.pos;
                }
            }
        }

        ostringstream out;
        out << g.turn;
        for (int k = 0; k < 3; ++k) {
            if (!units[my_ids[k]].alive) {
                out << " S -";
            } else {
                out << ' ' << MOVE_CH[best_choice.mv[k]] << ' ';
                int a = best_choice.act[k];
                if (a == -1) out << '-';
                else if (a == -2) out << 'P';
                else if (a == -3) out << 'X';
                else out << a;
            }
        }
        return out.str();
    }
};

int main() {
    ios::sync_with_stdio(false);
    cin.tie(nullptr);
    Game g;
    BotEngine engine;
    while (read_turn(g)) {
        cout << engine.decide(g) << endl;
    }
    return 0;
}
