#pragma once
#include "wave.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

// Row-major index. The input checker enforces a permanent wall around
// the map, so all four neighbors of any robot or walkable cell exist.
using Cell = int;
constexpr int Inf = 100000000;
using Steps = std::vector<Cell>;

struct Route {
    Cell at = -1, goal = -1;
    int version = -1;
    Steps remaining; // stored backwards, next move at back()
};

class Floor {
    Wave wave;
    struct Change {
        Cell p;
        bool opening;
    };
    std::vector<Change> changes;
    std::vector<int> chargerDistance, baseDistance;
    std::vector<Cell> chargeStep, chargeOwner, region;
    int chargeVersion = -1, lastOpening = 0;

    // Scratch arrays shared by the routing queries.
    std::vector<Cell> queue, parent;
    std::vector<unsigned> seen;
    unsigned stamp = 0;
    int splitVersion = -1;

    void nextStamp() {
        splitVersion = -1;
        if (++stamp == 0) {
            std::fill(seen.begin(), seen.end(), 0);
            stamp = 1;
        }
    }

    // Exact FIFO search for large detours and disconnected regions.
    int bfs(Cell from, Cell to, int limit, Steps* path) {
        nextStamp();
        queue[0] = from;
        seen[from] = stamp;
        int head = 0, tail = 1;
        for (int length = 1; head < tail && length <= limit; ++length) {
            const int end = tail;
            while (head < end) {
                Cell p = queue[head++];
                for (int d : offsets) {
                    Cell q = p + d;
                    if (!open[q] || seen[q] == stamp) continue;
                    seen[q] = stamp;
                    parent[q] = p;
                    if (q == to) {
                        if (path)
                            for (; q != from; q = parent[q]) path->push_back(q);
                        return length;
                    }
                    queue[tail++] = q;
                }
            }
        }
        // An exhausted queue certifies a whole open component. Retain
        // the cut until these marks are reused or the topology changes.
        if (head == tail && open[from]) splitVersion = version();
        return Inf;
    }

    bool valid(const Route& r) const {
        if (r.version == version()) return true;
        if (r.version < 0) return false;
        if (r.remaining.empty()) return lastOpening <= r.version;

        // Removing edges cannot beat an intact canonical path. Any better
        // or equally short alternative created by opening a cell must fit
        // through at least one newly opened cell within this length.
        bool removed = false;
        for (int v = r.version; v < version(); ++v) {
            auto [p, opening] = changes[v];
            if (taxi(r.at, p) + taxi(p, r.goal) > int(r.remaining.size())) continue;
            if (opening) return false;
            removed = true;
        }
        if (removed)
            for (Cell p : r.remaining)
                if (!open[p]) return false;
        return true;
    }

  public:
    const int w, h, size;
    const std::array<int, 4> offsets;
    std::vector<unsigned char> xs, ys;
    std::vector<char> tile, open, occupied;
    std::vector<int> reserved;
    std::vector<Cell> chargers;
    int liveChargers = 0;

    Floor(int width, int height)
        : wave(width, height), w(width), h(height), size(w * h), offsets{-w, 1, w, -1}, xs(size),
          ys(size), tile(size), open(size), occupied(size), reserved(size) {
        queue.resize(size);
        parent.resize(size);
        seen.resize(size);
        chargerDistance.resize(size);
    }

    void row(int y, const std::string& line) {
        for (int x = 0; x < w; ++x) {
            Cell p = y * w + x;
            xs[p] = static_cast<unsigned char>(x);
            ys[p] = static_cast<unsigned char>(y);
            tile[p] = line[x];
            open[p] = line[x] != '#';
            if (open[p]) wave.update(x, y, true);
            if (line[x] == 'C') {
                chargers.push_back(p);
                ++liveChargers;
            }
        }
    }

    Cell locate(int x, int y) const {
        if (x < 0 || x >= w || y < 0 || y >= h || tile[y * w + x] == '#') return -1;
        return y * w + x;
    }

    int version() const { return int(changes.size()); }

    bool setOpen(Cell p, bool value) {
        if (p == -1 || open[p] == value) return false;
        open[p] = value;
        wave.update(xs[p], ys[p], value);
        if (tile[p] == 'C') liveChargers += value ? 1 : -1;
        changes.push_back({p, value});
        if (value) lastOpening = version();
        return true;
    }

    int taxi(Cell p, Cell q) const { return std::abs(xs[p] - xs[q]) + std::abs(ys[p] - ys[q]); }

    int distance(Cell from, Cell to, int limit = Inf, Steps* path = nullptr) {
        if (path) path->clear();
        if (limit < 0) return Inf;
        if (from == to) return 0;
        if (!open[to] || region[from] != region[to]) return Inf;
        // Only open endpoints obey the undirected component test.
        if (splitVersion == version() && open[from] &&
            (seen[from] == stamp) != (seen[to] == stamp)) return Inf;
        const int direct = taxi(from, to);
        if (direct > limit) return Inf;
        int result = wave.solve(from, xs[from], ys[from], xs[to], ys[to], limit, Inf, path);
        if (result >= 0) return result;
        return bfs(from, to, limit, path);
    }

    Cell next(Route& route, Cell from, Cell goal) {
        if (route.at != from || route.goal != goal || !valid(route)) {
            distance(from, goal, Inf, &route.remaining);
            route.at = from;
            route.goal = goal;
        }
        route.version = version();
        return route.remaining.empty() ? -1 : route.remaining.back();
    }

    void prepare() {
        // Static walls never open. Label each component reached from a
        // starting robot just once. Even rescue returns to the same cell.
        region.assign(size, -1);
        for (Cell seed = 0; seed < size; ++seed) {
            if (!occupied[seed] || region[seed] != -1) continue;
            int end = 0;
            region[seed] = seed;
            queue[end++] = seed;
            for (int i = 0; i < end; ++i) {
                for (int d : offsets) {
                    Cell q = queue[i] + d;
                    if (tile[q] == '#' || region[q] != -1) continue;
                    region[q] = seed;
                    queue[end++] = q;
                }
            }
        }

        // Unobstructed base routes certify the minimum distance to a
        // station even after the topology changes elsewhere.
        baseDistance.assign(size, Inf);
        chargeStep.resize(size);
        chargeOwner.resize(size);
        int head = 0, tail = 0;
        for (Cell c : chargers) {
            baseDistance[c] = 0;
            chargeStep[c] = chargeOwner[c] = c;
            queue[tail++] = c;
        }
        // Each BFS layer is grouped by originating station in row-major order.
        while (head < tail) {
            Cell p = queue[head++];
            for (int d : offsets) {
                Cell q = p + d;
                if (tile[q] != '#' && baseDistance[q] == Inf) {
                    baseDistance[q] = baseDistance[p] + 1;
                    chargeStep[q] = p;
                    chargeOwner[q] = chargeOwner[p];
                    queue[tail++] = q;
                }
            }
        }
    }

    int lowerReserve(Cell pick, Cell drop) const {
        if (region[pick] == -1 || region[pick] != region[drop]) return Inf;
        return std::max(baseDistance[pick], taxi(pick, drop) + baseDistance[drop]);
    }

    bool intact(Cell p) const {
        Cell dest = chargeOwner[p];
        if (!open[dest]) return false;
        while (p != dest) {
            p = chargeStep[p];
            if (!open[p]) return false;
        }
        return true;
    }

    // For a small station list, start with the best Manhattan lower
    // bound and test only contenders that can still improve the result.
    std::pair<Cell, int> nearest(Cell p, int limit, bool excludeBusy) {
        Cell first = -1;
        int bestLower = Inf;
        for (Cell c : chargers) {
            if (!open[c] || (excludeBusy && reserved[c])) continue;
            int d = taxi(p, c);
            if (d < bestLower) {
                bestLower = d;
                first = c;
            }
        }
        if (bestLower > limit || first == -1) return {-1, Inf};
        int best = distance(p, first, limit);
        Cell where = best == Inf ? -1 : first;
        if (best == bestLower) return {where, best};
        for (Cell c : chargers) {
            if (c == first || !open[c] || (excludeBusy && reserved[c])) continue;
            int bound = std::min(limit, best - (c > where));
            if (taxi(p, c) > bound) continue;
            int d = distance(p, c, bound);
            if (d != Inf) {
                best = d;
                where = c;
            }
        }
        return {where, best};
    }

    // A blocked canonical route may have an equally short alternative.
    // Walk the descending edges of the static distance field, visiting
    // each cell once. The explicit stack also handles long winding aisles.
    bool hasDescent(Cell p) {
        if (!baseDistance[p]) return open[p];
        nextStamp();
        int n = 0;
        queue[n++] = p;
        while (n) {
            Cell v = queue[--n];
            int next = baseDistance[v] - 1;
            for (int d : offsets) {
                Cell q = v + d;
                if (baseDistance[q] != next || !open[q] || seen[q] == stamp) continue;
                if (!next) return true;
                seen[q] = stamp;
                queue[n++] = q;
            }
        }
        return false;
    }

    // Simultaneous reverse BFS for all open chargers. A blocked source
    // may leave but cannot be entered by the reverse wave.
    int toCharge(Cell p) {
        if (baseDistance[p] == Inf || !liveChargers) return Inf;
        if (version() == 0 || (chargeVersion != version() && (intact(p) || hasDescent(p))))
            return baseDistance[p];
        if (chargeVersion != version()) {
            chargeVersion = version();
            std::fill(chargerDistance.begin(), chargerDistance.end(), Inf);
            int head = 0, tail = 0;
            for (Cell c : chargers)
                if (open[c]) {
                    chargerDistance[c] = 0;
                    queue[tail++] = c;
                }
            while (head < tail) {
                Cell v = queue[head++];
                for (int d : offsets) {
                    Cell q = v + d;
                    if (open[q] && chargerDistance[q] == Inf) {
                        chargerDistance[q] = chargerDistance[v] + 1;
                        queue[tail++] = q;
                    }
                }
            }
        }
        if (open[p]) return chargerDistance[p];
        int best = Inf;
        for (int d : offsets)
            if (open[p + d]) best = std::min(best, chargerDistance[p + d] + 1);
        return best;
    }

    Cell chooseCharger(Cell from, int budget) {
        if (!liveChargers || baseDistance[from] == Inf) return -1;
        Cell original = chargeOwner[from];
        if ((!reserved[original] || baseDistance[from] > budget) && intact(from)) return original;
        if (chargers.size() <= 32) {
            Cell free = nearest(from, budget, true).first;
            return free == -1 ? nearest(from, Inf, false).first : free;
        }
        // Scan by increasing distance, then row-major. If the reserve
        // cannot be met, the legacy fallback even admits a busy charger.
        Cell fallback = -1;
        nextStamp();
        seen[from] = stamp;
        queue[0] = from;
        int head = 0, tail = 1;
        for (int dist = 0; head < tail; ++dist) {
            Cell free = -1, any = -1;
            const int end = tail;
            for (int i = head; i < end; ++i) {
                Cell p = queue[i];
                if (tile[p] != 'C' || !open[p]) continue;
                if (any == -1 || p < any) any = p;
                if (!reserved[p] && (free == -1 || p < free)) free = p;
            }
            if (dist <= budget && free != -1) return free;
            if (fallback == -1) fallback = any;
            if (dist >= budget && fallback != -1) return fallback;
            while (head < end) {
                Cell p = queue[head++];
                for (int d : offsets) {
                    Cell q = p + d;
                    if (open[q] && seen[q] != stamp) {
                        seen[q] = stamp;
                        queue[tail++] = q;
                    }
                }
            }
        }
        return fallback;
    }
};
