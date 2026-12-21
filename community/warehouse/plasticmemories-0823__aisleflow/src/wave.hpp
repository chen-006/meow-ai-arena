#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <vector>

// Four equivalent views of the same board. The query chooses the axis that
// fits many cells in a word, and mirrors it to scan from goal toward robot.
class Wave {
    using Word = std::uint64_t;
    static constexpr int Extra = 20;
    static constexpr int Padded = 200 + 2 * Extra + 2;
    using Row = std::array<Word, 5>;
    Row board[4][Padded]{};
    int w, h;

    // Any walk between two cells has length Manhattan + 2*k, where k
    // counts steps away from the destination. Each row of reach[k] holds
    // all cells that can reach the goal using at most k such steps.
    template <int N> struct Band {
        using Lane = std::array<Word, N>;
        Lane reach[Extra + 1][Padded];
        Lane walkable[Padded];

        static bool has(const Lane& line, int i) {
            return unsigned(i) < 64u * N && (line[i / 64] & (Word(1) << (i % 64)));
        }

        // Within every horizontal run of walkable cells, flood from
        // the leftmost seed to its right. These are the carry-out bits
        // of adding the seed to the open mask, with walls cutting carry.
        static Lane spread(const Lane& mask, Lane seed) {
            Word carry = 0;
            for (int m = 0; m < N; ++m) {
                Word free = mask[m], s = seed[m] & free;
                seed[m] = free & (s | ~(free + s + carry));
                carry = seed[m] >> 63;
            }
            return seed;
        }

        static int rank(int d, int width) {
            return d == -width ? 0 : d == 1 ? 1 : d == width ? 2 : 3;
        }

        // Follow the first feasible direction at the least feasible cost.
        // A shortest path contains a shortest suffix after every move.
        void trace(int p, int z, int x, int horizontal, int vertical, int w, int k, int n,
                   std::vector<int>& path) const {
            path.resize(n);
            while (k > 0) {
                for (int d : {-w, 1, w, -1}) {
                    int nextK = k - (d == horizontal || d == vertical);
                    int nextZ = z + (d == vertical) - (d == -vertical);
                    int nextX = x + (d == horizontal) - (d == -horizontal);
                    if (has(reach[nextK][nextZ], nextX)) {
                        x = nextX;
                        z = nextZ;
                        k = nextK;
                        p += d;
                        path[--n] = p;
                        break;
                    }
                }
            }
            // The monotone tail has at most two candidate directions.
            const bool yFirst = rank(-vertical, w) < rank(-horizontal, w);
            while (n > 0) {
                if (yFirst ? has(reach[0][z - 1], x) : !has(reach[0][z], x - 1)) {
                    p -= vertical;
                    --z;
                } else {
                    p -= horizontal;
                    --x;
                }
                path[--n] = p;
            }
        }

        // -1 means the next wider band or the exact general solver is needed.
        int search(const Row* rows, int sign, int horizontal, int vertical, int w, int p, int sx,
                   int dx, int dy, int limit, int inf, std::vector<int>* path) {
            const int direct = dx + dy;
            const int available = (limit - direct) / 2;
            const int budget = std::min({Extra, available, (64 * N - 1 - dx) / 2});
            const int lo = std::max(0, sx + budget - (64 * N - 1));
            const int offset = lo % 64, chunk = lo / 64;
            sx -= lo;
            auto load = [&](int v) {
                const Row& row = rows[v * sign];
                Lane out;
                for (int i = 0; i < N; ++i)
                    out[i] = (row[chunk + i] >> offset) |
                             (offset ? row[chunk + i + 1] << (64 - offset) : 0);
                return out;
            };
            const int first = Extra + 1, last = first + dy;
            Lane seed{};
            seed[(sx - dx) / 64] = Word(1) << ((sx - dx) % 64);
            reach[0][first - 1] = {};
            for (int z = first; z < last; ++z) {
                walkable[z] = load(z - first);
                reach[0][z] = seed = spread(walkable[z], seed);
            }
            // A robot can leave even if its own cell was just blocked.
            walkable[last] = load(dy);
            walkable[last][sx / 64] |= Word(1) << (sx % 64);
            reach[0][last] = spread(walkable[last], seed);
            if (has(reach[0][last], sx)) {
                if (path) trace(p, last, sx, horizontal, vertical, w, 0, direct, *path);
                return direct;
            }

            // Allow overshoot on either axis. Padding is inaccessible.
            for (int z = last + 1; z <= last + budget; ++z) {
                walkable[z] = load(z - first);
                reach[0][z] = spread(walkable[z], reach[0][z - 1]);
            }
            for (int k = 1; k <= budget; ++k) {
                int start = first - k;
                walkable[start] = load(-k);
                Lane* prev = reach[k - 1];
                Lane* now = reach[k];
                Lane carried{};
                now[start - 1] = {};
                for (int z = start; z <= last + budget - k; ++z) {
                    // Free continuation from previous row, or use one
                    // detour entering from the right or the next row.
                    for (int i = 0; i < N; ++i) {
                        Word r = prev[z][i];
                        carried[i] |= r | (r >> 1) | prev[z + 1][i];
                        if (i + 1 < N) carried[i] |= prev[z][i + 1] << 63;
                    }
                    now[z] = carried = spread(walkable[z], carried);
                }
                if (has(now[last], sx)) {
                    int n = direct + 2 * k;
                    if (path) trace(p, last, sx, horizontal, vertical, w, k, n, *path);
                    return n;
                }
            }
            return budget == available ? inf : -1;
        }
    };
    Band<1> narrow;
    Band<2> medium;
    Band<4> wide;

  public:
    Wave(int width, int height) : w(width), h(height) {}

    void update(int x, int y, bool passable) {
        auto set = [&](int mode, int a, int b) {
            Word& word = board[mode][b + Extra][a >> 6];
            Word mask = Word(1) << (a & 63);
            if (passable)
                word |= mask;
            else
                word &= ~mask;
        };
        set(0, x, y);
        set(1, w - 1 - x, y);
        set(2, y, x);
        set(3, h - 1 - y, x);
    }

    int solve(int p, int sx, int sy, int gx, int gy, int limit, int inf, std::vector<int>* path) {
        int dx = std::abs(gx - sx), dy = std::abs(gy - sy);
        // Keep room on both ends for small detours, then minimize the
        // number of rows swept. A wider band retries larger offsets.
        const int span = std::min(dx, dy);
        const int cap = span <= 51 ? 51 : span <= 99 ? 99 : 199;
        bool transposed = dx > cap || (dy <= cap && dy > dx);
        if (transposed) {
            std::swap(dx, dy);
            std::swap(sx, sy);
            std::swap(gx, gy);
        }
        const bool mirror = sx < gx;
        const int sign = sy < gy ? -1 : 1;
        int horizontal = transposed ? w : 1;
        int vertical = sign * (transposed ? 1 : w);
        if (mirror) {
            sx = (transposed ? h : w) - 1 - sx;
            horizontal = -horizontal;
        }
        const Row* rows = board[2 * transposed + mirror] + Extra + gy;
        auto use = [&](auto& band) {
            return band.search(rows, sign, horizontal, vertical, w, p, sx, dx, dy, limit, inf,
                               path);
        };
        if (dx <= 51) {
            int d = use(narrow);
            if (d >= 0 || dx <= 63 - 2 * Extra) return d;
        }
        if (dx <= 99) {
            int d = use(medium);
            if (d >= 0 || dx <= 127 - 2 * Extra) return d;
        }
        return use(wide);
    }
};
