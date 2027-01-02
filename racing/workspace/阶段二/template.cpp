// 起步程序（队伍版）：我只开一辆车，对着下一个圈点全油门，并把自己的下一个圈点编号发给队友。能跑，但很弱
#pragma GCC optimize("O2")
#include <cstdio>
int main() {
    int laps, n, me, cx[8], cy[8];
    if (scanf("%d%d", &laps, &n) != 2) return 0;
    for (int i = 0; i < n; i++) if (scanf("%d%d", cx + i, cy + i) != 2) return 0;
    if (scanf("%d", &me) != 1) return 0;                                 // 我是队里的 0 号车还是 1 号车
    for (;;) {
        int p[4][6], m[4];                                               // 自己、队友、对手、对手
        for (auto& r : p) for (int& v : r) if (scanf("%d", &v) != 1) return 0;
        for (int& v : m) if (scanf("%d", &v) != 1) return 0;             // 队友上一回合发来的 4 个数
        int x = cx[p[0][5]], y = cy[p[0][5]];
        if (x == p[0][0] && y == p[0][1]) x++;
        printf("%d %d 200 %d 0 0 0\n", x, y, p[0][5]);
        fflush(stdout);
    }
}
