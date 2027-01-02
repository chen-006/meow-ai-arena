#define DUO 1
#define SHIELDV2 1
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

struct Params {
 double outLead=1700, inLead=350, baseV=1030, turnV=560;
 double ang0=54, ang1=27, prep=5000, brakeK=6.4, apex=0;
};
struct Car {
 V p{},v{},u{1,0};
 int passed=0,boost=1,turn=0,slot=0,role=0,cooldown=0;
 V aimPoint{};
};
struct Drive { int tx,ty,power; };
static V cp[8];
static int N,need,turnNo=0;
static Params par;
static inline double clampd(double x,double a,double b){return std::max(a,std::min(b,x));}
static inline double angDiff(double a,double b){double d=a-b;while(d>PI)d-=2*PI;while(d<-PI)d+=2*PI;return d;}

static Drive drive(const Car& q,const Params& pa){
 int nx=(q.passed+1)%N,prv=(nx+N-1)%N,nxt=(nx+1)%N;
 V incoming=cp[nx]-cp[prv],outgoing=cp[nxt]-cp[nx];
 double lin=std::sqrt(len2(incoming)),lout=std::sqrt(len2(outgoing));
 lin=std::max(1.0,lin);lout=std::max(1.0,lout);
 V uin=incoming*(1/lin),uout=outgoing*(1/lout),side{-uout.y,uout.x};
 double turn=std::abs(angDiff(std::atan2(uout.y,uout.x),std::atan2(uin.y,uin.x)));
 double sev=clampd((turn-.25)/(2.35-.25),0,1);
 double dist=std::sqrt(std::max(1.0,len2(cp[nx]-q.p)));
 double along=dot(q.p-cp[prv],incoming)/(lin*lin);
 double speed=std::sqrt(len2(q.v));
 double stopDist=pa.brakeK*speed;
 double near=clampd((stopDist+700-dist)/(stopDist+700),0,1);
 double prepRange=std::min(pa.prep,std::max(1800.0,lin*.62));
 double approach=clampd((prepRange-along*lin)/prepRange,0,1);
 double w=std::max(near,approach*approach*sev);
 w*=clampd((1.25-along)/.35,.15,1);
 double apex=pa.apex+(q.slot==0?-240.0:240.0);
 V aim=cp[nx]+uout*(pa.outLead*sev*w)-uin*(pa.inLead*sev*(.35+.65*w))+side*(apex*sev*w);
 aim=aim+uout*(120*near*(1-sev));
 if(q.role==2){ // yielding: move away from teammate's nearest line, still forward-biased
     aim=aim+side*(q.slot==0?-900.0:900.0);
 }
 if(q.turn==0)aim=cp[nx];
 V want=aim-q.p;
 if(len2(want)<1)want=cp[nx]-q.p;
 if(len2(want)<1)want={1,0};
 want=unit(want);
 double err=std::abs(angDiff(std::atan2(want.y,want.x),std::atan2(q.u.y,q.u.x)))*180/PI;
 double desiredV=pa.baseV-(pa.baseV-pa.turnV*std::pow(sev,.85))*clampd(w*1.25,0,1);
 int power=200;
 if(err>pa.ang0)power=0; else if(err>pa.ang1)power=80;
 if(speed>desiredV+35 && dist<pa.brakeK*speed+900)power=0;
 else if(speed>desiredV+5 && power>100)power=100;
 if(speed<100 && err<pa.ang1)power=200;
 int tx=int(std::floor(aim.x+.5)),ty=int(std::floor(aim.y+.5));
 if(tx==(int)q.p.x&&ty==(int)q.p.y)tx+=100;
 if(q.turn==0){power=BOOST;tx=(int)cp[nx].x;ty=(int)cp[nx].y;if(tx==(int)q.p.x&&ty==(int)q.p.y)tx+=100;}
 return {tx,ty,power};
}

static void step(Car& q,const Drive& d){
 V want=unit(V{(double)d.tx-q.p.x,(double)d.ty-q.p.y});
 if(q.turn==0||dot(q.u,want)>COS18)q.u=want;
 else {double s=cross(q.u,want)>0?SIN18:-SIN18;q.u={COS18*q.u.x-s*q.u.y,s*q.u.x+COS18*q.u.y};}
 if(d.power==SHIELD){q.cooldown=3;}
 else if(q.cooldown>0)--q.cooldown;
 else if(d.power==BOOST){if(q.boost){q.boost=0;q.v=q.v+q.u*650;}else q.v=q.v+q.u*200;}
 else q.v=q.v+q.u*d.power;
 V from=q.p;q.p=q.p+q.v;
 q.p.x=std::floor(q.p.x+.5);q.p.y=std::floor(q.p.y+.5);
 int k=(q.passed+1)%N;
 if(Race::through(q.p-from,cp[k]-from))++q.passed;
 q.v.x=std::trunc(.85*q.v.x);q.v.y=std::trunc(.85*q.v.y);
 ++q.turn;
}

static double progressScore(const Car& z){
 if(z.passed>=need)return 1e9-z.turn*1000;
 int k=(z.passed+1)%N,prv=(k+N-1)%N;
 V axis=cp[k]-cp[prv];double l2=std::max(1.0,len2(axis));
 double proj=clampd(dot(z.p-cp[prv],axis)/l2,-1,1);
 double dist=std::sqrt(len2(cp[k]-z.p));
 return z.passed*100000+proj*1000-dist*.10+std::sqrt(len2(z.v))*.05-z.turn*.2;
}

static Drive interceptorAction(const Car& q,const int in[4][6]){
 // Select the opponent with the greatest local progress toward its next gate.
 int target=2;double best=-1e100;
 for(int j=2;j<4;j++){
  if(in[j][5]<0)continue;
  int nx=in[j][5],prv=(nx+N-1)%N;
  V axis=cp[nx]-cp[prv];double l2=std::max(1.0,len2(axis));
  double proj=dot(V{(double)in[j][0],(double)in[j][1]}-cp[prv],axis)/l2;
  double score=proj*3.0-std::sqrt(len2(cp[nx]-V{(double)in[j][0],(double)in[j][1]}))/5000.0;
  if(score>best){best=score;target=j;}
 }
 int nx=in[target][5];if(nx<0)nx=(q.passed+1)%N;
 int nxt=(nx+1)%N;
 V out=unit(cp[nxt]-cp[nx]),incoming=unit(cp[nx]-cp[(nx+N-1)%N]);
 V op{(double)in[target][0],(double)in[target][1]};
 V ov{(double)in[target][2],(double)in[target][3]};
 double od=std::sqrt(len2(cp[nx]-op));
 double t=clampd(od/std::max(250.0,std::sqrt(len2(ov))),1.0,5.0);
 V predicted=op+ov*t*.55;
 V aim=cp[nx]+out*220.0-incoming*260.0;
 if(len2(predicted-cp[nx])<2600*2600)aim=predicted*0.45+aim*0.55;
 // Avoid occupying the runner's exact corridor.
 if(q.slot==1)aim=aim+V{-out.y,out.x}*180.0;
 // If the friendly runner is between us and the target, yield laterally.
 V mateP{(double)in[1-q.slot][0],(double)in[1-q.slot][1]};
 if(len2(mateP-q.p)<1250*1250 && dot(mateP-q.p,aim-q.p)>0){
  V side{-out.y,out.x};aim=aim+side*(q.slot==1?1500:-1500);
 }
 V want=aim-q.p;if(len2(want)<1)want=cp[nx]-q.p;
 want=unit(want);
 double err=std::abs(angDiff(std::atan2(want.y,want.x),std::atan2(q.u.y,q.u.x)))*180/PI;
 int power=200;
 double speed=std::sqrt(len2(q.v));
 if(err>62)power=0;else if(err>34)power=80;
 if(od<1100 && speed>650)power=0;
 if(speed<120&&err<35)power=200;
 int tx=int(std::floor(aim.x+.5)),ty=int(std::floor(aim.y+.5));
 if(tx==(int)q.p.x&&ty==(int)q.p.y)tx+=100;
 if(q.turn==0){tx=(int)cp[(q.passed+1)%N].x;ty=(int)cp[(q.passed+1)%N].y;power=BOOST;if(tx==(int)q.p.x&&ty==(int)q.p.y)tx+=100;}
 return {tx,ty,power};
}

static Drive chooseAction(const Car& q){
 if(q.role==1)return {0,0,200}; // unreachable; role-specific wrapper handles interception
 Drive base=drive(q,par);
 if(q.turn==0||q.role==3)return base;
 std::vector<Drive> cand;cand.reserve(24);cand.push_back(base);
 double ba=std::atan2((double)base.ty-q.p.y,(double)base.tx-q.p.x);
 for(double da:{-18.0,-10.0,10.0,18.0}){
  double a=ba+da*PI/180;
  int tx=int(std::floor(q.p.x+std::cos(a)*10000+.5));
  int ty=int(std::floor(q.p.y+std::sin(a)*10000+.5));
  for(int pw:{0,80,140,200})cand.push_back({tx,ty,pw});
 }
 for(int pw:{0,80,140,200}){Drive z=base;z.power=pw;cand.push_back(z);}
 Drive best=base;double bestScore=-1e100;
 for(const Drive& first:cand){
  Car z=q;step(z,first);
  for(int t=0;t<330&&z.passed<need;t++){Drive d=drive(z,par);step(z,d);}
  double score=progressScore(z);
  if(score>bestScore){bestScore=score;best=first;}
 }
 return best;
}

// Lightweight deterministic perturbation around a safe known parameter set.
static double fitness(const Car& q){
 if(q.passed>=need)return 1e6-q.turn*1000;
 int k=(q.passed+1)%N,prv=(k+N-1)%N;
 V axis=cp[k]-cp[prv];double l2=std::max(1.0,len2(axis));
 double proj=clampd(dot(q.p-cp[prv],axis)/l2,-1,1.15);
 double dist=std::sqrt(len2(cp[k]-q.p));
 return q.passed*10000+proj*500-dist/l2*12000+std::sqrt(len2(q.v))*.15;
}
static uint64_t rngState=0x718293a4b5c6d7e8ULL;
static uint32_t rnd(){rngState^=rngState<<13;rngState^=rngState>>7;rngState^=rngState<<17;return uint32_t(rngState>>16);}
static double frnd(){return (rnd()&0xffffff)/16777216.0;}
static void tune(const Car& start,int budgetMs){
 Params best=par;double bestFit=-1e100;
 static const double scales[9]={350,160,70,90,9,5,700,.7,160};
 auto clip=[](Params& z){
  z.outLead=clampd(z.outLead,0,3400);z.inLead=clampd(z.inLead,0,1100);
  z.baseV=clampd(z.baseV,760,1120);z.turnV=clampd(z.turnV,250,850);
  z.ang0=clampd(z.ang0,34,80);z.ang1=clampd(z.ang1,12,46);
  z.prep=clampd(z.prep,2600,8000);z.brakeK=clampd(z.brakeK,4.2,8.8);z.apex=clampd(z.apex,-500,500);
 };
 auto eval=[&](const Params& pa){Car z=start;for(int t=0;t<360&&z.passed<need;t++){Drive d=drive(z,pa);step(z,d);}return fitness(z);};
 bestFit=eval(best);
 auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(budgetMs);
 for(int it=0;;it++){
  Params z=best;double* v=&z.outLead;
  int j=rnd()%9;v[j]+=(frnd()*2-1)*scales[j]*(it<100?1.6:.7);
  if(rnd()%17==0){static const double lo[9]={0,0,760,250,34,12,2600,4.2,-500},hi[9]={3400,1100,1120,850,80,46,8000,8.8,500};v[j]=lo[j]+frnd()*(hi[j]-lo[j]);}
  clip(z);double f=eval(z);
  if(f>bestFit){bestFit=f;best=z;}
  if((it&7)==0&&std::chrono::steady_clock::now()>deadline)break;
 }
 par=best;
}

static int totalPassed[8]={0,0,0,0,0,0,0,0};
static int shieldCd[8]={0,0,0,0,0,0,0,0};
static void updatePassed(Car& q,int& lastNext,int nx){
 if(lastNext>=0&&nx>=0&&nx!=lastNext)totalPassed[q.slot]+=std::max(1,(nx-lastNext+N)%N);
 lastNext=nx;
 q.passed=totalPassed[q.slot];
}
static void updateHeading(Car& q,const Drive& d){
 V z=unit(V{(double)d.tx-q.p.x,(double)d.ty-q.p.y});
 if(q.turn==0||dot(q.u,z)>COS18)q.u=z;
 else {double s=cross(q.u,z)>0?SIN18:-SIN18;q.u={COS18*q.u.x-s*q.u.y,s*q.u.x+COS18*q.u.y};}
 if(d.power==BOOST&&q.boost)q.boost=0;
}
static bool willHit(const Car& q,const Drive& d,const int raw[6]){
 if(raw[5]<0||d.power==BOOST)return false;
#ifdef SHIELDV2
 V r=q.p-V{(double)raw[0],(double)raw[1]};
 V rv=q.v-V{(double)raw[2],(double)raw[3]};
 double b=dot(r,rv),a=len2(rv),c=len2(r)-640000;
 if(b>=0||a<1)return c<0;
 double disc=b*b-a*c;
 return dot(r,rv)<-110000&&disc>0&&c/(std::sqrt(disc)-b)<1.0;
#else
 V u=q.u;
 V want=unit(V{(double)d.tx-q.p.x,(double)d.ty-q.p.y});
 if(q.turn==0||dot(u,want)>COS18)u=want;
 else {double s=cross(u,want)>0?SIN18:-SIN18;u={COS18*u.x-s*u.y,s*u.x+COS18*u.y};}
 V v=q.v+u*d.power;
 V rv=v-V{(double)raw[2],(double)raw[3]};
 V r=q.p-V{(double)raw[0],(double)raw[1]};
 double b=dot(r,rv),a=len2(rv),c=len2(r)-640000;
 if(c<0)return true;
 if(b>=0||a<1)return false;
 double disc=b*b-a*c;
 if(disc<=0)return false;
 return c/(std::sqrt(disc)-b)<1.0;
#endif
}
static bool danger(const Car& q,const int raw[6]){
 if(raw[5]<0)return false;
 double rx=q.p.x-raw[0],ry=q.p.y-raw[1],rvx=q.v.x-raw[2],rvy=q.v.y-raw[3];
 double rr=rx*rx+ry*ry,vv=rvx*rvx+rvy*rvy,bd=rx*rvx+ry*rvy;
 if(bd>=0||vv<100*100)return false;
 double t=-bd/vv;if(t<=0||t>1.0)return false;
 double mx=rx+rvx*t,my=ry+rvy*t;
 return mx*mx+my*my<680*680&&rr<1400*1400;
}
static void evade(Car& q,Drive& d,const std::vector<const int*>& others){
 double bestT=1e9;int side=1;
 for(const int* r:others)if(danger(q,r)){
  double rx=q.p.x-r[0],ry=q.p.y-r[1],rvx=q.v.x-r[2],rvy=q.v.y-r[3];
  double t=-((rx*rvx+ry*rvy)/(rvx*rvx+rvy*rvy));
  if(t<bestT){bestT=t;side=cross(q.u,V{rx,ry})>0?1:-1;}
 }
 if(bestT<1e8){d.tx+=int(-q.u.y*side*3800);d.ty+=int(q.u.x*side*3800);if(d.power<140)d.power=140;}
}

#ifdef DUO
int main(){
 int laps,me;if(scanf("%d%d",&laps,&N)!=2)return 0;
 need=laps*N;
 for(int i=0;i<N;i++){int x,y;scanf("%d%d",&x,&y);cp[i]={(double)x,(double)y};}
 if(scanf("%d",&me)!=1)return 0;
 int lastNext=-2,msg[4]{};static V heading{1,0};
 for(;;){
  int in[4][6];for(auto& r:in)for(int& v:r)if(scanf("%d",&v)!=1)return 0;
  if(scanf("%d%d%d%d",&msg[0],&msg[1],&msg[2],&msg[3])!=4)return 0;
  Car q;q.p={(double)in[0][0],(double)in[0][1]};q.v={(double)in[0][2],(double)in[0][3]};
  q.turn=turnNo;q.slot=me;q.boost=(turnNo==0);q.role=1;q.cooldown=shieldCd[me];
  updatePassed(q,lastNext,in[0][5]);
  if(turnNo==0)q.u=unit(cp[in[0][5]]-q.p);else q.u=heading;
  Drive d=interceptorAction(q,in);
  bool suggested=false,noAutoShield=false;
  if(false){
   suggested=true;
   double ang=((msg[3]/1000-1000)/10.0)*PI/180.0;
   d.tx=int(std::floor(q.p.x+std::cos(ang)*100000+.5));
   d.ty=int(std::floor(q.p.y+std::sin(ang)*100000+.5));
   d.power=msg[3]%1000;
   if(d.power>=201&&d.power<=401){d.power-=201;noAutoShield=true;}
   if(d.power>200&&d.power!=BOOST)d.power=200;
  }
  if(d.power!=BOOST&&!noAutoShield){
#ifdef SHIELDV2
   for(int j=2;j<4;j++)if(willHit(q,d,in[j])){d.power=SHIELD;break;}
#else
   if(q.cooldown==0)for(int j=2;j<4;j++)if(willHit(q,d,in[j])){d.power=SHIELD;break;}
#endif
  }
  if(!suggested){std::vector<const int*> others={in[1],in[2],in[3]};evade(q,d,others);}
  int a=2+(d.power==SHIELD?10:0)+(d.power==BOOST?20:0);
  Car pred=q;step(pred,d);step(pred,d);
  int b=int(std::floor(pred.p.x+.5)),c=int(std::floor(pred.p.y+.5));
  int dd=0;
  if(d.power==BOOST)printf("%d %d BOOST %d %d %d %d\n",d.tx,d.ty,a,b,c,dd);
  else if(d.power==SHIELD)printf("%d %d SHIELD %d %d %d %d\n",d.tx,d.ty,a,b,c,dd);
  else printf("%d %d %d %d %d %d %d\n",d.tx,d.ty,d.power,a,b,c,dd);
  fflush(stdout);
  if(d.power==SHIELD)shieldCd[me]=3;else if(shieldCd[me]>0)--shieldCd[me];
  updateHeading(q,d);heading=q.u;++turnNo;
 }
}
#else
int main(){
 int laps;if(scanf("%d%d",&laps,&N)!=2)return 0;
 need=laps*N;
 for(int i=0;i<N;i++){int x,y;scanf("%d%d",&x,&y);cp[i]={(double)x,(double)y};}
 int lastNext[2]={-2,-2};bool tuned=false;static V heading[2]{{1,0},{1,0}};
 for(;;){
  int in[4][6];for(auto& r:in)for(int& v:r)if(scanf("%d",&v)!=1)return 0;
  Car q[2];
  for(int i=0;i<2;i++){
   q[i].p={(double)in[i][0],(double)in[i][1]};q[i].v={(double)in[i][2],(double)in[i][3]};
   q[i].turn=turnNo;q[i].slot=i;q[i].boost=(turnNo==0);q[i].role=0;
   updatePassed(q[i],lastNext[i],in[i][5]);
   if(turnNo==0)q[i].u=unit(cp[in[i][5]]-q[i].p);else q[i].u=heading[i];
  }
  if(!tuned){
#ifndef NOTUNE
   tune(q[0],380);
#endif
   tuned=true;
  }
  Drive d[2];
  for(int i=0;i<2;i++){
#ifdef NOMCP
   d[i]=drive(q[i],par);
#else
   d[i]=chooseAction(q[i]);
#endif
   std::vector<const int*> others;
   for(int j=0;j<4;j++)if(j!=i)others.push_back(in[j]);
#ifndef NOEVADE
   evade(q[i],d[i],others);
#endif
  }
  for(int i=0;i<2;i++){
   if(d[i].power==BOOST)printf("%d %d BOOST\n",d[i].tx,d[i].ty);
   else if(d[i].power==SHIELD)printf("%d %d SHIELD\n",d[i].tx,d[i].ty);
   else printf("%d %d %d\n",d[i].tx,d[i].ty,d[i].power);
   updateHeading(q[i],d[i]);heading[i]=q[i].u;
  }
  fflush(stdout);++turnNo;
 }
}
#endif
