// 按 CASE 做出各种特殊行为，查规则文件里承诺的事是不是真的。单车格式；CASE 20 以上是双程序版
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
static double ms() { LARGE_INTEGER a, f; QueryPerformanceCounter(&a); QueryPerformanceFrequency(&f); return a.QuadPart * 1000. / f.QuadPart; }
static void burn(double t) { const double a = ms(); while (ms() - a < t) {} }
int main() {
    int laps, n, P; scanf("%d%d", &laps, &n); std::vector<int> cx(n), cy(n); for (int i = 0; i < n; i++) scanf("%d%d", &cx[i], &cy[i]); scanf("%d", &P); const bool duet = CASE >= 20 && CASE <= 22; const int rows = duet ? 4 : P;
    fprintf(stderr, "init %d %d %d\n", laps, n, P); if (CASE == 1) burn(1200); if (CASE == 2) burn(900);
    for (int t = 0;; t++) {
        int p[8][6], m[4]{}; for (int i = 0; i < rows; i++) { for (int& v : p[i]) if (scanf("%d", &v) != 1) return 0; fprintf(stderr, "%d|%d %d %d %d %d %d\n", i, p[i][0], p[i][1], p[i][2], p[i][3], p[i][4], p[i][5]); }
        if (duet) { for (int& v : m) scanf("%d", &v); fprintf(stderr, "msg %d %d %d %d\n", m[0], m[1], m[2], m[3]); }
        const int x = cx[p[0][5]] + (cx[p[0][5]] == p[0][0]), y = cy[p[0][5]]; const char* w = "200"; char out[256];
        if (CASE == 3 && t == 5) burn(130); if (CASE == 4 && t == 5) burn(85); if (CASE == 5 && t == 5) Sleep(200);
        if (CASE == 6) w = t == 2 || t == 8 ? "BOOST" : "0"; if (CASE == 7) w = t == 2 || t == 4 ? "SHIELD" : t == 5 ? "BOOST" : t == 12 ? "BOOST" : "100";
        if (CASE == 8 && t == 5) { printf("%d %d 200\n", p[0][0], p[0][1]); fflush(stdout); continue; }
        if (CASE == 23 && t == 5) { printf("%d %d 650\n", x, y); fflush(stdout); continue; } if (CASE == 9 && t == 5) { printf("%d %d 201\n", x, y); fflush(stdout); continue; } if (CASE == 10 && t == 5) { puts("hello"); fflush(stdout); continue; } if (CASE == 18 && t == 5) { printf("%d %d 200\n%d %d 200\n", x, y, x, y); fflush(stdout); continue; } if (CASE == 19 && t == 5) { printf("%d %d 200\n\n", x, y); fflush(stdout); continue; } if (CASE == 11 && t == 5) abort(); if (CASE == 12 && t == 5) return 0;
        if (CASE == 13 && t == 5) { volatile char* q = (volatile char*)VirtualAlloc(0, 900u << 20, MEM_COMMIT, PAGE_READWRITE); fprintf(stderr, "alloc900 %d\n", q != nullptr); q = (volatile char*)VirtualAlloc(0, 600u << 20, MEM_COMMIT, PAGE_READWRITE); fprintf(stderr, "alloc600 %d\n", q != nullptr); }
        if (CASE == 14 && t == 5) { STARTUPINFOA s{}; s.cb = sizeof s; PROCESS_INFORMATION i{}; char c[] = "cmd /c exit"; fprintf(stderr, "child %d\n", CreateProcessA(0, c, 0, 0, 0, CREATE_NO_WINDOW, 0, 0, &s, &i)); }
        if (CASE == 15) { snprintf(out, 256, "%d.7 %d.2 boost 我来了\n", x, y); fputs(out, stdout); fflush(stdout); continue; } if (CASE == 16) w = "0"; if (CASE == 17) { printf("%d %d %s\n", x, y, t % 2 ? "120" : "200"); fflush(stdout); continue; }
        if (CASE == 20) printf("%d %d 200 %d %d 7 # 掩护我\n", x, y, t, -t); else if (CASE == 21) printf("%d %d 200\n", x, y); else if (CASE == 22 && t == 5) return 0; else printf("%d %d %s\n", x, y, w); fflush(stdout);
    }
}
