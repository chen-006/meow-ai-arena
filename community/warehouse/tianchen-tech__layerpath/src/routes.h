#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

namespace warehouse {
constexpr int inf = 1000000000;
using Word = std::uint64_t;

// A field is stored in coordinates relative to the goal. Both axes point
// from the goal towards the original start. Each bit denotes one cell.
struct Route {
    static constexpr int maxK = 20;
    int version = -1, goal = -1;
    int signX=1, signY=1, left=0, height=0, words=0, layers=0, rows=0;
    int remaining=0, afterStep=0, cached=-1;
    int x0=0, x1=0, y0=0, y1=0;
    std::unique_ptr<Word[]> field;
    int capacity = 0;
    bool fallback = false;
    std::vector<int> steps;
    size_t cursor = 0;
    void clear() { version = -1; }
    void reserve(int n) {
        if (n > capacity) {
            capacity = std::max(n, 512);
            field.reset(new Word[capacity]);
        }
    }
    void sidestep() {
        cached = -1;
        if (fallback) clear();
        else remaining = -1;
    }
    void advance() {
        cached = -1;
        if (fallback) ++cursor;
        else remaining = afterStep;
    }
    // x and y are signed projected coordinates, without the left padding.
    bool has(int x, int y, int k) const {
        int bit = x+left;
        if (k < 0 || y < -k || y+k > height || bit < 0 || bit >= 64*words) return false;
        return (field[(k*rows + y+left)*words + (bit>>6)] >> (bit&63)) & 1;
    }
};

class Grid {
    std::vector<int> xs, ys, queue, parent, depth, seen;
    int stamp = 0;
    std::vector<unsigned char> wall, blocked;
    std::vector<int> chargerDist;
    std::vector<int> affected;
    std::vector<unsigned char> stationCell;
    Route scratch;
    int chargerVersion = -1, repairs = 0;
    std::vector<int> changes;
    // Padding lets every window read up to four unaligned words per row.
    using Row = std::array<Word,10>;
    std::vector<Row> forward, reverse;
    static constexpr int pad = Route::maxK;
    void setBit(int p, bool value) {
        int x = xs[p], y = ys[p]+pad;
        auto update = [value](Row& line, int col) {
            Word bit = Word(1) << (col&63);
            if (value) line[1+(col>>6)] |= bit;
            else line[1+(col>>6)] &= ~bit;
        };
        update(forward[y], x);
        update(reverse[y], w-1-x);
    }

    // On a contiguous run of ones, adding a seed bit propagates a carry
    // to the end of the run. Other seeds in that run maintain the carry.
    // This computes horizontal reachability for all 64 cells at once.
    static Word spread(Word open, Word seed) {
        seed &= open;
        return open & (seed | ~(open + seed));
    }

    // If a path from goal to (x,y) uses k steps in negative directions,
    // its length is x+y+2k. Sweep positive directions for free, then take
    // one negative step from the preceding layer. First success is exact.
    template<int N>
    int sweep(int start, int goal, int dx, int dy, int budget, Route& r) {
        constexpr int width = 64*N;
        int K = std::min({pad, (width-1-dx)/2, budget});
        int sx = xs[start], sy = ys[start], tx = xs[goal], ty = ys[goal];
        int signX = sx < tx ? -1 : 1, signY = sy < ty ? -1 : 1;
        r.signX = signX;
        r.signY = signY;
        r.words = N;
        r.left = K;
        r.height = dy + K;
        int rows = r.rows = dy + 2*K + 1;
        r.reserve((K+1)*rows*N);
        Word* field = r.field.get() + K*N;
        const auto& image = signX > 0 ? forward : reverse;
        int first = 64 + (signX > 0 ? tx : w-1-tx) - K;
        int low = first >> 6, shift = first & 63;
        Word masks[(200+2*pad)*N];
        Word* mask = masks + K*N;
        for (int y = -K; y <= dy+K; ++y) {
            const Word* line = &image[ty+pad+signY*y][low];
            for (int j = 0; j < N; ++j)
                mask[y*N+j] = (line[j] >> shift) | (shift ? line[j+1] << (64-shift) : 0);
        }
        int bit = dx + K;
        for (int k = 0; k <= K; ++k) {
            Word incoming[N] = {};
            if (!k) incoming[0] = Word(1)<<K;
            for (int y = -k; y <= dy+K-k; ++y) {
                Word* row = field + y*N;
                Word carry = 0;
                for (int j = 0; j < N; ++j) {
                    Word seeds = incoming[j] | carry;
                    if (k) {
                        Word* prev = row - rows*N;
                        seeds |= prev[j+N];
                        if (y > -k) {
                            seeds |= prev[j] | (prev[j] >> 1);
                            if (j+1 < N) seeds |= prev[j+1] << 63;
                        }
                    }
                    Word v = spread(mask[y*N+j], seeds);
                    incoming[j] = row[j] = v;
                    carry = v>>63;
                }
            }
            if ((field[dy*N+(bit>>6)] >> (bit&63)) & 1) {
                r.remaining = r.layers = k;
                r.x0 = std::min(tx,sx)-k; r.x1 = std::max(tx,sx)+k;
                r.y0 = std::min(ty,sy)-k; r.y1 = std::max(ty,sy)+k;
                r.version = version;
                return dx+dy+2*k;
            }
            if (k < K) field += rows*N;
        }
        // Exhausted the caller's budget, or only the bit window?
        // The latter needs the unbounded-grid BFS below.
        return K == budget ? inf : -1;
    }

    // The largest possible grid has 40000 cells. Reset before signed overflow.
    void newSearch() {
        if (++stamp == inf) {
            std::fill(seen.begin(), seen.end(), 0);
            stamp = 1;
        }
    }

    // Fallback for mazes and disconnected regions. FIFO plus ordered
    // neighbors gives the same path as greedy descent on a reverse BFS.
    bool bfs(int start, int goal, int limit, Route& r) {
        int head = 0, tail = 0;
        queue[tail++] = start;
        seen[start] = stamp;
        depth[start] = 0;
        while (head < tail) {
            int p = queue[head++];
            int d = depth[p] + 1;
            if (d > limit) break;
            for (int delta : dirs) {
                int q = p + delta;
                if (seen[q] == stamp || wall[q]) continue;
                seen[q] = stamp;
                if (blocked[q]) continue;
                parent[q] = p;
                if (q == goal) {
                    for (; q != start; q = parent[q]) r.steps.push_back(q);
                    return true;
                }
                queue[tail++] = q;
                depth[q] = d;
            }
        }
        return false;
    }

    // Every path no longer than the chosen route stays in the rectangle
    // between its endpoints expanded by k. Changes outside cannot improve
    // the distance, alter a tie, or block any optimal suffix.
    bool valid(Route& r, int goal) const {
        if (r.version < 0 || r.goal != goal) return false;
        if (r.version == version) return true;
        if (r.fallback) return false;
        for (int i = r.version; i < version; ++i) {
            int c = changes[i];
            if (xs[c] >= r.x0 && xs[c] <= r.x1 && ys[c] >= r.y0 && ys[c] <= r.y1) return false;
        }
        r.version = version;
        return true;
    }

    int step(int p, int goal, Route& r) const {
        if (r.fallback) return r.cursor < r.steps.size() ? r.steps[r.cursor] : -1;
        int x = (xs[p]-xs[goal])*r.signX, y = (ys[p]-ys[goal])*r.signY;
        int k = r.remaining;
        if (k < 0) {
            // After a lateral move, the old field can still prove the
            // optimum if the complete new rectangle fits the watched area.
            k = 0;
            while (k <= r.layers && !r.has(x,y,k)) ++k;
            if (k > r.layers || x+k+r.left >= 64*r.words || y+k > r.height ||
                xs[p]-k<r.x0 || xs[p]+k>r.x1 || ys[p]-k<r.y0 || ys[p]+k>r.y1) return -2;
            r.remaining = k;
        }
        // A normal step follows a shortest path. Its suffix attains the
        // exact layer we just tested. Save it when that step actually lands.
        int u = k-(r.signY < 0), l = k-(r.signX < 0);
        int chosen;
        if (r.has(x,y-r.signY,u)) {
            r.afterStep = u;
            chosen = p-w;
        } else if (r.has(x+r.signX,y,k-(r.signX>0))) {
            r.afterStep = k-(r.signX>0);
            chosen = p+1;
        } else if (r.has(x,y+r.signY,k-(r.signY>0))) {
            r.afterStep = k-(r.signY>0);
            chosen = p+w;
        } else {
            r.afterStep = l;
            chosen = p-1;
        }
        return r.cached = chosen;
    }

    // Maintain the distance to any usable charger. After deleting a vertex,
    // invalidate just its descendants that lost ALL shortest predecessors.
    // Re-seed the invalidated region from its unaffected boundary, then
    // propagate decreases. A newly opened vertex needs only the last step.
    int adjacentMin(int p) const {
        return std::min({chargerDist[p-w], chargerDist[p+1],
                         chargerDist[p+w], chargerDist[p-1]});
    }

    void repair(int p, bool close) {
        affected.clear();
        if (close) {
            if (chargerDist[p] == inf) return;
            int tail = 1;
            queue[0] = p;
            depth[p] = chargerDist[p];
            chargerDist[p] = inf;
            for (int i = 0; i < tail; ++i) {
                int a = queue[i], d = depth[a]+1;
                for (int dir : dirs) {
                    int b = a+dir;
                    if (chargerDist[b] != d || adjacentMin(b) < d) continue;
                    depth[b] = d;
                    chargerDist[b] = inf;
                    queue[tail++] = b;
                }
            }
            for (int i = 1; i < tail; ++i) {
                int q = queue[i];
                int d = adjacentMin(q)+1;
                if (d < inf) {
                    chargerDist[q] = d;
                    affected.push_back(q);
                }
            }
        } else {
            int d = stationCell[p] ? 0 : adjacentMin(p)+1;
            if (d >= inf) return;
            chargerDist[p] = d;
            affected.push_back(p);
        }
        for (size_t i = 0; i < affected.size(); ++i) {
            if (i >= size_t(size)) {
                buildChargerDistances();
                return;
            }
            int a = affected[i], d = chargerDist[a]+1;
            for (int dir : dirs) {
                int b = a+dir;
                if (chargerDist[b] > d && open(b)) {
                    chargerDist[b] = d;
                    affected.push_back(b);
                }
            }
        }
    }

    void buildChargerDistances() {
        chargerVersion = version;
        std::fill(chargerDist.begin(), chargerDist.end(), inf);
        int tail = 0;
        for (int c : chargers) if (open(c)) {
            chargerDist[c] = 0;
            queue[tail++] = c;
        }
        for (int i = 0; i < tail; ++i) {
            int p = queue[i];
            for (int dir : dirs) {
                int q = p + dir;
                if (chargerDist[q] == inf && open(q)) {
                    chargerDist[q] = chargerDist[p] + 1;
                    queue[tail++] = q;
                }
            }
        }
    }

public:
    const int w, h, size;
    const std::array<int, 4> dirs;
    std::vector<int> chargers;
    int version = 0, available = 0;

    Grid(int width, int height, const std::vector<std::string>& rows)
        : w(width), h(height), size(w*h), dirs{-w, 1, w, -1} {
        forward.resize(h+2*pad); reverse.resize(h+2*pad);
        xs.resize(size); ys.resize(size); wall.resize(size); blocked.resize(size);
        depth.resize(size); queue.resize(size); parent.resize(size);
        chargerDist.resize(size); stationCell.resize(size); seen.resize(size);
        // Input validation guarantees a solid outer wall.
        for (int p = 0; p < size; ++p) {
            xs[p] = p % w;
            ys[p] = p / w;
            char c = rows[ys[p]][xs[p]];
            wall[p] = c == '#';
            if (!wall[p]) setBit(p,true);
            if (c == 'C') { chargers.push_back(p); stationCell[p] = 1; }
        }
        available = int(chargers.size());
    }

    int x(int p) const { return xs[p]; }
    int y(int p) const { return ys[p]; }
    int lower(int a, int b) const {
        return std::abs(xs[a]-xs[b]) + std::abs(ys[a]-ys[b]);
    }
    bool floor(int p) const { return !wall[p]; }
    bool open(int p) const { return !wall[p] && !blocked[p]; }
    int cell(int x, int y) const {
        if (x < 0 || y < 0 || x >= w || y >= h || wall[y*w+x]) return -1;
        return y*w+x;
    }
    void change(int p, bool close) {
        if (p < 0 || blocked[p] == close) return;
        blocked[p] = close;
        ++version; changes.push_back(p); setBit(p,!close);
        // Coalesce bursts: a long series without a query is cheaper
        // to handle by rebuilding once, on demand.
        if (chargerVersion >= 0) {
            if (++repairs > 32) chargerVersion = -1;
            else {
                chargerVersion = version;
                repair(p,close);
            }
        }
        if (stationCell[p])
            available += close ? -1 : 1;
    }

    int solve(int start, int goal, int limit, Route& r) {
        r.clear();
        r.goal = goal;
        r.cursor = 0;
        r.fallback = false;
        r.cached = -1;
        if (start == goal) return 0;
        if (!open(goal)) return inf;
        int dx = std::abs(xs[start]-xs[goal]), dy = std::abs(ys[start]-ys[goal]);
        if (dx+dy > limit) return inf;
        // A blocked start may leave but cannot be re-entered. Keep this
        // asymmetric case entirely in the forward BFS.
        if (open(start)) {
            int budget = (limit-dx-dy)/2;
            int len = dx <= 54 ? sweep<1>(start,goal,dx,dy,budget,r)
                    : dx <= 118 ? sweep<2>(start,goal,dx,dy,budget,r)
                    : sweep<4>(start,goal,dx,dy,budget,r);
            if (len >= 0) return len;
        }
        r.fallback = true;
        r.steps.clear();
        newSearch();
        if (bfs(start,goal,limit,r)) {
            std::reverse(r.steps.begin(),r.steps.end());
            r.version = version;
            return int(r.steps.size());
        }
        if (limit == inf) r.version = version;
        return inf;
    }

    int next(int p, int goal, Route& route) {
        if (valid(route,goal)) {
            if (route.cached != -1) return route.cached;
            int q = step(p,goal,route);
            if (q != -2) return q;
        }
        if (solve(p,goal,inf,route) == inf) return -1;
        return step(p,goal,route);
    }

    int nearestDistance(int p) {
        repairs = 0;
        if (chargerVersion != version) buildChargerDistances();
        if (open(p)) return chargerDist[p];
        int best = inf;
        for (int dir : dirs) best = std::min(best, 1 + chargerDist[p+dir]);
        return best;
    }

    // Try bounded point queries on sparse station sets; on dense maps
    // one outward BFS handles free stations and fallback queues together.
    int station(int start, int budget, const std::vector<int>& reserved) {
        if (!available) return -1;
        int nearestCost = nearestDistance(start);
        if (nearestCost == inf) return -1;
        if (chargers.size() <= 32) {
            int best = -1, limit = budget;
            for (int c : chargers) {
                if (!open(c) || reserved[c] || lower(start,c) > limit) continue;
                int d = solve(start,c,limit,scratch);
                if (d == inf) continue;
                if (d == nearestCost) return c;
                best = c;
                limit = d-1;
            }
            if (best != -1) return best;
            for (int c : chargers) {
                if (!open(c) || lower(start,c) > nearestCost) continue;
                if (solve(start,c,nearestCost,scratch) != inf) return c;
            }
        }
        newSearch();
        int tail = 0;
        seen[start] = stamp;
        depth[start] = 0;
        queue[tail++] = start;
        int nearest = -1, free = -1, best = inf, nearestD = inf;
        for (int i = 0; i < tail; ++i) {
            int p = queue[i], d = depth[p];
            if (d > best || (nearest != -1 && d > std::max(budget, nearestD))) break;
            if (reserved[p] >= 0 && open(p)) {
                if (nearest == -1 || (d == nearestD && p < nearest)) {
                    nearest = p;
                    nearestD = d;
                }
                if (!reserved[p] && d <= budget && (free == -1 || p < free)) {
                    best = d;
                    free = p;
                }
            }
            for (int dir : dirs) {
                int q = p + dir;
                if (seen[q] != stamp && open(q)) {
                    seen[q] = stamp;
                    depth[q] = d+1;
                    queue[tail++] = q;
                }
            }
        }
        return free == -1 ? nearest : free;
    }
};

} // namespace warehouse
