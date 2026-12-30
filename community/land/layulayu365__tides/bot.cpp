// 潮汐 / Tides — Meow AI Arena, episode 1 (land)
#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

namespace {
using namespace std;
using Mask = uint64_t;

// 内部坐标从 1 开始。48×48 棋盘外围加一圈哨兵，方便沿直线搜索。
constexpr int S = 50, Size = S * S, Wall = -2, Inf = 10000;
constexpr int step[] = {-S, 1, S, -1};
constexpr string_view dirs = "URDL";
constexpr int at(int x, int y) { return y * S + x; }
constexpr Mask bit(int x) { return Mask{1} << x; }
int distance(int a, int b) {
    return abs(a % S - b % S) + abs(a / S - b / S);
}

struct Player {
    int pos, dir, length, area, deaths;
};
int w, h, turns, n, me, turn;
Player player[4];
int spawn[4], initial[4];
bool usesReset[4];
int owner[Size], trail[Size], protection[Size];
int danger[Size], deadline, lastChange;
bool collision[Size];
Mask land[S], line[S], all;
float value[Size];

bool readInit() {
    string tag;
    int moveMs, initMs;
    if (!(cin >> tag >> w >> h >> turns >> n >> me >> moveMs >> initMs)
        || tag != "INIT" || w < 1 || w > 48 || h < 1 || h > 48
        || (n != 2 && n != 4) || me < 0 || me >= n) return false;
    fill_n(owner, Size, Wall);
    fill_n(trail, Size, -1);
    fill_n(protection, Size, -1);
    all = bit(w + 1) - 2;
    for (int i = 0; i < n; ++i) {
        int id, x, y;
        if (!(cin >> tag >> id >> x >> y) || tag != "SPAWN"
            || id < 0 || id >= n || x < 0 || x >= w || y < 0 || y >= h) return false;
        if (spawn[id]) return false;
        spawn[id] = at(x + 1, y + 1);
        for (int dy = 0; dy <= 2; ++dy)
            for (int dx = 0; dx <= 2; ++dx)
                protection[at(x + dx, y + dy)] = id;
    }
    return true;
}

bool readGrid(int *grid, const char *name) {
    string row;
    if (!(cin >> row) || row != name) return false;
    for (int y = 1; y <= h; ++y) {
        if (!(cin >> row) || int(row.size()) != w) return false;
        for (int x = 1; x <= w; ++x) {
            char c = row[x - 1];
            if (c != '.' && (c < '0' || c >= '0' + n)) return false;
            grid[at(x, y)] = c == '.' ? -1 : c - '0';
        }
    }
    return true;
}

bool readTurn() {
    string tag;
    if (!(cin >> tag >> turn) || tag != "TURN" || turn < 0 || turn >= turns) return false;
    // 对照上一帧：如果没人能撞头或切断它，阵亡可能是主动回城。
    bool possible[4]{};
    if (player[me].pos) {
        for (int i = 0; i < n; ++i) {
            for (int d = 0; d < 4; ++d) {
                int q = player[i].pos + step[d];
                if (trail[q] >= 0 && trail[q] != i) possible[trail[q]] = true;
            }
            for (int j = 0; j < n; ++j)
                if (i != j && distance(player[i].pos, player[j].pos) <= 2) possible[j] = true;
        }
    }
    bool seen[4]{};
    for (int i = 0; i < n; ++i) {
        int id, x, y;
        char dir;
        Player p;
        if (!(cin >> tag >> id >> x >> y >> dir >> p.length >> p.area >> p.deaths)
            || tag != "P" || id < 0 || id >= n || x < 0 || x >= w
            || y < 0 || y >= h || dirs.find(dir) == string_view::npos) return false;
        if (seen[id]) return false;
        seen[id] = true;
        p.pos = at(x + 1, y + 1);
        p.dir = int(dirs.find(dir));
        if (!player[id].pos) initial[id] = p.dir;
        if (p.deaths > player[id].deaths && !possible[id])
            usesReset[id] = true;
        if (player[id].area != p.area) lastChange = turn;
        player[id] = p;
    }
    return readGrid(owner, "OWNER") && readGrid(trail, "TRAIL")
        && (cin >> tag) && tag == "END";
}

// 正后方的格子要绕两步，其他方向取曼哈顿距离。
int arrival(int from, int dir, int c) {
    int d = distance(from, c);
    if (d && c == from - d * step[dir]) d += 2;
    return d;
}

struct Reset {
    int time = Inf, move = -1;
    void offer(int t, int d) {
        if (t < time) { time = t; move = d; }
    }
};

// 阵亡保留领地。比较撞墙、踩已有轨迹、在外面绕一格小圈的预计回城时间。
Reset resetRoute(int id) {
    auto p = player[id];
    Reset r;
    for (int d = 0; d < 4; ++d) if (d != (p.dir ^ 2)) {
        int q = p.pos + step[d];
        if (owner[q] == Wall || trail[q] == id) return {1, d};
        int x = q % S, y = q / S;
        r.offer(1 + min({x, w + 1 - x, y, h + 1 - y}), d);
        if (owner[q] != id) {
            r.offer(5, d);
            for (int e = 0; e < 4; ++e) if (e != (d ^ 2)) {
                int v = q + step[e];
                if (trail[v] == id) r.offer(2, d);
                if (owner[v] == Wall || owner[v] == id) continue;
                for (int f = 0; f < 4; ++f)
                    if (trail[v + step[f]] == id) r.offer(3, d);
            }
        }
    }
    return r;
}

void prepare() {
    fill_n(collision, Size, false);
    int start = player[me].pos;
    for (int i = 0; i < n; ++i) if (i != me) {
        auto p = player[i];
        for (int d = 0; d < 4; ++d) if (d != (p.dir ^ 2)) {
            int q = p.pos + step[d];
            collision[q] = true;
            if (q == start) collision[p.pos] = true; // 对穿
        }
    }
    int warp[4];
    for (int i = 0; i < n; ++i) {
        warp[i] = usesReset[i] ? resetRoute(i).time : Inf;
        if (player[i].length > 15) warp[i] += 3;
    }
    deadline = Inf;
    for (int y = 1; y <= h; ++y) {
        land[y] = line[y] = 0;
        for (int x = 1; x <= w; ++x) {
            int c = at(x, y);
            int t = Inf;
            for (int i = 0; i < n; ++i) if (i != me) {
                auto p = player[i];
                t = min(t, arrival(p.pos, p.dir, c));
                t = min(t, warp[i] + arrival(spawn[i], initial[i], c));
            }
            danger[c] = t;
            if (owner[c] == me) land[y] |= bit(x);
            if (trail[c] == me) {
                line[y] |= bit(x);
                deadline = min(deadline, t);
            }
            // 夺取对手的地还能降低对方得分；边界格无法靠包围拿下。
            if (owner[c] == me || protection[c] >= 0) value[c] = 0;
            else if (owner[c] < 0) value[c] = 1;
            else value[c] = n == 2 ? 2.15f : 1.4f;
            if (x == 1 || x == w || y == 1 || y == h) value[c] *= 1.35f;
        }
    }
}

// 按裁判规则从四边泛洪。每个队列元素是一行里一段连续的空格，最多入队一次。
float capture() {
    struct Run { Mask cells; int y; };
    Run queue[Size];
    Mask free[S]{};
    int tail = 0;
    auto visit = [&](int y, Mask seeds) {
        Mask &row = free[y];
        while (Mask hits = seeds & row) {
            Mask seed = hits & -hits;
            // 找到种子左右最近的 0 位。第 0 位和第 w+1 位始终为 0。
            Mask left = bit_floor(~row & (seed - 1));
            Mask right = (row + seed) & ~row;
            Mask run = row & (right - left);
            row ^= run;
            queue[tail++] = {run, y};
        }
    };
    for (int y = 1; y <= h; ++y) {
        free[y] = all & ~(land[y] | line[y]);
        visit(y, y == 1 || y == h ? all : bit(1) | bit(w));
    }
    for (int i = 0; i < tail; ++i) {
        auto [cells, y] = queue[i];
        visit(y - 1, cells);
        visit(y + 1, cells);
    }
    float gain = 0;
    for (int y = 1; y <= h; ++y)
        for (Mask m = free[y] | line[y]; m; m &= m - 1)
            gain += value[at(countr_zero(m), y)];
    return gain;
}

struct Paths {
    int dist[Size], first[Size], cells[Size], count;
    int home;

    // 广搜的第一步不能掉头；之后的最短路不会原路折返。
    void search(int id, bool inside = false) {
        auto p = player[id];
        fill_n(dist, Size, Inf);
        dist[p.pos] = 0;
        first[p.pos] = -1;
        cells[0] = p.pos;
        count = 1;
        home = -1;
        for (int j = 0; j < count; ++j) {
            int c = cells[j];
            for (int d = 0; d < 4; ++d) {
                int q = c + step[d];
                if (owner[q] == Wall || trail[q] == id || dist[q] != Inf) continue;
                if (j == 0 && (d == (p.dir ^ 2) || (id == me && collision[q]))) continue;
                if (inside && owner[q] != id) continue;
                dist[q] = dist[c] + 1;
                first[q] = j == 0 ? d : first[c];
                cells[count++] = q;
                if (home < 0 && owner[q] == id) {
                    home = q;
                    if (id != me) return;  // 对手只需要最早回到领地的时间
                }
            }
        }
    }
};

int cut(const Paths &paths, int horizon) {
    Reset reset = resetRoute(me);
    int best = -1, bestTime = horizon + 1;
    for (int i = 0; i < n; ++i) if (i != me && player[i].length) {
        int target = -1, fromSpawn = Inf;
        for (int j = 1; j < paths.count; ++j) {
            int c = paths.cells[j];
            if (trail[c] == i) { target = c; break; }
        }
        int t = target < 0 ? Inf : paths.dist[target];
        if (t == 1) return paths.first[target];
        if (t > reset.time + 1) {
            for (int c = 0; c < Size; ++c) if (trail[c] == i) {
                int a = arrival(spawn[me], initial[me], c);
                // 复活落在轨迹上不会切断，必须移动进入该格。
                fromSpawn = min(fromSpawn, reset.time + (a ? a : 4));
            }
        }
        if (min(t, fromSpawn) >= bestTime) continue;
        Paths rival;
        rival.search(i);
        int back = rival.home < 0 ? Inf : rival.dist[rival.home];
        // 同一回合先切线再圈地。混战中避免为小收益放弃自己的长轨迹。
        bool pursue = n == 2 || t <= 8 || t + 4 <= back;
        bool valuable = n == 2 || (player[i].length >= 13 && fromSpawn <= 11
                                  && player[i].area + 220 >= player[me].area);
        if (t < bestTime && t <= back && t <= deadline && pursue) {
            best = paths.first[target];
            bestTime = t;
        } else if (fromSpawn < bestTime && fromSpawn <= back && valuable
                   && player[i].length >= player[me].length * (n == 2 ? .92f : 1.7f)) {
            best = reset.move;
            bestTime = fromSpawn;
        }
    }
    return best;
}

struct Planner {
    float score = -1;
    int move = -1, evaluated = 0;
    int remaining = turns - turn;
    // 两个上限分别限制泛洪成本和找不到闭环时的搜索成本。
    int stepsLeft = 350000;
    static constexpr int limit = 1000;

    void consider(int first, int travel, int length, int safe) {
        ++evaluated;
        float gain = capture();
        // 在领地内赶路时仍能改道，所以只计一半路程；出境后必须抢先收线。
        int margin = safe - length - travel / 2;
        float risk = margin > 0 ? 1.f : margin == 0 ? .57f : margin == -1 ? .31f : .12f;
        int total = travel + length;
        float s = gain * risk / (total + min(30.f, player[me].length * .85f) + 2.f);
        if (remaining <= 25) s = gain * risk / (1.f + .025f * total);
        if (s > score) {
            score = s;
            move = first;
        }
    }

    // 分段枚举直线、L 形和 U 形路线。每次转弯递归后撤销本段的模拟轨迹。
    void ray(int from, int d, int bends, int first, int travel, int length, int safe) {
        int c = from;
        while (travel + length < remaining && evaluated < limit && stepsLeft > 0) {
            --stepsLeft;
            int q = c + step[d], y = q / S;
            Mask b = bit(q % S);
            if (owner[q] == Wall || (line[y] & b)) break;
            ++length;
            if (owner[q] == me) {
                consider(first, travel, length, min(safe, danger[q]));
                break;
            }
            safe = min(safe, danger[q]);
            if (length + travel / 2 > safe + 2) break;
            c = q;
            line[y] |= b;
            if (bends > 0) {
                ray(c, (d + 1) % 4, bends - 1, first, travel, length, safe);
                ray(c, (d + 3) % 4, bends - 1, first, travel, length, safe);
            }
        }
        while (c != from) {
            line[c / S] ^= bit(c % S);
            c -= step[d];
        }
    }

    void plan(const Paths &paths) {
        auto p = player[me];
        for (int j = 0; j < paths.count && evaluated < limit; ++j) {
            int c = paths.cells[j], travel = paths.dist[c];
            if ((j && p.length) || travel > 25) break;
            for (int d = 0; d < 4; ++d) {
                int q = c + step[d];
                if (j == 0 && (d == (p.dir ^ 2) || collision[q])) continue;
                if (owner[q] == me && !p.length) continue;
                ray(c, d, 2, j ? paths.first[c] : d, travel, 0, deadline);
            }
        }
    }
};

// 单挑领先时沿着己方边界贴防，缩小对方能安全圈地的范围。
int shadow(const Paths &paths) {
    auto enemy = player[1 - me];
    int best = -1;
    float score = -Inf;
    for (int j = 1; j < paths.count; ++j) {
        int c = paths.cells[j];
        int t = paths.dist[c];
        if (t > 32) break;
        int d = distance(c, enemy.pos);
        float s = -d - t * .26f;
        if (s > score) {
            score = s;
            best = paths.first[c];
        }
    }
    if (score < -10.f) return -1;
    return best;
}

int decide() {
    prepare();
    auto p = player[me];
    Paths paths;
    paths.search(me);
    Planner planner;
    // 反复互切而双方长期没有进账时，先收一个小圈，再恢复远距离追击。
    if (n == 2 && p.deaths > 0 && p.area <= player[1 - me].area && turn - lastChange >= 100)
        planner.remaining = min(planner.remaining, max(1, 24 - p.length));
    if (p.length && paths.home >= 0 && planner.remaining == 1 && paths.dist[paths.home] == 1)
        return paths.first[paths.home];

    int attack = cut(paths, planner.remaining);
    if (attack >= 0) return attack;
    if (p.length) {
        // 没有余量时直接走最短路，弯曲狭道也能返回。
        if (paths.home >= 0 && paths.dist[paths.home] >= deadline - 1)
            return paths.first[paths.home];
    } else {
        paths.search(me, true);
        if (n == 2 && p.area - player[1 - me].area > 35 + (turns - turn) * .42f) {
            int follow = shadow(paths);
            if (follow >= 0) return follow;
        }
    }
    planner.plan(paths);
    if (planner.score > 0) return planner.move;

    if (p.length && paths.home >= 0) return paths.first[paths.home];
    if (!p.length) {
        paths.search(me);
        for (int j = 1; j < paths.count; ++j) {
            int c = paths.cells[j];
            if (value[c] > 0) return paths.first[c];
        }
    }
    if (paths.count > 1) return paths.first[paths.cells[1]];
    for (int d = 0; d < 4; ++d) {
        int q = p.pos + step[d];
        if (d != (p.dir ^ 2) && owner[q] != Wall && trail[q] != me) return d;
    }
    return p.dir;
}
} // namespace

int main() {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    if (!readInit()) return 0;
    while (readTurn()) std::cout << turn << ' ' << dirs[decide()] << std::endl;
    return 0;
}
