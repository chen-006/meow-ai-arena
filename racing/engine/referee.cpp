// 动态库外壳：给 Python 用（复核、统计）。旧接口 race_* 跟早先的双车裁判一样，多了 race_make / race_ranks。
#include "race.hpp"
#define API extern "C" __declspec(dllexport)
using namespace race;
API void* race_make(int n, const int* xy, int laps, int pods, const int* team, int solo) {
    auto* r = new Race; std::vector<V> t; for (int i = 0; i < n; i++) t.push_back({double(xy[2 * i]), double(xy[2 * i + 1])});
    const std::vector<V> s = Race::arc(t, pods);
    r->init(t, laps, std::vector<int>(team, team + pods), solo, solo ? &s : nullptr); return r;
}
API void* race_new(int n, const int* xy, int laps) { const int t[4] = {0, 0, 1, 1}; return race_make(n, xy, laps, 4, t, 0); }
API void race_free(void* h) { delete static_cast<Race*>(h); }
API void race_read(void* h, int* o) {
    const Race& r = *static_cast<Race*>(h);
    for (int i = 0; i < r.pods; i++) { const Pod& p = r.q[i]; *o++ = int(p.p.x); *o++ = int(p.p.y); *o++ = int(p.v.x); *o++ = int(p.v.y); *o++ = r.degrees(i); *o++ = (p.passed + 1) % r.n; }
}
// info：每辆车 过点数、护盾冷却、剩余加速，最后是各队停滞回合数。各自为战时返回 2 继续、0 结束
API int race_step(void* h, const int* cmd, int* info) {
    Race& r = *static_cast<Race*>(h); const int bad = r.step(reinterpret_cast<const Order*>(cmd)); if (bad >= 0) return 3 + bad;
    for (int i = 0; i < r.pods; i++) { *info++ = r.q[i].passed; *info++ = r.q[i].cooldown; *info++ = r.q[i].boost; }
    for (int k = 0; k < r.teams; k++) *info++ = r.age[k];
    return r.solo ? (r.over() ? 0 : 2) : r.result();
}
API void race_ranks(void* h, int* o) { for (int v : static_cast<Race*>(h)->ranks()) *o++ = v; }
API void race_state(void* h, int* o) { const Race& r = *static_cast<Race*>(h); for (int i = 0; i < r.pods; i++) *o++ = r.q[i].state; }
API long long race_caphits(void* h) { return static_cast<Race*>(h)->capHits; }
