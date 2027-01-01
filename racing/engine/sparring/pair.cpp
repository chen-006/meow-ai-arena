// 参考程序：一个程序开两辆车（官方格式）。两辆车各自随机搜索，别的车按"补偿漂移直奔圈点"预测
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
constexpr int D = HOR; struct Gene { double a[D]; int w[D]; };
static Order go(const Race& r, int i) { const Pod& p = r.q[i]; const V t = r.target(p) - p.v * 3; const double c = dot(unit(t - p.p), p.u); return {int(t.x) + (int(t.x) == int(p.p.x)), int(t.y), c < 0 ? 0 : 200}; }
struct Car { Gene best{}; bool have = false;
    Order plan(const Race& w, int turn, double ms) {   // w.q[0] 是自己，q[1] 队友，q[2]、q[3] 对手
        const auto T0 = Clk::now(); auto run = [&](const Gene& g, Order* first) { Race r = w; const int me = r.q[0].passed;
            for (int d = 0; d < D; d++) { Order o[MAXP]; for (int i = 1; i < 4; i++) o[i] = go(r, i); const Pod& p = r.q[0]; const double ca = std::cos(g.a[d]), sa = std::sin(g.a[d]); const V u = {ca * p.u.x - sa * p.u.y, sa * p.u.x + ca * p.u.y}; o[0] = {int(p.p.x + u.x * 20000), int(p.p.y + u.y * 20000), g.w[d]}; if (!d && first) *first = o[0];
                if (r.step(o) >= 0) return -1e18; if (r.q[0].passed >= r.need) return 1e7 - d * 1e5; }
            const Pod& p = r.q[0]; const V c = r.target(p), f = p.p + p.v * LEAD; double s = (p.passed - me) * 12000. - std::sqrt(len2(c - f)) + 250 * dot(p.u, unit(c - p.p)); if (g.w[0] == SHIELD) s -= 150;
            if (AGG > 0) { double b = 1e18; for (int i = 2; i < 4; i++) b = std::min(b, -(r.q[i].passed - w.q[i].passed) * 12000. + std::sqrt(r.gap(r.q[i]))); s += AGG * b; } return s; };
        Gene pop[8]; double val[8]; int m = 0; auto fresh = [&] { Gene g; for (int d = 0; d < D; d++) { g.a[d] = (rnd() * 2 - 1) * .3141592; if (rnd() < .3) g.a[d] = g.a[d] > 0 ? .3141592 : -.3141592; g.w[d] = rnd() < .75 ? 200 : int(rnd() * 200); } return g; };
        if (have) { Gene g = best; memmove(g.a, g.a + 1, sizeof(double) * (D - 1)); memmove(g.w, g.w + 1, sizeof(int) * (D - 1)); g.a[D - 1] = 0; g.w[D - 1] = 200; pop[m++] = g; } while (m < 8) pop[m++] = fresh();
        if (!turn) for (auto& g : pop) g.a[0] = 0; for (int i = 0; i < 8; i++) val[i] = run(pop[i], nullptr);
        while (std::chrono::duration<double, std::milli>(Clk::now() - T0).count() < ms) for (int rep = 0; rep < 16; rep++) { Gene g = rnd() < .1 ? fresh() : pop[int(rnd() * 8)]; const double amp = rnd() < .5 ? .3 : .08;
            for (int k = 1 + int(rnd() * 3); k--;) { const int d = int(rnd() * D); if (rnd() < .6) g.a[d] = std::max(-.3141592, std::min(.3141592, g.a[d] + (rnd() * 2 - 1) * amp)); else { const double z = rnd(); g.w[d] = z < .5 ? 200 : z < .9 ? int(rnd() * 200) : z < .97 ? SHIELD : BOOST; } } if (!turn) g.a[0] = 0;
            const double v = run(g, nullptr); int j = 0; for (int i = 1; i < 8; i++) if (val[i] < val[j]) j = i; if (v > val[j]) val[j] = v, pop[j] = g; }
        int j = 0; for (int i = 1; i < 8; i++) if (val[i] > val[j]) j = i; best = pop[j]; have = true; Order o; run(best, &o); return o; } };
int main() {
    int laps, n; if (scanf("%d%d", &laps, &n) != 2) return 0; std::vector<V> t(n); for (V& c : t) if (scanf("%lf%lf", &c.x, &c.y) != 2) return 0;
    Race w; w.init(t, laps, {0, 0, 1, 1}, false); int nx[4] = {1, 1, 1, 1}; Pod mine[2]; Car car[2];
    for (int turn = 0;; turn++) { ++w.age[0]; ++w.age[1]; if (!turn) w.age[0] = w.age[1] = 0;
        for (int i = 0; i < 4; i++) { int x, y, vx, vy, a, c; if (scanf("%d%d%d%d%d%d", &x, &y, &vx, &vy, &a, &c) != 6) return 0; Pod& p = w.q[i]; if (c != nx[i]) { p.passed++; nx[i] = c; w.age[i / 2] = 0; } p.p = {double(x), double(y)}; p.v = {double(vx), double(vy)}; if (a >= 0) p.u = {std::cos(a * PI / 180), std::sin(a * PI / 180)}; else p.u = unit(w.target(p) - p.p); }
        w.turn = turn; if (turn) for (int k = 0; k < 2; k++) { w.q[k].cooldown = mine[k].cooldown; w.q[k].boost = mine[k].boost; if (dot(w.q[k].u, mine[k].u) > .99) w.q[k].u = mine[k].u; }
        Order o[4]; for (int k = 0; k < 2; k++) { Race v = w; if (k) std::swap(v.q[0], v.q[1]); o[k] = car[k].plan(v, turn, MSB / 2.); } Race r = w; for (int i = 2; i < 4; i++) o[i] = go(r, i); r.step(o); mine[0] = r.q[0]; mine[1] = r.q[1];
        for (int k = 0; k < 2; k++) if (o[k].power == SHIELD) printf("%d %d SHIELD\n", o[k].x, o[k].y); else if (o[k].power == BOOST) printf("%d %d BOOST\n", o[k].x, o[k].y); else printf("%d %d %d\n", o[k].x, o[k].y, o[k].power); fflush(stdout); }
}
