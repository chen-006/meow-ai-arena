// 固定陪练队友：弱档单车的开法，换成队伍版的输入输出，不发消息
#pragma GCC optimize("O2")
#include <cstdio>
#include <cmath>
#include <vector>
int main() {
    int laps, n, P; if (scanf("%d%d", &laps, &n) != 2) return 0; std::vector<int> cx(n), cy(n); for (int i = 0; i < n; i++) if (scanf("%d%d", &cx[i], &cy[i]) != 2) return 0; if (scanf("%d", &P) != 1) return 0; P = 4;      // 读到的是车号，用不着
    bool boost = true;
    for (int t = 0;; t++) {
        std::vector<std::vector<int>> p(P, std::vector<int>(6)); for (auto& r : p) for (int& v : r) if (scanf("%d", &v) != 1) return 0; for (int i = 0, v; i < 4; i++) if (scanf("%d", &v) != 1) return 0;
        auto& m = p[0]; int c = m[5]; double fx = m[0], fy = m[1], vx = m[2], vy = m[3]; bool turn = false;
        for (int k = 0; k < 6; k++) { fx += vx; fy += vy; vx *= .85; vy *= .85; if (std::hypot(cx[c] - fx, cy[c] - fy) < 560) { turn = true; break; } }   // 滑行就能进圈
        if (turn) c = (c + 1) % n;
        const double tx = cx[c] - 3. * m[2], ty = cy[c] - 3. * m[3], d = std::hypot(cx[c] - m[0], cy[c] - m[1]);
        double a = std::atan2(ty - m[1], tx - m[0]) - m[4] * M_PI / 180; a = std::fabs(std::remainder(a, 2 * M_PI)); if (m[4] < 0) a = 0;
        int w = a > 1.6 ? 0 : a > .9 ? 100 : 200; bool sh = false;
        for (int i = 1; i < P; i++) if (p[i][5] >= 0) { double dx = p[i][0] + p[i][2] - m[0] - m[2], dy = p[i][1] + p[i][3] - m[1] - m[3], rv = std::hypot(p[i][2] - m[2], p[i][3] - m[3]); if (dx * dx + dy * dy < 810 * 810 && rv > 350) sh = true; }
        printf("%d %d ", int(tx) + (int(tx) == m[0]), int(ty));
        if (sh) puts("SHIELD"); else if (boost && t > 1 && d > 5000 && a < .1) { puts("BOOST"); boost = false; } else printf("%d\n", w);
        fflush(stdout);
    }
}
