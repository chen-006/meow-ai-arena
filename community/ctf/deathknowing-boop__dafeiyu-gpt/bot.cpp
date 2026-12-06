#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iostream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>
using namespace std;

struct Unit { int id, team, x, y, hp, flag, respawn_at; };      // 阵亡时 x = y = -1
struct Flag { int id; string status; int x, y, holder, return_at; };
struct Event { string type; vector<int> args; };                // 各类事件的字段见 RULES.md

struct Game {
    // 开局信息（INIT 块）
    int teams = 0, me = 0, size = 0, turns = 0, hp = 0, damage = 0, respawn = 0, flag_return = 0, flag_cooldown = 0;
    vector<string> map;                  // map[y][x]：'#' 墙，'.' 空地
    vector<pair<int, int>> bases;        // 各阵营基地中心，基地是以它为中心的 3×3
    vector<pair<int, int>> spots;        // 全部旗点
    // 每回合更新（TURN 块）
    int turn = 0;
    vector<int> score;
    vector<Unit> units;
    vector<Flag> flags;
    vector<Event> events;                // 上一回合发生的事件
};

// 读一个块。读到 INIT 时继续读到 TURN 块结束。返回 false 表示输入结束。
bool read_turn(Game& g) {
    string w;
    while (cin >> w) {
        if (w == "INIT") {
            cin >> g.teams >> g.me >> g.size >> g.turns >> g.hp >> g.damage >> g.respawn >> g.flag_return >> g.flag_cooldown;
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
            for (auto& u : g.units) { string tag; cin >> tag >> u.id >> u.team >> u.x >> u.y >> u.hp >> u.flag >> u.respawn_at; }
        } else if (w == "FLAGS") {
            int k; cin >> k; g.flags.resize(k);
            for (auto& f : g.flags) { string tag; cin >> tag >> f.id >> f.status >> f.x >> f.y >> f.holder >> f.return_at; }
        } else if (w == "EVENTS") {
            int k; cin >> k; g.events.assign(k, {});
            string line; getline(cin, line);
            for (auto& e : g.events) {
                getline(cin, line);
                istringstream in(line);
                string tag; in >> tag >> e.type;
                for (int v; in >> v;) e.args.push_back(v);
            }
        } else if (w == "END") {
            return true;
        }
    }
    return false;
}

class Bot {
    static constexpr int MaxUnits = 45, MaxCells = 2401, Far = 125, Samples = 24, Models = 7;
    static constexpr int Idle = 0, Pickup = 1, Hunt = 2, Intercept = 3, Escort = 4, Return = 5, Screen = 6;
    static constexpr int NoAction = -1, Take = -2, Drop = -3;
    static constexpr char moves[] = "SUDLR";

    struct Goal {
        int kind = Idle, key = -1, cell = -1;
        float value = -1000.f;
    };
    struct Forecast {
        array<float, 5> probability{};
        array<array<float, 5>, Models> model{};
        int aim = -1;
        int context = -1;
        bool clear = false;
    };
    struct Choice {
        float value = -1e9f;
        array<int, 3> move{}, action{NoAction, NoAction, NoAction};
    };
    struct Case {
        array<int, MaxUnits> want{}, end{}, outside{};
        array<bool, MaxUnits> block{};
        array<float, 3> pickup{}, handoff{};
        array<uint64_t, 3> hit{};
    };

    int width = 0, cells = 0, count = 0, first = 0, center = 0;
    int relayFrom = -1, relayCell = -1;
    vector<uint8_t> distance, sight;
    vector<array<int, 5>> step;
    vector<int> xs, ys, field, spots;
    vector<vector<int>> spawn, home;
    array<int, MaxUnits> pos{}, hp{}, team{}, flag{}, last{}, older{}, lastHit{};
    array<int, 3> previousCarry{-1, -1, -1}, bestHaul{}, carryDelay{};
    array<int, MaxUnits> lastHitTurn{};
    array<bool, MaxUnits> previouslyArmed{}, previouslyImmune{};
    array<float, 15> predictiveShots{}, predictiveChances{}, predictiveRate{};
    array<int, MaxUnits> enemyIntent{};
    array<bool, MaxUnits> immune{}, active{};
    array<float, MaxUnits> threatValue{};
    array<float, MaxUnits> lossValue{};
    array<int, MaxCells> owner{}, ground{};
    array<float, MaxCells> surprise{};
    array<vector<int>, MaxUnits> nearby{};
    array<vector<array<int, 28>>, MaxUnits> routes{};
    vector<int> opponents, local;
    array<Goal, 3> goal{}, previousGoal{};
    array<array<float, 5>, 3> returnStep{};
    array<array<float, 5>, 3> positional{};
    array<Forecast, MaxUnits> forecast{};
    array<array<array<float, Models>, 3>, 15> modelQuality{};
    array<array<int, MaxUnits>, Samples> scenario{};
    array<array<float, MaxUnits>, Samples> attackNoise{};
    array<array<bool, MaxUnits>, Samples> aimedShot{};
    array<int, MaxCells> marked{};
    int stamp = 0, sampleCount = 12;
    const Game* game = nullptr;

    int point(int x, int y) const { return y * width + x; }
    int dist(int from, int to) const {
        return from < 0 || to < 0 ? Far : distance[from * cells + to];
    }
    int taxi(int from, int to) const { return abs(xs[from] - xs[to]) + abs(ys[from] - ys[to]); }
    bool range(int from, int to) const { return sight[from * cells + to]; }
    int life(int health) const { return (health + game->damage - 1) / game->damage; }
    int remaining() const { return game->turns - game->turn + 1; }
    bool mine(int id) const { return id >= first && id < first + 3; }
    float denial(int enemy) const {
        const int gap = game->score[team[enemy]] - game->score[game->me];
        const float urgency = remaining() <= 32 && gap >= -2 && gap <= 1 ? 1.28f : 1.f;
        return (game->teams == 2 ? 17.f : 5.f) * urgency * threatValue[enemy];
    }

    static uint32_t hash(uint32_t value) {
        value ^= value >> 16;
        value *= 0x7feb352dU;
        value ^= value >> 15;
        value *= 0x846ca68bU;
        return value ^ (value >> 16);
    }
    static float random(uint32_t value) { return float(hash(value) >> 8) * (1.f / 16777216.f); }

    void initialize(const Game& g) {
        width = g.size;
        cells = width * width;
        center = point(width / 2, width / 2);
        count = g.teams * 3;
        first = g.me * 3;
        step.resize(cells);
        xs.resize(cells);
        ys.resize(cells);
        last.fill(-1);
        older.fill(-1);
        lastHit.fill(-1);
        auto open = [&](int x, int y) {
            return x >= 0 && y >= 0 && x < width && y < width && g.map[y][x] != '#';
        };
        constexpr array<int, 5> dx{0, 0, 0, -1, 1}, dy{0, -1, 1, 0, 0};
        for (int cell = 0; cell < cells; ++cell) {
            xs[cell] = cell % width;
            ys[cell] = cell / width;
            step[cell].fill(cell);
            if (!open(xs[cell], ys[cell])) continue;
            field.push_back(cell);
            for (int move = 1; move < 5; ++move) {
                const int x = xs[cell] + dx[move], y = ys[cell] + dy[move];
                if (open(x, y)) step[cell][move] = point(x, y);
            }
        }
        distance.assign(cells * cells, Far);
        sight.assign(cells * cells, 0);
        array<int, MaxCells> queue{};
        for (int from : field) {
            auto* row = distance.data() + from * cells;
            row[from] = 0;
            queue[0] = from;
            for (int head = 0, tail = 1; head < tail; ++head) {
                const int cell = queue[head], nextDistance = row[cell] + 1;
                for (int move = 1; move < 5; ++move) {
                    const int next = step[cell][move];
                    if (row[next] != Far) continue;
                    row[next] = nextDistance;
                    queue[tail++] = next;
                }
            }
            for (int offY = -2; offY <= 2; ++offY) for (int offX = -2; offX <= 2; ++offX) {
                const int length = abs(offX) + abs(offY), x = xs[from], y = ys[from];
                if (length == 0 || length > 2 || !open(x + offX, y + offY)) continue;
                if (length == 2) {
                    if (offX == 0 || offY == 0) {
                        if (!open(x + offX / 2, y + offY / 2)) continue;
                    } else if (!open(x + offX, y) && !open(x, y + offY)) continue;
                }
                sight[from * cells + point(x + offX, y + offY)] = 1;
            }
        }
        spawn.resize(g.teams);
        home.assign(g.teams, vector<int>(cells, Far));
        for (int faction = 0; faction < g.teams; ++faction) {
            const auto [x, y] = g.bases[faction];
            for (int offY = -1; offY <= 1; ++offY) for (int offX = -1; offX <= 1; ++offX) {
                if (open(x + offX, y + offY)) spawn[faction].push_back(point(x + offX, y + offY));
            }
            stable_sort(spawn[faction].begin(), spawn[faction].end(), [&](int left, int right) {
                return pair(taxi(left, center), abs(xs[left] - x) + 2 * abs(ys[left] - y)) <
                       pair(taxi(right, center), abs(xs[right] - x) + 2 * abs(ys[right] - y));
            });
            for (int cell : field) for (int base : spawn[faction]) {
                home[faction][cell] = min(home[faction][cell], dist(cell, base));
            }
        }
        for (const auto& [x, y] : g.spots) spots.push_back(point(x, y));
    }

    void load(const Game& g) {
        owner.fill(-1);
        ground.fill(-1);
        surprise.fill(0.f);
        immune.fill(false);
        relayFrom = relayCell = -1;
        opponents.clear();
        local.clear();
        for (const Unit& unit : g.units) {
            const int id = unit.id;
            pos[id] = unit.x >= 0 ? point(unit.x, unit.y) : -1;
            hp[id] = unit.hp;
            flag[id] = unit.flag;
            team[id] = unit.team;
            if (pos[id] >= 0) owner[pos[id]] = id;
        }
        for (const Unit& unit : g.units) {
            const int id = unit.id;
            if (pos[id] < 0 && unit.respawn_at >= 0 && unit.respawn_at <= g.turn) {
                for (int cell : spawn[unit.team]) if (owner[cell] < 0) {
                    pos[id] = cell;
                    owner[cell] = id;
                    hp[id] = g.hp;
                    immune[id] = true;
                    break;
                }
            }
            active[id] = pos[id] >= 0;
            if (active[id] && !mine(id)) opponents.push_back(id);
        }
        int due = 0;
        for (const Flag& f : g.flags) {
            if (f.return_at >= 0 && f.return_at <= g.turn) {
                ++due;
            } else if (f.x >= 0 && f.y >= 0) {
                const int cell = point(f.x, f.y);
                if (ground[cell] < 0) ground[cell] = f.id;
            }
        }
        if (due > 0) {
            int vacant = 0;
            for (int cell : spots) vacant += ground[cell] < 0;
            for (int cell : spots) if (ground[cell] < 0) surprise[cell] = min(1.f, float(due) / max(1, vacant));
        }
        for (const Event& event : g.events) {
            if (event.type == "attack") {
                lastHit[event.args[0]] = event.args[1];
                lastHitTurn[event.args[0]] = g.turn;
            }
            if (event.type == "death") lastHit[event.args[0]] = -1;
            if (event.type == "drop" && mine(event.args[0]) && active[event.args[0]]) {
                relayFrom = event.args[0];
                relayCell = pos[relayFrom];
            }
        }
        for (int id = 0; id < count; ++id) {
            if (g.turn - lastHitTurn[id] > 7) lastHit[id] = -1;
            routes[id].clear();
            nearby[id].clear();
            if (!active[id]) continue;
            if (!mine(id)) {
                for (int slot = 0; slot < 3; ++slot) {
                    if (active[first + slot] && taxi(pos[id], pos[first + slot]) <= 6) {
                        local.push_back(id);
                        break;
                    }
                }
                threatValue[id] = 1.f;
                if (g.teams > 2) {
                    int rival = g.score[team[id]] - g.score[g.me];
                    threatValue[id] = (g.teams <= 4 ? .82f : .66f) + .04f * clamp(rival, -3, 4);
                }
            }
            for (int other = 0; other < count; ++other) {
                if (active[other] && team[other] != team[id] && !immune[other] && taxi(pos[id], pos[other]) <= 4) {
                    nearby[id].push_back(other);
                }
            }
        }
    }

    void learnAttack() {
        auto landed = pos;
        array<int, MaxUnits> hit;
        hit.fill(-1);
        for (const Event& event : game->events) {
            if (event.type == "death") landed[event.args[0]] = point(event.args[1], event.args[2]);
            if (event.type == "attack") hit[event.args[0]] = event.args[1];
        }
        for (int faction = 0; faction < game->teams; ++faction) {
            predictiveShots[faction] *= .992f;
            predictiveChances[faction] *= .992f;
        }
        for (int id = 0; id < count; ++id) {
            if (mine(id) || !previouslyArmed[id] || landed[id] < 0 || flag[id] >= 0) continue;
            const int from = landed[id], faction = team[id], target = hit[id];
            const bool predictive = target >= 0 && last[target] >= 0 && !range(from, last[target]);
            if (predictive) {
                predictiveShots[faction] += 1.f;
                predictiveChances[faction] += 1.f;
                continue;
            }
            if (target >= 0) continue;
            bool stationary = false, opportunity = false;
            for (int other = 0; other < count; ++other) {
                if (team[other] == faction || last[other] < 0 || landed[other] < 0 || previouslyImmune[other]) continue;
                stationary |= range(from, last[other]);
                opportunity |= range(from, landed[other]);
            }
            if (opportunity && !stationary) predictiveChances[faction] += .85f;
        }
        for (int faction = 0; faction < game->teams; ++faction) {
            predictiveRate[faction] = clamp((2.6f + predictiveShots[faction]) / (5.f + predictiveChances[faction]), .12f, .91f);
        }
    }

    void forecastRoutes() {
        for (int id : opponents) {
            if (flag[id] < 0) continue;
            for (int variant = 0; variant < 4; ++variant) {
                array<int, 28> path{};
                int cell = pos[id];
                path[0] = cell;
                for (int time = 1; time < int(path.size()); ++time) {
                    if (home[team[id]][cell] == 0) {
                        path[time] = cell;
                        continue;
                    }
                    float best = -1e9f;
                    int next = cell;
                    for (int move = 1; move < 5; ++move) {
                        const int dest = step[cell][move];
                        if (home[team[id]][dest] >= home[team[id]][cell]) continue;
                        float preference = 0.f;
                        if (variant == 0) preference = move >= 3 ? .4f : 0.f;
                        if (variant == 1) preference = move <= 2 ? .4f : 0.f;
                        if (variant >= 2) {
                            preference = .3f * random(131U * dest + 709U * variant + id * 31U);
                            for (int other = first; other < first + 3; ++other) {
                                if (active[other] && flag[other] < 0) preference -= .17f * max(0, 5 - dist(pos[other], dest));
                            }
                        }
                        if (owner[dest] >= 0 && time == 1) preference -= .55f;
                        if (preference > best) {
                            best = preference;
                            next = dest;
                        }
                    }
                    path[time] = cell = next;
                }
                routes[id].push_back(path);
            }
        }
    }

    void planReturn(int slot) {
        const int id = first + slot, from = pos[id];
        const auto& base = home[game->me];
        auto& result = returnStep[slot];
        const int haul = base[from], health = life(hp[id]);
        const int horizon = min({7, remaining(), haul + 3});
        vector<pair<int, float>> pursuers;
        for (int enemy : opponents) {
            const int gap = dist(from, pos[enemy]);
            if (flag[enemy] >= 0 || gap > 2 * horizon + 2) continue;
            if (base[pos[enemy]] >= haul + 2 && gap > 4) continue;
            float chase = gap <= 4 ? 1.f : gap <= 8 ? .64f : .38f;
            if (game->teams > 2 && lastHit[enemy] != id && base[pos[enemy]] < haul && gap >= 5) {
                chase *= .84f;
                if (enemyIntent[enemy] >= 0 && dist(pos[enemy], enemyIntent[enemy]) + 3 < gap) chase *= .75f;
            }
            if (lastHit[enemy] == id) chase *= 1.2f;
            if (last[enemy] >= 0 && last[id] >= 0 && gap > 4 &&
                dist(pos[enemy], last[id]) > dist(last[enemy], last[id])) chase *= .72f;
            pursuers.emplace_back(enemy, chase);
        }
        if (pursuers.empty() || horizon < 2) {
            for (int dir = 0; dir < 5; ++dir) result[dir] = float(haul - base[step[from][dir]]);
            return;
        }

        array<float, MaxCells> next{}, current{};
        array<int, 128> reachable{};
        int reachableCount = 0;
        for (int y = max(1, ys[from] - horizon); y <= min(width - 2, ys[from] + horizon); ++y) {
            const int span = horizon - abs(y - ys[from]);
            for (int x = max(1, xs[from] - span); x <= min(width - 2, xs[from] + span); ++x) {
                const int cell = point(x, y);
                if (dist(from, cell) <= horizon) reachable[reachableCount++] = cell;
            }
        }
        for (int tick = horizon; tick >= 1; --tick) {
            for (int index = 0; index < reachableCount; ++index) {
                const int cell = reachable[index];
                if (dist(from, cell) > tick) continue;
                float risk = 0.f;
                for (const auto& [enemy, chase] : pursuers) {
                    const int gap = dist(pos[enemy], cell), edge = tick + 2 - gap;
                    if (edge < 0) continue;
                    float exposure = edge == 0 ? .56f : edge == 1 ? .90f : 1.10f;
                    if (gap == 0 && tick == 1) exposure += 1.05f;
                    if (tick <= 3 && immune[enemy]) exposure *= tick == 1 ? 0.f : .85f;
                    for (int ally = first; ally < first + 3; ++ally) {
                        if (ally == id || !active[ally] || flag[ally] >= 0) continue;
                        if (dist(pos[ally], pos[enemy]) <= min(5, tick + 2) && dist(pos[ally], cell) <= tick + 3) {
                            exposure *= life(hp[enemy]) == 1 ? .57f : .77f;
                        }
                    }
                    risk += chase * exposure;
                }
                float multiplier = (health == 1 ? 1.96f : health == 2 ? 1.57f : 1.30f) * (1.f - .10f * (tick - 1));
                if (base[cell] <= health - 1 && pursuers.size() <= 2) multiplier *= .72f;
                float future = float(base[cell]);
                if (tick < horizon && base[cell] > 0) {
                    future = 1000.f;
                    for (int dest : step[cell]) {
                        const float cost = base[dest] < base[cell] ? .94f : dest == cell ? 1.13f : 1.25f;
                        future = min(future, cost + next[dest]);
                    }
                }
                if (base[cell] > remaining() - tick) future += 9.f;
                current[cell] = future + multiplier * min(risk, float(health) + .7f) * (tick == 1 ? .43f : 1.f);
            }
            if (tick > 1) swap(current, next);
        }
        for (int dir = 0; dir < 5; ++dir) result[dir] = clamp(current[from] - current[step[from][dir]], -5.f, 5.f);
    }

    Goal interception(int id, int enemy) const {
        Goal result{Intercept, enemy, pos[enemy], -100.f};
        const int from = pos[id], length = home[team[enemy]][pos[enemy]], durability = life(hp[enemy]);
        if (length > remaining() + 5 || dist(from, pos[enemy]) > length + 7) return result;
        const auto& base = home[game->me];
        const auto& paths = routes[enemy];
        for (int tick = 1; tick <= min({length, remaining(), 26}); ++tick) {
            for (const auto& path : paths) {
                int carrier = path[tick];
                int bestCell = -1;
                float cost = 1e9f;
                for (int offsetY = -2; offsetY <= 2; ++offsetY) for (int offsetX = -2; offsetX <= 2; ++offsetX) {
                    if (abs(offsetY) + abs(offsetX) > 2) continue;
                    const int x = xs[carrier] + offsetX, y = ys[carrier] + offsetY;
                    if (x <= 0 || y <= 0 || x >= width - 1 || y >= width - 1) continue;
                    const int cell = point(x, y), walk = dist(from, cell);
                    if (walk > tick + 2 || (cell != carrier && !range(cell, carrier))) continue;
                    float value = .39f * walk + .08f * base[cell];
                    if (cell == carrier) value += walk <= tick ? -.45f : .65f;
                    if (owner[cell] >= 0 && owner[cell] != id && walk <= 1) value += .45f;
                    if (value < cost) {
                        cost = value;
                        bestCell = cell;
                    }
                }
                if (bestCell < 0) continue;
                int covered = 0;
                for (const auto& other : paths) {
                    covered += dist(bestCell, other[tick]) <= 2;
                }
                const int walk = dist(from, bestCell), safety = length - tick;
                float value = 13.0f - .68f * tick - .28f * walk - .22f * base[bestCell];
                value += .65f * covered + .65f * (3 - durability);
                if (walk > tick) value -= 2.8f * (walk - tick);
                if (safety < durability - 1) value -= 2.1f * (durability - 1 - safety);
                if (game->teams == 2) value += 1.35f;
                if (value > result.value) result = {Intercept, enemy, bestCell, value};
            }
        }
        return result;
    }

    void planGoals() {
        const auto& g = *game;
        const auto& base = home[g.me];
        const bool crowded = g.teams >= 5;
        const bool protectSpots = crowded && g.teams <= 6;
        const int territory = base[spots[g.me]];
        float nextReturns = 0.f;
        int vacantSpots = 0;
        for (int cell : spots) vacantSpots += ground[cell] < 0;
        for (const Flag& f : g.flags) {
            if (f.return_at >= g.turn) nextReturns += max(0.f, 1.f - .19f * (f.return_at - g.turn));
        }
        vector<int> spotRace(spots.size(), Far);
        for (int idx = 0; idx < int(spots.size()); ++idx) {
            for (int enemy : opponents) if (flag[enemy] < 0) {
                spotRace[idx] = min(spotRace[idx], dist(pos[enemy], spots[idx]));
            }
        }
        array<vector<Goal>, 3> options;
        for (int slot = 0; slot < 3; ++slot) {
            const int id = first + slot, from = pos[id];
            auto& list = options[slot];
            if (!active[id]) {
                list.push_back({Idle, -1, -1, 0.f});
                continue;
            }
            if (flag[id] >= 0) {
                if (previousCarry[slot] != flag[id]) {
                    bestHaul[slot] = base[from];
                    carryDelay[slot] = 0;
                } else if (base[from] < bestHaul[slot]) {
                    bestHaul[slot] = base[from];
                    carryDelay[slot] = max(0, carryDelay[slot] - 2);
                } else {
                    carryDelay[slot] = min(12, carryDelay[slot] + 1);
                }
                planReturn(slot);
                list.push_back({Return, flag[id], spawn[g.me][0], 0.f});
                continue;
            }
            for (const Flag& f : g.flags) {
                if (f.x < 0 || (f.return_at >= 0 && f.return_at <= g.turn)) continue;
                const int cell = point(f.x, f.y), walk = dist(from, cell), haul = base[cell];
                if (walk + haul > remaining() + 1 || (f.return_at >= 0 && walk > f.return_at - g.turn)) continue;
                int foe = Far, pursuer = -1, near = 0, friends = 0, partner = Far;
                float lane = 0.f;
                for (int enemy : opponents) if (flag[enemy] < 0) {
                    const int arrive = dist(pos[enemy], cell);
                    int estimate = arrive;
                    if (crowded && arrive >= 3 && enemyIntent[enemy] != cell) {
                        estimate += 1;
                        if (dist(pos[enemy], enemyIntent[enemy]) + 2 < arrive) estimate += 1;
                        if (last[enemy] >= 0 && dist(last[enemy], cell) < arrive) estimate += 1;
                    }
                    if (estimate < foe) {
                        foe = estimate;
                        pursuer = enemy;
                    }
                    near += arrive <= min(5, walk + 2);
                    if (crowded && base[pos[enemy]] < haul - 1 && arrive <= walk + 6) {
                        const int offLane = arrive + base[pos[enemy]] - haul;
                        lane += .30f * max(0, 5 - offLane) * max(.1f, 1.f - .08f * arrive);
                    }
                }
                for (int ally = first; ally < first + 3; ++ally) {
                    if (ally == id || !active[ally] || flag[ally] >= 0) continue;
                    const int arrive = dist(pos[ally], cell);
                    partner = min(partner, arrive);
                    friends += arrive <= min(6, walk + 3);
                }
                float value = 19.8f - .79f * walk - (g.teams <= 3 ? .42f : .59f) * haul;
                value += .26f * clamp(foe - walk, -9, 5);
                value -= .85f * max(0, near - friends - 1);
                if (foe <= walk + 2 && g.teams > 2) value -= 1.02f * min(near, 4);
                if (crowded) {
                    value -= min(5.2f, lane);
                    value += 1.25f * clamp(float(territory + 4 - haul) / 4.f, -1.6f, 1.7f);
                    if (foe <= 1 && walk > 3 && friends == 0) value -= 1.35f;
                    if (foe >= walk + 3 && near == 0 && lane < 1.3f) value += 1.5f + .30f * min(5, foe - walk - 3);
                    if (protectSpots && haul > territory + 1) {
                        value -= .46f * clamp(walk - foe - 1, 0, 7);
                    }
                    if (protectSpots && lane > 1.5f && haul > territory + 5 && friends == 0) {
                        value -= min(1.34f, .16f * (haul - territory - 3));
                    }
                    if (protectSpots && previousGoal[slot].kind == Idle && previousGoal[slot].cell == spots[g.me] &&
                        dist(from, spots[g.me]) <= 2 && walk > 3 && foe < walk + 2) value -= .87f;
                }
                if (haul <= 2) value += 1.4f;
                if (f.status == "dropped") value += .4f;
                if (near > 0 && haul > 2) {
                    const float durability = g.teams > 3 ? 1.33f : 1.04f;
                    value -= durability * (3 - life(hp[id])) * (walk <= foe + 2 ? 1.f : .55f);
                }
                if (cell == relayCell && dist(from, cell) <= 1) value += id == relayFrom ? -7.f : 3.2f;
                list.push_back({Pickup, f.id, cell, value});
                if (pursuer >= 0 && partner <= min(10, walk + 3) && foe <= min(10, walk + 3)) {
                    int screen = cell;
                    float best = -1e9f;
                    for (int offY = -2; offY <= 2; ++offY) for (int offX = -2; offX <= 2; ++offX) {
                        const int length = abs(offX) + abs(offY);
                        if (length < 1 || length > 2) continue;
                        const int x = xs[cell] + offX, y = ys[cell] + offY;
                        if (x <= 0 || x >= width - 1 || y <= 0 || y >= width - 1) continue;
                        const int dest = point(x, y);
                        if (!range(cell, dest) || dist(from, dest) > walk + 1) continue;
                        const int enemyGap = dist(pos[pursuer], dest);
                        float preference = -.74f * abs(enemyGap - max(2, foe - 1)) - .48f * dist(from, dest);
                        preference += .35f * (haul - base[dest]);
                        if (owner[dest] >= 0 && owner[dest] != id) preference -= .65f;
                        if (preference > best) {
                            best = preference;
                            screen = dest;
                        }
                    }
                    if (screen != cell) {
                        const float adjustment = -.65f * (dist(from, screen) - walk) - .57f * max(0, partner - walk);
                        list.push_back({Screen, f.id, screen, value - 2.7f + adjustment});
                    }
                }
            }
            for (int enemy : opponents) {
                if (flag[enemy] >= 0) {
                    Goal cut = interception(id, enemy);
                    if (crowded) {
                        cut.value -= .27f * max(0, base[cut.cell] - territory) + 1.7f;
                        if (g.score[team[enemy]] > g.score[g.me]) cut.value += .55f;
                        if (remaining() < 36 && abs(g.score[team[enemy]] - g.score[g.me]) <= 1) cut.value += 1.3f;
                    }
                    if (cut.value > -15.f) list.push_back(cut);
                    continue;
                }
                const int walk = dist(from, pos[enemy]), towardHome = base[pos[enemy]];
                if (walk > (g.teams == 2 ? 18 : 8)) continue;
                float interest = 0.f;
                for (const Flag& f : g.flags) if (f.x >= 0) {
                    const int cell = point(f.x, f.y);
                    interest = max(interest, 2.4f - .55f * dist(pos[enemy], cell) - .10f * base[cell]);
                }
                if (crowded && interest <= .3f && towardHome > 2) continue;
                float value = (g.teams == 2 ? 9.5f : crowded ? 1.4f : 4.0f) - .72f * max(0, walk - 2) + interest;
                value += .75f * (3 - life(hp[enemy]));
                if (towardHome <= 3) value += 1.6f;
                if (g.teams == 2) {
                    float balance = .46f * (life(hp[id]) - life(hp[enemy]));
                    for (int ally = first; ally < first + 3; ++ally) {
                        if (ally == id || !active[ally] || flag[ally] >= 0) continue;
                        const int gap = dist(pos[ally], pos[enemy]);
                        balance += .23f * max(0, 6 - gap) * (.55f + .15f * life(hp[ally]));
                    }
                    for (int support : opponents) {
                        if (support == enemy || flag[support] >= 0) continue;
                        const int gap = dist(pos[support], pos[enemy]);
                        balance -= .24f * max(0, 6 - gap) * (.55f + .15f * life(hp[support]));
                    }
                    value += clamp(balance, -2.2f, 1.8f);
                }
                list.push_back({Hunt, enemy, pos[enemy], value});
            }
            for (int ally = first; ally < first + 3; ++ally) {
                if (!active[ally] || flag[ally] < 0 || dist(from, pos[ally]) > 14) continue;
                int enemyId = -1, screen = -1;
                float danger = -1.f;
                int runner = pos[ally];
                for (int enemy : opponents) if (flag[enemy] < 0) {
                    const int gap = dist(pos[enemy], runner);
                    const bool onPath = base[pos[enemy]] < base[runner];
                    const bool closing = last[enemy] >= 0 && last[ally] >= 0 &&
                        dist(pos[enemy], runner) <= dist(last[enemy], last[ally]) && last[enemy] != pos[enemy];
                    const float risk = 9.8f - 1.25f * gap + 1.4f * onPath - .34f * dist(from, pos[enemy]) +
                        (lastHit[enemy] == ally ? 1.35f : closing ? .65f : 0.f);
                    if (risk > danger) {
                        enemyId = enemy;
                        danger = risk;
                        screen = pos[enemy];
                        float bestApproach = -1e9f;
                        for (int dir = 1; dir < 5; ++dir) {
                            const int lane = step[runner][dir];
                            if (base[lane] >= base[runner]) continue;
                            for (int reply = 0; reply < 5; ++reply) {
                                const int cell = step[pos[enemy]][reply];
                                if (cell == lane) continue;
                                const float approach = -.85f * dist(cell, lane) - .56f * dist(from, cell) +
                                    (range(lane, cell) ? .25f : 0.f);
                                if (approach > bestApproach) {
                                    bestApproach = approach;
                                    screen = cell;
                                }
                            }
                        }
                    }
                }
                if (enemyId >= 0) {
                    const int distanceToScreen = dist(from, screen);
                    float value = (crowded ? 8.f : 10.1f) + danger - .71f * max(0, distanceToScreen - 2) + .72f * (3 - life(hp[ally]));
                    if (crowded && distanceToScreen >= 5 && dist(runner, pos[enemyId]) <= 3) value -= 3.f;
                    if (distanceToScreen <= 3 && dist(runner, pos[enemyId]) <= 5 && base[runner] >= 3) value += 1.8f;
                    if (base[runner] <= 2 && dist(runner, pos[enemyId]) >= 4) value -= 5.f;
                    list.push_back({Escort, enemyId, screen, value});
                }
            }
            for (int idx = 0; idx < int(spots.size()); ++idx) {
                const int cell = spots[idx], walk = dist(from, cell), haul = base[cell];
                const int foe = spotRace[idx];
                const float reserve = crowded ? .48f : .40f;
                float value = (crowded ? 9.0f : 8.1f) - reserve * haul - .63f * walk + .18f * clamp(foe - walk, -7, 4);
                value += 3.5f * surprise[cell];
                if (g.teams <= 4 && ground[cell] < 0 && walk + haul < remaining()) {
                    float refresh = 0.f;
                    for (const Flag& f : g.flags) {
                        const int wait = f.return_at - g.turn;
                        if (wait < 0 || wait > 6 || walk > wait + 1) continue;
                        refresh += (1.f - .12f * wait) * (foe >= walk ? 1.f : .60f);
                    }
                    value += (g.teams == 2 ? 4.5f : 10.f) * min(1.4f, refresh) / max(1, vacantSpots);
                }
                if (crowded && ground[cell] < 0) {
                    value += .63f * min(2.f, nextReturns) * max(0.f, 1.f - .20f * walk);
                    value += .66f * clamp(float(territory + 3 - haul) / 4.f, -2.f, 1.4f);
                }
                if (protectSpots && ground[cell] < 0) {
                    if (cell == spots[g.me] && walk <= 5) value += .95f;
                    for (int other = 0; other < int(spots.size()); ++other) {
                        if (idx == other || ground[spots[other]] >= 0) continue;
                        const int gap = dist(cell, spots[other]);
                        if (gap < 7 && spotRace[other] >= gap - 1) {
                            value += .17f * (7 - gap) * max(0.f, 1.f - .13f * walk);
                        }
                    }
                }
                if (ground[cell] >= 0) value -= 1.8f;
                if (cell == spots[g.me]) value += crowded ? 1.45f : .65f;
                if (remaining() < haul + walk) value -= 7.f;
                list.push_back({Idle, idx, cell, value});
            }
            for (Goal& candidate : list) {
                if (candidate.kind == previousGoal[slot].kind && candidate.key == previousGoal[slot].key) candidate.value += .38f;
            }
            if (list.size() > 12) {
                partial_sort(list.begin(), list.begin() + 12, list.end(), [](const Goal& left, const Goal& right) {
                    return left.value > right.value;
                });
                list.resize(12);
            }
        }
        array<array<array<float, 12>, 12>, 3> joint{};
        constexpr array<pair<int, int>, 3> pairs{{{0, 1}, {0, 2}, {1, 2}}};
        for (int pairIndex = 0; pairIndex < 3; ++pairIndex) {
            const auto [left, right] = pairs[pairIndex];
            for (int leftIdx = 0; leftIdx < int(options[left].size()); ++leftIdx) {
                for (int rightIdx = 0; rightIdx < int(options[right].size()); ++rightIdx) {
                    const Goal& a = options[left][leftIdx];
                    const Goal& b = options[right][rightIdx];
                    if (a.cell < 0 || b.cell < 0 || a.kind == Return || b.kind == Return) continue;
                    float value = 0.f;
                    if (a.kind == Pickup && b.kind == Pickup && a.key == b.key) {
                        int threat = 0;
                        const int ours = min(dist(pos[first + left], a.cell), dist(pos[first + right], a.cell));
                        for (int enemy : opponents) if (flag[enemy] < 0 && dist(pos[enemy], a.cell) <= min(8, ours + 2)) ++threat;
                        value -= threat == 0 ? 10.5f : g.teams == 2 ? 2.1f : threat == 1 ? 3.5f : 4.8f;
                    }
                    if (a.kind == Idle && b.kind == Idle && a.key == b.key) value -= 5.5f;
                    if (a.key == b.key && ((a.kind == Pickup && b.kind == Screen) || (a.kind == Screen && b.kind == Pickup))) {
                        value += g.teams == 2 ? 4.4f : 3.5f;
                    }
                    if (a.kind == Screen && b.kind == Screen && a.key == b.key) value -= g.teams == 2 ? 1.8f : 4.6f;
                    if (crowded && a.kind == Escort && b.kind == Escort && a.key == b.key && life(hp[a.key]) <= 2) value -= 2.0f;
                    if (a.kind == Intercept && b.kind == Intercept && a.key == b.key) {
                        value += life(hp[a.key]) >= 2 ? 1.0f : -4.3f;
                    }
                    if (g.teams == 2) {
                        value += .18f * max(0, 10 - dist(a.cell, b.cell));
                        if ((a.kind == Hunt || a.kind == Escort) && a.key == b.key && (b.kind == Hunt || b.kind == Escort)) value += .6f;
                    } else if (a.kind == Hunt && b.kind == Hunt && a.key == b.key) {
                        value -= 1.8f;
                    }
                    joint[pairIndex][leftIdx][rightIdx] = value;
                }
            }
        }
        float best = -1e9f;
        for (int one = 0; one < int(options[0].size()); ++one) {
            for (int two = 0; two < int(options[1].size()); ++two) {
                for (int three = 0; three < int(options[2].size()); ++three) {
                    const array<Goal, 3> allocation{options[0][one], options[1][two], options[2][three]};
                    float value = allocation[0].value + allocation[1].value + allocation[2].value +
                        joint[0][one][two] + joint[1][one][three] + joint[2][two][three];
                    for (const Goal& task : allocation) if (task.kind == Screen) {
                        bool needed = false;
                        for (const Goal& other : allocation) needed |= other.kind == Pickup && other.key == task.key;
                        if (!needed) value -= 8.f;
                    }
                    if (value > best) {
                        best = value;
                        goal = allocation;
                    }
                }
            }
        }
    }

    int enemyGoal(int id) const {
        const int from = pos[id], faction = team[id];
        int dest = spots[faction];
        float best = 1.0f - .62f * dist(from, dest);
        for (const Flag& f : game->flags) if (f.x >= 0 && (f.return_at < 0 || f.return_at > game->turn)) {
            const int cell = point(f.x, f.y);
            const float value = 13.f - .8f * dist(from, cell) - .27f * home[faction][cell];
            if (value > best) {
                best = value;
                dest = cell;
            }
        }
        for (int other = 0; other < count; ++other) {
            if (!active[other] || team[other] == faction) continue;
            const int walk = dist(from, pos[other]);
            float value = (game->teams == 2 ? 7.7f : 4.5f) - .79f * walk;
            if (flag[other] >= 0) value += 6.f + .5f * (3 - life(hp[other]));
            if (home[faction][pos[other]] <= 3) value += 1.4f;
            if (value > best) {
                best = value;
                dest = pos[other];
            }
        }
        return dest;
    }

    void learn() {
        for (int id : opponents) {
            const auto& prior = forecast[id];
            if (prior.context < 0 || last[id] < 0 || immune[id]) continue;
            if (pos[id] == last[id] && !prior.clear) continue;
            int used = -1;
            for (int dir = 0; dir < 5; ++dir) {
                if (step[last[id]][dir] == pos[id]) {
                    used = dir;
                    break;
                }
            }
            if (used < 0) continue;
            auto& quality = modelQuality[team[id]][prior.context];
            const float confidence = pos[id] == last[id] ? .10f : .21f;
            for (int model = 0; model < Models; ++model) {
                const float evidence = log(.09f + prior.model[model][used]) - log(.09f + prior.probability[used]);
                quality[model] = clamp(.969f * quality[model] + confidence * evidence, -3.0f, 2.2f);
            }
        }
    }

    void predict() {
        learn();
        constexpr array<array<float, Models>, 3> priors{{
            {{.75f, -.25f, -.25f, -.95f, -.70f, -.10f, -.85f}},
            {{.80f, -1.10f, -1.10f, .06f, -.32f, -.78f, -.48f}},
            {{.75f, -.11f, -.11f, -1.10f, -.10f, -.70f, -.95f}}}};
        for (int id : opponents) {
            const int from = pos[id], faction = team[id];
            const int aim = enemyIntent[id];
            Forecast& pred = forecast[id];
            pred.aim = aim;
            pred.context = flag[id] >= 0 ? 2 : nearby[id].empty() ? 0 : 1;
            pred.clear = true;
            for (int other = 0; other < count; ++other) {
                if (other != id && active[other] && taxi(from, pos[other]) <= 2) pred.clear = false;
            }
            int pursuit = aim;
            if (flag[id] < 0) {
                float best = -1.8f;
                for (int other = 0; other < count; ++other) {
                    if (!active[other] || team[other] == faction || immune[other]) continue;
                    const int gap = dist(from, pos[other]);
                    const float value = -gap + (flag[other] >= 0 ? 6.7f : 1.6f) +
                        .47f * (3 - life(hp[other])) + (lastHit[id] == other ? .65f : 0.f);
                    if (value <= best) continue;
                    best = value;
                    pursuit = pos[other];
                    if (flag[other] < 0) continue;
                    int lead = pursuit;
                    for (int tick = 0; tick < min(4, max(1, gap - 1)); ++tick) {
                        int next = lead;
                        for (int dest : step[lead]) {
                            if (home[team[other]][dest] >= home[team[other]][lead]) continue;
                            if (next == lead || dist(from, dest) < dist(from, next)) next = dest;
                        }
                        if (next == lead) break;
                        lead = next;
                    }
                    if (dist(from, lead) <= gap + 1) pursuit = lead;
                }
            }
            for (int move = 0; move < 5; ++move) {
                const int dest = step[from][move];
                if (move && dest == from) {
                    for (auto& model : pred.model) model[move] = -100.f;
                    continue;
                }
                float value = 0.f, progress = 0.f, shooting = 0.f, risk = 0.f, momentum = 0.f;
                if (flag[id] >= 0) {
                    progress = float(home[faction][from] - home[faction][dest]);
                    value = 1.94f * progress;
                    if (home[faction][dest] == 0) value += 3.2f;
                    for (int other : nearby[id]) if (flag[other] < 0) {
                        value += .43f * (min(4, dist(dest, pos[other])) - min(4, dist(from, pos[other])));
                        if (range(dest, pos[other])) value -= .33f;
                        risk += .43f * max(0, 4 - dist(dest, pos[other]));
                    }
                } else {
                    progress = float(dist(from, aim) - dist(dest, aim));
                    value = 1.59f * progress;
                    if (ground[dest] >= 0) value += .9f;
                    if (move == 0 && dest == aim) value += .65f;
                    for (int other : nearby[id]) {
                        int ways = 0, attacks = 0;
                        for (int reply = 0; reply < 5; ++reply) {
                            const int target = step[pos[other]][reply];
                            if (reply && target == pos[other]) continue;
                            ++ways;
                            attacks += range(dest, target);
                        }
                        const float coverage = float(attacks) / ways;
                        const float targetValue = 1.40f + .40f * (3 - life(hp[other])) + (flag[other] >= 0 ? 1.f : 0.f);
                        shooting = max(shooting, targetValue * coverage);
                        if (flag[other] < 0) risk += coverage;
                    }
                    value += shooting - (life(hp[id]) == 1 ? .80f : .28f) * max(0.f, risk - .5f);
                }
                float occupancy = 0.f;
                if (dest != from && owner[dest] >= 0) occupancy = team[owner[dest]] == faction ? .32f : .9f;
                if (last[id] >= 0 && last[id] != from) {
                    if (dest - from == from - last[id]) momentum = flag[id] >= 0 ? .57f : .34f;
                    if (dest == last[id]) momentum = -.25f;
                } else if (move == 0 && older[id] == from) {
                    momentum = .25f;
                }
                value += momentum - occupancy;
                if (move == 0 && dest != aim) value -= .38f;
                const float occupyFlag = flag[id] < 0 && ground[dest] >= 0 ? 1.25f : 0.f;
                const float arriveHome = flag[id] >= 0 && home[faction][dest] == 0 ? 3.2f : 0.f;
                const float direct = 2.45f * progress + occupyFlag + arriveHome - .48f * occupancy;
                pred.model[0][move] = value;
                pred.model[1][move] = direct + (move >= 3 && progress > 0.f ? 2.4f : 0.f);
                pred.model[2][move] = direct + (move > 0 && move <= 2 && progress > 0.f ? 2.4f : 0.f);
                pred.model[3][move] = value + 1.6f * shooting - .67f * progress + .18f * risk;
                pred.model[4][move] = value - (life(hp[id]) <= 2 ? 1.25f : .83f) * risk - .68f * progress;
                pred.model[5][move] = .63f * value + 3.8f * momentum - .30f * occupancy;
                pred.model[6][move] = flag[id] < 0 ? 2.50f * (dist(from, pursuit) - dist(dest, pursuit)) +
                    1.2f * shooting + arriveHome + .60f * momentum - occupancy : value + 1.24f * progress - .77f * risk;
            }
            const float temperature = flag[id] >= 0 ? .82f : .96f;
            float sum = 0.f;
            pred.probability.fill(0.f);
            for (int model = 0; model < Models; ++model) {
                auto& policy = pred.model[model];
                const float peak = *max_element(policy.begin(), policy.end());
                float total = 0.f;
                for (float& value : policy) {
                    value = exp((value - peak) / temperature);
                    total += value;
                }
                const float trust = exp(priors[pred.context][model] + modelQuality[faction][pred.context][model]);
                for (int move = 0; move < 5; ++move) {
                    policy[move] /= total;
                    pred.probability[move] += trust * policy[move];
                }
                sum += trust;
            }
            for (float& value : pred.probability) value /= sum;
        }
        for (int sample = 0; sample < sampleCount; ++sample) {
            for (int id : opponents) {
                const auto& pred = forecast[id];
                const unsigned seed = unsigned(game->turn) * 16381U + unsigned(id) * 7069U;
                int move = 0;
                if (sample == 0) {
                    for (int dir = 1; dir < 5; ++dir) if (pred.probability[dir] > pred.probability[move]) move = dir;
                } else {
                    const int buckets = sampleCount - 1;
                    const int perm = ((sample - 1) * (1 + hash(seed + 271U) % (buckets - 1)) + hash(seed + 839U)) % buckets;
                    float roll = (perm + random(seed + sample * 1531U)) / buckets;
                    while (move < 4 && roll > pred.probability[move]) roll -= pred.probability[move++];
                }
                scenario[sample][id] = step[pos[id]][move];
                attackNoise[sample][id] = random(seed + sample * 15493U);
                const unsigned spread = hash(seed + 4673U);
                const int buckets = sampleCount - 1;
                const int stratum = ((sample - 1) * (1 + spread % (buckets - 1)) + hash(seed + 6917U)) % buckets;
                const float coin = sample == 0 ? .50f : (stratum + random(seed + sample * 6607U)) / buckets;
                aimedShot[sample][id] = coin < predictiveRate[team[id]];
            }
            coordinateForecast(sample);
        }
    }

    void coordinateForecast(int sample) {
        auto& desired = scenario[sample];
        array<bool, 15> relevant{};
        for (int id : local) relevant[team[id]] = true;
        for (int faction = 0; faction < game->teams; ++faction) {
            if (!relevant[faction]) continue;
            const unsigned seed = unsigned(game->turn) * 11369U + unsigned(faction) * 833U + unsigned(sample) * 2749U;
            if (sample > 0 && random(seed) < .31f) continue;
            const int begin = 3 * faction, end = begin + 3;
            bool conflict = false;
            for (int left = begin; left < end; ++left) for (int right = left + 1; right < end; ++right) {
                if (active[left] && active[right] && desired[left] == desired[right]) conflict = true;
            }
            if (!conflict) continue;
            array<array<int, 5>, 3> destinations{};
            array<array<float, 5>, 3> values{};
            array<int, 3> sizes{};
            for (int slot = 0; slot < 3; ++slot) {
                const int id = begin + slot;
                if (!active[id]) {
                    destinations[slot][sizes[slot]++] = -1 - slot;
                    continue;
                }
                for (int dir = 0; dir < 5; ++dir) {
                    const int cell = step[pos[id]][dir];
                    if (dir && cell == pos[id]) continue;
                    const int index = sizes[slot]++;
                    destinations[slot][index] = cell;
                    float value = 1.4f * forecast[id].probability[dir];
                    if (cell == desired[id]) value += flag[id] >= 0 ? 2.4f : .8f;
                    if (flag[id] < 0 && ground[cell] >= 0) value += .45f;
                    if (owner[cell] >= 0 && team[owner[cell]] != faction) value -= .45f;
                    if (sample > 0) value += .37f * random(seed + unsigned(id) * 157U + unsigned(dir) * 997U);
                    values[slot][index] = value;
                }
            }
            float best = -1e9f;
            array<int, 3> chosen{};
            for (int left = 0; left < sizes[0]; ++left) for (int middle = 0; middle < sizes[1]; ++middle) {
                if (destinations[0][left] == destinations[1][middle]) continue;
                for (int right = 0; right < sizes[2]; ++right) {
                    if (destinations[0][left] == destinations[2][right] || destinations[1][middle] == destinations[2][right]) continue;
                    const float value = values[0][left] + values[1][middle] + values[2][right];
                    if (value > best) {
                        best = value;
                        chosen = {destinations[0][left], destinations[1][middle], destinations[2][right]};
                    }
                }
            }
            for (int slot = 0; slot < 3; ++slot) if (active[begin + slot]) desired[begin + slot] = chosen[slot];
        }
    }

    void prepareValues() {
        for (int enemy : local) {
            if (flag[enemy] >= 0) continue;
            float cover = 0.f;
            for (int slot = 0; slot < 3; ++slot) {
                const int runner = first + slot;
                if (!active[runner] || flag[runner] < 0) continue;
                const int gap = dist(pos[enemy], pos[runner]);
                if (gap <= 5) {
                    cover = max(cover, .095f * (6 - gap) + (lastHit[enemy] == runner ? .14f : 0.f));
                }
            }
            threatValue[enemy] *= 1.f + cover;
        }
        if (game->teams >= 5) for (int enemy : local) {
            if (flag[enemy] >= 0) continue;
            float urgency = 0.f;
            for (int slot = 0; slot < 3; ++slot) {
                const int id = first + slot;
                if (!active[id]) continue;
                const Goal& task = goal[slot];
                if (flag[id] >= 0) {
                    urgency = max(urgency, 1.15f - .19f * dist(pos[enemy], pos[id]));
                } else if (task.kind == Pickup || task.kind == Screen || task.kind == Idle) {
                    urgency = max(urgency, .98f - .17f * dist(pos[enemy], task.cell));
                } else if (task.kind == Escort && task.key == enemy) {
                    urgency = max(urgency, .95f);
                }
            }
            if (home[game->me][pos[enemy]] <= 7) urgency = max(urgency, .50f);
            threatValue[enemy] *= .73f + .31f * clamp(urgency, 0.f, 1.f);
        }
        for (int slot = 0; slot < 3; ++slot) {
            const int id = first + slot, from = pos[id];
            positional[slot].fill(0.f);
            if (!active[id]) continue;
            const Goal& task = goal[slot];
            int support = 0, danger = 0;
            for (int ally = first; ally < first + 3; ++ally) {
                if (active[ally] && flag[ally] < 0 && dist(from, pos[ally]) <= 5) ++support;
            }
            for (int enemy : opponents) {
                if (flag[enemy] < 0 && dist(from, pos[enemy]) <= 5) ++danger;
            }
            lossValue[id] = 5.8f + .22f * min(8, home[game->me][from]) + .43f * clamp(danger - support, -2, 3);
            if (game->teams == 2 && life(hp[id]) == 1 && task.kind != Pickup && task.kind != Screen) {
                lossValue[id] -= min(1.65f, .19f * home[game->me][from]);
            }
            if (remaining() <= 12) lossValue[id] *= .72f;
            for (int dir = 0; dir < 5; ++dir) {
                const int dest = step[from][dir];
                float value = 0.f;
                if (task.kind == Return) {
                    const float delay = .083f * carryDelay[slot];
                    value = (1.30f - .54f * delay) * returnStep[slot][dir] +
                        (.69f + 1.35f * delay) * (home[game->me][from] - home[game->me][dest]);
                    if (carryDelay[slot] >= 2 && last[id] == dest && last[id] != from) value -= .58f;
                    const auto& base = home[game->me];
                    if (remaining() <= base[from] + 2 && base[from] <= remaining()) {
                        value += 1.6f * (base[from] - base[dest]);
                        if (base[dest] >= remaining()) value -= 4.0f;
                    }
                    if (home[game->me][dest] == 0) value += 1.8f;
                } else {
                    float momentum = task.kind == Pickup ? 1.04f : task.kind == Idle ? .81f : .94f;
                    if (game->teams >= 5 && (task.kind == Pickup || task.kind == Idle)) momentum += .22f;
                    value = momentum * (dist(from, task.cell) - dist(dest, task.cell));
                    if ((task.kind == Intercept || task.kind == Screen) && dest == task.cell) value += .23f;
                    if (task.kind == Pickup && dest == task.cell) value += .14f;
                }
                if (last[id] == dest && last[id] != from) value -= .15f;
                if (older[id] == dest && older[id] != from) value -= .12f;
                positional[slot][dir] = value;
            }
        }
    }

    void positions(Case& state, const array<int, 3>& orders, int sample) {
        ++stamp;
        state.block.fill(false);
        state.want = scenario[sample];
        for (int slot = 0; slot < 3; ++slot) {
            const int id = first + slot;
            if (active[id]) state.want[id] = step[pos[id]][orders[slot]];
        }
        for (int id = 0; id < count; ++id) if (active[id]) {
            const int want = state.want[id];
            if (marked[want] == stamp) {
                state.block[id] = true;
            } else {
                marked[want] = stamp;
            }
        }
        for (int id = count - 1; id >= 0; --id) if (active[id] && state.block[id]) {
            marked[state.want[id]] = -stamp;
        }
        for (int id = 0; id < count; ++id) if (active[id]) {
            const int other = owner[state.want[id]];
            if (marked[state.want[id]] == -stamp) state.block[id] = true;
            if (other >= 0 && team[other] != team[id] && state.want[other] == pos[id]) state.block[id] = state.block[other] = true;
        }
        bool changed;
        do {
            changed = false;
            for (int id = 0; id < count; ++id) if (active[id] && !state.block[id]) {
                const int other = owner[state.want[id]];
                if (other >= 0 && other != id && (state.block[other] || state.want[other] == pos[other])) {
                    state.block[id] = true;
                    changed = true;
                }
            }
        } while (changed);
        for (int id = 0; id < count; ++id) if (active[id]) state.end[id] = state.block[id] ? pos[id] : state.want[id];
    }

    void enemyAttacks(Case& state, int sample) const {
        state.outside.fill(0);
        for (int id : local) {
            if (flag[id] >= 0 || immune[id] || nearby[id].empty()) continue;
            const int dest = state.end[id];
            const float roll = attackNoise[sample][id];
            if (ground[dest] >= 0 && (roll < .59f || (forecast[id].aim == dest && roll < .79f))) continue;
            if (roll < surprise[dest] * .45f) continue;
            const bool predictive = aimedShot[sample][id];
            int target = -1;
            float best = -1e9f;
            for (int other : nearby[id]) {
                const int next = state.end[other];
                const bool hit = range(dest, next);
                const bool now = range(dest, pos[other]);
                if (!now && (!predictive || !hit)) continue;
                float value = 1.2f + .57f * (3 - life(hp[other]));
                if (flag[other] >= 0) value += 2.40f;
                if (now) value += .75f;
                if (hit && predictive) value += .85f;
                if (lastHit[id] == other) value += .21f;
                value -= .12f * taxi(dest, pos[other]);
                value += .28f * random(unsigned(sample) * 2477U + unsigned(other) * 883U + unsigned(id) * 11U);
                if (value > best) {
                    best = value;
                    target = other;
                }
            }
            if (target >= 0 && range(dest, state.end[target])) ++state.outside[target];
        }
    }

    float pickupValue(int id, const Case& state, float chance) const {
        if (chance <= 0.f || state.outside[id] >= life(hp[id])) return 0.f;
        const int cell = state.end[id], haul = home[game->me][cell];
        if (haul >= remaining()) return 0.f;
        if (haul == 0) return 35.f * chance;
        const int lives = life(hp[id]) - state.outside[id];
        float chase = 0.f, help = 0.f, cutting = 0.f, coverage = 0.f;
        const auto& base = home[game->me];
        for (int enemy : local) {
            if (flag[enemy] >= 0 || state.outside[enemy] >= life(hp[enemy])) continue;
            const int location = state.end[enemy], gap = dist(cell, location);
            if (gap > 7) continue;
            const bool forward = base[location] < haul;
            float danger = max(0.f, 4.02f - gap);
            if (haul <= 3 && !forward) danger *= .45f;
            if (life(hp[enemy]) - state.outside[enemy] == 1) danger *= .83f;
            if (forward && haul > 2) {
                const int detour = gap + base[location] - haul;
                cutting += .32f * max(0, 6 - detour) * max(0.f, 1.f - .11f * gap);
            }
            for (int ally = first; ally < first + 3; ++ally) {
                if (ally == id || !active[ally] || flag[ally] >= 0 || state.outside[ally] >= life(hp[ally])) continue;
                int gapToEnemy = dist(state.end[ally], location);
                float threat = gapToEnemy <= 2 ? 1.f : gapToEnemy == 3 ? .66f : gapToEnemy == 4 ? .25f : 0.f;
                if (life(hp[enemy]) - state.outside[enemy] == 1) threat *= 1.35f;
                coverage += threat * max(0.f, 1.f - .17f * gap);
            }
            chase += danger;
        }
        for (int ally = first; ally < first + 3; ++ally) {
            if (ally == id || !active[ally] || flag[ally] >= 0 || state.outside[ally] >= life(hp[ally])) continue;
            help += .49f * max(0, 5 - dist(cell, state.end[ally]));
        }
        float value = 13.5f - (game->teams >= 5 ? .42f : .25f) * haul;
        const float care = game->teams >= 5 ? 1.22f : 1.f;
        const float screen = min(help, .82f * help + 1.15f * coverage);
        value -= care * (lives == 1 ? 4.7f : lives == 2 ? 3.4f : 2.8f) * max(0.f, chase + cutting - screen);
        value -= (lives == 1 ? 1.40f : .40f) * min(chase, 4.f);
        if (chase > .02f && haul >= 2) {
            float exitRisk = 100.f;
            for (int dir = 1; dir < 5; ++dir) {
                const int next = step[cell][dir];
                if (next == cell) continue;
                float risk = .67f * max(0, base[next] - haul + 1);
                for (int enemy : local) {
                    if (flag[enemy] >= 0 || state.outside[enemy] >= life(hp[enemy])) continue;
                    const int here = state.end[enemy], gap = dist(next, here);
                    if (gap == 0) risk += 2.35f;
                    else if (gap <= 3) {
                        risk += (gap <= 1 ? 1.17f : gap == 2 ? .90f : .47f) *
                            (life(hp[enemy]) - state.outside[enemy] == 1 ? .69f : 1.f);
                    }
                }
                exitRisk = min(exitRisk, risk);
            }
            const float exposure = clamp(exitRisk - .25f * coverage, 0.f, 2.8f);
            value -= exposure * (lives == 1 ? 2.9f : lives == 2 ? 1.84f : 1.3f);
            if (exitRisk < .54f) value += 1.25f;
        }
        if (cell == relayCell) {
            if (id == relayFrom && chase >= .8f) value -= 8.f;
            else if (id != relayFrom && lives >= 2) value += 2.2f;
        }
        value = max(-3.5f, value);
        return chance * value;
    }

    float handoffValue(int id, const Case& state, int health) const {
        if (health != 1) return -4.0f;
        const int cell = state.end[id];
        const auto& base = home[game->me];
        const int haul = base[cell];
        if (haul < 3 || haul + 2 >= remaining()) return -4.f;
        int receiver = -1, recipientHealth = 1;
        for (int ally = first; ally < first + 3; ++ally) {
            if (ally == id || !active[ally] || flag[ally] >= 0 || dist(state.end[ally], cell) != 1) continue;
            const int healthAfter = life(hp[ally]) - state.outside[ally];
            if (healthAfter > recipientHealth && base[state.end[ally]] <= haul + 1) {
                receiver = ally;
                recipientHealth = healthAfter;
            }
        }
        if (receiver < 0) return -4.f;
        int chaser = -1, threats = 0;
        for (int enemy : local) {
            if (flag[enemy] >= 0 || state.outside[enemy] >= life(hp[enemy])) continue;
            const int gap = dist(cell, state.end[enemy]);
            if (gap <= 1) return -4.f;
            if (gap <= 3) {
                chaser = enemy;
                ++threats;
            }
        }
        if (threats != 1 || dist(cell, state.end[chaser]) != 2) return -3.5f;
        int options = 0, unsafe = 0;
        for (int dir = 1; dir < 5; ++dir) {
            const int next = step[cell][dir];
            if (next == cell || base[next] >= haul) continue;
            ++options;
            unsafe += dist(next, state.end[chaser]) <= 3;
        }
        if (options == 0 || options != unsafe) return -2.8f;
        const float strength = recipientHealth == 3 ? 1.0f : .0f;
        return 3.6f + strength;
    }

    float outcome(Case& state, const array<int, 3>& orders, int sample) const {
        float value = 0.f;
        for (int slot = 0; slot < 3; ++slot) {
            const int id = first + slot;
            state.hit[slot] = 0;
            state.pickup[slot] = 0.f;
            state.handoff[slot] = 0.f;
            if (!active[id]) continue;
            const int cell = state.end[id], lives = life(hp[id]), incoming = state.outside[id];
            const int after = lives - incoming;
            value += positional[slot][cell == pos[id] ? 0 : orders[slot]];
            if (orders[slot] && cell == pos[id]) value -= .10f;
            if (flag[id] >= 0) {
                if (lives <= 1 || incoming > 0) state.handoff[slot] = handoffValue(id, state, after);
                else state.handoff[slot] = -4.f;
                if (after <= 0) value -= 30.5f;
                else {
                    value -= min(lives, incoming) * (haulImpact(cell) ? 2.6f : 5.3f);
                    if (home[game->me][cell] == 0) value += 36.f;
                    else {
                        float pursuers = 0.f;
                        for (int enemy : local) if (flag[enemy] < 0 && state.outside[enemy] < life(hp[enemy])) {
                            const int gap = dist(cell, state.end[enemy]);
                            if (gap <= 4) pursuers += max(0.f, 3.9f - gap) * (life(hp[enemy]) == 1 ? .64f : 1.f);
                        }
                        value -= pursuers * (after == 1 ? .89f : .48f);
                    }
                }
            } else {
                value -= 2.22f * min(incoming, lives);
                if (after <= 0) value -= lossValue[id];
                const float pickupChance = ground[cell] >= 0 ? 1.f : surprise[cell];
                if (pickupChance > 0) state.pickup[slot] = pickupValue(id, state, pickupChance);
            }
            if (flag[id] >= 0 || immune[id]) continue;
            for (int enemy : nearby[id]) {
                if (range(cell, state.end[enemy]) && state.outside[enemy] < life(hp[enemy])) state.hit[slot] |= uint64_t(1) << enemy;
            }
        }
        for (int enemy : local) {
            const int cell = state.end[enemy];
            if (flag[enemy] >= 0 && home[team[enemy]][cell] == 0 && state.outside[enemy] < life(hp[enemy])) {
                value -= denial(enemy);
            }
        }
        if (game->teams == 2) {
            for (int left = 0; left < 3; ++left) for (int right = left + 1; right < 3; ++right) {
                const int one = first + left, two = first + right;
                if (!active[one] || !active[two] || flag[one] >= 0 || flag[two] >= 0) continue;
                if (state.outside[one] >= life(hp[one]) || state.outside[two] >= life(hp[two])) continue;
                if (dist(goal[left].cell, goal[right].cell) <= 6) {
                    value += .19f * min(3, dist(pos[one], pos[two]) - dist(state.end[one], state.end[two]));
                }
            }
        }
        (void)sample;
        return value;
    }

    bool haulImpact(int cell) const { return home[game->me][cell] <= 1; }

    float recoveredFlagValue(int enemy, const Case& state) const {
        const int cell = state.end[enemy];
        int ours = Far, theirs = Far;
        for (int slot = 0; slot < 3; ++slot) {
            const int ally = first + slot;
            if (!active[ally] || flag[ally] >= 0 || state.outside[ally] >= life(hp[ally])) continue;
            ours = min(ours, dist(cell, state.end[ally]));
        }
        for (int other : local) {
            if (other == enemy || flag[other] >= 0 || state.outside[other] >= life(hp[other])) continue;
            theirs = min(theirs, dist(cell, state.end[other]));
        }
        if (ours >= remaining() - home[game->me][cell]) return 0.f;
        const float edge = .8f * clamp(theirs - ours, -4, 4);
        const float near = 2.5f - .9f * min(5, ours);
        return max(0.f, near + edge) * (home[game->me][cell] <= home[game->me][spots[game->me]] + 2 ? 1.f : .64f);
    }

    float damageReward(int enemy, int hits, int initial, int cell, float recovered) const {
        const int lives = life(hp[enemy]);
        if (initial >= lives || hits == 0) return 0.f;
        const int dealt = min(hits, lives - initial);
        const bool dead = dealt + initial >= lives;
        float value = dealt * 2.18f * threatValue[enemy];
        if (dead) {
            const float absence = .17f * min(9, home[team[enemy]][cell]);
            value += ((game->teams == 2 ? 6.10f : 5.05f) + absence) * threatValue[enemy];
        }
        if (flag[enemy] >= 0) {
            value += 1.50f * dealt;
            if (dead) {
                value += 7.1f + recovered;
                value += .25f * max(0, home[team[enemy]][cell] - home[game->me][cell]);
                if (home[team[enemy]][cell] == 0) value += denial(enemy);
            }
        }
        return value;
    }

    void evaluate(const array<int, 3>& orders, Choice& best) {
        array<array<uint32_t, MaxUnits>, 3> hits{};
        array<array<float, MaxUnits>, Samples> single{}, twice{}, thrice{};
        array<array<array<float, MaxUnits>, 3>, 3> pickupCover{};
        array<float, 3> pickup{}, handoff{};
        float base = 0.f, weightTotal = 0.f;
        Case state;
        const int used = local.empty() ? 1 : sampleCount;
        const bool rewardPickupCover = game->teams >= 9;
        for (int sample = 0; sample < used; ++sample) {
            positions(state, orders, sample);
            enemyAttacks(state, sample);
            const float weight = used == 1 ? 1.f : sample == 0 ? 1.45f : 1.f;
            weightTotal += weight;
            base += weight * outcome(state, orders, sample);
            uint64_t targets = 0;
            for (int slot = 0; slot < 3; ++slot) {
                pickup[slot] += weight * state.pickup[slot];
                handoff[slot] += weight * state.handoff[slot];
                targets |= state.hit[slot];
                for (uint64_t mask = state.hit[slot]; mask; mask &= mask - 1) {
                    hits[slot][countr_zero(mask)] |= uint32_t(1U << sample);
                }
            }
            while (targets) {
                const int enemy = countr_zero(targets);
                targets &= targets - 1;
                const int initial = state.outside[enemy], cell = state.end[enemy];
                const float recovered = flag[enemy] >= 0 && game->teams == 4 ? recoveredFlagValue(enemy, state) : 0.f;
                const float one = damageReward(enemy, 1, initial, cell, recovered);
                const float two = damageReward(enemy, 2, initial, cell, recovered);
                const float three = damageReward(enemy, 3, initial, cell, recovered);
                single[sample][enemy] = weight * one;
                twice[sample][enemy] = weight * (two - 2 * one);
                thrice[sample][enemy] = weight * (three - 3 * two + 3 * one);
                if (!rewardPickupCover || life(hp[enemy]) - initial != 1 || flag[enemy] >= 0) continue;
                for (int collector = 0; collector < 3; ++collector) {
                    const int id = first + collector;
                    if (!active[id] || flag[id] >= 0 || ground[state.end[id]] < 0 ||
                        state.outside[id] >= life(hp[id])) continue;
                    const int gap = dist(cell, state.end[id]);
                    if (gap > 3 || home[game->me][state.end[id]] >= remaining()) continue;
                    const float prize = weight * (gap == 3 ? 1.45f : 2.4f);
                    for (int shooter = 0; shooter < 3; ++shooter) {
                        if (shooter != collector && (state.hit[shooter] & (uint64_t(1) << enemy))) {
                            pickupCover[collector][shooter][enemy] += prize;
                        }
                    }
                }
            }
        }
        array<array<pair<int, float>, 6>, 3> options{};
        array<int, 3> length{1, 1, 1};
        array<array<float, MaxUnits>, 3> pairValue{};
        array<float, MaxUnits> tripleValue{};
        auto sum = [](const auto& values, int id, unsigned mask) {
            float value = 0.f;
            for (; mask; mask &= mask - 1) value += values[countr_zero(mask)][id];
            return value;
        };
        for (int enemy : local) {
            pairValue[0][enemy] = sum(twice, enemy, hits[0][enemy] & hits[1][enemy]);
            pairValue[1][enemy] = sum(twice, enemy, hits[0][enemy] & hits[2][enemy]);
            pairValue[2][enemy] = sum(twice, enemy, hits[1][enemy] & hits[2][enemy]);
            tripleValue[enemy] = sum(thrice, enemy, hits[0][enemy] & hits[1][enemy] & hits[2][enemy]);
        }
        for (int slot = 0; slot < 3; ++slot) {
            options[slot][0] = {NoAction, 0.f};
            if (pickup[slot] > .002f) options[slot][length[slot]++] = {Take, pickup[slot]};
            if (handoff[slot] > 1.25f * weightTotal) options[slot][length[slot]++] = {Drop, handoff[slot]};
            array<pair<float, int>, MaxUnits> ranked{};
            int available = 0;
            for (int enemy : local) if (hits[slot][enemy]) {
                const float solo = sum(single, enemy, hits[slot][enemy]);
                float shared = 0.f;
                for (int other = 0; other < 3; ++other) if (other != slot) {
                    shared += .22f * popcount(unsigned(hits[slot][enemy] & hits[other][enemy]));
                }
                ranked[available++] = {solo + shared, enemy};
            }
            const int slots = min(4, available);
            partial_sort(ranked.begin(), ranked.begin() + slots, ranked.begin() + available, greater<pair<float, int>>());
            for (int index = 0; index < slots; ++index) {
                const int enemy = ranked[index].second;
                options[slot][length[slot]++] = {enemy, sum(single, enemy, hits[slot][enemy])};
            }
        }
        auto cover = [&](int collector, int left, int leftTarget, int right, int rightTarget) {
            const float leftValue = leftTarget >= 0 ? pickupCover[collector][left][leftTarget] : 0.f;
            const float rightValue = rightTarget >= 0 ? pickupCover[collector][right][rightTarget] : 0.f;
            return leftTarget == rightTarget ? max(leftValue, rightValue) : leftValue + rightValue;
        };
        for (int one = 0; one < length[0]; ++one) for (int two = 0; two < length[1]; ++two) {
            const auto [targetOne, valueOne] = options[0][one];
            const auto [targetTwo, valueTwo] = options[1][two];
            float value = base + valueOne + valueTwo;
            if (targetOne >= 0 && targetOne == targetTwo) value += pairValue[0][targetOne];
            for (int three = 0; three < length[2]; ++three) {
                const auto [targetThree, valueThree] = options[2][three];
                float combined = value + valueThree;
                if (targetThree >= 0) {
                    if (targetThree == targetOne) combined += pairValue[1][targetThree];
                    if (targetThree == targetTwo) combined += pairValue[2][targetThree];
                    if (targetThree == targetOne && targetThree == targetTwo) combined += tripleValue[targetThree];
                }
                if (rewardPickupCover) {
                    if (targetOne == Take) combined += cover(0, 1, targetTwo, 2, targetThree);
                    if (targetTwo == Take) combined += cover(1, 0, targetOne, 2, targetThree);
                    if (targetThree == Take) combined += cover(2, 0, targetOne, 1, targetTwo);
                }
                combined /= weightTotal;
                if (combined > best.value + .0001f) best = {combined, orders, {targetOne, targetTwo, targetThree}};
            }
        }
    }

    float rateMove(const array<int, 3>& orders, const array<array<float, 5>, 3>& estimate) const {
        float rating = estimate[0][orders[0]] + estimate[1][orders[1]] + estimate[2][orders[2]];
        for (int slot = 0; slot < 3; ++slot) {
            const int id = first + slot;
            if (!active[id]) continue;
            const int cell = step[pos[id]][orders[slot]];
            for (int other = slot + 1; other < 3; ++other) {
                if (!active[first + other]) continue;
                const int second = step[pos[first + other]][orders[other]];
                if (cell == second) rating -= 3.1f;
                else if (!local.empty() && game->teams == 2 && flag[id] < 0 && flag[first + other] < 0 &&
                         dist(goal[slot].cell, goal[other].cell) <= 6) rating += .13f * max(0, 5 - dist(cell, second));
            }
        }
        return rating;
    }

    array<array<float, 5>, 3> estimateMoves() const {
        auto estimate = positional;
        for (int slot = 0; slot < 3; ++slot) {
            const int id = first + slot;
            if (!active[id]) continue;
            for (int move = 0; move < 5; ++move) {
                const int cell = step[pos[id]][move];
                float fire = 0.f, danger = 0.f;
                for (int enemy : nearby[id]) {
                    float coverage = 0.f;
                    for (int dir = 0; dir < 5; ++dir) {
                        if (range(cell, step[pos[enemy]][dir])) coverage += forecast[enemy].probability[dir];
                    }
                    const float chance = max(0.f, coverage - .11f);
                    fire = max(fire, chance * (2.5f + (life(hp[enemy]) == 1 ? 2.4f : .5f) + (flag[enemy] >= 0 ? 2.f : 0.f)));
                    if (flag[enemy] < 0) danger += chance;
                }
                if (cell != pos[id] && owner[cell] >= 0 && !mine(owner[cell])) estimate[slot][move] -= 1.25f;
                if (flag[id] >= 0) {
                    estimate[slot][move] -= (life(hp[id]) == 1 ? 8.f : 4.f) * danger;
                    if (home[game->me][cell] == 0) estimate[slot][move] += (life(hp[id]) > 1 ? 17.f : 14.f) / (1.f + danger);
                } else {
                    if (ground[cell] >= 0) estimate[slot][move] += max(1.4f, 8.4f - 3.f * danger);
                    else estimate[slot][move] += 7.f * surprise[cell];
                    if (!immune[id]) estimate[slot][move] += fire - (life(hp[id]) == 1 ? 3.f : 1.15f) * danger;
                }
            }
        }
        return estimate;
    }

    float retreatValue(int id, const Case& state, const array<int, MaxUnits>& lives,
                       const array<bool, MaxUnits>& carrying) const {
        const auto& base = home[game->me];
        const int cell = state.end[id], haul = base[cell];
        if (haul == 0) return 0.f;
        float best = -10.f;
        for (int dir = 0; dir < 5; ++dir) {
            const int next = step[cell][dir];
            if (dir && next == cell) continue;
            float value = 1.12f * (haul - base[next]);
            float danger = 0.f;
            for (int enemy : local) {
                if (lives[enemy] <= 0 || carrying[enemy]) continue;
                const int from = state.end[enemy], gap = dist(from, next);
                if (gap > 4) continue;
                float support = 0.f;
                for (int ally = first; ally < first + 3; ++ally) {
                    if (ally == id || lives[ally] <= 0 || carrying[ally]) continue;
                    const int approach = dist(state.end[ally], from);
                    if (approach <= 3) support += (4 - approach) * (lives[enemy] == 1 ? .19f : .09f);
                }
                const float exposure = 1.f - min(.72f, support);
                if (gap == 0) value -= 4.7f;
                else if (gap <= 2) danger += .89f * exposure;
                else if (gap == 3) danger += .56f * exposure;
                else if (gap == 4 && base[from] < haul) danger += .12f;
            }
            for (int ally = first; ally < first + 3; ++ally) {
                if (ally != id && active[ally] && lives[ally] > 0 && state.end[ally] == next) value -= .65f;
            }
            value -= min(danger, float(lives[id])) * (lives[id] == 1 ? 3.6f : 1.78f);
            if (danger + .18f >= lives[id]) value -= 1.6f;
            if (base[next] == 0) value += max(0.f, 1.1f - .65f * danger);
            best = max(best, value);
        }
        return clamp(best, -5.5f, 2.2f);
    }

    float afterMove(const Choice& choice, int sample) {
        Case state;
        positions(state, choice.move, sample);
        enemyAttacks(state, sample);
        array<int, MaxUnits> lives{};
        array<bool, MaxUnits> carrying{};
        for (int id = 0; id < count; ++id) if (active[id]) {
            lives[id] = life(hp[id]) - state.outside[id];
            carrying[id] = flag[id] >= 0;
        }
        for (int slot = 0; slot < 3; ++slot) {
            const int id = first + slot, target = choice.action[slot];
            if (!active[id] || immune[id] || carrying[id] || target < 0) continue;
            if (range(state.end[id], state.end[target])) --lives[target];
        }
        for (int slot = 0; slot < 3; ++slot) {
            const int id = first + slot;
            if (lives[id] > 0 && choice.action[slot] == Take && ground[state.end[id]] >= 0) carrying[id] = true;
            if (choice.action[slot] == Drop) carrying[id] = false;
        }
        float value = 0.f, offensive = 0.f, defensive = 0.f;
        for (int slot = 0; slot < 3; ++slot) {
            const int id = first + slot;
            if (lives[id] <= 0) continue;
            if (carrying[id]) {
                value += retreatValue(id, state, lives, carrying);
                continue;
            }
            if (game->teams > 3 && goal[slot].kind == Idle) continue;
            float fire = 0.f, exposure = 0.f;
            for (int enemy : local) {
                if (lives[enemy] <= 0) continue;
                const int distance = dist(state.end[enemy], state.end[id]);
                if (distance > 3) continue;
                const float reach = distance <= 1 ? 1.f : distance <= 2 ? .82f : .35f;
                float valueTarget = lives[enemy] == 1 ? 1.78f : 1.f;
                if (carrying[enemy]) valueTarget += 1.25f;
                fire = max(fire, reach * valueTarget * threatValue[enemy]);
                if (!carrying[enemy]) exposure += reach;
            }
            offensive += .46f * fire;
            defensive += exposure * (lives[id] == 1 ? .48f : .24f);
        }
        if (game->teams <= 3) for (int enemy : local) {
            if (lives[enemy] <= 0) continue;
            float focus = 0.f;
            for (int slot = 0; slot < 3; ++slot) {
                const int id = first + slot;
                if (lives[id] <= 0 || carrying[id]) continue;
                int distance = dist(state.end[enemy], state.end[id]);
                focus += distance <= 2 ? .82f : distance == 3 ? .34f : 0.f;
            }
            offensive += .44f * max(0.f, focus - 1.f) * (carrying[enemy] ? 1.5f : 1.f);
        }
        return value + offensive - defensive;
    }

public:
    string decide(const Game& g) {
        const auto start = chrono::steady_clock::now();
        game = &g;
        if (!width) initialize(g);
        load(g);
        learnAttack();
        sampleCount = g.teams <= 3 && local.size() >= 2 ? Samples : 12;
        for (int enemy : opponents) enemyIntent[enemy] = flag[enemy] < 0 ? enemyGoal(enemy) : -1;
        forecastRoutes();
        planGoals();
        predict();
        prepareValues();
        array<vector<int>, 3> legal;
        for (int slot = 0; slot < 3; ++slot) {
            const int id = first + slot;
            legal[slot].push_back(0);
            if (!active[id]) continue;
            for (int dir = 1; dir < 5; ++dir) if (step[pos[id]][dir] != pos[id]) legal[slot].push_back(dir);
        }
        Choice best;
        const auto estimate = estimateMoves();
        array<pair<float, array<int, 3>>, 125> ranked{};
        int rankedCount = 0;
        for (int one : legal[0]) for (int two : legal[1]) for (int three : legal[2]) {
            const array<int, 3> orders{one, two, three};
            ranked[rankedCount++] = {rateMove(orders, estimate), orders};
        }
        const int cap = min(rankedCount, local.empty() ? 24 : g.teams <= 3 ? 78 : 48);
        partial_sort(ranked.begin(), ranked.begin() + cap, ranked.begin() + rankedCount, greater<>());
        array<Choice, 125> alternatives{};
        int evaluated = 0;
        for (int index = 0; index < cap; ++index) {
            Choice current;
            evaluate(ranked[index].second, current);
            alternatives[evaluated++] = current;
            if (current.value > best.value) best = current;
            if (g.turn > 1 && index % 4 == 3 && chrono::steady_clock::now() - start > chrono::milliseconds(8)) break;
        }
        if (!local.empty() && evaluated > 1 && (g.turn == 1 || chrono::steady_clock::now() - start < chrono::milliseconds(7))) {
            const int keep = min(9, evaluated);
            partial_sort(alternatives.begin(), alternatives.begin() + keep, alternatives.begin() + evaluated,
                         [](const Choice& left, const Choice& right) { return left.value > right.value; });
            const float firstValue = best.value;
            best.value = -1e9f;
            for (int index = 0; index < keep && alternatives[index].value >= firstValue - 3.4f; ++index) {
                Choice current = alternatives[index];
                float future = 0.f;
                for (int sample = 0; sample < sampleCount; ++sample) future += afterMove(current, sample);
                current.value += .78f * future / sampleCount;
                if (current.value > best.value) best = current;
                if (g.turn > 1 && chrono::steady_clock::now() - start > chrono::milliseconds(8)) break;
            }
        }
        string out = to_string(g.turn);
        for (int slot = 0; slot < 3; ++slot) {
            out += ' ';
            out += moves[best.move[slot]];
            out += ' ';
            const int action = best.action[slot];
            if (action == Take) out += 'P';
            else if (action == Drop) out += 'X';
            else if (action == NoAction) out += '-';
            else out += to_string(action);
        }
        constexpr array<const char*, 7> roles{"候旗", "夺旗", "压制", "截归路", "护送", "交旗", "掩护抢旗"};
        out += " # ";
        for (int slot = 0; slot < 3; ++slot) {
            if (slot) out += ';';
            out += active[first + slot] ? roles[goal[slot].kind] : "待重生";
        }
        older = last;
        last = pos;
        previousGoal = goal;
        for (int slot = 0; slot < 3; ++slot) previousCarry[slot] = flag[first + slot];
        for (int id = 0; id < count; ++id) {
            previouslyArmed[id] = active[id] && !immune[id] && flag[id] < 0;
            previouslyImmune[id] = immune[id];
        }
        return out;
    }
};

int main() {
    ios::sync_with_stdio(false);
    cin.tie(nullptr);
    Game g;
    Bot bot;
    while (read_turn(g)) {
        cout << bot.decide(g) << endl;
    }
}
