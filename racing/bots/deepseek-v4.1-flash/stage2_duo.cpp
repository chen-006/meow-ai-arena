#pragma GCC optimize("O3")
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
#include <cmath>
#include <vector>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <random>
#include <cstring>
using namespace race;

static const int MAXN = 8;
static int LAPS, N, CARS, NEED;
static V CP[8];
static double SEG[8], Pprog[64];
static inline double nowMs(){ using namespace std::chrono; return duration<double,std::milli>(steady_clock::now().time_since_epoch()).count(); }
static inline double rp(double x){ return std::floor(x+0.5); }

struct St { double x,y,vx,vy,ux,uy; int passed; int boost; int cd; };
struct Act { double c,s; int w; int boost; };
static Act ACTS[128]; static int NAT;
struct InPod { int x,y,vx,vy,ang,nxt; };
static InPod IN[8];

static inline bool stepCS(St& s, double c, double sn, int w, bool bu, double* ff=nullptr){
    double nux=c*s.ux-sn*s.uy, nuy=sn*s.ux+c*s.uy;
    s.ux=nux; s.uy=nuy;
    if(s.cd>0){ s.cd--; }
    else {
        s.vx+=nux*w; s.vy+=nuy*w;
        if(bu) s.boost=0;
    }
    double nxp=rp(s.x+s.vx), nyp=rp(s.y+s.vy);
    int nxt=(s.passed+1)%N;
    V from={s.x,s.y}; V rel=CP[nxt]-from; V mv={nxp-s.x, nyp-s.y};
    bool passed=Race::through(mv,rel);
    if(passed){
        s.passed++;
        if(ff){ double c2=len2(rel)-360000., b=dot(mv,rel); *ff = c2<=0?0:c2/(b+sqrt(std::max(0.,b*b-len2(mv)*c2))); }
    }
    s.x=nxp; s.y=nyp;
    s.vx=std::trunc(0.85*s.vx); s.vy=std::trunc(0.85*s.vy);
    return passed;
}
static inline bool stepDir(St& s, double zx, double zy, int w, bool bu, double* ff=nullptr){
    double dt=s.ux*zx+s.uy*zy, cr=s.ux*zy-s.uy*zx;
    double c,sn;
    if(dt>COS18){ double n2=dt*dt+cr*cr; c=dt/n2; sn=cr/n2; }
    else { c=COS18; sn = cr>0?SIN18:-SIN18; }
    return stepCS(s,c,sn,w,bu,ff);
}

// Evaluate plan cost from state s: finish time if finishes, else large cost decreasing with progress
static double planCost(const St& start, const std::vector<double>& ZX, const std::vector<double>& ZY,
                       const std::vector<int>& WW, const std::vector<uint8_t>& BB, int t0, int L,
                       int baseTurn, double* outFin=nullptr){
    St s=start;
    for(int t=t0;t<L;t++){
        double f=0;
        stepDir(s,ZX[t],ZY[t],WW[t],BB[t],&f);
        if(s.passed>=NEED){ double ft=baseTurn+t+f; if(outFin)*outFin=ft; return ft; }
    }
    if(outFin)*outFin=-1;
    int nx=(s.passed+1)%N;
    V d=CP[nx]-V{s.x,s.y}; double dist=sqrt(len2(d));
    double ux=d.x/(dist+1e-9), uy=d.y/(dist+1e-9);
    double prog=Pprog[s.passed]-dist + 0.35*(s.vx*ux+s.vy*uy);
    return 1e6 + (Pprog[NEED]-prog);
}

static Act ACTS_FINE[128], ACTS_COARSE[64]; static int NFINE=0, NCOARSE=0;
static void initActions(){
    NFINE=0; NCOARSE=0;
    static const int thf[]={0,50,100,150,200};
    for(double d=-18; d<=18.001; d+=4.0){
        double a=d*PI/180.0;
        for(int w:thf) ACTS_FINE[NFINE++]={cos(a),sin(a),w,0};
    }
    for(double d=-18; d<=18.001; d+=4.0){
        double a=d*PI/180.0;
        ACTS_FINE[NFINE++]={cos(a),sin(a),650,1};
    }
    static const int thc[]={0,100,200};
    for(double d=-18; d<=18.001; d+=9.0){
        double a=d*PI/180.0;
        for(int w:thc) ACTS_COARSE[NCOARSE++]={cos(a),sin(a),w,0};
    }
    for(double d=-18; d<=18.001; d+=9.0){
        double a=d*PI/180.0;
        ACTS_COARSE[NCOARSE++]={cos(a),sin(a),650,1};
    }
    memcpy(ACTS,ACTS_FINE,sizeof(Act)*NFINE); NAT=NFINE;
}
static inline void useFine(){ memcpy(ACTS,ACTS_FINE,sizeof(Act)*NFINE); NAT=NFINE; }
static inline void useCoarse(){ memcpy(ACTS,ACTS_COARSE,sizeof(Act)*NCOARSE); NAT=NCOARSE; }

// Beam search from start, reconstructs absolute-heading plan arrays; returns true if finishes
static bool beamPlan(const St& start, int W, double deadline,
                     std::vector<double>& ZX, std::vector<double>& ZY, std::vector<int>& WW, std::vector<uint8_t>& BB,
                     int baseTurn, double* outFinish){
    struct Cand { St s; float score; uint16_t ai; int parent; };
    static std::vector<Cand> cur,nxt,uniq;
    static std::vector<std::vector<int>> parents;
    static std::vector<std::vector<uint16_t>> acts;
    static const int HB=21, HS=1<<HB, HM=HS-1;
    static uint64_t K[HS]; static int VI[HS];
    static std::vector<int> used;
    cur.clear(); parents.clear(); acts.clear(); used.clear();
    cur.reserve(W+10);
    cur.push_back({start, 1e8f, 0, -1});
    const double ALPHA=0.5, BONUS=100.0, BETA=0.2, GAMMA=300.0, DPOS=500.0, DU=16.0;
    bool got=false;
    std::vector<std::pair<double,double>> relPlan; std::vector<int> relW; std::vector<uint8_t> relB;
    for(int step=0; step<400; step++){
        nxt.clear();
        nxt.reserve(cur.size()*NAT);
        for(int ci=0; ci<(int)cur.size(); ci++){
            const St& s=cur[ci].s;
            for(int ai=0; ai<NAT; ai++){
                const Act& a=ACTS[ai];
                if(a.boost && !s.boost) continue;
                St ns=s; double ff=0;
                stepCS(ns,a.c,a.s,a.w,a.boost,&ff);
                Cand nc; nc.s=ns; nc.ai=(uint16_t)ai; nc.parent=ci;
                if(ns.passed>=NEED){
                    nc.score = 1e9f - (float)(step + ff);
                    nxt.push_back(nc);
                    continue;
                }
                int nx=(ns.passed+1)%N;
                V d=CP[nx]-V{ns.x,ns.y}; double dist=sqrt(len2(d));
                double ux=d.x/(dist+1e-9), uy=d.y/(dist+1e-9);
                int nx2=(nx+1)%N; V dn=CP[nx2]-CP[nx]; double dnlen=sqrt(len2(dn))+1e-9;
                double tx=dn.x/dnlen, ty=dn.y/dnlen;
                nc.score = float(Pprog[ns.passed]-dist + ALPHA*(ns.vx*ux+ns.vy*uy) + BONUS*ns.boost
                                 + BETA*(ns.vx*tx+ns.vy*ty) + GAMMA*(ns.ux*tx+ns.uy*ty));
                nxt.push_back(nc);
            }
        }
        int bf=-1; float bfs=-1e30f;
        for(int i=0;i<(int)nxt.size();i++) if(nxt[i].s.passed>=NEED && nxt[i].score>bfs){ bfs=nxt[i].score; bf=i; }
        if(bf>=0){
            // reconstruct relative actions
            int len=step+1;
            relPlan.assign(len,{0,0}); relW.assign(len,200); relB.assign(len,0);
            {
                uint16_t ai=nxt[bf].ai;
                relPlan[step]={ACTS[ai].c,ACTS[ai].s}; relW[step]=ACTS[ai].w; relB[step]=ACTS[ai].boost;
                int ci=nxt[bf].parent;
                for(int l=step-1;l>=0;l--){
                    uint16_t aj=acts[l][ci];
                    relPlan[l]={ACTS[aj].c,ACTS[aj].s}; relW[l]=ACTS[aj].w; relB[l]=ACTS[aj].boost;
                    ci=parents[l][ci];
                }
            }
            got=true;
            break;
        }
        // dedup
        uniq.clear(); uniq.reserve(nxt.size());
        for(int i=0;i<(int)nxt.size();i++){
            const St&q=nxt[i].s;
            int64_t ix=(int64_t)std::floor(q.x/DPOS)+10000;
            int64_t iy=(int64_t)std::floor(q.y/DPOS)+10000;
            int64_t iu=(int64_t)std::floor(q.ux*DU)+64;
            int64_t iv=(int64_t)std::floor(q.uy*DU)+64;
            uint64_t k=((uint64_t)ix*73856093u)^((uint64_t)iy*19349663u)^((uint64_t)iu*83492791u)^((uint64_t)iv*2654435761u)^((uint64_t)q.passed*1000003u)^((uint64_t)q.boost*7u);
            k=(k^(k>>33))*0xff51afd7ed558ccdULL; k^=k>>33; if(!k)k=1;
            int h=(int)(k&HM); bool placed=false;
            while(K[h]){
                if(K[h]==k){ int idx=VI[h]; if(nxt[i].score>uniq[idx].score) uniq[idx]=nxt[i]; placed=true; break; }
                h=(h+1)&HM;
            }
            if(!placed){ K[h]=k; VI[h]=(int)uniq.size(); used.push_back(h); uniq.push_back(nxt[i]); }
        }
        for(int h:used) K[h]=0; used.clear();
        nxt.swap(uniq);
        if((int)nxt.size()>W){
            std::nth_element(nxt.begin(),nxt.begin()+W,nxt.end(),[](const Cand&a,const Cand&b){return a.score>b.score;});
            nxt.resize(W);
        }
        std::vector<int> par(nxt.size()); std::vector<uint16_t> ac(nxt.size());
        for(int i=0;i<(int)nxt.size();i++){ par[i]=nxt[i].parent; ac[i]=nxt[i].ai; }
        parents.push_back(std::move(par)); acts.push_back(std::move(ac));
        cur.swap(nxt);
    }
    if(!got){
        // fallback: reconstruct best current node, extend greedily
        int bi=0; for(int i=1;i<(int)cur.size();i++) if(cur[i].score>cur[bi].score) bi=i;
        int L=parents.size();
        relPlan.assign(L,{1,0}); relW.assign(L,200); relB.assign(L,0);
        int ci=bi;
        for(int l=L-1;l>=0;l--){ uint16_t aj=acts[l][ci]; relPlan[l]={ACTS[aj].c,ACTS[aj].s}; relW[l]=ACTS[aj].w; relB[l]=ACTS[aj].boost; ci=parents[l][ci]; }
        // append greedy continuation from final state
        St s=cur[bi].s;
        int guard=0;
        while(s.passed<NEED && guard++<420){
            int nxtcp=(s.passed+1)%N;
            V d=CP[nxtcp]-V{s.x,s.y}; double dl=sqrt(len2(d));
            double zx=d.x/(dl+1e-9), zy=d.y/(dl+1e-9);
            double cr=s.ux*zy-s.uy*zx, dt=s.ux*zx+s.uy*zy;
            double ad=fabs(atan2(cr,dt))*180/PI;
            int w = ad>45 ? 0 : 200;
            // avoid using boost in greedy extension
            relPlan.push_back({zx,zy}); relW.push_back(w); relB.push_back(0);
            double f=0; stepDir(s,zx,zy,w,false,&f);
        }
    }
    // convert relative plan to absolute desired headings
    int L=relPlan.size();
    ZX.resize(L); ZY.resize(L); WW.resize(L); BB.resize(L);
    St s=start;
    for(int t=0;t<L;t++){
        // desired heading = rotate current heading by rel action (c,s)
        double c=relPlan[t].first, sn=relPlan[t].second;
        double zx=c*s.ux-sn*s.uy, zy=sn*s.ux+c*s.uy;
        ZX[t]=zx; ZY[t]=zy; WW[t]=relW[t]; BB[t]=relB[t];
        double f=0; stepDir(s,zx,zy,WW[t],BB[t],&f);
        if(s.passed>=NEED) break;
    }
    double ft=-1;
    double cost=planCost(start,ZX,ZY,WW,BB,0,(int)ZX.size(),baseTurn,&ft);
    bool ok=(ft>=0);
    if(outFinish)*outFinish=ok?ft:1e9;
    return ok;
}

// Local optimizer using cost; optimizes turns >= frozen
static void optimizePlan(const St& start, std::vector<double>& ZX, std::vector<double>& ZY,
                         std::vector<int>& WW, std::vector<uint8_t>& BB, double deadline,
                         int baseTurn, std::mt19937& rng, int frozen=0){
    int L=ZX.size();
    if(L<=frozen) return;
    std::vector<St> pref(L+1);
    double curT=planCost(start,ZX,ZY,WW,BB,0,L,baseTurn);
    auto rebuild=[&](){
        St s=start; pref[0]=s;
        for(int t=0;t<L;t++){
            double f=0; stepDir(s,ZX[t],ZY[t],WW[t],BB[t],&f); pref[t+1]=s;
            if(s.passed>=NEED) break;
        }
    };
    rebuild();
    static double BC[41],BS[41]; static bool init=false;
    if(!init){ init=true; for(int i=0;i<41;i++){ double a=(-10.0+i*0.5)*PI/180; BC[i]=cos(a); BS[i]=sin(a);} }
    auto tryCand=[&](int t0,const std::vector<double>&nx,const std::vector<double>&ny,const std::vector<int>&nw)->bool{
        double tt=planCost(pref[t0],nx,ny,nw,BB,t0,L,baseTurn);
        if(tt<curT-1e-9){
            for(int t=t0;t<L;t++){ ZX[t]=nx[t]; ZY[t]=ny[t]; WW[t]=nw[t]; }
            curT=tt; rebuild(); return true;
        }
        return false;
    };
    int outer=0;
    while(nowMs()<deadline){
        bool improved=false;
        for(int t=frozen;t<L && nowMs()<deadline;t++){
            if(BB[t]) continue;
            int bestW=WW[t]; double bestT=curT;
            for(int w=0;w<=200;w+=5){
                St ns=pref[t]; double f=0; stepDir(ns,ZX[t],ZY[t],w,false,&f); double tt;
                if(ns.passed>=NEED) tt=baseTurn+t+f; else tt=planCost(ns,ZX,ZY,WW,BB,t+1,L,baseTurn);
                if(tt<bestT-1e-9){bestT=tt;bestW=w;}
            }
            if(bestW!=WW[t]){WW[t]=bestW;curT=bestT;rebuild();improved=true;}
            {
                double ang=atan2(ZY[t],ZX[t]); double ca0=cos(ang),sa0=sin(ang);
                double bxx=ZX[t],byy=ZY[t]; bestT=curT;
                for(int gi=0;gi<41;gi++){
                    double ca=BC[gi]*ca0-BS[gi]*sa0, sa=BS[gi]*ca0+BC[gi]*sa0;
                    St ns=pref[t]; double f=0; stepDir(ns,ca,sa,WW[t],false,&f); double tt;
                    if(ns.passed>=NEED) tt=baseTurn+t+f; else tt=planCost(ns,ZX,ZY,WW,BB,t+1,L,baseTurn);
                    if(tt<bestT-1e-9){bestT=tt;bxx=ca;byy=sa;}
                }
                if(bestT<curT-1e-9){ZX[t]=bxx;ZY[t]=byy;curT=bestT;rebuild();improved=true;}
            }
        }
        static const int lens[]={2,3,4,6,8,12,16};
        for(int pass=0; pass<2 && nowMs()<deadline; pass++){
            double scale=(pass==0)?1.0:0.4;
            for(int li=0; li<7 && nowMs()<deadline; li++){
                int len=lens[li];
                for(int t0=frozen;t0+1<L && nowMs()<deadline;t0+=(pass==0?2:1)){
                    int t1=std::min(L,t0+len);
                    for(int gi=0;gi<41;gi++){
                        double bd=(-10.0+gi*0.5)*scale;
                        if(std::fabs(bd)<0.2) continue;
                        double a=bd*PI/180, c=cos(a), sn=sin(a);
                        auto nx=ZX; auto ny=ZY; auto nw=WW;
                        for(int t=t0;t<t1;t++){ nx[t]=c*ZX[t]-sn*ZY[t]; ny[t]=sn*ZX[t]+c*ZY[t]; }
                        if(tryCand(t0,nx,ny,nw)){improved=true;break;}
                    }
                    for(double d:{1.0,-1.0,2.0,-2.0,4.0,-4.0}){
                        double dd=d*scale;
                        auto nx=ZX; auto ny=ZY; auto nw=WW;
                        for(int t=t0;t<t1;t++){
                            double frac=(t-t0)/(double)std::max(1,t1-1-t0);
                            double bias=(1-2*frac)*dd*PI/180;
                            double c=cos(bias), sn=sin(bias);
                            nx[t]=c*ZX[t]-sn*ZY[t]; ny[t]=sn*ZX[t]+c*ZY[t];
                        }
                        if(tryCand(t0,nx,ny,nw)){improved=true;break;}
                    }
                }
            }
        }
        for(int len : {2,4,8,16}){
            for(int t0=frozen;t0+1<L && nowMs()<deadline;t0+=2){
                int t1=std::min(L,t0+len);
                for(int dw : {-60,-40,-20,-10,10,20,40,60}){
                    auto nx=ZX; auto ny=ZY; auto nw=WW;
                    for(int t=t0;t<t1;t++) if(!BB[t]) nw[t]=std::max(0,std::min(200,nw[t]+dw));
                    if(tryCand(t0,nx,ny,nw)){improved=true;break;}
                }
            }
        }
        outer++;
        if(!improved){
            bool any=false;
            for(int trial=0;trial<300 && nowMs()<deadline;trial++){
                int span=std::max(1,L-frozen);
                int t0=frozen + (int)(rng()%span); int len=1+rng()%8; int t1=std::min(L,t0+len);
                auto nx=ZX; auto ny=ZY; auto nw=WW;
                double bias=((int)(rng()%21)-10)*0.8*PI/180; double c=cos(bias),sn=sin(bias);
                for(int t=t0;t<t1;t++){
                    nx[t]=c*ZX[t]-sn*ZY[t]; ny[t]=sn*ZX[t]+c*ZY[t];
                    if(!BB[t]) nw[t]=std::max(0,std::min(200,nw[t]+(int)(rng()%61)-30));
                }
                double tt=planCost(pref[t0],nx,ny,nw,BB,t0,L,baseTurn);
                if(tt<curT-1e-9){
                    for(int t=t0;t<L;t++){ZX[t]=nx[t];ZY[t]=ny[t];WW[t]=nw[t];}
                    curT=tt; rebuild(); any=true; improved=true; break;
                }
            }
            if(!any) break;
        }
    }
}

// Append greedy continuation to plan if it does not finish
static void extendPlan(const St& start, std::vector<double>& ZX, std::vector<double>& ZY,
                       std::vector<int>& WW, std::vector<uint8_t>& BB){
    int L=ZX.size();
    St s=start;
    for(int t=0;t<L;t++){
        double f=0; stepDir(s,ZX[t],ZY[t],WW[t],BB[t],&f);
        if(s.passed>=NEED) return;
    }
    for(int guard=0; guard<260 && s.passed<NEED; guard++){
        int nxtcp=(s.passed+1)%N;
        V d=CP[nxtcp]-V{s.x,s.y}; double dl=sqrt(len2(d));
        double zx=d.x/(dl+1e-9), zy=d.y/(dl+1e-9);
        double cr=s.ux*zy-s.uy*zx, dt=s.ux*zx+s.uy*zy;
        double ad=fabs(atan2(cr,dt))*180/PI;
        int w = ad>45 ? 0 : 200;
        ZX.push_back(zx); ZY.push_back(zy); WW.push_back(w); BB.push_back(0);
        double f=0; stepDir(s,zx,zy,w,false,&f);
    }
}

// Choose action with collision avoidance against predicted opponent motions.
static void chooseAction(const St& s, const std::vector<double>& ZX, const std::vector<double>& ZY,
                         const std::vector<int>& WW, const std::vector<uint8_t>& BB,
                         int myTurn, bool myBoost, int CARS,
                         double& outZx, double& outZy, int& outW, bool& outBu, St& outNs, double& outFrac){
    double z0=ZX[0], zy0=ZY[0]; int w0=WW[0]; bool bu0=BB[0] && myBoost;
    if(!bu0 && w0==650) w0=200;
    double dt=s.ux*z0+s.uy*zy0, cr=s.ux*zy0-s.uy*z0;
    double hx,hy;
    if(dt>COS18){ hx=z0; hy=zy0; }
    else { double sn=cr>0?SIN18:-SIN18; hx=COS18*s.ux-sn*s.uy; hy=sn*s.ux+COS18*s.uy; }
    double hAng=atan2(hy,hx);
    double uAng=atan2(s.uy,s.ux);
    double dAng=hAng-uAng;
    while(dAng>PI)dAng-=2*PI; while(dAng<-PI)dAng+=2*PI;
    struct OP { double x,y,vxnew,vynew; bool shield; double wt; };
    OP ops[64]; int nop=0;
    for(int i=1;i<CARS;i++){
        if(IN[i].x==-100000) continue;
        double px=IN[i].x, py=IN[i].y, pvx=IN[i].vx, pvy=IN[i].vy;
        double ux,uy; bool known=IN[i].ang>=0;
        if(known){ double a=IN[i].ang*PI/180.0; ux=cos(a); uy=sin(a); }
        else { ux=1; uy=0; }
        int nx=IN[i].nxt; if(nx<0) nx=0;
        V dc=CP[nx]-V{px,py}; V za=unit(dc);
        auto turnTo=[&](double zx2,double zy2)->V{
            if(!known || myTurn==0) return {zx2,zy2};
            double dd=ux*zx2+uy*zy2, cc=ux*zy2-uy*zx2;
            if(dd>COS18) return {zx2,zy2};
            double sn=cc>0?SIN18:-SIN18;
            return {COS18*ux-sn*uy, sn*ux+COS18*uy};
        };
        V d0=turnTo(za.x,za.y);
        V dr=unit(V{s.x-px,s.y-py});
        V d2=turnTo(dr.x,dr.y);
        if(nop+6<=64){
            ops[nop++]={px,py,pvx+d0.x*200,pvy+d0.y*200,false,1.0};
            ops[nop++]={px,py,pvx+d0.x*650,pvy+d0.y*650,false,0.4};
            ops[nop++]={px,py,pvx+ux*200,pvy+uy*200,false,1.0};
            ops[nop++]={px,py,pvx+d2.x*200,pvy+d2.y*200,false,0.8};
            ops[nop++]={px,py,pvx,pvy,true,0.4};
            ops[nop++]={px,py,pvx,pvy,false,0.2};
        }
    }
    static const double offs[]={0,2,-2,4,-4,7,-7,10,-10,14,-14,18,-18};
    static const int tw[]={0,50,100,150,200};
    double bestScore=1e30; double bz=z0,bzy=zy0; int bw=w0; bool bbu=bu0;
    int suffixLen=(int)ZX.size();
    for(int oi=0;oi<13;oi++){
        double rel=dAng+offs[oi]*PI/180.0;
        if(rel>18.0*PI/180.0) rel=18.0*PI/180.0;
        if(rel<-18.0*PI/180.0) rel=-18.0*PI/180.0;
        double aa=uAng+rel; double czx=cos(aa), czy=sin(aa);
        if(bu0){
            St ns=s; double f=0; stepDir(ns,czx,czy,650,true,&f);
            double base = ns.passed>=NEED ? myTurn+f : planCost(ns,ZX,ZY,WW,BB,1,suffixLen,myTurn);
            double pen=0;
            double vmx=s.vx + czx*(s.cd>0?0.0:650.0), vmy=s.vy + czy*(s.cd>0?0.0:650.0);
            for(int k=0;k<nop;k++){
                V d={s.x-ops[k].x, s.y-ops[k].y};
                V vr={vmx-ops[k].vxnew, vmy-ops[k].vynew};
                double t=Race::hit(d,vr,1.0);
                if(t<1.0){
                    double inv=1.0/std::sqrt(std::max(1e-9,len2(d)));
                    double ma=1.0, mb=ops[k].shield?0.1:1.0;
                    double f2=-dot(d,vr)*inv/(ma+mb);
                    double imp=f2+std::max(f2,120.0);
                    pen += ops[k].wt*(30.0 + 0.08*imp*ma);
                }
            }
            double sc=base+pen;
            if(sc<bestScore){bestScore=sc;bz=czx;bzy=czy;bw=650;bbu=true;}
        } else {
            for(int wi=0;wi<6;wi++){
                int w = wi<5?tw[wi]:w0;
                if(wi>=5 && std::find(tw,tw+5,w)!=tw+5) continue;
                St ns=s; double f=0; stepDir(ns,czx,czy,w,false,&f);
                double base = ns.passed>=NEED ? myTurn+f : planCost(ns,ZX,ZY,WW,BB,1,suffixLen,myTurn);
                double vmx=s.vx+czx*(s.cd>0?0.0:(double)w), vmy=s.vy+czy*(s.cd>0?0.0:(double)w);
                double pen=0;
                for(int k=0;k<nop;k++){
                    V d={s.x-ops[k].x, s.y-ops[k].y};
                    V vr={vmx-ops[k].vxnew, vmy-ops[k].vynew};
                    double t=Race::hit(d,vr,1.0);
                    if(t<1.0){
                        double inv=1.0/std::sqrt(std::max(1e-9,len2(d)));
                        double ma=1.0, mb=ops[k].shield?0.1:1.0;
                        double f2=-dot(d,vr)*inv/(ma+mb);
                        double imp=f2+std::max(f2,120.0);
                        pen += ops[k].wt*(30.0 + 0.08*imp*ma);
                    }
                }
                double sc=base+pen;
                if(sc<bestScore){bestScore=sc;bz=czx;bzy=czy;bw=w;bbu=false;}
            }
        }
    }
    outZx=bz; outZy=bzy; outW=bw; outBu=bbu;
    { double f=0; outNs=s; stepDir(outNs,bz,bzy,bw,bbu,&f); outFrac=f; }
}

// Multi-turn collision threat check and 3-turn evasion beam
struct OTraj { double px[3],py[3],vx[3],vy[3]; double wt; int n; };
static void buildOppTrajs(const St& s, int myTurn, int CARS, OTraj* tr, int& ntr){
    ntr=0;
    const double WTS[4]={1.0,1.0,0.7,0.3};
    for(int i=1;i<CARS && ntr+4<=32;i++){
        if(IN[i].x==-100000) continue;
        double px=IN[i].x, py=IN[i].y, vx=IN[i].vx, vy=IN[i].vy;
        double ux,uy; bool known=IN[i].ang>=0;
        if(known){ double a=IN[i].ang*PI/180.0; ux=cos(a); uy=sin(a); }
        else { ux=1; uy=0; }
        int nx=IN[i].nxt; if(nx<0) nx=0;
        V dc=CP[nx]-V{px,py}; V za=unit(dc);
        for(int m=0;m<4;m++){
            OTraj& o=tr[ntr]; o.wt=WTS[m]; o.n=3;
            double x=px,y=py,vvx=vx,vvy=vy,hx=ux,hy=uy;
            for(int k=0;k<3;k++){
                double zx,zy; int w;
                if(m==0){ zx=za.x; zy=za.y; w=200; }
                else if(m==1){ zx=hx; zy=hy; w=200; }
                else if(m==2){ V dr=unit(V{s.x-x,s.y-y}); zx=dr.x; zy=dr.y; w=200; }
                else { zx=za.x; zy=za.y; w=0; }
                if(known && myTurn>0){
                    double dd=hx*zx+hy*zy, cc=hx*zy-hy*zx;
                    if(dd<=COS18){ double sn=cc>0?SIN18:-SIN18; double nhx=COS18*hx-sn*hy; hy=sn*hx+COS18*hy; hx=nhx; }
                    else { hx=zx; hy=zy; }
                } else { hx=zx; hy=zy; }
                double vmx=vvx+hx*w, vmy=vvy+hy*w;
                o.px[k]=x; o.py[k]=y; o.vx[k]=vmx; o.vy[k]=vmy;
                x=rp(x+vmx); y=rp(y+vmy);
                vvx=std::trunc(0.85*vmx); vvy=std::trunc(0.85*vmy);
            }
            ntr++;
        }
    }
}
static inline double hitPenalty(const St& s0, double vmx, double vmy, const OTraj& o, int k, int& collided){
    V d={s0.x-o.px[k], s0.y-o.py[k]};
    V vr={vmx-o.vx[k], vmy-o.vy[k]};
    double t=Race::hit(d,vr,1.0);
    if(t>=1.0) return 0;
    collided++;
    double inv=1.0/std::sqrt(std::max(1e-9,len2(d)));
    double f2=-dot(d,vr)*inv/2.0;
    double imp=f2+std::max(f2,120.0);
    return o.wt*(30.0+0.08*imp);
}
static inline void rotatedHeading(const St& s, double ddeg, double& zx, double& zy, double& hx, double& hy){
    double a=ddeg*PI/180.0, c=cos(a), sn=sin(a);
    zx=c*s.ux-sn*s.uy; zy=sn*s.ux+c*s.uy;
    hx=zx; hy=zy;
}
static void avoidCollisions(const St& s, const std::vector<double>& ZX, const std::vector<double>& ZY,
                            const std::vector<int>& WW, const std::vector<uint8_t>& BB,
                            int myTurn, bool myBoost, int CARS,
                            double& zx, double& zy, int& w, bool& bu, St& ns, double& frac){
    OTraj tr[32]; int ntr=0;
    buildOppTrajs(s,myTurn,CARS,tr,ntr);
    if(ntr==0) return;
    int suffixLen=(int)ZX.size();
    auto sim3=[&](double azx,double azy,int aw,bool abu)->double{
        St cur=s; double pen=0; int coll=0;
        for(int h=0;h<3;h++){
            double cz,cw; int ww; bool bbu;
            if(h==0){ cz=azx;cw=azy;ww=aw;bbu=abu; }
            else if(h<suffixLen){ cz=ZX[h]; cw=ZY[h]; ww=WW[h]; bbu=BB[h]&&myBoost; if(!bbu&&ww==650)ww=200; }
            else break;
            double dt=cur.ux*cz+cur.uy*cw, cr=cur.ux*cw-cur.uy*cz;
            double hx2,hy2;
            if(dt>COS18){hx2=cz;hy2=cw;} else {double sn=cr>0?SIN18:-SIN18; hx2=COS18*cur.ux-sn*cur.uy; hy2=sn*cur.ux+COS18*cur.uy;}
            double vmx=cur.vx+hx2*ww, vmy=cur.vy+hy2*ww;
            for(int k=0;k<ntr;k++) pen += hitPenalty(cur,vmx,vmy,tr[k],h,coll);
            double f=0; stepDir(cur,cz,cw,ww,bbu,&f);
            if(cur.passed>=NEED) break;
        }
        return pen;
    };
    double penPlan=sim3(zx,zy,w,bu);
    if(penPlan<1e-6) return;
    struct EN { St s; double pen; double prog; int firstAi; };
    struct EA { double zx,zy; int w; bool bu; };
    static const double dels[5]={-18,-9,0,9,18};
    static const int ths[3]={0,100,200};
    static EN curB[80], nxtB[1200];
    static EA firstActs[80];
    int ncur=1, nact=0; curB[0]={s,0,0,-1};
    double bestScore=-1e30; EA bestAct{0,0,0,false};
    for(int h=0;h<3;h++){
        int nnxt=0;
        for(int ci=0;ci<ncur;ci++){
            for(int di=0;di<5;di++){
                for(int wi=0;wi<3;wi++){
                    if(h==0 && bu && wi!=2) continue;
                    int ww=ths[wi]; bool bbu=false;
                    if(h==0 && bu){ ww=650; bbu=true; }
                    double azx,azy,hx2,hy2;
                    rotatedHeading(curB[ci].s,dels[di],azx,azy,hx2,hy2);
                    St nss=curB[ci].s;
                    double vmx=nss.vx+hx2*ww, vmy=nss.vy+hy2*ww;
                    double pen=curB[ci].pen; int coll=0;
                    for(int k=0;k<ntr;k++) pen += hitPenalty(nss,vmx,vmy,tr[k],h,coll);
                    double f=0; stepCS(nss,cos(dels[di]*PI/180),sin(dels[di]*PI/180),ww,bbu,&f);
                    double prog=0;
                    if(nss.passed>=NEED) prog=1e6; else {
                        int nx=(nss.passed+1)%N; V dd=CP[nx]-V{nss.x,nss.y}; double dl=sqrt(len2(dd));
                        double ux=dd.x/(dl+1e-9),uy=dd.y/(dl+1e-9);
                        prog=Pprog[nss.passed]-dl+0.35*(nss.vx*ux+nss.vy*uy);
                    }
                    int fa=curB[ci].firstAi;
                    if(h==0){ int idx=nact<80?nact++:0; firstActs[idx]={azx,azy,ww,bbu}; fa=idx; }
                    double score=-pen*1000.0 + prog*0.5;
                    if(h==2){
                        if(score>bestScore){bestScore=score; bestAct=firstActs[fa];}
                    } else {
                        if(nnxt<1200) nxtB[nnxt++]={nss,pen,prog,fa};
                    }
                }
            }
        }
        if(h<2){
            std::sort(nxtB,nxtB+nnxt,[](const EN&a,const EN&b){ return (-a.pen*1000.0+a.prog*0.5) > (-b.pen*1000.0+b.prog*0.5); });
            ncur=std::min(nnxt,60);
            for(int i=0;i<ncur;i++) curB[i]=nxtB[i];
        }
    }
    if(bestScore>-1e29){
        double newpen=sim3(bestAct.zx,bestAct.zy,bestAct.w,bestAct.bu);
        if(newpen < penPlan-1e-6){
            zx=bestAct.zx; zy=bestAct.zy; w=bestAct.w; bu=bestAct.bu;
            double f=0; ns=s; stepDir(ns,zx,zy,w,bu,&f); frac=f;
        }
    }
}

static bool wantShield(const St& s, double zx, double zy, int w, bool bu, int myTurn){
    static int lastShieldTurn=-100;
    if(s.cd>0 || myTurn<1) return false;
    if(myTurn-lastShieldTurn<10) return false;
    if(bu) return false;
    double dt=s.ux*zx+s.uy*zy, cr=s.ux*zy-s.uy*zx;
    double hx,hy;
    if(dt>COS18){ hx=zx; hy=zy; }
    else { double sn=cr>0?SIN18:-SIN18; hx=COS18*s.ux-sn*s.uy; hy=sn*s.ux+COS18*s.uy; }
    double ww=bu?650.0:(double)w;
    double vmx=s.vx+hx*ww, vmy=s.vy+hy*ww;
    for(int i=2;i<4;i++){
        if(IN[i].x==-100000) continue;
        double px=IN[i].x, py=IN[i].y, pvx=IN[i].vx, pvy=IN[i].vy;
        double ux,uy; bool known=IN[i].ang>=0;
        if(known){ double a=IN[i].ang*PI/180.0; ux=cos(a); uy=sin(a); } else { ux=1; uy=0; }
        int nx=IN[i].nxt; if(nx<0) nx=0;
        V za=unit(CP[nx]-V{px,py});
        auto turnTo=[&](double zx2,double zy2)->V{
            if(!known || myTurn==0) return {zx2,zy2};
            double dd=ux*zx2+uy*zy2, cc=ux*zy2-uy*zx2;
            if(dd>COS18) return {zx2,zy2};
            double sn=cc>0?SIN18:-SIN18;
            return {COS18*ux-sn*uy, sn*ux+COS18*uy};
        };
        V d0=turnTo(za.x,za.y);
        V dr=unit(V{s.x-px,s.y-py});
        V d2=turnTo(dr.x,dr.y);
        double dirs[3][2]={{d0.x,d0.y},{d2.x,d2.y},{ux,uy}};
        double ths[3]={200,200,200};
        double needs[3]={1000.0,1250.0,1000.0};
        for(int m=0;m<3;m++){
            double vpx=pvx+dirs[m][0]*ths[m], vpy=pvy+dirs[m][1]*ths[m];
            V d={s.x-px, s.y-py};
            V vr={vmx-vpx, vmy-vpy};
            double t=Race::hit(d,vr,1.0);
            if(t<1.0){
                double inv=1.0/std::sqrt(std::max(1e-9,len2(d)));
                double f=-dot(d,vr)*inv/2.0;
                double imp=f+std::max(f,120.0);
                if(imp>needs[m]) { lastShieldTurn=myTurn; return true; }
            }
        }
    }
    return false;
}

int main(){
    if(scanf("%d%d",&LAPS,&N)!=2) return 0;
    for(int i=0;i<N;i++){ double x,y; if(scanf("%lf%lf",&x,&y)!=2) return 0; CP[i]={x,y}; }
    int myCar=0;
    if(scanf("%d",&myCar)!=1) return 0;
    CARS=4;
    NEED=LAPS*N;
    for(int i=0;i<N;i++) SEG[i]=sqrt(len2(CP[(i+1)%N]-CP[i]));
    Pprog[0]=0; for(int k=1;k<=NEED;k++) Pprog[k]=Pprog[k-1]+SEG[k%N];
    initActions();
    std::mt19937 rng(12345);

    double myUx=0,myUy=0;
    int myPassed=0, prevNext=-99, myBoost=1, myTurn=0, myCd=0;
    std::vector<double> ZX,ZY; std::vector<int> WW; std::vector<uint8_t> BB;

    for(;;){
        double tStart=nowMs();
        for(int i=0;i<CARS;i++){
            if(scanf("%d%d%d%d%d%d",&IN[i].x,&IN[i].y,&IN[i].vx,&IN[i].vy,&IN[i].ang,&IN[i].nxt)!=6) return 0;
        }
        int msg[4];
        for(int i=0;i<4;i++) if(scanf("%d",&msg[i])!=1) return 0;
        InPod me=IN[0];
        if(me.x==-100000) return 0;
        if(myTurn==0){
            V u=unit(CP[1%N]-V{(double)me.x,(double)me.y});
            myUx=u.x; myUy=u.y;
            myPassed=0; prevNext=me.nxt;
        } else {
            int delta=(me.nxt - prevNext + N)%N;
            if(delta>0) myPassed+=delta;
            prevNext=me.nxt;
        }
        St s; s.x=me.x; s.y=me.y; s.vx=me.vx; s.vy=me.vy; s.ux=myUx; s.uy=myUy; s.passed=myPassed; s.boost=myBoost; s.cd=myCd;
        if(s.passed>=NEED) return 0;

        double zx=0,zy=0; int w=0; bool bu=false; bool shieldNow=false;
        static double expectedFin=-1;
        if(myTurn==0){
            int W=650;
            useFine();
            double beamDeadline=tStart+700.0;
            double ft=1e9;
            bool ok=beamPlan(s,W,beamDeadline,ZX,ZY,WW,BB,0,&ft);
            double optDeadline=tStart+840.0;
            if(!ok || planCost(s,ZX,ZY,WW,BB,0,(int)ZX.size(),0)>1e5){
                extendPlan(s,ZX,ZY,WW,BB);
            }
            optimizePlan(s,ZX,ZY,WW,BB,optDeadline,0,rng,0);
            St ns; double frac=0;
            chooseAction(s,ZX,ZY,WW,BB,0,myBoost==1,CARS,zx,zy,w,bu,ns,frac);
            ZX.erase(ZX.begin()); ZY.erase(ZY.begin()); WW.erase(WW.begin()); BB.erase(BB.begin());
            optimizePlan(ns,ZX,ZY,WW,BB,tStart+870.0,1,rng,0);
            double fin=-1; planCost(ns,ZX,ZY,WW,BB,0,(int)ZX.size(),1,&fin);
            expectedFin=fin;
        } else {
            double fin=-1;
            double cost=planCost(s,ZX,ZY,WW,BB,0,(int)ZX.size(),myTurn,&fin);
            bool needBeam = ZX.empty() || cost>1e5;
            if(needBeam){
                useCoarse();
                int remPass=NEED-s.passed;
                double estTurns=std::max(12.0, remPass*10.5);
                double beamBudget=62.0;
                int W=(int)(beamBudget*1e6/(estTurns*NAT*155.0));
                W=std::max(30,std::min(500,W));
                double ft2=1e9;
                bool ok=beamPlan(s,W,tStart+beamBudget,ZX,ZY,WW,BB,myTurn,&ft2);
                useFine();
                if(!ok || planCost(s,ZX,ZY,WW,BB,0,(int)ZX.size(),myTurn)>1e5){
                    extendPlan(s,ZX,ZY,WW,BB);
                }
                optimizePlan(s,ZX,ZY,WW,BB,tStart+64.0,myTurn,rng,0);
            } else {
                optimizePlan(s,ZX,ZY,WW,BB,tStart+36.0,myTurn,rng,0);
            }
            St ns; double frac=0;
            chooseAction(s,ZX,ZY,WW,BB,myTurn,myBoost==1,CARS,zx,zy,w,bu,ns,frac);
            shieldNow = wantShield(s,zx,zy,w,bu && myBoost==1,myTurn);
            ZX.erase(ZX.begin()); ZY.erase(ZY.begin()); WW.erase(WW.begin()); BB.erase(BB.begin());
            if(shieldNow){
                St ss2=s; double f2=0; stepDir(ss2,zx,zy,0,false,&f2); ss2.cd=3; ns=ss2;
            }
            optimizePlan(ns,ZX,ZY,WW,BB,tStart+66.0,myTurn+1,rng,0);
            double fin2=-1; planCost(ns,ZX,ZY,WW,BB,0,(int)ZX.size(),myTurn+1,&fin2);
            expectedFin=fin2;
        }
        // execute chosen action
        if(bu && !myBoost) { bu=false; w=200; }
        int tx=(int)std::llround(s.x + zx*1000000.0);
        int ty=(int)std::llround(s.y + zy*1000000.0);
        if(tx==me.x && ty==me.y) tx++;
        bool boostUsed = (bu && !shieldNow && myCd==0 && myBoost==1);
        int boostAfter = (myBoost && !boostUsed) ? 1 : 0;
        int ma=me.nxt, mb=boostAfter|(shieldNow?2:0)|((myPassed&255)<<16), mc=tx, md=ty;
        if(!ZX.empty()){
            mc=(int)std::llround(s.x + ZX[0]*10000.0);
            md=(int)std::llround(s.y + ZY[0]*10000.0);
        }
        printf("%d %d ",tx,ty);
        if(shieldNow) printf("SHIELD");
        else if(bu) printf("BOOST"); else printf("%d",w);
        printf(" %d %d %d %d\n",ma,mb,mc,md);
        fflush(stdout);
        // track exact own heading as referee does
        {
            V u0={myUx,myUy}; V want={(double)tx-me.x,(double)ty-me.y}; V z=unit(want);
            if(myTurn==0 || dot(u0,z)>COS18){ myUx=z.x; myUy=z.y; }
            else { double sn=cross(u0,z)>0?SIN18:-SIN18; myUx=COS18*u0.x-sn*u0.y; myUy=sn*u0.x+COS18*u0.y; }
        }
        if(shieldNow) myCd=3;
        else if(myCd>0) myCd--;
        else if(bu) myBoost=0;
        myTurn++;
    }
}
