// 起步程序（个人版）：一个程序开两辆车，输入输出跟 CodinGame 官方完全一样。能跑，但很弱
#pragma GCC optimize("O2")
#include <cstdio>
int main() {
    int laps, n, cx[8], cy[8];
    if (scanf("%d%d", &laps, &n) != 2) return 0;
    for (int i = 0; i < n; i++) if (scanf("%d%d", cx + i, cy + i) != 2) return 0;
    for (;;) {
        int p[4][6];                                                     // 自己的两辆，再是对手的两辆
        for (auto& r : p) for (int& v : r) if (scanf("%d", &v) != 1) return 0;
        for (int i = 0; i < 2; i++) { int x = cx[p[i][5]], y = cy[p[i][5]]; if (x == p[i][0] && y == p[i][1]) x++; printf("%d %d 200\n", x, y); }
        fflush(stdout);
    }
}
