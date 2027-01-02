#pragma GCC optimize("O3,unroll-loops")
#pragma GCC target("avx2,fma")
// 赛车物理与裁判（CodinGame Mad Pod Racing 规则）。只有头文件，标准 C++17，无第三方依赖。
// 1～8 辆车，每辆车属于一个队。坐标：x 向右，y 向下。物理量全部用 double。
// 裁判用的就是这一份；你也可以把它抄进自己的程序里做推演。
#include <algorithm>
#include <cmath>
#include <vector>
namespace race {
constexpr double PI = 3.141592653589793;
constexpr double COS18 = 0.9510565162951536, SIN18 = 0.30901699437494745;   // 每回合最多转 18 度
constexpr int MAXP = 8, MAXC = 16;
constexpr int SHIELD = -1, BOOST = 650;
struct V { double x, y; };
inline V operator+(V a, V b) { return {a.x + b.x, a.y + b.y}; }
inline V operator-(V a, V b) { return {a.x - b.x, a.y - b.y}; }
inline V operator*(V a, double k) { return {a.x * k, a.y * k}; }
inline double dot(V a, V b) { return a.x * b.x + a.y * b.y; }
inline double cross(V a, V b) { return a.x * b.y - a.y * b.x; }
inline double len2(V a) { return dot(a, a); }
inline V unit(V a) { return a * (1. / std::sqrt(std::max(1.e-20, len2(a)))); }

enum State { RUNNING = 0, FINISHED = 1, RETIRED = 2 };   // 在跑、已冲线、已出局
struct Pod {
    V p{}, v{}, u{};        // 位置、速度、朝向（单位向量）
    int passed = 0;         // 已过圈点总数（起点不算）
    int cooldown = 0;       // 护盾后还剩几回合没有推力
    int boost = 1;          // 还有没有加速，每辆车各一次
    int state = RUNNING;
    double lastLeg = 1e9;   // 进入最后一段（只差终点）的时刻，单位回合，带小数
    double done = 1e9;      // 冲线的时刻
    int left = 0;           // 离场的回合
};
struct Order { int x, y, power; };   // power：0～200，SHIELD，BOOST

struct Race {
    int n = 0, laps = 3, need = 0, pods = 0, teams = 0, turn = 0;
    bool solo = false;                        // true：各自为战，跑完或出局的车离场，比赛继续排名次
    int teamOf[MAXP]{}, age[MAXP]{};          // age：该队距离上次有车过点的回合数
    V cp[MAXC]{};
    Pod q[MAXP];
    int cap = 24; long long capHits = 0;      // 一回合连撞次数上限，以及碰到上限的次数
    struct Hit { double t; int a, b; V at; double impulse; };
    struct Pass { double t; int pod, passed; };
    std::vector<Hit> hits; std::vector<Pass> passes; bool record = false;   // 回放用：本回合的碰撞和过点

    V target(const Pod& p) const { return cp[(p.passed + 1) % n]; }

    // 建一局。track 是圈点；team[i] 是第 i 辆车的队号；start 可以为空（用官方发车位）
    void init(const std::vector<V>& track, int laps_, const std::vector<int>& team, bool solo_, const std::vector<V>* start = nullptr) {
        n = int(track.size()); laps = laps_; need = n * laps; pods = int(team.size()); solo = solo_; turn = 0; teams = 0; capHits = 0;
        for (int i = 0; i < n; i++) cp[i] = track[i];
        for (int i = 0; i < pods; i++) { teamOf[i] = team[i]; teams = std::max(teams, team[i] + 1); }
        for (int k = 0; k < MAXP; k++) age[k] = 0;
        cap = pods <= 4 ? 24 : 4 * pods * (pods - 1) / 2;
        const V axis = unit(cp[1 % n] - cp[0]), side = {-axis.y, axis.x};
        for (int i = 0; i < pods; i++) {
            Pod& p = q[i]; p = Pod{};
            const V z = start ? (*start)[i] : cp[0] + side * ((i % 2 ? 1 : -1) * (500 + 1000 * (i / 2)));   // 依次 ∓500、∓1500…
            p.p = {std::floor(z.x + .5), std::floor(z.y + .5)};
            p.u = unit(target(p) - p.p);
        }
    }
    // 多人赛发车位：排在以 1 号圈点为圆心、过起点的圆弧上，相邻两车隔 1000，每辆车到 1 号圈点一样远
    static std::vector<V> arc(const std::vector<V>& track, int pods) {
        const V c = track[1 % track.size()], r = track[0] - c; const double R = std::sqrt(len2(r)), step = 2 * std::asin(std::min(1., 500 / R));
        std::vector<V> s;
        for (int i = 0; i < pods; i++) { const double a = (i - (pods - 1) / 2.) * step, C = std::cos(a), S = std::sin(a); s.push_back(c + V{C * r.x - S * r.y, S * r.x + C * r.y}); }
        return s;
    }

    // 一段直线位移 move 是否经过圈点（半径 600）。rel = 圈点 - 起点
    static bool through(V move, V rel) {
        const double c = len2(rel) - 360000.;
        if (c < 0) return true;
        const double d = dot(move, rel);
        if (d <= 0) return false;
        const double l = len2(move);
        return d < l ? d * d > c * l : l - 2 * d + c < 0;
    }
    // t0、t1：这段位移的起止时刻（本回合内 0～1）
    void check(int i, V from, double t0, double t1) {
        Pod& p = q[i];
        const V d = target(p) - from, m = p.p - from;
        if (!through(m, d)) return;
        const double c = len2(d) - 360000., b = dot(m, d), f = c <= 0 ? 0 : c / (b + std::sqrt(std::max(0., b * b - len2(m) * c)));
        const double when = turn - 1 + t0 + (t1 - t0) * f;
        ++p.passed; age[teamOf[i]] = 0;
        if (p.passed == need - 1) p.lastLeg = when;
        if (p.passed == need) p.done = when;
        if (record) passes.push_back({when, i, p.passed});
    }
    // 两车（半径各 400）在 [0, top) 内首次相撞的时刻，不撞返回 2。d、v 是相对位置、相对速度
    static double hit(V d, V v, double top) {
        const double b = dot(d, v), c = len2(d) - 640000.;
        if (c < -.0001) return 0;
        if (b >= 0) return 2;
        if (c <= 0) return 0;
        if (c > -2 * b * top) return 2;
        const double a = len2(v), det = b * b - a * c;
        if (det <= 0) return 2;
        const double s = c / (std::sqrt(det) - b);
        return s < top ? s : 2;
    }
    // 弹性碰撞；开盾的车质量是 10 倍；冲量至少 120。返回冲量大小
    static double bounce(Pod& a, Pod& b, bool sa, bool sb) {
        const V d = a.p - b.p;
        const double r2 = len2(d);
        if (r2 < 1.e-12) return 0;
        const double ma = sa ? .1 : 1., mb = sb ? .1 : 1., inv = 1. / std::sqrt(r2);   // 质量的倒数
        const double f = -dot(d, a.v - b.v) * inv / (ma + mb);
        const V k = d * ((f + std::max(f, 120.)) * inv);
        a.v = a.v + k * ma;
        b.v = b.v - k * mb;
        if (r2 < 640000.00000001) {   // 消除数值误差造成的重叠
            const V z = d * (400.000005 * inv - .5);
            a.p = a.p + z;
            b.p = b.p - z;
        }
        return f + std::max(f, 120.);
    }
    // 走一回合。o[i] 是第 i 辆车的指令，离场的车不看。返回 -1 正常，否则是目标点和车重合或推力不合法的车号（局面不变）
    int step(const Order* o) {
        V dir[MAXP]; bool shield[MAXP]{};
        for (int i = 0; i < pods; i++) {
            if (q[i].state) continue;
            const V want = {o[i].x - q[i].p.x, o[i].y - q[i].p.y}; const int w = o[i].power;
            if (len2(want) == 0 || w < -1 || (w > 200 && w != BOOST)) return i;
            const V u = q[i].u, z = unit(want);
            if (!turn || dot(u, z) > COS18) dir[i] = z;                             // 第一回合可以朝任意方向
            else { const double s = cross(u, z) > 0 ? SIN18 : -SIN18; dir[i] = {COS18 * u.x - s * u.y, s * u.x + COS18 * u.y}; }
        }
        if (record) { hits.clear(); passes.clear(); }
        for (int i = 0; i < pods; i++) {
            Pod& p = q[i]; if (p.state) continue;
            p.u = dir[i];
            shield[i] = o[i].power < 0;
            if (shield[i]) { p.cooldown = 3; continue; }
            if (p.cooldown) { --p.cooldown; continue; }
            int w = o[i].power;
            if (w == BOOST) { if (p.boost) p.boost = 0; else w = 200; }
            p.v = p.v + p.u * w;
        }
        ++turn; for (int k = 0; k < teams; k++) ++age[k];
        V from[MAXP]; double since[MAXP]{};
        for (int i = 0; i < pods; i++) from[i] = q[i].p;
        double left = 1;
        for (int iter = 0;;) {
            double dt = left;
            int x = -1, y = -1;
            for (int i = 0; i < pods - 1; i++) if (!q[i].state) for (int j = i + 1; j < pods; j++) if (!q[j].state) {
                const double t = hit(q[i].p - q[j].p, q[i].v - q[j].v, dt);
                if (t < dt) { dt = t; x = i; y = j; }
            }
            for (int i = 0; i < pods; i++) if (!q[i].state) q[i].p = q[i].p + q[i].v * dt;
            if (x < 0) break;
            const double now = 1 - left + dt, f = bounce(q[x], q[y], shield[x], shield[y]);
            if (record) hits.push_back({turn - 1 + now, x, y, (q[x].p + q[y].p) * .5, f});
            check(x, from[x], since[x], now); check(y, from[y], since[y], now);
            from[x] = q[x].p; from[y] = q[y].p; since[x] = since[y] = now;
            left -= dt;
            if (left <= 1.e-12) break;
            if (++iter > cap) { ++capHits; break; }
        }
        for (int i = 0; i < pods; i++) {
            Pod& p = q[i]; if (p.state) continue;
            p.p = {std::floor(p.p.x + .5), std::floor(p.p.y + .5)};
            p.v = {std::trunc(.85 * p.v.x), std::trunc(.85 * p.v.y)};
            check(i, from[i], since[i], 1);
        }
        if (solo) for (int i = 0; i < pods; i++) if (!q[i].state) {
            if (q[i].passed >= need) leave(i, FINISHED);
            else if (expired(teamOf[i])) leave(i, RETIRED);
        }
        return -1;
    }
    void leave(int i, int state) { q[i].state = state; q[i].left = turn; q[i].v = {0, 0}; }
    bool expired(int k) const {   // 100 回合没过点出局；过了第一个点之后，实际是第 101 回合判
        bool any = false; for (int i = 0; i < pods; i++) any |= teamOf[i] == k && q[i].passed > 0;
        return age[k] >= 100 + any;
    }
    double gap(const Pod& p) const { return len2(target(p) - p.p); }
    int lead(int k) const {
        int b = -1;
        for (int i = 0; i < pods; i++) if (teamOf[i] == k && (b < 0 || q[i].passed > q[b].passed || (q[i].passed == q[b].passed && !(gap(q[b]) < gap(q[i]))))) b = i;
        return b;
    }
    // ---------- 两队对抗（官方规则）：1 甲胜，-1 乙胜，0 平，2 未结束
    int result() const {
        double fin[2] = {1e9, 1e9}, leg[2] = {1e9, 1e9};
        for (int i = 0; i < pods; i++) { fin[teamOf[i]] = std::min(fin[teamOf[i]], q[i].done); leg[teamOf[i]] = std::min(leg[teamOf[i]], q[i].lastLeg); }
        if (fin[0] < 1e8 || fin[1] < 1e8) return int(fin[0] < fin[1]) - int(fin[1] < fin[0]);   // 同一回合都冲线：先到的胜
        if (expired(0) || expired(1)) return int(expired(1)) - int(expired(0));
        if (turn >= 500) {   // 500 回合：比领先车的过点数；都只差终点时，先进入最后一段的胜；否则比离下一个圈点的距离
            const Pod &c = q[lead(0)], &d = q[lead(1)];
            if (c.passed != d.passed) return c.passed > d.passed ? 1 : -1;
            if (c.passed == need - 1 && leg[0] != leg[1]) return leg[0] < leg[1] ? 1 : -1;
            const double g = gap(d) - gap(c);
            return int(g > 0) - int(g < 0);
        }
        return 2;
    }
    // ---------- 各自为战
    bool over() const {
        int run = 0; for (int i = 0; i < pods; i++) run += !q[i].state;
        return run <= 1 || turn >= 500;
    }
    // a 的名次是否在 b 前面。先比冲线早晚；再是还在跑的（过点多、同点数看进度）；最后是出局的，出局晚的在前
    int compare(int a, int b) const {   // 1：a 在前，-1：b 在前，0：并列
        const Pod &x = q[a], &y = q[b]; auto cls = [](const Pod& p) { return p.state == FINISHED ? 2 : p.state == RUNNING ? 1 : 0; };
        if (cls(x) != cls(y)) return cls(x) > cls(y) ? 1 : -1;
        if (x.state == FINISHED) return int(x.done < y.done) - int(y.done < x.done);
        if (x.state == RETIRED && x.left != y.left) return x.left > y.left ? 1 : -1;
        if (x.passed != y.passed) return x.passed > y.passed ? 1 : -1;
        if (x.passed == need - 1 && x.lastLeg != y.lastLeg) return x.lastLeg < y.lastLeg ? 1 : -1;
        const double g = gap(y) - gap(x); return int(g > 0) - int(g < 0);
    }
    // 名次，1 最好；并列时同名次（1、2、2、4）
    std::vector<int> ranks() const {
        std::vector<int> r(pods, 1);
        for (int i = 0; i < pods; i++) for (int j = 0; j < pods; j++) if (i != j && compare(j, i) > 0) ++r[i];
        return r;
    }
    int degrees(int i) const { return turn ? (int(std::round(std::atan2(q[i].u.y, q[i].u.x) / (PI / 180.))) + 360) % 360 : -1; }
};
}   // namespace race
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <chrono>
#include <array>
#include <utility>

using namespace std;
using namespace race;
namespace bear {
using Clock=chrono::steady_clock;
Clock::time_point start;
double ms(){ return chrono::duration<double,milli>(Clock::now()-start).count(); }
double deadline;
int n,P,need,turn;
V cp[64],out[64];
double leg[64],base[64];
Pod q[MAXP];
constexpr double rad=PI/180;
inline double norm(V a){return sqrt(len2(a));}
inline V rot(V u,V z){return {u.x*z.x-u.y*z.y,u.x*z.y+u.y*z.x};}
inline V dir(double a){return {cos(a),sin(a)};}
uint32_t seed=1871663;
inline unsigned rdm(){
    seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;return seed;
}
inline int ri(unsigned n){return (uint64_t(rdm())*n)>>32;}
inline double rf(){return rdm()*(1./4294967296.);}
inline int rr(int r){return ri(2*r+1)-r;}
inline int sign(){return rdm()&1?1:-1;}
constexpr int H=34,D=20,A=18*D,B=180*D;
V dirs[B*2+1];
double rotLoss[2002],drift[64],reach[64];
void init(){
    for(int i=-B;i<=B;i++)dirs[B+i]=dir(i*rad/D);
    dirs[B+A]={COS18,SIN18};dirs[B-A]={COS18,-SIN18};
    for(int i=0;i<=2000;i++){
        double a=acos((i-1000)*.001);
        for(a-=rad*18;a>0;a-=rad*18) rotLoss[i]+=1-max(0.,cos(a));
    }
    for(int i=1;i<64;i++){
        drift[i]=1+.85*drift[i-1];
        reach[i]=reach[i-1]+200*drift[i];
    }
    for(int i=n;i<64;i++)cp[i]=cp[i%n];
    for(int i=0;i<63;i++){
        out[i]=unit(cp[i+1]-cp[i]);leg[i]=norm(cp[i+1]-cp[i]);
        int t=0;while(reach[t+1]+600<leg[i])++t;
        base[i]=t+(leg[i]-600-reach[t])/(reach[t+1]-reach[t]);
    }
}
// Estimated time to reach a circle if angle changes were free, plus turning loss.
inline double eta(V d,V v,V u){
    int lo=0;
    for(int k=16;k;k>>=1){
        int t=lo+k;
        if(len2(d-v*drift[t])>(reach[t]+600)*(reach[t]+600))lo=t;
    }
    V a=d-v*drift[lo], b=d-v*drift[lo+1];
    double dl=norm(a)-reach[lo]-600,dh=norm(b)-reach[lo+1]-600;
    double frac=clamp(dl/max(1.,dl-dh),0.,1.);
    int k=clamp(int(1000.5+dot(u,b)*(1000./max(1.,norm(b)))),0,2000);
    return lo+frac+rotLoss[k]*1.12;
}
// Express the situation in coordinates along the current leg.
// The relaxed arrival time subtracts the largest source of variation.
inline double features(float *f,V d,V v,V u,V o,double w){
    int lo=0;
    for(int k=16;k;k>>=1){
        int t=lo+k;
        if(len2(d-v*drift[t])>(reach[t]+600)*(reach[t]+600))lo=t;
    }
    double dl=norm(d-v*drift[lo])-reach[lo]-600;
    double dh=norm(d-v*drift[lo+1])-reach[lo+1]-600;
    double frac=clamp(dl/max(1.,dl-dh),0.,1.);
    double h=drift[lo]+frac*(drift[lo+1]-drift[lo]),e=lo+frac;
    double dist=norm(d);
    V r=d*(1/max(1.,dist)),t=unit(d-v*h);
    double s=cross(r,o)<0?-1:1;
    V b=v*(1.-.15*h)+t*(170*h);
    f[0]=dist*.0002-1;f[1]=620./max(dist,600.);
    f[2]=dot(r,v)*.002;f[3]=cross(r,v)*s*.002;
    f[4]=dot(r,u);f[5]=cross(r,u)*s;
    f[6]=dot(r,o);f[7]=cross(r,o)*s;
    f[8]=dot(t,u);f[9]=cross(t,u)*s;
    f[10]=dot(t,o);f[11]=cross(t,o)*s;
    f[12]=dot(t,r);f[13]=cross(t,r)*s;
    f[14]=e*.16-1;f[15]=h*.4-1;
    f[16]=dot(b,o)*.0013;f[17]=cross(b,o)*s*.0013;
    f[18]=dot(v,o)*.002;f[19]=cross(v,o)*s*.002;
    f[20]=rotLoss[clamp(int(1000.5+1000*dot(t,u)),0,2000)]*.4;
    f[21]=w*.00035-2.5;
    f[22]=dot(u,o);f[23]=cross(u,o)*s;
    return e;
}
// Embedded 24-48-48-24-1 MLP trained from simulated checkpoint approaches.
alignas(32) float netW[5000];
void unpack(){
    const char* str=
"QCPyFnLGPwO&DGMUHgO>SJLXUDPVL#J@KtR<LlOmNdJLTbO8E'I{KdS:KqOzUgK$I/K:MzR-H-@cQLI8I/KdP_QHL_N5LAK#NUOZ"
"UlOUTRQ2I=SJW1QYVCRvV%LcTsLES!ORLtH&K?W>DDNrO(b7?:HpMpUiMKOVKBR4XcWvU-SYII=FZh\\F9URwRiBcR,C>M\"NaT8S`"
"K_NkS@R8MHOVJ{S`IxN\"KqQDNWNvM>NnH^KVKJPVS+KUK(O\\QkLOLBR'LDLdJEO8OtRHQ{J*N6X]IVQ5SOUfP1M\\HlJnM$GvM:K="
"SdP:RcL.MmOJVeP6GTPRL%O;KZLjN/NCP_PhNdLJP\"NNNQQLPoOzHySGLPSQK>R5ILMjJFT/NmOvKYIhN*RsLELmP<VdIxNSO.PX"
"K9SCQ\\P4M5QtQTU{M#KGM,N=JoSBM+T`FLRYD8RHK7LjIfMDKrQ=Z;L1MFJ$Q8I=OwNLKLH9TgP[OIKvS:N'P4NuIFNkK8NQO,F/"
"T5H%R4MTO5GLMCLiWzFXLTG6HVJJH)O\"NVIYR7NZLuQ.TIVUQILoO+U(MmN7KpL9O@MnMiLIRwQWM;UKHGKfEmOAG<SmU9K'UFLk"
"QlK3RsM+SZNyJ8K(RLN9J;HwK/OpJ2Q#Q-PZPBP^HFQ[SOKCMRToE0RjVRRIJ5U'RnMwQ8KbM,K:J6PTTHN4T*M;QKP`P]NYQzT\\"
"KrEZF_P`O3K^PjH)S7HtR!R!OlVSPBI`J2Q_J!DNO*T(PANdOPMLOvFRKbMlOrQYU4I=W4PyECIaCVXUF:R<MKKyR#G9XdMON0Sf"
"QrMsQ7R%R!VmJ-LATlKmO\\Y-RKH`T;N'TLIcKyROI7N`T$LeGgGrEoFaN5JQG>GlLWU5N!S4E8RpHFDDI>PhP[I6QSZxQIKlQ9K>"
"DJAAK1SdM^UBSLGhY#N\\T!N\"HqHcSeVeM%KmCHKaN8M'GSNBENE5KmQk_+RWI$HdFyH{R8PEHiM>F5LHT?H`W(H)G-H.LbI;PuEM"
"S.R%CJI\\RwQuNbR[TxQ=ByP{NXLMEERwNhMnT9IFRRJXIWLHX,M.LaQaM.S(KBHqS\\P[G=UTFAS9K?M6LmM`U.K`Q[M7V-ODN-Ou"
"S*L/T-BpKtP#IIFtS&RgUkG@I/TCJxT@OdRJN-O!H0NfPOH%NoH4H$S{P(LTUlJ2R(R!BLRqE,DFK=Q+HON1RzP5U{I4UaLTSFNc"
"Sk?FUtUyQyLUN=V!UWL@KDMKIZTQL:OiUsFHLrTdHkMkFjQ\\HhP-Q*RiFpMWKyI_LkL5WdGzC`E:\\xF)T\\I+G[NRSBOdQaJgBPI0"
"T=EOL1IqKt?G[9S)]aOvR%@`];TOGb@[BxJVE6X>JIH7HjS%FpC%StQiFrMNP=MrF+RQWbODG$G0J?N1P+GnKgXUHFJqLMM_J`O\""
"Q1VrK=WHM^QiTmT9IsBqN&DTHrLVA(J)O<SyMsI`U8OMKVEQVdMIE$NAK8OuMSKZKcT*L$MbK)H<W9W!S!WfT'Ta@DI>JEK7Q&Kl"
"M2G;Pz[GS?U3E(JEM'FjMz='KBKiH!RiK*K{Q&KNG{L(INX:UAG\"BtR8J*P3R.IER*THT{VzJ!M?RzWWMZM@PCZ0Q>YiY&XCJoX_"
"T\\NoNZV/JHLwHW?ENwH{GGVJS/PXN:J;Q7RDJwT\\MrI6NLIJI@M$O6RSKmP!P{G;L1MROeQWJ1O5NvTTJ\"FVQ+T\"KVOlH{OJQ6Jp"
"RgMGVBRdS?U*OAN<S5RsDkK,I'W{L)I\\VKP+RxNhKOKjJEN,KVN<OhQVUfN,QRM6Q{P\\PxJYOZLUG/T8PUONQFRTSuLvRnKAQEMf"
"OnKkRAGPI[O#U6LxJ(NNOiMRNhGDNYIICuN6MfLFHsMfHdPcPfMBL-U3K:KjKoL@NGRlPON0NCJTE<G*OtRhOJMhQlOqP3NfQ;Pi"
"R(P[OEQLQMM^JOORM\\OQO)W\"RINxMT(pJ{QyPRTIT&V;HjRyOVVjT!YNL,PJE@N<Q^R;EfO2O-GxGYQ)U{J-MYQ`ULNlT0L\\TZQR"
"KyOQF{NUS^N4S0W-MoQxOhP>N4OWO*P>N@KhQ5OJL3PPOaMlO@FyMOM8NYN*OUK\\N4NXN!OkPUN7O-O=NTNGMpOpM=NyMiM{OWMP"
"N@QgK[M0NBMtN^RJNpK<RVM&J!KkQHFRF'POJ[K5U7L7XPO!R5C;N2LvTsQ*SmQaM!QcIjVpNeHZQ@MANnJSDXUgOIK*O2O\"PQPq"
"O'T*Q.QyS<O)PCRZK2M'NvN9STIKKc>fG2P?J\"N_QsKxSsGJUEJ!O5PzI(R$NVN)N6R>K8S3O8SnM5SPNLKvG!KgT#P*VTPxLXPl"
"K[HZNSOQL'M?OYNVMRLcJ4OHO@MjO&P9NmMkMvL=QhK%P=OyPsOuI$HVNcP=OhNfPKObQ`N7NeOoL;LAM`KjPvF]M&O`LjP(M8O."
"G_J;P7MwMLN,M+C\"M_O\\K(GnJjI+G>M-R?NUOPNJO>R%V\"NXMxP(P(PGMCSVMKQ\\QPL`LPPPOwSBKLR'PvNBNtRLM-J5JXM,M[Pc"
"MyMlKdK0H\"J)LOOTNMJPI&M&LVNbMOSjNQN<TsQqOvL*P&I`ROP%MmLbIsMzJ$RFO(RLO8P-L4O7RJT6QtLELcS)UIO%F\\R\"RvNP"
"N'JhPBNIRhNSI[OjJsF$PqGKQ,W>PcLAJ\"LzKsR/JUIjPfLMK$RpQDN=RFN_Q+R]Q[NYN>TGF>JSK&LRQMQTJYL0RlU@NfNHQhT3"
"PYRzNcJnNdM&P1K[O@OaJ4SwKJN`N`OgOEP!MMRVSlRFP$UMOhI:KfLCQ\\LyN[P#MsMpLeIjN4JvLlNlSQRWLdNHSMS%KzMERwQ^"
"M7M`NZKPRgPGR`R)P%POTGT\"O0H*LJQ<KSLDO@I`O_VFMPRYQ#ZlWcLrR7T\"T/Q0K=O`OSG[OBQoKbFcKhD'F.M!JSNBQPLrRxMw"
"OzG=OaV5M9MPV-FkI(NxO/MMWHQCH\"KHQ`APPTTeN<LWPGK(R4L$VPPNHdPDPJH%=lNvHJN[JpMvOgRbOLR8PlN+LKRYM)OXW<PO"
"PsF5T.PgK6LeGpL6JPUiURG%NMM1QGH^N4KNRiS:R<H*M$JPR!KYP*Q#V{PNS%N7R$N`J7NFL!M8NTMLQ(O_N;I%PuR:HgO/Q+Iw"
"QiSDSiR*RhR.P>PTN2PvI9L`E8L$S4N2O^HWS^QPO/MPO2TgNdGnM'PnS1PCO5KwE{M+FcQPL4H,LrN\\NIK*PdL)J]M_KaNFHENT"
"N6Y@NXN!NTPXHnEbNJKnJ'P6PrR0JcT_HrA9RnR9LDLgPFV3O]RRNVNHT5HtQ$RzK{JcUdPlNGP<OOM1IHL)PEMhW'JcS:IHM-NO"
"O%NdM!N8LyQsKhQvM:ObGmLoSULeQ.PEH4FPKuOROkOzJBO%PaP8RVNYMbHHQ0JGSCGeMeUeL5M2JcG2N\"C1O*TkOMJWM$O;PzT0"
"L[P1BdOlR!Q*GRO2QEK4P&T`GHQ0K;U!RQFIC$GLNfO`NvIsRMI#R%T&MFOsJoLbUgRdM*PeQ(FaOVK@JVK3MqIPKpQcQ@Q]M_EJ"
"Q4R(S:IBM\\J-MOEEF)RKN(IGNILPIbGCOoSGC0T:KYOJL[K&P-PmKOGRL\"OwQGLvMCJ2TLP\\S7LDI*N`SIJ:UjJaOFStMjLBO!M5"
"KVKpK=K'McQ\\JxIVRjUgQ,SnK)P*I[R0M4OEKrQIS,U&N3FjOiK\\O1NVM=TyN;O;I\\S,SVTDNLLxFDQBS%Q0LfP]O0LOM\\K3QwTT"
"L?T0D^IRM?H@QlU[OEMnHwQ{I1MDNhNzGfO2OLP;MKIi?3P&Y:UfL4HyNPSLR{LjOuGzO6JNKvPIPXRkOOOpPhNNJzR6OsTpQvPG"
"M5OGK.M-ICOrOBSRTGPBQ_SZQRJ5SqM!Q4S2O5J?R0J?F\\KyIvPUR8KVIsMnS+SQOkS:PIP8S4N8MZLLR!QzTHF'Q:Q!Q#SXPEQp"
"RkRpMlONM'KYP<IwTcS'R#HDS>TvRXPFRTO1K?M-N?O(L?JSQ2S=R{K6MKRWMcO(MiOjLUNhO=QYOPNUN$OUUWQtKDJ[IMS-I^L,"
"KBN'S9R1NoJ;LrRxOzJuKfNGKpO(LgN&L]KyPqN9PnKSHPNJLLI`GgQYM!LdMgGmL[PVP$RKRWF>P0L2PULsFNKhLqP0LnPBO*N\\"
"KzFgAqNTG]SwN4KJM6Q'GPP7Q,MlOUKGMbL3MtM(S:M+FPP&H_T#FSO<J(M%SPR/PnL+MVPVQ/J3MvL{MlNxL!IJKhI<I9U@FKP>"
"O&T;K?JpL(QjMKQCPTG#MkNKN{HOT\"ODWsHoRHRYN%LQL2G'KaI;O(K9K{OKPnLUPsQwD9R>R0IJNuO\\NuMKOxP^M\\R6I.MORaPL"
"K_KHN#TOKNJ>M]Pm9!JFIKILL_PpQHO6R*CyGDL?U$JQKoOeLLK5KmL!O;MDLXP8MnQYMiOaPMPIH5GcRKKZSBI3EDG;NXPGMYQ/"
"PZP)MiU2MeGTK]LYM,I0A$OdN1QPN8GyJ8IjQgF\"OYR1M>MZOIM*TzN%L*K0LqNQG'MVMYMPJePkOCP0KsJEODMTKRJCXbL<TyQt"
"IiM<O'K5J%QzNbL]ROTaKgHeRbL^M`ODKiM4QSK.KLR=K(M_O!UNLDRMM1M0RZKoHSM>HQN{L-PMR$MXI1OIN$J?L`MLL3OLOfIE"
"N9QQNIHxSoP>JOQEJmNaPPQoNwT3PzOuLKJqJ2OsO.MoPWSpQ2N0JeEdM?SlKNNrKvL*SuPtRlO6IdS1PiJ<K+MwMHR:Q\"M$S*L\\"
"R%LoLwMwG_FRS)NlM\\DCN:NNNrHcRnO@TBDVPxR$HfI)PvM'S6SzFIPrP!IqJ3P$M'OUK$JKNVI_LQT7RDE4HJOfL6QFLOQaF'PN"
"TQIW95-_N[SUPN65RMLnIcL[P%T6IUKxN.QdQ8R/M?K'T*J*CVO0H\"FqQ_S,JlL*O/G'S!BBO{TQSeK,U#Q=RNJVSqNNS2P^MxOI"
"U-O[O4T/MjRVD`SUQUQMQ5N&KzF+ImN^NXQ.Q<NXPgRaWzRIM/NJFtG%JFL2QsT.:MLpN,P]OORcQiO2TbJGR\\J9P(IDKtT<Q@J\\"
"O=LMO_LHGuT'Q,R{JCM(M\\H:OFJ7MWPaIlL%Q8RbIDIGT2QnMjSjOrOdO9OAH?O$NoRyI/PyN9M*P@O+IHA@L+N5PlK`I^E`MPPy"
"T'I1J.Q8R-O:LsP5MYP!M:P>QwMFQWO$OKSTO,Q%QWP\"Q4MELuN\\QRMMI<Q,NSKiR!Q.PwKGQkO6PYC;JlOaP\\Q^GXT[UFS%RfRS"
"U5T9J&MBOBS-NVRZNBT^G>KtL6P;S9M3J#T#L[O@L\"U_S\\J$GQO!LeKUMQS_N\\QNKyLANQNpH.LWSmMBRVCMR:T0P1K%J-N@R7JA"
"PELmBlJJSTQ.JrKOM`M3OnPZGhQPV)NAT:NHS-J%PxUbMLO#L[R*S5NYK6Q<JSRIRKMZQ'KWLlOdRjD4KeNORPQ(Q4FhDTR9OcLt"
"NMN0S=BkP[PKRsKAOfKUSnMKE8RnKbJHOxS[LfKhL(Q!HrQ5J.O4OhPUNhMTS;LaPnP`FVR@C)SNIqQeMrP[L>MJN7SLM<K&OnGX"
"L0NUI{MnO#O5Q0Q(OqP=QfKNQmNdOtK=RHMqP5PJJ8PgQCLbH-I&PmSDQ'QURIRrR*I6ScNE>kR:PWPrLtMmMPNFQ[SARxL-R)MY"
"M>OOM;NqIJN`E]QpEGP^OGI5HOK;OXP)MJNxK4MjC=MPR!FxKzL6L[JALgRwI_OdS[PrNjMMI^NNQYQ:S!KBL.MVKjI]FjNQE-RS"
"PoR*KoKr?JJ3KULBOFOxJZI6QVQiPuObU6Q*KkLsN^P`LOJhPWK9S4PsPUT'M\"I/HEO0HkKdTIN*L>QuJwOmT+F2KlI`P\\KuQxO#"
"NNO2P4R8HKQ/R8T7JHNlMxKqOGQ^TGJ[K(R!N(MmS/SXQ$RlM:N\"KxL.P*SQM7O8N{PPNHO2K=IuK]OLJqOSS]O+OKI7LbQ5GPU*"
"HVRuOUNAK%FjPtO?Q6P@IcMARcOqJ%OTPiNXEeI_NNG,O\"S/F`VALML3LoHHQJO\\LlKYMLMPL,QyO2LXO.QDRuP=FtL;QAMCRRQq"
"O$P,N;OIPGTDNoTRQ*KMKKNEJRMgLrTtTjL%P'U{O>CzQlSUIzQ%MGO1LRR{K#SIHjIvOANPNuMbIRONIKQ!LyNCK>P[H\\N\\OON^"
"RjQ%JSK[RqKUI7Q4N$OKQ4NzN]M-MBMPILI<P:SwJYMwNpRfE*G=P%MJQ]MqA1L-IROLT,JhS&L5KaN0M!KgO:U\\RTP`GCQtONOM"
"NYTPS1PPPgDAC8P'NCKhW4P&KzIMSyR_K;L/LsTdO?GGJGN{Q)S:O4NyR.QwJDOPQ#M[SJNxODRzQEMsSdQ6ONLzJZQDOAHIMxMm"
"JkJ`O=U@S#ICKkT3NsSuR3N[JoMMJNF[KBK\\LwQeC+I0W3MxFpEbL5QON1SvS<BVTONXU\\Z-H1HtG7OpWBRVIkPPJ3MbONSKQuXK"
"FuP%S\"OAOuS,KJTf\\qH#T$PEK8I^HTTIrLG?Z(S:<vM7Qff9Ih?iQbH3_a\\YisL3ZTR6XeR8ZLRsZgBuOWNaQ7<(5h8gG7e^BF{z"
"L:KIX^b36@QlD6AITx>#HgGbUak*NlM-N4K4RkKIMKQ`M*NCP?T5RAM6S_OAKuQZRUL+QaJ)O*Q{JsQjN_H4RfOHHHO/PmMOIiJX"
"Q;LyL0OLJ(J2O>MkJsLGPaLVPMQcU-NFP7N`N{DWJ@PsI.IjUZN)OfI!QOKLOXU#M[J.KFO*P2FlK'PMS+S7T:KhPpRHOWO#JNRT"
"I{KRIXQxTUKvHoJhOrM3NVPjW_RMM[QDJpXZP2O3OnODKPM{O)R`EZMsScO:OyR-JPP(O'ImMOG*M]HOQ#PPKqV3SENLONK@N4Ms"
"IbPqI/B*P&S9RIL*PQQTPyL6QTP6QmHTRQPbMhIbT,M*L$L=QpSFKQMmQ.O`R/FxQ$U^N@YoQ5VJIOJ;M#K#QTR(N^G:GXK!DPO."
"E^OdT,S>PBPUQ!KhI/MNQ6NUL,M`J=Q6PLS_N)N=QfM(OOQbGpOyNlR(Q{M5F6Q%T0RRHiI*K1E(T:S/O.NzQ<S@N+NvP=U1KOVH"
"JVI]P.NTNvO!O+PgMjOXNkN4M+MxNEOIM@L;MAN8MoPsMJPAPCO2MHNQOxPQNoO%NlM&NENrOcOuMSNRNWN7MdOZN,P9NaNeP[LK"
"OzMcT0Om=]?iOiE{Lo;8XOED[V@IJ4K;IKILOTPGUBT.I\\NiO'MuU&RyRCL!NxG$FvLgFCPeMNS>P#SXW&TZQ;RzP5V%IjO.U0I!"
"RYJ^3oL'RNU;MP?7L,J<M,N8K)2^Ln7@QNSQ6kP+MuQGPP=\"RGR[3cO-NcSHNKN-QqQ,J!IROD4iSE9rPSRj@YLDO0OKJfNEFERl"
"S\\K<QPMgOlRrM1PeI;KNQ@LtJEP-LfP^ObMaTxI?RcMRQoOIK[OuS>P*OvMYMHN>OuH-PoJyRtN;QWHIG%L$S:NuM>N9R;KgKOMQ"
"R{ScN+OePdSNOfQpRKPkL*NnLVL%O1J7P^I[R`GWOgS29SQxQ*U2KcCiLUPBRrFmO(AWNj=WT.N3M0KqT=OeKBMtKwKGUNOcLII`"
"I>RfKeE\"RrO@QoVEIzQSGXP^MJNxI9LuPNPdICL;RmO_P<QsJ<QaJFN,P1K<RLMPGVPcO6MYPMOVO2NwK2JYLmLdK^QSP#MKLZPc"
"S?J:N!N&OTMFC@FdQ#S1N>OQRHOJK8P`NtK0QbKJQ-P5KuQ2MEV(IJRGTDO0M0J0NDTEODQ8Q4O2T5V1KuR\"IfI4Q7J$P@P0MZJ/"
"P+QaQ7PxPUSOM)M/LcTQJ5P]NnMTMiJ\\K+Q\"UFRaM7TVP{NrS7KDT3LIMNIHKvQ>G;L?O;OTGMLFWjQNOAPeJ)K1FpL'M$IQM%Qd"
"MXPvKuO8>jMgO=V0IkM1UKStKWPqFJL/JBJTK?Y8OTQrP$K9K@DAU@LsM*RFE\\MoMMLWNQY\\QvO@H_MVI`PoN]JwT/PtQpMkPNJO"
"N#JBKJSsJMMbKxMkL1[MRpU#RXQlPdKbGOMzH0LgO9OiN9S<N7Q-PPQ?OSSIK,GrN`IRJrKTLVLtR8N&NqJ<R;H2RKOXRVQnJAN5"
"J5@hKTRmOKMJNoNbO3T8O>PlPNNiL9ORSHN=RuK$NEM{Q&LeK7RUS$OUL2IpQhJrQfQ9I9IPMBPoKMK:NfRzL&L:O=OQSrM(NuN/"
"M$LiV=RiHENUOcJmKfJLJ]NML>L:LeQ=I9KeKbO2KPLhO{MAOfS.QkNqU(QcNDMNMAO(N[J6KSQhN$GbK]Q?SnLc4rOiK)GKI!Pl"
"L-J>PiIOJ%RmN#QqJuQbO3OCTeIMR:Q{S`S+Q]KJQNNeIlM&ReJ<Q[NvMsKr@6NVP*IxPc8LRJSpU!;TQ/BrQ,C*S^PgHBJQP{O)"
"QfNxSKQrPxIHQcL%QcLpKOPHP8SeP*IuN#P#NgJrHiMERxQcMvH5P-IBIzQ#MuLhL\\Q+TaQ)OnLHO2MLQ8PRP$T>KaMiM_KDK*N["
"OgN=W!KwLrJeNlS2S=SvNeK8Q?N?O@KSH<SpVBSBI3J$JtZFEJIyR&PQLRRwQ`IvJEQ:I'K%TCLGQdUlNdP>RyKjMnS$OSUTIYU9"
"L(ODPhR@N>Q`M\"M(Q;RcN;M)Y^PpNDWiOxMgJ>LGRfEdRXGvL4GLM<M6NaOwJjI?N/LgL:L{N]LnNCNcM*NRO6LTS;NrMGQRLB@8"
"J0GRJ,LGPtP\\IxM5MxTkODHuL?JIP]QoHiJQMoT,TPLMLFKaKWLvNULuKhR:MrOmK/KuPZPXOLMeM>NLN,QBT(NUR*Q>L-KtP8PN"
"HrICQRMeR(O2R]FSMYL=S0I<9]OeT-KPN<G[NBL3V5V]RdPBN>W8M?EYSMN/SEW0O(XVH'Q\"TZGpNRIOOcOBORL\"N0NKR>M!LmQ_"
"K@T\\Q^PCL1S{RIPnL'I)OeOjMbQ{K=Q8ODMPN^IPKMQBOBSWQGPnP\\OZRBQSLBOkRhTlY(LJKxOCQhRkLtTnMJN@MqRCLhN$OLO8"
"OvL_I_G{KlIsP{K`M\\K5RYM;SVJ<PyQ@O!Q1RSOWLhIrUuPVGlP9KUN(OUAaK3SLS>LZO>K7Q)U3QNORRAS`JuO=P?TKNDO,IKNf"
"LWN{R0QUJ3KhU6RLQmHYS$RCLnJvJNQ^OFJ1JPOmQ5F9MSLuNDEy<BJ*J\"AEM\\MmRHR=L@JwMIRfGFR_MOQaJPQKQIS0O:P#LLJ2"
"KTOZJ9Q)LvRZJsOUOfGORqKhOiQNO{T`K[KkMIG]R\"M>H7J4JyN;TjQOR8S*TRQ1P)K[JVPiQrKrOyLCL'MOKlNQQSKAMoM4>PQi"
"UYIfMkLANgLPL&GUQ`OBQ<M{OmK+JBN.I$Q9PKM@OaREPOMOQTRCO6SlJNLgM6RBNAM7N/NYOc?{LiKMDOL,SFPWObM6DzP.KaI."
"PzHpI4RsIiOYVWQ{QoBFIRFiM=G9E'UzMlEELST+TTMrSuSRRsMeMCJgQsKnU3U)OSTbJfQ\\J#LvP#AWN\\FYL7KLL!I6OkNVKjR7"
"M@DrOhPGQHP9NLMwMKM<L]MdO3QVKyO!M,O?QRNgM=N3PiP3N?LsP)NyUYU,CfH2JgGZI;I+KOS?MBFiLyD\\^7E^KcW+F'TCKnH`"
"S)D;PM";
    for(int j=0;j<4753;j++){
        int q=(str[2*j]-33)*91+(str[2*j+1]-33)-4140;
        netW[j]=q*0.00070291995196f;
    }
}
template<int I,int O> inline void dense(const float* __restrict x,const float* __restrict w,float* __restrict y){
    for(int j=0;j<O;j++) y[j]=w[I*O+j];
    for(int i=0;i<I;i++){
        for(int j=0;j<O;j++) y[j]+=x[i]*w[i*O+j];
    }
    for(int j=0;j<O;j++)y[j]=max(y[j],.05f*y[j]);
}
inline double valueNet(V d,V v,V u,V o,double w){
    alignas(32) float a[48],b[48];
    double raw=features(a,d,v,u,o,w);
    dense<24,48>(a,netW,b);
    dense<48,48>(b,netW+1200,a);
    dense<48,24>(a,netW+3552,b);
    float y=netW[4752];
    for(int i=0;i<24;i++)y+=b[i]*netW[4728+i];
    return raw+y;
}


// Fast estimate for a sprint to the finish. Recompute the residual target
// after each turn until the unconstrained optimal acceleration is attainable.
inline V steer(V u,int angle);
inline double fraction(V a,V d);
inline double sprint(V d,V v,V u){
    double t=0;
    for(int i=0;i<11;i++){
        if(len2(d)<360000)return i;
        int lo=0;
        for(int k=16;k;k>>=1){
            int j=lo+k;
            if(len2(d-v*drift[j])>(reach[j]+600)*(reach[j]+600))lo=j;
        }
        double l=norm(d-v*drift[lo])-reach[lo]-600;
        double r=norm(d-v*drift[lo+1])-reach[lo+1]-600;
        double a=clamp(l/max(l-r,1.),0.,1.);
        t=i+lo+a;
        V z=unit(d-v*(drift[lo]+a*(drift[lo+1]-drift[lo])));
        if(dot(u,z)>COS18 && lo>=1)return t;
        if(dot(u,z)>COS18)u=z;
        else u=steer(u,cross(u,z)>0?A:-A);
        if(!lo||len2(d-v)<1300000.){
            double best=1.01;
            for(V m:{v,v+u*200,v+u*100}){
                if(Race::through(m,d))best=min(best,fraction(m,d));
            }
            if(best<=1)return i+best;
        }
        if(dot(z,u)>0)v=v+u*200;
        d=d-v;v=v*.85;
    }
    return t;
}


inline double after(V p,V v,V u,int reached){
    if(reached<need-1)return valueNet(cp[reached+1]-p,v,u,out[reached+1],leg[reached+1])-base[reached];
    return sprint(cp[reached+1]-p,v,u)-base[reached];
}
struct Gene{short a,w;};
struct Path{
    Gene g[H]{};
    double cost=1e8;
    int end=H,first=H;
    void shift(){
        memmove(g,g+1,(H-1)*sizeof(Gene));
        g[H-1]={0,200};
        cost=1e8;
    }
};
inline V steer(V u,int angle){return rot(u,dirs[B+angle]);}
inline void coast(V& p,V& v){
    p={floor(p.x+v.x+.5),floor(p.y+v.y+.5)};
    v={trunc(.85*v.x),trunc(.85*v.y)};
}
inline double fraction(V a,V d){
    double b=dot(a,d),c=len2(d)-360000.;
    return c<=0?0.:c/(b+sqrt(max(0.,b*b-len2(a)*c)));
}
inline double miss2(V m,V d){
    double t=dot(d,m);
    if(t<=0)return len2(d);
    double l=len2(m);
    if(t>=l)return len2(m-d);
    return len2(d)-t*t/l;
}

#ifndef EXTRA
#define EXTRA 3500
#endif
#ifndef DEPTHWT
#define DEPTHWT 0.12
#endif

#ifndef LAG
#define LAG 0
#endif
int launch=-1;
struct Runner{
    Pod s;
    int aim,depth,limit;
    void reset(Pod pod,int depth_=1){
        s=pod;aim=s.passed+1;depth=min(need-s.passed,depth_);
        limit=H;
    }
    double eval(Path& path){
        V p=s.p,v=s.v,u=s.u;
        int k=aim;double bestMiss=1e10, partial=0;
        path.first=H;
        for(int i=0;i<limit;i++){
            Gene g=path.g[i];
            u=steer(u,g.a);
            V prev=p;
            if(i>=s.cooldown)v=v+u*(i==launch?650:min(200,(int)g.w));
            coast(p,v);
            V m=p-prev,d=cp[k]-prev;
            double b=miss2(m,d);
            if(b<360000.){
                if(k==aim)path.first=i+1;
                if(k==aim+depth-1){
                    path.end=i+1;
                    if(k==need)return i+fraction(m,d)+partial;
                    return i+1+after(p,v,u,k)+partial;
                }
                partial=DEPTHWT*(i+1+after(p,v,u,k));
                k++;bestMiss=1e10;
            }else if(b<bestMiss){
                bestMiss=b;
                path.end=i+1;
            }else if(b>bestMiss+4000000. && bestMiss<9000000.)break;
        }
        if(k==aim)path.first=path.end;
        return 38+.4*path.end+(sqrt(bestMiss)-600)*.004+(aim+depth-1-k)*18;
    }
    void direct(Path& z,int style){
        V p=s.p,v=s.v,u=s.u;
        int k=aim;
        double lead=1+rf()*4.8;
        for(int i=0;i<H;i++){
            V d=cp[k]-p;
            V a=d-v*lead;
            if(style!=0 && k<need && len2(d-v*2)<4500000.)
                a=a+out[k]*(style*900.);
            int r=clamp(int(atan2(cross(u,a),dot(u,a))*D/rad),-A,A);
            if(!turn && !i)r=rr(30*D);
            u=steer(u,r);
            int w=dot(u,a)>0?200:0;
            if(len2(d)<18000000. && k<need && ri(4)==0)w=0;
            z.g[i]={(short)r,(short)w};
            if(i>=s.cooldown)v=v+u*w;
            V prev=p;coast(p,v);
            if(Race::through(p-prev,d))k++;
        }
    }
};
inline void mutate(Path& z,int len,int scale=100){
    int i=ri(len),op=ri(16);
    Gene& g=z.g[i];
    int mx=!turn&&!i?B:A;
    if(op<5){
        if(op==0)g.a=sign()*min(mx,A);
        else g.a=clamp(g.a+rr(1+ri((!turn&&!i?A*2:A)*scale/100+1)),-mx,mx);
    }else if(op<9){
        if(op<8)g.w=ri(3)?(g.w>100?0:200):ri(201);
        else g.w=clamp(g.w+rr(1+scale),0,200);
    }else if(op==9){
        if(i+1<len && (turn||i))swap(z.g[i],z.g[i+1]);
    }else if(op<=11){
        int j=min(len,i+1+ri(5)),sg=sign();
        for(int k=i;k<j;k++){
            if(op==10)z.g[k].a=sg*A;
            else z.g[k].w=sg>0?200:0;
        }
    }else if(op<=13){
        int j=min(len-1,i+1+ri(5));
        int a=clamp(g.a+rr(1+ri(scale*A/100+1)),-mx,mx);
        z.g[j].a=clamp(z.g[j].a+g.a-a,-A,A);g.a=a;
    }else if(op==14){
        int j=min(len,i+2+ri(7));
        for(int k=i+1;k<j;k++)z.g[k-1]=z.g[k];
    }else if(i>0 || turn){
        int j=min(len-1,i+1+ri(6));
        for(int k=j;k>i;k--)z.g[k]=z.g[k-1];
    }
}
struct Pop{
    static constexpr int N=12;
    Path a[N];
    void add(const Path& z){
        if(z.cost>=a[N-1].cost)return;
        int i=N-1;
        while(i && z.cost<a[i-1].cost)i--;
        if(i && z.cost==a[i-1].cost)return;
        for(int j=N-1;j>i;--j)a[j]=a[j-1];
        a[i]=z;
    }
    int pick(){return ri(1+ri(N));}
    Path child(int scale){
        int j=pick();
        if(a[j].cost>=1e7)j=0;
        Path z=a[j];
        int len=min(H,z.end+int(z.cost>37)*4);
        int m=ri(100);
        if(m<12){
            int k=pick(),cut=ri(len);
            if(a[k].cost<1e7 && k!=j)
                for(int i=cut;i<len;i++)z.g[i]=a[k].g[i];
        }
        if(m>=6){
            int num=m>80?2+ri(4):1;
            while(num--) mutate(z,len,scale);
        }
        return z;
    }
};
Path memory[MAXP];
int memoryTurn[MAXP];
#ifndef ITERS
#define ITERS 4200
#endif

// Construct different continuous turns. The line of approach changes as the
// residual displacement (after coasting) rotates through the corner.
void corner(Runner& r,Path& z,int it){
    Pod s=r.s;V d=cp[r.aim]-s.p,o=out[r.aim];
    int rough=clamp(int(eta(d,s.v,s.u)+rf()*2.8+(it%3)*.45),2,25);
    V raw=d-s.v*drift[rough],line=unit(raw);
    double ang=atan2(cross(raw,o),dot(raw,o))/rad;
    int sg=ang>0?1:-1;
    if(abs(ang)>145&&ri(4)==0){ang-=360*sg;sg=-sg;}
    if(r.aim==need)ang=0;
    double ini=rf()*min(48.,abs(ang)*.45);
    double last=abs(ang)*(.25+rf()*.7)+ini;
    int startTurn=rough-int(last/18.);
    int brake=0,go=0;
    if(abs(ang)>95){
        int width=ri(5);
        brake=rough-ri(3)-width;go=brake+width;
    }
    V u=s.u;
    for(int i=0;i<H;i++){
        int a=clamp(int((max(0,i-startTurn+1)*18.-ini)*sg*D),-B,B);
        V want=steer(line,a);
        int lim=(!turn&&!i)?B:A;
        int g=clamp(int(atan2(cross(u,want),dot(u,want))*D/rad),-lim,lim);
        u=steer(u,g);
        int w=((i>=brake&&i<go)||dot(u,want)<.1)?0:200;
        z.g[i]={(short)g,(short)w};
    }
}
#ifndef ISLANDS
#define ISLANDS 3
#endif
void searchStage(Pop& p,Runner& sim,int iters,double until){
    for(int i=0;i<iters;i++){
        if(!(i&31)&&ms()>=until)return;
        Path z=p.child(i*4>iters*3?25:110);
        z.cost=sim.eval(z);
        p.add(z);
    }
}
// Fit the second checkpoint separately to each first-leg finalist.
// This gives the joint search feasible parents on both sides of the turn.
Path solo(int id,Pod s,int budget,double until){
    Runner sim;sim.reset(s);
    int reps=budget>2300&&id==0?ISLANDS:1;
    if(norm(cp[s.passed+1]-s.p)<1800){reps=1;budget=min(budget,1600);}
    Pop finals;
    Path z,alt[10];
    int cnt=0;
    for(int j=0;j<reps;j++){
        Pop a;
        if(!j&&turn&&(!id||memoryTurn[id]==turn-1)){
            z=memory[id];z.shift();z.cost=sim.eval(z);a.add(z);
        }
        for(int i=0;i<29;i++){
            if(i<10)sim.direct(z,i%4);
            else corner(sim,z,i);
            z.cost=sim.eval(z);a.add(z);
        }
        searchStage(a,sim,budget*3/4/reps,until);
        for(int i=0;i<5;i++)finals.add(a.a[i]);
        alt[cnt++]=a.a[0];
        if(ms()>until)break;
    }
    searchStage(finals,sim,budget/4,until);
    Path best=finals.a[0];
    if(id||!EXTRA||s.passed>=need-1||best.first>=20||ms()>=until)return best;
    Pop joint;
    Runner more;more.reset(s,2);
    if(turn){z=memory[id];z.shift();z.cost=more.eval(z);joint.add(z);}
    int extra=turn?EXTRA:EXTRA*3;
    for(int i=-1;i<cnt&&ms()<until;i++){
        z=i<0?best:alt[i];
        if(z.cost>best.cost+1.7||z.first>20|| (i>=0&&z.cost==best.cost))continue;
        Pod x=s;
        int f=z.first;
        for(int j=0;j<f;j++){
            int w=j==launch?650:min(200,(int)z.g[j].w);
            x.u=steer(x.u,z.g[j].a);
            if(!x.cooldown)x.v=x.v+x.u*w;else --x.cooldown;
            coast(x.p,x.v);
        }
        ++x.passed;
        ++turn;launch-=f;
        Runner next;next.reset(x);
        Pop b;Path a;
        for(int j=0;j<28;j++){
            if(j<11)next.direct(a,j%4);
            else corner(next,a,j);
            a.cost=next.eval(a);b.add(a);
        }
        searchStage(b,next,extra/(2*(cnt+1)),until);
        --turn;launch+=f;
        for(int j=f;j<H;j++)z.g[j]=b.a[0].g[j-f];
        z.cost=more.eval(z);joint.add(z);
    }
    if(joint.a[0].cost>=36.)return best;
    searchStage(joint,more,extra/2,until);
    return joint.a[0];
}
// Opponent tracking and collision-aware part of the search.
constexpr int MX=64,HT=9;
#ifndef HORIZ
#define HORIZ 5
#endif
#ifndef SAMPLES
#define SAMPLES 27
#endif
#ifndef TACT
#define TACT 685
#endif
#ifndef ADV
#define ADV 0.53
#endif
double rest[64];
Pod last[MAXP];
Gene command;
double boostBelief[MAXP];
void learn(){
    if(!turn){
        for(int i=1;i<P;i++)boostBelief[i]=1.;
        rest[need]=0;
        for(int k=need-1;k>=1;k--){
            double d=base[k];
            if(k+1!=need)d=valueNet(cp[k+1]-cp[k],{0,0},out[k],out[k+1],leg[k+1]);
            rest[k]=rest[k+1]+d;
        }
        return;
    }
    V ownForce=last[0].v;
    if(!last[0].cooldown&&command.w>0)ownForce=ownForce+q[0].u*command.w;
    V impulse=q[0].v*(1/.85)-ownForce;
    for(int i=1;i<P;i++)if(!q[i].state){
        Pod& e=q[i];Pod old=last[i];
        V now=e.v*(1/.85);
        V dv=now-old.v,m=e.p-old.p;
        bool hit=norm(m-now)>2.5 || (P==2&&norm(impulse)>5.);
        int cd=max(0,old.cooldown-1);
        if(hit){
            if(P==2){
                V delta=impulse*(command.w<0?10:1);
                V a=dv+delta;
                double err=min({norm(a),norm(a-e.u*200),norm(a-e.u*clamp(dot(a,e.u),0.,200.)),norm(a-e.u*650)});
                if(norm(dv+delta*.1)<max(4.,err))cd=3;
                else if(norm(a-e.u*650)<20)boostBelief[i]=0;
                else if(dot(a,e.u)>12)cd=0;
            }else if(norm(dv)>285&&norm(dv-e.u*650)<110)boostBelief[i]=0;
        }else{
            if(norm(dv)>400)boostBelief[i]=0;
            if(norm(dv)>6)cd=0;
        }
        if(P==2&&!hit && norm(m-old.v)>80){
            V inferred=unit(m-old.v);
            if(dot(inferred,e.u)>.99995)e.u=inferred;
        }
        if(P==2&&turn>1 && abs(dot(e.u,old.u)-COS18)<.0026){
            V predicted=steer(old.u,cross(old.u,e.u)>0?A:-A);
            if(dot(predicted,e.u)>.999952)e.u=predicted;
        }
        e.cooldown=cd;
    }
}
inline void moveSegment(Pod& a,V to,double startT,double endT){
    V d=cp[a.passed+1]-a.p,m=to-a.p;
    if(a.passed<need&&Race::through(m,d)){
        if(++a.passed==need)a.done=startT+(endT-startT)*fraction(m,d);
    }
    a.p=to;
}
inline V rounded(V a){return {floor(a.x+.5),floor(a.y+.5)};}
inline void endMotion(Pod& a,double startAt=0){
    moveSegment(a,rounded(a.p+a.v*(1-startAt)),startAt,1.);
    a.v={trunc(a.v.x*.85),trunc(a.v.y*.85)};
}
inline void acc(Pod& a,Gene g){
    a.u=steer(a.u,g.a);
    if(g.w<0)a.cooldown=3;
    else if(a.cooldown)a.cooldown--;
    else{
        a.v=a.v+a.u*g.w;
        if(g.w==BOOST)a.boost=0;
    }
}

// A pass or a miss by a few units can change the result by ten turns.
// Resolve such cases with short, deterministic rollouts.
inline double approach(V d,V v,V u,int k,double e){
    if(len2(d)>11200000. || len2(v)<68000.)return e;
    double t=dot(d,v)/len2(v);
    if(t<-.5||t>3.2)return e;
    double best=1e6,miss=1e9;
    V aim=unit(d-v*clamp(t+.15,1.,2.5));
    for(int s=0;s<7;s++){
        V z=u,p{},vel=v;
        for(int i=1;i<=3;i++){
            if(s<=2)z=steer(z,(s-1)*A);
            else if(dot(z,aim)<COS18)z=steer(z,cross(z,aim)>0?A:-A);
            else z=aim;
            int w=s==3?0:s==4?95:s==5?(i==1?0:200):200;
            V m=vel+z*w;
            double b=miss2(m,d-p);
            if(b<360000){
                V nextD=cp[k+1]-cp[k]+d-p-m;
                double y=i+eta(nextD,m*.85,z)-base[k];
                best=min(best,y);
                break;
            }
            miss=min(miss,b);
            p=p+m;vel=m*.85;
        }
    }
    if(best<30)return min(best+.15,max(best-1.1,e));
    if(miss>400000&&t<2.6){
        V des=unit(d-v*4.7);
        for(int i=0;i<2;i++){
            u=dot(u,des)>COS18?des:steer(u,cross(u,des)>0?A:-A);
            if(dot(u,des)>.15)v=v+u*200;
            d=d-v;v=v*.85;
        }
        double a=2+valueNet(d,v,u,out[k],leg[k]);
        return max(e,min(a-.3,e+6.5)*.85+e*.15);
    }
    return e;
}


double estimate(Pod a){
    if(a.passed>=need)return a.done-1.;
    int gap=a.cooldown;
    for(int i=0;i<gap;i++){
        endMotion(a);
        if(a.passed>=need)return i+a.done;
    }
    int k=a.passed+1;
    V d=cp[k]-a.p;
    if(gap){
        V r=unit(d-a.v*min(5.3,norm(d)*.0012));
        if(dot(r,a.u)>dirs[B+A*gap].x)a.u=r;
        else a.u=steer(a.u,(cross(a.u,r)>0?1:-1)*A*gap);
    }
    double e;
    if(k==need)e=sprint(d,a.v,a.u);
    else e=approach(d,a.v,a.u,k,valueNet(d,a.v,a.u,out[k],leg[k]));
    return gap+e+rest[k];
}
// Cache value estimates across branches with identical post-impact states.
struct Entry{
    int x,y,vx,vy;
    int hx,hy,meta;
    float value;
};
constexpr int CT=32768;
Entry table[CT];
inline double remaining(const Pod& a){
    if(a.passed>=need)return a.done-1.;
    unsigned x=int(a.p.x),y=int(a.p.y),vx=int(a.v.x),vy=int(a.v.y);
    unsigned hx=int(8192*a.u.x),hy=int(8192*a.u.y);
    int meta=a.passed*4+a.cooldown;
    unsigned h=(x*8819u+y*389u+vx*727u+vy*1559u+hx*17u+hy*227u)*2654435761u;
    Entry& e=table[h>>17];
    if(e.x==int(x)&&e.y==int(y)&&e.vx==int(vx)&&e.vy==int(vy)&&e.hx==int(hx)&&e.hy==int(hy)&&e.meta==meta)
        return e.value;
    e={int(x),int(y),int(vx),int(vy),int(hx),int(hy),meta,float(estimate(a))};
    return e.value;
}
double baseline[MAXP];
double adv[MAXP];
struct Motion{
    Pod before; // after acceleration
    Pod after;
    bool shield;
    double val;
};
inline void advance(Motion& a,Pod& x,Gene g){
    acc(x,g);
    a.before=x;a.shield=g.w<0;
    endMotion(x);
    a.after=x;
}
struct Scenario{
    Motion opp[HT][MAXP];
} scenarios[MX];
int K,L,enemy[MAXP],M;
Motion plan[MAXP][HT];
inline int limitTurn(V u,V d){
    if(dot(u,d)>0 && dot(u,d)*dot(u,d)>COS18*COS18*len2(d))
        return int(atan2(cross(u,d),dot(u,d))*D/rad);
    return cross(u,d)>0?A:-A;
}

// Enemy-only motion can be reused until the first player contact. Record
// piecewise constant velocities on frames with enemy-enemy contacts.
struct Segment{
    V p,v;
    double t,len;
    int car;
};
struct Events{
    int n;
    Segment seg[42];
    inline void add(const Pod& p,double t,double len,int k){
        if(n<42)seg[n++]={p.p,p.v,t,len,k};
    }
};
Events events[MX][HT];
template<bool ME> int integrate(Motion* m,Events& ev,Pod* a,const Motion* mine=nullptr){
    int count=M+int(ME);
    double since[MAXP]{};
    bool shields[MAXP];
    int first=-1;
    if(!ME)ev.n=0;
    for(int k=0;k<M;k++){
        a[k]=m[k].before;shields[k]=m[k].shield;
    }
    if(ME){a[M]=mine->before;shields[M]=mine->shield;}
    double t=0;
    for(int it=0;it<20;it++){
        int x=-1,y=-1;
        double d=1-t;
        for(int j=0;j<count-1;j++)if(a[j].passed<need){
            V b=a[j].p+a[j].v*(t-since[j]);
            for(int k=j+1;k<count;k++)if(a[k].passed<need){
                V r=b-a[k].p-a[k].v*(t-since[k]);
                double f=Race::hit(r,a[j].v-a[k].v,d);
                if(f<d){x=j;y=k;d=f;}
            }
        }
        if(x<0)break;
        if(y==M&&first<0)first=x;
        t+=d;
        if(!ME){
            ev.add(a[x],since[x],t-since[x],x);
            ev.add(a[y],since[y],t-since[y],y);
        }
        V px=a[x].p,py=a[y].p;
        a[x].p=px+a[x].v*(t-since[x]);
        a[y].p=py+a[y].v*(t-since[y]);
        Race::bounce(a[x],a[y],shields[x],shields[y]);
        V bx=a[x].p,by=a[y].p;
        a[x].p=px;a[y].p=py;
        moveSegment(a[x],bx,since[x],t);moveSegment(a[y],by,since[y],t);
        since[x]=since[y]=t;
    }
    for(int j=0;j<count;j++){
        if(!ME&&ev.n&&a[j].passed<need)ev.add(a[j],since[j],1-since[j],j);
        endMotion(a[j],since[j]);
    }
    return first;
}
#ifndef TRAFFIC
#define TRAFFIC .52
#endif
inline double congestion(const Pod& a,Pod* cars){
    if(a.passed>=need)return 0;
    double value=0;
    V u=unit(cp[a.passed+1]-a.p);
    for(int j=0;j<M;j++){
        const Pod& b=cars[j];if(b.passed>=need)continue;
        V r=b.p-a.p, v=b.v-a.v;
        double l=len2(r);
        if(l>12000000.)continue;
        double near=miss2(v*1.4,r*(-1));
        double f=max(0.,1.-near/2360000.);
        double front=clamp(dot(r,u)/1150.,-.8,1.);
        value+=(.65+.65*front)*f;
    }
    return min(value,2.)*TRAFFIC;
}



// Relative heading coordinates for the action distribution predictor.
inline void policyFeatures(float* f,V d,V v,V u,V o,double w,
    double lastA,V prev,int cd,bool fin,V r,V v2,V u2,int cd2){
    V z=unit(d);
    double l=norm(d);
    double t=clamp(dot(d,v)/max(1.,len2(v)),0.,6.);
    V a=unit(d-v*min(5.0,l*.0009));
    V h=unit(d-v*clamp(t,1.,5.));
    V b=d-v*t;
    V dv=v2-v;
    V rv=unit(r);
    f[0]=dot(u,z);f[1]=cross(u,z);
    f[2]=dot(u,v)/600;f[3]=cross(u,v)/600;
    f[4]=dot(u,o);f[5]=cross(u,o);
    f[6]=l*.0003-1;f[7]=min(2.,1200/max(1.,l));
    f[8]=dot(u,a);f[9]=cross(u,a);
    f[10]=dot(u,h);f[11]=cross(u,h);
    f[12]=dot(u,b)/max(750.,norm(b));f[13]=cross(u,b)/max(750.,norm(b));
    f[14]=min(2.,norm(b)*.001)-1;f[15]=t/3-1;
    f[16]=lastA/18.;f[17]=clamp(dot(u,v*(1/.85)-prev)*.01-1,-1.,1.);
    f[18]=cd*.55;f[19]=fin;
    f[20]=dot(u,rv);f[21]=cross(u,rv);
    f[22]=dot(u,u2);f[23]=cross(u,u2);
    f[24]=dot(u,dv)/750;f[25]=cross(u,dv)/750;
    f[26]=norm(r)<2400?1.:0.;f[27]=cd2*.5;
    f[28]=min(2.,norm(r)*.0008)-1;
    f[29]=dot(dv,rv)*.0016;
    f[30]=cross(rv,dv)*.0016;
    f[31]=min(2.,norm(r+dv)*.00125)-1;
    for(int i=0;i<2;i++)for(int j=0;j<4;j++){
        V diff=dv+u2*(200*i);
        if(j)diff=diff-steer(u,(j-2)*A)*200;
        double v=clamp((sqrt(max(0.,miss2(diff,r*(-1))))-800)*.005,-1.,1.);
        f[32+i*4+j]=v;
    }
    f[40]=clamp((norm(d-v)-600.)*.002,-1.,1.);
    f[41]=clamp((norm(d-v*1.85)-600.)*.002,-1.,1.);
    f[42]=dot(z,o);f[43]=cross(z,o);
    f[44]=w/5000.-1;
    f[45]=dot(v,o)*.0018;
    f[46]=cross(v,o)*.0018;
    f[47]=norm(v)*.002-1;
}

alignas(32) float actionW[4816];
void unpackActions(){
    const char* code=
"NsP#MpLMGxP5LhJAL8PKPXRGT<Q$OKKZNvRiJ0OlQRJ\\SjN'DeJ'IDT,M!Q7UEJ>N?PjJDSyG<IWU4NTL`MYL{R\"PCPuS]QfTBMk"
"RvPTRbIdK!R/RFZ\\N,SPDz>?RcJ;QwJdI&NtJ+]CJQI?QqR{GtIL^JL_J+QdNUU*Z*W:UBQZNTI$X{O&FvW6RWLPN9L.JEICY6R>"
"M^PMYoSoS-OEHpWoF7P2N]I3JGQ`MaObOxO/M,UtWEI+KQNSSOM3S_H<IBHKNcI0P=METRLbJSQ^ORM_J#WIW8M6N?M>O#O)\\J@5"
"NaHKU[QQJ.THSEMfFiQVMELiHVJ`LmMbO=W(LYW;?BT+P3Q{H%J<HmMPK.T.K8MsO*LrH&PMF`GiFBP4QAKT^;JdEGA^RgMQBYQb"
"JnN[R_LSLSUrLxNjLLM=UYOGV[P`S+BFQ(LJGuT&FvI*O4N?J2S5_nMmTmOKO4L.QLH-H]E,OQN;A7FtT(NvL0\\*LRTcPcP-V9G^"
"SNP.TaQ!J(LZJ@I/R$OOMpHtSbARMmA+TvHLP6SkK#O8V0WZRaJ/M2S(NNFCDUP0O\\LuMuM'SDKaK;UPDgD*Mq@$6bLpR5:PWQHx"
"_>O/NXT1V<TEN$I>SYHtMZ<GHN?Q:MS=TbU=QOIfHIW-YOI@GXViDaC?V#LA<pPZP)F2JSJzTZBFMWOASCM[PAK#TbUOK4LVI9SW"
"K=HhGHK'R]SAKp@yU2IrKiMhSEQoIjB!KhS'C[IjM6FYTjM\\NbS'ArG_@SGXO-NlV5L-QGShLXKzLfTlL3OLWcP;Q_GlQxJ;PgNk"
"UoRcJEU\\OOMRJlN6F_NhP;V\"R'H5ScNPWqT:AuT$F4KZSpMcJ1M=KJG9VZPcP$PxSjSqOMRVKMLGN:PvJNZ2KCIYE<GgO\\IDNBGl"
"F)PRP+[MKBQXXCL_V,Tj[aLrJ>OLSsR2UVKKK<L7RLNFPqM%CZOZPfNbP1NgO8RZL`FvK{RJN(JgHSLlOrJqT1NgMkKnJqNyQWO<"
"PqR;EpNCPLPIL!SWV&R;M'OTQ*Q$CAXYM<OdR@G1RWGJL3JhVMNtR>Q9I9MUQxLeJ2Q0K#MmG&RaL-NsI8KBPcNYP-LNM_LnMlXK"
"M6PbOoGTMRO^QWBzOiO#L/KMNeR?M-Q5PnRvR\"OlMpM8PSP&KTL?TMShSsH$KvJzQ/LzN'RmH=H$ITT$K[NmR(TJS#O1PMLcS'H4"
"J?L?OcQ{PIPZIRT;T?TSHxOHRyMmM>M(U4GbJoOdQvQ8J\\S_A\"KSQyP_IsQ:J:PNODSEXjGSGzIZUPMMPNS?P0RHRzO5IIE:QcE["
"WcJ>LcJ:KbMFO\"JSZ7IgUKNDT]J_L_IpKLLeNJZFM^P+E,Q5KhDJVwN>SXORHgJbGTVJVXP&LBL'EdJwNdEoJ?XyB,FzO7RDP0H]"
"N,WwIDQ]RkQTQHQ^IjPKR!HaWN@,J:JLO.VTIWGmTbP1OrPPHQFXJ[RAKWLtM'N>LcOuMNQ;R8U%ShUiYbTjQNL,H0KtG@NgQ'Rg"
"Nn7)T<RkOWSmJ2T%J:MBPIC2WzOLNnMhNRLxHhPqB%S_C\"TgQ#B%M=OK?Q\\2M[JM[MM*QmORCQY*N8PcNxM]NmHROa?YV;V(J2R<"
"U,V/Q4N0O0MSFiDdN4N@O9NZZdM8SXI#OJNsOGR-F?K#P'FiPKO;MQM9P-N3QwO;M)GpP.UPI>P<N5MmI4L\"MCPpO;QsSgOxNWQ\\"
"MkO$SW`nUmO=MNIfMwNKGNM,N5M$GTEGRsXoS`R,Jt)]J,L'Dh*mUvOa_2NmBtH1VmL;]=L{I+FK!\"X>JCWIU0RYM7P^YmEJO\\N7"
"OMIbGPJd[GTyREF@Kq\\'H[PMF{Bq<Y9gS/DB%>L*W{BNS+V&KBVWSBT/J`M$Q2A@_cV'Xh)%M89^8<WUT@[tV]J1TsY8b1Q7OX[\\"
"S[`n=%NJEHS']vC/L@QAK5VWL{IxN(MUN1O3R,N3L*PePgMeE{Zo\\TLHL6I1KOL3O2NZJ[L'Q;N/L\"I[PsKlCWS[O'J3W:M1WaIc"
"N-EwN;RMNbN3MHPlN'McJ'SpKcQWPJU(M/Q\"Q]KtK-O>S4UHQHDzUxLSQFQIR+MYN:K0M0N#KRNsO'O_OXL`LtLkJnQjIFM=NLI^"
"N1]+M)W(M;NfMBJlQHIIKpO0NqJKPhO`NAKXLGODNoLZVvPjOzI6PSNUSyOBO[SlQ.MHNXO-PJFGJ]N]NPQ3SZNAP>L:OmW3OXSf"
"NoP=MrKOOONqN\"P9S%NrNGMwPoM.L^M2I]OUKPIoO-M=LHKfOeOXL7L\\J/K!O%RjOZQIJeNoP{JkMlLPKEPQJ?O1NwLTOQLdM@O&"
"OyNiNlQ;HrRfNTQ@NKJBL1O#M4JqM%M;IZNTTBQAW,ItHbOUJbNFK-Q{PfLEMoQ+KiQPMcLlNIN(L9LqJXOMO1RlKpRoMBM4N{?E"
"N;R#SxN<FQQ{KnH\"I%RNMbNBJbN[IIN%NCP[JpO<O=MJNKK^SPL4QoOWP?S5SNK@FBX+OKOdP`MJPORYMeQUQaV6KAR_OCNmK$O."
"M*OZOAKVNZOZMHN>G`K#KxHnJpP]P/RwN*H;JRJ7O*L>I`KCSaPAMBNIT)MiTGO\"NUP/O;NKM[RxK;KTKBOTS>PUL/J)M`P?MSPd"
"N?Q,LWL,M-NpLqJqJsOmJnIJJFNsRcJDOyOtLPP+J{J1M'KCNaMoMtOAG:N&LKM\\O0R>NDKILQO]NJFVMHL{PfP&J6J0V\"O2M\"N4"
"NXOUM0N?U_IBNlP.W2RiCHJ6G@X9VxJ,RfL0O<N3RBO[McLULaTPSTZXQ2M[Y=V\\M+PBLpItO&LBH[MYOyZqPtHqP>QTKeHzQ/NZ"
"TRKPJqLpN{Y@JYEOV^IiP^MKT6NPIBQ#QSL8ROQvQ\\RNOCILFMI?QpPaSmNpRwI,RaEiRUB!PPJMO*59J*L>R\"OfQ:R^L`PJPAN1"
"MjM`QST_N/M&K9RcL2R$N\\LVL6LvKsDISVMoNBL]LiOOLVR#M>NhM9M/O6RKOFP`PDPfNnIYO?L4JQNMLVKsOXP6QsJSJQOsMAQ>"
"S+IoT,R#MkMXP#RXPqMuL@R&O0J?M3KTRTL*LPK:O+N<TBQdTiTGP9KLR7D7NYG(JnRfS*8cJeS$INJsJ{K<R7OSKzOBP>L1MtRA"
"MSPpIoU3IMOGRdO$N:LiPhKXO?S5N5PRIoV9G'BwM-P7OWKkKDQpJBN4MxNeQ\"KQOgEaTEK/QpXvN_PZKgMMKdLtO$S#QEQTTgG0"
"NBJ9QNK.J_NEL!PiK{O.PwKKL9J?QFL{SpPeJLGEHzPbRbK@HOQ>S\"S\\PuNRMMCGNlJaOkLoMsMxM5PMJ<OtN:KvP&PsNDF<S6Q-"
"PxOBHdRLP%KjNzK^K#L+R[NqSdGhNEPmNAP9MZJ]OwM7OJR4LDK&R)O%KBEOOdO{HkP9QwN8KmOISpQ<M5K{HoK,KCE[I[PoSdI`"
"K2K;N5M'O[O4K8KMIbHWL^LnJ4I?M\\MEJCKCP-NHKXTtN%NGN@IEM6HSM^U^MdK6N`LrKjKJRbOqSqJ!PzMWIb`(QALYL`VnM2Nv"
"S,R&OrE>GsOmQ5RmGwW0LEL?GgS4NfTHNIMXNZF3H!QWVFHsPyDWOcFKN>NpNgV/L`SYJFR@RXTuL)M?J{MyQ^MkL+OcN0NwPPKG"
"S[ODNEP:NpKOJrK>JqPeSlN+IkS?JjN\"R`F8J/KsMyPGGIM[GqNwP]R5OHHRPsM!TVK=S9OKL9H3HxI.MRLrJERXQaMDLARQL_PL"
"QKIHP+PUIXHiFbI`Q2QVO#P.QYRCRBEiPPP)PjOoLILpO9JPOGJ#IoL_SeJ:M5L&QFRcOwPbLPK(M@OEOCJPSHOTQ'LXQ`PUR9Ju"
"NQPiPFMLL$M@P+OfP1K*Q0S$L.EER1LrOXMUMjL{FUO-J7M\"R9J5QpRcI3G$MvP<PnQ,N6P2OEL8O<P-J6RuQ1K,VhT2JoN!F+Pz"
"HmNkN/J\"TJW0FWEjPANmL+PMMzPCNyTGL>NhI&L1LQNbV{I5HaUXG@HmJ/T=T$QsOcQ-MvPEMQRSHSQ!R(L>UAO>P$Q$MkQ4P3Q."
"M?L4MmNaAxHnN;O)M-P9U2O]O!HfS4E2W'D_LoNTRNRTX&OvR/VdH0PoG>R0JDTcTNU(OiMnOJQ;Y:E\\K\"SiTQMbNRL$L:KwJyZN"
"S'S0U6TKU!TzD)HCMUMcU+N=GNWTNXL%U$OCWyGzSRO4QrKmLXM;Q.JhL#PrNpZ8M2MkPHHAQ#R;R]MfSsPSQVRuRhMKJ$N:NPKp"
"RJK)K5I&FTPGI@L#O6QTG%SJS8O(N,MBM.NZPBPOD@M^O0P@SoRjQLO/OFL&N*KBOsJqS3K>K^Q\\R+O=MZFBK0J8RfQxTYJuO'RW"
"QAQ#OkE8J+K2NtJyNYQNQLK#P0MnQMHII2JiL\"DaN2LmVMUVPrP_K4KBLBM_PjGHM%PIKnEjG$L4M5I\\JTO<NrRbLoLYI(LiROI`"
"UGODLLL0M*N`MXOwQTKdN\"V`JeMdK'N6MQL.KnQeNfKmQ8RbMpITL!QOI5T.T[JVP9G#IxOnF0PCL#MEPmMyH(R5KHM$N1HuK-ME"
"K0F:KDU;OuI>TOMvKCPjGVL/S!MAWNUXNgIZEPFqD^H@JhIpSwT%XyMAJ5G>MeN)H:G[RAN;Y\\U`FlOdICKF]]N.M$U'JhQ,SiK["
"H{J`FtJBP>O(P]MNO'MtMDNdK7NJN_KZLoNVKBM{Q'N4OyN/K.L]OSL?MTMqLhOEL+LsN`QGK(M2NsMKOMKxP6L<KCM9J-L3P)Nd"
"N?MoK)F?D-PYMuG\\>)O6Q7KVOHDm[dMXUPRrNaTXIrK6TCLnUZZ?GVM)RrM*ElNUF@UTM_O.OxMLJgQASSPaM8O\"HeRXOCR$DvP-"
"PzI!JAJPMoMvXuKrL>QdIZPfY;UiKSTvFXKjQnP$P?HfRyS.U,Q$L,H#L0MqL8NAS-KnNuM0R&R3QyKIK$WNN0NTUEF*T=M*L!Lw"
"GrGVRwSAQEQjP{QuH+U\\N^I8H(QcICL/QfS6N>LnL'MPTQKhM?OvO=L*L#BeMYSPJ3VdJ5QlI]Q8P<QRSNF%TGAtTmH`I^O_WRC["
"J2F]F\\L[McRqQkTnK(J)V3K6STN9HbRLQeOtS7Y1IZHiHdUJN1RZRDR?Q/R'J$TXJjT#GwJ#JjROMDQlKiQ>MPHMRoD?P:P3GES`"
"FlGLRvLfY%T\"MvNMG9@ONCTjWOQcSuNgJNO0OkU%FrJWUCE_Q>NFR`JlRN@MI^PgJ]Q>DnH%S\\O=NWK(S0NyV*?xTNJCUrZoUWEd"
"KPZ4G9PQRyNFUaO-Q{Xq@(L5MiG#YbBlRwRaG)X$FjV'R$DVFTI6L(QUO$YXNQMaHKG)N1QAGbK{UvG9SDO&PBJbUMD0KiNjTdG("
"NHG[C-N(V%OCNPHqA#GcOzKiOJP[UDLvJ*S3S8OEVEO`O&T?JnG<RGO9N>J4JBR7NwOsPPKlK1KiOVKFR<CfRJMPRVJ6QIVHPo<9"
"G&JPM:PBO]U+Q&KBO(H;MlO1M-MACdIxR_WZLfM'M5MEF)LIEtNTT<P#LGFOW_KRCyK]?'NrMeSuM0NmVCRjO'@$HIN@B7N3PIO6"
"FEH<J-ORJzLnN%PCPWOfR@JLQ*McVZ?JTfOCOTI!JLJIU]NRF<FWQeTaHJQ@KiSJSfN%MkL.G^SEMcSsG_QiNUIIS7HxUNHtV\"G["
"HSSlLxL>IfPRYUR4IRPeRZG]EOQ/L+I)XSSCGaRIM#N(QvFkN8KgFPOSNVSLO$I9Q=V*C\"HJLTD*T=PUS[B+HPPIFGKrLbO`I+QS"
"MdUcMSP$G7MF@kKkQ'QEH:JnP%RkT#KkLlQ^J_NGCIPiK&>9G-R#Q-KtSnV=N#M(C(LiGRLoUrJZP3TDKwS6QcNhIDKmQhLUDTOq"
"ONS:NEQ*PJQHQ>RrQ7SdJmM&\\-X2LEL<NDTTCkJTSaRrS\"PrJ5WTLhJ9O:RnJULFKnPdRXE\"LiQ@V0M=M/I'K0QlQ]F6L(TtB#TS"
"U&SQC3KfS;LYPaII:kT!DVO+QqM#IfNkM\"MuDgL7Q>JmRdIhMkX4IEMoQ>F%O?NIT!I>H@Q[JoVlKOQ*Q#JXQoG*K'J^O]R-GdP$"
"U0NmTOJfOyRVSVSNUxLrK5MKM@TzHIMvOTM`I2RkMaLTJvQuC.NUVnLhG&R>EDS:DKJfH!OyGVFzNZTDHkMANAK2N.M?PNPoMuQ2"
"SDNYQ_N@NZP5H6S^OfQIWzToX1PLMWR<JVL2T3V#I\"OdP(K7LvO,HWEWT<TXHGKoDvT`XzK/W.ObHDOvP/GRLCVyPlS4HePML2Pj"
"QLQdRhP)S`I\\C)OvN7J?Q@MzLGKnQkQ!KAMYI5QsN:P2D&KRPUWDT^W5QVM\"QhQWRMT$SaS1PlQEG?OTTZSlL.QrGiP;QDD{OSQ<"
"MQPZMiX^H&KfGmOxHdW=PqBn>dKWJ`PQK`HyJbQ*NlXtP\\NFG8LuArQ'MtPDX{H=NMG2MqN4V)MzHTL>K)T9G?AvW9OXQ&QDJ-T7"
"HUTQV*M]R(MLKfPMPhR%HxJqG=L%P5S6T-JXN*GSEWCzOqSQDULIRJFPRJK%QeWOL/JFPOP)Q*OXPKU?I2J5K\\J%NoP=VvLDKaSf"
"OZI?OrP=QHVgJ{R+H8DlNCMSO.M%N{TmQ(JfNnQ!HoY6TpKqO3SMVdS%W_SfJXUfK^YiQhHJKfQEK!T&O/StMlMfF*ELX4NPLdPZ"
"XbPmI?GdTC=CQmO0I4U7J(BMI7JYX8MxUoLiSLH^R[T-FYEEPTKtOGKSTMK]NxQ\\R$J.NU?FX:M:T*?qIePGMbN6K^PgP\"MrJ>II"
"H7DsLAQ4O3QCSjSJVeMxOwRCD!Fb?YQ5HNWDQ4L2WUX@JmLAGYLVLlE1S<Z-OtT9ORPXGCJXIBL[QyF+K]L9K*J;YeN[K8HhL@LX"
"UBVsPPL0N%H?TnPCP$OKO(N@NYS.]=J+RMJaN\"FiItMq>0R*JxU%NWMhP@H%U?L4R#Q8MiTAL<QlRSR4P8HtG+RGOpD6LyG{KEQ2"
"M7OyQ/R:MyR,M4L;MmNKKxL@N)S_EXUiJqTrN]W1@KRKLRI(MhT_M,PRH:QoF`QvUHJaTEO$OpDZTEL=PVMHHLObG&HuM/L1MDHX"
"LJDwQ[OWL{I&EQDyA[LOL)JzIXFFP.N:O3J`MgN#PGCNLyLdKNSMSfR6QhOwL+QPP6LmCfS>DoJc@BU#U/TtQ?QpW;QsEjQkPmSH"
"N7LtWYNtI;LKViPAN:OfEcIuJdU'K,K$JjL[ImNhSmNPG0S$LsNtR,Q,NfMnP8OxN8UDT@QKADMbUwMITAKREgH>LZJcI[HDE6TF"
"NwFxO8I#S\\PPY!SFMkPEK!KHJ0NhKsW=DETTE-E<G]GlO,SOQ&NfO\"NVJZUaLfN5S9XfXDMbI^R3UqQsUVG_SIS9L2SVE8N.L_No"
"E{MVTfPcZNLcOPRPVnN&VZKjQ&KnP]QdFLLWK#B,[tHDYpWNP%O'N7SnM;HlN4JASVU;NpU>IEFJTIJoM\\PkPsO{K[FOKANJ\\\"Ow"
"OALjI6F5PJLIS0DwQ{J+P/FTG[O1S/I5LsO>T/DJNqGoM^NnW[TeCoToCKR-HV8]P1L!O)S*Q/S/G:HkAILaEPJ0RfSxBwS(G-GX"
"HrWOK:PQN.V#FmVIGcNLVsT(RzOETBMHMbRLO'HHS8M8PlOkM^WSMWRzFtSIT1O]MHN`OQW2P\"PNPXP[NZT#AUJ4K=M@QRL/I<RA"
"O#I;K]BZT=T.UtXTTxPsHDM#HB\\RHNXDGBKKH\"LuLCP9@6R&T{VmUNN,WKJVK@KGL\\RIH>MDSOFLKFI#U^J[MTU[J>MJDST`WnF/"
"VsY]NNTaI>;*G)L-KWRyMqN.K`NPPaUpHRXfBpC4J%KvQ3NORsMeITNNOZU8R?V[H{N(OgITNlQ&SgO3KbJBIjP(PRL!RKHwQiP<"
"T$Q[L4L,JWS5PgKxI9OAJAU)N[P5M'UvQnIWG<N\\D5KLI\\RcOCP'OzPbShS2MPSgI(J'F.LSHyK#Q&QkS<M\\PmJiREG<MVTrL1Qw"
"DhHQMUQNB>PiOkG/N\\H:MzSwP0Q%TqPlGEFBSQMwN$H4Q>DrY\"H8J\"RkU>DZ>{;nP_JAMtU&H!JMIWOKKMQ4RCL&KsH3O>OkS5A4"
"DBR{CpR@HyM+<lJtMFJ!L6QQECG2P(JLD`HiQ=UzJ>K.NOGNL-I0KlI$U7EDU:L/QME(ZCH+K;NtQ,JIKMNfA!T4KeUKH4OY<\\H<"
"J3QSR:J?X0LuU_NXS?Z&Ko[oMDJsM;H(HrTPXeUTUcI$H^QkImIFQTCjD4V(Q+OGS,MXOeM\\S8IJQyN$QFI(K<VTGET]MeM$PYF!"
"GeF@TLK\"K<SZFRE=REICT(JYJ3HePOR{MgGKF'QXN\"F=KlF=RATsP(M'RRH-FGR<L!NXNPPHLORKL-JSM]QNQePIPYRrKtK>M$Kt"
"FGR*Q7NEZYS8OSH`OfP^NBRoMdOdSWI'QuMKG]RDOeV&IFIYR9P'I#HkT!O<JrK`Q1McNESaMBO.SrMaUZQYU<NtJiMVK.M)SjN1"
"M'S!N?OFUtSaSwTZI2GZT&Q/S2Q7RLP\\UJUAPBFlLXMJNmThQ(MZHdJyJ5PXOZTAOjR-N$J]I0Q?NSDmJQGzPmPZI`NYGrGZHITP"
"SONxJ?BcJfC@L!KhV[RCJvQbKzGXI2B:GcMuJoJhLmKfM(LCNGOkOdN{N]R(Q>KDKrOFPGLOT7QaNMNuN6P7MMQVP]P\\MyNcOkMN"
"NlN.N2SdNgR5KKLvN-O,LdOxSHB!NeP?.0M'N`P3NVSQK@R\\DS74J[EV2IH\"MvQDR>TdU(Us>UQEQs,eIDRQDyLaT2LwR4QcUUMU"
"NfJyQtI/JaOYS.IMC*>4QASJQ@MPP`DnO-QiQSG_U`D9S[NZH3VcM/B'Y>KME5IAJsDqVFO)I*TOGa<qIlGNB\"WvRsTpLhVjR3PG"
"NWKEP;PeMtQ%I'!>EDMRG)BXPcN:PARpPyF8]KI`OYH`S8NVH:W)KW?XTQY*U/V0N'Y(IPH(J3Q!MvQ5N+VgMLKpI=?'K'J]54M5"
"TiK@Q%L)UrHuJuP)TtJMO!S3N%LaThOd).O<N*L8Q$P2N6QcN8DAT{E+D(RjSwLhNVTIM9S.TsS1O[J@!PJSMXL&L/Q.KmGcULUr"
"OfK`JEUGM>L\"F,KME]GpIKPyScL`XtM(JJLvI6KeEjM-I7QMU&R8CwFmL{YKGLK-U'HiH$V#SfVPVyX?O;OoAoNcPwBzS0UwGLK#"
"MOK*N?GxVURBLcR!EyI^Pp3xX:HiI,FnHEKuV\"P-S)RwTsOgCp&e>>S-V$0SQ<PgG]MYO\\>YNbS(R[S-O+P'RZP_M`MEO0752Q1^"
"TtMCV4LRJwP:B(PqAaWW:jTrP,OTS'NSPrQoQTRBJ[IJ<QUjN/MkMcC;3$FeM(NvJhO%V6RmNVLs0sREEH0fVtJQJ^RIM8]0T_Mr"
"EqRSQ2M-POQxJ5P_Oa0TS9OuMeP.KzGHTUEzEsOhP!OTS)Q[V`S#KWQnQ(LsLBGOPsDiGILLK2L!N0M@QbQ_S8-xA#NtS[Q?RDDX"
"FZKJGpLwSQLu8xC3M-N:QPHYO)Q:ONRLN3!{SJHoLNEaAlH'G-P]H(NUX@RR[wDsUbLEPgR[M/NEU]FnGZT^HfKON'KTDvP=V$L6"
"I+IAErLyO{CaQLLyIWS%MjLwN#J<MWW[0ZFEEXM!P]9$N@UhCsRzQ.\\aPeKxF?KqP\"RYLHT0MNRuS\"-yHOQ7P6O]P_K1NCJBO7S!"
"NQIvE%L,";
    for(int j=0;j<4804;j++)actionW[j]=((code[2*j]-33)*91+code[2*j+1]-33-4140)*0.00064558025488f;
}
struct Dist{
    float prob[12];
    void calc(const Pod& x,const Pod& other,const Pod& prev){
        int k=x.passed+1;
        alignas(32) float a[48],b[48];
        policyFeatures(a,cp[k]-x.p,x.v,x.u,out[k],leg[k],
            clamp(cross(prev.u,x.u)*58.,-18.,18.),prev.v,x.cooldown,k==need,other.p-x.p,other.v,other.u,other.cooldown);
        dense<48,48>(a,actionW,b);
        dense<48,40>(b,actionW+2352,a);
        auto w=actionW+4312;
        for(int j=0;j<12;j++)prob[j]=w[480+j];
        for(int i=0;i<40;i++)for(int j=0;j<12;j++)prob[j]+=a[i]*w[12*i+j];
        float mx=*max_element(prob,prob+12),sum=0;
        for(int j=0;j<12;j++)sum+=prob[j]=expf((prob[j]-mx)*1.08f);
        for(float& p:prob)p/=sum;
    }
    Gene sample(double val){
        int j=0;
        while(j<11&&val>prob[j]){val-=prob[j];++j;}
        int a=j%3==1?rr(155):(j%3-1)*(A-(ri(4)?0:ri(135)));
        int w=j<3?(ri(4)?0:ri(50)):j<6?50+ri(100):j<9?200-(ri(4)?0:ri(51)):-1;
        return {(short)a,(short)w};
    }
};
Dist policy[MAXP];
Pod hist[MAXP];


#ifndef LEARN
#define LEARN 68
#endif
void forecast(int k){
    auto& sc=scenarios[k];
    Pod sim[MAXP];int kind[MAXP];
    for(int j=0;j<M;j++){
        int id=enemy[j];
        sim[id]=q[id];kind[id]=k==0?0:ri(10);
    }
    for(int i=0;i<L;i++){
        for(int j=0;j<M;j++){
            int id=enemy[j];Pod& x=sim[id];
            int type=kind[id];
            Gene g=memory[id].g[i];
            V d=cp[x.passed+1]-x.p;
            if(i>=memory[id].first||type>=8){
                g.a=limitTurn(x.u,d-x.v*(type==8?2.1:3.5));
                g.w=dot(steer(x.u,g.a),d-x.v*2)<0?0:200;
            }
            if(!turn&&!i){
                g.w=k==0||rf()<.72?BOOST:200;
                if(k){
                    if(type>=7)g.a=rr(D*8);
                    else if(type>0)g.a+=rr(D*12);
                }
            }else if(type>0){
                if(type>2)g.a=clamp(g.a+rr(type>5?220:95),-A,A);
                if(type==6)g.a=limitTurn(x.u,d-x.v*2.6);
                if(type==7)g.w=200;
                if(ri(10)<(type>4?3:1))g.w=ri(3)?200:ri(201);
                if(x.boost&&boostBelief[id]>.5&&!x.cooldown&&rf()<(P>2?.042:turn+i<=3?.19:.055)&&dot(d,x.u)>(P>2?3000:2600))g.w=BOOST;
                auto& me=plan[0][i].before;
                V v=x.v-me.v;
                V r=x.p-me.p;
                if(len2(r)<14000000. && (Race::hit(r,v,1.05)<1.05 || Race::hit(r,v+x.u*180,1.05)<1.05)){
                    double closing=-dot(v,r)/max(1.,norm(r));
                    if(rf()<(x.cooldown?.45:closing>820?.6:closing>430?.34:.08))g.w=-1;
                }
            }
            if(k&&turn+i&&type>0&&g.w!=BOOST&&ri(100)<(P>2?65:LEARN)){
                if(!i)g=policy[id].sample(rf());
                else if(type>3&&x.passed<need){
                    Dist tmp;
                    tmp.calc(x,plan[0][i-1].after,i>=2?sc.opp[i-2][j].after:q[id]);
                    g=tmp.sample(rf());
                }
            }
            auto& a=sc.opp[i][j];
            advance(a,x,g);
        }
        if(M>1){
            Pod resolved[MAXP];
            integrate<false>(sc.opp[i],events[k][i],resolved);
            for(int j=0;j<M;j++)sim[enemy[j]]=sc.opp[i][j].after=resolved[j];
        }
        for(int j=0;j<M;j++){
            auto& a=sc.opp[i][j];
            a.val=remaining(a.after);
        }
    }
}
constexpr double discountD[HT]={1,.92,.78,.52,.33,.19,.12,.10,.07};
constexpr double discountF[HT]={1,.96,.80,.59,.42,.29,.18,.12,.08};
#ifndef RISK
#define RISK 1
#endif
struct Battle{
    double risk=0, floorValue;
    Gene normal;
    Motion self[HT]{};
    double rate(Path& z){
        Pod x=q[0];int l=L;
        for(int i=0;i<L;i++){
            advance(self[i],x,z.g[i]);
            if(x.passed==need){l=i+1;break;}
        }
        double no=l+remaining(x)-baseline[0];
        no=max(no,floorValue-.035);
        double total=0.,worst=-10000;
        double adjust=0;
        if(z.g[0].w==-1)adjust=q[0].cooldown?.03:P>2?.04:.12;
        else{
            double da=abs(normal.a-z.g[0].a)*((P>2?.001:.0014)/D);
            adjust=da+(!q[0].cooldown&&turn?.00036*abs(z.g[0].w-normal.w):0.);
        }
        for(int k=0;k<K;k++){
            auto& sc=scenarios[k];double price=no;
            double valueAtFinish=0;
            if(P==2 && x.passed>=need){
                int t=0;
                while(t<l&&sc.opp[t][0].after.passed<need)t++;
                double diff=t>=l?-1.:l-1+x.done-(t+sc.opp[t][0].after.done);
                valueAtFinish=diff<0?-3.0:3.0;
                price+=valueAtFinish;
            }
            for(int i=0;i<l;i++){
                auto& me=self[i];auto a=me.before;
                int h=-1;double dt=1.;
                auto& ev=events[k][i];
                if(M>1&&ev.n){
                    for(int j=0;j<ev.n;j++){
                        auto& v=ev.seg[j];
                        double t=Race::hit(a.p+a.v*v.t-v.p,a.v-v.v,v.len);
                        if(t<v.len){h=v.car;break;}
                    }
                }else for(int j=0;j<M;j++){
                    auto& op=sc.opp[i][j].before;
                    if(op.passed>=need)continue;
                    double t=Race::hit(a.p-op.p,a.v-op.v,dt);
                    if(t<dt){dt=t;h=j;}
                }
                if(h<0)continue;
                Pod b;
                double crowd=0;
                if(M>1){
                    Pod resolved[MAXP];
                    h=integrate<true>(sc.opp[i],ev,resolved,&me);
                    if(h<0)continue;
                    a=resolved[M];b=resolved[h];
                    crowd=congestion(a,resolved);
                }else{
                    auto& rival=sc.opp[i][h];
                    b=rival.before;
                    moveSegment(a,a.p+a.v*dt,0,dt);moveSegment(b,b.p+b.v*dt,0,dt);
                    Race::bounce(a,b,me.shield,rival.shield);
                    endMotion(a,dt);endMotion(b,dt);
                }
                auto& rival=sc.opp[i][h];
                double cost=i+1+remaining(a)-baseline[0]+crowd;
                double v2=remaining(b);
                double harm=v2-rival.val;
                double harmWeight=adv[enemy[h]];
                if(P==2&&harm>0)harmWeight*=1.-.093*i;
                if(P==2&&harm<0)harmWeight=max(.55,harmWeight);
                double score=cost-harmWeight*clamp(harm,-10.,P>2?10.:9.)+(P>2?.15:0.);
                if(P==2&&baseline[0]<8.5&&baseline[1]<9.5){
                    double lead=baseline[1]-baseline[0];
                    double diff=cost-(i+1+v2-baseline[1])-lead;
                    score+=clamp(diff*1.75,-2.2,2.2)+clamp(lead*1.75,-2.2,2.2);
                }
                if(P==2 && (a.passed>=need || b.passed>=need)){
                    score=(a.done<b.done?-9.:a.done>b.done?9.:0.)+clamp(score,-3.,3.);
                }
                double disc=P>2?discountF[i]:discountD[i];
                price=no+disc*(score-no)+(1-disc)*valueAtFinish;
                break;
            }
            total+=price;worst=max(worst,price);
        }
        return total/K+(worst-total/K)*risk+adjust;
    }
};
Path tactic;
Gene combat(Path mainPath,double until,int steps){
    Battle b;
    Pop pop;
    mainPath.end=L;
    b.normal=mainPath.g[0];b.floorValue=-100;
    b.risk=RISK*(P==2?clamp(.056+(baseline[1]-baseline[0])*.021,0.,.16):.135);
    mainPath.cost=b.rate(mainPath);pop.add(mainPath);
    b.floorValue=len2(b.self[L-1].before.u)<.1?-10:min(.0,L+remaining(b.self[L-1].after)-baseline[0]);
    if(turn){
        Path y=tactic;
        y.shift();y.g[L-1]=mainPath.g[L-1];y.end=L;
        for(int i=0;i<L;i++)if(i==launch)y.g[i].w=BOOST;else if(y.g[i].w==BOOST)y.g[i].w=200;
        y.cost=b.rate(y);pop.add(y);
    }

    for(int k=0;k<steps;k++){
        if(!(k&3)&&ms()>=until)break;
        Path z;
        if(P==2&&k<(turn?25:39)&&steps>=120){
            // cover the single-turn action space, and compensate the next rotation
            z=mainPath;
            int old=z.g[0].a;
            if(turn){
                z.g[0].a=A*((k%5)-2)/2;
                static const int levels[]={200,0,100,SHIELD,155};
                z.g[0].w=levels[k/5];
            }else z.g[0].a=(k-19)*D*2;
            if(k%3!=1)z.g[1].a=clamp(int(z.g[1].a)+old-z.g[0].a,-A,A);
        }else if(k<14||ri(5)==0){
            z=mainPath;
            int i=ri(L);
            if(k<8)i=0;
            if(k<L)z.g[k].w=-1;
            else{
                if(turn||i)z.g[i].a=ri(2)?rr(A):sign()*A;
                else z.g[i].a=rr(28*D);
                if(turn||i)z.g[i].w=ri(2)?200:0;
            }
        }else z=pop.child(k>steps*3/4?28:110);
        if(P>2?ri(9)==0:(k>=25&&ri(10)==0))z.g[ri(L)].w=-1;
        if(!turn){
            z.g[0].w=launch==0?BOOST:200;
            z.g[0].a=clamp(int(z.g[0].a),-D*47,D*47);
        }
        for(int j=turn?0:1;j<L;j++){
            if(j==launch)z.g[j].w=BOOST;else if(z.g[j].w==BOOST)z.g[j].w=200;
            z.g[j].a=clamp(int(z.g[j].a),-A,A);
        }
        z.cost=b.rate(z);
        pop.add(z);
    }
    tactic=pop.a[0];
    if(tactic.cost+(P>2?.038:.083)<mainPath.cost)return tactic.g[0];
    tactic=mainPath;
    return mainPath.g[0];
}

// Approximate opposing best responses, including trajectories that would be
// unlikely in a time trial. Each response sees its own set of plausible lines.
#ifndef COUNTERS
#define COUNTERS 5
#endif
#ifndef PROBES
#define PROBES 94
#endif
Path enemyTactic;
Path reply[10];
int replies;
void flipSides(){
    swap(q[0],q[1]);swap(memory[0],memory[1]);
    swap(plan[0],plan[1]);swap(baseline[0],baseline[1]);
    swap(tactic,enemyTactic);
    swap(boostBelief[0],boostBelief[1]);swap(policy[0],policy[1]);
}
Path extended(int id){
    Path a=memory[id];Pod x=q[id];
    for(int j=0;j<L;j++){
        if(j>=a.end)a.g[j]={(short)limitTurn(x.u,cp[x.passed+1]-x.p-x.v*3),200};
        acc(x,a.g[j]);endMotion(x);
    }
    a.end=L;
    return a;
}
void responses(double until){
    boostBelief[0]=turn?0.:1.;
    flipSides();
    int orig=K;
    double saved=adv[1];K=6;
    auto path=extended(0);
    replies=0;
    for(int j=0;j<(turn?COUNTERS:8)&&ms()<until;j++){
        adv[1]=j==0?.22:j==1?1.:.72;
        for(int k=0;k<K;k++)forecast(k);
        combat(path,until,turn?PROBES:PROBES*4);
        reply[replies++]=tactic;
    }
    adv[1]=saved;K=orig;flipSides();
}
void forecastReply(int k){
    Pod x=q[1];
    Path z=reply[k%replies];
    for(int i=0;i<L;i++){
        Gene g=z.g[i];
        if(k>=replies&&rf()<.71){
            if(turn||i){
                g.a=clamp(g.a+rr(135),-A,A);
                if(g.w>=0 && ri(3)==0)g.w=clamp(g.w+rr(95),0,200);
            }else g.a+=rr(5*D);
        }
        auto& m=scenarios[k].opp[i][0];
        advance(m,x,g);m.val=remaining(x);
    }
}


Gene decide(){
    deadline=turn?60:690;
    learn();
    L=HORIZ;K=turn?(P>2?min(24,SAMPLES):SAMPLES):min(42,2*SAMPLES);M=0;
    for(int i=0;i<P;i++){hist[i]=last[i];last[i]=q[i];}
    auto& s=q[0];
    launch=s.boost?max(s.cooldown,max(0,(P>2?LAG:0)-turn)):-1;
    Path best=solo(0,s,turn?ITERS:ITERS*3,deadline*.51);
    if(launch>=0&&launch<H)best.g[launch].w=BOOST;
    memory[0]=best;
    Pod a=s;
    for(int j=0;j<L;j++){
        if(j>=best.end){
            V d=cp[a.passed+1]-a.p;
            best.g[j]={(short)limitTurn(a.u,d-a.v*3),200};
        }
        if(j==launch)best.g[j].w=BOOST;
        advance(plan[0][j],a,best.g[j]);
    }
    int ownLaunch=launch;launch=turn?-1:0;
    baseline[0]=remaining(s);
    for(int id=1;id<P;id++)if(!q[id].state){
        auto b=q[id];
        bool near=false;
        for(int j=0;j<L;j++){
            double r=reach[j+1]+(boostBelief[id]>.5?450*drift[j+1]:0)+1750;
            V p=b.p+b.v*drift[j+1];
            if(len2(p-plan[0][j].after.p)<r*r)near=true;
        }
        if(!near||ms()>deadline*.75)continue;
        int budget=P==2?1050:380;
        memory[id]=solo(id,b,turn?budget:budget*5,deadline*.76);
        if(!turn)memory[id].g[0].w=BOOST;
        memoryTurn[id]=turn;
        double danger=1e8;
        for(int j=0;j<L;j++){
            auto g=memory[id].g[j];
            if(j>=memory[id].first)g={(short)limitTurn(b.u,cp[b.passed+1]-b.p-b.v*3.),200};
            advance(plan[id][j],b,g);
            auto& m=plan[0][j].before;auto& h=plan[id][j].before;
            danger=min(danger,sqrt(miss2(m.v-h.v,h.p-m.p))-j*(turn?250:380));
        }
        if(danger>(P>2?1220:1170)&&turn)continue;
        enemy[M++]=id;
        baseline[id]=remaining(q[id]);
        double diff=baseline[id]-baseline[0];
        double gap=abs(diff);
        double urg=clamp(1.5-baseline[0]*.024,0.,1.);
        adv[id]=P==2?clamp(ADV+urg*.145-(.035+urg*.062)*diff,.17,1.05):.115/(1+.1*gap);
    }
    launch=ownLaunch;
    if(!M||ms()>=deadline*.95){
        tactic=best;return best.g[0];
    }
    if(turn){
        for(int j=0;j<M;j++)policy[enemy[j]].calc(q[enemy[j]],q[0],hist[enemy[j]]);
        if(P==2)policy[0].calc(q[0],q[1],hist[0]);
    }
    replies=0;
    if(P==2)responses(deadline*.67);
    for(int k=0;k<K;k++){
        if(ms()>=deadline-1.5){K=k;break;}
        forecast(k);
    }
    if(K<3||ms()>=deadline)return best.g[0];
    if(replies)for(int k=0;k<min(K/2,replies*2);k++)forecastReply(k);
    return combat(best,deadline,turn?TACT:TACT*(P>2?4:5));
}

// Spend part of the special first-turn budget comparing launch directions.
// Simulate the complete field, letting each car react to its nearest neighbour.
#ifndef OPEN
#define OPEN 1
#endif
#ifndef NS0
#define NS0 180
#endif
struct Starts{
    Motion moves[MAXP];
    Pod state[MAXP],old[MAXP];
    Events events;
    int baseAim[MAXP];
    int horizon;
    uint32_t seeds[19][MAXP];
    Gene initG[MAXP];
    void conditions(){
        for(int i=1;i<P;i++){
            int a=ri(10);
            int t=a<4?rr(5*D):a<7?baseAim[i]+rr(7*D):rr(20*D);
            initG[i]={(short)t,(short)(rf()<.82?650:200)};
        }
        for(int t=1;t<horizon;t++)for(int i=0;i<P;i++)seeds[t][i]=rdm()|1u;
    }
    Gene action(int t,int i){
        if(!t)return initG[i];
        seed=seeds[t][i];
        auto& x=state[i];V d=cp[x.passed+1]-x.p;
        int nn=-1;double best=1e15;
        for(int j=0;j<P;j++)if(i!=j){
            V r=state[j].p-x.p;
            double dist=.4*len2(r)+.6*len2(r+(state[j].v-x.v)*.7);
            if(dist<best){best=dist;nn=j;}
        }
        Dist pdf;pdf.calc(x,state[nn],old[i]);
        auto g=pdf.sample(rf());
        if(!x.cooldown&&x.boost&&dot(d,x.u)>3100&&rf()<(t<4?.28:.10))g.w=BOOST;
        if(dot(d,x.u)>5400&&dot(x.v,x.u)>0&&g.w!=-1&&g.w<200&&ri(2))g.w=200;
        if(g.w>0&&rf()<.18){
            g.a=limitTurn(x.u,d-x.v*3.1);
        }
        return g;
    }
    double test(int angle){
        initG[0]={(short)angle,BOOST};
        for(int i=0;i<P;i++)state[i]=q[i];
        double total=0;
        for(int t=0;t<horizon;t++){
            for(int i=0;i<P;i++){
                Gene g=action(t,i);
                moves[i].before=state[i];
                acc(moves[i].before,g);
                moves[i].shield=g.w<0;
            }
            for(int i=0;i<P;i++)old[i]=state[i];
            integrate<false>(moves,events,state);
            if(t+1==horizon||t+1==horizon/2||t+1==4){
                double v=remaining(state[0]);
                if(P==2)v-=.54*remaining(state[1]);
                total+=v*(t+1==horizon?.62:t+1==4?.17:.21);
            }
        }
        return total;
    }
    Gene choose(Gene main){
        struct Line{int a;double val=0,key=0;};
        Line angles[28];
        int n=0;
        auto add=[&](int a){
            for(int j=0;j<n;j++)if(abs(a-angles[j].a)<D)return;
            angles[n++]={a};
        };
        for(int i=0;i<P;i++)baseAim[i]=memory[i].g[0].a;
        add(main.a);add(baseAim[0]);
        for(int i=-11;i<=11;i++)add(i*D*3);
        horizon=clamp(int(base[0])+2,8,16);
        int orig=M;M=P;
        int k=0;
        while(k<NS0){
            if(ms()>771)break;
            conditions();
            uint32_t restore=seed;
            for(int j=0;j<n;j++){
                auto& a=angles[j];a.val+=test(a.a);
                double bias=abs(a.a-main.a)/double(D)*.016+abs(a.a-baseAim[0])/double(D)*.005;
                a.key=a.val/(k+1)+bias;
            }
            seed=restore;
            ++k;
            if(k==16||k==42||k==95){
                sort(angles,angles+n,[](auto& a,auto& b){return a.key<b.key;});
                n=(n+1)/2;
            }
        }
        M=orig;
        if(k<10)return main;
        auto best=min_element(angles,angles+n,[](auto& a,auto& b){return a.key<b.key;});
        return {(short)best->a,BOOST};
    }
};


int mainloop(){
    int laps;
    if(scanf("%d%d",&laps,&n)!=2)return 0;
    for(int i=0;i<n;i++)if(scanf("%lf%lf",&cp[i].x,&cp[i].y)!=2)return 0;
    if(scanf("%d",&P)!=1)return 0;
    need=n*laps;
    init();unpack();unpackActions();
    for(turn=0;;turn++){
        for(int i=0;i<P;i++){
            int deg,k;
            Pod& x=q[i];
            if(scanf("%lf%lf%lf%lf%d%d",&x.p.x,&x.p.y,&x.v.x,&x.v.y,&deg,&k)!=6)return 0;
            if(k<0){x.state=1;continue;}
            while(x.passed<need&&(x.passed+1)%n!=k)x.passed++;
            if(!turn)x.u=unit(cp[1]-x.p);
            else if(i)x.u=dir(deg*rad);
        }
        start=Clock::now();
        Gene g=decide();
        if(!turn&&P==2&&OPEN&&ms()<650){
            Starts grid;
            g=grid.choose(g);
        }
        command=g;
        auto& me=q[0];
        V u=steer(me.u,g.a);
        int dx=lround(u.x*100000000.),dy=lround(u.y*100000000.);
        if(!dx&&!dy)dx=1;
        V z=unit(V{double(dx),double(dy)});
        if(!turn||dot(me.u,z)>COS18)me.u=z;
        else me.u=steer(me.u,cross(me.u,z)>0?A:-A);
        if(g.w<0)me.cooldown=3;
        else if(me.cooldown)me.cooldown--;
        else if(g.w==BOOST)me.boost=0;
        printf("%d %d ",int(me.p.x)+dx,int(me.p.y)+dy);
        if(g.w==BOOST)puts("BOOST");
        else if(g.w<0)puts("SHIELD");
        else printf("%d\n",int(g.w));
        fflush(stdout);
    }
}
}
int main(){return bear::mainloop();}




