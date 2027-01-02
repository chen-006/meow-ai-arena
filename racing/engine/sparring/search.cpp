// 参考程序：每回合用裁判同款物理做随机搜索（演化一条 7 回合的动作序列），别的车按"补偿漂移直奔圈点"预测。单车
#pragma GCC optimize("O3")
#pragma GCC target("avx2,fma")
#include "race.hpp"
#include <cstdio>
#include <chrono>
#include <cstring>
using namespace race; typedef std::chrono::steady_clock Clk;
#ifndef MSB
#define MSB 55
#endif
#ifndef AGG
#define AGG 0.
#endif
static unsigned long long S = 88172645463325252ull; static double rnd() { S ^= S << 7; S ^= S >> 9; return (S >> 11) * (1. / 9007199254740992.); }
#ifndef HOR
#define HOR 7
#endif
#ifndef LEAD
#define LEAD 2.5
#endif
#ifndef FACE
#define FACE 250
#endif
#ifndef NXT
#define NXT 0.
#endif
constexpr int D = HOR; struct Gene { double a[D]; int w[D]; };
static Order go(const Race& r, int i) { const Pod& p = r.q[i]; const V t = r.target(p) - p.v * 3; const double c = dot(unit(t - p.p), p.u); return {int(t.x) + (int(t.x) == int(p.p.x)), int(t.y), c < 0 ? 0 : 200}; }
int main() {
    int laps, n, P; if (scanf("%d%d", &laps, &n) != 2) return 0; std::vector<V> t(n); for (V& c : t) if (scanf("%lf%lf", &c.x, &c.y) != 2) return 0; if (scanf("%d", &P) != 1) return 0;
    std::vector<int> team(P); for (int i = 0; i < P; i++) team[i] = i; Race w; w.init(t, laps, team, true); int nx[MAXP]; for (int& x : nx) x = 1; Gene best{}; bool have = false; Pod mine; double sim = 0, tot = 0;
    for (int turn = 0;; turn++) {
        for (int i = 0; i < P; i++) { int x, y, vx, vy, a, c; if (scanf("%d%d%d%d%d%d", &x, &y, &vx, &vy, &a, &c) != 6) return 0; Pod& p = w.q[i]; if (c < 0) { p.state = RETIRED; continue; }
            if (c != nx[i]) { p.passed++; nx[i] = c; w.age[i] = 0; } else if (turn) w.age[i]++; p.p = {double(x), double(y)}; p.v = {double(vx), double(vy)}; if (a >= 0) p.u = {std::cos(a * PI / 180), std::sin(a * PI / 180)}; else p.u = unit(w.target(p) - p.p); }
        const auto T0 = Clk::now(); w.turn = turn; if (turn) { w.q[0].cooldown = mine.cooldown; w.q[0].boost = mine.boost; w.q[0].u = dot(w.q[0].u, mine.u) > .99 ? mine.u : w.q[0].u; }
        auto run = [&](const Gene& g, Order* first) { Race r = w; double s = 0; const int me = r.q[0].passed;
            for (int d = 0; d < D; d++) { Order o[MAXP]; for (int i = 1; i < P; i++) if (!r.q[i].state) o[i] = go(r, i);
                const Pod& p = r.q[0]; const double ca = std::cos(g.a[d]), sa = std::sin(g.a[d]); const V u = {ca * p.u.x - sa * p.u.y, sa * p.u.x + ca * p.u.y}; o[0] = {int(p.p.x + u.x * 20000), int(p.p.y + u.y * 20000), g.w[d]}; if (!d && first) *first = o[0];
                if (r.step(o) >= 0) return -1e18; if (r.q[0].state == FINISHED) return 1e7 - d * 1e5; }
            const Pod& p = r.q[0]; const V c = r.target(p), nxt = r.cp[(p.passed + 2) % r.n]; const V f = p.p + p.v * LEAD;
            s = (p.passed - me) * 12000. - std::sqrt(len2(c - f)) + FACE * dot(p.u, unit(c - p.p)) - NXT * std::sqrt(len2(nxt - f)); if (g.w[0] == SHIELD) s -= 150; if (AGG > 0) { double b = 1e18; int k = 0; for (int i = 1; i < P; i++) if (!r.q[i].state) { double z = -(r.q[i].passed - w.q[i].passed) * 12000. + std::sqrt(r.gap(r.q[i])); if (z < b) b = z, k = i; } if (k) s += AGG * b; }
            return s; };
        Gene pop[8]; double val[8]; int m = 0; auto fresh = [&] { Gene g; for (int d = 0; d < D; d++) { g.a[d] = (rnd() * 2 - 1) * .3141592; if (rnd() < .3) g.a[d] = g.a[d] > 0 ? .3141592 : -.3141592; g.w[d] = rnd() < .75 ? 200 : int(rnd() * 200); } return g; };
        if (have) { Gene g = best; memmove(g.a, g.a + 1, sizeof(double) * (D - 1)); memmove(g.w, g.w + 1, sizeof(int) * (D - 1)); g.a[D - 1] = 0; g.w[D - 1] = 200; pop[m++] = g; } while (m < 8) pop[m++] = fresh();
        if (!turn) for (auto& g : pop) g.a[0] = 0; for (int i = 0; i < 8; i++) val[i] = run(pop[i], nullptr); double cnt = 8;
        while (std::chrono::duration<double, std::milli>(Clk::now() - T0).count() < MSB) for (int rep = 0; rep < 16; rep++) { Gene g = rnd() < .1 ? fresh() : pop[int(rnd() * 8)]; const double amp = rnd() < .5 ? .3 : .08;
                for (int k = 1 + int(rnd() * 3); k--;) { const int d = int(rnd() * D); if (rnd() < .6) g.a[d] = std::max(-.3141592, std::min(.3141592, g.a[d] + (rnd() * 2 - 1) * amp)); else { const double z = rnd(); g.w[d] = z < .5 ? 200 : z < .9 ? int(rnd() * 200) : z < .97 ? SHIELD : BOOST; } } if (!turn) g.a[0] = 0;
                const double v = run(g, nullptr); ++cnt; int j = 0; for (int i = 1; i < 8; i++) if (val[i] < val[j]) j = i; if (v > val[j]) val[j] = v, pop[j] = g; }
        int j = 0; for (int i = 1; i < 8; i++) if (val[i] > val[j]) j = i; best = pop[j]; have = true; Order o; run(best, &o); sim += cnt; ++tot;
        Race r = w; Order z[MAXP]; z[0] = o; for (int i = 1; i < P; i++) if (!r.q[i].state) z[i] = go(r, i); r.step(z); mine = r.q[0]; if (turn % 50 == 0) fprintf(stderr, "%d 平均 %.0f 次\n", turn, sim / tot);
        if (o.power == SHIELD) printf("%d %d SHIELD\n", o.x, o.y); else if (o.power == BOOST) printf("%d %d BOOST\n", o.x, o.y); else printf("%d %d %d\n", o.x, o.y, o.power); fflush(stdout);
    }
}
