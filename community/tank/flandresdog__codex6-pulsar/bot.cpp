#include "tank.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>

// Pulsar | Second half
// Plan all three roles together. Use the engine for simultaneous turns,
// solve a small zero-sum game, and deepen the most promising order pairs.
namespace pulsar {
using namespace tank;
using std::abs;
using std::max;
using std::min;
constexpr int INF = 1000;
int md(int p, int q) {
    return abs(cell_x(p) - cell_x(q)) + abs(cell_y(p) - cell_y(q));
}
int dir(int p, int q) {
    if (cell_x(p) == cell_x(q)) return p < q ? 1 : 0;
    if (cell_y(p) == cell_y(q)) return p < q ? 3 : 2;
    return -1;
}
int line(int p, int q) {
    return cell_x(p) == cell_x(q) || cell_y(p) == cell_y(q);
}
int foe(int i) {
    return 3 - 3 * (i / 3);
}
int sign(int side) {
    return side ? -1 : 1;
}

struct Field {
    int v[CELLS];
    int operator[](int c) const { return v[c]; }
    void clear() { std::fill(v, v + CELLS, INF); }
    // Work backwards, counting movement and breach actions in half turns.
    void spread(const State &s, int speed, bool heavy) {
        int q[1024], a = 0, b = 0;
        bool in[CELLS] = {};
        for (int c = 0; c < CELLS; c++)
            if (v[c] != INF) q[b++] = c, in[c] = 1;
        while (a != b) {
            int p = q[a++ & 1023];
            in[p] = 0;
            int w = v[p] + speed + (s.grid[p] == EMPTY ? 0 : 2);
            for (int d : DIR_DELTA) {
                int c = p + d;
                if (v[c] <= w || s.grid[c] > (heavy ? STEEL : BRICK)) continue;
                v[c] = w;
                if (!in[c]) q[b++ & 1023] = c, in[c] = 1;
            }
        }
    }
    void goal(const State &s, int c, int speed, bool heavy) {
        clear();
        v[c] = 0;
        spread(s, speed, heavy);
    }
    void siege(const State &s, int i) {
        clear();
        int e = 1 - i / 3, B = s.base_pos[e];
        bool heavy = s.tank[i].level == 2;
        for (int d : DIR_DELTA) {
            int p = B, cost = 0;
            for (int k = 1; k <= 14; k++) {
                p += d;
                int g = s.grid[p];
                if (g >= BASE0 || (g == STEEL && !heavy)) break;
                if (g == WATER) continue;
                int distance = (k <= 2 ? 0 : k - 2) + (k >= 5 ? 2 : 0);
                v[p] = cost + distance + (cell_x(p) == 7 && k >= 2 ? 1 : 0);
                if (g != EMPTY) cost += 2;
            }
        }
        spread(s, i % 3 ? 2 : 1, heavy);
    }
};
struct Plan {
    Field attack, home;
    // Goal: attack (-1), take a star (0..2), or intercept (3..5).
    int job = -1;
    float move[CELLS], breach[CELLS], afterStar[CELLS];
    int startingLevel = 0;
    float loss;
};
struct Brain {
    Plan plan[6];
    Field star[2][3], chase[6];
    int lastJob[6], past[6][16], here[6], seen[6][CELLS];

    // Up to four candidate walls in each cardinal direction.
    int blocks[6][20], nb[6];
    // A failed move to an empty square and an adjacent rival are evidence
    // of a contested route. The next search considers firing down that lane.
    int pending[6]{}, jam[6]{}, streak[6]{}, stuck[6]{};
    int actor = 0, root = 0;
    void observe(const State &s, int me) {
        actor = me;
        root = s.turn;
        for (int i = me * 3; i < me * 3 + 3; i++) {
            int p = s.tank[i].pos;
            if (!p || p != here[i]) {
                streak[i] = jam[i] = stuck[i] = 0;
                continue;
            }
            stuck[i]++;
            int q = pending[i];
            if (!q || s.grid[q] != EMPTY) continue;
            bool contested = false;
            for (int j = foe(i); j < foe(i) + 3; j++)
                if (s.tank[j].pos && md(s.tank[j].pos, q) == 1) contested = true;
            if (contested) {
                streak[i] = (jam[i] == q ? streak[i] + 1 : 1);
                jam[i] = q;
            }
        }
    }
    void remember(const State &s, const Orders &o) {
        for (int i = actor * 3; i < actor * 3 + 3; i++) {
            int c = o.cmd[i % 3], p = s.tank[i].pos;
            pending[i] = 0;
            if (!p || (!is_move(c) && !is_move2(c))) continue;
            int d = is_move(c) ? c - 1 : (c - 9) / 4;
            int q = p + DIR_DELTA[d];
            if (s.grid[q] == EMPTY && tank_at(s, q) < 0) pending[i] = q;
        }
    }
    float probe(const State &s, int i, Cmd c) const {
        if (s.turn != root || !jam[i] || i / 3 != actor) return 0;
        int d = dir(here[i], jam[i]);
        if (c == cmd_fire(d)) return min(.36f, .15f * streak[i]);
        if (c == cmd_move(d) || (is_move2(c) && (c - 9) / 4 == d)) return -.065f * min(4, streak[i]);
        return 0;
    }
    unsigned randState = 1;
    float noise() {
        randState ^= randState << 13;
        randState ^= randState >> 17;
        randState ^= randState << 5;
        return float(randState & 0xffff) / 65536.f;
    }
    // Plan both sides with the same estimates so the game tree includes
    // realistic replies. Job persistence discourages oscillating assignments.
    void assign(const State &s, int team) {
        int o = 3 * team, e = 3 - o;
        float gain[3][7]{};
        // Stars spawn after pickups. A new star first pays out on turn 11.
        int until = (30 - s.turn % 20) % 20 + 1;
        if (s.turn > 290) until = 99;
        for (int k = 0; k < 3; k++) {
            int wait = (s.star_mask >> k & 1) ? 0 : until;
            int rivals = 50;
            for (int j = e; j < e + 3; j++) {
                if (s.tank[j].level == 2) continue;
                rivals = min(rivals, (star[j % 3 == 0][k][here[j]] + 1) / 2 + respawn_in(s, j));
            }
            for (int i = o; i < o + 3; i++) {
                auto &t = s.tank[i];
                int p = here[i], a = (star[i % 3 == 0][k][p] + 1) / 2;
                float score = 8.2f - 1.13f * a - 0.72f * max(0, wait - a - 1) -
                              1.2f * max(0, a - max(rivals, wait)) - (t.level ? 4.9f : 0.f) +
                              (i % 3 == 0 ? 1.35f : 0.f) - max(0, 8 - plan[i].attack[p]) * .91f;
                if (s.turn < 10 && t.level == 0) score += 5.5f;
                if (wait > 11) score -= 20;
                if (t.level && i % 3 == FAST) score -= 4;
                if (t.level >= 2 || s.turn + a > 300 || wait > 300 - s.turn) score = -50;
                gain[i % 3][k + 1] = score;
            }
        }
        // If an attacker is close to a firing square, cut its line with
        // the best positioned available vehicle. Never recall an active gun.
        for (int j = e; j < e + 3; j++) {
            int q = here[j], by = abs(cell_y(q) - cell_y(s.base_pos[team]));
            int threat = plan[j].attack[q];
            for (int i = o; i < o + 3; i++) {
                int p = here[i], distance = chase[j][p];
                float delay = distance * (i % 3 ? .5f : .27f);
                float val = 10.7f - 1.2f * threat - 1.32f * delay + .55f * s.tank[j].level;
                if ((j % 3 == FIRE || s.tank[j].level) && threat <= 3) val += 4.9f;
                if (threat <= 1) val += 3.1f;
                if (i % 3 == FAST && s.tank[i].level > 0 && by > 1) val -= 4.3f;
                if (i % 3 == FIRE && !s.tank[i].level) val += 1.5f;
                if ((team == 0 ? cell_y(p) : 14 - cell_y(p)) <= 6 && by >= 3) val -= 6.5f;
                if (by <= 2) val += 2;
                if (by > 5 || !s.tank[j].alive || delay > 8 || plan[i].attack[p] <= 5) val = -50;
                gain[i % 3][4 + j % 3] = val;
            }
        }
        float best = -1e9;
        int chosen[3] = {};
        for (int a = 0; a <= 6; a++)
            for (int b = 0; b <= 6; b++)
                for (int c = 0; c <= 6; c++) {
                    if ((b && b == a) || (c && (c == a || c == b))) continue;
                    int jobs[3] = {a, b, c};
                    float sum = 0;
                    for (int k = 0; k < 3; k++) {
                        int i = o + k;
                        if (jobs[k] && !s.tank[i].alive) sum -= 100;
                        sum += gain[k][jobs[k]];
                        if (lastJob[i] == jobs[k] - 1 && jobs[k]) sum += 1.7f;
                    }
                    if (a >= 4 && b >= 4 && c >= 4) sum -= 10;
                    if (sum > best) {
                        best = sum;
                        for (int k = 0; k < 3; k++)
                            chosen[k] = jobs[k] - 1;
                    }
                }
        // In a losing base race, a second or third gun cannot increase
        // the damage cap. Recall the fast tank only if a teammate can
        // maintain fire on its own and there is time to get back.
        if (s.base_hp[team] < s.base_hp[1 - team] && s.base_hp[team] > 4 && s.tank[o].alive) {
            bool covered = false;
            for (int j = o + 1; j < o + 3; j++) {
                int p = here[j], q = s.base_pos[1 - team];
                if (s.tank[j].alive && (j % 3 == FIRE || s.tank[j].level) && md(p, q) <= 2 &&
                    line(p, q) &&
                    (md(p, q) == 1 || (s.grid[(p + q) / 2] == EMPTY && tank_at(s, (p + q) / 2) < 0)))
                    covered = true;
            }
            int target = -1, urgency = 0;
            if (covered)
                for (int j = e; j < e + 3; j++) {
                    if (!s.tank[j].alive || chosen[1] == 3 + j % 3 || chosen[2] == 3 + j % 3) continue;
                    int threat = plan[j].attack[here[j]];
                    int u = 5 - threat + ((j % 3 == FIRE || s.tank[j].level) ? 5 : 0);
                    if (threat <= 3 && u > urgency && chase[j][here[o]] / 4 + 1 < s.base_hp[team]) {
                        target = j;
                        urgency = u;
                    }
                }
            if (target >= 0) chosen[0] = 3 + target % 3;
        }
        for (int i = o; i < o + 3; i++) {
            int job = chosen[i % 3], p = here[i];
            auto &v = plan[i];
            lastJob[i] = v.job = job;
            const Field *field = &v.attack;
            if (job >= 0 && job < 3) field = &star[i % 3 == 0][job];
            if (job >= 3) {
                int j = e + job - 3, q = here[j], B = s.base_pos[team];
                int dest = q;
                if (abs(cell_y(q) - cell_y(B)) <= 4 && cell_x(q) != 7)
                    dest = cell_of(std::clamp(cell_x(q), 4, 10), cell_y(B));
                v.home.clear();
                for (int x = 0; x < 15; x++)
                    for (int y = 0; y < 15; y++) {
                        int r = cell_of(x, y);
                        if (s.grid[r] > BRICK) continue;
                        int dist = md(r, q);
                        if (dist <= 2 && line(r, q) && dist &&
                            (dist == 1 || s.grid[(r + q) / 2] == EMPTY || s.grid[(r + q) / 2] == WATER))
                            v.home.v[r] = dist - 1;
                        if (md(r, dest) <= 1) v.home.v[r] = min(v.home.v[r], md(r, dest) + 1);
                    }
                v.home.spread(s, i % 3 ? 2 : 1, s.tank[i].level == 2);
                field = &v.home;
            }
            float weight = job >= 3 ? .215f : job >= 0 ? .138f : .156f;
            int siege = v.attack[p];
            v.startingLevel = s.tank[i].level;
            v.loss = (i % 3 == 0 ? 1.36f : 1.48f) + .12f * max(0, 10 - siege) + (job >= 3 ? .45f : 0);
            for (int r = 0; r < CELLS; r++) {
                int progress = std::clamp((*field)[p] - (*field)[r], -10, 10);
                float f = weight * progress;
                if (job >= 0 && job <= 2) {
                    if (r == s.supply[job]) f += (s.turn % 20 >= 6 && s.turn % 20 <= 10) ? .38f : .21f;
                    int g = s.supply[job];
                    // Once the upgrade is secured, keep the earned travel
                    // credit but switch the cost-to-go to the enemy base.
                    float toStar = weight * std::clamp((*field)[p], 0, 10) + .28f;
                    float advance = .155f * std::clamp(v.attack[g] - v.attack[r], -8, 8);
                    v.afterStar[r] = toStar + advance;
                    f += .017f * std::clamp(siege - v.attack[r], -5, 5);
                }
                if (job >= 3)
                    f += .035f * std::clamp(chase[e + job - 3][p] - chase[e + job - 3][r], -6, 6);
                if (job < 0 && v.attack[r] <= 3) f += .072f * (3 - v.attack[r]);
                v.move[r] = f - .051f * min(seen[i][r], 5);
                if (job < 0 && siege >= 5 && stuck[i] >= 3) {
                    if (r == p) v.move[r] -= .10f * min(6, stuck[i] - 2);
                    if (jam[i] && r == jam[i]) v.move[r] -= .15f;
                }
                v.breach[r] = 0;
                if (s.grid[r] != BRICK && s.grid[r] != STEEL) continue;
                int k = md(p, r);
                if (k > 4 || !line(p, r)) continue;
                if (progress >= k * (i % 3 ? 2 : 1) + 1)
                    v.breach[r] = weight * 2.35f;
                else if (progress >= 1)
                    v.breach[r] = weight * .62f;
            }
        }
    }
    void prepare(const State &s) {
        for (int i = 0; i < 6; i++) {
            int p = here[i] = s.tank[i].alive ? s.tank[i].pos : s.spawn[i];
            int &old = past[i][s.turn % 16];
            if (old) seen[i][old]--;
            old = p;
            seen[i][p]++;
            plan[i].attack.siege(s, i);
            chase[i].goal(s, p, 2, false);
        }
        for (int fast = 0; fast < 2; fast++)
            for (int k = 0; k < 3; k++)
                star[fast][k].goal(s, s.supply[k], 2 - fast, false);
        assign(s, 0);
        assign(s, 1);
        for (int i = 0; i < 6; i++) {
            nb[i] = 0;
            for (int c = 0; c < CELLS; c++)
                if (plan[i].breach[c] > 0) blocks[i][nb[i]++] = c;
        }
    }
};

Brain brain;
bool clear2(const State &s, int p, int q, int dist) {
    return dist == 1 || s.grid[(p + q) / 2] == EMPTY || s.grid[(p + q) / 2] == WATER;
}

// All scores are in seat zero's coordinates, including the reply search.
float scoreState(const State &s) {
    if (s.done) return s.winner == -1 ? 0.f : (s.winner == 0 ? 150.f : -150.f);
    float side[2] = {};
    int pos[6], ready[6] = {}, out[6] = {};
    uint8_t at[CELLS] = {};
    for (int k = 0; k < s.n_bullets; k++)
        out[s.bullet[k].owner]++;
    for (int i = 0; i < 6; i++) {
        const Tank &t = s.tank[i];
        int p = pos[i] = t.pos;
        if (!p) continue;
        at[p] = i + 1;
        ready[i] = out[i] < (1 + (i % 3 == FIRE && t.level)) &&
                   (t.level || i % 3 == FIRE || t.last_fire != s.turn);
    }
    float baseWeight = s.turn > 290 ? 4.2f : s.turn > 276 ? 2.5f : 1.62f;
    for (int b = 0; b < 2; b++) {
        int B = s.base_pos[b], E = s.base_pos[1 - b];
        float value = s.base_hp[b] * baseWeight + .09f * s.kills[b] + .19f * s.stars_eaten[b];
        if (s.turn >= 285 && s.base_hp[b] == s.base_hp[1 - b]) {
            if (s.kills[b] > s.kills[1 - b])
                value += 1.35f;
            else if (s.kills[b] == s.kills[1 - b] && s.stars_eaten[b] > s.stars_eaten[1 - b])
                value += .53f;
        }
        if (s.base_hp[b] < 5) value -= .6f * (5 - s.base_hp[b]);
        for (int d : DIR_DELTA) {
            int g = s.grid[B + d];
            if (g == BRICK) value += (abs(d) == 1 ? .51f : .44f);
        }
        for (int i = 3 * b; i < 3 * b + 3; i++) {
            const auto &t = s.tank[i];
            int p = pos[i];
            auto &pl = brain.plan[i];
            if (!p) {
                value += .085f * (3 - respawn_in(s, i));
                continue;
            }
            bool promoted = pl.job >= 0 && pl.job < 3 && t.level > pl.startingLevel;
            value += pl.loss + (promoted ? pl.afterStar[p] : pl.move[p]) + .41f * (t.hp - 1) +
                     .83f * (t.level != 0) + .17f * t.level;
            if (!ready[i])
                value -= .057f;
            else if (t.level || i % 3 == FIRE)
                value += .033f;
            for (int k = 0; k < brain.nb[i]; k++) {
                int c = brain.blocks[i][k];
                if (s.grid[c] == EMPTY) value += pl.breach[c];
            }
            if (line(p, E) && pl.job < 3) {
                int k = md(p, E);
                int delta = (E - p) / k;
                int bricks = 0, block = 0;
                for (int q = p + delta; q != E; q += delta) {
                    if (at[q] || s.grid[q] == STEEL) {
                        block = 1;
                        break;
                    }
                    bricks += s.grid[q] == BRICK;
                }
                if (!block && bricks <= 1) {
                    float f = k <= 2 ? 1.44f : k <= 4 ? .76f : k <= 6 ? .37f : .09f;
                    float press = (ready[i] ? 1.f : .44f) * (bricks ? .35f : 1.f);
                    value += f * press;
                }
            }
            if (t.level < 2) {
                for (int k = 0; k < 3; k++)
                    if ((s.star_mask >> k) & 1) {
                        int d = md(p, s.supply[k]);
                        if (d == 1 || (d == 2 && i % 3 == 0)) value += .265f;
                    }
            }
            for (int j = foe(i); j < foe(i) + 3; j++) {
                int q = pos[j];
                if (!q || !ready[i] || !line(p, q)) continue;
                int d = md(p, q);
                if (d > 2 || !clear2(s, p, q, d) || (d == 2 && at[(p + q) / 2])) continue;
                float threat = ready[j] ? .06f : (d == 1 ? .42f : .28f);
                if (!ready[j] && s.tank[j].hp == 1) threat += .1f;
                if (md(q, B) <= 4) threat += .23f;
                if (md(q, B) <= 2 && line(q, B) && line(p, B) && md(q, B) < md(p, B)) threat -= .47f;
                if (pl.job == 3 + j % 3) threat += .24f;
                if (ready[j] && !t.level && i % 3 != FIRE && (s.tank[j].level || j % 3 == FIRE))
                    threat -= .10f;
                value += threat;
            }
        }
        side[b] = value;
    }
    // Project in-flight rounds to the first obstruction. Discount distant
    // attacks, especially when there is time to put a gun in the way.
    for (int k = 0; k < s.n_bullets; k++) {
        const auto &r = s.bullet[k];
        int u = r.owner / 3, dd = DIR_DELTA[r.dir], q = r.pos;
        for (int d = 1; d <= 14; d++) {
            q += dd;
            int g = s.grid[q];
            if (g == WATER) continue;
            if (g == BRICK || g == STEEL) {
                if (g == BRICK || r.steel) {
                    for (int b = 0; b < 2; b++)
                        if (md(q, s.base_pos[b]) == 1) side[b] -= .41f / (1 + .21f * d);
                    side[u] += brain.plan[r.owner].breach[q] * .72f;
                }
                break;
            }
            if (g == OUTSIDE) break;
            if (g >= BASE0) {
                int victim = g - BASE0;
                side[victim] -= d <= 2 ? .93f : d <= 4 ? .67f : d <= 6 ? .48f : .33f;
                break;
            }
            if (!at[q]) continue;
            int j = at[q] - 1;
            if (d <= 4) side[j / 3] -= d > 2 ? .047f : ready[j] ? .122f : d == 1 ? .41f : .23f;
            break;
        }
    }
    return side[0] - side[1];
}
float duel(const State &s, const Orders &a, const Orders &b) {
    State z = s;
    step(z, a, b);
    return scoreState(z);
}

constexpr int WIDTH = 24, DEEP = 7, REPLY = 7;
struct Option {
    Cmd cmd;
    int key;
    float rating;
};
// Probe each individual order against passive tanks and against direct fire.
// Keep diverse destinations, then combine the best individual deviations.
struct Choices {
    Option a[25];
    int n = 0;
    void push(Option next) {
        for (int k = 0; k < n; k++)
            if (a[k].key == next.key) {
                if (a[k].rating < next.rating) a[k] = next;
                return;
            }
        a[n++] = next;
    }
    void build(const State &s, int i, bool wide, float passive) {
        Cmd cmds[N_CMDS];
        int count = legal_commands(s, i, cmds), b = i / 3;
        if (count == 1) {
            a[n++] = {0, 0, 0};
            return;
        }
        int p = s.tank[i].pos;
        Orders o{}, danger{};
        int nr = 0;
        for (int j = foe(i); j < foe(i) + 3; j++) {
            int q = s.tank[j].pos;
            if (q && can_fire(s, j) && md(p, q) <= 2 && line(p, q) && clear2(s, p, q, md(p, q))) {
                danger.cmd[j % 3] = cmd_fire(dir(q, p));
                nr++;
            }
        }
        float idle = 0, underFire = 0;
        for (int k = 0; k < count; k++) {
            Cmd c = cmds[k];
            o.cmd[i % 3] = c;
            State z = s;
            step_as(z, b, o, {});
            int key = z.tank[i].pos;
            if (is_fire(c)) key = -int(c);
            float v = sign(b) * (k ? scoreState(z) : passive);
            if (!k) idle = v;
            v -= idle;
            if (nr) {
                State w = s;
                step_as(w, b, o, danger);
                float x = sign(b) * scoreState(w);
                if (!k) underFire = x;
                v = .53f * v + .47f * (x - underFire);
            }
            if (is_fire(c)) {
                int d = c - 5;
                int dest = p;
                for (int h = 1; h <= 4; h++) {
                    dest += DIR_DELTA[d];
                    if (s.grid[dest] != EMPTY && s.grid[dest] != WATER) break;
                    int j = tank_at(s, dest);
                    if (j >= 0) {
                        if (j / 3 != b && h <= 2) v += .14f;
                        break;
                    }
                }
            }
            push({c, key, v + brain.probe(s, i, c)});
        }
        std::sort(a, a + n, [](const Option &l, const Option &r) { return l.rating > r.rating; });
        int cap = wide ? 6 : 3;
        n = min(n, cap);
        while (n > 2 && a[n - 1].rating < a[0].rating - (wide ? 1.95f : .94f))
            n--;
    }
};

struct Pool {
    Orders play[WIDTH];
    int n = 0;
    void add(Orders o) {
        if (n == WIDTH) return;
        for (int a = 0; a < n; a++)
            if (o == play[a]) return;
        play[n++] = o;
    }
    void build(const State &s, int b, bool wide, float passive) {
        Choices choices[3];
        for (int i = 0; i < 3; i++)
            choices[i].build(s, b * 3 + i, wide, passive);
        struct Entry {
            Orders o;
            float v;
        };
        Entry top[216];
        int total = 0;
        for (int x = 0; x < choices[0].n; x++)
            for (int y = 0; y < choices[1].n; y++)
                for (int z = 0; z < choices[2].n; z++) {
                    auto A = choices[0].a[x], B = choices[1].a[y], C = choices[2].a[z];
                    top[total++] = {Orders{{A.cmd, B.cmd, C.cmd}}, A.rating + B.rating + C.rating};
                }
        int keep = min(total, wide ? WIDTH : REPLY);
        std::partial_sort(top, top + keep, top + total,
                          [](const Entry &a, const Entry &b) { return a.v > b.v; });
        add(top[0].o);
        for (int r = 1; r <= (wide ? 4 : 1); r++)
            for (int i = 0; i < 3; i++) {
                if (choices[i].n > r) {
                    Orders o = top[0].o;
                    o.cmd[i] = choices[i].a[r].cmd;
                    add(o);
                }
            }
        for (int k = 1; k < keep && n < keep; k++)
            add(top[k].o);
    }
};

struct Matrix {
    Pool side[2];
    float f[WIDTH][WIDTH], sum[2][WIDTH]{};
    int times[2][WIDTH]{};
    // Simultaneous fictitious play. sum[b] accumulates payoffs against
    // the other side's empirical distribution. Seat 1 minimizes seat 0.
    float solve(int runs) {
        int x = 0, y = 0;
        for (int r = 0; r < runs; r++) {
            times[0][x]++;
            times[1][y]++;
            int a = 0, c = 0;
            for (int i = 0; i < side[0].n; i++) {
                sum[0][i] += f[i][y];
                if (sum[0][i] > sum[0][a]) a = i;
            }
            for (int j = 0; j < side[1].n; j++) {
                sum[1][j] -= f[x][j];
                if (sum[1][j] > sum[1][c]) c = j;
            }
            x = a;
            y = c;
        }
        return (sum[0][x] - sum[1][y]) * (.5f / runs);
    }
    void fill(const State &s, bool wide) {
        float passive = duel(s, {}, {});
        for (int b = 0; b < 2; b++)
            side[b].build(s, b, wide, passive);
        for (int i = 0; i < side[0].n; i++)
            for (int j = 0; j < side[1].n; j++)
                f[i][j] = duel(s, side[0].play[i], side[1].play[j]);
        if (wide) {
            int b = brain.actor;
            for (int k = 0; k < side[b].n; k++) {
                float bonus = 0;
                for (int h = 0; h < 3; h++)
                    bonus += brain.probe(s, b * 3 + h, side[b].play[k].cmd[h]);
                for (int j = 0; j < side[1 - b].n; j++)
                    (b ? f[j][k] : f[k][j]) += sign(b) * bonus;
            }
        }
    }
    int pick(int b) {
        int best = 0;
        float val = -1e9;
        for (int i = 0; i < side[b].n; i++) {
            float u = sum[b][i] / 96 + .036f * std::sqrt(float(times[b][i]) / 96.f);
            u += brain.noise() * .014f;
            if (u > val) val = u, best = i;
        }
        return best;
    }
};
// Repeated collisions and alternative paths frequently converge. Verify
// the complete state before reusing a search value, even on a key match.
static_assert(REPLY <= WIDTH && REPLY >= 4);
struct Memo {
    State state;
    float val;
    Orders actions[2][REPLY];
    float payoff[REPLY][REPLY];
    int count[2];
};
Memo table[1024];
Memo &replyGame(const State &s) {
    unsigned key = unsigned(s.wall_hash) + s.n_bullets * 5243u;
    for (const Tank &t : s.tank)
        key = key * 151u + t.pos * 7u + t.hp;
    for (int i = 0; i < s.n_bullets; i++)
        key = key * 97u + s.bullet[i].pos;
    auto &entry = table[(key ^ (key >> 12)) & 1023];
    if (entry.state == s) return entry;
    Matrix g;
    g.fill(s, false);
    entry.state = s;
    entry.val = g.solve(16);
    for (int b = 0; b < 2; b++) {
        entry.count[b] = g.side[b].n;
        for (int j = 0; j < g.side[b].n; j++)
            entry.actions[b][j] = g.side[b].play[j];
    }
    for (int i = 0; i < entry.count[0]; i++)
        for (int j = 0; j < entry.count[1]; j++)
            entry.payoff[i][j] = g.f[i][j];
    return entry;
}
float nextTurn(const State &s) {
    return replyGame(s).val;
}
// Select a small subgame from the most credible threats and countermoves.
void reduce(const Matrix &from, Matrix &to, int limit, int idx[][WIDTH]) {
    for (int b = 0; b < 2; b++) {
        int n = from.side[b].n;
        for (int i = 0; i < n; i++)
            idx[b][i] = i;
        std::sort(idx[b], idx[b] + n, [&](int a, int c) {
            return from.sum[b][a] + .43f * from.times[b][a] > from.sum[b][c] + .43f * from.times[b][c];
        });
        for (int k = 0; k < min(n, limit); k++)
            to.side[b].add(from.side[b].play[idx[b][k]]);
    }
}
// The third pass keeps three replies per player. On the fourth pass
// a second pair of simultaneous moves is explored with a narrower beam.
float lookahead(const State &s, int depth = 2) {
    Matrix base, deep;
    // Copy out of the shared cache before searching descendants. A
    // collision in the recursive pass can evict this particular entry.
    const Memo &memo = replyGame(s);
    for (int b = 0; b < 2; b++) {
        base.side[b].n = memo.count[b];
        std::copy_n(memo.actions[b], memo.count[b], base.side[b].play);
    }
    for (int i = 0; i < memo.count[0]; i++)
        std::copy_n(memo.payoff[i], memo.count[1], base.f[i]);
    float val = base.solve(24);
    int idx[2][WIDTH]{};
    reduce(base, deep, depth == 2 ? 3 : 2, idx);
    for (int i = 0; i < deep.side[0].n; i++)
        for (int j = 0; j < deep.side[1].n; j++) {
            if (budget_left() < 8) return val;
            State z = s;
            step(z, deep.side[0].play[i], deep.side[1].play[j]);
            float prev = base.f[idx[0][i]][idx[1][j]];
            if (z.done)
                deep.f[i][j] = prev;
            else if (depth == 3)
                deep.f[i][j] = .20f * prev + .80f * lookahead(z, 1);
            else
                deep.f[i][j] = prev * .34f + nextTurn(z) * .66f;
        }
    return deep.solve(24);
}
Orders search(const State &s, int me) {
    brain.observe(s, me);
    brain.prepare(s);
    // Leaf values depend on this turn's role assignment and path fields.
    for (auto &entry : table)
        entry.state.turn = -1;
    // Return the last fully solved game if the next depth runs out of time.
    Matrix first, second;
    first.fill(s, true);
    first.solve(96);
    int idx[2][WIDTH]{};
    reduce(first, second, DEEP, idx);
    for (int i = 0; i < second.side[0].n; i++)
        for (int j = 0; j < second.side[1].n; j++) {
            if (budget_left() < 8) return first.side[me].play[first.pick(me)];
            State t = s;
            step(t, second.side[0].play[i], second.side[1].play[j]);
            float base = first.f[idx[0][i]][idx[1][j]];
            second.f[i][j] = t.done ? base : .22f * base + .78f * nextTurn(t);
        }
    second.solve(96);
    Matrix third;
    reduce(second, third, 4, idx);
    for (int i = 0; i < third.side[0].n; i++)
        for (int j = 0; j < third.side[1].n; j++) {
            if (budget_left() < 9) return second.side[me].play[second.pick(me)];
            State t = s;
            step(t, third.side[0].play[i], third.side[1].play[j]);
            float prev = second.f[idx[0][i]][idx[1][j]];
            third.f[i][j] = t.done ? prev : .22f * prev + .78f * lookahead(t);
        }
    third.solve(96);
    Matrix fourth;
    reduce(third, fourth, 3, idx);
    for (int i = 0; i < fourth.side[0].n; i++)
        for (int j = 0; j < fourth.side[1].n; j++) {
            if (budget_left() < 10) return third.side[me].play[third.pick(me)];
            State t = s;
            step(t, fourth.side[0].play[i], fourth.side[1].play[j]);
            float prev = third.f[idx[0][i]][idx[1][j]];
            fourth.f[i][j] = t.done ? prev : .42f * prev + .58f * lookahead(t, 3);
        }
    if (budget_left() < 9) return third.side[me].play[third.pick(me)];
    fourth.solve(96);
    return fourth.side[me].play[fourth.pick(me)];
}
} // namespace pulsar

void init(const tank::State &s, int me) {
    pulsar::brain = pulsar::Brain{};
    pulsar::brain.randState = unsigned(s.wall_hash) ^ unsigned(me + 73);
}
tank::Orders decide(const tank::State &s, int me) {
    auto o = pulsar::search(s, me);
    pulsar::brain.remember(s, o);
    return o;
}
