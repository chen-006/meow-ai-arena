#pragma GCC optimize("O3")
#pragma GCC target("avx2,fma")
#include <immintrin.h>
#include <chrono>
#include <cstdio>
#include "race.hpp"
using namespace race; using C = std::chrono::steady_clock;
int main() {
    std::vector<V> t = {{13500,2340},{12940,7220},{5640,2580},{4100,7420}}; volatile double sink = 0;
    auto run = [&](auto f) { f(); int n = 0; auto a = C::now(); double s; do { f(); n++; s = std::chrono::duration<double>(C::now() - a).count(); } while (s < 3); return n / s; };
    // 双车局面推演：四辆车挤在一起跑 40 回合，有碰撞
    double a = run([&] { Race r; r.init(t, 3, {0,0,1,1}, false); for (int k = 0; k < 40; k++) { Order o[4]; for (int i = 0; i < 4; i++) { V g = t[(r.q[i].passed + 1) % 4]; o[i] = {int(g.x), int(g.y), (k * 7 + i * 31) % 201}; } r.step(o); } sink = sink + r.q[0].p.x; });
    // 神经网络那类乘加：256×64 的矩阵乘向量
    alignas(32) static float W[256 * 64], x[64], y[256]; for (int i = 0; i < 256 * 64; i++) W[i] = i * 1e-5f; for (int i = 0; i < 64; i++) x[i] = i * .01f;
    double b = run([&] { for (int q = 0; q < 100; q++) { for (int i = 0; i < 256; i++) { __m256 s = _mm256_setzero_ps(); for (int j = 0; j < 64; j += 8) s = _mm256_fmadd_ps(_mm256_load_ps(W + i * 64 + j), _mm256_load_ps(x + j), s); alignas(32) float o[8]; _mm256_store_ps(o, s); y[i] = o[0] + o[3]; } x[q % 64] += y[q] * 1e-9f; } sink = sink + y[5]; });
    printf("推演 %.0f 回合/毫秒，乘加 %.0f 次矩阵/毫秒\n", a * 40 / 1000, b * 100 / 1000);
}
