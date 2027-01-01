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
#include <algorithm>
#include <vector>
#include <chrono>
using namespace race;

static constexpr int NP=41;
struct Params { double v[NP]; };
// out lead, in lead, base speed, turn speed, angle0, angle1, prep, brake K, apex
static const double lo[NP]={0,0,700,180,25,8,2200,3.8,-900};
static const double hi[NP]={3600,1200,1120,900,85,48,8500,9.0,900};
static const double scales[9]={450,180,80,100,10,6,900,0.8,180};
static double pLo(int j){
    if(j<9)return lo[j];
    static const double x[4]={-900,-180,-1800,-1.3};return x[(j-9)%4];
}
static double pHi(int j){
    if(j<9)return hi[j];
    static const double x[4]={900,180,1800,1.3};return x[(j-9)%4];
}
static double pScale(int j){
    if(j<9)return scales[j];
    static const double x[4]={180,45,350,.25};return x[(j-9)%4];
}

struct Car { V p{},v{},u{1,0}; int passed=0,boost=1,turn=0; };
static V cp[8];
static int N,need,passedTotal=0,lastNext=-2,turnNo=0;
static int ox[8],oy[8],ovx[8],ovy[8],onx[8];
static V exactU{1,0};
static Params par{{1500,250,980,520,52,26,5200,5.8,0}};
static inline double pv(const Params& p,int j,int gate){
    if(j<9)return p.v[j];
    return p.v[9+4*(gate&7)+(j-9)%4];
}
static inline double clampd(double x,double a,double b){return std::max(a,std::min(b,x));}
static inline double angDiff(double a,double b){double d=a-b;while(d>PI)d-=2*PI;while(d<-PI)d+=2*PI;return d;}

struct Drive { int tx,ty,power; };
static Drive drive(Car& q,const Params& pa){
    int nx=(q.passed+1)%N,prv=(nx+N-1)%N,nxt=(nx+1)%N;
    V incoming=cp[nx]-cp[prv],outgoing=cp[nxt]-cp[nx];
    double lin=std::sqrt(len2(incoming)),lout=std::sqrt(len2(outgoing));
    V uin=incoming*(1.0/lin),uout=outgoing*(1.0/lout);
    V side{-uout.y,uout.x};
    double turn=std::abs(angDiff(std::atan2(uout.y,uout.x),std::atan2(uin.y,uin.x)));
    double sev=clampd((turn-0.25)/(2.35-0.25),0,1);
    V rel=q.p-cp[nx];
    double dist=std::sqrt(std::max(1.0,len2(rel)));
    double along=dot(q.p-cp[prv],incoming)/(lin*lin);
    double speed=std::sqrt(len2(q.v));
    int li=9+4*(nx&7);
    double outLead=clampd(pa.v[0]+pa.v[li],0,3600);
    double turnV=clampd(pa.v[3]+pa.v[li+1],180,900);
    double prepK=clampd(pa.v[6]+pa.v[li+2],2200,8500);
    double brakeK=clampd(pa.v[7]+pa.v[li+3],3.8,9.0);
    double stopDist=brakeK*speed;
    double near=clampd((stopDist+700-dist)/(stopDist+700),0,1);
    double prepRange=std::min<double>(prepK,std::max(1800.0,lin*.62));
    double approach=clampd((prepRange-along*lin)/prepRange,0,1);
    double w=std::max(near,approach*approach*sev);
    w*=clampd((1.25-along)/.35,.15,1.0);
    V aim=cp[nx]+uout*(outLead*sev*w)-uin*(pa.v[1]*sev*(.35+.65*w));
    aim=aim+uout*(120.0*near*(1-sev))+side*(pa.v[8]*sev*w);
    if(q.turn==0)aim=cp[nx];
    V want=aim-q.p;
    if(len2(want)<1)want=cp[nx]-q.p;
    if(len2(want)<1)want={1,0};
    want=unit(want);
    double err=std::abs(angDiff(std::atan2(want.y,want.x),std::atan2(q.u.y,q.u.x)))*180/PI;
    double desiredV=pa.v[2]-(pa.v[2]-turnV*std::pow(sev,.85))*clampd(w*1.25,0,1);
    int power=200;
    if(err>pa.v[4])power=0;
    else if(err>pa.v[5])power=80;
    if(speed>desiredV+35 && dist<(brakeK*speed+900))power=0;
    else if(speed>desiredV+5 && power>100)power=100;
    if(speed<100 && err<pa.v[5])power=200;
    int tx=int(std::floor(aim.x+.5)),ty=int(std::floor(aim.y+.5));
    if(tx==(int)q.p.x&&ty==(int)q.p.y)tx+=100;
    if(q.turn==0){power=BOOST;tx=(int)cp[nx].x;ty=(int)cp[nx].y;if(tx==(int)q.p.x&&ty==(int)q.p.y)tx+=100;}
    return {tx,ty,power};
}

static void step(Car& q,const Drive& d){
    V want=unit(V{(double)d.tx-q.p.x,(double)d.ty-q.p.y});
    if(q.turn==0||dot(q.u,want)>COS18)q.u=want;
    else{double s=cross(q.u,want)>0?SIN18:-SIN18;q.u={COS18*q.u.x-s*q.u.y,s*q.u.x+COS18*q.u.y};}
    int pw=d.power;
    if(pw==BOOST){if(q.boost){q.boost=0;q.v=q.v+q.u*650;}else q.v=q.v+q.u*200;}
    else q.v=q.v+q.u*pw;
    V from=q.p;q.p=q.p+q.v;
    q.p.x=std::floor(q.p.x+.5);q.p.y=std::floor(q.p.y+.5);
    int k=(q.passed+1)%N;
    if(Race::through(q.p-from,cp[k]-from))++q.passed;
    q.v.x=std::trunc(.85*q.v.x);q.v.y=std::trunc(.85*q.v.y);
    ++q.turn;
}

static Drive mpc(const Car& q,const Params& pa){
    Drive base=drive(const_cast<Car&>(q),pa);
    if(q.turn==0)return base; // first-turn boost and free orientation are already optimized
    struct Item { Drive d; double score; };
    std::vector<Drive> cand;
    cand.push_back(base);
    double ba=std::atan2((double)base.ty-q.p.y,(double)base.tx-q.p.x);
    for(double da:{-18.0,-10.0,10.0,18.0}){
        double a=ba+da*PI/180.0;
        int tx=int(std::floor(q.p.x+std::cos(a)*10000+.5));
        int ty=int(std::floor(q.p.y+std::sin(a)*10000+.5));
        for(int pw:{0,80,140,200})cand.push_back({tx,ty,pw});
    }
    for(int pw:{0,80,140,200}){Drive z=base;z.power=pw;cand.push_back(z);}
    if(q.boost && q.turn==0)cand.push_back({base.tx,base.ty,BOOST});
    Drive best=base;double bestScore=-1e100;
    for(const Drive& first:cand){
        Car z=q;
        step(z,first);
        for(int t=0;t<330 && z.passed<need;t++){
            Drive d=drive(z,pa);step(z,d);
        }
        double score;
        if(z.passed>=need)score=1e9-z.turn*1000.0;
        else{
            int k=(z.passed+1)%N,prv=(k+N-1)%N;
            V axis=cp[k]-cp[prv];double l2=std::max(1.0,len2(axis));
            double proj=clampd(dot(z.p-cp[prv],axis)/l2,-1,1);
            double dist=std::sqrt(len2(cp[k]-z.p));
            score=z.passed*100000.0+proj*1000.0-dist*0.10+std::sqrt(len2(z.v))*0.05-z.turn*0.2;
        }
        if(score>bestScore){bestScore=score;best=first;}
    }
    return best;
}

static double fitness(const Car& q){
    if(q.passed>=need)return 1000000.0-q.turn*1000.0;
    int k=(q.passed+1)%N,prv=(k+N-1)%N;
    V axis=cp[k]-cp[prv];double l2=std::max(1.0,len2(axis));
    double proj=clampd(dot(q.p-cp[prv],axis)/l2,-1.0,1.15);
    double dist=std::sqrt(len2(cp[k]-q.p));
    return q.passed*10000.0+proj*500.0-dist/l2*12000.0+std::sqrt(len2(q.v))*.15;
}

static uint64_t rngState=0x9e3779b97f4a7c15ULL;
static uint32_t rnd(){rngState^=rngState<<13;rngState^=rngState>>7;rngState^=rngState<<17;return uint32_t(rngState>>16);}
static double frnd(){return (rnd()&0xffffff)/16777216.0;}

static double evaluate(const Params& pa,const Car& start,int maxTurns=360,int* finishTurn=nullptr){
    Car q=start;
    for(int t=0;t<maxTurns && q.passed<need;t++){
        Drive d=drive(q,pa);step(q,d);
    }
    if(finishTurn)*finishTurn=q.turn;
    return fitness(q);
}

static void optimize(Car start,std::chrono::steady_clock::time_point begin,int budgetMs){
    double bestFit=evaluate(par,start);
    Params best=par;
    std::vector<Params> pool(24);std::vector<double> fits(24,bestFit);
    for(int i=0;i<24;i++){pool[i]=par;for(int j=0;j<NP;j++)if(j<9 && rnd()%2)pool[i].v[j]+= (frnd()*2-1)*scales[j]*1.5;}
    for(int i=0;i<24;i++)for(int j=0;j<NP;j++)pool[i].v[j]=clampd(pool[i].v[j],pLo(j),pHi(j));
    long long iterations=0;
    auto deadline=begin+std::chrono::milliseconds(budgetMs);
    while(true){
        int focusGate=start.turn==0 ? int(rnd()%N) : (start.passed+1)%N;
        for(int block=0;block<24;block++){
            int parent=rnd()%24;
            Params z=pool[parent];
            int changes=1+rnd()%3;
            for(int c=0;c<changes;c++){
                int j;
                if(rnd()%10<6) j=9+4*focusGate+int(rnd()%4);
                else j=int(rnd()%9);
                double scale=pScale(j)*(iterations<300?1.8:.65);
                z.v[j]+=(frnd()*2-1)*scale;
                if(rnd()%13==0)z.v[j]=pLo(j)+frnd()*(pHi(j)-pLo(j));
                z.v[j]=clampd(z.v[j],pLo(j),pHi(j));
            }
            int ft;double f=evaluate(z,start,360,&ft);
            int slot=rnd()%24;
            if(f>fits[slot]){pool[slot]=z;fits[slot]=f;}
            if(f>bestFit){bestFit=f;best=z;}
            ++iterations;
        }
        if((iterations&7)==0 && std::chrono::steady_clock::now()>deadline)break;
    }
    par=best;
#ifdef DEBUG
    int ft;evaluate(par,start,500,&ft);
    fprintf(stderr,"OPT it %lld best %.2f finish %d par",iterations,bestFit,ft);for(double x:par.v)fprintf(stderr," %.1f",x);fprintf(stderr,"\n");
#endif
}

int main(){
    int laps;if(scanf("%d%d",&laps,&N)!=2)return 0;
    need=laps*N;
    for(int i=0;i<N;i++){int x,y;scanf("%d%d",&x,&y);cp[i]={(double)x,(double)y};}
    int P;if(scanf("%d",&P)!=1)return 0;
    std::vector<int> in(6*P);
    bool optimized=false;
    while(true){
        for(int i=0;i<P;i++)for(int j=0;j<6;j++)if(scanf("%d",&in[6*i+j])!=1)return 0;
        auto begin=std::chrono::steady_clock::now();
        int x=in[0],y=in[1],vx=in[2],vy=in[3],nx=in[5];
        for(int j=1;j<P;j++){int b=6*j;ox[j]=in[b];oy[j]=in[b+1];ovx[j]=in[b+2];ovy[j]=in[b+3];onx[j]=in[b+5];}
        if(nx<0)return 0;
        if(lastNext>=0&&nx!=lastNext)passedTotal+=std::max(1,(nx-lastNext+N)%N);
        lastNext=nx;
        Car q;q.p={(double)x,(double)y};q.v={(double)vx,(double)vy};q.passed=passedTotal;q.turn=turnNo;q.boost=(turnNo==0);q.boost=(turnNo==0);
        if(turnNo==0)exactU=unit(cp[nx]-q.p);q.u=exactU;
        if(!optimized){optimize(q,begin,500);optimized=true;}
        else if(turnNo<85 && (turnNo%2==0)) optimize(q,begin,14);
        Drive d=mpc(q,par);
        if(turnNo>0){
            double bestT=1e9;int side=1;
            for(int j=1;j<P;j++)if(onx[j]>=0){
                double rx=q.p.x-ox[j],ry=q.p.y-oy[j],rvx=q.v.x-ovx[j],rvy=q.v.y-ovy[j];
                double rr=rx*rx+ry*ry,vv=rvx*rvx+rvy*rvy,bd=rx*rvx+ry*rvy;
                if(bd<0&&vv>100*100){
                    double t=-bd/vv;
                    if(t>0&&t<1.1&&t<bestT){
                        double mx=rx+rvx*t,my=ry+rvy*t;
                        if(mx*mx+my*my<720*720&&rr<1300*1300){bestT=t;side=(cross(q.u,V{rx,ry})>0?1:-1);}
                    }
                }
            }
            if(bestT<1e8){
                d.tx+=int(-q.u.y*side*4500);d.ty+=int(q.u.x*side*4500);
                if(d.power<140)d.power=140;
            }
        }
        if(d.power==BOOST)printf("%d %d BOOST\n",d.tx,d.ty);else printf("%d %d %d\n",d.tx,d.ty,d.power);fflush(stdout);
        V z=unit(V{(double)d.tx-q.p.x,(double)d.ty-q.p.y});
        if(turnNo==0||dot(exactU,z)>COS18)exactU=z;
        else{double s=cross(exactU,z)>0?SIN18:-SIN18;exactU={COS18*exactU.x-s*exactU.y,s*exactU.x+COS18*exactU.y};}
        ++turnNo;
    }
}
