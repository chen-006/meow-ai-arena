// 起步程序：对着下一个圈点全油门。能跑，但很弱。复制成 player.cpp 再改
#pragma GCC optimize("O2")
#include <cstdio>
int main() {
    int laps, n, cars, cx[8], cy[8];
    if (scanf("%d%d", &laps, &n) != 2) return 0;                        // 圈数、圈点数
    for (int i = 0; i < n; i++) if (scanf("%d%d", cx + i, cy + i) != 2) return 0;
    if (scanf("%d", &cars) != 1) return 0;                              // 场上一共几辆车
    for (;;) {
        int p[8][6];                                                    // 第 0 行是自己，后面是别人
        for (int i = 0; i < cars; i++) for (int& v : p[i]) if (scanf("%d", &v) != 1) return 0;
        int x = cx[p[0][5]], y = cy[p[0][5]];
        if (x == p[0][0] && y == p[0][1]) x++;                          // 目标点不能正好是自己的位置
        printf("%d %d 200\n", x, y);
        fflush(stdout);
    }
}
