// Undertide | derivative of FlorenceRain/MAGA, upstream attribution and MIT notice below.
// Make Astra Great Again (MAGA) | FlorenceRain | General policy
// Derived from community/boomerang/saner123321__undertow.
// MIT License
// 
// Copyright (c) 2026 meow-ai-arena contributors
// 
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
// 
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
// 
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.
// Undertow. Changes by Saner and GPT-6.2 Sol (Codex).
// Derived from community/boomerang/naihe0__return-arc (MIT).
// Return Arc. Based on the published GPT-6.2 Astra player.
// Copyright (c) 2026 meow-ai-arena contributors and Naihe0. MIT license.
#include "dart.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <limits>
#include <queue>
#include <utility>
#include <vector>

using namespace dart;
using std::array;
using std::vector;

namespace {
// Both policies run on this thread and share the referee's per-turn clock.
struct TurnClock {
    using Clock = std::chrono::steady_clock;
    const Clock::time_point started = Clock::now();
    const i64 initialCpu = thread_cpu_100ns();
    mutable i64 lastCpu = initialCpu, lastChangeUs = 0;

    bool spent(i64 limitUs) const {
        const i64 wallUs = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-started).count();
        // Keep a margin when Windows' short-interval CPU samples are coarse.
        if (wallUs >= limitUs+180) return true;
        if (wallUs < 3*limitUs/4) return false;
        const i64 cpu = thread_cpu_100ns();
        if (initialCpu >= 0 && cpu >= initialCpu) {
            if (cpu != lastCpu) { lastCpu = cpu; lastChangeUs = wallUs; }
            if (cpu-initialCpu >= 10*limitUs) return true;
            // Windows thread time can stay constant across a short turn.
            if (wallUs-lastChangeUs < 2000) return false;
        }
        return wallUs >= limitUs+650;
    }
};

struct Vec {
    double x = 0, y = 0;
    Vec operator+(Vec b) const { return {x+b.x,y+b.y}; }
    Vec operator-(Vec b) const { return {x-b.x,y-b.y}; }
    Vec operator*(double k) const { return {x*k,y*k}; }
    double dot(Vec b) const { return x*b.x+y*b.y; }
    double sq() const { return dot(*this); }
    double len() const { return std::sqrt(sq()); }
    Vec unit(double length = 1) const { double l=len(); return l>0.00001 ? *this*(length/l) : Vec{}; }
    Vec left() const { return {-y,x}; }
};
Vec vec(i64 x,i64 y) { return {double(x),double(y)}; }
Vec pos(const Player& p) { return vec(p.x,p.y); }
Vec vel(const Player& p) { return vec(p.vx,p.vy); }
Vec pos(const Dart& d) { return vec(d.x,d.y); }
double sat(double a) { return std::clamp(a,0.0,1.0); }
i64 ir(double x) { return (i64)std::round(x); }
double segmentSq(Vec a,Vec b) {
    Vec d=b-a;
    double u=-a.dot(d);
    if(u<=0) return a.sq();
    double dd=d.sq();
    if(u>=dd) return b.sq();
    return (a+d*(u/dd)).sq();
}
constexpr int FUTURE=22, HORIZON=13, MODES=13, HIST=80;
constexpr int TRACE_STEPS=192;
constexpr double PI=3.14159265358979323846;
struct Body {
    i64 x=0,y=0,vx=0,vy=0,ax=0,ay=0;
    int st=S_FREE, timer=0;
    Body()=default;
    explicit Body(const Player& p):x(p.x),y(p.y),vx(p.vx),vy(p.vy),ax(p.ax),ay(p.ay),st((int)p.st),timer((int)p.timer){}
    Vec point() const { return vec(x,y); }
    Vec speed() const { return vec(vx,vy); }
};
struct Terrain {
    Map map;
    vector<float> room, core;
    vector<char> wallNear;
    vector<int> wallPrefix;
    bool wallsInBox(int x0,int y0,int x1,int y1) const {
        int stride=map.nx+1;
        x0=std::clamp(x0,0,map.nx); y0=std::clamp(y0,0,map.ny);
        x1=std::clamp(x1+1,0,map.nx); y1=std::clamp(y1+1,0,map.ny);
        return wallPrefix[y1*stride+x1]-wallPrefix[y1*stride+x0]
             - wallPrefix[y0*stride+x1]+wallPrefix[y0*stride+x0] > 0;
    }
    struct Edge { int to; float meters; };
    vector<vector<Edge>> edges;
    vector<float> brush;
    vector<char> usable;
    int index(int x,int y) const { return y*map.nx+x; }
    int index(Vec p) const {
        return index(std::clamp(int(p.x/CELL),0,map.nx-1),std::clamp(int(p.y/CELL),0,map.ny-1));
    }
    double sample(const vector<float>& values,Vec p) const {
        double gx=std::clamp(p.x/CELL-0.5,0.0,double(map.nx-1));
        double gy=std::clamp(p.y/CELL-0.5,0.0,double(map.ny-1));
        int x=int(gx),y=int(gy), xx=std::min(x+1,map.nx-1), yy=std::min(y+1,map.ny-1);
        double a=gx-x,b=gy-y;
        return (1-a)*((1-b)*values[index(x,y)]+b*values[index(x,yy)])
            + a*((1-b)*values[index(xx,y)]+b*values[index(xx,yy)]);
    }
};
struct Past {
    Player me;
    Dart dart;
    Action action;
};
struct Line {
    Vec a,b;
    bool on=false;
};
struct Threat {
    array<Line,HORIZON> s{};
    double weight=0;
    bool known=false, returning=false;
    int owner=-1;
    int signal=0;
    // Referee tick of release, relative to now. A negative value is already airborne.
    int release=-1;
};
struct Model {
    array<Body,FUTURE+1> b{};
    array<Body,MAX_DELAY+1> history{};
    double w=0;
};
struct Forecast {
    int time=-1000, context=0;
    Vec location;
    array<array<Vec,3>,MODES> point{};
};
struct Learning {
    array<Forecast,HIST> record{};
    double success[5][MODES]{};
    array<double,6> aimSkill{};
    int shots=0, lastShot=-1000;
    int parries=0,lastParry=-1000;
};
// Match an opponent against earlier approaches from this game. Express old movement
// in coordinates along/across the line to its target so mirrored encounters transfer.
struct TraceFrame {
    int time=-10000, state=0, loadout=0;
    Vec location, velocity, recent, radial, localVelocity, localRecent;
    double distance=0;
};
struct TraceForecast {
    array<Vec, MAX_DELAY+FUTURE> nearest{}, mean{};
    double confidence=0;
};
struct Fog {
    int entry=-10000,phase=-1;
    vector<float> reach;
    array<Vec,4> center{};
    array<double,4> weight{};
    double spread=0;
};
struct Evasion {
    array<Vec,FUTURE+1> point{};
};
struct Person {
    Player observed;
    array<Model,MODES> model;
    double confidence=1, dist=0;
    double occupied=0;
    bool enemy=false, active=false, hand=false;
    int ready=100;
    array<array<Evasion,4>,MODES> evade{};
};
struct Rush {
    Vec center,aim,heading;
    double weight;
    int owner, time;
};
struct Route {
    Vec move, aim;
    int action=A_NONE;
    double value=-1e20;
    int follow=-1;
    int parry=-1;
    int turn=-1;
    Vec after{};
};

struct Reflection {
    bool active=false;
    double confidence=0;
    array<Body,FUTURE+1> path{};
    Dart dart;
    int release=-1, swing=-1;
    Vec throwAim, swingAim;
};
// Causal inputs. All vectors are expressed in the observer -> visible foe frame.
// Use the same buffer in training and at play time; nothing reads a future position.
struct Wake {
    static constexpr int DIM=144;
    Obs frames[13]{};
    void push(const Obs& o){frames[o.t%13]=o;}
    void encode(const GameInfo& info,int t,int k,int flip,float *x) const {
        const Obs& o=frames[t%13];
        const Config& cf=info.cfg;
        const Map& map=info.M();
        const Player &me=o.me(), &foe=o.p[k];
        Vec a=pos(me),b=pos(foe),forward=(b-a).unit(),side=forward.left()*flip;
        int h=0;
        auto f=[&](double u){if(h<DIM)x[h++]=float(std::clamp(u,-2.,2.));};
        auto xy=[&](Vec v,double unit){f(v.dot(forward)/unit);f(v.dot(side)/unit);};
        auto terrain=[&](Vec v){return cell_of_point(cf,map,ir(v.x),ir(v.y),t+2);};
        auto land=[&](Vec p, double scale){
            for(int i=0;i<8;i++){
                static const double dx[]={1,.707,0,-.707,-1,-.707,0,.707};
                Vec d=forward*dx[i]+side*dx[(i+6)%8];
                double val=0;
                for(double r:{.6,1.1,1.7,2.4}) {
                    Vec z=p+d*(scale*r);
                    int q=terrain(z);
                    if(q==C_WALL){val=-(3-r)*.5;break;}
                    if(q==C_PIT){val=(3-r)*.5;break;}
                }
                f(val);
            }
        };
        double dist=(b-a).len();
        f((dist-4000)/3000);f(sat((4200-dist)/2200));f((t-230.)/140);f(o.n==4);
        xy(vec(map.width()/2,map.height()/2)-b,5200);
        xy(vec(map.width()/2,map.height()/2)-a,5200);
        for(int i:{k,o.seat}) {
            const Player& p=o.p[i];
            const Dart& item=o.d[i];
            xy(vel(p),250);
            f(p.cd==0);f(p.cd/12.);f(p.expose/18.);
            f(p.st==S_FREE);f(p.st==S_DASH);f(p.st==S_STUN);f(p.st==S_RECALL);
            f(p.st==S_THROW||p.st==S_THROWN);
            f(p.st==S_KICK||p.st==S_KICKED);
            f(p.st==S_SLASH||p.st==S_SLASHED);
            f(p.timer/6.);xy(vec(p.ax,p.ay),1000);
            f(item.st==D_HAND);f(item.st==D_OUT);f(item.st==D_GROUND||item.st==D_RISE);
            f(item.st==D_CALL||item.st==D_BACK);f(item.age/12.);
            xy(pos(item)-pos(p),3300);
            xy(vec(item.vx,item.vy),850);
            f((pos(item)-pos(p)).len()/5000);
            f(terrain(pos(p))==C_GRASS);
            land(pos(p),1000);
        }
        for(int lag:{1,2,4,6,8,11}){
            const Obs& r=frames[std::max(0,t-lag)%13];
            xy(r.p[k].vis?pos(r.p[k])-b:Vec{},lag*250.);
            xy(pos(r.me())-a,lag*250.);
            if(lag==4||lag==8) {
                xy(vel(r.me()),250); f(r.my_dart().st==D_HAND); f(r.me().st==S_DASH);
                f(r.me().st==S_RECALL);f(r.me().st==S_FREE);
                f(r.me().st==S_STUN);f(r.me().cd==0);
            }
        }
        for(Vec v:{b,a}){
            double nd=12000;
            Vec delta{};bool armed=false;
            for(int j=0;j<o.n;++j)if(j!=k && j!=o.seat && o.p[j].alive && o.p[j].vis){
                Vec rel=pos(o.p[j])-v;
                if(rel.len()<nd){nd=rel.len();delta=rel;armed=o.d[j].st==D_HAND;}
            }
            f(sat((10000-nd)/7200));f(armed);xy(delta,5500);f(sat((dist-nd+1400)/2800));
        }
        for(int j=1;j<=5;++j)f(terrain(a+(b-a)*(j/6.))==C_WALL);
        f((pos(o.d[k])-a).len()/5000);f((pos(o.my_dart())-b).len()/5000);
        for(int i:{k,o.seat}){
            Vec q=pos(o.p[i]);
            double reach=std::min(2800.,dist*0.65);
            for(double m:{-1.,1.}){
                Vec v=q+side*(m*reach);
                int z=terrain(v); f(z==C_PIT || z==C_WALL);
            }
        }
        while(h<DIM)x[h++]=0;
    }
};
// Adaptive, within-match cues. The first four delayed observations describe
// the same starting position. Never count a frame of movement twice.
struct Surf:Wake {
    static constexpr int DIM=184;
    struct Habits {
        double turn=0, speed=0, stop=0, closing=0, lateral=0, clear=0, pressured=0;
        double changes=0, dash=0, release=0, slash=0, distance=0, chase=0, reserve=0;
        double ticks=0;
    } state[MAXP];
    void push(const Obs& o){
        Wake::push(o);
        if(o.t<5)return;
        const Obs& prev=frames[(o.t-1)%13];
        for(int k=0;k<o.n;++k) {
            const Player& p=o.p[k];
            if(k==o.seat || !p.alive || !p.vis || !prev.p[k].vis)continue;
            Habits& z=state[k];
            Vec enemy=pos(p),nearest=pos(frames[(o.t-4)%13].me());
            for(int q=0;q<o.n;q++)if(q!=o.seat&&q!=k&&o.p[q].alive&&o.p[q].vis&&
              (pos(o.p[q])-enemy).sq()<(nearest-enemy).sq())nearest=pos(o.p[q]);
            Vec rel=nearest-enemy;
            double dist=rel.len();
            if(dist>9900)continue;
            const Vec v=vel(p)*.004,old=vel(prev.p[k])*.004;
            const bool free=p.st==S_FREE;
            auto update=[](double& mean,double x){mean+=.014*(x-mean);};
            update(z.ticks,1);
            update(z.distance,sat(dist/8500.));
            update(z.dash,p.st==S_DASH);
            update(z.release,p.st==S_THROW||p.st==S_THROWN);
            update(z.slash,p.st>=S_SLASH&&p.st<=S_KICKED);
            update(z.reserve,o.d[k].st==D_HAND);
            if(!free)continue;
            Vec axis=rel.unit();
            update(z.clear,1.);
            update(z.stop,v.sq()<.12);
            update(z.speed,v.len());
            update(z.turn,(v-old).len());
            update(z.changes,(v-old).sq()>.8);
            update(z.closing,v.dot(axis));
            update(z.lateral,std::abs(v.dot(axis.left())));
            update(z.pressured,dist<4400);
            update(z.chase,dist<4400?v.dot(axis):0.);
        }
    }
    void encode(const GameInfo& info,int t,int k,int flip,float* x)const{
        Wake::encode(info,t,k,flip,x);
        const Obs& o=frames[t%13];const Habits& z=state[k];
        int h=Wake::DIM;
        auto put=[&](double q){if(h<DIM)x[h++]=float(std::clamp(q,-2.,2.));};
        auto ratio=[&](double q,double base,double denom,double scale){put(scale*(q-base*denom)/(.21+denom));};
        put(z.ticks);put(z.clear);
        ratio(z.distance,.6,z.ticks,3); ratio(z.dash,.1,z.ticks,6);
        ratio(z.release,.06,z.ticks,8); ratio(z.slash,.07,z.ticks,8);
        ratio(z.reserve,.64,z.ticks,3);ratio(z.stop,.15,z.clear,4);
        ratio(z.speed,.78,z.clear,4);ratio(z.turn,.4,z.clear,4);
        ratio(z.changes,.18,z.clear,5);ratio(z.closing,.1,z.clear,3);
        ratio(z.lateral,.5,z.clear,4);ratio(z.pressured,.35,z.clear,3);
        ratio(z.chase,0.,z.clear,4);put(o.p[k].kills*.5);
        Vec a=pos(o.me()),b=pos(o.p[k]),axis=(b-a).unit(),side=axis.left()*flip;
        for(int lag:{8,7,6,5,4,3,2,1}) {
            const Obs& d=frames[std::max(0,t-lag)%13];
            Vec v=vel(d.me());
            put(v.dot(axis)/250.);put(v.dot(side)/250.);
            put((pos(d.me())-a+v*double(lag+4)).dot(side)/1750.);
        }
        while(h<DIM)x[h++]=0;
    }
};
// Four dense layers. Each output has its own symmetric weight scale and FP32 bias.
// Row-major bytes run from input to output so the inner products can be vectorized.
struct WakeNet {
    static constexpr int N=184*160+160*128+128*96+96*111;
    alignas(32) float w[N];
    static constexpr float scalebias[]={
6.67377375e-03f,-1.15324415e-01f,7.72619480e-03f,-1.38456613e-01f,8.58942606e-03f,-8.57278556e-02f,9.40604322e-03f,4.04752605e-02f,
1.41406311e-02f,1.22489147e-01f,3.53597337e-03f,5.89270592e-02f,6.65405672e-03f,1.71914279e-01f,9.20359232e-03f,2.51686648e-02f,
2.60239299e-02f,-9.55909863e-02f,6.92132069e-03f,-6.75725415e-02f,1.86761990e-02f,-1.58020496e-01f,2.19741669e-02f,-1.00413568e-01f,
5.43780252e-03f,9.27352682e-02f,7.18683889e-03f,-1.35627482e-02f,1.27925081e-02f,6.20386414e-02f,1.48608945e-02f,-6.88456325e-03f,
1.79140586e-02f,2.23247990e-01f,9.01935808e-03f,2.67988909e-02f,8.84161610e-03f,8.08218718e-02f,6.95665460e-03f,6.14265651e-02f,
1.23613784e-02f,-9.26951542e-02f,7.87929446e-03f,-1.07773244e-02f,7.05801509e-03f,3.51868905e-02f,1.34917665e-02f,2.58337259e-01f,
2.89246887e-02f,1.41463473e-01f,5.22571849e-03f,-1.66227221e-01f,1.74295679e-02f,-1.44676656e-01f,8.60845856e-03f,2.21947372e-01f,
1.77085567e-02f,-1.16109192e-01f,1.57568716e-02f,2.58527309e-01f,9.65623464e-03f,5.21225249e-03f,2.36266907e-02f,1.28385276e-02f,
6.85834233e-03f,-7.90371150e-02f,1.31653789e-02f,5.40127978e-02f,1.39282607e-02f,5.64465187e-02f,8.57523549e-03f,-3.36216390e-02f,
5.50493971e-03f,8.36420059e-03f,1.50063289e-02f,1.91787243e-01f,9.59084369e-03f,5.95862791e-02f,1.06393751e-02f,-1.76705673e-01f,
6.59581367e-03f,-3.76445018e-02f,4.94392915e-03f,-9.03341398e-02f,8.38003494e-03f,-1.08158616e-02f,1.79465637e-02f,-3.00923616e-01f,
6.78695505e-03f,-3.19913006e-03f,9.30325408e-03f,-3.34366746e-02f,1.33932000e-02f,5.41350804e-02f,9.55816824e-03f,-1.09952927e-01f,
5.72192948e-03f,3.45462263e-02f,8.48449208e-03f,1.23706467e-01f,7.14851776e-03f,7.67528340e-02f,1.60780475e-02f,-1.47752948e-02f,
7.80284032e-03f,6.48434609e-02f,1.29488083e-02f,9.60249081e-03f,1.46061955e-02f,-2.43910983e-01f,1.57655776e-02f,-1.22061297e-01f,
7.55151501e-03f,-8.79212990e-02f,5.69801359e-03f,-6.35645166e-02f,1.90737937e-02f,1.88687086e-01f,8.49796832e-03f,-7.69019276e-02f,
6.13381527e-03f,1.13559579e-02f,1.14222821e-02f,3.73505019e-02f,1.24721751e-02f,1.06872395e-01f,6.24928717e-03f,-8.20650905e-02f,
1.87301114e-02f,-3.87532413e-01f,7.82095268e-03f,-1.41840512e-02f,1.58588327e-02f,-2.47895494e-01f,1.11868065e-02f,-4.62767147e-02f,
9.97817889e-03f,2.96926815e-02f,1.81098916e-02f,9.41447914e-02f,1.35588944e-02f,4.22046743e-02f,1.19951423e-02f,-9.69573557e-02f,
8.94021802e-03f,2.74844058e-02f,7.03445030e-03f,-8.87551531e-02f,1.42178461e-02f,1.69552952e-01f,7.40878051e-03f,-3.71956080e-02f,
1.04891267e-02f,-9.76618975e-02f,1.61138885e-02f,-8.17428455e-02f,1.30239753e-02f,1.60248175e-01f,6.84565865e-03f,5.71803153e-02f,
1.07064685e-02f,1.24408260e-01f,9.48770344e-03f,-5.57580553e-02f,7.00341724e-03f,4.14788686e-02f,1.05137387e-02f,3.10945287e-02f,
6.58390718e-03f,1.32314470e-02f,1.04869809e-02f,-8.44799727e-02f,1.93353333e-02f,8.34755003e-02f,1.28575508e-02f,-9.24184695e-02f,
8.47769901e-03f,1.73423514e-02f,3.62537894e-03f,-8.91797990e-02f,1.33381160e-02f,7.27688670e-02f,1.53063340e-02f,1.18630990e-01f,
1.04932887e-02f,2.06731837e-02f,9.42198094e-03f,-4.49153408e-02f,5.29830111e-03f,6.86539486e-02f,1.59241837e-02f,-6.76869154e-02f,
5.07565727e-03f,-2.18882617e-02f,2.20168792e-02f,1.43565416e-01f,8.86422023e-03f,-1.94047228e-01f,1.40659148e-02f,6.89588906e-03f,
9.85001121e-03f,2.58106403e-02f,1.75125040e-02f,-8.53239745e-03f,1.07115395e-02f,-5.92518924e-03f,1.17422007e-02f,-4.01354879e-02f,
2.31478512e-02f,1.12982869e-01f,2.11517438e-02f,-1.16625436e-01f,8.03249329e-03f,5.99143617e-02f,1.49740009e-02f,7.85108358e-02f,
7.60561367e-03f,1.04179099e-01f,1.02240182e-02f,5.66572286e-02f,3.05015426e-02f,6.95711514e-03f,9.55838710e-03f,2.27381829e-02f,
6.31831726e-03f,1.23009920e-01f,6.31231256e-03f,-2.50468366e-02f,8.14154465e-03f,-9.81484875e-02f,1.57807264e-02f,1.78878590e-01f,
1.80475581e-02f,-1.23313732e-01f,1.05570732e-02f,-2.21512206e-02f,1.07943444e-02f,8.16098042e-03f,7.87170511e-03f,1.34878814e-01f,
6.16969494e-03f,4.53147180e-02f,6.41546212e-03f,1.10787481e-01f,9.75244865e-03f,1.64888293e-01f,1.01948893e-02f,-1.18335858e-01f,
2.05112658e-02f,-3.05613670e-02f,9.50101670e-03f,-1.59600880e-02f,9.42508876e-03f,5.27215637e-02f,1.54875582e-02f,-2.27822483e-01f,
9.69720259e-03f,1.74565911e-01f,9.88535676e-03f,-4.68473062e-02f,6.60325494e-03f,1.23725824e-01f,8.06283485e-03f,2.33147070e-02f,
1.80102158e-02f,3.88275087e-02f,4.80948901e-03f,-1.04118489e-01f,4.79573896e-03f,-1.05522051e-02f,7.62915425e-03f,7.82141909e-02f,
1.03755295e-02f,3.58926021e-02f,9.53970663e-03f,1.13766983e-01f,1.59149207e-02f,7.18955547e-02f,7.75954966e-03f,1.79486070e-02f,
7.75159150e-03f,-1.06387623e-01f,5.34959463e-03f,2.88746022e-02f,1.09184692e-02f,-3.98399122e-02f,7.68514583e-03f,1.00102626e-01f,
5.62234502e-03f,3.23377460e-01f,1.25553999e-02f,-9.22537819e-02f,1.82527658e-02f,-2.41196286e-02f,1.02432184e-02f,-1.62873462e-01f,
8.00844003e-03f,7.26246983e-02f,1.52939623e-02f,8.75810236e-02f,1.14589343e-02f,4.42955047e-02f,6.02188008e-03f,1.42422214e-01f,
4.53645783e-03f,-1.11356482e-01f,6.88264286e-03f,-2.02586859e-01f,7.23748002e-03f,5.92208132e-02f,6.82260841e-03f,-6.84905872e-02f,
8.67414288e-03f,1.12624377e-01f,9.03355982e-03f,-5.37690781e-02f,1.63742863e-02f,-8.97060707e-02f,6.50931429e-03f,1.70463473e-02f,
4.75692889e-03f,-1.70554444e-02f,5.30634494e-03f,-5.74123077e-02f,6.64472114e-03f,1.25755236e-01f,7.17853243e-03f,-8.15138072e-02f,
9.76430252e-03f,-6.08738661e-01f,4.73654596e-03f,5.31721823e-02f,5.38612390e-03f,-1.58088803e-01f,8.43839068e-03f,-1.67939007e-01f,
3.96606885e-03f,-2.07124472e-01f,3.86306085e-03f,9.97937918e-02f,6.89219544e-03f,1.46032736e-01f,6.83538336e-03f,-1.65078342e-01f,
9.03658289e-03f,-1.18188106e-01f,3.33458860e-03f,-2.10051313e-01f,9.43292398e-03f,-8.26625824e-02f,4.48290771e-03f,1.22852050e-01f,
8.27971380e-03f,-2.23449454e-01f,1.14163151e-02f,1.13372609e-01f,7.34135415e-03f,-3.96248512e-02f,1.36523945e-02f,2.92952303e-02f,
1.11116469e-02f,2.50161588e-01f,5.32118697e-03f,-2.01944694e-01f,6.62999135e-03f,9.16971639e-02f,6.06417470e-03f,-1.65264141e-02f,
9.65686329e-03f,2.20518447e-02f,1.87089909e-02f,-2.89972872e-01f,7.04427296e-03f,-1.91090927e-01f,5.78737911e-03f,-7.69726485e-02f,
3.48806800e-03f,3.36238667e-02f,3.83883365e-03f,4.66850922e-02f,4.88366978e-03f,3.00307088e-02f,4.49287333e-03f,3.39297540e-02f,
5.86586306e-03f,5.25173768e-02f,5.44774439e-03f,-1.19769955e-02f,7.15335831e-03f,2.05481842e-01f,8.22521653e-03f,-1.84684604e-01f,
5.08768298e-03f,1.63698956e-01f,3.10105737e-03f,1.08435050e-01f,8.34088586e-03f,-2.40975931e-01f,1.36621883e-02f,5.61862625e-02f,
5.49301086e-03f,-9.54452232e-02f,4.94248001e-03f,6.05414696e-02f,6.68512611e-03f,7.63722286e-02f,7.21910782e-03f,3.01669147e-02f,
3.79139744e-03f,-9.89769995e-02f,4.18900978e-03f,1.48848906e-01f,4.40367172e-03f,-2.14357346e-01f,3.00433394e-03f,1.05405143e-02f,
7.98203237e-03f,-1.88568547e-01f,7.64604285e-03f,-1.32203519e-01f,4.53169830e-03f,3.95697877e-02f,7.41866371e-03f,4.05026153e-02f,
4.98526031e-03f,2.80719280e-01f,6.80218823e-03f,-6.11485057e-02f,8.65477696e-03f,1.08071053e-02f,7.73812039e-03f,1.26309901e-01f,
4.41334909e-03f,1.50314212e-01f,4.25220234e-03f,1.23125561e-01f,3.67815210e-03f,2.67041344e-02f,7.83941615e-03f,-2.35962451e-01f,
4.35168622e-03f,-1.23052262e-01f,1.05779171e-02f,4.49451283e-02f,6.53103366e-03f,1.21226162e-02f,4.93731676e-03f,-1.48301646e-01f,
1.57475360e-02f,-1.85849383e-01f,5.33046620e-03f,-1.18536420e-01f,3.69853061e-03f,3.68837304e-02f,4.64790734e-03f,-5.71655594e-02f,
4.40482562e-03f,7.54640475e-02f,4.34348453e-03f,-1.81828719e-02f,4.34169546e-03f,5.15611805e-02f,5.44457231e-03f,3.56956050e-02f,
5.70972776e-03f,2.86801578e-03f,5.04748384e-03f,6.31007850e-02f,8.90466012e-03f,3.73941511e-02f,3.16611445e-03f,8.63666758e-02f,
5.44542260e-03f,-6.31966162e-03f,4.53043217e-03f,7.71097001e-03f,7.03816442e-03f,1.39711071e-02f,4.77180630e-03f,9.06180739e-02f,
5.93191246e-03f,-3.96276340e-02f,1.15423091e-02f,-2.68534899e-01f,6.77336426e-03f,-1.07762799e-01f,4.61724866e-03f,5.86423501e-02f,
4.22097277e-03f,-8.72743353e-02f,3.92800849e-03f,4.68434155e-01f,3.57777881e-03f,-4.39040661e-02f,4.20235051e-03f,-1.93403691e-01f,
4.56500007e-03f,-2.64359534e-01f,4.49138740e-03f,-5.34853600e-02f,4.28718282e-03f,1.45598039e-01f,6.65307324e-03f,-1.50437862e-01f,
5.52959647e-03f,-1.20536998e-01f,3.24691506e-03f,1.92629188e-01f,4.83475346e-03f,1.81935042e-01f,3.53046274e-03f,1.74412459e-01f,
5.10840723e-03f,3.74197848e-02f,8.08268320e-03f,-1.07053027e-01f,4.69325203e-03f,-1.07638882e-02f,5.01357205e-03f,-6.29091412e-02f,
4.53127036e-03f,1.67239070e-01f,6.87510846e-03f,-1.38152167e-01f,5.26158372e-03f,5.47993295e-02f,2.11449955e-02f,-1.30301803e-01f,
8.82775802e-03f,-4.25902903e-02f,9.69562214e-03f,-1.61203995e-01f,4.64079389e-03f,1.20949507e-01f,4.30967007e-03f,2.32543916e-01f,
5.44981100e-03f,-2.24381331e-02f,5.04205935e-03f,-8.32384378e-02f,4.54224134e-03f,2.11775512e-01f,4.37024888e-03f,-5.61420694e-02f,
3.70375626e-03f,5.14666624e-02f,5.89445187e-03f,2.10072294e-01f,1.28721353e-02f,2.09639054e-02f,5.99669898e-03f,-2.30651628e-02f,
4.40304913e-03f,-7.12649375e-02f,6.47703512e-03f,1.76273838e-01f,7.47939385e-03f,1.24943413e-01f,6.75950386e-03f,1.47945341e-02f,
3.77131300e-03f,2.88569063e-01f,5.26858540e-03f,1.88360795e-01f,7.52056343e-03f,-5.11104502e-02f,4.67005419e-03f,2.85508260e-02f,
4.63794265e-03f,7.46763200e-02f,1.48756364e-02f,-1.11227162e-01f,5.43008884e-03f,5.87954000e-02f,3.73693579e-03f,-9.74212661e-02f,
6.09016884e-03f,4.19038199e-02f,3.95375164e-03f,4.00889069e-02f,4.03174479e-03f,3.96100491e-01f,4.40380070e-03f,-1.04593672e-02f,
5.27396891e-03f,-6.07443810e-01f,4.11337288e-03f,-1.25367567e-01f,4.00560629e-03f,2.17691772e-02f,4.71007125e-03f,-2.27495935e-02f,
1.11312121e-02f,3.97728592e-01f,3.11303535e-03f,1.31826147e-01f,5.25029888e-03f,-1.19687214e-01f,4.66318149e-03f,1.76559389e-01f,
1.27849234e-02f,7.82173723e-02f,3.28503922e-03f,2.08539646e-02f,1.20757828e-02f,4.61359888e-01f,3.14081693e-03f,1.10978812e-01f,
3.50528676e-03f,-7.28372252e-03f,3.99889052e-03f,3.89933847e-02f,3.09500122e-03f,2.21792623e-01f,2.99784704e-03f,1.16068706e-01f,
3.09151039e-03f,-1.86837018e-01f,7.10274652e-03f,-5.63084381e-04f,7.99978618e-03f,-1.94003820e-01f,3.84327048e-03f,2.64080614e-01f,
4.15038504e-03f,1.20883495e-01f,3.93628282e-03f,-6.44101650e-02f,3.30301817e-03f,3.06868285e-01f,5.86668542e-03f,-2.86988746e-02f,
4.39157058e-03f,-1.98369637e-01f,5.14133787e-03f,-1.80130675e-01f,4.11066599e-03f,-2.42623985e-02f,3.43370368e-03f,2.77802031e-02f,
4.89242282e-03f,-2.97041889e-02f,5.40444301e-03f,-1.50382608e-01f,5.57966065e-03f,2.21162945e-01f,6.54923357e-03f,1.12885825e-01f,
7.37383729e-03f,-3.70650329e-02f,4.46541095e-03f,-3.61530893e-02f,4.38066619e-03f,7.76692256e-02f,7.18438765e-03f,1.60363689e-01f,
7.26866815e-03f,2.07223877e-01f,3.29434639e-03f,1.71854585e-01f,4.96506086e-03f,-3.59907359e-01f,5.81086287e-03f,7.52237439e-02f,
7.41113396e-03f,-2.62994289e-01f,5.51291509e-03f,-3.19893956e-01f,1.71729922e-02f,-3.50000560e-01f,3.67573393e-03f,3.16265464e-01f,
4.83877538e-03f,-1.88000947e-01f,6.86324853e-03f,5.50909601e-02f,4.84234374e-03f,-2.35245705e-01f,5.48164733e-03f,1.73005670e-01f,
1.27397925e-02f,-1.22445814e-01f,4.72290954e-03f,-1.10450298e-01f,4.05435357e-03f,2.67148852e-01f,4.57834406e-03f,-8.31204653e-02f,
3.79137811e-03f,6.08956814e-02f,3.53054050e-03f,1.83530018e-01f,4.11303807e-03f,2.28138015e-01f,4.95516928e-03f,1.00985896e-02f,
4.02597664e-03f,-1.53106391e-01f,5.33932960e-03f,-1.29036620e-01f,4.10870695e-03f,2.33174935e-01f,4.46286146e-03f,5.76921692e-03f,
4.30777250e-03f,8.91781002e-02f,5.75475767e-03f,6.47505652e-03f,5.46914898e-03f,-2.88179606e-01f,5.59151964e-03f,-6.45506456e-02f,
4.32288926e-03f,-1.64453149e-01f,4.46038926e-03f,2.01311409e-01f,7.55116018e-03f,-9.76398289e-02f,4.77509713e-03f,-5.64021477e-03f,
9.26016457e-03f,-3.80298674e-01f,6.22072490e-03f,-3.10829422e-03f,6.54785847e-03f,1.65736042e-02f,5.05329855e-03f,4.64915156e-01f,
4.12748009e-03f,2.16793150e-01f,5.96814416e-03f,-9.67626274e-02f,5.41062094e-03f,-9.61451605e-03f,4.28252155e-03f,-2.35668972e-01f,
5.02686622e-03f,-2.21303940e-01f,4.66864184e-03f,3.93909365e-02f,6.78498950e-03f,2.54505187e-01f,4.63645766e-03f,-1.44665644e-01f,
7.88639579e-03f,-1.66102111e-01f,4.25407477e-03f,1.52559191e-01f,3.79140885e-03f,3.42418812e-02f,4.36355453e-03f,-1.83936328e-01f,
3.41011561e-03f,1.20746195e-01f,4.21832455e-03f,-9.06841531e-02f,3.83129134e-03f,1.10040605e-01f,4.91942884e-03f,2.59039968e-01f,
3.55588645e-03f,-2.18835875e-01f,4.18705866e-03f,2.73838222e-01f,2.53270217e-03f,3.80293518e-01f,6.31990936e-03f,1.53258130e-01f,
1.91407080e-03f,2.25769877e-01f,2.20231479e-03f,1.98373059e-03f,1.75212172e-03f,2.10834578e-01f,1.36196264e-03f,-1.50950756e-02f,
1.22470153e-03f,1.62100241e-01f,1.20334199e-03f,-8.33294727e-03f,1.22942566e-03f,1.03306279e-01f,1.48122374e-03f,-1.20241065e-02f,
2.50313967e-03f,1.28889591e-01f,2.38720560e-03f,1.18590571e-01f,2.29390943e-03f,1.20910563e-01f,1.46992947e-03f,9.27601233e-02f,
1.66983611e-03f,9.40196812e-02f,1.29073334e-03f,5.46416566e-02f,9.72192385e-04f,5.06577417e-02f,1.30773359e-03f,1.86854564e-02f,
1.91421248e-03f,-9.70752910e-02f,2.99177691e-03f,2.61069059e-01f,2.46325415e-03f,-1.10447466e-01f,2.09926348e-03f,2.56856769e-01f,
2.47600302e-03f,-1.73191369e-01f,2.30625668e-03f,1.67945772e-01f,1.72972737e-03f,-1.74941555e-01f,2.01057922e-03f,8.86795074e-02f,
2.65500927e-03f,-8.47831443e-02f,2.82113790e-03f,-4.11799178e-02f,2.28934595e-03f,-2.37100825e-01f,4.68132226e-03f,-1.64827049e-01f,
2.25836900e-03f,-5.12690961e-01f,4.46141744e-03f,-1.89820349e-01f,1.46493793e-03f,-4.21953380e-01f,3.20391404e-03f,-1.55348152e-01f,
1.85582705e-03f,-6.77279430e-03f,2.99453386e-03f,-2.09175050e-01f,1.58592744e-03f,-2.66456679e-02f,2.02579750e-03f,-2.28228703e-01f,
1.45136681e-03f,-5.87232932e-02f,3.00883967e-03f,-1.97097421e-01f,1.30309782e-03f,-7.15316758e-02f,2.51052831e-03f,-1.62475362e-01f,
1.94284588e-03f,-1.82380248e-02f,2.00123480e-03f,1.04415007e-02f,1.65240699e-03f,-6.72228914e-03f,1.39593077e-03f,-3.29564442e-03f,
1.25783531e-03f,-1.43472869e-02f,1.07357325e-03f,-1.08740004e-02f,1.33660610e-03f,-2.20725033e-02f,9.99928801e-04f,-1.68817602e-02f,
1.05740139e-02f,-3.16777527e-01f,9.27171484e-03f,1.34475350e-01f,1.26921069e-02f,-3.76381993e-01f,1.19894566e-02f,-2.85292357e-01f,
1.09256208e-02f,-2.13052601e-01f,9.18925460e-03f,6.22484982e-01f,1.28301606e-02f,-4.24635559e-02f,1.36795426e-02f,2.90569901e-01f,
1.77144296e-02f,-2.71712124e-01f,1.04331709e-02f,-3.11350882e-01f,7.63439387e-03f,4.00301099e-01f,1.38753206e-02f,-5.74472547e-01f,
1.50559191e-02f,-3.82990599e-01f,1.71390250e-02f,-3.64737302e-01f,1.90792158e-02f,-2.27583155e-01f,2.06494350e-02f,-9.82355773e-02f,
1.93072092e-02f,-1.15537383e-01f,1.82183292e-02f,-2.04452321e-01f,1.72276665e-02f,-7.62494057e-02f,1.74422991e-02f,-1.72294438e-01f,
1.91760175e-02f,-2.22125262e-01f,1.54073592e-02f,-1.92458212e-01f,1.17355576e-02f,-2.74782211e-01f,1.06519144e-02f,-4.23007727e-01f,
1.00917704e-02f,-1.69953734e-01f,1.04617663e-02f,-4.22323793e-02f,1.04479296e-02f,-1.37825996e-01f,1.10434880e-02f,-8.39595497e-02f,
1.18085565e-02f,1.10123836e-01f,1.15939025e-02f,8.52284878e-02f,1.09776473e-02f,-7.36878514e-02f,1.13018258e-02f,1.74889117e-02f,
1.14796832e-02f,-3.80186476e-02f,1.13720652e-02f,-1.48159012e-01f,1.00434469e-02f,-1.14271991e-01f,1.01861991e-02f,-1.00003988e-01f,
1.01958681e-02f,-2.08708331e-01f,7.81915523e-03f,-4.77296710e-01f,9.19988751e-03f,-2.47468695e-01f,9.67322197e-03f,-2.60096043e-01f,
8.84820800e-03f,-1.24597013e-01f,7.88773131e-03f,-1.67823151e-01f,1.04062185e-02f,-1.55076429e-01f,1.02658821e-02f,4.85628471e-02f,
1.01713883e-02f,5.57370335e-02f,9.08320211e-03f,-2.38977689e-02f,1.06808031e-02f,-4.72467095e-02f,1.20699964e-02f,3.24834585e-02f,
1.29712187e-02f,-2.05154181e-01f,1.28627773e-02f,-2.73181558e-01f,1.15841730e-02f,-4.35481250e-01f,1.10211764e-02f,-2.41827339e-01f,
9.40354727e-03f,-1.91181511e-01f,9.16901417e-03f,-1.06071331e-01f,7.19123939e-03f,-2.23380685e-01f,7.61749735e-03f,-1.46600738e-01f,
8.17179028e-03f,-1.22852670e-02f,8.53061397e-03f,-2.11819544e-01f,8.42367858e-03f,-3.19527328e-01f,1.06421979e-02f,-4.96876597e-01f,
1.04218917e-02f,-3.11438709e-01f,7.79317552e-03f,-8.96669775e-02f,7.54471682e-03f,-1.90067261e-01f,
    };
    WakeNet() {
        static constexpr char data[]=
"vYOug3DTY8SEz4qAfX56jIGhBYaJfUtpdbCFN2VwZYuKagF6ZX9PeIewrYuenHmLUW92isV/mamHBYFvaZkinZmJj2iItYdwTIZYgbGWgS+Ke6mKrH1rfKB2"
"bXVeoeCHcnl+Zl1cepV7eWtphkR4mUtu3H2FlWGBMIOdh14vqoiOcmlrhbjUjH9bAXGZm35ZgoRyhpZ4gwa7TiFmhXaKfXiuY2Keel5oe8F/eYcmiGuNAWOH"
"l4KRZIeigXuQWmkBT29phqp8c3GJ2lt+w0CEjMa+Q4SZk2GTJZqEcaBxjqiBR36JgICLMH1MT0eYj35yiIVyTkmDbmx3zDmNVpHGbomKilpGZiGRf4Zkcok4"
"eG65ZluEfZ9UVVNUem1nbpyDdGqueYBGaq9SeHOBj3KEq3OAdI23e4RUc118mniGhx+obGaHfKVziIFviX6LhYF+fl6adX9/h3d8jIR7h4WJeoh1gntognl5"
"vEx+fl59gXx+g5B+f5x1f0eZd2KGgHqviICJgXqFiYWLbIaeb3V7ZXt6Yop1goSInWmogH9danl8fH13aXtkfYKDgnx7jX+HcV16hXWGbXgvkIB+g4J9hGtv"
"hGr/Rmx/d4CMh3uHfnSDgYp/kX+Bea4tiqR2eYFzimRVhHeEhJB8b2p9e3WJhoWDkYRwnISIgIGBfnuCg2piioOMaH+RiVeTfnqYdH+BoYWEf3Rxf4eBeoNw"
"g395loCNcXqIfYuIcYOJXHiSeIF2lDt1VH5/f1mna4FdloB8X4KShnuAP4aAfnaAa4x8eJdQVId2g091kmp0nn5vg3+Gf5WLhYN+joB2dXyCWoCGlol0iH6I"
"gmJOmGyNeoZxgqWGYX9/B3Vnh1uChJecg39yn/99hoK2foCMjZGNdn+Bl3qUj7p8fYOWU2iLent6iXyBdHhliIR/jHh4Z3h3iVWMcYiHbnd+dUesg5Flf35n"
"fnK6f2CxfIp2YcqEfWdUhH+Bjn1/hGJ5e4yCgIOFf2+aU1V7inirVKNjfpKKlXeOY4VyjmiYfZGDcZWHgoCAinZ3hod2eYRuRNd7mG97gaV8f4mFgXWDdnt3"
"g4NFdImDe52BiIF6g4J6nX9/gYOTfQZ/gYWwg42AZIx0f4iJf4h2i46BivuChH9wgXp/g4OGg4iFg4qAf45+i356fXiCgIKFgn+NgX2Bf3R9gYB7Y3twf3+A"
"hIF/i39/iYhvhoKlf3aGgX9zg359eoGBfYeNfpF/eHyAj36BhIOAiXxkeIaHgXiFfIWFb22GeoyAhH90poJojn4ziIqAjHaArJB+fYelqpaFfZ6NgYd8hHaJ"
"dISagm6GvIN6Z5ZRfHx7eIWAYZl0foyKeYSAUYpZe4lwZoB9goJ4j4peAa6JgnqDh1aKZLaKgJZ6gXVPqINwdYyBe4JvenV6V4CBfI19jGl+iZEwgomEiZdy"
"iXKYf314m3uAeHt5X5q0nHtrcW54in2ItnqAeJCBh2pQgmN7hX2BlXmCkoqBaol6gH1+hEN1gX6AmoF+fXl4hH2phYR/hIuBAXx9fquAiIRvfGuBko2DhXGM"
"foR//3mDfHWCgniKgYuCgH+DgoCFi3+Dfn99fIGKg32AgI94gYR+aoWDgXpSgGuAdniBfoWMgYF8iX5/gqiDco18gnGFgXxth4R/gId8hIeEdIOKlo17eH+E"
"g2x+foh/e4R2hIV+aYh8f4OEf3BvooWodkWJrIJ7koLBeLSJf4uQUoqViYh6mYh7hIR4f4icgEi6f4R0fbyQiUN9hopPvpV/j4GKmHwpjY+HTG2dhHd9rJh/"
"eWxvjoJ3lIV9foR4eos0eoCLlmGEg3icj45qe2p5d3h1hHKEknqFe3yMrYJ5fGeZhZZkunh7eYN/hWqRk3N+hc2Rh4JxdnKHlpImOoAxT4J/loGJe6FskY6b"
"hYx/w36KoGd7aYCFaml5RIZqikSLdGh7hr6FgIB7dX1sroFLQk16fW59ZXlbbILsrGSQdoV0gXmEbICFmJV+mId8hXGLgXx+gKGGkHaBgKJ8loN/lZx7g3iN"
"f5l6iKyEfHube4Z9fYt8g4GJcoSAb4iEeIJ3YnqWfIKNhn9zhXuellhIf4agfYqRgYqjkWegrVl/2GSLfJiMa12IoXuMfIF7bnmEgVuHgHiCe45zfniIgnxL"
"gZaPhH6dfIZ5iot+h4qBo6d5koSOnIWAgZp7fI2Dn4yFgYyGhrV7k3SIipGAdoCKaIGIkZV1gIdvh36Ma4F+iFiMeIF0h4OBemS2hJWEhIuRhqGCgISAioSJ"
"gHtlgoOHeHByeI2BfYOEjHWAe3RElYN2m3KCfIGOg2uNZlZ5enyOmIJ9bnR4g1F+jpD3lG+mcJ5jjnhmfXaEAW2MoLxxi6yfjXJ3THqueXsBdZiGd/+Oi5q9"
"Yf+WeoDQf4aObKSSW3qpeQ7gn31bX4+Yg2h9poh5ZkiQcWV6MaSZmYmmfnG/wXwBAddSkYBTrm/giZaO3IJYhImicYZzXYWkbZZwpYFrZwEOgahjcbSbhHdn"
"S6Bvaf86QgGBkp6Bi7UDgpF+iIyRQ6MBino4l5GIPmpMXHpmkpF8pXl/fhGAintVZm2Rloh+g3qAaIKKh2+EhItsXIqVZJGcdv+Hk4m2iqSciVmCfodxzZax"
"FUx8635veph0gnhwejN7iYqKAX4YcpQ+vq+CbXB/dXVoqJmRmoP/fJB0hoyFkpGDY3J+iC1td4KJZnuNckiognqae4B5fpRkfEFCqp6LeX2LQY2HpLh0oXmM"
"imdNcZN5rqOmcm1/an+Jfm5ffIZ9fK14eYZjhYeCknCNjXuEeEF8joKBemGHgF9eqZeJapBUjKmGgniXh3VefHiNkXdpZJxzhIBzg3eBeXxvdYeCknd5fo6M"
"XomFjEGUhXWAW4aCgYp1hJuIaouPhHWAhYuVf4SQgoaahoBvimuGgIeOdHKChol1hX19loJ/cnJ9mIuDj3uAgZZvfoOjgYu3lnaJbYhPXoiOci2yk4qLlHxV"
"eIAtjlJEym9Qpmy+eJCLkXfrfI+DjTt2fGu1up5hmWN9MEZpfAGNKZyaxHybeiSEpqpBj3ZJeHN7n2N6pL2DhYR4hJedqHChMJu0coZnh6JngYlcV3OghD2N"
"M4Caa5KRdImek4WcQJB0zXtvbmaPXZWCiJmje4eRe4qCd0Oze7eKhZZsgqCpbnRbl4uHYXp7g2OZhJ1zLMEBvGE+d/9XAZVKeEL/wdV/ou+2ILRzAX1t73B+"
"sY5p/2vfxf9NXJlmfp7/AYq7pf8BuNKBAXMnRqJclAFmiGH/cL7/ecdSfzmGvI9nScZmAY6JbK99fjt3AWZ+gKUBxYrKYAGXyY+OZjdzhQF+ATcttLu3sjow"
"krJairvhaoLBaP+LWgHK0m2jaWO7anGrVf8B/0NbbbR2eZo+AcbIpAFGxXWVgumqhqB3h9R8SIJ3eJ8XASeUmZoMeneIn2iQc+qIn22OEQEzLyaGZRu6gy7P"
"ix6edkkygQGgs7eNqG+DioFippD/cm2xgZVpAXc9txpYgJYBmpOtbJxzlhqjjAFwmGidbUdbgzdyeo+cioGmP/+Sc5uu+JN+/aZsLWRydYThLXtfi7aVV5KL"
"Iq9ZDESAnjtUfK8fR31zqpJMnY2aAcMcel7dSoSIgnv/YEGNjHqjAYdzxqKPbXxQgpCYfZKInXyDdAGAUqyid2JsZnmCfsEBiHxonlSNjFXGlVmbc2R8adh1"
"vEmFIntZkGpZYnlVTGnHXGmLjly1glVWGW9iemFxrXwBhQFhfnBnXGGH0nZJhFyae409eplEVJ6Ge56XjgGHpp1WZnhoTlJSUwHajnqAegE4pwFpg4ed/22Q"
"aGOvj05uspmDkJh7b/OpHLV8mzV1CGydlI589YOJlYuk1nd4/8snJ2+EfaXDGot3UKBal/t7WAEBpZuzesinyn1EhJZehZuqZBqRZ4VgMzv/ZrVM7YWGjaeC"
"hXuJkc1rSHnJkouRxbWNAbuIt0qDF5qIlcw+qmyr44+MngFKRHN+lXuQdIyxxaFXaYQBuIue/52OcRivhWAPbnx3dqiaSDRxlmmTxIm5gHuGcFC8tQG5Yo5h"
"ZiZck4RlbP+Qi3OMjsF9c4zDVl185mKsulaQnGXTKo3/eiNcXOWhfDJ4rLJySnQ2SqBleHRlhZF4XhwB7FLYV59thZl61GyHdI//dCV3q4Cjd+J+iiyxeqNb"
"ggZ4XEO+Adl/gtKRsYZpfz1temxyfnYlrr2+bXKUIoGNd/CYjYIBpXEBahNrXXqWlCjNlzKaedNubntQiXp7lpZ6AV1nvbDT+maSuIMig32MY4tOhHq5IpjY"
"p8/efdXEZobhS+O5F4WpzmCkAS+4gzt3d5p4hJF7EYuOnYt6cqye3YzLg1Z1umBUR8OIgX1CbXLjWVCXPI98Xm6ql4twhWO+R5BiAad9YSJEvQFLR/+hhF50"
"co+F3dYBfGSFivIBkMDRWGm8xI027MaPk2prvAGDX3RxRmBQxW+BcYp6qn5mf31ZvxNr/6KGdo+EV3mDoYqGo4SkiItPZmGkmYE0e4Z4NjtpjZiBXXpef22M"
"lpaeXIWPhITIipt4ioVsdoJtpFxxh258/3OCjoq7m3t+iGiDEIKMfIl3jZJ0rm2DbFN/amWJi2xaknt/s7aVhYxRWIWNk3OXh9ylk6SLUIMugH7ojoWOZq+H"
"sY8nZWKWUreGXY5+WW6Op9lNcoaFj0iDl4N+in96XIWMgHfGgmmAhFF/m3SIglWRMn19tZF8V2iDYJdxRl5qd2RrfYyCcIacfqyCf3urr4CDdog5g1yCr5C8"
"gw9XbGuZfI53hH99eoaZgd2DeYyLeYSdgIKBeW96gOS1t316bWZ2jW2HhYl/dAF9q6mdK35vqFiIpHyE3IaHloRah5wnr4R8mIBzgqIxgWqDfHp6ioaWe4GE"
"gH2Idodyg3aPdYV9eomJdHiYeoZ9h3eEhHmVkX+Ge257dnJnk3hNdk2Mn398dGyIg3uwk5lkc4p7g3CDfXmHiYyDhXuQgJh8mIxxYoJ/gJyAeId2hYSAfXmK"
"ioGAZoNynI+KgoSNeX+ClHx5iIORoHOIiniId2yBdX+Dap2ZlW+NfoKLbHS0dHxyfJCFiYdlg3WRiX6FdFOIt4mBkHp7k357o6ZmhJSTi4eDjpiYeGt8j4CJ"
"lm6Gi4KqeIWzamZMoG5/gIJ1jJ+DX6eDZH+Dj454VIBtmnCGdUyJg6J5dZB9cnJ8emyKgmlZVWB/d5B/nWWFTl93f4lsc5p6VYdXfkdxjn9siLiEW39uaYeJ"
"OIyiSX9yiHaRjYVah4N5hF+khWl6Vo6pboKIgG5MU4+ehXN8fnF7gTRqYLJtW3KFdGJ2cpd8doKoiH2Sb5OxiYaLd3yBh5lqZZCEiXiGeW+JnaZqt8NWeIen"
"lmZdfYN4g1mMhDBqe9BocnGmj4ZwZHlHhm94gYakaXhZT6egf2V+JX22ZMxoX46iZ3dph5Ofhn2FdI1pd3Kdfg+AfZ1ygpNYbGNqm4dwrYibgn5tWG1ukXZx"
"h0+Zg9R1hHWkYousg2iKb2yUek5RnXxriZh2iXlvdnmPfIyAk3mEg21xW5d+WHeNgIxpaX2VhXl6hYhYc1xbbHJ5kIOotLOLi39xg3yJkYRGcncwb3x0WIKI"
"iYeTgoOHZn16d5RwjYGLh4p4c32LkItVtnZhhIR8e4GGe4uDfX6Nk4WNiYaGiIWWc411j65ucHOHcqOAnZd8i3GNaYSMiV+Oc4hEh4SBjqaQa2Jji4J+YH6N"
"TIx9ZHWnZZp8eYB8UlyBcXZ4gJJZn0J/joF8doJ7Yoh7c3o3Z3g/iXZpY4h8kINzb3GuqHB+gHZdaYiQj3uZW3+DgJh9g3GMnkyHiI1+f5Jxe497ksWEenWX"
"ZpaGfo58p5Bej1aRfgGFhJ+OfnSEg49skZKDl3J2k22HkIKhfXt5fpStepxdi6lzgHqObgFBlGmJbZzAk597X5h2e6F6eYWje4iBYYKFf4mDf3N/goF7fX57"
"enmmgXuAgoGAe4Z/koF/kHKBhH+LfZJ/hmtygYuEiHl/gX6Fi6V9dYJ0c5WAhoKfh359e3aCgnxye3eKh4SaY42Ge35/dn+HgqyMeoKEhH59fWxudn98eX2I"
"gHmAeGaFfoqIcnFzc3V8eYCBW3+LioN/eo+DhoKLiJVWgG2Ae393foaBcXp9e4V7f5F6h3pmfpNyi356gIKEiYJ5god9fIGCb4CAkICKgIGLhoaGgoF6gHuC"
"W2ybfotqe4Frf42IfHmHfYd8foCGfn6KgIWBZ4SAfnl+i355fX97koh9lYl+h32BfYiBvYCblYCKYYOCgIJ4LXeBh4d2h4FrhX51fYNPgISFgIB8gYF6gK6D"
"flqBaouKhnuBgn18zXl/gICBfoOEdImCf3+Bf4B8gXeSiYSHd22Bjn+FZnyGgI2Hg4GEjIeDfoKCcoOEgXl/e3qDd4CAeYptjnx/n3V6gH2Ij3aCf3hGhH6J"
"iX+IkoBygQGRgH56f6KAfX2BdIqCe3R+e4mBgIGofVyAn4aKnHOLhGx3h1unf3J9kHWDdod8e39yU3yBam6DeH+LhX6qf41sf4tri26Hf4WMdz12d32LfHCD"
"eIh8im9/ho2Ae4GAgHp7potzgnV/foeGaYF+enx9h35+f4OKfn1/gY+JiHp9gYyCfoSCdod+g4F/h3N/dnKOgH+BgZB/gHCDf4h9dIGriYKDhnuEf3aCeX6c"
"fYKWe4WGd39/ZodNi3xmfHqFfICGhH9IhYB/fHp+gHpygI6Cg/+BhYCMfIGAgYmBeHmFkYF4f4V8bn98fXGpe3V/gId8fn+AnH5/foN9gHiYOWb/dFHPj4Cc"
"iHqYb0KAb3tffX+N/3mAgoWRfHy8cI9th7uQjX2Besn/f8RcC3P/ckZfbIN8koXBi3iZdVL/g2yHI5R5qFlmWX6EknKbg1GXZCt0cFpxcEqbAVcBRoO5AYl1"
"qmhSxiSBY35jfV6QrKAvhXlQdZQ+eHxLaqmOiQGGjT6HvX9WfJGCaZRl8Ld3hG6BkHoBmjiOeniVq319hXNseIoffJp9h4F+YUyDd4dgdJd+gY17fUiJjYaH"
"fXJNeXx5T36BgXOCiIV8h4qCk4qDfoR8iYNkU3xkioJ9aX5+gIN5g3dihXeJZZOEiH98gYF+hnuFf56njIVxa56AZ392eYiBdn6AenR3g26DgGpgd3+AhQFm"
"d3Z/j4OId3+Bn312gFaGn45/hIOHZYOijXeRgZmFg2dxZ3t4hoaEbo55f4V4QIp1e9UBfXGDfYKAi417dYuDhIR4g4d9foB7foWIknGCaoB7YYKAeop8e5GH"
"hIF7fX6BcHZ3bneGhWuBgX99iIBzgYp0hoKBgICHfIqEg4h+fHx9pX2AeXeGhnWDg4GCgIiCgX99gHaUgXBnbJGCh32JmXmDiISDgISDg31+dn97tIh+f3p9"
"i31+d32DfX5tgoKTi4mXfZZ9gn6Denh+f1Vrc368eoFwf4J9g2+Efohxj3mHhAGIgn6GcYV9fmNpf3+Bh5d2gXtwg3yIdX2DeYF5e3hlfHJ1cYSLf3R+eH2B"
"iHCTgX2Fk4CEdYB3eIF8fX+BhpWMf3x3mH14gnl6kHl7dYGAdHl8iYF+fWh4foWEj3p7mH2DgXqJhXaZj3t/hXJ8f4Z9hIpkf6SBh4J3h3+HgJZ/mHxHcYJ1"
"h39+Z3NXbISDcoWC0Gt9f4BVjVxsgVmBhs5zgn94eXpQfICTb4ODh5OEiIGHi3+Chn9jfHt8gH+RaoJrkXiEe4KJgoCKgIR1fYuAf4B1gYR+eHV/eYmFfo+1"
"hH93g6CKmX+FfnmAgHt/gnKKgHmCknNpiXqBf5Z6gGWBhn2CyoF+/3+KgYCUh4WQhIGUd4aMiXmLhFZ4eZCznouNjnyAaoF/fX2A3G2Jh3qEAcp2h4SEjI+A"
"jnmKg3+Oi4J+hJh/AZWBj3J/dYWHZ22BcHl/d355mn2YdHyEg2p/dY5/fIOBd4CCcYJznouWdYxzgnpzf3l+eoiFfYSR6XyDa3AsfKqCdXd0hox9gX99doKA"
"fnOBiJh7hIiai31Sd4d/jGGEYJR7cH2BbYd+en54do99g1x4ioOZhHdYsnt5gsGShpi0mzyJds5pdXN+e3WKh3B9gKmck5WUlHl9goN/f4aMhWV+eXtsgXR7"
"gElgfpCJgXqCm1d8gX1yjJ6BgW91pXxofWN7eYJ/cY5rbZOP/3p8j4l+c4Scin19ZXN8g3CEoIN8gn93oH+JfoR5hHuHgYB8cZh2gId7dJSLYnuCfYF8gnCC"
"d4iBzat8TnB+hIt+gpKAh4t8bYSQSHlufGedgHWEeYFTiIG1/3cBi4iCWImFgIGaiIiKjXqGfjWBfoCFfoawgIF5Zn+Ljn9mgIB4dYGKeYaYgHSGd36bb3Zv"
"hHiBkoCIfYZ5gXWYhZeBd6ZufWh7eYqCfIWAjOzng4KQcXSCmoCGeXOGhIeCfX5xanl/h412dYCDdph3fF6IiX2QiYWNeHyUfIGXlYVyeoKFn32Cb5KIeYmB"
"d2ZXi214YnSAiYV5eXZwloZ3gIqGgVq2i319e5F2lHR5gH05fYeAfIF2lnqHj5x9kX6JdYqCZH1+f7Bwc4B7goh8bFKkS4uAg31/doCFhoF4gWyFgpGDfYig"
"fYqIdnGDgX+j0H6Ab3+Qh2aAhIZkhYaDgIFzgX6BgYF2YZpme3+bgJGEX4N+c3hmgHx/lX+Nk6B9dIODl3h7hayAiXmdgoGJnpSelmyGf4NkfGZ+hGNflINx"
"eYB0mHt7fGGQgIKCgHyDe4aGgIB3bYR2fZCJgY2BfWyAgXmGg4uNgnmCf4F+fHV+hX55g4OSgHqAgnuAi3aWmYOBe4WAh4B/fIR/d4KDfo2GhHB4dX5pfnt2"
"eX56g4B+gXh/iYCAW12IfYyCkHB4g36EgXprAYuCgXmBmuWBgpR9fYN5fpKGcH5/inl7fXmUoXijgn9mZ3yEiGiBiXmAdoN5c455gH1+eph1h4N5epN9gYCD"
"fnqMeJB/fIGSeYWLh4F1eYGGa3J/hXmBgnqGlX9/dX51gH5hgYB0foGBe355eH1/gnSEenChhI6HfYJxgH6HiWSHbX6DiH5mh4iAf5aFj4mDeYJ6iYB/g4d2"
"d3d/h314hICFfop+hpFteYF+cIWSdX6DiHmFdniBeo+Hjohwe3h/e3GBh4Z9aIlxgoWBgYJ2iHyAdneeeIR/gYWUf3yEfoJ/cn6BhHZ/en2QmHp/fISAiH6C"
"d4KDgnyJkJWAdnyOf4N9goGAhIGHfHhvhIqHf3t3fI95eIKCeHR9gH1/gYOCgGx/foKKhIV+gH+Ef4GAf36He4Z/fYh8en95eoB/e4SBgH6Oe4CUiYyAeYJK"
"mr6DiXKEgneHf36KbXt4hHt1hmxwen2GhIqFhXp/gH+Fl3R9hHaPcYSIhYeCa4J/f32FgX19gnuIgYl+hH58f499gndwgXp+fIJ+fH+XgX1zgoWGfXp6gYOF"
"h3uCeoSAgYF9hYKGhHeAeoGDfWp9god5jYSTg399goh9foGHkHyAgYKDf3SBfIB6gICBf3yAepF8f39+eYaAhneDe4eDf4CRgG+IgIF7f4OCmIx5fnqDfICH"
"emd6i3xyh42Ai396iYSBen16kop8k4yJglKAfI52hIF2gIeKkYelc5ueiXiNY2B2k3J7e4eCboR3coCKS4qHin4/e32Ein85gXF5hYSIa3KIfJavqpdwYoVl"
"doNyeGh3aIaSd4l1gYKGf4F2hl15koRyiYGGdm14Wp5yc2KMgnl7dV2Lf2puhV2Lf5V4hnl9joCGeZODonJYbnp6i31+b198d4CPjo2Ke4uDgX5shHaJY2iY"
"f4uMeYCFhIKAmYp5gXZzho+CiqB+mn+FfJJWgIJvoH99hYiCWXh8d7GHbJp6eHp6iZV1bWxNjH5ng3Z9qIh2QIJ4ioiBm4aEX4+TdZeCfYF+fS9/gHx2hI5t"
"g4J+gnqJgZdof4qZlnd4hX6FgoCLgXydeZhul4aSilyEn5B/iX2BgH2KiYSQZ3uHgIljdXGIkI+NfXt3fX6EhIJ6jXqQlHaAhoyGZnmdX5J/gXqIf4h6iI93"
"jGp/e4GBq32BkYGBg4Z3em5whXiCiX1mcnx1eoxwg26OeIuCdXyGhoaGg35+dop+fWaEhH6GkXyQhHp/foSGdoV8YoCQiISPjJeBi3yCjIqGmoxwgHF+eIR/"
"g3+CjoaEZ4+LloFtfoOMeoV8f4eIj3R2gXOGgXyFe3+Oh3GDiIp7dX2Dj1mDgIp8fm+AdX2KgJF6hG+KfnmLgoVrjoB2fW9zfXR2dKV+YaV9dpGAg3SIgoxy"
"0HOHg3GteX93jImbZHaLdIGElIOUgICran11j3hyeYeAeY2QQoBniYaDcHWEdp+HiJyAcZB5XIeAhXyMkGCPhKWFjnqOgZiagpNepE6QflOOo4KOm3+JiHiB"
"a41gbI55hIJ6f3SJp30BH4WJd1l+fMFGhX6IcZaKmWCgPpKIemyAZaOm05pfbnN9kWyCol1qaV0bb5Rxe35njnp1jYuMxTCL/4RiUWiTcteFAQ4BjGGJb4F+"
"c2+nZ2R+cWuHc4KCgJoZU0eAZmeAAXqLiZbZbVKJeLBuAXWXhmt5c3VtrWd6fKZzhFm/q3hCQJJXdKBveJeMZv12aomNlHh51FFzfp93kAF2Y6qHiHh+noKG"
"e3iUhHmAi6VsXm94k4uKh32CsI9/c3uElXCtgoKCn3mNYnaDVm16kYl9rnxsenbEjHWJjpi+do6Bj4HijH9QnoSDjZFzaJZ+qtOPi3dZkNF7goRpdp1iiIaF"
"po8XeoJ37n+cioFuoWBReodlYpVWao9siI2HfZd8c5GCL3Ou/4V1W2hTgXr1eXJ/lIGZgjuTaZ6TeXhThYVwj4KFnIV9jn99nniBeouQjnp2hWyZhml4kqB4"
"dpWLiHqGe4qRcHx+eXOHY05zhaNjbnaBfYx+YYdzS3aAaXCUdXN9cKOWeHp0e3l1jo9ghpNTd3eGaXCMf4qEcad4i4Z/iXl0sHWIe2N8kneIjqF0po1+e2SI"
"ZqN8jomId3d7gIqOgGmdjGuNio9nlHiQhnxzfZ6Kf4R1b46Gl2x6iUanaGpxkYqGdoOIeo1ziYeHcqOFhX+EkH6IfKFigmhRjJCRe3+Ea4dPHIB4X4WNk7Ky"
"a4ujgWZ8jqqEXYCJo3pwrHuabn17qJ5GilB5iI2UioIBjpCHZY2OcGp9nIOrhzmBX4GLd9qQhnFSiHu2aYmQW06BjYRrjHxKeniNe6J2nm6EZYlDVpxxgXVb"
"fd98mJd5fHOCemNuqWB6O4Z2g4BflU+Lei2skoWKfoN9bpiDjXuHX4GGZIh2n3OfZYaHX31+ZGo7el9idIpzdJmRd42wqouYwXdmfIxljIkBhYifcJp6hF+d"
"eo13RZpmdYaYp4WFRqODalp0iHx/j39ikm6BlGyNhVx+eoR3SpSILnR8rHI/fnl4RIOeAXtQfaWLc455j2R/W3p7fZOKQXt2lJi1fot2j4I0qIRfcWuGgHqp"
"gYJweICThGx/ZX6EZp55g4R3jpaHf3CHgHt9kFJ+eoJ7gXeBV4B3f3KGeY+ThsWHf4Zlh2SDkn2FaX92Xnt7UH91fXiLTX1vp6CCf3hvi5BmiG5SZXeOjoBJ"
"g3yWlWx0m315iG97pIJ7hj6FeY+Ej3eWnIV4iqGDmpJ9iIBndnx8hY50gKyMYkiDhqOLc3yFSX99e3p+eoaqfIdxen59lHWCgoGGZ4aEgHKBgX2Zf396d4+K"
"enGUeIOAgop+gINxhoqhgHN/jYGLT3x/cX15eH92k4t7fXR4iqF9i3OCnI2Ba3+Uf39tbpd1dpiDfn1jjXRUy3yOfo19X3p6g4eIi4d/f32QhHqDgYaBf3J/"
"fH11hnN+fXabgX+BhXZ2b32CfX+CfYNmdn2JgXWCkpqAe4uFh31zeHNrL4ZrfH2LgHV4fnOCfISGbYGTgX+Ef4l6fXx+fIqCiIB6noGPgn+CfYZ+fnyOfnqC"
"VId9f4B/gYGEiH15e3uGfIJ5f351fISGgY6Df3mAhIKEbnujhX2BfHt2dnuJgnx3hIB8gHV/U4OSf32EfHV6gIF/gXx8foZ/dHGBgn+LgnyCboB5goCGgYiD"
"Z3+AhY9+e4F8UoNGgYFleoGJiIaKi3qAgn6CjoCSem2Mh4R0k3p/e316pH+DfJKBh3h/fXuXimd6i4aCdYODjI59h4mLboNqjXR7hnpveJNxgY19cXp+h4aK"
"LJCOcG+GdnuLX4p7bZyGin6AiJNugnqNfXyEd3NsfYCGe319d4NxhI9/ioGCe49/jXx+hoBphIB7eoWTbH6Ib3x/hHaFgoh9gYuBiZCCiIR+fX16n4B3fI+H"
"goBYe5dzjod/c0VkXYeAcIGMgHJ7emWNhnuGdHF8jIePiYFzdJFurYyDa4Vsjo+FfnFrdnd1inFJgIGHhH6wfnl7cYGJb/1xhoFvkHh+cZd5ZpE0l2BrfYBw"
"l4KOc4CCeZaXbZN/gXqbint/eoB7lmFwhX6Nf4Sef46MlmWPf4B2i8G5i3qEcId1mHWVjIWCW215npJzf517fJ9/iW5who2xeWSGYYKCe5l6dWeMl5qHh359"
"fXmFeYp6i3qThnSAhnqDZ3WPWYh9cHyDdIBzhYd5g2V0eHaGo3eYjouFioCEgGlsiHl4gYiAc3F5dIBbfomQWpJ2bnWKepx3hmmFdoR+i3CMhIF1XHuOh2qD"
"fHRXe4Z/fYF2ZoSYmpd+jHuJh5avlphvfXt8dYl+hnuBUJSEZJqMiG+EgpCwhItyfYN+kaZld2F/gn5yXYeVi7SKjIaAkXl5nYF1e4yIj4p9iX+MgYJ5iqeW"
"fnx8g4iAh4WVg4p4hHBzgUN9YqF/eIN6ZXGMkYhvkH+IdHGjfIOAlI2ViHyCfHN/gZqTe3+2jniGfHasgIB1cq2Af4Bvf4aAg3+Deox8g3qAdZttoYR9hopr"
"gm5+bYN+ineDfZ59fVlpqIZ+eX2BUHl+l3lydo2Gea6Gf2yLlICFe42Km4djYox9f46GfJGAfIGJZYiBgml0f4JtgX+FX25+Y4uWdIN/f4R+g4x8hpOIdV93"
"f4ZlgYGAkJSCmBKKfVd+bXt8iUeMe290c5ePiX6IXX14TYJ3h1B4iId/gop1iIZ9gnqIdJOMgX6JeIBjg3h3cXdydoZ6kmkufXeHgoSAcYiLbIGEj4FukGCB"
"kIqDlIGNgH6MeoZyNIKWeH2KgWuEeouAd3OEh4J+fYN3dYJ9g36AhoB9ioOBfn99t2+GiX+FfYOAf4OIfHV/foCDonqDfnyBe32GfWd8gnx/g3+Jf4Z8fYGD"
"fWx/b39+hIGAeoGHgGmDhH+SfZyAgHt7iYWGgYV/g4F0gYGAg4F3fX+FhIKIf36DcnmMjYOBd354gYWKfoWCm3qBd35/iHtzgHmDh31/fISBdXeDfnqIhH6F"
"fX+EfINydXqAfoF/fpGEf4B7fYOCh36BgYeBfX6DhoKDiIF+moN+e3+DhYB8g394ioB/f3x8gX5+kIGGe4J9hn59g36Cg4F9g2x9hYF+gnV8gYByfX6ApoB1"
"fX6CfXl+kYB9hoSAhX2BgXR0ioCBgISAf39/f357fHmCg4GBg4OAg3+Ef3h+eoJ7gH6AfIF3hX2Cg4GAhIGKfoOChIF+jIJrhHqAc31/gYF+gZBmgoB8lXx6"
"iYF9fYR/gISHg4F/jnyHgWiCfIOHe4iBcXZDgn2BcYJ+f31+cG6BhVt+d4SBe4B6hdF2lIeZhoh8iYWRgIyMiY55g22JmHZ/eHmMeoaDeIKAdIt/f32BgoWA"
"gXV/fYB/hoOMgHx2iX5/gHt/goiEeYCfgINtdYF9d1yBc4Z4eX+Df3p7d3mGi4RygHKGf4h9fY56h4KDfoB8eX5/gHmDhX+BgYOBf4F7fH+Be4eIfXl7fYN4"
"Z318f31+g3x/hn6DeX1+fHt8gHx6goGEf3+BhH9+hH+BVoCHgYCEe3+GhoSEh4CVeXd+f359h4CSgYGCgIGIfX+AjICAgoCCfI5+gIF8fXSHfoZ/f35+gHyC"
"gouAbm6Hh32Bg4OFh36DgIF8hH19h4iDf4GCe4Z7hWCGdRa8i4h8fXp+gU2TkIOFlnWCi511fYx+dqcBo32dfHqMdICAhWqShISJbXOUoIR/g5aFmHhqcH+C"
"bIKQlXprfISHXG1lbjuQcXB5fk+TjIQsgYKLXpRoeYOViS95f4d8hnKAYYCFfXJ9hZ+FgleORYyGd2p9mrKQd5OoenuAd2pyfbyjbm+UlIlxm3yHkXmOjnOK"
"jxuWaYRRa3SAmph9g4V7p39we3uAfpXAg4GBjXZofnVqhH6YgIJ8g3tbm32Eem2AjXCQgXV/eXZ9fJGVioB2g4d8i5mAj3+JjHKCmIKHjX96qnvodoB4fHt4"
"jod7d5qMgouMUX9/jYl3Z5CBi3x2hVyHgodsfn1lfo5+hqCChXskjnmDiIt3e3aBdH1wf4Kcgm+heoN8gZCGdZ+HgoSOeXdkoIF9dH6HeoyQeHR/d5BycHyF"
"eX9+e3yAgHiAbnZxf36DlICCfoSJeZKEf4d5hH98epqNf4R5fXp9hH2Bd4SPgZGGgYiEgoZ6gm+Dg4uAg3F/dHlpiYV+f32DiYqBeX2EgkiGfwF/doB0gYps"
"eIGDiIN/emWHcYB+fW98f36CaXB7i5GGfYCKgYCAeH1/mI6Vfn2AiYlze46BhYaEfn+Ii3l8eXV+gIBtj4VyeoWQboSBg4N+d5SDfn+ccX59dnV5g3Z7d4CF"
"jHyBhIV9eYF+eqiLhYCAgYF/bnmffYSDiHZ4loJ/h3qDk4GBg4KBfYiEfGtudoKBgXqJdXuAdIGBf4bpjX50f2F8VYGAhYB+fYSBgowBhYJ9dpOKin+Cdoxy"
"d4qGfYGKioB3c35pfKF9g46Ef3uAgIGHinuJg3OGg3OOgYN8fn1+hHaEVoGHb36NgIF8hJJ9g36CroaIgoVzf354gIKCfoB+f4CDgnZ/g36LiHOAenuBgYJ6"
"kYCBgXuAen5+fYJ7gYKAfoF9c3+HhoWSb4OIgYGPhYh7f4F+g3yR+4SAiHaEg3qCgXh5enp/f4CBbIiRgIaJqHWDiIZ3fXyLioKAgHuAfICMeYCDeXx6hn2J"
"iIqChIuAgoCDfnaMcoWAgYODgoZ2f3SChIuDh3h5fYOCa4OBgpCIeH6Ai3yBgX+EgH9+e3yAgIB/gYGFfYB/gIV8gYN/eoyCfn+Af4lzfYSCh4GBgXp+gHyB"
"f5F/mHt6goF/e358gouAfoCDj7B6gnV+goGHfoB6fH2CgYCBh3Z0foCEhrR7gYCEg4l/jH+Cf319f3+CfoKAeop5doiEhICCfnV+goGBh36AhWKAeX2Bg3+F"
"jYB/f4J1i3p8goV9dXp9gHyGj3mDg4ODgHuCgH+Af3xxgnx/hoOAgX+Ngn5/gYJ+eoSGhIF9fn6Ai4KEhX2AjYCFgIF9gHqHhmKFgoGBe3qBen99eISAgHyD"
"dH51g4GBe4F+f35/jH+AfIV8gHeBe5KXd3+DfoCEhYSAf316goGEf316gIFyf4CDgXyDf4GEhIKAf4SBg3RofYGDhYJ+doN/cnyChH6BgoV9d41ygYKCdIuC"
"f42He3+Ff4h+fnx+doV/gYSDgYGBc3mAfICAfoWDiIGGgYOAhnuBjYaDfYt/dIGBhoB/iYSFfYKBgn+Bg4NyhIWBgH2Er3mBeX2QgI6AgHp4gH+Ef3+Ad4R6"
"gHqHuHV7gYGFgIGQfoeAgHh9hX58g4Jzbm99g4R6ioeFdnuDf4OMfoF+aYCAfX19gYF1gWOFg3iCg4J5foOAcYN+gJSDhYOFf35/j4GGgn6Ge21/gYF2f36B"
"iYx7f4BwgYN+fYN/gH19gXp7f397f4GSgHmAenZ/g5KDjHmGgn9+jYGAgIJ+fYB9huiAgYV8gn2sgINcgXx8eYCEhH97koF9dqiCg4eDeIV9h4d+gHiAgXt/"
"mH+BgoF3eYd/goJwgH6DfIF+iH97eoOEgH6Fg398eoaOfXyFhIB6b358dI57hIFvc313gXt8fYV9fYGCh3uZgIN7hYF/eGN0fIGBgX+EdIGUf4l/gXx7gH+A"
"dX2ChIODgIV/foCGcXF5joODgHyKgoaIenh8i3vhkH5RenWB3H96AX57fX1+gHaEbn1/fX2CgIKAf42CYZV+gYB8kIGFdnh7fH2GdYqChoZ6coF7iIKFfHeD"
"g4hjhoWEeomDWX2RgYh+iIiGgYSNgp2Cf3+BhYxac4uahIKNhI6Cgnt+h4qEgqN/iXmEnoyCnIKCgGiLn4OGgYCLZnaBe2pyf5GAZH6PbH+CbnKAf3uIgHtu"
"jYCJgH2EgYmKbISBg5GHe2V6hX6BfoB1gomNfI9+foB3ioWHcJGIhHZ3c3V9fXWCe4yOc32Vs4GAjnl8fo2ClGaMg451gHuIfIB0kIWIeZeDhXmHfYuCbX12"
"f4JycXh7gHCGaI98cH6BioSBfnmFgYCKf2tGi4h2eZl2ent6gW6ifYGAhIN4gYZuf4GJjIKfg3aGgHCAhIF+k4CHf4aEpIBygXeLmXiHdpGAg4GKnYNxfpd/"
"eYGGc3+BfYh8hYB+gXd/hH96e56AjoGDf3t7f396cmGAeJeIhXZ/fpOEdJZ2i3+AdH98ropwa4KGlnV7a3WBjXSIiX+BdoJ7gIB6fH6Aho57jH18fYd8eoCI"
"hX+RfZWGg4CKeYuLf4F0fH2FfHyFfXaBg36BjYB+e3N7fXxyfn17en9/g4R7foODgnp/f3aLe4B/doV6gX6BfGyMb4GBg35tjoGBgoCChYl/g4V9gYOHhIV9"
"hHaAin6DhICDgYOHg45nfXKBfIh/goCAhHaBeHmFeH6kiI52fX2CfnZ+gXyBcoB2goWBgIV8gX+AeXmefIKFg4J/f4aCgIJ/e4GAh3yCd3l0kIB/enuFgoWK"
"f4KCg4CFg4x/e3qRgoZ9goKBhYSAf3t0gY6Af3+DeoF5f4R9fYGBcX+BfICIf5SBhIV/e4KBf4F/goiDgn9/foOAe41/foR8eX6Ae4mCgH51f4GEjoWIfoJV"
"iKaDg3aKgHqPf4CCeXt7gXmCh259ioWEgoB+hYB/fH+GeId+foKIbX1+gIB8m4R3gYF5f3l/gnJ7hoaGdZaDhYmEhWxgdXOEeH55hKaGhHJzf32KgIaBgl5/"
"hoN7dIR7hn2Gf3uDhoh6hYaBjH95f36AhIWCfgt+fYCFiX1+hYF0foJ4i29qfX6CgYF/i4SEiXp/gIN+hX6CboSEhYZ6gH9/f4pqnICRd4eDf5t7fn57bJZ5"
"h42Mk4N/inaBeX+DcnWFp4F+fnR2fHaAh4d+coGGjYN8hIF8e2Rygnh3hXx5fYB5gXB0e3Z9fHp8lIKFgYd5e4OJf4Rlf3Z6e4OFcn6CfoR/kZyCgH+Ak4SA"
"foOAfYqHiYDCf4F9eo1/gIR8e4KAdpKIdn1/g3Vngn+Ihn99goCYiHxzf4iDc4V6hYaWe32EkJiCU3uMf2Jzf29/eY6WeH2TgHd1mYRlgYV/fHR/gYN6g32D"
"aX6HdX6Lf5h+gH99j3dydIWIhn1ybYaBh3KBiYCHho19gH5yhYOAiYiHkYWEboN/fIGCgod3enuAfoRxi251hYmPhYR5j31/gY1mf5h9f4iFkYCDf4G0e4Kg"
"hHN3g3Z4dn+ObWiJfnhygoWBfoGEgYSOn4KHen91iGOAe3yGgX6Ee4WVhI5tfYJ4gIBxhoWCho+IfICEgIGCfIGAfoJ0d31wf4B7doKIgnx3e3V3gn+SeX+E"
"k4CAf4N/fYCBf4d9dH58gYOUf3yCfH9xgXyDfoZ+hoaGbIOFhYF8lHmJjoCBgImAgpR+f4ODeX2cf4l/hn2KfYJ/inx8gHOBhIJ9hX56eXSJhYmCfn+JfX97"
"kIOAmJGCfX2AnHZuhIuCeoN6iYmCc3KHiYiBhISEd36CiIKri32GhYeDmHaIf4WBfHyEeouAg29/goOGh4aAe31phYdyc3+UioZ2fnqGeW1/g2+Gf32dgX6q"
"hYl+foSAgHZ1hn+Uf2KDiXN9fW9+fY6BQIJ+fX9rfX6Dg5J2aINEg358hneAf4R+eYaAi3JzinOFhXOChnuEg36Af4N5gIONgZ2deYVziIN7bXuWdIx/dYJ9"
"iXRoj3N8g4CmhYZ4iY+Gh4yHfIOCgmt/hpaDin99gH9+hIiJf5SAgXiBf3F+bopTdIVzhoh/aXZ/dIJ9iHqDfIZ6f297e3GNf4N9gn6CeYJ2iX6DgHd3fX95"
"gYKIgo2BgKp7jn17fYZ7e39/m4WJeYmEf4J3gHyAf4CSjYODgYKDXYV/hn6Bent/i4aUgX2GkoN+jYB+g3Z7foCRg3x1hYJxgIWBf3l/rX92dnV8c198an+N"
"iYJmkH+Af5lwf4B8eIGKdYKFgYqBgnCEbIhnfWeFd4Z6gYNuiHyLkn+HmH95gn6QgoOfhG6Af1N/loJ8gYeJgIZxd4V/enx+e4GEh5l5f6KBe32LllajgYeF"
"goh/fX+EcZCJr4l+e3lzfISAc4J1ZHV2iXWCfH92mHiDXZJ6mIOHfnCHiH+UfYF6lXJ3j2CPanp6f36Rh4aOhoqejYt/h4WCi3h6eoCChVB6i4R2gJeBdIF+"
"fXN8fnqEZn6HhZlChIOId3l9jXqOeoJ+dnd9j391f22Bc36AfIR4gXeKc2uBe4h/gnKMgYqAfX58hHmee3+HhW+Pkn95g4KWgoCEfVN+hYSAfIF3h4GEbX+G"
"apGAfoWQdoZ6druPfomIgHx7fP9miod+k3d8iX2FgH92gJaEh3F6dH6BdYCPWneJgYF/f4R7hIKAfnx+hH6Df4OCgYd/fX6Cent/fXJ+goJ3fIKBhIKBgH9x"
"fYCBf4J+gnJ/hH2Bf32BgoB8hYKDe3uDgXaAfoGEeoSBfH+AeIOIcnqBf4RvgYWCgYB8kIGBf4CKfoGMgICKgoOAeoGFf3uEf3x5gHeAgIN5gIB7koiBfIB6"
"hX98hHGCfoF5gIOFgYB1hH6Cfpd/f4B/gnl8fYGAf4CDg4Z9f32AfYCHhX17hn6IgYCEgXaAgXx8gX6HiI6CgIV+f4V7e4GBf4CBgnp3gIB5foGEgYqAe4B/"
"gnqBjX+Eg36AeH6Eh39/fIp+f3SAf4SBgIGOf36BgX1/foJ/g4B+gHiChXx9gH+HhoGBgH9+gX9+f4B/Y4CBg3p9fYOBZYRTfn6Jg3x4fX+Bg3F3eYGCg319"
"nZaHfX1mgX17hX9+joqLiHqFgoGFjlOJgIWDjISDf4eHgYF1jIOWgpRve4CGiXWRVolhgGt6goCub4eKvXCcfX+ae3VseYOMe5dwdoV+gXGKfIOLj3x/mmRm"
"enyAf3R3hn+JhImCm4V+gXR/dXN8gINkrISAiX51Tp90hIWJeoB4g3qFgIGkf61/fHWOSXuNfX9wkJN9YHJCiHiCf26CqXRxj42gu3WDgX2EgX17hoJ/ZnRj"
"e46CenxpgoR5dHqCgXaMg3uAeXmFcY2HflGsjJBzpnyMfY+AZXaCdAZ7Y2+BoYKAeW2DYHJ2jmR8gYZhjoVwfYl7AXOEfIJ9hpByVXqFjHiJTXd8gomJfnkk"
"AYqPfo6Kh26UhoiCdm5ioYWCiIFIlnyZYIBNf3c6fpqEbaR1hXR0k5xLZHB0jXOFij+Bdpd6dK6Qen+HgX6IjYuJg391lGl8cXOCeoRzhXl2fXiMn3WpgZ02"
"eZuGfX98qpCIgXN0cnt0kYZ4hGYql3F2fbCCiHl0h4qDjHaEeYWAgTKViqmVjoN9mKd9fYGMm5x5fYt0lHqLio2BfICFiYF6ZIKFgIVvc2KTpH56mKKFgmF7"
"e3p+VndujJNwn35UhIJ+iHGBk4mdRFR2fniNcIdYfWyNg3WFg3p/eX57mHh/gYGEeIuAkHB9f4aBeX6Fg4GBeZWAloCLiXiSjISGYoeLh3mPf4SCgIGBboJ3"
"QYVaZ316gHp1dot3gXd8a39+gXmSho6ej42Qf5J4gHyHh1SMcoOJdJWEiICEgZB9fH6JhXaAjYWGfX56fYZud5GIfoF2fHx2f3l0cI6EgXtza32DkH53fH2I"
"oGSJf358gW+ChL2MYoN1kYeCgJxye3tlgYSJmF6IbWmOm3ehf16NgHybs4mLolCJlIB1vqKAj3Osf7GHh2uFfaWBXIB+YWV+CmCVj5yGkUqASqOXnZVxoICI"
"pZHKdbV0bnt+7H2NlZSMXlOJjXmThHuOhnH/k7JScVmfmJmAf5ZlgaGgooKekIOOi7KphIS156Rqc2ZkXsJ/qZ58endym5+HRnl1mYaMe1d6gn6BgYaAe4WE"
"ioF3iYB9gHWEiH2Ee4eAdIJ8goSFg35+h4WDg4xzeZN0f4+CfYd5jXt8fX9+gIKBgX2Fg3N1fJN9fYN/fn6HcHyDg3p8iIGCgIGIf4SEfnCHgYd9mH+Rf4CH"
"hIJ1foCEhnx6hIB7gXSKg4CIhHWKhnCBfIx5gHSBgHt+f397jn18lYNzgXt1fn+Ce4GDiZp0gXd8gIaJhX90iHqVhXWBc3p7gG53f36Bc3WEenJ8gnCCgoJ6"
"iY53eYSAi4WBdoeLiXt7foN/eH+DhYl/gYGSi4SKh4CEc32BfHuAgnSMgHl8doeEgYR4gHmBjoOBgX6KhYSEgHSAiX+AfoODfn1/g3WAf4N9fH6IfH1+gHZ5"
"gYODioKIiYJ7iYWGfJ12hniAeYt7n4Z5goiKiWqAgINugISLf3yHfHh8i3WAj4p6fYl/gXeNi3+CeYSVi4RtgoGBhIWCgmN8inyBgZB2dH+MhH+Agn6Hfop7"
"dH59hYKLi39+eIKChH9/i4N/goF1i4VWhoCHf4p6dnZ1g3N6fpx+iHt9g3V0gIR9h4CHhH+GgIF6h4J2gX+Tfnt6fX2EQ3twgXyCeoCCgYJ6joFyeXhwo3yI"
"cYJ6gJOBfH6BgYN9i2uEfHx/gnp+gHp8gWd3fYCFf4Bvg4F+gm5yjY+JfY18foWRhIJ4g2R/iY1hfYSCgIWEfHmDfId9e4F9iIV7h4d3goqOhnFzeUuAiIGE"
"fIp4c35xcoJ+l3qKbZyAgJB4endzgnZydnaDgYl6hn6IgYGCcXuJgId/fnJ4goN8i4+Hcm14o3mGgICCkIF/WYNylI+Sd3uMgIRxhHyDc3x7fWOOhYpvfnuG"
"i4qDhHxlf3+Bf35/l3OCeYBye5B6lX10ho95gYKAinqBgYCCdYaFh5B/f4B9fX58aYSQgoCEhYSEi3+CgX6EgIFtgIKNe4R9fHF8gHx5fYGEiHqGe4p3dXeE"
"gH1+gomJhn92go+GfoV+flGIhoOMe3BxjHx8hIl+dX98foGBc4CHhJ2KgY6UhoB1gXKG5X+Hb3iAh357eZxee3mGjGqCdH57f3qMf3mLeoeFhIVse32Dg4d2"
"l5dxfn6Uf4aAeYt1hoB+f6KAaX92f4CDa4iGfIF6cYB9gHqJeXqAgWqBgHiBiIB/g32CaX6FgISLgoSIc391cWiJf3huw4GGeXl0hI6BbHxyhoWDfXeMe4Z+"
"gnanpXh3hIBue3eFdn+MfYCBf3qAg4RqfH9yfXxveWh/bHGCf4V4fXyAM2eGeHmKiHSXi3yFf3+IfYR/hIKQwn19gYp+gXODfoZ7rXmHf4Bkc2mEgnVbbneB"
"fYiBfXt6gW+HgYZ8e3GBdmiQgIqbhIB5g3CAfoV+gYCIVn+AgYF/aX2SjYWJf4Mxc22ChH99mIdugJeAd35/eoCAg3uJgn58Ynp8gH5zf3CAkoqCfIiJfIZ8"
"fnp+bI2JhIuBhY18iHyNeX6MeYSCfHSbfYl+iZiXkX1/doKjioqAiHyBcXWCfodrhId3ZZWBdpaJcHhzeXxee4x4iXyMfpCgdYKIqYiGe4FodXF0h3+0nHmO"
"Y3+GeYGYfniDiJqkeIJ2fn17hI18gYiVdn6FhoZ5fYCZj2yyRYKFf4SKmH6AfoV2jEqCbnFwfndzcY+CinCAjJaHfYSPh3Rygm5zg3GPgo2Pj3l+foGEe22G"
"hX81cVNug5OCeo5yj4BvWo14g3p4gXllg5F+eYuKjHdymIOKhXt8h3mNlH57e4SAgnJklIp8io6EmHx4gYh+h32DjZmCjYZ/fJ2FiIl6iX6Ga5aRg5uDf4Gh"
"h3JXanJ6d353coKEgX+lb3mAg391dn17gH+PeXNmkYV9dGuCd4R8fn2Dhn+Ac5V6f5F+Z39tVIl0jH9gkON3h5R1f4d0doRNm3NegniQgr9/gXqAhX18eH+B"
"foB9g4B/f356e4aDfoJ+dn+DgYGDgISBgINygX2AeX2EgXt6en6GiYeAeoCCfnmJgoCOhHx7gHKBf32AfoGBgYB7f4J/gYN9fIWCgoSCfYB8gYCCeHh7gX1+"
"foJ/fn+BjH6DgYGDhnyIg4B+fXx6eHd9oYOEgX6DjYOAdYOHfIeCe3l8fX5zfn6CgIGBgHmKfId6g36FhISCe4J/f4F+foKChn+DfoF9gIl/fHt9gYaAgYB+"
"gH99gX+Bd4J7f4aFh3+AgoCChIKEf4KBf4N4fYCAeYJ/goB1foSIgoGDfn+Ae32BgImAhoiEe4R+f4KCfn5+fn6CiX98e4iAgoCBgHWEc3+EfXmFf4B/hn1/"
"i4CBgYF/gIKAf4d6f4SEfH58gHd1lIWChIeCgIJ/g4t8f35+hX9/c4B5kYeGgnqFg32Cgo6igICAg5GJiIqKfH2CgHdugX2LVIN3gG2Gg4mBpYl6gHyRgXmK"
"sX6DgXlxiYuAf416dHuAjYF8e4V6nIOWhY99fHaHfXp2hHCKgpiNYnWFlYGJh3SDfHR0gImKf32NeIKIgICQdIZ/hoSai5puf4KFeYCDe3mEcXx8XH+hhXx0"
"ea6DlJV6f3uDg3dyan6NgHyCiXmKcoFxiWKIcH6Ghnt5coSHgZlrhYFkh4CDg36Afn+Kgox8eYmhe3t4eYR3gXp8XY13mmZ/g32GhVl1gn7HdJBig2qBjI98"
"hoSJX36HhYWEe4WAcoiDgH6SfoKEe4WBfkGFe3Z5d4d0hICBYIB8Vn6FbJ19gISFcnqThYuMFnaHf4SKeXeAtJd/bXiPl3ZZgHNnhYSViXp8hrB0gHmJg4Fi"
"fHJ/b3BRiH6Bgop9gWGIhIB5hYaFbGB/gWiEjIJrgnx7kIN5hoF2QntwhYBqhXCJfHF5eYGEdY1/WoGAtXmKTIF9gYV6b4iUhmyIgoeLiHozh4VogneIbmKj"
"i4Fthn1oanFwd4d+fYd/goV+eXd/fot2fXV8hGd8WouNe3Z8hYVxkZaFgFKfc29zgpKNhYZkbICJe5J8f3VvanaBgYh/ZYiBeXyAYJF9gJKGfH10hId7hHV9"
"gniEg4BwgpSHe4N8hIZ+f3l8bIx0e4OAcoVYh3J+eoKLg4GBd3mEhp1vinKBgYCBgn+CgoJlhX6Ih4F4jXyCgYqCf4l9nYZ/cn51eWd8dXiHgnh3f31xeXaB"
"gYZ2cnh9hX2AdXdqh4h8doqDgIaHfH+RgXlmh4t1iWV+fG+DhH6PdoCAc3yDeoeCgoalZlSIiHCdiHStk3V/MIZ+gW6Jkmlrl3t+KnhsdXN2a1Jwj4iPdYtm"
"lHZjfXt5LZGacXyCZItlbYB+fUSVeXl7fZ99louFWzJ6F36cg3t4oGqQWrOsmYqDiBGIiIuZj3fEe3d/l4Nwd4WEVG2EbnqBpDNYj36Sb3SYy3tanJB3dFJv"
"pJV9rWmFNGiXpHOsi4hQgmGIkHaclLRzlXyjgoV9jnx+fHZ9gHt+hnyAa4KGf4B6fHmDf4J7fo59g3x/foiSgn6Af4BzhH98gYB+fIF+f4KBf4B9hX6BiICG"
"jYWGfoKYgHyDfoKFgWiHgnqEgHl+gXOLcYJ+gnKFgn51hIl/cYGEfXWBioN/f26DeX5+gXOggYJ8enaCiH2BgH6AiYKCen+BgJiChY6Agnt4gIJ8hn9+g3+A"
"hIOSjIWBgIN9iW13eHlxqYGKgHiAfXtyeYOEenydlYZreYR2f4iBgm9+bn56f3+CgYWHc3OCjZSFhHeIl3qKgHaBnmV+lItigYN+h4F/hn6HZZy5hIaFeY13"
"fXqZbIN4hneYyoR4eXNwkZSCioGEa5+Jf4KCiH12gYd1gHtxd3OSkZGggo55eX95inmIc316X2iFgYaBfXSGjpJwhHKKg3VtVpyaaIxugIN5dmqAhGNmhYKI"
"f3qy03KAfo6ChHl1l4CBKoODe320iriBfYOTjIyEh3JyhJOHgI98kX2Dm4mAg3xyh3WLcoWHgJt8kYh+lnh5iXl4g4V8mZC8hYObgn06hZCDhXuIen1tg36C"
"eoZ/mIF+mHt8gYWWd3d3gYScgqtsYX9/gYhbgIaGh4aDn2+BiG18codUfIdzhYODdoB7jFtnioaCenZ+h4aClXxthHp5fIZ8c5OBh3xugmR6h3yEgYd/e4GC"
"iHuSd4GCo4R/iVVueXyFfGRuj3t9hYJ7e4Rnf4J2bHmBcoZ2g3SEfn99a2iHgp+Benhri1qVbnp5k3CQeodwj4p5Yn+OgnijXXiAfoCAikp6fqJ3lYZ2jnRw"
"dKZudnSNfIp6hnSBgpyBkHt5a3eOkXaDdniSg2+FgYIrhYWOh4BymXKAenOFomyReYqGhniflW+AfXmFfnuLdX+cgYF/f4l/boODbpKGen2glH2Cg3yAj3+B"
"dISBgoaCZHGEh3V8hYyCh3t7doSDdICEfzx+fodxh4leiIGEin6JcX6Ci3R3h3uAa3mLfHuCgn9/knyHeoCPkIt5iniNg4xkiIB4fnGFi3xYg390d4OHfXtw"
"iqaIhn2bf2x8fn2neoGDgIuAca6gb2eBRRrBqHxQiIOWNIF4hpl+jH6ApAGHCHioZna0UVB/ZnVQdpd1S2d4fpmOanutcYGBVW5xfaWChixJmGdi/0//fnF2"
"ZidtWXkyspCGa4luMAFUbHpzcKiChHuhXnKah3d4gnZDcXucXXY7d31V/0ZDgmSSJmoBGzn/ZI+GgXt6hqGGjGusMKg6bKF2c2tFgIh/d4uFXcv0/+WLj4I9"
"bKpsfol/g3l/j3mCfn58hYBqUWKEeHN2fCSCeXx3c3hriH2ImH2DfnSKdH6NfX56goNzjGl/gJNykYKEd4h0kIhkjHaDgImKfqR9a4GBjH+Ae4iXfX+BgXGw"
"foKCgGeCjYGHj2d8fX+AdoOBZoqCfXpwhIF6hG1rvpuHIop6g3yMfYaCe5BVcHJ6f3OJgICSd3yBgnV4g3hlrZF/hXV/g3mBfH2Hg4duf3d9f2mFhIaAkYF2"
"hneCjoGJgXuDenaAdoZ/hnGBdYZ8fIyAiXl9g3Z9kIJ2gYKHiot9kYB2eoSRmaOAe3yHdHiIgnBtgX+BhYWDgJKHgoR+YX96fnyPhY6Bd4B1gYx/f3iBe9+H"
"f3+Ud3OAdnyIeI2MeoqEd4iGf3mIdH11cbWHfH6Deoh8hXeEdnt2fX59b23tHYd+gpZ8gIWHhXuQbYCEgICTeYh7fX1+eXuKeYB//4CEgH2CgWGAfYiJfX99"
"ZYWFgIJ+fn11fHuAg3KBfImZgIN4f394rnw8g3+Ag4Z+ioGdgYB/dIGBnXx6gYGEgJiEfYp6jH1+gICHfIN8doKAcX0Bg39venp6g3+Bc3eChoN7g4B9gXeB"
"ioJ+aHeDe4CDfpF0gHd5f4B8f3x/gXqEfHqBgIF7qoV6jndRV5Z9kICCkml4e4NqjXJ+fJRjevmFiXdui3qigoSV54ZyeKiLe3+AaYp3g4eLfVyDf3x8onlv"
"o3d7WJeCr4CJgYgmaDyEd2Vod12EdchBe4eDiVTrVoSHa5p6h4h/dV+KPHJ/f2SQyGGDjrJvYHt5ZZZ1SHGJgXWHb4OCfYh1gEJnam2AZXmOa4GLiXh/gat7"
"fpaRv9u3d3R+gFr/h25kU46OgJaAfF5viYKCaptzmXZvb39khn+Rgn57ZoOAhnB+e3jId2h8lVZuip17dIBWe4V7fVt2Y251j16NdYd8lX92iIBigv9jhH5s"
"fHhcb4WFeHpzt3h9lX5GfWp+aX+QZpaUhnp3hEiHeX12ZCx3cIE0aXZVnMCAi4eCh36CdXSda5F4eot2dlyLf4V6i2lgfW6AiJpF/497hYWIc4+AjHCFfIJ/"
"hYKMeHV9f4+EjoKFe3qDgn+FgIOIhXt+f4KOgY2AVpWAgHt8hoB4jn16fn18iZ2DfX6fcI53gYJ/fHN/hGyEcIRXh3l/hIJ6XpVnhIOAdJtqgoV8gn6KfoZ8"
"hIRrgX+AgIFneIB9fFqRgXyFOoaBeYFogG9/hH9/jHmFjop3iX2GkICtfImLgH6Eg4OBaXWGdJiGfX1+eXx8eIWWin9+cXp6YIKAgIB6ZHx8cWdygX2BhYGC"
"kXJvfIB3bnx6d2eSg36Pg3+DmH94gnt1foBxiICJkYJ/jH9/f32LfYGPnY57b3qEf4SAjXp+jHh9e3WSgYOGgn17c3+Fgo19jYKCgX2Dg3eAg399fX17hYqH"
"eoSAjYKFgn6CgneChYtsdYGFhoSBioGDgH6AgIB6hH9rfY6zgIN+b4qEdnV6fHSEf3x/fpeEfYGEdIaCfn6Gfn+Yf4KAfnSBm4CEgnx/fIMLeId/eYiAf5B8"
"hXt+dYB+fXF9fIh8gXiDfHR8fICGeIR9gM+Cg3yDfnycfIKIg4J/d3mAdIKGf4SBh3Z9fIV+f4CKf0Z9f2dykIGDf4SIfIiPeH6Ag4CCdniGe4KMinaEfX18"
"fpKDhI6AgXyHgoGji4B9g4iCgI6N5IGAfZiIeYJ9eX95n4KFfHt9dH97fEiAZICgeXCMaXeBdXqdhHxv/3+bfJGBfHyImHh8m4l1jHqYgqCRhmCPg2p9gIR5"
"fHx3gILCd4N3f4SVXYmDfXd/eDl/h3R8Qnt1gpF5dmeJeoiHQI1be3l5dmGXgHZ9inhrl4qXeJV6fnyAdXR+Z32LhX97bpREg312h4qQkn93d05sgeB7jH5W"
"hYBwf2yKbpp8nn+ASmx2foRrdYKIjJV1gnqAeH84gEZfeniFgYF9e56lg3+IeoCKcI9XgZp7hIVukH90j6BUdoJ3g32Fgn5rSY45gWmBhH97kJt4k4Z+eYt3"
"gndAjHWAgYWPaHB6HIWAeIZclXZ8dn+LeH+FfYRxapJ6lIN6e3+LeZVzfY14g3mCeIuYe3poYX2LioJ7gpJ/a4GGeHGDfWlZXop7xYGhgY97iWBRgIN/UGyA"
"g5CWd36MgISELIFBZ3dzhnSDe2qnmXeAiYKBiG2FYYCSeouJVZWBlI+cJmiEe4J0fIOIdUGHF5hsfYaJcIKcfYOFcmybdIx7a4dsb5WDhYKTblGCfH1wgJhy"
"f3WBTGl8g31xiHyRdoR8d4N/mX+Be3+FeIx7e4CRmFV5b3d7goV8dn1raWiPlHpvgXp/Pn+VZL9hl4aDgIlmcIB7f3eAcW2Fh3GEhX6Jfy6BXsF8fJt1hmJ0"
"bJ6VgmWJgYR0cUuDhXqImWmXgoxvnxCBgm+Cf3t/fn5WcgGAX4CGmnWCm4WQc3V0dDOVf3hrZoNpg42RhXNPgH6BiIGMfH50knSAeH2AcZOAd4WNhX+ZgJuL"
"moWCfIOYg3N3gp9cdWGKd4KEh3dxVaVkbJNvXX1xb21/gkrNZpl7dYd9fYGAf3tkZVqCaX+Bgpp9lX86jW2TgniNh4hkgXjBmIJshH2QQWlzeYaFioZ5fYNx"
"bJsxd4R/gY1ygHN/cHwshH2Jeox7gIuBWWdtcX1XcHxfYmp9eoJ/h41uOoh5hHl/gmN3ZZtNf3KGhYWVfkCZf356gnuZmop+gaCAmWx9eHl4aoJ4jnGDeZV/"
"V2igf1mEYmt6Y5CTnHRKonJjdlySe3t4i5B4Um1HdSxveoSFe4J9ToJ0hZiLh4aEe2hgxHV9Z3p7jC1QU3heg4OGSHqClGGTcoaGeIOhcHlinXuHWYGAjnyS"
"iYKbb1F1d312AXR+aYl1cnx7hHJyglOHcomCbIZ2c1mRKpCGjH1vpUBSmXl3b4p4dHyVg4Kwc2FjnH5rgHWEj6Fye2icf2hXoVg7djd+e2yfcIuGcox9f4F7"
"fH6IeIt8hHiRhYJ6hYOAjn6IgYt+e3WBf3+Wf4GFdWadf3J5goSBh3t+jYKDe3t7gXl2goSKfYh4jIB9fmmFgXuVjYaBdoCKcYOJgYGDhFp1e4WHhIVzf393"
"eG50b3yBc4CPhH2Ggn2agYOFbnF6dXaEgnSBfX6AgI2AfniHeoZ3bohwZIdnhYGFgX+CgZl9Y3mBiIFyjJ+qi4Z8hnuEeXuDhX+BcYZsa42FbaiQgnh9fwFX"
"gH5+f4CKSHuGjnGDen11lgF4kHBZi4OAmYN0goBvfYhzkYOue4R4AYpuf3x1eYx7g5FZa318l4CAYpGXiIOOeHCFYoGFf4V9eXyBgXJ9foKAlYWdhHyCgHV1"
"b5iBiXtjc4CDkZ6Th3x7iGp7e4BodIZtiYp3gWiNj5F+d2d1j4Z9h5V/bXmDjYqCfoSEhHKLg318ind+gHuEfn9wgIGAgYl7c31+eIp+fYSDgIaAgHaBf4N3"
"h4CBiYJ8bnx/ioKCeqB/hX5/hIB8fYpzhHdreYCXhHSId4N3gYR5qYuBgn+AhImBenGBgn2BgYB3fYeBgYKLYXmFfIGSdHt9g32BiomFg32WcX59d5mBgYKG"
"gYR7jm2Ag4CShIBwhmmBfIF5goSLe3qDgo2KjIJygYKsgXx/f3l4hoKHfH9+YYN8goB+fHx7gHx2gYB+faKHgH+Eg32FeI9+foB5e3SGfYWFfn+HfXl9f3aA"
"g4CKbH+NfXqCgIN/lHZ8f4CGf7uHgXZ8hoZ/gXx8d31/eYF/hHWJhYGAelqBhX2Finh0g4J8gYiCgoR6kYR+iYufgYiEgIJ7fIZ2gIGCg3p4kYR0hXqDfH5w"
"dn2AfYWUgoR9iIV+i3h/gIB+f4SDgoOAf4ODfX9/gn54gn59hn+Df2x3fX99f36AgoOFg31/gX+DhoJ9e4mFgX+Bgoh/gH2Rc4F6g3mDgoaAhXyFgn2BgXqp"
"en94fIGBf39/i36EeIN/f36CfoOAe4KShYB+fpV5hnyBgIOBeX+CgoSAf19shX56gH2Ef356d4CBg3WAfImQgIF/h4R/g358gH6Ef4N/fo2Ff5J7foOAcIF8"
"foGCgn99gn+Agnp/iYV+hHV+iYN1eHqAdoSAfIuAgoF/hH9+ioN+goODhImBi3+HgYCCj3qIfGmGf36BgX14hIB/gICBm399hYOAgIl/fYJ6hHp/gH+RhX2C"
"gXuGmX+Ef4KPe36HgIKDgYGBiH15fH+EiIB9fYCBgZuAgHmCg397fnuAjIR4eXt/gHp7en+GgYWAgICCf4OJeIGBg3yAfYSEgn+Bdn2HgIGCgXqAg3mEgX+D"
"fX56f4CDhIKChHp/hIN+fXuBgoSLgoN+g3p+hHuAfoCEeXyAf4SEiX18en2AfH6EeYmCgYV7hnyMgIB/eX6Df35+iIOHgn9/g4J/f4J9gIB4gYaFgH+Af4aD"
"gISDhoeAeoR+foF0g3qGe4F/hH2Ad3KGeX+GgoN4iIGBen2Ng3mCgX6CinmAgYN/foh+hn1+gn2DeIOEg4ODfYSBhYCEg4pzhoGJh3x7hHx5gH98fnyCdoB9"
"gYKAfoOIg4CCgn6BgomChH6DhHmGhnp7gH1/hYV6g319enR9c36GfYZ/fH2AgHx7eoOBe3eAfH9+fYGDiYaAfn+BfXx/hoiGgYd5gYCBhHeDjIR+in+Ch4KB"
"hIJ5fXd+gX6CgYh/eX58f3iBgnt+gHSEfYSCgX15goV8goF1gId/gHl+fn19fIp9enqEi4J9fIKEfnWAd4B/hX6Ahoh9hnaDfIZ9hYSBgYOBf3h9gH19gn2E"
"gn2CenZ/foV8eHx+en1/gYqCe3+GgIODfYJ8gn99foV6fXt+f3t/h4SKenyCfH9/eoV4gYKHgICAg316hnmBgYOCf3x6fYKBfXuGfX17g3uDgYB9fm6Eg39/"
"gX2Ad4J+g35+fHx7e35+h4J+g3x8fn97goB6gHyAh3d6fYGDe32HhHl9iH+Eg4J5fXh+hX57gIKChHp9f3yChYGIeoKEiIaBfH9/fn6EeZKEfYKBgYKBgIaA"
"hYF7gYB9gXx4gIJ/hId8g3+CfYSDf4CGgX2Dg36Ed32AfIqGfoSChYaLfoWIg4B7en2Ag317d3uAhYB4d3uBgIB9eHp/f4CCf3qFg4KHgnyEhnh8f4yDe3+B"
"gX6JfIB9gn2FgYSFfn18en+BfIOEfoODf4GCf35+dXt+inx/f4GBg4F+e3qAgnp8hHh9f3p7fXuAe3xxhHx9fIF8doF8gYR+gYB/gYh9eoGBh3d3hXyDhH5/"
"hop6f3+AgX5+eXaHgnp3hH17fYKHgIN4dX6BfIOAhnx5hYeAgYGCg3d7fYV9bn2Gg4Z/gHx6fX2Cf35+hH56gIGMg4SDgoWBeH5/gIqDh4aGfIV/iH2Bf3qI"
"eYN/f39/f32ChImBgH5+eX9/hYSEfHmIhH9+f4SEg4WFhnmAf36AfoCEg4F6hHN/hYN+fX6DgoCHfXx7gYZ9gnuAfoCGf3iFg4CDgISChYV8fX5zgHqBeYSA"
"hoZ+iH2Cg4KCgX6Gc3p8goWCf4WAgnx9g3KFeYGAgoOJd4B7g39+eHuFg4OBgn58gH2Cf3p9hH+JhIF6gXx6foR7hISKeX6CfnyBfnh9f4F3f3x6f3l9fX99"
"fHt5hoCAfnx7gH6Gh397gn+Bg31+f3p6hX6EgX1/foF/hX5/gXyEg3+Fh357gH6CgYF6hoGDg36BgXuAhXyAgXh9f4SChoB+fYOCfYKDg4OFgImIgnmDf39/"
"g5uKdHqRf3uBe3eGc4KBfX+KlpFxdHSIg395fXqAiYB1hH56jHuAfnV+eX+Ggnl2hX6PfX93jIeKgIScgXt9ZHKDc3qJfYGGf3V/doWBfYx4e3N7loeDf3Jz"
"e391jnyAe4OHgnuPZIJ/fnqAhnGBd2Z9dIGBhIadiop5bnt9gX2Pg3qOe32Ge3mEcoGCjICBknaMgoSBgIN1qndYfoB9g4uQjH97tYJ5fYR2fouCfYV/i5aX"
"fXp3hIOVeX5xgoWDe4V6j6Z+en98f4V9kHp4e4l6cXuEfYeGpImFkIqFf2x4iXt5jXuBiIp+fYKMhIGCeYlmfJWAhoBxZnx/apB3foODj4OCi3CFfYJ2fIBu"
"gH+ClHmGf3+GnomSeHV6eYp7iIB7f3yEpINpg3mHioqCioaCjIeKfn+Gda58ToSEfXmLbnV8jVBZS45mjYtibn91jZhbjIJ7mHh9l4iTd515j5N0goA2foNm"
"TKJ5g4NLiGOjk5GOZXuIkCOHdf+mf29SiZqMgZR8fmKgr5hkmn2CdpiPmrKodn9/qKOYerpuiGx1gpGCcn/Df4KAb5RzpHd+bzKcbnmNgJVNmneddn1sl3t5"
"j3+SYnuakJ2Elo2UjX6Ye31xYIGKcMhRb36LcoeBbX14eHybc2d+aICAWYOBe31yeZp3b3CXgX99fneDk4B4iHV+W3l6nneTj398doF8e6CieJJ7ao5ynH65"
"bGOCa32dg35/gXiBcmp+bo99e4B7hop8po6If5aJjYFoslORd4OFd4uWiIp8epZ6kIGDgW94hYODgHSPWox6WYR+d4RzfHuYgq1tf5GUeHlwkot8jnWLhoN7"
"eIJc7X2Ad4p9j4F/pZOMfnxkiXhygnR/dXl9c16Hk3qJgIGdgoeChm+MjHeHeZ2FeYCJtJJ/bqV2ZrR1eH6AhXyHfE17oX+KhHCCgoSLint+dZZVgFmSdH2j"
"fGtuhL1uhXV2touYTGBSeIGLbXmLgpCChHpzdYOFgoCAipB+fZN6c29jbo57jIOEd4SfXnhjsIJHl396d1yagmeDcoB1hImZddGNoH+IhHSRYoh5gSpteIV/"
"fISQcIeCfHl1eo6JhYSDfIGNf4t9hnqEgW+DfoBygIeWgXSChX2MgnJ6lYN/hHVwf3x2b3uDgWKHf3OAiHN+WoFzh318fW2Ei3yPeIOBjYmLhYN3fX1qgYGC"
"inmIeoJ8fn+FgoKIVHiIfoSBfFmDfpCTe46BgX16jYCCjYyHiIyEf3x7gIeAg3+IboiDgpmsiIqHfXyIlnh5hX+Ed5V9i4N+epF9fn5zjnR3gnZ2gYiChH52"
"iIGGe4SGbXx6eYxtiYCQgHyFd4FmfHqEgYWuf4M2lZKBiX+PfXqJgHqah7GEjX+Cgnt/fnCHZ4qDhINKhIFmeHF5f4CFd3B8YHh+gn90iHt/g5WOdIp0hYqB"
"d4d7i32BeoCKhnB/gHh8bX51hYJ0Z3mAgoBpg5R3hY+wVYludIGAeIWMRZB3Lm6AfXZ9dmCVhnaCa1BXjI2VcIJfco6Mf3WJhHiIeY+RkGaPgnt9a4eIimyG"
"a4F+g4V/kFJ7EHyAipmRZ5GEbomBYGWCg2eEcXVxfnGsfUR4hpCjeZKEe12gh3qCinWHZ4x+g4GLf4+DgoKCpJJxc3txbZCFl556km9vcJJ2mIhsdneUipR+"
"h3+HdqF5cXdsh3t2j2aUooSOjZ2mZl6DdExvSXtneXpqioh3gGJmeZCClXV9gW9+fn98gGqAbnSdkoV0qmeRgFGAf4KJhnmCln2BfFJ5djuBfoyfhmqJh35+"
"lYFvintygGx5kZKHbn94jIKSnXOAhItplJiBh5p9ineJfoN3o4GAj4WHoo2lf218VmlVlYKIe5Z5cGiBgbx9y7CGcpqQfnNsg3eFgJt5Zoh6op7qlbeEhYmL"
"b3e3eXIBdYOAlIeBZ41zcX6CkHaNhI2Lgkt4jYWKaoODd4djXn2GnH3Gb4SGaYFse4mCgISEeXRLiIHddZJ2OoBufn9tiYmRWV6Eo2iBgJOFZniMhX5/h5iX"
"fHp6l5GQZ3pdb4xxgHqDgI93fZqBhzh4bmyYcp9jVTZ8e4V8inh8eH5sf1p1jmOXdnpweoOQjWuJcWV1hJF0e4qPioGJf4tyR4iGent8gIF6f4R6hIF/gnGP"
"d3t3gX6Oh36AeItzfX53gX+BfH11bXuBg32IiXx6eH+UfXmGcpOBW5aFgpWAjIWBiHx7iZqXhl+Uf4Fye4aLd2eKeX6ScIN+dnmJfY2Bi4t5got7fYV9f4OI"
"fYSRhoOEcHhviHuVgHmBfX6GhYGOk4KdknuMhYtyeoh7fnCChHyKfHyFr52egXOBfY2DpYd7dr+Kk4Z+h4GHkXeBfWaDiYJzjY2HcX59gHl+e3x5f3DLiXx+"
"fnhrf4ybeH51b3V6fIJ9e7dvgXJtbXl1eWd6eIeEd1hyanuPdnyIjXZ142l5e32IfoF5fX+TlIeLgniTmJB9ioKGf4eWfYF0UWJvfYt+d32qaHlreIJ/gIJ+"
"gXV6e4t7cIOAd4WlhYV5f5l1eIGCbFyVgmp+gYCYiY5TjZtEWmuHdYCBcZmCe35xb2GNhICDhXuCjZCKhYuQgpF5Zod6koF1iYFnjYl+fpp4g3uGd3hkTXgl"
"eX59gpFulo9rho+Vd3iCYpJ0fHKKbK6HfnmEkKN9l4SLU5J8bnxueo11fXd/fIiEroCCkEdjeXaGf3dulW+UlIB9e4KAeId9jGdQa6aYk3qGn4aEjnl6fXN5"
"gqF5W4qYe4mIknqOi4eGmm2DiXuGhol5gH+BgpOQhH+FfIGgg315gYN3kYZ+j5CHe313gIZ+hoB+fIN5eYNyfoCGbn9+koGFfoF7e3uChn53cYmBhYmGgn2R"
"c3+Gj393fn91f257jn54dY1+iYt8goF7gYR0jHV9fnlwcoSDh4aJhZ1ye4B+cX2KjXuIgH9mhoKGd3N8e3J7i5B8h35+fniFaoZscntxf3WNc5R5euKHeXp5"
"f3yNeIqFgI+tk5OGanN513mHdIWFZnGOaZJVe4J8h5mGgoCMfHqgd319eHOBi2WJgbqMiZNjdZh0h45+cX5/jH+kh492kHGNHJOUjH54W4pRgIeGLHd/fZB0"
"dYi2in1+dHlpWn2CoH6Sj4eFhItufmd+c2SCfYRwdJJ6eZd8oHNmell7eYaCf32LhH54gw6wZm1+dnZXhqN9fX2ienqCiIx/lIp8fXheb4SCa3l+gG+AhX99"
"fouWe4N8nn9zhJJngYNxkYGGa4hie4mNenyQiH9cdYKHjYNwgXx/f3mViHiBhIp2hnSPgJZ/mX6BgZpki32gb3qFint1goSElXOCg4SLiXqFh4GkjISHf6SB"
"hZmIZISDe3+HfXR7eW2Jb4GHhYB9mXV5bH2Ggo98gJK4gH92d3mBeIJ9fYKCeoB/gIKBgIaBgIGAgH9/foGAgIB7gH5/gIGCgYF/gIeAf4KAfn5/gH+Bf4GB"
"f4CBgIF+fn+AgXt9gYCAgH+Bg4CAfX+CgIODgICAf4J8fn6BfYGAgYCAf4B9f3qAgX9/gYKAf4CBgICBgICDgX6AfoOAgYKDgH+AgoGBgIB8gICEgX6BgH6A"
"g4GAgIOAgoCBf4J/fX99foJ/f35/fYKBgoB5gH18gYKCgIKBf39+gH11hIJ/fH+Bf3+CgX17f3p9gXqDfYx+gIB9gIGBen2BgIJ/gH6AgYCDf4CCgX9/goOB"
"g36GhYJ5eoCCiYGBfIB/gIiBgIB8gX5+hH5+f315fn58f4GBiIV5f31/g4KAgICAfn+LeoOBgH6CgYKAcoF/eoGCgIWAf3+AfoiCf39/gX6DdYR+fYOFgYGI"
"gIR+gH6DiIGDg399e4J+foF+gX6Dj35/gIWAfoGBgH+FiIGDhoCHgIJ1f4F+gn+AfYWEf4J+gX+HgX+Ag4B/gH+Hgnp4f31/e3t9goeAfm6BfIOAgX96f4B7"
"hICEg3eAhoGCh3+AhYF/fm96iX+DhX9/f3+CgYWDc4N8f3+CfH56gJuAgYWAfoF8gH99doF3eoJ+gX6DfIp8god+eYB/cn2GfoKHfXh6fn1+gICDg36BfXyB"
"gXyAgHyAgIGAfoGBhYGBfnqBgn6BfoCBf4N+f4qBfX51fX+Af36AhoOHfniAd4F7gIB8gYSEfnuCgX+GgoGAfYqBf4N8gXmBhIJ9dn2Bf4F+f36AgoCLgn92"
"f4SHe4V+f4CGfXqDeXqbhIKDgYKMgIBvgIt+iYJ7e32Ag298gYF7gYCLfYB7fn+Hf4p/f4B/g4WCfH9+fICHfYF/foF/f4F4gIKBfn+Cf4F/gX9/f4B9gH5+"
"fYGBgH+CgYh+gH2Ce4KAf36AgoB+gH+DgX2Bg36Af4GEgYB8gH+Di36AfoR6f3+CfYqBgnx/g36GgIN/fH+CgIGBgoF4goGAfoOEgoF/gHyDgYN/gX6DgYB/"
"iYGAhYSDgIR+hHuFgoSDfYCEfX2BeYZ/gYN/goGChIGCgH51hH+ChIF/f4OCfoGBgYODjHx/gYOBgIF/hYB/h4CBfH+BgIWBfn9/gH9+gIOFf4N/gYF/g3+A"
"foGAgX+Df31/gH9/fn59gIGAfnF/fYN9foN7f4V5gn+DgXGChYF9g4aBgH+Af2x+hoKDgn19gH+AgoGAen98f4B/fn98gZt7gX+Efn59gHB9gX98e4OBf36B"
"fIh3f3x4gIGAcHyBfYCDYoKFf4V/fn6AfoB+fXd7gH+Dg4B+g36Afn2Bgn6Bg3qAfIh0hHyAgHyCgHqDgYGAf4CBdIaBfXmAgH2AeX6AgoGEf32Df3yCgICI"
"enx6g3iAhn6AjH+AgYGBe3qBe4B+hYF7foCHfYaggX2QfX6Bf39+hIZ2en5rgoKDgICCgYF1fnuChoCDfIZ/gX6AfnyBgIGIhYB6gX57f3uBe4N/fYaBhYCD"
"f399hH+Af4GAfH9/gYCAgYGBf4F7gHt+f4GDgIKDeXuAgoKBgYKEf3+BeoGBgISHgYOBgH2CgH+Agn6AgIF+fn99g4GAgn9/gYKHgICAf4KAgH9/hIGBgISA"
"foGBgH+Ag4F9f3yCeoOAgIF/g31+goGBgIGDfYJ/gn+AhYCCgHx+iYKAgYOCfn+AgYF9e4F8hH96hIB2gIWBf4J5gH+BgoKAfICEgIGAgH2Bh36BfoWAg4GA"
"goGChoB7fYCChIp9fn+Bf36Bg4B6gIN/goF8dn+Bf36ChYB/gX9/f4B/gX+BeYF/f3CCf4F/gH2BgIJ7gX+Ff3KEgoF8goSDgIGBgHSBhX97goZ8gH+Ag4CF"
"fn5/gH+Af4CDgY9+gH6Ae399gnSBeIJ9g4SAfH+Af4d4g3x9hn2AbXyCfX+BY3+EfoKCgHd/gIKAhHV+fnuGh4B9g3+AfnyAe4OCjHp/gYl1hXl/fXmAgIR+"
"fn6Afn+DdXqAgnKDfXx/dIB9hoGCfX+Gf3WBgICHd399h3x/hH2Ag3+Cf4CAfXeBgX59fHt/gYF8fYiigX2NfnyBfnuCio54en9sf4GBhIKAhoBwgH2BgoN+"
"e5B/fn2AgICAf36Cg4N2gHx8gHWCfn6AgHSAgYKBf4B8g4GBgX+BfoWGf4F+hH+Hf4B/gX6DgoJ9goGDfX1+f4KAgIWDfXyBf4CCgX96gIOEgIGEgH+AgH9/"
"gYCAh35/gX6BdoB/g3+Bf3+AgHV/gIJ/fYF9gX9+gYN+goGAdX6CgHyBgIB9f4KCg35/f4CAgH5/foCBhnuAhX5+f31/gIBygHx8gX9/fn9+g4B8gIB/gYBs"
"f3yBf4B7f3+BgH+AfoKCf4B9gXqAhX1/gISBgICAhICAh397fn6CgoqAhYCEgn+ChIB8gYGBgYGEgYCCfn+Af4CAgXx+gH9+fX6AfICCf3KAf36Bf3+Af4J5"
"f4CCgXmChYB+foWFgYCAf3iAg4F7hIB4g3+Ah4F/enyBgX+Af4KCgIh+gIR9fn99gW6BgoCDhX5+fn+Af4d8gH1+hn9+an+Cgn+EfIN+gH2Af4GFgH+Ae3+E"
"gH9+gn+BgYCBf4CAgYCBf3x/hIGDfICAfH+Af4WDfoB9f3+Ag4eAgYZ+fYCAen9/gYB+gX6BfoGBfoB/hIN7gIGBgYB/h4GBgX59f4aAgn+AhH5+gIGCf391"
"f4KEfICAf4GCgIB8gH6Ef4CBf4GDfoB/fnx9gX6Bf4SBf4R/hICAf4CBb3+GgIKBf4WDgoB/gXeCfYGAgICGgYWAgIF9hn+FgIB/goCCgX5/gIB+gYGBgYGB"
"goeAgHx9f4J9gXx/f4GCgn6Df359goGHgoCAgIF/gYCCg4CBgXx/f4GDf39/f399gYGCgIKBgYKEf36BhYCBgYB/gn+BgIGBgICBgH+CgH6Ahn5/gH+FgH5/"
"cn2AhIeDf4KAboJ3gH58goF/gICChHx9foCDgH55gX+DgnyJfYR/gIF/eHt/gH9/hHuAgn+AgYOBf3+CgYCEg39+foB9gINwf4CEgYF/hIGEf4F/gX6CfoGC"
"g36Afn57gYF/gX+CgHh+eH+FgHqAgXuDgoJ/gn98gIB+gHaEfYCAgIKBgYF/gH+ChoCBf3x/g4GCgn6Fenp/fn+AfICDgpSCf3t+f397gI2AjYB/goCAg32A"
"f4OEhoF9fn6BfXWDgX2KbYB/foiDgIaLhYCAgXyLhX9+f4KIgYmBgHqCdHuAfmyCfYh7ioKAe4OBf3Z6f4SDf4B+g3yBhYWGhYaBdICBgoF9hneGgX99gYGB"
"eYN+fnR9eIOHeH2Ag319fYOAgoJ7jYCCfoF9hIaKf3qHgIN+fop9hXp2fHp9gHmAhIN+eIB9kISDf398fYB/hoSEf4J9fn19a4Rzf3uCfpyCg4KBgXiBfoB+"
"gICLhYZ/gHl7kn6GgICBiICCgX+Ef3uBgIR5gn6CkI9/gXx8gYSDfn2CgoGChICGgIB9hoGLgH6BfIN/hH9+fn6IgHl/fYOBe4F8goN9fXaBgIWBhIODfn+A"
"h4OAgoB/hIJ+gX2Bg3mDf36GgXWDfYSAgX6BgYF+cnt/lImFfoF+W4l/gIJ2gIB/goGAh3N8foSAfX5xf32BgYKCgIWAg4CAeIB7gIKCiWWDi4CAfYN/g3+A"
"f4CAiH55eX2EhYJbfoCJgn2BgHx/fYSAgH9+dX6AfXSAgH+IfoJ6gX9/e4OAdoOFgW+CgH19gnuFg392foGGf3KEgoF+gH+Ff3+Bf31/hYF9goF8gX+EfICO"
"d3t+foCCeoCChImFgXN6eH96gKF6X4F7l3+BgXyBf4eEhX97gH9/fH6Af4F8bn+Hf4GCgXyDfIGAgnGKhX98f3+IgnyDf3yAe4GKhnt8gICAgIKAen6Dfnl5"
"eXl/foCFgXV/g3R/a4CAi4J9g4WFfXmBf3h9eoKEg4V/jXuDg36Ecn2AgIGFhIGCf3x8eIJ/gH57foZ5g3+Gfn+CgH2GgIh7f4eId3x/e3+Cg4J6b3l9fXt7"
"g4h9hISAfX57gYCBj4R/fYCAe36BhIN+e4N8fX98gICCf4h/gHqAkn+MgX+GjYB7gIGIgIOBf4d1g3x6io2AgHiBfoZ8gIOFgoCAgYGHgYKHhIOLgH2Cf4R+"
"gn5/gYCOfXl9fYWDeIB/g35+en+Af4ODhIGIf35+h4N/goB/e4aFfYOAf3OGf36FgHh/gYKBgH9+hIWFe3+Bh4h/foJ/VIiDgYRxgn6CgX2BhnV8fnqCd353"
"f39/h318gYeBhn+Acn2BfX+DgHV9g4WBfYSAg4KAgoF+gH99gH+BhYpyen+IgH6Bf3qAfIB/f4CCeICBeXyAf4GNfX57gIN+foJ+a4WDgXyBg395fX56fYJz"
"gH6Gfn59iYF4hYaBgH+Bf4d6fH+Gg4SEfn1/d36IeIB8gIB/fnx9f3J7f315g35+gYqAgn56goB+f3t+gZB+gHqEg4F+e3KGfoV6b3x+f3+CfXR7gYR/gnWL"
"eH+BeX6MgISAgHyAfHyIg3qCgnx3hoqAgHmEhHd6g4CDf4CBfniAg3uBdI6BgoJ/fISDeXV6fXR/f4R4iHt7koGFhH6IgnuDfIVwg4aAhIB/dX98gIGKfIeE"
"gnqAgXt+fIiHgnp3g31/foJ+gX+AgoSSfIJ8fHV5hXh/foqBgX17gn1/j5Bxen59f4aAgYGDgI6EhIGAgH+Ff4N+f4GCgIKChICEjIF7gH+DgH2Be4J2f4B8"
"kn6AgIGEfoaBgYeCgH6Bgn6NgH+EfoCBf4WBgIKBgX9+eICAgH9+goKFeH1+gn5+gId/gIOChoGDgIGAhIKAgYB+hIZ/f4J/fnuCgH+BgXh2hYR/gIF7gICB"
"hn+AiIKCfYGAbIOGg4aEfX2DgIB9gnd+e3+BdYF6eYB8gYN0iHuAioKCeXeDgYB8e4N8hIB/e3yDiYOAf357gYODf4GDiYSPd3+Ad4CDfH6FgICCfYJ/dn+A"
"e4B/fYKCfnqBfn6AhXx9d3+AgIJ8f4KAgHt+foRsgIGIfnaAjIF6hIp/gn+Bf412fYSAgoOBfn5/gn2Ih319foF6hoGBf3F6f4+Bgn95gXOEeYF+dIGAfH6B"
"f4ZphIiBgoZ/eG9TiIhkaoeKfXVjimSAiZttXwGKiIiiTYKBbYBTWoWOhYVRkS6llX61pHl5kIZcyUN/hE+VjKqWu1pqjQyBi2x5gIS+gpiOeYKpgIC+iqa7"
"ioaNpkUqoD2hilVhW7tfPIB5folZkHpxdIVdnqeFc1hmgJCRkIyobVOSdn6AX5ZHoJNiYIo+glzWm3ODbaNBfHxgiIRci2pefIOEe4NwbXJwanNxhcF+goyA"
"aJF0lIE5UGxqqKCPbZB4f261THh5jH9+jSuBqHJ6coZ9XG02jZdzhj+lSD9wjZGuZXSRSnl8eX6Ie46SgnZnej12RGmkj6W9jY9+eIyKnEhyTKBej3aClX91"
"mGSURX1ccXePgXOeYGuafoutaWQwgYGaj69+FYpqboZCk251dI5blWcsjpBwuY9KinZlkYeZmcd8Z2mJbXtpjEa+X4eTll7pXmFcjpuNowGqUVCTZoo/hrZ6"
"NolweHA9aVSQenZ1wnxaPb+sLmR3bGRHh6dmZFpzOo9FNXp4d3aIkz2Jo5NceYW0kYd6hWmIe4uagYmWRaFdjYV1e3N8moaMa4C8kpOKm1FnmEh2qZd3gXZq"
"m2oxfGyAi4V2iYB4fkiMk7SKgKyCsJq6lJZjXI2Lb5tjYpN1cY6UfZE7cISaanuId2OTanaRg2aaeIONYJ2ieXSNgmWZdaKEl2WJfH1idWHNpnuJhYR7qol1"
"enJxhYDTiId/cZ4kg1yLWKV1eIt6eI5/b4p244KKgVyWuopyZV2TGXd0QHmbFYN4qFWNsgGOmy91T16AedeDlFueZGuEU25/jJfhfW4OhW6NroesaoByaJiP"
"QXlZgXlvkIyTqbF5hIWIWoaGw3aJiVKDd0yMiXvJkoGaaFaBbH1Ak3p5dVFScH+KbqZmiJyFfpBsrYGEhG12ekt7cXuSVmGOlIkxb4mumhqWdYqRhn5aZSZr"
"eJRjo4SkR4pcWoVajJJhiHWVfGxtSUw/koyJemiLpWt2hXpcfIlvc7ZtZ3d7bKtQVrl3fnyFkYmMpV+DhHF2iml4dZZnbnlziH+AbnxtcFqLQnp/c4x6bYJm"
"fWN4doOwcn49X211dpWRbHaZkG9hf3+CfWiEaUZ2gmJ5eayRi2idaqVrfn+IgneIZHWQiH19aU4llXZhmDZRkVhlaXtfk39+hmqNvlhXt6RpVYl9cYduh3uM"
"jo9khmWCjGp1WWtacGg7h5F4doVZYYGDbXx+cXNgZnOJbYOgf1aDUWiMZYFtdXxXcH+yeJZOWIJ7dnqAZWlvaV91U2qFZIV/cpo4g3pYhopxlmqdZJGihHVf"
"Y2idoV+tfHu5Zz1dd3+HXJ6MdHdyenZycm2VpkCBfnZtZmF6WJN5gXeLbnoJin1ve4Kwg651eYKEQoyOiIaEcHuRaX2Ff3Jze0qIfFiHmHt113iBcWB4dXOR"
"rZ+VjZOHg4+RdI6TboZ5hXaNfXZkh5Jef16AZo+9cXZwcHyMpqd7kJ9hkoGFiIYoXYd3ckByM49yhIqPXOaBRICXfYSIfHeSiJ5Dg5BhbwF0uql7dn87ZKR2"
"YeGHendDd1VzeFB+fGd6mHuLgGAoppNdlWqXh5KQfoGHb2xrkpaIX4KceXWPiHZ+Yad0eYKGkIxrmKBuY2eYX3phfYhtrWdndmxjO39+XC2EhWytp3a9W5Bx"
"yohqhY94dI+hhGRrkpeVuW1opl5kkVCPloxwgpVSk5mUk3Clim6CnYx8gXl2g4d4g4GKi3p9h3uHezzFjjJ6hZOEkYR3eXtrVoKimx1ljWiFfGaIk412Xo2K"
"gIt8ggGLpoJ8aoaMeGuAcWeMe4WMiZKFp455ZKl3maWQXJafjIeTjmVihYOEiLqbeJN1kbC9fpSPiIKDQYmEjmOGg3aKVXiEd4Mhfj9mdIVz6Ih4gnx/h4aH"
"c3OMj3lydpiINoRueoJ8LnyFd3ZycKGHaz6XjICDfmuSg5p7wYB6dYN1hKw0hJCZWWB8oQFqj5d7io9zAVaCcFswYp5SlYBwrXCJfJl7Y4dUhXqGdZuHnX8B"
"XaOCe21SZYuInKxunY5IEmR/hIhIiFxnlaBneJCpiIh4eYiOimWKjYdreorAh5SJhmOIgJQ6dYBpo3N6l5WQMI57lpCKe2mBZGuuh159jHuCjYSDeYmAWJKB"
"bLuMX25uSpFde4WHjo6CfIwpiW6De5d0ooF8jJJxfHFIiIQ6q4Zsd3aWenpjbphyh661dFdejF1vUcWkjJHYnF2cfHlwe8J2q5OI0ZOyoXeGSQGLdNuZcnJ/"
"lzOSd5a8dHqqqoetkHSUgkrNenyUdJ+TbGBLgoOdiZGQPV2cWJesq0QVAWdKdlqQX3jZb1V4SkYcBFdQbnqCw4t7boZ+oXF+bDVsWdx8grmRVo96sVlS75hO"
"b7uGU36Xb26Wi0WStnaAnIF7foSRgJRvkpZ6b5hepnmHYWKOkK1tNm+HZ4JwmX+Ojn1phk2Uw3NyW3aRaV7Sj2ZUfWJ1kjeIfqFqqYRkhmZrtq5vdYlHh3i9"
"n4pAS25fb154qLFvmWdVjICagV6Df5iUkIZvi5R8ZY85bW1GXn5ZjlJiZ3CAskqDnW+beHVRX4yVfm2JfXelp21+upFpfHGiWXCHdJo2jn91ZGuP1oyksX1t"
"i4p1ioh9ratVdmKGfX1neYKQeXOpbIEuipF4mXuHS5OKYEGjWWHtvFJmYZyKdoV7h5GVYgF9en1atD+DdjtnmohtdUWgiWhieXFehY0BhIKFenKAppJHZNUB"
"gm9pm2Bhd32FAXePh4WBo4KPX1c6aZUoTrc7gBt4V5lZtoIyqYB0jwh6joe/SHFpaYiKkoP/h4VDdaCUm4J0ZZd2V4EojE9xlkjdWRpygoKJiqu4AbqZh2pv"
"nHuOYY9ijGF2ts6Mf5sBklWLgrR6dgF8e3Yxh4KAtlxXaLGyaoCEkIqna4dwaIOHiod3g5d5a4+AeHeGhIRJjnx4gJB2c5d8lYCTO5ScYZ6Fg5GFmp2rfniF"
"fn97g09lU5R1mXAONGKabFl5gHR+ZICnkUiQUXtanZF5j5SAfm+Idna3YbljqqJ+b2qCnoR1XoFHlIWUhZRthF9ugneWj3sBY4KabZ2QUoFsim5yhJOHeWB2"
"g5bInHuGerSKjm+HbnlsTWd3wLiaQp6feIiWdANhcFqTUnholEZ4oYN8S15wbXhuVrIBe1Q7g3tqcmxpvqGOc5q3vV6ffJKQhJ6BRI6Lf4RWcVaMk4FiYoF2"
"gCVTkHGRdIJajhWuY5dsjJ0sd2l6gHF5eypsln5naH97gYSIfpN9grSGiXVzn4d9XIp/eq5cRIx9YnObSV5ugJR+kmtnptJJc4pcfHlpgJVso1idZ3SHgmzW"
"ooKYjHxSl5FYdoCUZaIgc2o7hoJulnWMboS7eWiYYpyGnYiIZmaZZZV3enSBjblef656epCcgISrirNdUZWTilp5eJGTgneemkRDkHN2dGaDfXOXbasWeoaB"
"t7tXca2im8ZeRXeOr41jcJawcVuaeXKchldLkGyCromOhICbgniKbY5uWkdjf7SzjIJ0SYtrjFWhcphTfJacg2x9jpVRjCl1wnxxpJ5VYYCHjIKaiXaHh4Jy"
"mpdqrZ+WmJlUuWuSimd8dI1/Xn+DtG97fmK3gLKAhG6Kbj5knIhlTk94n36aSbQ5VZ+yfYB1e2h2dKqYlZh0W3NojZiYdGOmfmmOeGF/hoiTa2c4ilOXfLxv"
"pU5dcIplc5BdZ11riJObZ4p2j3JNn4SIjX+DcHt5dJ5Fg5ubaK1di4gvTXg9ZCaSf4BQlYlUlohyaZGDeo2BhZFziZ+IlXt6hpeCfWR/hmozbaxwhk58hmx8"
"g3ySkJABf4p8go93fIeDhXFRqIZ8iJNackR5iJR9X8Ono29fels+fKVxhyuKeVJljmN8JX+si2Ruc6BxgHOPh0pmq3hjjnqFfJB2iXZkb2i6XZxTeHudoo1R"
"dG6rdnNtc01qhJqaoIppWciFY2aRhnFyeXOKotB+nW5shtKDk2uDfUV4ZXxKcm8HfZKkfLeCioiFnnCCiot+tG6HiYprgF17g45gvX4BiKaFaZ+geZWJdXaX"
"ZZKIYLKTbrSThpqRpG5/cJO6jnhet2yCeWmSQ21skptygHI4kpV1iYt+f1V8W358aXJjho9lhHpZeZeeZm92cH9sVZ9QpZ2JtG2Nfmp2iGlvQH9+XmR+QZOG"
"oICCcmmKfntsfG3Xc4p8o4d5kiZ0fXp0j1WLWoJpknigglx4k5ekXHZ5ppkwj4V/e4aOg5h7dnx+h35hjWmOdXF0csaYmnx/fZhhq5Z+Ym95iXJwYIdvfnFH"
"j2F4MXdyecF5jZF1jXMrfZA+gHGQl4qRZn15e3BvbmF0o4GDZ7F8PHTCkjmLephieKd2eYJkAZuUdIB/eJFXfadkc491naF+hX+BZpesnYCDn6Rzc1R/cWh7"
"a5qNpmxsenydtW6Bh1iJiVKkeXp4AZRrYYGJhH5qaG9Zj3Z6JpdlrndzgYeu7nh/hEB9eI6kqq2BinOXd4GAiZ+IUH9woW5smnaTgHSseoaDh4ukUUuEVIl5"
"lkKbknzMj3RngaKL/wR9i+1MWm26gYF0W2R4g4frrZWEVZyYhYiwlGxsbnh8e4Bsf4Kap3FYcXCgRoAwjGZ+dIJzmzOqPaJ2bZujtXB3dUmfW3J1VYF+U02H"
"mmEoelSIhaVOaHlrm1lMfH14kC9/YK2UTJxvpnahdU94pl97g4Z6cX+GbA0/q3OejZuKYF+Fn6R2SCZxi6iCeVaGmmdxdpKDUrHLiHlejFVzgXa6bcZRWkuh"
"Z1MisYN6Y8mLhVfSLleCgHKKP4G5q5GQSHm0fYuQnpF/fW6uX2O5/6KJak15LqenS5aBYpOBm2WNPnx/xj58rWdzpY9EjEZWg1eQgZarbUgmsKXRiXGQsmKH"
"d3qAenBx0S+cfYWjeM+PNGdL/z5uEJBD0nu1RZKGRJFqYpqAYIeQb2rQn3NhlYBvcp4/eUt/iVm5kIyViZEikqdQho9TDYODcodXiHG2jYChgowyd4mHmJhD"
"Zo17hnABeXGzkaNaeXdqnXt0coWemmOQlIGkNC6frYabogbMn4d1hIeYXoSylISbnqKYl5xWS4msmmPmc1h9R6Bth2dWjnl1dJ2RiW96AYt/dY9sZnRrcH1y"
"aHN6k2mDiXNaio5ojZZucpyVdZFMgICPop+vZ2uDeW2pZJWYIXyis193ZHd5nKGOcaRucZuJaqqAg41CaXt7eae6MZaRgY+ednKzwYxkiEmJan56hzFadGBR"
"iXC7i5I2dU2IfFh+hayBgVJ3RXqTX1WkAXWwwGWVbEdvgYqUaoCIm1ubtYVsk4iKMQFCrIKNez5se2OUm4mwd3f/Z4pwtVSRkIcicn7LNXa32X9f+FPgUVeA"
"a0uHbYBKskxjgNTJq468Y5mGVGp+rZM+kH2bqR1GZ4OArG5XgIBmSuSAg7e0d6BkP2eP54KCX26QaYd9gX97qpR5hXiMgGFeaoFwh3R0jHhigIKDQ1NtjIeI"
"iHlvf3yEdKJvi45wmWp5dIp7nYpuk3WLikCAeG+BenGSeGVtcnGFWyhxPG9tfHyGgQ2FsNCFkY2smYNmXI6KfnJheZBkfoFXbopyd5x1gpJ6n5VecYWDmGh+"
"epeFhnBwcWWynZJupLe1koHacZh0lISDkYaAUn2PW59wbXdPQnGdtYiva3lte11wqDuEgnhvnnNTfV58wJBNm5qIlGlwfmd3s4l6wJBXeFhwv0dFbHWRflle"
"aWkBl6CFdH2Xu2GdaKGRa3KQg7VvfF+ZbSRaYod4fYedimZsjJ+nbHCHZ1etvtlxiHUicmWCipl+mHxofHlLhI9DlYKJkcOBTlSHGG16E96FfoouTW+oQafB"
"cJF1d3Z1SWmtAbxFxpZHUYFirG9U5DWgioxRY4p8XX1/gHC9u513SmKvnJh6TZNMfXFoQWd4iYaJQIGnSKCSdbqEn8V9kYxvL4iOOX5zTZRvhXxygGR0joeW"
"hpSFLnRwe3uAe3luplOPaqyWfqOHhn6MfX0BYYKAgJ13a5YsNHxhnY+CdJJuZ4qmtT+VdZ53eXR2WFlMjY6FmX2IlnqeeYlYgLlyRvNQsXx0YXiEVK1uhlif"
"p19ogpyel4RAf3Bu14p0yZhPU42FgohYq39gj6hTcnxSgFNMh8F9hW5yk4aCoG+DhICSUoCIh4CRdpekamWbc1BDdo2Aj4mKrG2EhH19l4NydW6Wo1tQUH97"
"eXN5cnBwiHdkdWmKn3yTgGVmg3pOhHtAj3d9gJFGZJdtdnhzuJRjxV5/fGZ8a4F2y0B4iH+Bh1GalHdscWyCfHopX4J+oXaVkZh2jYszhx1vm52qj4qGaKg1"
"Zn1qeYCTFWQzhoFm0mJ0fiB/ZXyamo1seo6hjzRLooVskX60f4eOd3iOnamVj5+ApWuOaJZ8tPyPsYpRrp9kJnKbuStWcpp3S5GhdJ1zkJh9b32KiHc2naOn"
"lIIricWlf2Z9XBaFnlONbZJyj3Jve41khpR8XICseod3b2yEmHKJd31ynnZxpJdUgW6Rpoh/tIyJeKBxbL5vlnN6uHJ8c5ZMgYSxfIV3h3u1cnZ1iZiQl3h/"
"e5aCd4lmkk6mlGegqX6TXI+gk2TOkXeba2ZmaIptooRynYNkx3uIen6mfH2gfoGBh3N3dodojGaMqWB+ind6jZCiYy+BgUh+dcKRkI98dXd7T4lYh4OXnn9c"
"kn+3cn9vjoGJo6CPcECBg4RnqZZonYJ8aGFzkaCd0qJccoBeeq5/gmqJnYWZgFlLwG+KapuEmKV7W6GQaYZVmHOvaHt8RGpza3IZeX+Qr3qDQnGJf5B/lot6"
"alp2ZoqAYptssYF5gH2PmG5/hoyHgniKf3yUg0ZUf1aSgGSSiZl+b31eh6MgpoSEioaxam+EeHpyVphzc4J2qnqHkF96AaZ8dmh+eH2HX2Cbe2ZouDidkWnA"
"fnx+UGJ5gHNbnaJ3doRpfn+OfGOCk3BfeHV5iXtxvYZ1jXV8kXqFdGyZTjhfcky1boF/h25vdnZ0f3OPjm5beoCKhpCNXYCfbZ9FeZZ9emeDg8pfdoiAq5SU"
"lnx6eK2JWGePh35zd4BotWWsimiSdXecWjx1B5h8XoJhQ8SCc3p8qo5nQ2KObIKMlpBwcY2ERlmGgWaTRYJ1kpplcG9tc2l0ioR1hIB7hmZvT3doxmk6jXqU"
"h4Z3gGF2dpCpgoSBk5OMh5SjjnV7d5CrlomMhGlwUnCad4Kbe1m5eHZ7bH2Sd2yJgYh+j4iYU45tlZp2gZFmmF+Fd3JNkIODim6cbXKTSaN2bo9AnYRzhYV6"
"a4CznpOsTqZtknaDmm96hLGOjoSIdq5Den9kY3pZjZNiWoMXcW1pfP8RjI0ILLZpf3t9AWCHAUeHeV3/XHABgwF/aHjAs3I0gpW2ZUdSdG19hq+BUZT/b4je"
"qnGIRmxF0wlspGg2Zk6uZq4ei7Fg5yUnoXpDmn8mEUV2WaWmpyl6bIFGZ1OCaP+rc3UReGpeem93DhaCeHyFhIJaZ6uGaoueZHZxMFxvcoJUf4iTjXuAd3qr"
"gn16sHSxiYRuk2aEjoF9hKmFbRWVgl5umIyOkHKC/2d6fYCRfYqRhCGMtWSmjXp9bXZ6g4KcXXNcgGsph2lkj5l2j1WTU0ZDlY2Ohm2AgY1dfqppY3d8lIOK"
"aldMbZt0uYBxXolnZ2JzZnaIdZCkn4Nue7OTYHN3dpRJfmp4fH2FbKCPdWR5g6M8mHigkH67lY5/zmJ9bIqDl3mMhaKmh7F6km90wE2KV4hpnEpth9o8f2xj"
"iISQeHd9iFh9hqQ3gKNtpbGRmL5sgWiJe5mhfk1hU557ZYqJpmCdQ3pplHuvh5lndVKAjohlgYeFyI6BAX1nkJmNaXCIl3lpX3yBskx5es+Xt217NW2EgpWB"
"oo/bT4tj/4s+z36PRpV7iWV/VHJQj4e0RWg7K2KFmodvrXSRXUmMf5922iuRyYRvYkNzZGdWhZNWT1+pdv+Lb1ZOgYlTgDedhImXTnaKpEyjxnyJOl5pj3uG"
"ZG9+gnp2lIiB72luonZylG+ikrCKjAFcoL9oq1KPaKmGlpZ6jGuTgo6KRU97joJ+iqOAgZZ9KHR8eoCDfJWls4WAhX1zXpZajXaaUYyJnkiGhbLJVaCwcIdr"
"d4ZTjEmNZ2O/goBylW6SZ09dwqd8lnNTlJ1/ZF1hnGiYsaWWdHerjYh9mWtfd2hydFuLcaOJiKhxYF1/eHiYiYVMja1/fZZ2gn2ea2xWgYtkrWiedpWAeXiB"
"f5GTeHSEOYuCoXGOOZmVNrOAk6Fup3GUeVVkg5RaaIV2goaOcTFvnowlkEKXmYuSb2pvWmOMn7WEk5Jtj3OtiXeDf6OpaYWtc3Z8hEJ/kodegq9hbbp0o4mL"
"ZX+IXWZ4lICSnJturpONaJOKtGJofVWdmnc9ipiKikp6g5BvkJVzlUKUdoiFnHxyqHa6VpSMiV2Lf6B5dJ6Qnpl/ec+9wKuPiZJbWnKljJuafaprVoWCa5Wk"
"U4F4bJ+YiJN0mqNsi42CaGt9gR6ShZKCiXx6rG1tfo5+fJaHjneWdmmKZmJ+inWMg454gpMudXyGY4eAr3eIoHijc8TRf2FXd5Gkl7F5vJeKe3STgIxrhE1a"
"el9oiH1whUORk3SCMW1seYdcc46anVBRl9KhfZxXdIt5hoCMeHlmeVuWqHR7cZWKjHtMk498hWBtiJd4hnVYdYCjXXqSo4undGqJa2OCioBCyIWBmWF1g050"
"h5N4jotWeH2xnX6ISamwU41yR4e6gIWGoJVte1lveKd7TL6inlurijWbe6mEkXQxwYNrVG+QcobImFBoI49xgZuBcJx0fZd2hmV9j32Xi28Fg29ng4RYgL19"
"gn2HeXhqj3+ZdnORU5+3X8RbeauXTWxxYYuuTWqrb3qBlodwpH9axW9canFxe12qnXCThXLYZH88qHNFnplP2JeNiGRotHl/N2oPnHFlh5d02li1mGhqeEli"
"bGd4rFSSbF2ymKK+cKRxYYCXR3R5gp2Tgl8xjmM5aXJTRUqEP4Bvuk57uLJtiZB8gHuZcll6eX+KfYCFgXqPAXmAiGR8hnyJko1iW5hohotXfIJ/iHthanqr"
"iFyAeZp/en9adGWgfl14cHtsf32LdFVuaXeQbXlXU21UVXh9doZ7X6aKdoyXkJhPp5V9flt0hY5+fHx1gWiGaZCBQH5+h4Z0RosjqlmYdn2Jp4B9dqG2q4Rj"
"nZd1n315Po99Z1x9cqOEXmGKdXgrqnmEn7B/aG5PkIa0f5Rji42J452SkHmvsYBYf359baRqiHVzXVqMdaRzg2iUfStzXWtog39ve3pqNnajhZcmuGhrwLd1"
"gVJOYE2NkLiRcUmalW2Pen5mkhUBdWmHdmebnKJiYH91h36qiltDpFeVYsdbcmJ9Snhuony1gIWDQ5cqcJyPZ4GId0eShaSLbXRHnbeNml9mSquUcWWXbpZC"
"p3qAXnyRiINjh5Qnl4Zjco5ignqHllxZLFdxkKpBoP90fJ1/q1d8a0VadXiOb5KafI1PcHuEgWuNdWeEYZOJpnF8tIhRvVVxv2c9PJ+IcI5xdodgbIivfXZ7"
"ZXuUeIB1l8ZrkHG/hoJb2JOCkGBvgPaBmymIcExapY6OkmOCq5KheVJZe5AjjTrAfW2qo3Cla3CMbG5xcYA+YHqdc4d3om1GeJeTjoZ4a7mNfI52dZp9gZJY"
"5EqhTK5mcH9pW3t8n3NymGWMc3mwg29jeFaYg3BVgaaSc4mHjoOdWV2HgGmCkYpwdXV3i2dAh4GYhT5vm6VmY0JxaXifakRwfqJoEHd9fKZ+YoVpRXdJSoeW"
"nqdsfH+jjJmCg4xjmV9Si5GkgL5soG18eISkZVpheDyUcY2dnGJ0Zo2LjldNkZdkbZaKhZKQo5qXh26Zh3tbdowZf6GbapaCf3pwIIKJgnyMj69UVJZqc3Fa"
"WZMmixVucoF9nogqhmWiTwF4YI+XmqiIY4WCiJzrsmehf41nnU55ZIiFcG4wAYeJrpqjdjZ2aZ+GkYKRE4KQdaOBpn9+dqFccmWTgnV9eJoNYGeio5SUlSOG"
"cnGnkD2BcGd0YXupp26ScFlphYGHdnqCmQZnenqOp5OUi7+MiHYzb3aHbIc2bnudg298iXJwk49lUpttljnTeGRoiau7cg2MoYKxbnKLGaVwbYWIT0h4nkyS"
"l3eW6b+fbYB/lKGArZ6IgYIzjWZiQqh/Z4Z4Zm1NV1xni4trYXwEhqiBnYE//2p9iaxPh5O6hKR6hGN4an2ii216hoyJIYVdkNt9g1kOmHC7d4yPkMmMR3CJ"
"qpGh0YmAaMpQjsFpe2d0bF9se1KvkoNjdMmCVZyyYHqcYuGMV5ivWI6Jdn5q+3s4b55ofL96imxZU36mr1ogY3oBgV+dj1unhk1fiT+ilFh/iTB6a3GLUY18"
"j1RoZm6Ef3V8cYqtcHV+fn9ko36bcXZ9hXaGgHJ+iYRKp26jjk2MjJl+dnNGUqB4eHZoWnpsiXtqgbV1gXh1s3nHfZCnilV8UD2BMWN7gE90kGTGjoVVcH96"
"ZIqRcnFwlaOreUBueHh9XnKRZnKDdndvWJCAqGyH/32jofJAd3+DtnWSrWOfhH5QjZ1afJHufoppmktlnnJWmpV0gKlPpmOBo8lXYFWAU3wBaI6pib5doTo5"
"g36ISytylbSQbIdCZyZdfoh2WWNlnmJTYotrd7g7Wq5tspSJjF6Bf4aT6mpgT+IYHH+ZdHdmSkKUTn7mnVMQeYSKYop0jZeXhkVEZ4VoclWZbIN/gGGX2n10"
"dneehICVlryHnoWGfoJne5p7a8B8tZ2YSmtgg46HjItjbyaHhm+Jkltob5pifZ58fFVlXrNzi4BWX15Hvmp4dopZqIB3d39mlqt6UHhjiE59baJ2o1Wyqn6K"
"aYF3gl1fhHNwcl+MkOZre3JfhG9nAXyBQnxYXWlrTVxbf40BWHmBtZjAcINVJZN1UQZyx3x+H2D/koSjYYtIdZB2T2ulX49iUf9yUIJpodJPmYSBmEJaIoeV"
"M3Whh2eLTYF6b5aAd6uFNJN/kHoId3NQenluUoV2UP+MAUONkaCnamFoe3qV/zqDaYRzjXWSVYF/WFuEdIN9d32ykIV5e22DgYpyfpWCjLl+h1x2pm1EnXGH"
"dZV5fDGTgIN5jHGFgImJdJaGsnd8dYF9e26bhjyTfmmNjYh5h2VnaXKPS6SNu2CroVKbvMKRhVNbgpWKpG+ZcIKKb5GlksGbaoFRWH9ycauvnHuNdYCIrgH7"
"Rn55UnN+inBweXWTb0+mclJ6aWqWIHmEcpTJPVl1kCdzczmRdQGAnFFyw3d4JmF6q11+i2SGRHGZhV1WiVybfF3KnH+UeYakbmR2Ym50fouBc6V9WWpsh2yN"
"kF2Vo3tvz3I+U6h4gXn/fG4ftLViFYS8qHZjUFC5l72JhWiWd25ce4BvbJR1VcB/hIx3mIuWaYGIiUKMg31/UoltenVwjIZxkGp5h5ebfauapJxzuYRgq3ly"
"aH+flXI1g4h/jHp2gX1zX2qtTU+MkF51gWCjdamCTXN9X4q8i3OiZm2UbsB0nmJwiHl9dYAyX4iljl6XgpeQeZVqvHd9mGp3gHKSb3l2aVByd5l/foOK44GI"
"holrd4N8f3J+dIeDrIJxgoJpX4dug3+JgIFmiqWeki2Tf2F1Yix3jpSTfpWIfoOSgXuPcUuHnXN/WnFPYnRvEZqBXC6Ackj/XVFEdl/MplpeTnZdmoaPdYR7"
"gaZ4fodfTnxvh3uUc4V6eYd+aXCMdWZVrGhtNIJ6JsmbeTC6nJtj/yxolaGfM8OFrm2Wlih3/xiRXF4Vj3qcd0xFjvO5hEN6sT+xcX7/aziHnLGJmTKAkoF/"
"Y4PkMoJPTk0ezZ8cgYyFq5FQcpPWgoaHOEJqAU5eZ9WniuagjX9nrMGbSlPBZoWlQdA8AU5g/5xOiVC1l4SAsHRjlH7Io3N4g3B8toBtZ4B8WHRxj4J+MnV2"
"eJU+epKsfCdvd1Sfd2sZYXeHbp9abkKfc2dScHHRl4KGp4hhk1RcdaB1Z0eUv3mZhnuGhpNwi3pzgHpqgiRpm4x3bW5ZaH1llI+Aq5NofZeagkBWeH50lJqd"
"gISInlyKtsmnQYuTtVtmPTaLX4iDeW6Gg5KKf4Zccle0hZN4gXl7tHdypIaGdo99nYuMeJSwUY4/nmCGbIaNc2pqb5NDjoyqhYUjznhsIpd0foCP6luWZo2H"
"oIAqhlhOSlJqe1Vim35sgal5dnylkXuoaGlPfMZpb3idhn6Ju3yPXryeipSDVYp0XWqfTKVqabx3dmOkk4V1gmFZZ4RzU26NiJBWfmVcbH9zcExucoZmUiB5"
"hWyyanSCvY+Gf51CZDq2Skd0eTd0inptcLtjbHp9RLrAT2uBkJ19XplI27SGiIA0oV+aMHN6SYtMk4OEc3V83Zt9cYstZpCFfk8odmGIWz+YeqJxjXdXgpif"
"X4BdPnOZmalvY4ZlaYubYYc/W4BqEJG4styEYlJvjIWIjoeRmYWdYZDlxnV6oWV4gUxC62N+UJF0uYmYYuuXYYe5kZaDWoW4sblZfHCOK6nowpYRy6WTT7c2"
"h2ilmXF8lHZbb2Z5jeBdptmWi3mRiJqRo6CfZYCHXXxghIuSq4SNj4eGfXqQh3PIh3bAinyMkHmEgXOHklp+sl5QiYmk0YR3k4huiZCigUCNcIuWjJB4nKKZ"
"obaFhDLGeJJ1NX5SRpK3ZW4XjrJtYZB/abZU0WxaidZ3hXpub7GPkG1Ge12We4CSi2IkcVN3hoaFf3h1WGKsT5BvkF4kY3+yWn2kY+yEbGaEfGaKb0J8c5eI"
"gHdrjmN/hXViqo6re3SOhod2fYl8ZYNkWV+TcXd4U22KgYl3j9CSTVWHi4h5lUylW9aQY5x1pHGSU5KCdWtpSFJdQ4eSI3SIdVyna4t1XXKffK2ElnNkZV+G"
"oE2MXXudmouLkkqAX0p0dGHdP057cXd5T5dbbG+Le3l2SIh6hnx7iaSebYWcfWayWXCTmHN3aGx/gJFvh3RmqZS/lgGiWnJ5gFmcczVWe29zM3mCo71XonVy"
"VHiPoGFVbGeGgJCzhG4inIJmfbadR4LRdneEdlOahXd2iFWLsqZlq0ajdV+KdHaMt4RmdmlvcZFocWpWdjqPOJWSboxxd4pFdH9AfGO+aXVxmH12YGiQSJF1"
"eY4spblwn19meIaTltZ4mnRFw2xYa491eE94dntSeUw6f1F5gGN4dWi8MFZPWKCdcbZSM32RP4udZ4tBkaKCflWYd4Z0cVg0h4VtSrwmiWh8bs54P2VoinKN"
"xndmgUykUKFXYpqCfWhxq5TCdH/Xf4h4AbbbSE94oGlVf328d1x7fJBoo4aJoIaPvn+NFLWRgTlpYmyKpK2NQJiUhF2B4o5Vu0+IafNrbadsoZeGaGCViJB6"
"zcicHrlnZrOALHo7cKfBe8eVVW6ob70GmGi0qYtUdlN+ZJJ7a0k3k3GTZ319faQ+dVyGf3OHf4xim4FQqW2efGx4rYV7bppLjJCPlH2RVq2NeZuLZpF1g42B"
"iJe8fomHdmBkZ0tvs3NTPIdobHiBKFyihHppVY15jrSBS16TdV14jX16epafYY+UgHOJXZONgIKZbat2oVSDkGNgnX6djpZOVo54pIZ5g+mGao2JkYathbS2"
"iIZuZYOzZJWQdZ1oh8GNhWmKdJiQp1l2YIqPmIR6dGl6ep8bc7qTbIKwk2hEe3N8Wn9hfWlth15ifDVwdK1sUXdVdpJ2Jo5/cILagI15WreUeJl9lIGZeWsj"
"Wk9qx4h9inVvTHmXiHR5fW93k3dXc4CCqGqVZGBbbniFcIJ+NbxWsX+BUpVsiZJ3h4mEY3B5aKVZ0nN7ZVuNa2F/goaxf3Fym5aPd16jXZiibn+Diph/Tn+M"
"cXp1a2xbUHaCYoyme7pUZYlWp4R5eDZVfIm0oGZqcF2iY8yDWLZrhpqKkFSRyGy6SkBbcomWi1RtbHdujXR3g3h/jUacj4fDj5hRi5eBb2iVsHWJh4WLgG6g"
"kYhdV3xuilpZyoqEsKqDj47VkmpxlVe5mZB5iJFsl5NhmiyY12+ZfXpVjmHSe5eVgm6e26uKYpScjoYrcqrIKpWKqIqnkIBzd4phfYVWeomGjVOCASZVr8h0"
"gW+Eq46EnpVqdnCErXqpgo2BjYsreHtQUoV7wdphjVpnaj5+hCyfgpaOvZZKjI+KSoNWfZN9n157c7wlj+Z6c708ZZeDXHZHS6QBdHeteGWATH81wW+YZ2qa"
"hZxukB6Sh2n/dcadu1LQrn8yilSYY4nFZomGgIWYOIGFsnenD2xtm7aapDN8amzXKX5ruJiPVHVre3V4YXhqiolTn252mV+Dd0Jrg319WnJ6Z4h7eY6CgoSb"
"dIJBdFGFgZVTU51Wa3R7Z2x+g3N+YJl6hn9/dq7QjKdxk4ywj3N6cH5bjoCDiU6FmVcjl5V6modwRlJtkGuCsXBweaZsXV5uqGzWh4VzVGxRcYB4fU5FfZps"
"fWlakYRdk1+XhZuIXYujeZmGZXmEuDxVcW5sboSWfI59kGt7X6+deZdaknJzgmiEWJh+i61tgoCnc46Jk3eWX3aMmF53opODVYJhenRsgHq0bm+OkCa5hnE5"
"WEFlgpZok2xibHRXdoKBY3uokm54PCxlfHujZmpreGt5Vo6NiIZQjVzIkJpBj4p7iYaEloOjmnNqhIKWeSV4fouPMGJ0f2qXpWyBPXmAe51hqrOMqmqJgmuX"
"YVRul52kUW56h0NihX55eKyshYh/U3pcYnl2WYB4lLMKdz1ub2QBiVQ9f1+DjHBtopNzfrJ2pGVinWWRbneGkXFzW2RrhXuwo3x3faGBiHZ1eah7k5l9l49Q"
"cpClYmyXcY1howF7nJ+CuUXRlKR9mXawfoa1UYx8eo5d13lVb5Zpe4tyrHSGTneCjW9vjzp7YjGcTV+hhUpvsc/vSXFzM46T4Yjjz3NFg9k9dmh4qU1Wg0Z9"
"fYtZl2V8AU9oZni6yb+GoRWqaKE9XlVOdI5zhXxRZ5y0ZouAcjh3jXl4mYaHfYObc3RRUoAXkV+gg3J9faJ8o2Zxbnt+cp5Kf6hjn3mJe5BMt5SLT4RW7YR1"
"rk2Bj5KJaIiZbXGXPguWb0ofhoEkOD9BXdqec2FqeZJYPFiTTYV5YJW2c3VTnJ+ddE92V1ek02qqprR5e6WAfXyJcnmFU6Zph45+fWy6io13eoyMhFmIf3F8"
"aU2Um3lziX2abomFf5qalX2NfIdghJ58nYBslZCIhHeDgm6ciIKEbqZiWZ6Od3mAgI6Cl6F3hXxwk6lugYmEk2yTfYeFh4qZdHR5gn97mHuReW50m4l9inaE"
"mXKQd5Nsj3NxaW6Xim2Ma7N0TniCgnajcbSlgJqec3d6Tol/gW7LdamlWXGCaNFXeId/L4WQw5tgLl5niH6BN5xyY3UzfiKQhCJ9coXAn1yMcItuhAGekjqg"
"kXafGWxoeUmUgGC3eJCBCmdkhpBPg4lwlHSglxmYg3KOhINigZWliIFcaIeIcpIflYF0i42Lu4TJe+x6kG9ymIl+fIeKYGBseXpdOXpVSoiMnpCCULF9fJ6u"
"YqdhXH5wsm9SgGiBhH02fFGCjHSQhoFMeH9mXInnAVttYHtme3GehIdbp3yUfNhxeValmF9pcetxmZGWeoGFeoKUSZ6vhwaCfH2nhISybaCGplKUeo3MiIV1"
"mZKHfQZ3mHJ9WosBb4KUa5uiVctJg3qJZVadTKeyYHqFWoWNf0ObYj3ChmettahtgYOKYmaVf2pkcpKMfJAth32M5FuQiYnWdp5bdXJ3lItfJvujonJ+bGJq"
"ebOVeYeFoJZyfnWnPHh/MYSe1JBsX3YBg8aDqnx6aahq8ZFXZXdoZolifZqheoeERJOCZGp2gIirhmx6dKa1mauBj0SCj3t1iYuCf1eSu6R1Xopxhm5+VIOJ"
"jIFWWUZvYFmCk7SdHmxg97CwZ5EZsSxDiHdVSG+EbXKUm1+5ND6STKKwoJuZp2Z1iWWGkCljh2mOdIVqk1dLh2+TiXJ/aEilm36Ne1J6Y2u0zJ57sm9msX6d"
"WnmAiXOBfH1yRExvcYGNeHylbWyKioWNm4aDjYWAfVaJenqBeXakmFyLlnOUdoN/oq6Oh2eCe3+KT2FrhmhubYFxgnRhWXaVVE2MnnNvlIV/fX6HnICHiIZX"
"aXuOin9rcJB8i2SCnZ2FgYtvsJKJknqLkW6VhZlymnxuRG6fcYRGiYKfk3t/dnaFgX+DI4efq35r7op6eZeBc0pBWIyLjGeAoZ6La4g0ooC9eIhcgpNlUTho"
"nXiEjoJ1iKF9fo5sR7LtWJq2dXqAZQmZdGKVkHVhwpl9doZtWDlsgKCTkXt7mGCKhI2JcXWqdHmfpmZre1uQl4hvmJ9neYCJkGSEfWODhp5wiHR6cHCZg4KY"
"dGmxelKUlHmcs3BloIpmsIiDdXakkImMlm2HkYyIjn53dm16O49Eeopmap1iWkNciHGIq4Rwdn96dlhfnp1sgX92a2xnmHx8k5lXelqFfIVpbXh1r2JueIV1"
"d1+ghWukqYKdsXmtz4F3eb14gomnmGt3ooB2pUR9fYSWbX+kiTidh4OdgEN+f2R9eMSjiZFkqnaGnW2ViXnMPbGkm4GacH9/AXmYmcd5KJCSzYdQmJ9dhqGw"
"qk9TnmOks1xaDpVzjf+iaG2KpXp2aGVxoziUnWd4dXlidqXoeYOAs4SFWKB8hkKPhnZvkHt7mHWKW3SYrJV6hWiPo3t6fIpymh0yimdwabh3gY59d5ZehqZ3"
"pG11gotxSoSDh3Z+hYWOhKekh56ifYitqJelAYGVcXOTo3SGkU+cuXzKjmSFZl+MmItuep56mYixhoGVhpKOikiZ1nF9lU2IVqBvgYaIgo99h3iKgXOGiY52"
"hLV4f32RgIGHgn2BfHiHdnp+eHyZcHXBboq9e3eCeYlzo5BvimNxr3SQZWyPc4yih36PcXiNd5mAc1hxbIRTso10g29sYF1mg4Ksdn64oYWknXJ7j6eBz3qH"
"hnZwb3uDiUlvhn5/hoaUioR8goSPhoB3e32KVWWOtKKFrYGcbV50imxwcX1vgIaJgnp8f58zZI2FjYZrSot8Y4l7eGmEgm5/Zn+IiJWaZnNzYXmja4y0RJl9"
"W5F+YnacjmDWhYuUj1xqWpFudqWDnIpQelLWeaankUNso8NfgY6bpHyqpneMZnpbT4A/h42MhLhseJiXSrmKpIGSpraVnsCSk6J9Vt+QYX+HWmJDaXuXfnV0"
"kbiFf3xnamxXPnCacYhazYSAi2Q/dGZSa1R8VwGmiLqKdWx2k29UgG5zgoNmZ067nqONhnCWdE1hbnxyUGHTe3SFTq3TkpMrZE53amgBP3uEbWp9cFtblHlo"
"hmZ2jYiBdI4phoRhZ2xlc33Sfn2pmZWYmFN+f5K4AV6DPvCUhmmbqpt2kO+ylmqAiF+Ud1lFgo2dflptsn2MDvuwREuGiZmPtIF7oaB2XUaBXc4Bd2iyuX2k"
"ln6xOb58ZIF4dVPVMr57hEaFhTB3aoaQwdLquGR2epu4uJWLfpUSh399oMN3S2ZTmridinSMf3ajd45vbXY3fgR8cYxuSYFUgnqYh8SEiXmHcWx3hKSLeV6Y"
"fml8fXKagsuKQ3qDhIdvXpSNjHNukIdmcHSHfn+Nc4R8m1YB0ph3b4Vscn6CgE2KjHhyjJABk5VweI2Ield6hXGghXt6jo+DlItfkWt5fGp3fG6IfIWLjH+J"
"fmONZ3yng5W3jZGL3IJ8XYaIjp2QgnuGAW9/hm4mnllZSp19jqKZUn2ClpmQv6lGXY5DeU+biINtgGRKiYeUiKSYhSt+dYl8d5QMaotRlwF9h491eoDBcG5w"
"i5GEi7ZOfG58+nmFgYR5eIaFh0eOi3eERYV5jZiDrJWCmnKxcqJwYnZ/hphIgX5axKeZyoLDb3KCZ2B8ZrV9R3V9h6eJM4eKby18dng7s3GWhVNqjIapkkpq"
"dZ2jNUdmq41yGAR4YUZ9lougpzV8jnOeaXxWhU1qjItur4JgiWq/plhPPmV+KqCYeJlMfIuYdjR9XV1OmYZ8kHmNxneRTZRuduBgdlt/bmV5lXxFgH+yrn5+"
"cnuKYo2bfYWQSJJ+g4FoV8KfaIN2naKGlJOQgI2ne7Nhm31xdXyKVJNnb0eQeIlxh4BrknaEbWGBeKWjgI6QU4VaZmhxhDaLmr9qjHupDHy5eHZEjGpif5qa"
"hHqFiZtwc0pkrH5gZ3iSipmBj3ydT7WAp8trlYmLglOOfI1QhYFrepHPd4V5iIWEfHGCf4ttTWuHfYWWZIqEiIR4e3mWkoGMhoWImplxjX5/gnKVcD9sfI2L"
"ho14gY6VaHBik32nY4WPioKGTkqMW2WKWpGPd3eQenZ8fX6KnXqKhHtfr3egfH9xm3p9iXRih3ttZ4Fwh5F6MLJds459pq6CvXCGhnuIkrZ9iZONlZR9npR7"
"gXt7vKNmc6etgJlce6qFd6GHf4h9mISLaKuHZ3x7pnZqfp1sjH15gnGUhKphhHpvcJ6bnGN0k4B2nkpxf1mIWKeCdrh1mH+KbqSCe0uIjXZKcme5b4aqmINt"
"epKHkodvWnSEdIxbgKp6grF5cZmZRZKTfXeRiouHsH16Yo6bgoR3lZlUkGl/bI1+nn6MhJx1cI+OT4npf2VckG9VWZuKXGxNapNtXYiFwW+wuW6LoGJ3pW56"
"THRjgZeTXIhCU1+NoHyMS4w/hHdvapFUdoB9KqJYOn2icVaFhY2Mnop1UoJ5ZoR6WohXp48BgjqMhnaFjYKEgoAwgn15hIV4hXKLfYPDesKGt5iXAXxzOX17"
"m2+EeHo6c52EaeGZgox3rpRRqYl0gnV/fHiniZQqia5BZ4yIlGRxWXh9iWFg1qyHlD2riXugdpxlkmtwkqCBfDWQhUNmZlN/o42IcpOSfIZ4e4eDYICpDp5g"
"bVSOm2SEjYl1e4JLb1p+fo14d5Bno4V7emV3kbS2X3OFXJHEroWFmJeGWF2Qo3yYgXyTqoCTi6xah3x1griEUWdXpVyHaopDmKOScphpTHF8qXSUs1hWdU9R"
"d76FeX5neW+GdFR1hXZ9g2dWZFu2Y3GRwHVye2B4foa1eI1sW4VLcmR0Xo9Iu4BufY+DiWllg3xsbW0oYYKZaLEuaqqedXqAemd+fF+ISoaYaLNWiVp9cmmG"
"hYBTo2AFiICLdn2OkJuXoIlsinGEiYarZnZdnH9cS4Zvp32AbkZRbLpkd2SXemCDj2yBZrC5k4ibLllUdmRvaFx6eVuOcXhmdXmLj4yQgYGPfIWLeYWCiViq"
"coGnm3p7kImbhX6HhDSVmVI+hn6YioN5ioiBi4xriIJ5XlSNhnK1onmNZLFLiH6uf4N3YL4+iXmcf61de5F2mYCBenSYkFNti7JxhmyhmX2Ec21zclGFeoON"
"nmZMgbJMq3x4dZesu3mLc5+GgWJ5RmS5l6LoqkOZnGRyio6LaFZ7gmaAfXxvmm17iUuejC9zWJp2nmFDe3l/t3Vt2bZ8TqN1jgFmkKGjfISOdZiDjYiGm1eg"
"o3lGaXtoaoNfg3tneW9yj4eeYoi0ZV23eYBtaKaAY5NrwJJwe3q8jL+dtGprb1+crG9Pgl6vpa6caog7ipejmn6Hkluds48oi7Rkgop/rIR6PXd8cX+GgKBv"
"aKVukXlTWbVAhCKscJatonmihIm0fjeJMo+wgqxeq4SBnYHXi2Zgh0N6l4SE0lN+ZgFKrmZEtl6KfDhtj5RnbV50OZdzoH9/gYZ4OoyDik9FpHN7eH4wYlyK"
"fW6euEGAY21/s1eNr5abapaDgH6CgVOFgF2QhV2Zdk5zaqV1nchSfV6BdVNp3HqJnoNsf4iJkbCKsVyVc457g5XQ2ImLdYNycI5ZGCGFuIJ7nYOYhoV8Tl6T"
"jJKFUoGz02eLlFVQfKCdeEtXlqmhdWmEZ48sjYav0XaCeY59c4mfl1XDmYFkU49uY4Rne6NoUYq8g4h2jXJ+hHmCe2w/c3F+cV+AhVBmkGmfkVmIfICIaWmI"
"SIOHh3OfQI2JXpx7ZHiFgYmGgmmBbJWNbnKNtVVXeF90YkyEtn1dYImGT4yTiFeFhqGPiHuldpiNfHOEl5ycd2OMfoQmjXhYioJmkHWWf298fm2TmUiclll/"
"ky+dPHeLY6Z+mZOOn46EaYtjj4GMi2h1gG2RrYSCVlFtl4iyjHBmnrqcUoG6dWOblpSwb3+aRn2Ke5GEm3KxVJdtWFuR0qief3JreLKQ87CZD4DvnSxehnyE"
"iHmIaXqQc4N2jIFmGzWRtjTChImqjq10fXGHiahwnyucn1qCkH2PdU9zkpBqoHdWjWSIfFuwgHp3gYt4ad0rbVRempNok4Z5a3FOfZt0fFdDZVVrd42bhkB5"
"c45pcm93ZLF0SpdcmIRnp3Fpa6dyG35upERRnAmQi5WQfluIeI6kaMOhZaOdd4E8bXhpg4U7PX97ioKDfZaFZXPUkY9TenSMZ4CwS0mVyDiKgj6BijOJWapv"
"mZdaZmB/i75spcJeu3xuhZizhoNsIn6TfmOeu2idjrCOS2prS6rSOTSAbHF+lqNJlsUlonmNW5Nkpxh8gIWMLJpkgpNbq4GDjwqCo6ebaZKg3XGGfkipbJQm"
"Nq6IZHFmnV9Pc4eVkpJ8lCu2laWZdZKojo17oW6GiJp3smZxmYCFgb9mfISBe5mZja55fYCEcKaDcpCEi31UgY5LUXuPiKivTYB5noFvc357pYBZlTxnkqWV"
"b4N4q0hclmp4gHGJeadUyV5yQ4ChaWishYO5S4dxcoeNZX90gYeIpX+Zj3CWhFl7pXWCkI54lWeKdJSAfXSXko6DtmdrXWasiYhqjnxiTrJ4hpWZlHxkd2+z"
"hW5Zi3KOW3ORfheehqk2fnRsSmCIhWKtkWyTgYqOdKeiRHdtpX2DhJJzn66AhHKlfI+rgMOIeH52Wn62gqJMiXZsu3Opf4KMZ5F1Ynqee5N5nTtogrGKS2In"
"WG6brnqBZl1hd42DicmPjxmiS2iHWFR7m5SZaniDjat/f52psAF4j3nIiHiOAVuNjTWRZpZ6iHR0L2Zkl5yPUSx2VnuClb+5X51iy6JtdDlgZF4njIZhaz3h"
"pWVewlyCgrCJhZ69YHiPp3d5iAF5b1BGP3qXjn1pg2MRa5N8crOnZSl+k6ABsKh1kINjMIqAfHJ3l256o391epWdjoKKukN6dXhrkmRjdp2ee51HZorNGHWi"
"dI2TjYtrlIeJZolzB31wUICTYmxHiFCmfmN9qGq1eaT/equLh2J6N1OcuIpZL5+pe69hy35uiHNlbXA3Q4+IgGaAm5eKjH14YHpqrIR+ZJprhEFhjX9lj7Zk"
"QIh6h3GPZZqwamuwjxGPg5p2gYB+eoVWfIpXVpJ/uY9uaaOcm72CZ3R6pZhlf4CWjXlafFdSfmafYv+sTGR6cGuPnH18Sp2ZpoUzbY+QmmqAb4ufdJehQnt5"
"aG2Ee3J8n3TAoXpde2KdgaBxb0yLjpmJoIpCbXOIWYuDSZKDRad1jYF8hF50gl2ChGuSrVM6iXh8aWWSe66Pf4Z+WYGmY219dGOQfI58iIeNY4SChriPY22L"
"gI6Ba4VsaXajg4ilf2ZWm45VgpOYQXOGiKOBk3coUnuKmK53hYqhgo+DfG1wmnOLopOOeXN9ZoV7iGp6h457dIanj4+efYx6bKBtPm6De894haODkH57Z2p2"
"s32IaMD/htKedYN0fEV7gHt1eYKplBSyf28pmGCGfGoBQV5xjl5uWrZcNHw5dUV/gGR3r219X52bbGu1koBt/3yEuLKiXTxti4kBgv9KcoeFdvhDdbmKZqCZ"
"iIuJbmx1/6k+XWl+d1lPhXmoeISMZ6NgunmSkGtLen+XcoF6RFt1gGZ+c5F9nm20hHJrq2GDW5NqhFWVccJ/kKGEiWmDe3uPx1Sjf4BUfHVtRm+EhqQ2XYWD"
"a2V1rHOEk6FprXy3uYONdEk6alBrtWNwqnmVdWh5jJc2YKyiO4+KgYaNrJE9jXeRUICBln+kiJCZe5yaUldzjZNbfnlphaaBc3J+b3oBZImjfHiam22FhmCH"
"jXqMy2uVkKxhr15yW4Btiot2sHyRTqGNgH2NfXRdX4paa4GRe8CWmJdlnpR+dZH/mqlvfa7geXmWYoiHlm9+WGyFe1RUmF6mZZFnbI4rrqN7cU6ofXh1c4E+"
"iG2NMHati4ZXZn9uh2tfc4N7aoN1kWyPjHuhjnmZc5aAjnd9fp5whV1qdnRnkppEeYNnhXiCkoKJgq5voYSTWIR4a49eh6F3XXyCkHuYhHl2f21qVqpYoKBv"
"0n2ykYhxenaBZ391c3tEU5lhbamLd2x9cnZ2bHGIdoNsfXGCpCKRa56BeJp/g2iQspKHammmcm+SW4OERGSUg49ziWuDSYGZgGpOg5J+m3hupnRahaedYopl"
"pLVxgnlul3yLeXFGg3l/oEhkJHh4gHWCdDWfvId4eH2BcJlhqqHDlYc8VnuPhql6i1mUfmGIaJmZlWhlbnSBoWR5dWyEbHWDhI9OYOl3TXyXbmPs2s5yeIOC"
"OIt+bY+uaW52Y3B3fIV6s4a7N4mAen+ufouCjgGNpHmGo3+FT4JlbUyVW6l6d1VxdLtkjYnQP6Ebm3l7wKxWX1hWd256fTZVAU56m1F9AYpEEYN+g1yP/56G"
"h3tvJBxj0IvOgoN0h02XjoV2kIWLiGNoeYOIcmFweXZVgoyLgX5ccZKLRX9zcnV9gYCGf710gYiLXHyDqI+IaHqDh4diXYV4a0eFgHtsmnJxVZ5raHmFXY+U"
"YICSr5tvl4p7eaiXgpZje3h5bYx+U5+Jh3s1lnWAhWO4f3SWhomJSY1laICAfDR2jHl/dZ+DcHZkZo5sgo6GppKNW5ycmZyrb4acqZmPfYVCe42TdIh2fYmI"
"YOCIooN0pJNWPYeEgHNtiIuJoFB7VR16lXCGh4tsUYB5eHaijGYkrYhiR4puj4+IkUp6aoBzeWt/gazuepxya3N0VpSIcXWZplSNh5Rb1IyGmYF5mIGJnYuG"
"Xox4lnZ5tIF/bXOdbohwfoqfsW6gcHB9eY2fdF+NnXaPcXaEcoV3QY+NhDxtd5d5f3JmomN3aG9zaVp7pmFkVqB/in87jY96c4V2qaKsaZuznY6In5W6cWaZ"
"XEp+OlicIVyHsmqYaM5zf2e2VrihbYh1gn2if4mAXE2QVINcTZGfiGV/TIqNkqJ/QFZug15NYGFZjHaOgIqMam+qPWuKpoyHeoR1jUaMcnyojXKYkESGgqG3"
"n4tA34GWbYMtYrSZXJdzRDx6SGVpNnqgXr5db1i0p89gwmZcjGW7ka6xcC+pV6x0rYHHRIG+iYB1flGiaXR/bFpe0teej4awfm+OZK2BpWE+y4qKO1eAjmOJ"
"Y4N1oWiDcntSpl56f3Kjf25zkGd+c4prkLlMkKJzdnS7lXd3ZIdzd1l6bnhpent5X0eImV6QfkRsfl5ugaDFnomBZnaJc3N9fKhWqHKNj49SqEFbanZ0cIVW"
"dN1qjXBIroGgdI2afmhFTnefu5WQeWprbpOlb2SQbH18knqqGoCYb06YqCh+kGmMH2GOOX2KeX9wq2d1cs5uQ5BVjJeJeSRChG6caQl240B9kIWcjnhyAX1m"
"go+SRjuIMIWGZ26NNToqlYN0gDZ4klxQmmxWbTOEkUiA6qJ5tkJHYpiTcqJKZ39wfD2jATyOsYB4gmrAtmkzeHwBe/aTewFw1YZ1f2dhZYJci46LfpeLKYR/"
"eYF9bJe6dICBrJZsinmKjoCLhdR+eJiGd3VsYoZ3fnRcnGRimHl3e1yqfHueY3qAZI62LfODVIODoYSldJGSfohtiK2GT3iYyYxklFxVfISL4Tl7iYQBtVd8"
"a4FbgZuEg4+jYYuBfX+VhI55fZOZhZWlgZeBm6VdaXOBsH9jgYFYhHbLYF5xeI6IbI2AdoQ5cn9ziqF/lpBta3p7gJ2aZXV+vJGofpdvoat5h6F5hltBhX14"
"gG1bVn58ZHGEkWRadciseH6wo3ihcJCchISAZnFmaI6df5SDjoxQY1eomYJrfsR1jld4enGftoeNtk1+Y02PIbKI04mCepmYbG95g5qGjo95OXOBfHuDWYtO"
"XLZohX6OgYFwiWmEcztgpH9/lKZxdJRenYeWcVaBfnV8oppxe4E6do5LkSZtXpSBYH6FtwWAaZxVHoRywGuOR4yPX4LEi4mCT3FbfHZAXmJ4eX2DXpyQiJBo"
"hGx4dqJ5e22Thn2Gg4OipgGAaYxtZI5Mi4Flf9yIgn98fmRxfa55eG6Pj5V/eYinjQFtaHRnPnqOQIuNj3xfmFBtbICHj4GXcXyIPlqr1nSESoKSd36SgYeD"
"jI+reJYGdIhsgneJfw19cHeUboV6fHiKgYVih3R+e3aVfXWLh35/eoV8jXWAckpjiJx2iJaae6pmnqWUa3KlioZ6nyaTgXmSV2aJhmlXdnVVYZeEcnFmeY5j"
"k2iUKp9jtGl3l6F/YNiehDGBgmVmN3dQcW+ygX1ubpRlh4yDp7V5WVx0dKBLil6DnWNyRoZzlWmLdHaxk3ZueKZjupNvkJeai3BVfZBDX4F0iXeCjlhhhpd4"
"k4dccW18hKBqhH53lnuSg3p9aG1pg5+Wk3aakaKjcYBIlo2aY4c9coaNd4yjdIOKZW+4ZJGEf5CCaW9pf22fl4eChWqMY41+flZ+XF+qPW0nSZuBbaN7eWWM"
"WUCVY29qYW6QlIV3bZ+tgn9Qa3SLVqVcXnN9gG1qfI1vhIN/iY5hfoCFfwydfJp+l316qptVgYGsjWl0XoNLZo+ugKd8eoWpcYKZii5RcFx+glmVaG1eoc2K"
"foN8bneSmHKbkYaWoD53eXusa3l7aG8TjY2dDahvgm6CuHWXYnuGQIKCroKIhXJJoINqUcBlgIxfb2OOl3l2not2hX2RioRzfVuBbV2qhnZcmIhzfG+AhGxu"
"f3ljdouYk3mNcWpSgYk6qH2BcltYhMtKk1qNe3uFeW1Db4mogkGTe3xmeYySrDuYfKKSbW92bnVEQIR3VltFY4liiaRzqaSIc4aDk39egqmBgYItf1g+oIh5"
"dX2MnH9REH5hgYaKhYGKc4ePeYN/gJV0mIOGlY7Dh4CFf4x4esmVc2yEcYpuW3JYYIB0n4vYfICJqGxu03YBUo2Hhm58g4Rud5WGqol8foJ5gY9vg3KPmJY0"
"entkf24cj3F7KoKfVyiae2CBcaKQbFtudEV6idiCknF2XZ1mgq+LcYBhk49+kKR2gKKHgHfGimh1ek9sfJgWtZelf3OEg4aTa4tth5OLa5GNhHyDaoexWIZf"
"fIF8jJqYgnxZimVqboZ7hax9e3lwdMCAb3yBPIeVfniVoH5/cZp1aYZ1XHOCbohdYpd/hLJif4xxpIR4poiBerSKk3mFbnWNeI5ogBp+gHR2fWtoeJ1veo5u"
"gH54fIV9bZVqioeOqnqRdFqrfn6JgZeJPXyCe2t7aImqioyboICPiIiFdZGDXptMVmtMiXGNtYBteJuPU3mdfYyKemain3+FeHVDaIaDd5GSdLpzfoCLmJ9m"
"Y6mfVoOooI+MgHmTmodae4Z8fHKccVF3F4t3jKB8iYaOhXyLin9pgmadnYlkZZZNeFnAjomMU3aNfneCgJFrwHiBg3R9Vp2TTqSijpp1j3loiYCmrKOHe1Z9"
"mp2Hj4F2e327YnaOiraClXKTa0VysGqBekZ/P6uad4SKafJmjZaLnGVit3asuZnVXnBsVmh6knhylY6QbpOxcX2pfGbBa25ofGWTco5aaFCEhFSqV2kwHo93"
"dY6MdIF5e4CDcZ2fXW6IiZ6FS5J6fJV7cgFsdm2OeYWJw4qGmKGuWoxDXIKPU2t4g4u5Sn2Hsba7zyJYmXGDcpase2+YfKqkSJdoeqNmd6wYY4aGeXykoH+S"
"lFmPaaJdUIdenH+efHV+vY51nZl6UYyUeYF6SJ1zcFluhnmngohzdnCdf2tWhZadgDpnen9Qg3iKdWxmfYR4koKAi2iOknp6caSVXWaVhpOAY7aWswqfeY1w"
"end3b1GOfJ+HfGOVa5eYuZtqe5RlaXWrlWR0gWltmaWNloExbXSbf3lGfJUfl0F4anyDj5Jvd397hYhvhXxriK2PX3yLg5FMPI53f6Z/RTx0Y6hwbW17T1l7"
"jG6vb1Fjqn18iljbfIiEZ0aSjI+SZIaJR16RfmdeaoGlXzh2XziAkJW1R5xaiJB+Yac7lHlXjntsgmGxc5GJnYi4chGVQYJ1Xkhg3Zhrf2lmq620bluiaYFQ"
"sVUih6dce5ZrdVJ0hsR3l5hXaIdispeDm65niG17qoloc2uaiICfmpCfa42VS4qSRa6MgoF+eX6JmJPPjWcok3+1eYWOeHqBgJiae3ODf31TfoGKa5KYW09x"
"g3x6bHtVwHFnt7B5om9kaJN/iIpFSHdMkH+BkqGkfaF2TWdNhJ2Ia2lzk5h8tY58VYKwAYNgUXjfh3dTcIlrl447gJBDgIN6imiChH9rdbdrjpldWoVqVoiR"
"kHeXkWJnlmaPkX6bkmlsRHqMYF0eWH1wdXSPZJKlnJF0i3/BgXxicIFyjHBzb6J6gbdBcIWIZ4Zyh7+ahXl4hGmWU4x+rGfQoP9lmn6OgYNNXZd+joKZiZtn"
"jHtxll+kXnl3Z3TFd5yNdYOEcJidkndufmvNp2VYgZmBgJhoeoF4oneOlH04dG8Zln9xh457XGOHjXR4gWpvi4uHhn6Mg41pa2GDp3Zubpx5iG2bP0xEk3Oe"
"bpJ4nJB3Pq6nhVZ4eYF1ZnmbehifnHN+cXCBdGyDiIlabZhve2qrgYxxb4xMcTmXeIeJW4RpkoWDVnBkpoiXU3h0XYKWcpSPol1tgHeFsnuYWKFbp4tzamdG"
"joOohEJ1bHuKjntMOFmfQUdcaHSKUWKegMWUd2BUqpVohNZbhm6BjnV+bz5qNmmAbX13TomIgoV5WxmZbaRRm5CAm4p8ekdxmGOYl5WCb6Sal3ZuhYWJ0W56"
"tpyRk1+5qItyhoZVv1Y3pquIb4Krd3N8Mphcho59OEuSmIBxV22hlnx3rEF2gZywhZ6HoYiCkX6kL5FaeDu7iWyN1IXJ24yfZnOUT0FdpXmAiW6OoJl9hnmV"
"aEmeXyYi85KAezNTo4ZmfouNSn+Mj2RpkGmWkFOQaoh4glmHfzd3e1OEf5x/y3SCeFqAj2KIg3U4coZCkHqIdn+LcKOBanuQqHmjmIl0klt7nK+Cfnx5gGWJ"
"fC2nV4KegpugpYF5gpGKiMRokHdxq0iCb1uKSIJpSY5vb3t4ZI1dkFyvhZWUb42HamSGkmKCgWGEj6U9aC5qf1uyl4N3ZE5pksN7ojyDRk6VX4dxdBu4k4Bb"
"HJCCeamHh4HAnH69e2eAkHFzf4mTiIB8I2CaZXuS3Y49qHNDhmmSjJSYh1lYboyWkbx8l4d5aXylWZCKU353Y0A4kDWFiaqaipR5WJ9uZ6hxnF53kHBIVZau"
"pF6Wgz1mXG59bIOQgKB7iWydnpSFb4I6joFAf4lEXiNOjauGcGy2XGEXPHt+aZF5gV48bba3WaKPdXNonm/Sf4pNektsdHCecEmmnJuwt2GGYnBsk4x+mzp0"
"nkSDmGyTl6WlaJVtZIacjb2PmWdHqZKfZrWAkomAhTFZg316bYCZwFSPoJbybHBweoplgkujgmM4u3BXeMmdicejjnSPlIV9hJJycpt8fZjCjMU/c4SGnZyi"
"OnZmxZlfRFU8jYC9fJVYfaNVhdiRgpuLkIt0AaBiueWRjXc7Z52SfIKhvX0xfJF5dXL/jm+fZoVpLYNIdIGFAYdvcpp3uI6EkpyQQ5nUOIaDitas04YDnFBz"
"jAt2lGIbgShod792xbJghZOkc3leVohE3TZuW5hqiXxGbncih2U2Zk3WU56Af6OVbpWU/31dU1apkVJwd/8TRYlQNAGGrZCtO4xUZGOHeXADcQ+WyZOXnZaC"
"gLC6hZdLom2WOn98bF5zupqHbU1Ca3s3g3CCdnWCoYR9eoRSiWpAMD+08Gt8hJLL5UWFnXmACqhjoE1+gl8og3yKYZ2FWKk5jXeTZ6p1kIqRgnaKjZ5lZGGP"
"6W2Qh35ZeH1qgHaLk5F2ZpB+flZojIKRQIJoaY5tdqBqlWiFiEZkl095f2yFYYOSgD+jXXSyccuXeG9UfXuXNZCGhplAYWt9YYBZno95kpGRiVKITJiNaVV8"
"NHmWZYEBfUuCgQd7MT62gJGLQG54bml7fnd7kh6Kg1V5jFxmXZ5OkHRcP0ZlZnN1VpYmj4qcZ2OSsHJRz2XIb36XeYhDf6GLn3Q7cIdzT3pxbWtfdVJopCB2"
"ZIWKf39zRsmVfHSGip+ToeZsc6SijnyRlnqJqJu1b3qFZ5p6H259g3BkjbKfm3aCakGTbn2Gg4Nbo7Z3oYGDfYd8ZIKaeIh4bIZjhUV3dMBUqndWX3eAdouX"
"jYxOdmGcaJVvsX+TS7SLrICfV2h9bh+0cVOAe39WZHOQlmZ0hn+GkGONf5OiepSGqkxliGxPUpBQd4yDc4OTh3aKipVgdYJgZWldb35+ZmR6jXSFgFetZXGh"
"aXp3hnZtYGt7k4yLfHx/m6Zmen6Wi32hw5GEXeRpgXSIhHOLj4QBZZqHhIFxfniBinB2ZXiAd46TekSHi2CqhoF/iXmBc1t2jpR3egGHnXSWeRCbfHmRkZZ3"
"kI2Udm07d39+fHSNjH9Th4xvVYVlhXN2W5KEc4t6kqF7aJGJn4J2SOKGlQRvOmWjfmR7mMwBVf//SVRd/5lXSZSNkfvEBG2NoQhxYWUfr5aKRWCSiTvIW2qB"
"m5KUi346pYyPfF52rL1+jgFCbH95XoZ2jJ5qjiCRtX0LTolcXIEwO5pxd6MteoeuirSQTJqMe46VmIBeild6jJl0gXOae7GRj6bQmm6Rdae5f4JuDVSQrIeV"
"PrpadYuYPnx1V3l2hWSFgaSwlm+zrHuIno/EXpympoy/lXSep0yBlLRtt7Z6gD9imk+OuKY9pkR+In1ffYVzsGFzjg/BhW12e362PHJjNEeglFl9niVldHVE"
"raCSj4War15sgIGKcrCCZFNce5JrTzp3e5NyYmmAZpN6fmdcaIRCjmnkm06CckucbKABkP+DLCDRaoZuRmqJe65Qe1mVfUCjAqeVlLFyZ4eBkjV6dXpTuK5b"
"JHRYvsZcpUyEg51J7NfJingtokE0VSGdhn1qeoWBf68tlY6IfJKLEoyneozVOJZeNIKigaMjDQGbSQNMqoETg3B5xm6MrXWbiU2Va5Vgq52rc3p9bYBxcZub"
"aoR7ZHSPZ2qJt5akorerfoBZfpZxdYZvo4vLnlKNhYDDh4hyjoPfc4KudaCL3oeJkW+IVH2OoESBbWN2glt8cPbEo5Z7ho8cZ7SFZok1hG5/EXOZsJ9niIGD"
"aX5ykAVmu4+XmoORWZJic2Bm4YTAbno6LTtDq11+r3+ZbYU3MvGhGWONt+Vrj39+73t/ZExPL1OtfKFvcnKRo3iJ47GnfX1VzyxiYK9mX0KN9mlkebOKUnxi"
"i4uS3n2Yk31vb4deV4wcr4GJ/243eV57ipqRX3fXCpVVfpGfdZ2Zr0aTkMtvapKOQn5AcHF6c0GGfFZzlKCmYHqGhv81U3iEEWFeeGGfhl9XhFRhKkmLlEh1"
"jWeAVIicd4ujiXGai4+LhH2Khy8XnYZ+TF9Ie4hyYH9neXdyvIOhjoV+inJ6wWCsbWhQg4t6l2BEemh9czFYtSlwZ2uQe2h9cMFcmHcqQWF82L6Wh45zfTqw"
"uIaHYo3If4V516Z3ScKAZXxajlUzorVHkn+IKppajX7LjoSHfoJsgH4wgJSiV4J+lXKStgGK/5aTwSOfio9pKJx1lGSAcKZwglRm0J4BVKJ0lZ+TXbSbg4OR"
"qqKOf0fKnlGSgJeCe7CosXtXi6GUjYu1cImOhdKPcpQzaY1NzYZ7fKt8AW6be0RZvsTKnql+WIKcx2GwtAFquotwYX5RiYWYAXESbk6DjMV1oIeEn3uohYyR"
"AUJwvpyNmrB7lbpemHZ6qp0Bf7l5uymd7mtbjmh7rImTW3hLAWnAikOCiXF5kI5IspFMXXqXgpeWjm+fZW9/UXabsa1DJDaPQYh1R2qcnIvDVoyQAf6Dg6HW"
"vHNQSByBe6KDgZCUeJabiXxzeXxednB1f4Vog4uDj4KChnukdHuHiouQc2J8c4CKe5Fwjkdsb4WjbmeOg111e3izhZZ1gY6AUVhDgnurhYasj4V3bHrwkohv"
"i4V8hWmEkaeQj3ajhLN8iH6cWJHIlJtzdEqVRHloc36KYoijR2RpsD6ScpWQlERtuZQ/d36ASnREiKeQD29Yb1Cmy3und45Xp6eicJWHhZMjQniskJVXX5hV"
"gA5DVAFQcS9yd2ZsOFGPl55ne3qKs2p4EX6iosF2EItvSRNob5aSeHR9hSmdnXRxnakzQBOri7BBcm2rZpw4kU2Ta22TI5uVkmwUrH+CWXxmgMqKMm5yV5ie"
"gYm5oH0gVYGCWjaddaRTU6DVmZqPkF+eSpafXYpoja9XR2eLt4Zse6duhMZ+OVSAgqoVdIQNekoB/1aBbiykAZJphIOlfop+fHaLe4TfjY+4AYmKYe1lnWVI"
"c5+Xm3B07IlsPoSml3V2kJZ1n6q+j3IVfJgno9GiPVFbkahob2k3AQuRjXOQJXROjoBmAXhLaL+kh2d8WlqjfmxSO5aKaJ+OkFdbp3evum60d4lkg4HEZYJ8"
"lnLDYrOJsEKthjB4aW1ZcXE9eW9h202FXJeDZ3dqe2B2ikuUdMf0fEtammGVd4SJj3qky4SBlWCTnnOMd5KCmXBTm1NUcqRoi5+sfH+Tl3dUiEeSo15KkIWM"
"ZxZIhpStrWhVcmB4otuHiXvagopKlmCPd3mMc6KpjXqaf5Z6dN58ZH6CjZJ5P4FPZXByfn2VKXSCh3UeiliAYIlqZnecb1OFZk52lTCQa7N7eXppcn2fn5+8"
"end3bHOEzYinfnVnl8a6fGZjTUaZbIuEtpCNgoqCUot7lHmGlIx4c4uSfZWgnXJoY3OHjJh9eXTGknBnNJCHKXp7h42QdIBvdxoeYGhcWktoe8pDMmB9WHik"
"mJOpPmGsjGKDdnlgk1u0iYmGdl2uZXiws2F8XHTCeFJ2hINdioS7flWCp216lIdtZXtEl0uPeniAeGisk1pojZYZrcF+nYRQhWR8NDWio4uhiW2GqISKi2FB"
"onmglHtwh56Ek2JDf258joWjeTuXdH9/nk2OpKF5WZVmAYGhkYRgd1ZKkGzbTXF+l0ihlW0jZXdXnblP1LqErXJxhlJoaomTfXx2koddiF+AfoSEu4d+iZNX"
"hnNIhamsjmKsmXlwlFeVWT6Ei1SNXoKeTzxPjoGJm4GmiHGHXGpil65ckopZomyAemp0g4GIcml5NoOJc5mDQ3t+nHmEpYZieHi0gYhWoGaPkYJnfFeWjqCK"
"hmmdgYuugqWdbnqHwItbeoKGMlgmdm57k4x8cntgXpCKb3lilX9Gepd7QKJNV2vEm1FuVX1hg4/LS2mFSFaWXVark3WMr7PxtqCQeLt0P3yjaYOfhNaUy4N8"
"dqmAllPEtKaROWxxb69QcJWqS3qLgm+PR5yBe3ieZXJ+r4Ffu4OkhYizpJFaZaOVUF2TfmJzcpqjeWaSdZGjrmKKb45iXlx8xOrZb4OZlbFccstuiXxqineM"
"ZGqOkoiKiqmIb4d6uZN1hIeFeHp2d4GTe9CCcHOCdG6mKYt9hH9ebX2nX4phsISMhoF6bHaMYIqblYB4dX6NeHGUfnZHk413gYdyTG94kWhxjnhqfmyOprQX"
"g26SXSAiUODFIWh6g4SxZkNthiA0o4NDY5xraIBSj020jIR0kcNxhmBy5aZ0pKmAhg5hf5OkeIGeqY1TdJ9/UAKCinhNgRl8s3i7lG5ngE9rgIKFhsKCglJt"
"yax+k899ym68Y3JqkE1ugIpqh5J0c7d6kpxKkMl8rG6RYZRnZISliLV7nmNie2dXeJuIiopLg2ihlXeNi4f/r3qthLWBhXRNVXZecIyBdNB3XBv/aXNyiZKC"
"Z7NPWy1nZpRx36SaZIpkkWJdhoWDZFZ5g5OXVFCpk3GKfH2pcrR7dG5+jWFlfIGHe4tMlIE/U5N3gXF4jYlrgYF8enCLc6WGKGdWYpeLaGCFhnWKcZeAfXh3"
"gpSFX4aceJOEfIQ9Y418f7RKi2com6xqe05stZY/gLFBNl6b8T7AnWMu52C4kFiiqDkTswGIgsV0cYsBr3aqDYJkSFl1bFp/oraHT71VG1xhTDWYqqppAaaU"
"ZqulQbKGsohaeXCrk2iYjmPQlVbjSsFtg5quiFxmmX9+P54TfYqFVZfBt4SIjnKvU3uAipGQkoqQnY2IaYtfbXxjoJI4d3i0V4Kjn4apvLiUP3trUULjT3Fo"
"qIOGiXyPdJtvfpSVoJfOJ4GFgq3ANcyhu5ZvmIaLVHiVXW7CZYacak1ejY5tMFivluFToIGLPDBMRKOAMK5bXpZ1g+4xg5q4j4h2pYGJaU+XW4lwVHBJ0G7I"
"oIOHhltcUmNxprRdkVpmYqiCQKOGbqqDbmaCkQErc1+ejWJ1k7hxfZi9dXqJiHSCg6h4hYOMe3NraIerhzSMpYuXbaOcfmGZgWm/d4yUS3p6kH9+R47PcYuf"
"g6GCjnp/1mmykqCVkoCWhG6uiJyYgoWrerCjopeaiIe8XJJ4fYl9cK1+gW48V3WSedB0AYrCg9t3eAGUkqGLpY1+m3xlYI2Ql2mFoEN2UKW5e3Sr3ZGynoZm"
"ZZ7FeHhmmA4TcL5vldt+foh8rYDrh19nmlipiXq1Y5VkcnpohMKeSseoomplAS1ndYmdeXKMsnJjdFmZaHhUpYdtR6ReTISPjnl9hjqeiGKrJ3iEfnyTbouc"
"kc+cXItfa6NVR2B6d39PoothxoiDomkyeJq0OKFRgHVdbqdud3Joi3NyXRVakHPPYoKEYKWCm1hMiytVlmx5OUpajFOKeTKgn3+QpHF5dXBYhVJsXWU5eZmS"
"l46Gdp9TYn2AZ4GvZaAxZYZNgGasioNygLmPdCxZblx0fG9/h3aBgH+WdYRzlGdoQ4RafXhfYVaAbYB2gUNrc3p+onJlenaTgYxZTmyHmH+CjYaQl16KeJ5d"
"g06PXIR8g5Jug3SBIWZWal2kl3dme3qSfVOSn4uDP1XEe5isbm6gcnx+gXyomGZ3fU1ZUYprbWZyWI1mf491PauibpOoV21ZdymEnXVpg11gRYo4ZI+0cpcB"
"dj1FrbxknWx+bGeLmkZ7f2ZEbHVfZ3mjdmFrg5GMhP+Dcoh4gWpjslF/kpw7l1ZfumpxajxRZ1gBkHl8eoJbiTOwa6Cab75kjSFxd2B6b4F6w2V4d4xwqCqf"
"jWplm5WVfW1PcmJ9UZJGXn+Flmytho6sjYekkotW5ZCBiGBMdVWJfVePlFPhlHlWMm5hgZeth3ehd36Ya3dgkoyadXmUYG03TFd7gXxvbZKakXKFe2E9c5pp"
"g3pMeraNCkFkLYqOS5GWl0KNgmwqbYCkZnuWeoiMg5E7YXZ1Yb1xgWwGc49dLlFpgn6Mhncpb22Vdam0lmdubopmfoFoeFuvbQe/impXOiSJPDyFikjTYpNs"
"Q4dzOmtlh0tuniZUijpQdlRvj0GGTYBGf7uGh9GDkpWPe2N0dIiJl3lqiUiLg36MdDlsin5pyWhkiXFqeI6adnNQjYVnemqFbx5nX4mKf5s9Y0nipaxaXJ9y"
"fouJfIBKJFqGW5qIYJBmfpN+qWJwl2tke1pwfqttmJuNc0iDqImWfFeC8G5QVZyBXGB3gni1dZ1upndrVURtfYhsg3Fhf5pylH5/TapbhHlvcYaBncGRgGBi"
"qHR5h96KRcVkgZOmlpOLlYFygryYa56DMGuNZIqLSn20gBSTn80ygId8bY/Ea6hjem16foFqiM++inw1NHN8hVNscpCYfYFnlWOerJGZcKEOeU5QbYNWl3t4"
"Ck94i1xzUmKHkFSakl5sjF6Vf3+sp5iYch5wmpuUsZGlinOLbYRxlnFde6Byp3x0fTVtfoGkhm1kfYapgzh+mYqQfomIlHyZlHZ0bbJlcZeMnZl7eH1PimeI"
"vo6Ug6RqaqGPcZFzaYCem3WYUJ6KfKGdf8uSoF19h4SPY7SDh5x7bn5dboqGfTGIpLmUm2WQPHqnr4SEs3hZd545hDRUdH6Cv3WMHJN5krqtc2XJao2AjZKV"
"jqehZq6bqmidYpydgXOofpGQs6N8R4SLrm88Zn6VtG6Al7Zxb4ugXmCB+LB2jJdGg3g6cM+7R1jOn4+RnHSdQoGNrHV5QZFZHJiEboSusF6WvUtWcVQ8fI05"
"XbN4eIiAfW6jcr3Zc4V1eoFgre9iNmCyiXthQolWXoIjpWuAbYhveGh9nWluu66ELVqAV4JwX01WflCYgSFxgXd2a2+ybZmoWAGycJ6Esb5hqG+Yg7zCYYZa"
"hJzMp4t8kUCLtISWZWZ4nmpUfZw/jVi3YXuieI4ttobXepdhh7aSjmx2cY2Afk6chYeWj5aGcnuOcqdcf1FdfnOElIBui3mpg4uWfYFxdHpveWuXUosXh3x2"
"pqSBhFh9ln6bn3GAiJBvnXyebIJ3lIu+jXBCmISFazd+hl5jl4p/cnqLZzdkfExWq5WVmHuRcK6jezyhRZiLjISQkG5/b3iLmodtdmSGh4BPbZhqgLuhkn+I"
"03xZeJGVj5ppe3uImsa2rm6oa4iSfW6EgYmlk26bZ5l5kaJ/d5pucI9JoHWVWaCQbKKcbXq5p1pMUnphfl51JFWWp59oV26cX1tgmVaRSH+FVWmCfVOHlZeA"
"apNhXmqIhJRobV1mXYCjnFuIhmWOblZumIBnbHKWdl9qg4hPctqVg3JnX2aFkpBvgmyuXqqX41i8Sf8BoUavzNlCmUWhloox8nxoO5Z8dWZqY7MBb0fD54E/"
"Xld2V41UwnrCP5kqw4uSnJuJdW9jTyB3jW5fT3/Hc3BjkI/ccM6dkU65lXqUr6PSuuZYxw+Q0LlKYId0cHowcIV7bmpqq4FrjYt5ao9lQH6Hjp6Ne3OGcXZ1"
"Z4swmJ5ZgIJrn4JdmJaGcG5mvHqCgHg+Wnd3YnpzgqVMj4YwcIigfIx9c3RVXnVuWohkZnSQQ+JVioxZJWGGgBJ6d4taW6N/kHqFhLLDgYaHjYuLp5CjfHdz"
"qVlfsZNdz4iBd35ZbnXAjY17Z5OZepN+uXKwaG90kISHo32C7KChpW+oioB6SoSFsEGgh4iEa4mEv5dJSbVbuMNym4hwlbiVcWyvbI9VeYRgUEaEeY2HgF6N"
"X2KDiH9jpnibg31Ldl68jHp9aIJabEZxlaIBvXGoVjpIgWKajFw+rJiTbM9RanKBoFiKfX1IooeZXp2lhEuWjZtyp1d8pp5LuaSLl6xYcnocYTK5yI9/fLZp"
"es5+PSzJjoWKbpCJgoWZm2zEDW1zaFJ/g3x/eJaQVa6DI3tDK7N+XW9ck2N4y2OJX2ySNlduUY9xSYKRmW1dnGpnXOu1X2dci2Z4Y6orWyUzgLmxp8tKPYqB"
"1kqAnpgqgqd/WUSidL9ic4O3VX1WfH975YVRWUZ9aHJ1Y48Wc5mLWH7mV5dfcnqVd8m6blIBVH5qsZunsph9Hn+Va5V0tYmEpJi8R4G2emfIX8xXnI4xsTeZ"
"lg1YZYdek6XOib2AdTqOUXSepnBskoRribSch4B+e32xlnlyFko1iZaYwnlQYJ2JaEaiepeosmJdnZmQh62QQoKPdYl+SHdzs2hXakeMai/IXqhMcollgsdy"
"ostnnpR5gZehi5hzeFexgpSugGKpg71uWmaGeHOdS6ppiGqAsYRrZXmUc2dvi4h0uY6QUHVWVoGWZo9eap6Ri3NgTJFdsa2DaIZ+bVyMk4g2dkNnbnlplKCT"
"Vk8yjH7He0d4lkileXvMhnuNd1mOk22LfsuGdG2WIWqXbXSra6B/dxaUYmABbXNmbnmCcKOaglR/Z2voaq+qqY8BpnGJhWB7WUhKf2KAj0+SjIWMcoFZlWJk"
"XXJZb3d8UZhXp3yyRDCBV6uJnK2VhY1/coaCZniNl36AjJg6z0qEkmKMd5ldKLaRl1KwiYefdqxzZ1WOTIvVlHuePXVMk5LBdKh4pc9xSnCpsZuFeqhQbkGT"
"i3fOgpCUbxIKg4K6lmZcg3afsqWIhtySmIeRXltfg2h8l3VoeCKKlXqNd5plhWkzj3Klnag+hn2ag2tUkpKUSniEVyKTkIaxbYy/fnlqVKBwVjqUt6WDcnBk"
"l3YosWyofG1tgXZVe3d0m2luaru0hXLIYa+ehaUwiHy7i2F4iWSeb3uKipR5c6B+U4l3bZycnHqBfGmRqHSJZIt5h3mFkbFpgV+BXImHTI9DhZFLZpQGjYFj"
"ZjIvmoJMgYmBaZqZbIhVHsR9gpRyfn6Ue1ByXp+NgICRW3Q6e3dziK9fHHZwn5BziU6DUpqLjk6JSn6IgWlgeAppen5XfXGFY2hrb6N5PnGKcn10cMN4pYYm"
"i5OPTJGCLk2CgIwnfW+9lJGNjIZPmGd3joFUjpWGTU51dmxhfUluRzuLg4pxfXiAaXx/fYSQfIRvcXqDkHt6hnlsgol+d4Vek5CEgHt1cX2QaAiOeIhkkIKR"
"lQuHkJKsj3V5lXp+ioGvfHvDg3xTa32AkoLgg4p5dXVneHd5ip90d4RWnaGIeLduSmWRfnOHo9hmTJWSdVeCv2iFXamfl3h3lWOCYD9fkreVwLuklKBjjmCF"
"hZpmtHmkh5l8fXSrZ2Buv2qWdo2WqnSgi59TrntmmX3SWodz1kyAgYF0bY+Mc5yUrp1jfKNag15vlspkm5CQSHxHgoaHNjyDxpSkk6u0b+leIz+uksOQ5miT"
"jotthWZdmGhaDX/bj3FHnoWAlzOqS8aAS1yIK7SLHnmr7npUZKZ7bK6jlItqQ33mpUM5bDd/m3p+imeGiGK7jYByfG2Qh6Cmk8iIjWVxopSHjIyAi4lqnHFy"
"eW59fI+CX3p9qGddgnqigXqwSmWDfH2gY4w9lH17ml9nioSQhodiZ36AhG2el4ySiaZyjoJ+gICQuXg+mpiPnoqy37qTf6qcuKmGZbRufVSVfsdBL5WSiv9h"
"fyh4hGi5npGVk5Joeni6i3GBlmCmY4k6RJ+Nk4VadciljgRPwrfGlZI/jZJ3g46ap9CBaLtPsiWgdIGcnW1GIzGVjVplWyWYaZ90hG62sGivgmt/fJp3cJBy"
"hIuJmVuFfYKwiF6Ne4ZUbnxtgIFyoCaKbIBwiYSNf2eTmZunVaCfr2VtepZll2vSlVqCipKEeXeCeYQ0hbN6fIShcad0pYN/ZY6fgbaQaZtZcVOhvB/GZLad"
"fnN5vrxRAWxbR4qFZnZDj3EnqDWgQmZCgrmCoTUwto592YSamXG9laS3M7tuhZBrnaBXqK/2Y6+gQY+UoFWddUF7S7mI4ZQYSpQMfNySKIV4qwFweGxyl7G7"
"tmR/sSKTiaV1d0dXo3yWZXigkfNLYmjkd6uPp56tol9NaJiwq57kiIZJgIcykXWUOIuRbaBaXbmTkHiAUKG2to1fYKuHnZqLe7tMPo3epXaJzHuXs5dfb3in"
"g3h4anhYsLWqk3NZfbG7H0yWkLKFpoSErXqTap98wKBlk6l9f59hkok+d4d8f4d1WmZ9cnqdv21ippaCfrOqWmVuk5MBb0lwZHstZHZ8mV6IeaZqgpVhj4Je"
"i4lkfq90lJVJVXNgxI10KpNHe02BcTHogGJ2joHLYoGYUmu45YSHwxydi4IBh31Kfo91Sn9wjYySjl54gbVpeJNPSXCANWGhdI+EhnmAe4t6d213eqfiR3eU"
"cYSlaeKWwalRhbCPj5AXgz2BFp1zd4N6d4V9N2ZoK65EdpxfbD57s41EcBiccUFqeYbASIieiU2hh3xylP+MrIZlk6KpTiFoWnGoj42ca5+ArY6Ed32zn1xe"
"e2l7gTdPZlVZhpoVO2GlpRU+cnexqYJ6jKxixXhQfRNWjLd/mICGjISCZ2R7hkyNV1VfpK6VhG9NoWeKr61Xo5CUf0mAj2WKjYRSUbZ2OHhufIGfjojMoXlt"
"inWkVYVVq2dq0Xh3ex3iXaV4g6fbeZWWa4tyapPAw3uRoIJ8jFhSi4VmqYLOepSXi2eOop6UcstXoJ+VR4qEkrCsf4Kqs3FU8Fumd4N7bnKUgLWlqK6TkNC2"
"f1+3abuOjXMsmDqYvJygRqdmYMaS0GrIbGxsp3pJg6p5cmVuVqKQQ2KPkImQfXSKjJKdgE1qfr3BgY9vc3dVjIhUk5SIkp5agottporGin3Bc4Fth2ereYpt"
"fIvQbWaHmYpzlJdtfGGAqlkLi25pgYpMcYZfq51nnmuGiGRbpYZ0ioh9UoGRnot/fXuJhJ96h4qCibqXhaWSirFbg4eLkpahenOUjHeTe5d+doJ+RH5TbIqC"
"rF9Heod3YpVwbn2OhIt0hIqEe4p3bpDlgmeCmoR4fI5+qJlsdHiGeheEdEt+lkAZg5KDMW8SfaJwQGKdjpObeHZJQXlxh5x3aFGFZWuffHmRfnkpnWlha3jR"
"PnyNbIiWY8F0WJAzW4B3Y09eiY5XRJZRa197llWHj3CgbI1mdj5Nb7+ApKSLxFZjcaO1R6OssXt4X319c1lWNXp2o8x7hmxhkQFhmMuMiKbeg46AmHtgdoYs"
"V02jZol0pHlwlYirmnoNYYJ+wsFbtgGVj51ni18yiJi4f2xlanlIxYhLatfLlULLw5fahHyNeFqge5h/YnhcxZGJb3t7WJ1vS5Jvc4eehYqIdEOBepc0ZoOK"
"gm5hh5aHQrqRcXhTbKVsdlxah5B3dkhrWVtih4JXiHa5O5lndH0fW2t8fXCHeIKWUDlVdIxtblmYZ35lX3CThEyv2ot9XJt3jZJ9qnp+S2F6dWAmnE6Ti7Bc"
"folvdX2Dan6Xroh/YgqKaXv/gHSphI+BonCRYU2OzrBUg4F6i1dqzHmemHeGqHxngFZygIpQhVprXWnbs4+OWRMll46JVVNlQKJ9pVmBfaBwZIaAVFVEZsal"
"SbO/gkNyoVR6fWcBWf8XY42DSIOPp3lGXsvhinQxf2s+tqqjbZ9hX6GBrl6Qe2NweTx4uBs7h19mU0luXY6q/6yniIpvga9jz1JzYk9DfKl1q8JwegF1goiB"
"fqRekZN5dIdGcVVlXyTDco+bpWOIR0ZgpnifUW5rlbmwQ4yD/4KOSklkR1QjSnRPi3OGiYJ4kYQ2ahaoVDtEO2hYc4V6YoOLglOOVmBnr4K2d2OkuI2XaoqL"
"jV+XqGCBxKGLi5yKkBVrUnBpaoN7nYSfjILNgYhyka6WeY6cmGZtdIWJlIJqpHp+jo95d1mgeZ56iH2mipx6g3yWhoCIioJ0iZpyJ2G3h390dHVgXmKAe6WH"
"jXSWckuPfTOVm4xqhktuemiehkr4WHZrdZJvaYWNcIGOkYdmgIiwwm14MIiBqHZ3f0ijgIiQ0niEeHKfaZmQXWxte2Z3mWRuXnlnjHyydImtaEeLmJ1ygly1"
"mHOJgXJHjmqZo4aIj4mgm1JpsGJvjmZgZ5ZUhW9pXG2MdHqYg42Oi4q5SWiXhH5cnpylbYF4h5vjkX18d32tfpV7hHqHmIKEhZ1kmR9kgG5zdW2IfmCDoJS0"
"ZIlxmJOdkXsBOIdArlBuAoyuiIdyVLNlSMtAdlx2iK+sWHZrYbCiDaGWgQa3hViw8otVopN4Sz3SeWtueEevlX+iqzNhuqZfQ12LdISHuVhefoSHIiKcbmmM"
"U6cOK3VjTZNNl4ZsfH56YnducGwEG2V1gH0BWnOmcGxXrHB1lHeCgh18al5/hG5/f3V0kC1xrT5oeNCOUoSTjwFunGR3VYSSaF1MZoyMgGd1fsNwoHyLijaM"
"Y190TAGCWG5zk3WhdYJVtz5qdJSlRIqwqWN5W3DDe8h3dHqnbaOxgHmkar9NWF3Fs5eTQSGLj3U0hnxUfJBeYXSEmXlVX3tvqn6KdrRkWpxqkoubWmZXXYCl"
"faFwiWKdY75uhoaOcpeonMiqdklqi3CdiYt8iHWZxHtn+16Klo1krdtgeJSYaabXl4KTZnaQtn6xS5x2jUSAiLGxYYVbgmVypMEBhX9ad6dvW56Xc4N1bHk4"
"z4CvkpSWbF5LoZ+Ni6SSd02RozW607FMPFKLiXyDfoeebZZdq3ecq3hNY4qinHmBlmF8fpKLs1FakldecF1ogZ9adKSkh6yNgohtfHWaZ4x6bYVKeXl5iZaN"
"fplhXVZvf3hoenJRkXxHa6p1WJ1Wo5F7e26dSXZ3glZtZLmgKxB6hnCClHyEWJCFeWuCeTebPT1cY5Z7i5qErgGeVl4maWNkWHNzqYZwQ18UcW1knaCnd4E7"
"c2+IiHqVhEqGSoLsYoXBpo9+kqNjTDRpIM12lzw8AVuyf29jTFeBhZpvjadc1LxTm1p6d5ObgHtqvVp2fCVgeYmikL48biJxtUaWVVWihkUllHw4raSyhZy3"
"kGdsemKFgnqnjGt1BIdidLeMN2+og4eNdV6WoX6ccMONgVumnn6AfmhEn5JGcnmu/xt0dmYzW0B6h3hyekZhb4acteFR/2qBuqS1d8MzZUknf6xe6qUrjAF2"
"e4lrXWh4YTJhV52W2mameDhsZmNUVVelWIpQWoVNaGTDwmhgMQGfC2hXnMwLfHFhG3qG0VSEao6kmnuFsYZmNo9hAaqCl36OSVexgneZhYnUiGVormaGg5Fp"
"hoRtGG88bm5lkX/ohVN+hIJtZn1VfYlza37scYpzqkMhwJp+b4l3Q4l+kH96kaacgaJusHw4mZ+bbAT/LGOpUTfGcGqkWgGShoKEH4JrpYhtaYRJk35bWL/l"
"jHywdY1ymX2QVFJ7dY28gotF0cN8hJWnDI2T0ed06mue0nmcN1ddTHEBipWcbl/EZ4Z2AZR0sfR5Zli8yMJolBK1clGOlX+ShHCLolpegYaJcmuchoSEhaSC"
"jpyUclGVQ3FmhHeab2ltoHyPa5KBiHqNZn9Sf4KOe2VwqIKSe2WgPHnAfJmuloJmUoKGmX53eoh+c3mAenOUhnqIeIh3ZNOdiH24io0vXot6nkGac1SBdn1d"
"pmVwempLdZ99dIYtkX6YQoaPfJV/b3RufIU4f4OGbkuFj3yJtHN1kbSRZ6hrgXGKcHOkQ2dwjHKQen1mZzhdcolSc4Zbp15egaOCX89f6P+hlMnAP2twoUp6"
"d3BoY+dYjpq0p2aui5mej7351GfZTG25t4NtimCFlpiBd5GnAWUZg3KF4KYSU8+WYiWOl4txl8CRS3O7rTyoWXWxfVycX5OnvTG+gqhNyoWVXreDkYW1VH6K"
"sptvbYOciXdlg5GWiJx/aoxZgEBojXxOg43HgFlzVZ2khG+pam7KjG5fZ0gsepWzSmBwgply0YGOa2aTolpafZSqs5GFobutmmR0zWyCbl1RsWa0ibE1iUWS"
"iGx6XIljiYljkJh6fXxqW3ejgaV5qV1ip4N+XhRrekS3jnOPQp1rhJSYgYiZRnl+IIdNdXho7D5nYo9xVre6QGd1dK+gfZKTjIWEiG1Jak9sdHVYQlRndnRQ"
"j39YaU+PaGeHZOdOiHJ/YH+hhl2Nkm26pbVnlFmeZ99XY31UsZ1zrGOReHUyYJBPdIpsboc8oHNjcX6JnICvmoSLW0nEoJJsAY2cf3mMeJ1xiYdHaYWQa5SE"
"mWRtpzfnipBycGyAlWlwfH2Op5aae5B0h4yJkZNkv3OcpYCKkm59epKSnbJ8pq6Zp5abmDt9hIBWi3pqRFNRg5TQqm93mKWJfshtcZD/hmRrhIN9jm3/T492"
"kWagcI94ndJ/h4uestKBiYOGakscgn6WQpaDPJKBaYGQd2NxfmpIenFQn3CrVFyQD3Nxg45sXpa9c4DPhGWZjYJgeqqJioNuc1FtYHt/d4Z+bHx4bomJmHhq"
"gpuUeHdIbC0/kHt5ip9FijFbdqOHX3BtJrdSk5uUGzmGojR5fZOCdJJhWEWUUV24bKahkWKHgXZcYHRtZ3qidJeQRi5qjHNyb5HEjpGnXZiRs5NyWmdqgp2D"
"g4Iojo5Zc1J2d0lYaGSLbLKdbpFykYKkdtW8sqaWdpiThoBrjFGYeyF+h3yQaY1iaXqinJeXpYlvamBhbXZdYX+YiXJ8fpaCeWVrmHuAMn8/l41jY5RLfoyG"
"bXZqb5dngFaEh4NydZ6Ij3DflIWEZ49+jY5yi5KAYHqEi4l0ajyG2JVHdGhc5XCXhyJJfZeUoB2SgoWbrnS1bV9ngTHKrlxYhg19flqmkVKDtoWPpzR5jYla"
"VF9bUbVjCHl/FZRmiqCRMo9Je6F2oouJekOLLo6IcJuZsI11mGukeIh+gI59ioCZRUl9QmidiH6Ctl5CRmlCbXx6nTy3ppoXhqyWc45ooYbun8loiHzM/4i/"
"c7ifgH1aY5Z1g3iO2HqhxouFgWK3iZWajlGXZIxssZZY0YtaUWSQen+ulYKtpG6Rq089Woqn1oN3Z72LjG534H+PwH5YSYVYvj6ReNKiUbrFj5a2oY3sgniB"
"iZmoZXlXT4FPZn21UXrNxHBs+Ka0vn8XZnmahZyrp+tqY5TOZmYrgqmFoZI3WQ2M04RUks62ZIyZq3idbQF3vXGXmW5Tj4h/WqSgcJOojYSAj351oW+OnXl+"
"kTRppGGBlHo8y5N8ZlltdXJdTtKfo4R0hbDEs9RuhpWIsomeZmtpm6R2lt2OcH+dUYqluHGra37IsZmUiZqgb210boqGdpRpj2KNnpJ/lYOHeIajrKNUj5df"
"VmuCVImSgJGYk32bmp59iHtKfpRtjoBpmGN8ul+OjLGnd2CFYJieXX6mfZhyhXCBeY5W0YF8nWv/x1C7U6OAdDyWmyWNaFp8cb98fd1NjqJ0W0iwn6iOhm18"
"cZJkjnKZgIuMcpSDopm1gXuwu5CTXYxSQoxgm3+wqJqLhoRrZpyTdndGgoKKgYmUhqZza6anim6XqpRui72TX0k1bXmQmo+ktZpyi3xePlSSh7SQiHhioZst"
"QEGFkaJnhJJMZMpxRUOUU3qInIiQtlXB0nt8fWlvlD8djYlZk79Eg2Jia4hhlJaNRUdWf7SQjLuNSrnlZExzcX+IgoYfE0Rosnm0R3+Lfnh2g1xkoEFt0F2B"
"fIqKX3GPYH6inmyMhJezkGBtlVxGbmpxplJKdENrzqJhf3XCJ5ahemKCiJNLqX2ZUqqJa46Gh3dwdHx7e0q0inhIe5J8i2J3W6B3iZKRXYeOkKBthVp5WXOj"
"ZbaUfrRugHtfYjG7lX4rr3txZZhyq36TiS6JYYFoa5JWc1lqf3BdRoRdZDOCdn15royLbYaNTZefJWWgiG2FL4WSqZuZg3OCV2meX5ZWq3eJn8/Jl5NSt11x"
"fphCjF6L/3WGT2yYcVh7ZoKaZYLEhXaKbqSKhEuAVEJjPlt5aXo/oYmnZaLFTnJml7CcXopyfoReo02Hq419dV2XaoKFQ5B8gpWMpIZ5Z49kiXWTgVJIUn9P"
"UFZqbv2whluIhnV0tI9jWnKDc4FueFCK4IuQeWxmk21obKlnhZ6wgaB8aXp4dSF5pm5afYGKUCM+cHe2fGMoq5qJfGZ0dIKDhJJjfnxbfl6OfqJzlJt7bpFo"
"kpp6i7Z0t6pzbsCAbolkl5eWBkaBh36AioNkb1Olm3d2hXCkgH1/h3WDY/+Cj16BdWThQ5JSXa99VX+ceneMfHlyu2K1YVp3U1GjOV6tV45QaHGRjXh+g3h0"
"g6Fhn4J7U2p2XHcsg1FcapY/gn53eVmBTIuFjnyNXYM6g4yUh4V7aG5qdn12hIGBjX13i26IX4VVi4SDfIplkV+SjJ5dYXGramxntbuGfH2CjZmSkoiBgo2F"
"gXx6coOPiYZ6a1h4hbeEaGZad3BkPEJNa3tvW0pHUWlwYD85SGWKS4V1fKtttWxqhYt/snbUc117dpaInpefbJRyhYGBkoJNl2yElGynXWmDo3//d/94pL9n"
"eWxthWlucX2Hl5+WiIF9f4GFh4J5d4OQoJeEhXeDfoF0gGFpVlxra25jYGhrZ1B8fYmUma6viGZye2mDiI6Bl3ORb4SFc4RygIJ5kXR+d4F8k4GcgIR7eX10"
"gXCCfIJ5e3N8aX1/g4KIhoeOdY2LZ32MjHiEbuaxnoFwZVlXWWJzhpWgzrqde2NTVlxheYiYrL6TinhlYlhicY+QnaGGf3JfQ05XaGSBjaS2Qf9N/0jdTcN3"
"14fyi+qC4n+hjoaEeXOHc/eWp4udfqGQyJ+9qKGXpX3ohtqOyIbKOdhsqG+AgZGAYWxUdXh+f3p2hX97b1hbdHmYmY6HfpCVg22CkXF7gpOWiICOmZV8g4Fu"
"fYmLjXFteXVxd259VsxpzXGWf25UhnCYiG+NW2Bkjm6YZ5lUT7egjoGDh3uElHyVe4mGhUbHZqt4aHpARJvSbHJ0X6SSiklYW1JPUmd9doV/ipipb1Zbd2h7"
"m6CXiW1oeXpkh73jx8rV1ryNgG9fXYegqo6Bc4eMp6OfOoV6jL61vMFHTnJHj3anmV93a3d2gYh9eoJ7h5KIn45ShYB3pYejoyU2akyYk4vGeU9ylKied5ib"
"dG9MPUJVbm50fX90b295XD9ea3B8gouZrqWQfH+RlrHApZWi2PLbz6tNX3phWkdIhKOrpaiOjJF+nHaWeI54gXF8b31yf3aAfHWDcIpwcpVtiWmKbI14jHmj"
"jJ2Lnn18d3x3fH95VIGfXaWFj4p1bnlqc36HkZmGbmZxeYeMUFpujqG3n29YZIahmTNNbIG1vaaHVkBZb3NYZHaMrbSQaEBLVUOAeHprbmViclyHiIt6i3yF"
"kIGQkYJ7lWSfXoqOf3iCU4SHdpCAjnmAbXuAf317eXV4ARtmyHH/ioyFPW9RcllgeHhcWVJdYlFVeX12eZGQkH92dnR1apGdl6iqpJ+WmYmHkYaElJ6VnKSR"
"jYJobmVjd3p9d3x7fn+AfoJ6f3h/foGBhIGDf4WBg32If46AjICDfoF7fH6Af4KCgYF9gH+Agnt4gn94AZuAbntBOE5fWExKSVFdSzIdAQEBAQEBAQEBAQEB"
"Aaijo6aroqOmpp+akpWcmZugpKGenZ2VjpOhpbKlyaXBn6J7un3Eda59lU6oYappmXmMVZ1pk3OMgIp8hIWHhYOKgn6BgIV8hIB7eX2Peo5+WI15xIxpe4R7"
"eGtuc3FxZVJDcHB4dXh4g3VsY1g6N4hxeY2cn6ShjXBpZ1B+e4WQmbGupZNyXUY1cY96n3q+f8uAR4IuamNgtotfj0B6V2iHpGyueId3ZXaNl5iampqOo4lv"
"iXR7i3TAqIRTdoSPqZNtZUKOm5yTfGZsh5ykoYeFxrfMxZFvWHmmxKSVhdHWtsyhaUVsmb2roo2Il6qSSBgOS4iQo6xTaD5pCWcIaTE5dDlzM3MpXXN+dY5w"
"oGidj2KMfHx5aHarerlzuXiocnt1hHqSd5BW6zFyXZx3l4V7WZF3gIqHgYqMhn96b2NxU1B6g4WQlJGGaVtnZX9tbXGCiY2ThW57fHZ8dGpiaXuBhXxoY1dO"
"hIWDgoOAhIGBgoCGgIKCg4eBhX6CgYSAfIOAgX+CfoR6hn6EhX+KgoKEgIF9foB8hoB/h46CiXt8e3x0a1dOQzlMgqCbmZCDYVdcWjsgPZLBs6Cioz5ph41p"
"U2i99buVlJSMpammlHJndnJSOBstY5ZEnAGXAYWEfG5cSDARMnJrTmU+YzRim45nj0WTTJmkjY2YeZFsiYiBaX84eTpye56XkW5VfHSLdZlscoiLiH5teY2U"
"kHtZe3WLloxyaICpsKOZk1liSXR6Xklqj4hzYF1LSUticVA5b5FlRBA0i3mIeIx5jHqGg4KEhIOIhoGBfX99gXyCen98foF/foB1fXN8eX94f39/f4GBhX+H"
"e3qFfoKEiIiEgo0BAQEBAQEBAQ4gGwEBi4aDh4aJj5SXoKmywJaMiI6TjZGQlZqboqWOkZeOkpSXlJCUnJ2ak3KFS3VFdGBnu2tvdgZwAlmlXKpodGdboIap"
"ao1amlh6YWpYW2lpbIKaclZgJ2ZCg4mqAW2oT3Z/oY2LfH9+c2NiXnF0c4WkeIVqc3Jqc1RebH2gqVlkcGNaa3plYH6IjJGVl6uelZ3AooWTnZu55GvhW+VJ"
"zWLUZ9ds4IX2n9V8v26wdLh5qkWvb6VxsG/oa/xk+mz3c6iApIGJgYiMe3uef78nhmOATWybm46QlZmXjI+Tk6aYg4NYaHSHjoB6foiTmFZxZWBhdoB/aWN6"
"j5hMOyRIZnGAazpNVmiZWI5ai1OLX4hDn0OIMnENclKHWndcaU1kZJJekHGJa4cqvhfPBKgFpoWCgYVqiVGEdiSKi4GieZCEfqBpgXZ1dHJ1eoGGg3Z3Z2ln"
"e3BrbXeEintqX1xsbnV3fHJwdnd2fHiGdnR3hJWfjYmHgX2FR65MzWDFi5hikW+Nk36+Zl6QaqF9sZCqiKOQkHWIbYRvhYCMln+ycXCDdIGJeaNnd4ycdWJ8"
"SWl7UqR/emtmcHyDiXpnZIVyenxnOVFWZ21POldjWm9za0ZOcYd5Zmdzd31xd3RqXYKVmoaKiYOMejp6JXIiZjyGBocBiCKAQmAMaQFnRl1ceC96XmlsWm51"
"S3pUbWxjb4WKg399b3lkYoyJm16VdIx7hpeCd3l9fIiWkYZzbm9vW2ZYVFddaH57bmiNfbSVjohtdouQeX1yhH6dnJd/cHqShnJ0cm1x1n+qlJOef4jOS6EU"
"hwNxEP+D5XDJY89WxILkgdV653T/oee/uKCskq1okXN9gHdzpUSGmoxrfnmKtIdhRFFrfYuAb2xydHiAb0tMbZefgW1pZl0/VpiJZoSrmmpjfZGAfYO2mYuV"
"oHdid5Gwq8iVhouEk4OGf39jhWh1a21jdWeHeYOGdolzX4tif3R+eH90jnuZhY2CiYR/hX6KfYuCdoB5U4GvWUZaoqR1bXuEjop/hoqJh36ATFU+X2VjVV5i"
"bWZ6imdhVFNUWlFebXN8d3yEc3JyfHx7h5aRhIOOcIhykXqQiI9kcGNrY3JjgH9rhmOCbH14j4yMhIWFhoiIi4WXfJF/joCAe4B0hHuLbH+ObXSgmoYkekiI"
"gYOEg4WLko+EfnJ0l5KXloqMlJ+ZkpSBhZKVj3x2g4uPkIqKgoWEe290aHB7bWRoXlJPdoOLi5+IlINJkly9bctnr1Z+d5OCm3yaZmNscXNyZHA0eUd9YIBk"
"gVaCb4aFiIGHdqeRb3t5dHKKnqeLkY+QiIeIhnlsVztAi3+dn5OQk4l9WzUvLFpLW2lSYHeRmoJiVVZlXF5pRCtCb5GLe1dJjIB4cWhsZnKys5irgJNff8mU"
"mpmHh3t6yKGrhLGEroR3jGV1W21Rb22Fc4JvgmOFMEygoKiEen1UcpOPk45/eW9zeHiAjohxi2poamNqb3BzjJSKh4N7hIuTj42Gg4l1bGxzeX6JkYZ8e3qA"
"cU1FnIiQlnyaa5eGinmaaZhUjZaBiYCEeX9ygn9WeVVxYG/GXawBggF8AXyNeYxtk2uhW8OPqjtybGt6kXuGi5KXkYR6bXaBiIJilpaRjpCNeHF+kqWShaWc"
"o4+HdGxmYW9oUkqSnI+2wZN3aG19bFEhgnF2Y3dlhn2QsIzikv+o/7WcoMic56f/hnlwfVp6Tn1vgGSJZ412jIV7gHKAcYyIh5Znf12va31yX4hRaX2LjYd+"
"eoiCd2VLOWFsjopoTWSQnZiAcEqIpayoe1xzr66Rnnhzlp2Ki2NPUYORfn9uh1V0WVV7UYafa5lql3CScCRELC0hRwFWfHFwgFOHMoqYfpWFf4tgjFp8UoU1"
"mzWeRljbZGKXdHWFfpFsanp9g4OAeH19hY6UaWBfbYByZmNqaIF+dFRVWVtXZWWDk4eXlo9bgmdog3h/laetqKWpjIaOgZ1pqGGWbJtPp1TGaql6l3aPdomG"
"fnd9eYF4eXWWg52Kl3+Ja4Z+inSRYI1RvFBKZqmEWzJSQKisi4qFgIuaj4SQj3WCkHd2eXReW09denmBgp18d2R7a15ZYG9uaYmMjo9wOE56U0RgiVpUip19"
"01PbTp+FiYGOe5hxao2Fj4qLe31ncHCRfJl0lGyBjpPTg9d2tp6fhrZztoSAtL1chQGwl2uJn3x6mIuViZq0tbGwtKOpi5N+f3Rue36HlndzjJyFjoJVVFZd"
"boN9fZGAkWRyVDlRMktqhrm+TYFch2ePfIB1Vn4ijA6gHF58ZXxmgmODoY+eiXmKcozVj/+n/6T/n4Z9f3qIbZhdvzyCYVmPjIJxXGVtb252fnx0jZmfsLS+"
"dHyVgopvY5arubfGyFN2dHVneG+VusKtq6c2T0ZLPjkxV42Nl6itrjieUp6AkomRg4yDjHqQgIh4i2WJYopre1+Haohtk2yEbHpwfX52g4KAiYuPk4SVh591"
"g2CYcZh+bGuejY9+cGFwipKGcGBIPDcvLTBDZpuqoJqMfS5SVElKVl6Ktb3NuKWHjp+chHx6nLmzvsDAVHBjaXF2fX94j3+jhZqGf3+HgJGCh4dzdol6foR+"
"k312d29mam54eX5/e4N6iX2CdZJyj4SFWUJvAcp8dXlxeH2AcnN8dnl/bHuBdXx8fYN+f4VwdXJfVUxRVlNXaWp/g4dpWEc/LC4mOElZaWmHeqZ/k4Z0hGpt"
"oHGRfHmCf3iVdId6eHl1i6SNhJR4mm+Cn36mdIxxfoSEhHuEdItzV953uW1kiJmapnJfWk9BS1p+mIR5d3J5HSs2MzNOc5mEd4yPm2xVenxrfqG8urfHxMJ2"
"aGptY3OOop2iudTWLGBAYUdpW2d0gnl3e2KDVYx/f5J5hniAi1SIeIp8jX+SbpVpkXSRb4Z9hn+HeIVgll9iWY+venhunJaMkYuHgHNqWmFjRzs4eJKen5+N"
"eHN3dX5oX7GitLyzi3doaoCAeHm4rKimjVdKQ05vbFtacneAcIh7i4Z7cH98gZKHnI54jH6Ti52TbnGJfLSAyIJ9hoKJhIWKgXd1dn50lX6ge6SZfW9rfYs2"
"cIRpXmJncH2IhHxuZVxQeIJ0eYKMmpCFeHd2c2B3dnV8jZCNeWRtdXGBd3p8ja+1qox7dnBziHx+gIGDj359gHd+gYiWio6Hjn+Ugp5/kIqZg5SHmoiOepCC"
"lIiehoN8hHyNgI2Ddnp4OJ+TSWFS7c2CfW9oX1dgZGRsf3yIsJyekXx0eIJ+fX6HhW+Di3iAeYCDgnZ0dYeGdVNRYF9teYqMeIyXPcaOr9WQyKJZAXsuk5OU"
"otMBxAOlUp1w8oz/fphtf2Gc/53ig5WHl4B9g4GBjoCbiXiXeKVWcZCegnJ7fHpzaWxuZmVzcm5+UnyFjHuId3NpYXB0TqSbnp2Sio6XmqaSlpp1dp+vn3yH"
"e3mRhHJ1cYRlaE5KSlx/gnuMc5JZinSAdIWDjIODc4Rreox4n3iGhH9zdWx1bot9hW9/WHlZhUZmR992k3plX45yc3J1d4eeoZuano+DZ2Zkb3SDk5eSjHtv"
"byU2OjA1WWZ0cG5oam5UXlFcUHKFmpyZjIuLfoCEfYd9hHeAgIKCgYWAgnWAeIR5h3WGeoB7gXyAeX91gH6EgYd+gn9+gIOCi3+FgoV/g3aJfICHjYZ/ipqU"
"g356d3x+fXNlqbXQyrKom4FzZEg3NcbAxc64lXdGBAEBAQGgpLO7tZZ3SyA1PBQBe4Z6j32NgIl6iHd/d3t7gHuFhXmMcpFygIGFgoyDkoV5foGLh4iKiX1+"
"fX9/gX6Hd3eCgn6DhWxvfp15goqPlZWQioJ+dnd1mZGZnaauq6abkJafo4Z/e3h9iYuQioeNlJoxKBgkBxghJicoHRw0OUk0YyWPN4qXn5aolHyMX5edrZuk"
"iKJ2SV99dX96eXlYX2FjaXpvfHh/gouSgoxlXqZPfqd9g4p0Y5RnbXx8f4eKmYx5fHt5aG1+eGlxf5SPeWx1eXCAYlBDboiWj31nZnFhZmBbWXeTmIt4fn6R"
"gIWGhIyDioqCkX2Rfop1fox8eYp9hnqEjoB3fXV/b4B/f4J6jX6MhYKCgIGCgn2Gh4mMTZKdkJOHkox/lJCKjIaFiI+Gb2hzUlNoaWRHRmNwODtbYiUBFDMD"
"AQEBCi02VmK0qbS+uqqtrb+rvN7kZYFnf26EdIWJc4lliGuBdo2DiYKFgoR9iYaTiY+LlY+Ch3+GhYaFi4B9fYJ9ioCLlWNrfoKDknuEhJSIgXFsamJOMAEB"
"AQgjp52Zj4uJkHdiXVdhWX6Li4h/hIuOg3JpYk2mrri1tqenqqWdmY9/moCYgpF6lHmLe4l8hIeLi4V4hneDfH2DioeocodoYWKQgJaGkIaOgYp5jHmLf4+G"
"eJJ3hG6J2JiTXh+mo52UmqKhqJ+UoaygtszBqbG5xb+snaKdkZGwl5B+eYKPh4SSjHOYk4tpMSs4OzFUWUtUapBlk1t+bl6HloawjciavZd4qYyWrJHJaWqS"
"goaAfX96ln+YeXGAZH6RfYl4cH1PNY/+YYBDZH6Tb3lfb3NxcXV2enyBhIaTe1RmSlNsaWNfYVZYg7OIeJCNk4d5QT1lYYaKiJq3y8q5pYWImrXDe3t2gXqF"
"gIR4c3dsfXGDgIR9gXmDd4l4e3qDgoV/mH6AgX+Eg4WIhX5/gYOHhIaEe3yEgId/cqdycICQj4+DgX12dX+Nk4+MhI9dP1tgT0M5aHVbhh4yAQcBKBwjJzw8"
"NTrExcO5zcfOzMfKz9fDi3qgeb9zu3KUeqB4r3jKd3N/goN+kICRcnCNfZGBk4KGc5ZvonaodoGBhIOLfZJumHZzbKZyeXJ6kcRYW210b21jY2l1eIWTITBD"
"VFxeXV9ud46YnUdkanp9dmxlZX+KgY1UZHWFgXFnVGaAhXtre3NzhmGWUY95fnBoYGJFbLJvl1JeWUFb/4DwhYWGh4WPg4OWQJMcj4x+hX5vgWWFbGKEyIJq"
"ZXCikaeQiIR+dXRwdXlxcnhqpqqWkol5c4aAcoKBeYuUprGZiHOAhpGflodvZWZMRUA1TGVgb1tUeol4i32FfIGBdYBugXODe4d2gnN8fHmBgX2CgIiAgn+O"
"j4+Sh4J+fYF/gXx8e3l8g4F0fYSMn0CMd5GjnZmSjZCVlZSQna6tiIWBenaBioaCgpCRlC04QDowR0hAMEVPTFVZVFZPSElKSUJITTMvfHt9a3dgcmuEh4mV"
"jZiIgz2ZAfsB/x3WYJIlhmeKi4x2eWtka2pzcYCAgX+HfIZyhG95mYpsdnKZl5KNioqKhIB7f4GFi5mmfHmEfIWDgoF+gIuYoCZFUGZweYV+cm19gpFzdGN8"
"enJ1bGpseHiVlXGTapR7jYCEh4CTdqNulcSWvJ+3ksGDiqaQm4ejlKeAdnd1fH6HhoB4e4B0rXrCao2siV54qIiInapSeouLipCMhX96fImQHzticoBzanR1"
"iZKeqCRCR0hIY192cmyInpNlWE1sl4RrbUEtWlmFjI2Fl4KXeY+AiH6SfpR2h4B+eod8i3yGfodugWiBZ4GJfpB/loGTg4J8gn2CgX6CeIaJhoJ3YG5/cZue"
"maCMhIqPd3Z4hIaKlG1KeU4wOkVcZ39nagYPDwEFIBUUAQ4vUEOVnqetx8W3tLSjrtzWeoBnjkmpT6OKbHhMYEJFU4Fwgmd/bX10n4amhKOGtIySjZCZnJyr"
"ood/g4F8i32Oindxl3yDPSaGitx7hIN+eHl2cGp4lY+PSkZfWmJyeWxmYFNnigwtQFo1WmFiQkVRXHBzdXKSi3BkRTRZNQEEj32Ng5yIr4eSfpKBpHnVdo18"
"g4SQgauBkXmDgZuDvoWkfKZ+vIPThoV/iHibbKtsimx8Y12sd4RzeL97d3ZycWx4bnR1a3R3iHh1cmd/m3xiWFFLX2tqWGhphZSFdlRXWGhrbFpiZG+DeHFz"
"dGV6kWJ9UXBWdmaRn4DCeLt2oMF0n4edgJ98qnerfpJ8fXi2eq10n3aUcvCE54PegbF/sKdfclqFe4Z3W3yFlIZ6foKOi4qLiZyIZml2dG1we3hzeXRyhHRc"
"hXtyd4yFhn1zcYVwdZSIdW5+jJaZlnt8goSIhpSBl3x8fHttfW6BfJF9lHWUeZOGkZhCjAGLAYuLkJeclYyUgoOAhIGFfop9hYNveIF9hoZ6iJBXVU1UaYqk"
"nId7d3l5aGNMU2mWu6CIc2xocoF0bVpzmK+XdWVqbWZ7c3BybJm3pYx2dXB8hE2VR7FfxXp+gIqIoYjVhmJkd1uIXaRYcWd9dIV0mXFpcHFmiG+ndnx6gHeN"
"eZyCf2F+mZNwY22EicJeXmFka2tvdoGIeVkycnNob3p9cX6FdlYwJ4uGe3Z6emhlcWdiWVWGh35qhp9+gYNtaGFOmlWPTY1yhKWDgHaYaMlu+nJ8b4domW60"
"ipOHlIWYl56Yb4hih3qDk4p1f3xvmWnUeG6deGqQbW9+VqSJiZCJfnNrdXh6d3N3g4CDkXl+c3t4ZlJZanNbdGpfaGtgUW2AhJV7dVIxETVUYFpqm8m+D1Yj"
"MxgrJ1U4hUWlQMcpwyJwRGVbYGJoQmtFcHFzjHNidm92eIB5gnx/eH1qgGeMjZ5vq4lgVWp7m6STi4yCe4aKe3BwdICEdGZSWmZzcltZX1+Ehm9ycml0i4pz"
"ZF1zipV5eXKIlY+MclNldXV9bXhtc3VnineCY4VWh1uRfZZymHSQeoSDhHWKfIZ+fHxzhHKGen+CenpsdGF4V4dyz0NDwadOj7V8YRhRfHSAi4h/Y1BWVHCO"
"bV5wiY+UoH5fRzxViZaNobK6s7ylkn51fpJufYqgv8PEtKuCdZuQeYt9koOTgYt8dH16f4eAh39+hHiLepJ9kHWHe4l7kHmMe4t7iIF/fn6CgoOCgX5/e3hW"
"jX2tRouMs4pPU19jXmtoXFRcX11xIDopQk5eaVpYYldhakhTX3SFipiOjYqIjpGEkJarsrO2rKmfobmvgH1/fnqBf4B+eIB/gIaIiHd6eXt5gnuEf3x+gXiC"
"bYF7fXp+eIB4fn99f4J+iX+Ibnd/jX56gYmHfHJgcIKIgnducHZ5az4RVWOCn6SipKamoYBcQAEOL1uEmauwsZx6X1YBAQYyVoqqqZOHdV1IsoOmo6fIlcas"
"NaY7nW2WmIKXeYRwjXSOqX6LfYOFhYp5alFcSXZNjLAgmzKFYX6gZ5pSXcCGW4h3d5JzfnuHiYZxZmNhSjxEjJiaoJeFaFxgaH2RgaOLh5CJj4dydoVwfmOv"
"rKGkppeTgHtqZWEprmeoWqFdineJxYa9galnoXK8bcVvs2arH8Mepl2nVquaSaRVknt8j4SShIt6fHJ+dG+ogXSFg4+RXYxWa2Zuf4V+fH2BhXpvYGZhcoB+"
"c29teYVwgIN4bYuRj4V4dnt5mJRucXh/e5CFhpSTi5OjdYR8fYpzkHl/fIR/joiXjHyAfYB8gHmBgH2EgISBhoJ4gnZ/dHlxeHmBeoB8fnuBfX59g3qCFVKM"
"kNhlW1xVXWhpa1hZXkx+WFY4LzU4P0I6NkFsZBRBOjglQU9EP1BRTk6NjIuKhZCdl6GRjpWHZrR12IzonNdreYGAop7Vtp5+mn+bgpmNg3iIdol2hHZtimiT"
"Zplmon+Cg4SQlZ2veP9Wkmprh5h6Xl99iH2EhHpsaW1qa0RTkpWlrK+mhXt1cGFgV7qYu7bJqZCEinp4fH6rmJGEfX5yhHhtdmpf/4TthOeGt4myn7C0sb6x"
"vbaWr5agkZadk4aLg42HiI6hhJ2Ki4l9g4Z8hX2DhYGP0qVpa3pOgI19R2WnnZCGZFdtX11tcYiT2beNiVhpc1JcUXuVk8PfwZN/i5yBY2uMo7KBjnhwgKm1"
"lGxhbYaRXZJZnFeNZIxyfnOBdpF9k3N7cnZwfHB6lH2RgY+CgYBuh2GJWnlbdn6Df4d+kXaXXZaiYGV6ioqQSGSgjoaFjp+ro493ZmFoa2BfVF1seHVeVVRX"
"S354jZyhjoiEiop7Y2B6iZ253KmQjpd2SB8DaWJghlO0XriAZnSObLNnr49le3h3inWPoFSNg3iHcYxzdWp+a4xtln5+e5p5wXzQiqGhVE2Lhm9zZJoQFStL"
"ZmpgW3iZs9TjTmJyd5iioH2Hn6ismUZmenuUk4d2bF5eXV9QTkpWZ4SIkaqmp66jgYSJfJRxl3N8cX96g4ONiHZ7fm6Bb4F3Vol9hHmCcYJ8gXp4enaBdop9"
"gnqBcYl0i49vkGeBkoNqhKKbmpeZlYh+hIyapJ+aKzUuNEhEMjtGUzkmK4ednZiupZugqa6lpH55g498aHh3foWWmZeDcol6cZNCmVCHepE3qAa+H3R2jWWY"
"UKNSc5yLgZd/qX5xh4CDk3qYenSch3WtPa85o4xxw019nIaDjncqK1Bui52loZGHioWDKh0uTHSho5qQmqKRgWZQbHmboJh7aHp8en2bhmhnd29wZGBtdXZe"
"ooCXiqCPpoSGdnpbgVOYU2B3VWJgY2Jrk4V9hnqBfIB5em+BfIGKhIOCgoCEfIh4iWljgGm6RptyRIxVbGNrYGBeZWlxgIVUNDhKS1RJPEZJWIB+cER0gWhb"
"ZWFdQlhtZWWlrb23yMGppqSomZyoiYeSjpyXnI6NkZGYmJKnfYiMjZGNhJV+d4h+goaElIeWfZ9+q4S2iIR9hoSUjp+Ko719NGCFj5xGE1h/f46Ognlvc3p0"
"amRgi4mhopqKgo6TiXV+fH2BlZ+bjIyNmZKKfYOCj5KVppaRh4eIgIl/fIN/gn+Df4CAg4KGgoWFg4KAgYOChIKEgISBgn2CeoGJf4l9iYCJf4SBhIGFgIZ+"
"g4eGho11TQF/ev+VioJ5hYN8fnRyaYSJknR7f5qeqJSLgYR8cmpkTkBVZmFWSUxdfnRGFgEBAQEBAQEBAQQfjXiTeJWAhoSCe4aCg5d0on1/c4tvkWWcioCT"
"ep52nHSDbnxfdWlxa4B4gHp4hG+UfHmFc3GSgHWChbdMUl1jcoWWjoKAdWlpN0VQWnSRppd6cmVhWkFSX2p9m6KGYGxpYltSXHFzgp2jjmtqXEAcjGaTbqKN"
"oYxwiXmGgn+UkGqMeIuKdZl2TH9pgq2FvYd1cXpyhoCKf358fYN9jH2OZVmOx29xY295VKCBjol6eXdscnx6fnd/lZt/dmZaT1JpenyIk4l9cmtORktTUWN4"
"gX+VoKWeh3ZveX+Ch4xthoKHgoh/gHyGgIqBjISMhHiDeYpzkW2QhX5tf1F9Qnt5fXp3eXdzeYCBg3+Ed4B2hXZ7loBjeHcBh4+Ch4aEg4N/dnd+f4KLdnh/"
"eX56b2htdX2BeHZyfYN/dHNsb4GCgnZyg5OGf3Zzf4qFkZCOx6uqoJt+j329haWTkqSPnZ57iHZ7fXeD0nuciYKGfYiPiIaEj4GLg32AgnyCeICCuoVPUnKm"
"EnuKnaqPjpSIbXKGkouGiYlnS0A0NDY4Q0VLLhASGpmGhoyCfYOTnYaBcGecnpyXrJmen7ipnqygPYhHkDuQTIdgZGNiW2dNamuDeot1j2mSd3R4enl6c3Ze"
"gl17XXhgdgGJAYUBgTODioWBaIaYgY5ydmGUk4aBgn16eX98dnV/dIR3dHdudX58dXWAnrCYhYh4dnaDjI+VnaCcjoqBgYuQjIZyip+tbatsvHWrW5FUf1WA"
"XnJSdkdVWldscXh5jYWJgIJ8o3wmuiTCRZheh26GeHyOb5FtOkqeorVqop6AniKFgY94dHR4b4KUkY2dYHFjZmRicmptjaCTvZ6Wpp2qiZqSnaWXo8Cbr8jF"
"vqSqrLmbsLrxkpaLmHVxdGCGfYZtfmB7RoyAhHaJZ41djH+JfYluil+Xco9/cn1zdoSDe2hgKmMBeo1MvF6Kj4FxbIKUg3x4dmhocIWMfWdewdnKs5h9dIqf"
"rqGBYcHM27OOdGZwhnx8amR6dHmBYGFWYnd/fH98col0iW2JbIxmg2uMaZVfk2aHc4l4jXKQWIxniXaLeY1/fYR5h3yMfYWDg4SFh4aOg5mUd4xoWpd5aYUw"
"MUNPW0xCQVRXRCU0YGJjU1lTRD06LRkWAaiytLO9qp6dopuQiImJjoqSrZSGjKCfn7OmkaWeuKe5pZ2EdYGEepGOjX1/Xn1XjlyTt1aDfIuClISKlpWVloKQ"
"g7Hgrf+d/4q5fyX/cl9MZ4hxa35vYnqFhndya2mBi5KEXWBee4ODdHSDmqqJVbmtjH+AjY6EjpGSjIaPlHZ1cZKHgniPho6Gh4SHiZGDjoV+gXyKfo+DkoJ+"
"inyMeZF6e3l7gn2EboWFf4aBhn+EgH9/gYSFjYSdda6LLl2fXEdnG72BjouNi46HipV+Y0FJfm+Ac2VmaHaCdFhqcVxGdHBHVF1eRl5bVmVUT01sYE5QW2lP"
"Rk00gnGDbYJwfHmDgoKUf6R2pYOCgX19gXWKfX2Df4OCeIR7eniAa4RghHl9eIFwhG2De4KHgH6FOi+Bn99vZHB9d35+cXeEj41xRT9cd1VPRz9dZVhYalBT"
"fE03QzBCYX5xX1hZaGZUP0ZPaYuUnKiytaW4ttOqyJCBh3iSdpd8iKWSl5mRl5SJiXmFeXh5ZHd9gWRxX29kaIx7fol0kHuDelpqxM9UgHuTN4CBdmlyeICJ"
"hnyDjJCGfYZxaG+Kk5Jza2deYnZ3al57i6GQbGtZVl2Uj4SBgIacjYqKcV1kgXqVRrgBwAFukXKYgI+QfGmGcHN8W31SgpqRjaCQqpGQf6FvsF21QY19iXuR"
"ZJJDhV5pX8WFgYWMf2tTXltrd4WSmJKIjp6veHBtfHJlZWJtcGNpYZaTkIR+amNigJKCiX9+hHlsVFFoeKuztqq/+H//a/9ZymD/ef+E/6L/n2l6ZG1xaXVw"
"YoFgenV4gXdIgTeBMnVVbJJ8jnqJgI6Er5Vsj1Jzj4JtXHOHfYKDeX+Qi4N4Ynl8p6inkYWBkZCNhIqTeoeatpyGg4BrYHJ8cWF0XGR4dnRvVz9fVmBUeoJ7"
"gn6Qe5WMiYmUg5x5kouLiY6FhYB+egFcAXgBkwGHjYmSi5CDloZ7goR6l3maeIB3qHx5iYKKioGAfYR6f4WEhXx3cFxLg4CCgoaHhHtxYWJdaHiAkY6YjpCG"
"a1BRSGV7fIqNo6GXkoV2WSs6in2Le29sU218gXyYbJBQcoN7iH2Db4RecW6FeYd7gnp8g4iPe5NemXWEe4NteFpohoSMc2uBQ2Z2WqtrZF1mZFdiW11kbHeE"
"lHtTXFNRVFFha3J8a3WGdlxkaWVoamZoaVd7cnJ2i5efurWYeGBcm3aZa51ck2J/hH57fnR8d4aLg4d/gXmAcHVadlhxTWhodmBlWWFVW4SChoGKfIh8hIN4"
"ao6JTFGAWchxaH+Ge3BlY257gmtiR0FYbHlnWlxylZN+iV5UTV1kW0hWbHdsdmyJeX96bVtRS1VedG9fNVFBMzpESGVjjXKMc4RXd3VnhH+HbXdtg4uCgYOD"
"eohie2iCa4Vqhm8BegJ7GXY/tEZVvZVfjIuMgHBjbGdsZVRfdISYqaF1bmpjbWNkWHOVtbOKhIB1Zn6CbV5ymZ2VkY2YnqWzuZJ4jKKqqpuzm6yYwZ7FlrGr"
"aKxUq0W6SoqFj4WMfZJwIXIlfpSBtoJyjGmQd5J1l4B/hoSPhYV/jmprmXGPZWd+nKJ+cX5+gYOIiod7fXd8QlZlW0xdcXdzbnpvc2NXRT0aNVdweI+GfY+C"
"eH90aWJ8nZaOi6WKmouWd5ZdhGaViJCYi6Z7p5SFfohtjVWUkntvfFt+Q4Keh5CKfIZjhoyIh4GAdHd2eJF7e3p8cXSEgMZqbmlvdH6FfGxcSiMXWVdRVV13"
"h4FtV0g4OkpST0BBbYqPeGVqcW1/fnd7coebjG1dW1ttj32IhHyEcnyHg4OAg3N7bISEf4KFfId0foF8eoV3jXaMfol8eXl0doSDhISBfXp1hIp9h26FiHiF"
"g4OVmqKin5mGenNjYGhurLa6tqF2PywdCREzXL/L0eHkmFQzJzZMXmlpZ2tunZRrXG+AhHNp"
        ;
        static constexpr char alphabet[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        int table[256]{};
        for(int i=0;i<64;i++)table[(unsigned char)alphabet[i]]=i;
        int rem=0,j=0;
        unsigned pack=0;
        for(unsigned char c:data){
            if(!c||c=='=')break;
            pack=(pack<<6)|unsigned(table[c]);
            rem+=6;
            if(rem>=8){
                rem-=8;
                if(j<N)w[j++]=float(int((pack>>rem)&255)-128);
            }
        }
        int p=0,offset=0;
        auto dequant=[&](int a,int b){
            for(int i=0;i<a;i++)for(int k=0;k<b;k++)w[offset++]*=scalebias[p+2*k];
            p+=2*b;
        };
        dequant(184,160);dequant(160,128);dequant(128,96);dequant(96,111);
    }
    static const WakeNet& instance(){static const WakeNet net{};return net;}
    void forward(const float* x,float* y)const{
        alignas(32) float a[160],b[128];
        int p=0,offset=0;
        auto dense=[&](int n,int m,const float* in,float* out,bool silu){
            for(int k=0;k<m;k++)out[k]=scalebias[p+2*k+1];
            for(int i=0;i<n;i++){
                const float v=in[i];
                for(int k=0;k<m;k++)out[k]+=v*w[offset+k];
                offset+=m;
            }
            if(silu)for(int k=0;k<m;k++)out[k]/=1.f+std::exp(-out[k]);
            p+=2*m;
        };
        dense(184,160,x,a,true);dense(160,128,a,b,true);dense(128,96,b,a,true);dense(96,111,a,y,false);
    }
};

struct TacticalPolicy {
// Every mode describes one continuous motion in the delayed player's local frame.
    // Keep the original velocity / brake / approach / strafe paths as physical fallbacks.
    Surf wake;
    struct Signal{
        bool on=false;
        double blind=0,next=0,dash=0,swing=0; double ray[52]{};
    };
    array<Signal,MAXP> signals{};
    void readWake() {
        if(observer || n>4)return;
        wake.push(*obs);
        signals={};
        if(lag!=4)return;
        for(int k=0;k<n;++k){
            Person& e=people[k];
            if(!e.active||!e.enemy||!obs->p[k].vis||e.dist>9250)continue;
            const Player& p=e.observed;
            Vec axis=(pos(p)-here).unit();
            if(axis.sq()<0.5)continue;
            alignas(32) float x[Surf::DIM]{},y[112]{};
            wake.encode(*gi,now,k,1,x);
            WakeNet::instance().forward(x,y);
            auto prob=[&](int j){return 1./(1.+6.*std::exp(-double(y[j])));};
            signals[k]={true,prob(54),prob(55),prob(56),prob(57)};
            double norm=5.*std::exp(double(y[58]));
            for(int z=0;z<52;z++)norm+=signals[k].ray[z]=std::exp(double(y[59+z]));
            for(double& v:signals[k].ray)v/=norm;
            if(p.st==S_STUN || p.st==S_DASH || (p.st!=S_FREE && p.timer>=lag && p.st!=S_RECALL))continue;
            const int slot[]={5,6,7,9,11,12};
            double share=.78;
            if(p.st==S_THROW||p.st==S_THROWN)share*=0.75;
            if(p.st==S_SLASHED||p.st==S_KICKED)share*=0.70;
            double old=0,total=0,weight[6];
            for(int h=0;h<6;++h){
                e.model[slot[h]].w=0.;
                total+=weight[h]=std::exp(double(y[48+h]));
            }
            for(int m=0;m<activeModels();++m)old+=e.model[m].w;
            for(int m=0;m<activeModels();++m)e.model[m].w*=(1.-share)/std::max(1.e-8,old);
            Vec mean{};
            for(int h=0;h<6;++h) {
                Model& model=e.model[slot[h]];
                model=e.model[0];
                model.w=weight[h]/total*share;
                Vec start=pos(p),u=start;
                constexpr int times[]={0,2,5,9};
                for(int j=0;j<4;++j) {
                    Vec v=start+(axis*y[8*h+2*j]+axis.left()*y[8*h+2*j+1])*(250.*(4+times[j]));
                    Vec motion=(v-u)*(1./(times[j]-(j?times[j-1]:-4)));
                    for(int l=(j?times[j-1]:-4)+1;l<=times[j];l++){
                        Vec q=v+motion*(l-times[j]);
                        Body& z=l<0?model.history[lag+l]:model.b[l];
                        z.x=ir(q.x);z.y=ir(q.y);
                        z.vx=ir(motion.x);z.vy=ir(motion.y);
                        if(p.st==S_RECALL && (q-start).sq()>360*360){z.st=S_FREE;z.timer=0;}
                    }
                    u=v;
                }
                model.history[lag]=model.b[0];
                Body z=model.b[9];Vec drift=z.speed()*(1./c->run_v);
                if(drift.sq()>1)drift=drift.unit();
                for(int j=9;j<FUTURE;++j){
                    predictStep(z,drift,now+j);
                    model.b[j+1]=z;
                }
                mean=mean+model.b[0].point()*(weight[h]/total);
            }
            if(true) {
                // Shrink the inertial branch toward the posterior when computing enemy reach.
                for(int j=0;j<=6;++j) {
                    Vec u{};
                    for(int h=0;h<6;++h)u=u+e.model[slot[h]].b[j].point()*(weight[h]/total);
                    Body& z=e.model[0].b[j];
                    Vec q=z.point()*.32+u*.68;
                    z.x=ir(q.x);z.y=ir(q.y);
                }
                e.dist=(e.model[0].b[0].point()-here).len();
            }
        }
    }
// A committed throw is invisible during four ticks. Estimate the joint
    // distribution of launch time and lateral intercept in the observer's frame.
    // Emit only high-mass rays. The old geometric prior still covers the tails.
    void learnedRays(int k){
        const Signal& s=signals[k];
        if(!s.on || !people[k].active || !people[k].enemy || people[k].ready>4 ||
           obs->p[k].st==S_THROW || people[k].dist>8000 || now-parryStep[k]<lag)return;
        Vec side=(pos(obs->p[k])-here).unit().left();
        int earliest=std::max(people[k].ready,-lag);
        if(obs->p[k].st!=S_FREE && obs->p[k].st!=S_RECALL)
            earliest=std::max(earliest,int(obs->p[k].timer)-lag);
        struct Candidate {double w; int time; double offset;};
        array<Candidate,52> list{};
        int sz=0;
        for(int u=0;u<4;u++) {
            int time=u*2-4;
            if(time+1<earliest)continue;
            double sum=0;
            for(int z=0;z<13;z++)sum+=s.ray[13*u+z];
            if(sum<.008)continue;
            for(int z=0;z<13;){
                double m=s.ray[13*u+z];
                double off=500.*(z-6);z++;
                if(m<.004)continue;
                if(z<13 && m<.04 && s.ray[13*u+z]<.04){
                    double ne=s.ray[13*u+z++];
                    off+=500.*ne/(m+ne);m+=ne;
                }
                list[sz++]={m,std::max(time,earliest),off};
            }
        }
        int keep=std::min(sz,enemies>1?7:12);
        std::partial_sort(list.begin(),list.begin()+keep,list.begin()+sz,[](const auto& a,const auto& b){return a.w>b.w;});
        for(int i=0;i<keep;++i) {
            int at=list[i].time;
            Vec release=prediction(k,at).point()+prediction(k,at).speed()*(0.4*c->throw_pre);
            Vec aimed=here+side*list[i].offset;
            Vec dir=(aimed-release).unit(1000);
            Dart d;d.st=D_OUT;d.x=ir(release.x);d.y=ir(release.y);d.vx=ir(dir.x);d.vy=ir(dir.y);d.left=c->range;
            Threat h; h.owner=k;h.signal=at+lag+1;h.release=at+int(c->throw_pre)-1;
            h.weight=1.8*list[i].w;
            bool any=false,ruledOut=false;
            for(int j=h.release+1;j<HORIZON && d.st==D_OUT;++j) {
                Line ray=fly(d,release,release,now+j);
                if(j<0){
                    if(segmentSq(ray.a-selfAt(now+j),ray.b-selfAt(now+j+1))<(dartRadius-80)*(dartRadius-80)){
                        ruledOut=true; break;
                    }
                }else if(ray.on) {h.s[j]=ray;any=true;}
            }
            if(any&&!ruledOut)threats.push_back(h);
        }
    }

    bool observer=false, searched=false;
    Route lastRoute;
    array<Reflection,MAXP> mirror{};
    const GameInfo* gi=nullptr;
    const Config* c=nullptr;
    const Obs* obs=nullptr;
    vector<Terrain> storage;
    const vector<Terrain>* shared=nullptr;
    const vector<Terrain>& maps() const {return shared?*shared:storage;}
    array<Vec,32> compass{};
    array<Past,HIST> history{};
    array<Player,MAXP> last{};
    array<int,MAXP> lastSeen{};
    array<Person,MAXP> people{};
    array<Learning,MAXP> learned{};
    array<array<TraceFrame,TRACE_STEPS>,MAXP> trace{};
    array<int,MAXP> parryStep{};
    array<Vec,MAXP> parryPoint{};
    array<Fog,MAXP> fog{};
    vector<Threat> threats;
    vector<Rush> rushes;
    int now=0, lag=0, seat=0, n=0, enemies=0, focus=-1;
    Vec here, home, previousMove;
    double nearest=30000;
    double recovery=1;
    double pressure=0;
    vector<float> strategy;
    int strategyPhase=-1, strategyTime=-100, strategyDart=-1;
    vector<i64> kickDisplacement;
    struct Landing { int x=0, y=0, vx=0, vy=0, first=-1; bool fatal=false; };
    mutable array<Landing,4096> kickCache{};
    mutable int wallSlides=0;
    double flank=0;
    int blockedRun=0;
    array<int,MAXP> contactTime{};
    array<Vec,MAXP> contactPos{};
    double dartRadius=0;

    int activeModels() const { return n<=4 && !observer?MODES:11; }
    int phase(int t) const {
        if(t<c->col_start) return 0;
        return std::min(int(maps().size())-1,1+int((t-c->col_start)/c->col_every));
    }
    const Terrain& land(int t) const { return maps()[phase(t)]; }
    bool pit(Vec p,int t) const { return cell_of_point(*c,gi->M(),ir(p.x),ir(p.y),t)==C_PIT; }
    bool wall(Vec a,Vec b,int t) const {
        return wall_between(land(t).map,ir(a.x),ir(a.y),ir(b.x),ir(b.y));
    }
    bool pitBehind(Vec victim,Vec direction,int first) const {
        Vec v=direction.unit(c->kick_v);
        int vx=int(ir(v.x)),vy=int(ir(v.y)),x=int(ir(victim.x)),y=int(ir(victim.y));
        int last=first+int(c->kick_stun)-1;
        i64 ex=x+(vx<0?-1:1)*kickDisplacement[std::abs(vx)];
        i64 ey=y+(vy<0?-1:1)*kickDisplacement[std::abs(vy)];
        i64 pad=c->body_r+2;
        const Terrain& z=land(first);
        if(!z.wallsInBox(cell_index(std::min<i64>(x,ex)-pad),cell_index(std::min<i64>(y,ey)-pad),
                         cell_index(std::max<i64>(x,ex)+pad),cell_index(std::max<i64>(y,ey)+pad)))
            return cell_of_point(*c,gi->M(),ex,ey,last)==C_PIT;
        // Adjacent hypotheses share a landing estimate. Keep exact phase transitions distinct.
        int tx=int(rdiv(x,40)),ty=int(rdiv(y,40)),ux=int(rdiv(vx,8)),uy=int(rdiv(vy,8));
        int terrainKey=phase(first)==phase(last)?phase(first):-1-first;
        unsigned key=unsigned(tx)*23981u+unsigned(ty)*17077u+unsigned(ux)*1031u+unsigned(uy)*733u+unsigned(terrainKey);
        Landing& cached=kickCache[(key^(key>>13))%kickCache.size()];
        if(cached.first==terrainKey && cached.x==tx && cached.y==ty && cached.vx==ux && cached.vy==uy) return cached.fatal;
        if(wallSlides>=70) return cell_of_point(*c,gi->M(),ex,ey,last)==C_PIT && !wall(victim,vec(ex,ey),first);
        ++wallSlides;
        Body b; b.x=x; b.y=y; b.vx=vx; b.vy=vy; b.st=S_STUN; b.timer=int(c->kick_stun);
        for(int t=first;t<=last;++t) advance(b,{},t);
        cached={tx,ty,ux,uy,terrainKey,pit(b.point(),last)};
        return cached.fatal;
    }
    bool kickProtected(const Body& b) const {
        return b.st==S_STUN || (b.st==S_FREE && b.timer>0);
    }
    void init(const GameInfo& game) {
        gi=&game; c=&gi->cfg; seat=gi->seat; n=gi->n;
        dartRadius=c->body_r+c->dart_r;
        kickDisplacement.resize(c->kick_v+1);
        for(int initial=0;initial<=c->kick_v;++initial) {
            i64 speed=initial, distance=0;
            for(int j=0;j<c->kick_stun && speed;++j) {
                distance+=speed;
                speed=rdiv(speed*c->kick_keep,1000);
            }
            kickDisplacement[initial]=distance;
        }
        for(int i=0;i<32;++i) compass[i]={std::cos(2*PI*i/32),std::sin(2*PI*i/32)};
        const Map& base=gi->M();
        if(!shared)storage.resize(base.nwave+1);
        Vec sum{}; double total=0;
        for(int y=0;y<base.ny;++y) for(int x=0;x<base.nx;++x) {
            if(base.wave(x,y)<0 && (base.at(x,y)==C_GRASS || base.at(x,y)==C_FLOOR)) {
                sum=sum+vec(cell_center(x),cell_center(y)); total++;
            }
        }
        home=total?sum*(1/total):vec(base.width()/2,base.height()/2);
        if(!shared)for(int f=0;f<=base.nwave;++f) makeTerrain(f);
        lastSeen.fill(-1000); contactTime.fill(-1000); parryStep.fill(-1000);
        for(int k=0;k<n;++k) {
            last[k].x=gi->spx[k]; last[k].y=gi->spy[k]; lastSeen[k]=0;
        }
        threats.reserve(140);
    }
    void makeTerrain(int f) {
        Terrain& z=storage[f];
        const Map& base=gi->M();
        int t=f?int(c->col_start+(f-1)*c->col_every):0;
        z.map=live_map(*c,base,t);
        int nx=base.nx,ny=base.ny,N=nx*ny;
        z.room.resize(N); z.core.assign(N,1e5f); z.wallNear.resize(N);
        z.wallPrefix.assign((nx+1)*(ny+1),0);
        for(int y=0;y<ny;++y) {
            int row=0;
            for(int x=0;x<nx;++x) {
                row+=z.map.at(x,y)==C_WALL;
                z.wallPrefix[(y+1)*(nx+1)+x+1]=z.wallPrefix[y*(nx+1)+x+1]+row;
            }
        }
        vector<char> okay(N);
        using Node=std::pair<float,int>;
        std::priority_queue<Node,vector<Node>,std::greater<Node>> pq;
        for(int y=0;y<ny;++y) for(int x=0;x<nx;++x) {
            int j=y*nx+x;
            Vec p=vec(cell_center(x),cell_center(y));
            int near=0;
            double minSq=3500*3500;
            for(int dy=-5;dy<=5;++dy) for(int dx=-5;dx<=5;++dx) {
                int cell=z.map.at(x+dx,y+dy);
                if(cell==C_WALL && std::abs(dx)<=2 && std::abs(dy)<=2) near=1;
                if(cell!=C_PIT && cell!=C_WALL) continue;
                double a=std::max(0.0,std::abs(dx)*double(CELL)-CELL*0.5);
                double b=std::max(0.0,std::abs(dy)*double(CELL)-CELL*0.5);
                minSq=std::min(minSq,a*a+b*b);
            }
            z.wallNear[j]=char(near); z.room[j]=float(std::sqrt(minSq));
            int cell=z.map.at(x,y);
            okay[j]=(cell==C_GRASS || cell==C_FLOOR);
            if(!okay[j]) continue;
            if(base.wave(x,y)<0) {
                float priority=float(0.13*(p-home).len() + 0.33*std::max(0.0,1300-z.room[j]*1.0));
                z.core[j]=priority; pq.push({priority,j});
            }
        }
        while(!pq.empty()) {
            auto [value,j]=pq.top(); pq.pop();
            if(value!=z.core[j]) continue;
            int x=j%nx,y=j/nx;
            for(int dy=-1;dy<=1;++dy) for(int dx=-1;dx<=1;++dx) {
                if((!dx&&!dy)||!base.inside(x+dx,y+dy)) continue;
                int k=(y+dy)*nx+x+dx;
                if(!okay[k]) continue;
                float cost=dx&&dy?707.f:float(CELL);
                if(dx&&dy && (!okay[y*nx+x+dx] || !okay[(y+dy)*nx+x])) cost+=500;
                float nv=value+cost+(z.room[k]<300?85:0);
                if(nv<z.core[k]) { z.core[k]=nv; pq.push({nv,k}); }
            }
        }
        for(int j=0;j<N;++j) {
            if(z.core[j]>50000) {
                Vec p=vec(cell_center(j%nx),cell_center(j/nx));
                z.core[j]=float((p-home).len()+650);
            }
        }
        z.edges.resize(N); z.brush.resize(N); z.usable=okay;
        for(int y=0;y<ny;++y) for(int x=0;x<nx;++x) {
            int j=y*nx+x;
            if(!okay[j]) continue;
            Vec from=vec(cell_center(x),cell_center(y));
            if(z.map.at(x,y)==C_GRASS) {
                int count=0;
                for(int dy=-2;dy<=2;++dy) for(int dx=-2;dx<=2;++dx) count+=z.map.at(x+dx,y+dy)==C_GRASS;
                z.brush[j]=0.7f+0.3f*count/25.f;
            }
            for(int dy=-1;dy<=1;++dy) for(int dx=-1;dx<=1;++dx) {
                if((!dx&&!dy)||!base.inside(x+dx,y+dy)) continue;
                int q=(y+dy)*nx+x+dx;
                if(!okay[q]) continue;
                float cost=(dx&&dy?1.4142f:1.f)*CELL/1000.f;
                if(dx&&dy && (!okay[y*nx+x+dx] || !okay[(y+dy)*nx+x])) cost+=0.28f;
                if(z.wallNear[q] && circle_hits_wall(z.map,c->body_r,cell_center(x+dx),cell_center(y+dy))) cost+=0.52f;
                z.edges[j].push_back({q,cost});
            }
            double jump=c->dash_t*c->dash_v;
            for(int u=0;u<32;u+=2) {
                Vec end=from+compass[u]*jump;
                int xx=cell_index(ir(end.x)),yy=cell_index(ir(end.y));
                if(!base.inside(xx,yy) || !okay[yy*nx+xx]) continue;
                bool crosses=false,clear=true;
                for(int p=1;p<=6;++p) {
                    Vec v=from+compass[u]*(jump*p/6);
                    int tx=cell_index(ir(v.x)), ty=cell_index(ir(v.y));
                    crosses|=z.map.at(tx,ty)==C_PIT;
                    if(circle_hits_wall(z.map,c->body_r,ir(v.x),ir(v.y))) { clear=false; break; }
                }
                if(clear && crosses) z.edges[j].push_back({yy*nx+xx,2.45f});
            }
        }
    }

    void updateStrategy() {
        int f=phase(now), ds=int(obs->my_dart().st);
        if(focus>=0 && wall(here,prediction(focus,0).point(),now)) blockedRun=std::min(100,blockedRun+1);
        else blockedRun=std::max(0,blockedRun-6);
        flank=sat((blockedRun-24)/40.);
        if(strategyPhase==f && strategyDart==ds && now-strategyTime<7) return;
        strategyPhase=f; strategyDart=ds; strategyTime=now;
        const Terrain& z=maps()[f];
        int nx=z.map.nx,ny=z.map.ny,N=nx*ny;
        strategy.assign(N,-100);
        using Node=std::pair<float,int>;
        std::priority_queue<Node> pq;
        bool hand=ds==D_HAND;
        double late=sat((now-c->col_start+70)/110.);
        for(int i=0;i<N;++i) {
            if(!z.usable[i]) continue;
            int x=i%nx,y=i/nx; Vec p=vec(cell_center(x),cell_center(y));
            double q=-(0.25+0.64*late)*z.core[i]/1000+0.53*std::min(2.,z.room[i]/1000.);
            i64 fall=cell_fall_step(*gi,x,y);
            if(fall>=0) q-=12*sat((now+48+std::min(22.,(p-here).len()/c->run_v)-fall)/42.);
            double closest=100,second=100;
            for(int k=0;k<n;++k) if(people[k].active && people[k].enemy) {
                double d=(p-prediction(k,2).point()).len()/1000.;
                if(d<closest) { second=closest; closest=d; } else second=std::min(second,d);
                if(people[k].ready<7) q-=(hand?0.75:1.35)*std::max(0.,3.9-d);
            }
            if(closest<90) {
                q-=(hand?0.46:0.17)*std::max(0.,closest-5.1);
                if(closest>c->see_r/1000.+0.15) q+=z.brush[i]*(hand?5.2:2.4);
            }
            if(focus>=0 && closest<9.1 && flank>0.10) {
                bool blocked=wall(p,prediction(focus,2).point(),now);
                if(hand && !blocked) q+=4.9*flank*sat((8.4-closest)/3.0);
                if(!hand && blocked && people[focus].ready<6) q+=2.7*flank*sat((8.6-closest)/3.0);
            }
            q-=0.86*std::max(0.,5.4-second);
            if(ds==D_GROUND || ds==D_RISE) q-=recovery*0.63*std::min(6.,(pos(obs->my_dart())-p).len()/1000.);
            strategy[i]=float(q); pq.push({float(q),i});
        }
        while(!pq.empty()) {
            auto [value,i]=pq.top(); pq.pop();
            if(value!=strategy[i]) continue;
            for(auto e:z.edges[i]) {
                float candidate=value-e.meters*0.54f;
                if(candidate>strategy[e.to]) { strategy[e.to]=candidate; pq.push({candidate,e.to}); }
            }
        }
        for(int i=0;i<N;++i) if(!z.usable[i]) {
            float v=-99;
            for(int dy=-1;dy<=1;++dy) for(int dx=-1;dx<=1;++dx) {
                int x=i%nx+dx,y=i/nx+dy;
                if(z.map.inside(x,y) && z.usable[y*nx+x]) v=std::max(v,strategy[y*nx+x]);
            }
            strategy[i]=v-0.6f;
        }
    }
    void begin(Body& b,int act,Vec aim,bool hand) const {
        bool cancel=b.st==S_DASH && c->dash_slash && b.timer>c->dash_post && b.timer<=c->dash_post+c->dash_t && act==A_MELEE;
        if(b.st!=S_FREE && !cancel && b.st!=S_RECALL) return;
        if(act==A_NONE) return;
        Vec dir=aim.unit(1000);
        b.ax=ir(dir.x); b.ay=ir(dir.y);
        if(act==A_DASH) { b.st=S_DASH; b.timer=int(c->dash_pre+c->dash_t+c->dash_post); }
        else if(act==A_THROW) { b.st=S_THROW; b.timer=int(c->throw_pre); }
        else if(act==A_MELEE) { b.st=hand?S_SLASH:S_KICK; b.timer=int(hand?c->slash_pre:c->kick_pre); }
        else if(act==A_RECALL && b.st!=S_RECALL) { b.st=S_RECALL; b.timer=int(c->recall_pre); }
    }
    // Simulate a single body with the same speed cap and wall slide as the referee.
    bool advance(Body& b,Vec move,int t) const {
        const Terrain& z=land(t);
        bool dash=b.st==S_DASH && b.timer>c->dash_post && b.timer<=c->dash_post+c->dash_t;
        bool airborne=(dash && b.timer>c->dash_post+1) || (b.st==S_STUN && b.timer>1);
        i64 vx,vy;
        if(dash) {
            vx=rdiv(b.ax*c->dash_v,1000); vy=rdiv(b.ay*c->dash_v,1000);
        } else if(b.st==S_STUN) {
            vx=b.vx; vy=b.vy;
        } else {
            double speed=b.st==S_FREE?c->run_v:(b.st==S_THROW || b.st==S_THROWN)?c->run_v*c->throw_move/100.:0;
            Vec target=move*speed;
            vx=ir(target.x); vy=ir(target.y);
            i64 dx=vx-b.vx,dy=vy-b.vy;
            i64 q=dx*dx+dy*dy;
            if(q>=(c->acc+1)*(c->acc+1)) {
                i64 l=(i64)std::sqrt(double(q));
                vx=b.vx+rdiv(dx*c->acc,l); vy=b.vy+rdiv(dy*c->acc,l);
            }
        }
        if(z.wallNear[z.index(b.point())] || z.wallNear[z.index(vec(b.x+vx,b.y+vy))])
            move_body(z.map,c->body_r,b.x,b.y,vx,vy);
        else { b.x+=vx; b.y+=vy; }
        b.vx=vx; b.vy=vy;
        if(dash && b.timer==c->dash_post+1) {
            b.vx=rdiv(vx*c->run_v,c->dash_v); b.vy=rdiv(vy*c->run_v,c->dash_v);
        } else if(b.st==S_STUN) {
            b.vx=rdiv(vx*c->kick_keep,1000); b.vy=rdiv(vy*c->kick_keep,1000);
        }
        if(b.st!=S_FREE && b.st!=S_DEAD && --b.timer<=0) {
            if(b.st==S_THROW) { b.st=S_THROWN; b.timer=int(c->throw_post); }
            else if(b.st==S_SLASH) { b.st=S_SLASHED; b.timer=int(c->slash_post); }
            else if(b.st==S_KICK) { b.st=S_KICKED; b.timer=int(c->kick_post); }
            else { b.timer=b.st==S_STUN?1:0; b.st=S_FREE; }
        } else if(b.st==S_FREE && b.timer>0) --b.timer;
        return airborne || !pit(b.point(),t);
    }
    void predictStep(Body& b,Vec intent,int t) const {
        Body old=b;
        if(advance(b,intent,t)) return;
        // At a pit rim most opponents turn or stop. Preserve lock timers.
        if(old.st==S_FREE || old.st==S_THROW || old.st==S_THROWN) {
            Body bx=old,by=old;
            bool x=advance(bx,{intent.x,0},t), y=advance(by,{0,intent.y},t);
            if(x && (!y || (bx.point()-old.point()).sq()>(by.point()-old.point()).sq())) b=bx;
            else if(y) b=by;
            else { b.x=old.x; b.y=old.y; b.vx=b.vy=0; }
        } else { b.x=old.x; b.y=old.y; }
    }
    Vec selfAt(int t) const { return t>=now?here:pos(history[std::max(0,t)%HIST].me); }
    Player hiddenPlayer(int k,int t) {
        Player p=last[k];
        Vec old=pos(p),myPast=selfAt(t);
        int age=std::max(0,t-lastSeen[k]);
        Vec estimate=old+vel(p)*std::min(4,age);
        const Terrain& z=land(t); const Map& m=z.map; int N=m.nx*m.ny;
        Fog& f=fog[k];
        if(f.entry!=lastSeen[k] || f.phase!=phase(t)) {
            f.entry=lastSeen[k]; f.phase=phase(t); f.reach.assign(N,1e7f);
            using Node=std::pair<float,int>;
            std::priority_queue<Node,vector<Node>,std::greater<Node>> pq;
            double closest=1e20;
            for(int i=0;i<N;++i) if(m.c[i]==C_GRASS) {
                Vec pt=vec(cell_center(i%m.nx),cell_center(i/m.nx));
                closest=std::min(closest,(pt-old).len());
            }
            for(int i=0;i<N;++i) if(m.c[i]==C_GRASS) {
                Vec pt=vec(cell_center(i%m.nx),cell_center(i/m.nx)); double dist=(pt-old).len();
                if(dist<=std::max(closest+180.,double(c->run_v)+CELL*0.72)) {
                    f.reach[i]=float(dist); pq.push({float(dist),i});
                }
            }
            while(!pq.empty()) {
                auto [d,i]=pq.top(); pq.pop();
                if(d!=f.reach[i]) continue;
                for(auto edge:z.edges[i]) if(m.c[edge.to]==C_GRASS && edge.meters<1.35) {
                    float nd=d+edge.meters*1000;
                    if(nd<f.reach[edge.to]) { f.reach[edge.to]=nd; pq.push({nd,edge.to}); }
                }
            }
        }
        vector<std::pair<Vec,double>> locations;
        double minD=1e30,bestWeight=-1,reach=age*c->run_v+CELL*0.82;
        Vec likely=estimate,danger=estimate;
        for(int i=0;i<N;++i) {
            if(m.c[i]!=C_GRASS || f.reach[i]>reach) continue;
            Vec q=vec(cell_center(i%m.nx),cell_center(i/m.nx));
            double dist=(q-myPast).len();
            if(dist<c->see_r-CELL*0.59) continue;
            double stay=(q-estimate).len(), sigma=410+std::min(35,age)*47.;
            double w=0.20+0.78*std::exp(-stay/sigma)+0.85*std::exp(-std::abs(dist-4200)/2500)
                +0.48*std::exp(-z.core[i]/3300.);
            w*=0.12+0.88*sat((dist-c->see_r+CELL*0.65)/CELL);
            if(w>bestWeight) { bestWeight=w; likely=q; }
            if(dist<minD) { minD=dist; danger=q; }
            locations.push_back({q,w});
        }
        if(locations.empty()) {
            double err=1e30; Vec best=estimate;
            for(int i=0;i<N;++i) if(m.c[i]==C_GRASS) {
                Vec q=vec(cell_center(i%m.nx),cell_center(i/m.nx));
                double v=(q-estimate).len()+5*std::max(0.,c->see_r-(q-myPast).len());
                if(v<err) {err=v; best=q;}
            }
            locations.push_back({best,1}); likely=danger=best;
        }
        f.center[0]=likely; f.center[1]=danger;
        for(int j=2;j<4;++j) {
            double best=-1;
            for(auto [q,w]:locations) {
                double d=1e30;
                for(int u=0;u<j;++u) d=std::min(d,(q-f.center[u]).sq());
                if(d*w>best) {best=d*w; f.center[j]=q;}
            }
        }
        for(int iter=0;iter<3;++iter) {
            array<Vec,4> sums{}; f.weight.fill(0);
            for(auto [q,w]:locations) {
                int idx=0;
                for(int j=1;j<4;++j) if((q-f.center[j]).sq()<(q-f.center[idx]).sq()) idx=j;
                sums[idx]=sums[idx]+q*w; f.weight[idx]+=w;
            }
            for(int i=0;i<4;++i) if(f.weight[i]) {
                Vec mean=sums[i]*(1/f.weight[i]); double best=1e30;
                for(auto [q,w]:locations) if((q-mean).sq()<best) {best=(q-mean).sq(); f.center[i]=q;}
            }
        }
        double total=0; for(double w:f.weight) total+=w;
        for(double& w:f.weight) w/=total;
        int central=0;
        for(int j=1;j<4;++j) if(f.weight[j]>f.weight[central]) central=j;
        std::swap(f.center[0],f.center[central]); std::swap(f.weight[0],f.weight[central]);
        f.spread=0;
        for(auto [q,w]:locations) f.spread+=(q-f.center[0]).len()*w/total;
        Vec h=f.center[0];
        p.x=ir(h.x); p.y=ir(h.y); p.vx=p.vy=0; p.st=S_FREE; p.timer=0; p.expose=0; p.cd=0;
        return p;
    }
    Vec priorAim(int policy,int seen,double travel) const {
        Vec base=selfAt(seen);
        const Player& self=history[seen%HIST].me;
        double lead=policy==0?0:policy==1?double(c->delay):policy==2?double(c->delay+c->throw_pre)+0.5*travel:
            double(c->delay+c->throw_pre)+travel;
        Vec v=vel(self);
        if(policy==4 && seen>=3) v=(base-selfAt(seen-3))*(1./3);
        if(v.len()>c->run_v) v=v.unit(c->run_v);
        if(self.st==S_DASH || self.st==S_STUN) {
            Body b(self);
            for(int j=0;j<int(lead+0.5) && b.st!=S_FREE;++j) predictStep(b,{},seen+j);
            return b.point();
        }
        return base+v*lead;
    }
    Vec modeledAim(Vec origin,int seen,double travel) const {
        const Past& own=history[seen%HIST];
        Vec start=pos(own.me),toward=(origin-start).unit();
        Vec drift=vel(own.me)*(1./c->run_v);
        if(drift.sq()>1) drift=drift.unit();
        Vec smooth=seen>=4?(start-selfAt(seen-4))*(1./(4*c->run_v)):drift;
        if(smooth.sq()>1) smooth=smooth.unit();
        Vec goal=own.dart.st==D_GROUND?(pos(own.dart)-start).unit():(home-start).unit();
        const array<Vec,7> motion={drift,Vec{},smooth,goal,toward,toward.left(),toward.left()*(-1)};
        const array<double,7> weight={0.22,0.18,0.19,0.13,0.12,0.08,0.08};
        array<Vec,7> positions{};
        Vec mean{};
        int len=std::clamp(int(std::round(c->delay+c->throw_pre+travel)),3,20);
        for(int m=0;m<7;++m) {
            Body b(own.me);
            for(int j=0;j<len;++j) {
                if(b.st==S_FREE && !motion[m].sq() && !b.vx && !b.vy) break;
                predictStep(b,motion[m],seen+j);
            }
            positions[m]=b.point(); mean=mean+b.point()*weight[m];
        }
        double best=-1; Vec result=mean;
        for(int m=-1;m<7;++m) {
            Vec target=m<0?mean:positions[m]; Vec axis=(target-origin).unit();
            double score=0;
            for(int i=0;i<7;++i) {
                double error=std::abs((positions[i]-origin).dot(axis.left()));
                score+=weight[i]*sat((dartRadius+325-error)/(dartRadius+180));
            }
            if(score>best) { best=score; result=target; }
        }
        return result;
    }
    void learnAim(int k,int r,const Player& p) {
        int when=r-int(c->throw_pre-p.timer);
        Learning& l=learned[k];
        if(p.st!=S_THROW || when<0 || l.lastShot==when) return;
        l.lastShot=when;
        int seen=std::max(0,when-int(c->delay));
        Vec origin=pos(p),dir=vec(p.ax,p.ay).unit(), personal=selfAt(seen);
        if((personal-origin).dot(dir)<0 || (personal-origin).len()>c->range+2200) return;
        double travel=(personal-origin).len()/(0.81*c->dart_v);
        array<double,6> errors{};
        for(int j=0;j<5;++j) errors[j]=std::abs((priorAim(j,seen,travel)-origin).dot(dir.left()));
        errors[5]=std::abs((modeledAim(origin,seen,travel)-origin).dot(dir.left()));
        if(*std::min_element(errors.begin(),errors.end())>1450) return;
        ++l.shots;
        for(int j=0;j<6;++j) {
            double likelihood=std::exp(-errors[j]/600);
            l.aimSkill[j]=0.65*l.aimSkill[j]+0.35*likelihood;
        }
    }
    TraceForecast traceForecast(int k,int t,const Player& p,Vec target) {
        auto& samples=trace[k];
        TraceFrame current;
        current.time=t;
        current.location=pos(p);
        current.velocity=vel(p)*(1./c->run_v);
        current.state=int(p.st);
        current.loadout=(obs->d[k].st==D_HAND?1:0)+(history[t%HIST].dart.st==D_HAND?2:0);
        Vec delta=target-current.location;
        current.radial=delta.unit();
        current.distance=delta.len();
        const auto& past=samples[(t+TRACE_STEPS-4)%TRACE_STEPS];
        current.recent=t>=4 && past.time==t-4?
            (current.location-past.location)*(1./(4*c->run_v)):current.velocity;
        auto local=[&](Vec v) { return Vec{v.dot(current.radial),v.dot(current.radial.left())}; };
        current.localVelocity=local(current.velocity);
        current.localRecent=local(current.recent);
        samples[t%TRACE_STEPS]=current;
        TraceForecast result;
        if(t<14 || (p.st!=S_FREE && p.st!=S_THROWN)) return result;
        struct Match { double loss=1e9; int time=-1; };
        array<Match,4> matches{};
        for(int dt=9;dt<std::min(t+1,TRACE_STEPS-1);++dt) {
            int u=t-dt;
            const TraceFrame& old=samples[u%TRACE_STEPS];
            if(old.time!=u || samples[(u+6)%TRACE_STEPS].time!=u+6) continue;
            if(old.state!=current.state || old.loadout!=current.loadout) continue;
            double gap=std::abs(old.distance-current.distance)/2200.;
            double loss=(old.localVelocity-current.localVelocity).sq()*1.8+
                (old.localRecent-current.localRecent).sq()*1.5+gap*gap+
                std::min(2.0,(old.location-current.location).sq()/16000000.);
            if(loss>=matches.back().loss) continue;
            int slot=0;
            while(slot<3 && matches[slot].loss<=loss) ++slot;
            for(int i=3;i>slot;--i) matches[i]=matches[i-1];
            matches[slot]={loss,u};
        }
        if(matches[0].time<0) return result;
        result.confidence=1./(1.+matches[0].loss);
        int horizon=lag+FUTURE;
        for(int j=0;j<horizon;++j) {
            Vec single=current.velocity, sum{};
            double mass=0;
            for(const Match& found:matches) {
                int u=found.time;
                if(u<0 || u+j+1>=t) continue;
                const auto& next=samples[(u+j+1)%TRACE_STEPS];
                if(next.time!=u+j+1) continue;
                const Vec axis=samples[u%TRACE_STEPS].radial;
                Vec move=current.radial*next.velocity.dot(axis)+current.radial.left()*next.velocity.dot(axis.left());
                if(move.sq()>1.) move=move.unit();
                if(mass==0) single=move;
                double w=1./((0.25+found.loss)*(0.25+found.loss));
                sum=sum+move*w;
                mass+=w;
            }
            result.nearest[j]=single;
            result.mean[j]=mass>0?sum*(1./mass):current.recent;
        }
        return result;
    }
    void trackPeople() {
        const int r=now-lag;
        enemies=0; nearest=1e9; focus=-1;
        double minCost=1e30;
        for(int k=0;k<n;++k) {
            Person& e=people[k];
            e.active=k!=seat && obs->p[k].alive;
            e.enemy=!is_mate(*gi,k) && k!=seat;
            if(!e.active) continue;
            if(obs->p[k].vis) { e.observed=obs->p[k]; last[k]=e.observed; lastSeen[k]=r; }
            else e.observed=hiddenPlayer(k,r);
            e.confidence=obs->p[k].vis?1:0.93/(1+fog[k].spread/3600);
            e.hand=obs->d[k].st==D_HAND && e.observed.st!=S_THROW;
            e.ready=e.hand ? -lag : 100;
            Player& p=e.observed;
            Learning& learning=learned[k];
            if(obs->p[k].vis) learnAim(k,r,p);
            if(obs->p[k].vis && (p.st==S_SLASH || p.st==S_SLASHED) && r-learning.lastParry>c->slash_post+c->slash_pre) {
                const Dart& ours=history[r%HIST].dart;
                if(dart_flying(ours.st) && (pos(ours)-pos(p)).len()<c->slash_reach+2*c->dart_v) {
                    ++learning.parries; learning.lastParry=r;
                }
            }
            Vec target=here;
            for(int j=0;j<n;++j) if(j!=seat && j!=k && gi->team[j]!=gi->team[k] && obs->p[j].alive && obs->p[j].vis &&
                (pos(obs->p[j])-pos(p)).sq()<(target-pos(p)).sq()) target=pos(obs->p[j]);
            Vec v=vel(p);
            Vec carry=v*(1.0/c->run_v);
            if(carry.sq()>1) carry=carry.unit();
            if((p.st==S_THROW || p.st==S_THROWN) && v.sq()>100) carry=v.unit();
            if(p.st==S_DASH) carry=vec(p.ax,p.ay).unit();
            Vec chase=(target-pos(p)).unit(), side=chase.left();
            Vec item=chase;
            if(obs->d[k].st==D_GROUND) item=(pos(obs->d[k])-pos(p)).unit();
            bool still=v.sq()<1600;
            Vec smooth=carry;
            if(r>=4 && learning.record[(r-4)%HIST].time==r-4) {
                smooth=(pos(p)-learning.record[(r-4)%HIST].location)*(1./(4*c->run_v));
                if(smooth.sq()>1) smooth=smooth.unit();
            }
            Vec radial=(home-pos(p)).unit();
            array<Vec,MODES> dir={carry,Vec{},chase,side,side*(-1),chase*(-1),item,(carry+chase*0.6).unit(),smooth,radial,chase};
            array<double,MODES> w={0.24,0.12,0.10,0.055,0.055,0.045,0.045,0.07,0.16,0.07,0.04};
            TraceForecast motif;
            if(obs->p[k].vis && n==2 && !observer) motif=traceForecast(k,r,p,target);
            w[11]=0.11*motif.confidence;
            w[12]=0.17*motif.confidence;
            if(still) { w[0]=0.15; w[1]=0.24; }
            if(obs->d[k].st==D_GROUND) { w[6]+=0.24; w[0]*=0.75; w[2]*=0.5; }
            const int times[3]={4,8,13};
            int context=p.st==S_DASH || p.st==S_STUN ? 4:e.hand ? ((here-pos(p)).len()>7700?0:1):obs->d[k].st==D_GROUND?3:2;
            Forecast& forecast=learning.record[r%HIST];
            if(obs->p[k].vis && forecast.time!=r) {
                for(int u=0;u<3;++u) {
                    if(r<times[u]) continue;
                    const Forecast& old=learning.record[(r-times[u])%HIST];
                    if(old.time!=r-times[u]) continue;
                    for(int m=0;m<activeModels();++m) {
                        double score=std::exp(-(old.point[m][u]-pos(p)).len()/(380+times[u]*46));
                        double& q=learning.success[old.context][m];
                        q+=0.04*(score-q);
                    }
                }
                forecast.time=r; forecast.context=context; forecast.location=pos(p);
            }
            for(int m=0;m<activeModels();++m) w[m]*=std::exp(4.8*learning.success[context][m]);
            if(!obs->p[k].vis) {
                array<double,4> group{};
                for(int m=0;m<activeModels();++m) group[m%4]+=w[m];
                for(int m=0;m<activeModels();++m) w[m]*=fog[k].weight[m%4]/group[m%4];
            }
            double sum=0; for(double a:w) sum+=a;
            for(int m=0;m<activeModels();++m) {
                Model& model=e.model[m]; model.w=w[m]/sum;
                Body b(p);
                if(!obs->p[k].vis) { Vec q=fog[k].center[m%4]; b.x=ir(q.x); b.y=ir(q.y); }
                model.history[0]=b;
                for(int j=0;j<lag+FUTURE;++j) {
                    if(j==lag) model.b[0]=b;
                    Vec intent=dir[m];
                    if(m!=0 && m!=1 && j<2 && !still) intent=carry;
                    if(m==11) intent=motif.nearest[j];
                    if(m==12) intent=motif.mean[j];
                    if(m==6 && obs->d[k].st==D_GROUND) intent=(pos(obs->d[k])-b.point()).unit();
                    if(m==10 && !j && p.st==S_FREE && !p.cd && (target-pos(p)).len()<6300)
                        begin(b,A_DASH,(e.hand?chase:item),e.hand);
                    if((m==10 || m==2) && p.st==S_DASH && b.st==S_DASH && b.timer<=c->dash_post+c->dash_t-1 &&
                        b.timer>c->dash_post && (b.point()+b.speed()-target).len()<c->slash_reach) begin(b,A_MELEE,chase,e.hand);
                    predictStep(b,intent,r+j);
                    if(obs->p[k].vis) for(int u=0;u<3;++u) if(j+1==times[u]) forecast.point[m][u]=b.point();
                    if(j<lag) model.history[j+1]=b;
                    if(j>=lag) model.b[j-lag+1]=b;
                }
            }
            if(obs->d[k].st==D_GROUND) {
                const Vec item=pos(obs->d[k]);
                const double pickSq=c->pick_r*c->pick_r;
                array<double,HORIZON+HIST> pickupMass{};
                for(int m=0;m<activeModels();++m) {
                    for(int j=-lag+1;j<HORIZON-2;++j) {
                        const Body& b=prediction(k,j,m);
                        if((b.point()-item).sq()>pickSq || pit(b.point(),now+j-1)) continue;
                        pickupMass[j+lag]+=e.model[m].w;
                        break;
                    }
                }
                double prob=0;
                for(int j=-lag+1;j<HORIZON-2;++j) {
                    prob+=pickupMass[j+lag];
                    if(prob>=0.18) { e.ready=j; break; }
                }
            }
            e.dist=(e.model[0].b[0].point()-here).len();
            e.occupied=(target-here).sq()>500*500 ? sat((e.dist-(pos(p)-target).len()+350)/3500.) : 0;
            if(e.enemy) {
                enemies++;
                nearest=std::min(nearest,e.dist);
                double cost=e.dist+1000*(1-e.confidence)+(wall(here,e.model[0].b[0].point(),now)?1300:0);
                if(cost<minCost) { minCost=cost; focus=k; }
            }
        }
    }
    const Body& prediction(int k,int dt,int m=0) const {
        return dt<0 ? people[k].model[m].history[std::max(0,lag+dt)] : people[k].model[m].b[std::min(FUTURE,dt)];
    }
    // Own movement is current. A body push can locate a nearby opponent before vision catches up.
    void contactObservation() {
        if(now<=0) return;
        const Past& prev=history[(now-1)%HIST];
        const Action& a=prev.action;
        Body solo(prev.me);
        if(solo.st==S_RECALL && (a.mx || a.my || (a.act!=A_RECALL && a.act!=A_NONE))) {solo.st=S_FREE; solo.timer=0;}
        if(a.act) begin(solo,int(a.act),vec(a.ax,a.ay),prev.dart.st==D_HAND);
        Vec motion=vec(a.mx,a.my)*0.001;
        if(motion.sq()>1) motion=motion.unit();
        advance(solo,motion,now-1);
        Vec push=here-solo.point();
        double len=push.len();
        if(len>12 && len<c->body_r+36 && !circle_hits_wall(land(now-1).map,c->body_r+34,ir(here.x),ir(here.y))) {
            Vec other=here-push.unit(2*c->body_r);
            int owner=-1; double first=1e30,second=1e30;
            for(int k=0;k<n;++k) if(people[k].active) {
                double nearestModel=1e30;
                for(int i=0;i<activeModels();++i) nearestModel=std::min(nearestModel,(people[k].model[i].b[0].point()-other).sq());
                if(nearestModel<first) {second=first;first=nearestModel;owner=k;}
                else second=std::min(second,nearestModel);
            }
            if(owner>=0 && first<3450*3450 && (second>2400*2400 || first<0.18*second)) {
                contactTime[owner]=now; contactPos[owner]=other;
            }
        }
        for(int k=0;k<n;++k) {
            Person& e=people[k];
            int age=now-contactTime[k];
            if(!e.active || age>=lag) continue;
            for(int i=0;i<activeModels();++i) {
                Model& m=e.model[i];
                Body base=age?m.history[lag-age]:m.b[0];
                base.x=ir(contactPos[k].x); base.y=ir(contactPos[k].y);
                for(int j=-age;j<FUTURE;++j) {
                    Body& current=j<0?m.history[lag+j]:m.b[j];
                    const Body& next=j+1<0?m.history[lag+j+1]:m.b[j+1];
                    Vec intent=next.speed()*(1./c->run_v);
                    if(intent.sq()>1) intent=intent.unit();
                    current=base; predictStep(base,intent,now+j);
                }
                m.b[FUTURE]=base;
            }
            e.dist=(e.model[0].b[0].point()-here).len(); e.confidence=1;
            if(e.enemy && (focus<0 || e.dist<nearest+300)) { nearest=e.dist; focus=k; }
        }
    }
    // A parry drops our dart exactly where it started that tick. The player's
    // own dart arrives without the visual delay, so it can identify a recovery
    // window before the opponent's swing animation reaches the observation.
    bool possibleParry(const Dart& prev,const Dart& next,Vec owner,Vec oldOwner,int t) const {
        if(!dart_flying(prev.st) || next.st!=D_GROUND || prev.x!=next.x || prev.y!=next.y) return false;
        Dart natural=prev;
        Line sweep=fly(natural,owner,oldOwner,t);
        // During return hang, another dart can clash with ours without moving
        // our drop point. Delayed enemy weapon observations cannot exclude it.
        return natural.st!=D_GROUND && (!c->clash || (sweep.b-sweep.a).sq()>0);
    }
    void observeParry() {
        if(now<1 || !c->block) return;
        const Dart& prev=history[(now-1)%HIST].dart;
        const Dart& next=obs->my_dart();
        if(possibleParry(prev,next,here,selfAt(now-1),now-1)) {
            int owner=-1;
            double highest=0, second=0;
            Vec drop=pos(next);
            for(int k=0;k<n;++k) {
                const Person& e=people[k];
                if(!e.active || !e.hand) continue;
                double mass=0;
                for(int i=0;i<activeModels();++i) {
                    const Model& m=e.model[i];
                    Vec body=m.b[0].point();
                    if(wall(drop,body,now-1)) continue;
                    double dist=(drop-body).len();
                    mass+=m.w*sat((c->slash_reach+1300-dist)/1300.);
                }
                if(mass>highest) { second=highest; highest=mass; owner=k; }
                else second=std::max(second,mass);
            }
            if(owner>=0 && highest>0.20 && highest>2.4*second) {
                parryStep[owner]=now;
                parryPoint[owner]=drop;
                ++learned[owner].parries;
                learned[owner].lastParry=now;
            }
        }
        for(int k=0;k<n;++k) {
            Person& e=people[k];
            int age=now-parryStep[k];
            if(!e.active || age>=lag || age>=c->slash_post) continue;
            double total=0;
            for(int i=0;i<activeModels();++i) {
                Model& m=e.model[i];
                Body body=age?m.history[lag-age]:m.b[0];
                Vec offset=body.point()-parryPoint[k];
                double dist=offset.len();
                m.w*=0.10+0.90*sat((c->slash_reach+700-dist)/700.);
                if(dist>c->slash_reach) {
                    Vec corrected=parryPoint[k]+offset.unit(c->slash_reach-25);
                    if(!pit(corrected,now-age) && !circle_hits_wall(land(now-age).map,c->body_r,ir(corrected.x),ir(corrected.y))) {
                        body.x=ir(corrected.x);
                        body.y=ir(corrected.y);
                    }
                }
                body.st=S_SLASHED;
                body.timer=int(c->slash_post);
                body.vx=body.vy=0;
                for(int j=-age;j<FUTURE;++j) {
                    Body& slot=j<0?m.history[lag+j]:m.b[j];
                    const Body& upcoming=j+1<0?m.history[lag+j+1]:m.b[j+1];
                    Vec intent=upcoming.speed()*(1./c->run_v);
                    if(intent.sq()>1.) intent=intent.unit();
                    slot=body;
                    predictStep(body,intent,now+j);
                }
                m.b[FUTURE]=body;
                total+=m.w;
            }
            if(total>0) for(Model& m:e.model) m.w/=total;
            e.ready=std::max(e.ready,int(c->slash_post)-age);
            e.dist=(e.model[0].b[0].point()-here).len();
        }
    }
    // Trace closed swept segments, including the stationary part of a returning dart.
    Line fly(Dart& d,Vec owner,Vec oldOwner,int t,bool ownerAlive=true) const {
        if(!dart_flying(d.st)) return {};
        i64 speed=dart_step_len(*c,d);
        i64 x=d.x,y=d.y,st=d.st; Vec a=pos(d);
        bool caught=false;
        if(st==D_OUT) {
            speed=imin(speed,d.left); d.left-=speed;
            x+=rdiv(d.vx*speed,1000); y+=rdiv(d.vy*speed,1000);
        } else if(speed) {
            i64 dx=ir(owner.x)-x,dy=ir(owner.y)-y;
            i64 len=(i64)std::sqrt(double(dx*dx+dy*dy));
            if(len<=speed) { x=ir(owner.x); y=ir(owner.y); caught=true; }
            else { x+=rdiv(dx*speed,len); y+=rdiv(dy*speed,len); }
        }
        i64 hx,hy;
        bool hitWall=(st!=D_CALL || !c->recall_wall) && seg_wall(land(t).map,d.x,d.y,x,y,hx,hy);
        if(hitWall) { x=hx; y=hy; }
        d.x=x; d.y=y; d.age++;
        Vec end=pos(d);
        if(st!=D_OUT) { d.vx=x-ir(a.x); d.vy=y-ir(a.y); }
        if(hitWall) { d.st=D_GROUND; d.age=d.left=d.vx=d.vy=0; }
        else if(st==D_OUT && d.left<=0) { d.st=D_BACK; d.age=0; d.vx=d.vy=0; }
        else if(st!=D_OUT && (caught || (ownerAlive && segmentSq(a-oldOwner,end-owner)<=c->catch_r*c->catch_r))) {
            d.st=ownerAlive ? D_HAND : D_GONE;
            if(ownerAlive) { d.x=ir(owner.x); d.y=ir(owner.y); }
        }
        return {a,end,true};
    }
    void knownDart(int k,int model,double weight) {
        Dart d=obs->d[k];
        const Player& p=obs->p[k];
        if(!dart_flying(d.st) && p.st!=S_THROW && p.st!=S_RECALL) return;
        Threat h; h.known=true; h.weight=weight; h.owner=k;
        h.returning=d.st==D_BACK || d.st==D_CALL || d.st==D_RISE;
        bool any=false;
        for(int j=-lag;j<HORIZON;++j) {
            Vec a,b;
            if(people[k].active) { a=prediction(k,j,model).point(); b=prediction(k,j+1,model).point(); }
            else a=b=pos(p);
            if(j+lag+1==p.timer && p.st==S_THROW && d.st==D_HAND) {
                h.release=j;
                d.st=D_OUT; d.left=c->range; d.age=0; d.x=ir(b.x); d.y=ir(b.y); d.vx=p.ax; d.vy=p.ay;
                continue;
            }
            if(j+lag+1==p.timer && p.st==S_RECALL && d.st==D_RISE) {
                h.release=j;
                d.st=D_CALL; d.age=0;
            }
            const int previousDart=int(d.st);
            Line s=fly(d,b,a,now+j,p.alive!=0);
            if(d.st==D_GROUND && people[k].active && p.alive &&
                (pos(d)-b).sq()<=c->pick_r*c->pick_r && !pit(b,now+j)) d.st=D_HAND;
            const bool recovered=d.st==D_HAND && (s.on || previousDart==D_GROUND);
            if(j>=0 && s.on) { h.s[j]=s; any=true; }
            if(j<0 && s.on) {
                const auto& old=history[(now+j)%HIST];
                const auto& next=history[(now+j+1)%HIST];
                if(next.me.alive && segmentSq(s.a-pos(old.me),s.b-pos(next.me))<
                    (dartRadius-85)*(dartRadius-85)) {
                    // This flight path would have ended our game before this observation.
                    return;
                }
                if(old.me.st==S_SLASH && old.me.timer==1 && c->block) {
                    Vec delta=s.a-pos(next.me);
                    if(delta.len()<=c->slash_reach && delta.dot(vec(old.me.ax,old.me.ay))>=c->block_cos*delta.len() && !wall(pos(next.me),s.a,now+j)) return;
                }
                if(dart_flying(old.dart.st) && next.dart.st==D_GROUND && (pos(next.dart)-s.b).len()<c->dart_v+2*c->dart_r) {
                    int pickup=int(std::ceil(std::max(0.,(b-pos(next.dart)).len()-c->pick_r-350)/c->run_v));
                    people[k].ready=std::min(people[k].ready,j+1+pickup);
                    return;
                }
            }
            if(recovered) {
                people[k].ready=std::min(people[k].ready,j+1);
                break;
            }
            if(d.st==D_GONE) break;
        }
        if(any) threats.push_back(h);
    }
    bool hiddenFrom(int k,int t) const {
        const Player& p=history[std::clamp(t,0,now)%HIST].me;
        if(p.expose || dart_flying(history[std::clamp(t,0,now)%HIST].dart.st)) return false;
        return cell_of_point(*c,gi->M(),p.x,p.y,t)==C_GRASS && (pos(p)-prediction(k,std::clamp(t-now,-lag,FUTURE)).point()).len()>c->see_r;
    }
    void imagined(int k) {
        const Person& e=people[k];
        if(e.ready>=HORIZON-3 || !e.enemy || e.dist>c->range+3800) return;
        int start=std::max(e.ready,-lag);
        if(e.observed.st!=S_FREE) start=std::max(start,int(e.observed.timer)-lag);
        if(start>=HORIZON-3) return;
        double interest=1;
        for(int q=0;q<n;++q) if(q!=k && q!=seat && people[q].active && gi->team[q]!=gi->team[k]) {
            double dist=(prediction(q,0).point()-prediction(k,0).point()).len();
            if(dist<e.dist-700) interest=std::min(interest,0.48);
        }
        const int shots[4]={start,start+2,start+5,start+9};
        const array<double,6> prior={0.19,0.12,0.14,0.15,0.12,0.28};
        array<double,6> weights{};
        double total=0;
        for(int a=0;a<6;++a) {
            weights[a]=prior[a]*std::exp(5.5*learned[k].aimSkill[a]); total+=weights[a];
        }
        for(int u=0;u<4;++u) for(int m=0;m<(obs->p[k].vis?1:n>4?2:4);++m) {
            double place=obs->p[k].vis?1:fog[k].weight[m];
            if(place<0.055) continue;
            int at=shots[u], seen=std::clamp(now+at-int(c->delay),0,now);
            if(at+c->throw_pre>=HORIZON) continue;
            Vec origin=prediction(k,at,m).point();
            Vec self=selfAt(seen);
            double distance=(self-origin).len();
            if(distance>c->range+2400) continue;
            bool hidden=hiddenFrom(k,seen);
            array<Vec,6> dirs{}; array<double,6> mass{}; int count=0;
            for(int a=0;a<6;++a) {
                Vec target=a==5 && n<=4 && (m==0 || place>0.25)?modeledAim(origin,seen,distance/(0.81*c->dart_v)):
                    priorAim(std::min(a,4),seen,distance/(0.81*c->dart_v));
                Vec dir=(target-origin).unit();
                int i=0; while(i<count && dirs[i].dot(dir)<0.9987) ++i;
                if(i==count) dirs[count++]=dir;
                mass[i]+=weights[a]/total;
            }
            for(int a=0;a<count;++a) {
                Vec dir=dirs[a]*1000;
                Vec release=origin+prediction(k,at,m).speed()*(0.40*c->throw_pre);
                Dart d; d.st=D_OUT; d.x=ir(release.x); d.y=ir(release.y); d.vx=ir(dir.x); d.vy=ir(dir.y); d.left=c->range;
                Threat h; h.owner=k;
                h.signal=at+int(c->delay)+1;
                h.release=at+int(c->throw_pre)-1;
                double likelihood=1.;
                if(signals[k].on && !hidden && obs->p[k].st!=S_THROW){
                    double ph=at<0?signals[k].blind:signals[k].next;
                    likelihood=0.49+1.66*sat(ph*3.5);
                    if(at>=4)likelihood=0.6+0.4*likelihood;
                }
                h.weight=likelihood*interest*place*(signals[k].on?.75:1.)*(hidden?0.14:1.0)*(u==0?0.34:u==1?0.26:u==2?0.23:0.17)*mass[a];
                bool any=false;
                for(int j=at+int(c->throw_pre);j<HORIZON && d.st==D_OUT;++j) {
                    Line line=fly(d,origin,origin,now+j);
                    double possible=c->run_v*(j+1)+c->dash_t*(c->dash_v-c->run_v)+dartRadius+600;
                    if(j>=0 && segmentSq(line.a-here,line.b-here)<possible*possible) { h.s[j]=line; any=true; }
                }
                if(any) threats.push_back(h);
            }
        }
    }

    void crossfire(int k) {
        const Person& shooter=people[k];
        if(n!=4 || !shooter.active || shooter.ready>=6 || shooter.occupied<0.15) return;
        int first=std::max(-lag,shooter.ready);
        if(shooter.observed.st!=S_FREE) first=std::max(first,int(shooter.observed.timer)-lag);
        for(int q=0;q<n;++q) if(q!=k && q!=seat && people[q].active && gi->team[q]!=gi->team[k]) {
            for(int at: {first,first+3,first+6}) {
                if(at+c->throw_pre>=HORIZON) continue;
                Vec origin=prediction(k,at).point(),target=prediction(q,at+3).point();
                Vec v=target-origin;
                if(v.len()>c->range+1300 || (here-origin).dot(v)<0 || std::abs((here-origin).dot(v.unit().left()))>3400) continue;
                Vec dir=v.unit(1000);
                Dart d; d.st=D_OUT; d.x=ir(origin.x); d.y=ir(origin.y); d.vx=ir(dir.x); d.vy=ir(dir.y); d.left=c->range;
                Threat h; h.owner=k; h.signal=at+int(c->delay)+1; h.weight=0.18*shooter.occupied;
                h.release=at+int(c->throw_pre)-1;
                bool any=false;
                for(int j=at+int(c->throw_pre);j<HORIZON && d.st==D_OUT;++j) {
                    Line s=fly(d,origin,origin,now+j);
                    if(j>=0) { h.s[j]=s; any=true; }
                }
                if(any) threats.push_back(h);
            }
        }
    }

    void prepareRush(int k) {
        const Person& e=people[k];
        if(!e.active || !e.enemy || e.dist>7600) return;
        const Player& p=e.observed;
        int pre=int(c->dash_pre), travel=int(c->dash_t);
        int total=int(c->dash_pre+c->dash_t+c->dash_post);
        bool known=p.st==S_DASH;
        for(int seed=0;seed<(known?1:3);++seed) {
            int at=known? -lag-(total-int(p.timer)) : -lag+int(p.cd)+seed*4;
            if(!known && p.st!=S_FREE) at=std::max(at,int(p.timer)-lag);
            if(at+pre+3>=HORIZON) continue;
            int seen=std::clamp(now+at-int(c->delay),0,now);
            Vec origin=known?pos(p):prediction(k,at).point();
            if(known) {
                int moved=std::clamp(total-int(p.timer)-pre,0,travel);
                origin=origin-vec(p.ax,p.ay)*(double(moved)*c->dash_v/1000);
            }
            if(!known && (origin-selfAt(seen)).len()>5700) continue;
            for(int m=0;m<(known?1:2);++m) {
                Vec d=known?vec(p.ax,p.ay).unit():(selfAt(seen)+vel(history[seen%HIST].me)*(m?5.:0.)-origin).unit();
                for(int move=1;move<travel;++move) {
                    int hit=at+pre+move+int(c->slash_pre)-1;
                    if(hit<0 || hit>=HORIZON) continue;
                    Vec point=origin+d*((move+1)*c->dash_v);
                    if(pit(point,now+hit) || wall(origin,point,now+hit)) continue;
                    int sight=std::clamp(now+hit-int(c->slash_pre)-int(c->delay)+1,0,now);
                    Vec aim=(selfAt(sight)-point).unit();
                    double w=known?1.0:(m?0.38:0.62)*(seed?0.32:0.36);
                    if(!known && hiddenFrom(k,seen)) w*=0.28;
                    if(!known && signals[k].on)w*=.56+1.43*sat(3.0*signals[k].dash);
                    rushes.push_back({point,aim,d,w,k,hit});
                }
            }
        }
    }

    array<double,FUTURE+1> flight{};
    struct Shot { Vec dir; double quality=0; int target=-1; };
    void prepareEvasion(int k) {
        Person& e=people[k];
        int react=std::min(FUTURE-1,int(c->delay)+1);
        for(int m=0;m<activeModels();++m) {
            Vec side=(e.model[m].b[react].point()-here).unit().left();
            for(int option=0;option<4;++option) {
                Body b=e.model[m].b[react];
                if(b.st==S_RECALL) { b.st=S_FREE; b.timer=0; }
                Evasion& ev=e.evade[m][option];
                Vec move=option%2?side:side*(-1);
                ev.point[react]=b.point();
                bool canDash=option>=2 && e.observed.cd<=lag+react;
                for(int j=react;j<FUTURE;++j) {
                    if(canDash && b.st==S_FREE) {
                        begin(b,A_DASH,move,e.hand); canDash=false;
                    }
                    predictStep(b,move,now+j);
                    ev.point[j+1]=b.point();
                }
            }
        }
    }
    double testAim(int k,Vec origin,Vec aim,double cutoff) const {
        const Person& e=people[k];
        double sum=0;
        int begin=int(c->throw_pre);
        const int react=int(c->delay)+1;
        for(int m=0;m<activeModels();++m) {
            const Model& model=e.model[m];
            double natural=0,early=0,parry=0;
            array<double,4> evasive{};
            auto contact=[&](Vec a,Vec b) {
                double d2=segmentSq(a,b);
                if(d2>(dartRadius+180)*(dartRadius+180)) return 0.;
                return sat((dartRadius+180-std::sqrt(d2))/340);
            };
            for(int j=begin;j<FUTURE;++j) {
                double a=flight[j],b=std::min(cutoff,flight[j+1]);
                if(a>cutoff || b<a || a>=c->range) break;
                Vec from=origin+aim*a, to=origin+aim*b;
                const Body& p=model.b[j];
                double cover=contact(from-p.point(),to-model.b[j+1].point());
                natural=std::max(natural,cover);
                if(j<react) early=std::max(early,cover);
                else {
                    for(int u=0;u<4;++u) {
                        const auto& ep=e.evade[m][u].point;
                        evasive[u]=std::max(evasive[u],contact(from-ep[j],to-ep[j+1]));
                    }
                    int canStart=j+1-int(c->slash_pre);
                    if(c->block && canStart>=react && e.ready<=canStart && model.b[canStart].st==S_FREE) {
                        Vec base=model.b[canStart].point();
                        double sep=(from-base).len();
                        if(sep<=c->slash_reach+200) {
                            double chance=sat((c->slash_reach+200-sep)/420);
                            parry=std::max(parry,chance);
                        }
                    }
                }
            }
            double average=0,least=1;
            for(double q:evasive) { average+=q*0.25; least=std::min(q,least); }
            double distracted=e.occupied*0.19;
            double late=((0.44+distracted)*natural+(0.29-0.4*distracted)*average+(0.27-0.6*distracted)*least)
                *(1-(0.58-0.18*e.occupied)*parry);
            sum+=model.w*(e.enemy?std::max(early,late):std::max(natural,average));
        }
        return sum;
    }
    Shot aimShot(Vec origin,const TurnClock& clock,int limitUs) const {
        Shot result;
        for(int k=0;k<n;++k) {
            const Person& e=people[k];
            if(!e.active || !e.enemy || e.dist>c->range+3500 || e.confidence<0.17) continue;
            array<Vec,30> dirs{};
            int count=0;
            auto add=[&](Vec v) {
                v=v.unit();
                if(v.sq()<0.5) return;
                for(int i=0;i<count;++i) if(dirs[i].dot(v)>(observer?0.99985:0.99996)) return;
                if(count<(int)dirs.size()) dirs[count++]=v;
            };
            Vec average{};
            for(int m=0;m<activeModels();++m) {
                const Model& model=e.model[m];
                double error=1e30; Vec best;
                for(int j=int(c->throw_pre)+1;j<=FUTURE && flight[j-1]<c->range;++j) {
                    Vec delta=model.b[j].point()-origin;
                    double dd=std::abs(flight[j]-delta.len());
                    if(dd<error) { error=dd; best=delta; }
                }
                add(best); average=average+best.unit()*model.w;
            }
            add(average);
            add(e.model[0].b[0].point()-origin);
            add(average+average.left()*0.085); add(average-average.left()*0.085);
            for(int m: {0,1,8}) for(int u=0;u<2;++u) {
                Vec at{}; double err=1e30;
                for(int j=int(c->delay)+2;j<=FUTURE && flight[j-1]<c->range;++j) {
                    Vec d=e.evade[m][u].point[j]-origin;
                    double delta=std::abs(d.len()-flight[j]);
                    if(delta<err) {err=delta; at=d;}
                }
                add(at);
            }
            for(int i=0;i<count;++i) {
                if((i&3)==0 && clock.spent(limitUs)) return result;
                Vec aim=dirs[i],end=origin+aim*double(c->range);
                i64 hx,hy;
                double cutoff=c->range;
                if(seg_wall(land(now).map,ir(origin.x),ir(origin.y),ir(end.x),ir(end.y),hx,hy))
                    cutoff=std::min(cutoff,(vec(hx,hy)-origin).len());
                if(cutoff<100) continue;
                double v=testAim(k,origin,aim,cutoff)*e.confidence;
                for(int q=0;q<n;++q) {
                    if(q==k || !people[q].active || people[q].dist>c->range+2200) continue;
                    Vec rel=prediction(q,0).point()-origin;
                    double along=rel.dot(aim);
                    if(along < -600 || along>cutoff+2000 || std::abs(rel.dot(aim.left()))>3400) continue;
                    v+=testAim(q,origin,aim,cutoff)*(people[q].enemy?0.30:-1.8)*people[q].confidence;
                }
                // A distant wall impact strands the dart outside immediate pickup range.
                if(cutoff<c->range-10 && cutoff>c->pick_r+200) v-=0.042;
                if(v>result.quality) result={aim,v,k};
            }
            if(!observer && result.target==k && result.quality>0.17 && !clock.spent(limitUs-300)){
                Vec primary=result.dir;
                for(double shift:{-0.075,0.075,-0.034,0.034,-0.016,0.016}){
                    Vec aim=(primary+primary.left()*shift).unit(),end=origin+aim*double(c->range);
                    i64 hx,hy;
                    double cutoff=c->range;
                    if(seg_wall(land(now).map,ir(origin.x),ir(origin.y),ir(end.x),ir(end.y),hx,hy))
                        cutoff=std::min(cutoff,(vec(hx,hy)-origin).len());
                    double v=testAim(k,origin,aim,cutoff)*e.confidence;
                    if(cutoff<c->range-10 && cutoff>c->pick_r+200) v-=0.042;
                    if(v>result.quality) result={aim,v,k};
                }
            }
        }
        return result;
    }
    double positionValue(Vec q,int dt,bool picked=false) const {
        const Terrain& z=land(now+dt);
        double room=z.sample(z.room,q)/1000;
        double center=z.sample(z.core,q)/1000;
        double late=sat((now-c->col_start+75)/110.);
        double v=-(0.72+0.92*late)*center + 0.9*std::min(1.7,room);
        v+=(1.0+2.4*flank)*maps()[strategyPhase].sample(strategy,q);
        if(room<0.38) v-=1.65*(0.38-room);
        int cell=cell_of_point(*c,gi->M(),ir(q.x),ir(q.y),now+dt);
        int wave=gi->M().wave(cell_index(ir(q.x)),cell_index(ir(q.y)));
        i64 fall=wave_fall_step(*c,wave);
        if(fall>=0) v-=17*sat(1-(fall-now-dt)/36.);
        bool armed=obs->my_dart().st==D_HAND || picked;
        double near=100,second=100, distFocus=0;
        for(int k=0;k<n;++k) {
            if(!people[k].active) continue;
            Vec en=prediction(k,dt).point();
            double dist=(q-en).len()/1000.;
            if(!people[k].enemy) { v-=1.5*std::max(0.,1.8-dist); continue; }
            if(dist<near) { second=near; near=dist; } else second=std::min(second,dist);
            if(k==focus) distFocus=dist;
            if(people[k].ready<=dt+1) v-=(armed?1.55:2.65)*std::max(0.,(armed?2.55:4.65)-dist);
            if(n==2 && armed && k==focus && obs->d[k].st==D_GROUND && dist<8.0) {
                Vec item=pos(obs->d[k]);
                double enemyWalk=(en-item).len()/1000.;
                double myWalk=(q-item).len()/1000.;
                double open=!wall(q,item,now+dt) && !wall(q,en,now+dt)?1.:0.35;
                double guard=sat((enemyWalk-1.2)/2.6)*sat((7.-enemyWalk)/2.);
                v+=2.3*open*guard*sat((enemyWalk+0.6-myWalk)/2.2);
            }
            if(people[k].ready>dt-1 && dist<5.15) {
                Vec dir=q-en;
                double danger=pitBehind(q,dir,now+dt);
                double nearKick=sat((5.15-dist)/2.9);
                double cost=n==2?3.1+7.3*late:2.4+5.8*late;
                v-=cost*danger*nearKick;
                if(!armed && dist<4.6) v+=(1.7+2.3*late)*pitBehind(en,dir*(-1),now+dt)*nearKick;
            }
        }
        if(focus>=0) {
            double range=people[focus].ready<dt+3?4.0:2.6-1.2*pressure;
            if(armed) v-=(enemies>1?0.67+0.95*pressure:1.38+2.35*pressure)*std::max(0.,distFocus-range);
            if(!armed && obs->my_dart().st!=D_GROUND && obs->my_dart().st!=D_RISE)
                v-=0.38*std::max(0.,distFocus-6.0);
        }

        if(c->mode==M_FFA && enemies>1 && !observer) {
            Vec exposed{};
            double pressureSum=0., cleanChance=0.;
            for(int k=0;k<n;++k) {
                const Person& e=people[k];
                if(!e.active || !e.enemy) continue;
                const Vec delta=prediction(k,dt).point()-q;
                const double d=delta.len();
                if(d>=7300 || wall(q,q+delta,now+dt)) continue;
                const double weight=e.ready<=dt+4 ? (1.-0.28*e.occupied)*sat((7300-d)/4600.) : 0.;
                pressureSum+=weight;
                exposed=exposed+delta.unit(weight);
                const Body& body=prediction(k,dt);
                const bool locked=body.st==S_STUN || body.st==S_RECALL || body.st==S_SLASHED || body.st==S_KICKED;
                if(armed && (locked || e.ready>dt+8)) {
                    const double opportunity=sat((5350-d)/2900.)*sat((d-1200)/1300.);
                    cleanChance=std::max(cleanChance,opportunity*(locked?1.0:0.8)*e.confidence);
                }
            }
            // Approach a vulnerable opponent from a side with an open retreat.
            const double cross=pressureSum-exposed.len();
            v-=4.8*cross;
            if(!armed) v-=1.9*pressureSum;
            v+=3.2*cleanChance*sat(1.-0.78*pressureSum);
        }
        if(enemies>1) v-=1.55*std::max(0.,5.8-second);
        if(cell==C_GRASS && near>c->see_r/1000.) {
            v+=armed?1.7:0.55;
            if(obs->me().expose<=dt && armed) v+=0.8;
        }
        const Dart& d=obs->my_dart();
        if(!picked && (d.st==D_GROUND || d.st==D_RISE)) {
            double dist=(pos(d)-q).len()/1000.;
            v-=recovery*1.42*std::min(6.0,std::max(0.,dist-c->pick_r/1000.));
        }
        return v;
    }

    struct Path {
        array<Vec,HORIZON+1> p{};
        array<int,HORIZON+1> st{};
        double terrainCost=0;
        int pickup=99;
        int meleeHit=-1;
        bool meleeArmed=false;
    };
    Path routePath(const Route& r) const {
        Path path;
        Body b(obs->me());
        bool hand=obs->my_dart().st==D_HAND;
        if(b.st==S_RECALL && r.action!=A_RECALL && (r.move.sq()>0 || r.action)) { b.st=S_FREE; b.timer=0; }
        begin(b,r.action,r.aim,hand);
        if(r.action==A_MELEE && r.follow<0 && b.st==(hand?S_SLASH:S_KICK)) {
            path.meleeHit=b.timer;
            path.meleeArmed=hand;
        }
        Vec move=r.move;
        path.p[0]=here; path.st[0]=b.st;
        for(int j=0;j<HORIZON;++j) {
            if(r.turn==j) move=r.after;
            if(r.follow==j) {
                begin(b,A_MELEE,{1,0},hand);
                if(b.st==(hand?S_SLASH:S_KICK)) {
                    path.meleeHit=j+b.timer;
                    path.meleeArmed=hand;
                }
            }
            Body old=b;
            bool safe=advance(b,move,now+j);
            if(!safe) {
                bool locked=(old.st!=S_FREE && old.st!=S_THROW && old.st!=S_THROWN);
                if(j==0 || locked) path.terrainCost=std::max(path.terrainCost,280.0-4*j);
                else path.terrainCost=std::max(path.terrainCost, std::max(0.,(6.0-j)*0.73));
                b=old; move={};
                safe=advance(b,move,now+j);
                if(!safe) { b.x=old.x; b.y=old.y; b.vx=b.vy=0; }
            }
            path.p[j+1]=b.point(); path.st[j+1]=b.st;
            if(!hand && safe && obs->my_dart().st==D_GROUND &&
                (b.point()-pos(obs->my_dart())).sq()<=c->pick_r*c->pick_r) {
                path.pickup=j;
                hand=true; // Pickup resolves after this tick's action and movement.
            }
        }
        return path;
    }
    double meleeValue(const Path& p,Vec aim,int hit,bool armed) const {
        if(hit<1 || hit>HORIZON) return 0;
        Vec self=p.p[hit];
        double result=0;
        for(int k=0;k<n;++k) {
            const Person& e=people[k];
            if(!e.active || e.dist>7500) continue;
            double score=0;
            for(int m=0;m<activeModels();++m) {
                const Body& b=e.model[m].b[hit];
                Vec delta=b.point()-self;
                double d=delta.len();
                double reach=armed?c->slash_reach:c->kick_reach;
                if(d>reach+270 || (!armed && kickProtected(e.model[m].b[hit-1]))) continue;
                if(d>c->body_r && delta.dot(aim)<d*(armed?c->slash_cos:c->kick_cos)/1000.) continue;
                if(wall(self,b.point(),now+hit-1)) continue;
                double late=sat((now-c->col_start+10)/90.);
                double strength=armed?32.0+13.0*pressure:12.2+5.0*late;
                if(!armed) {
                    strength+=(15+6*late)*pitBehind(b.point(),delta,now+hit);
                    if(b.st==S_DASH || b.st==S_RECALL || b.st==S_SLASHED || b.st==S_KICKED) strength+=2.2;
                }
                score+=strength*sat((reach+220-d)/440)*e.model[m].w;
            }
            result+=score*(e.enemy?e.confidence:-1.8);
        }
        return result;
    }
    Vec meleeAim(const Path& p,int hit) const {
        if(focus<0) return {1,0};
        Vec sum{}; double best=-1;
        for(int k=0;k<n;++k) if(people[k].active && people[k].enemy) {
            Vec v{}; double w=0;
            for(int i=0;i<activeModels();++i) {
                const Model& m=people[k].model[i];
                Vec d=m.b[hit].point()-p.p[hit];
                double factor=m.w*sat((c->slash_reach+750-d.len())/800);
                v=v+d.unit()*factor; w+=factor;
            }
            w*=people[k].confidence;
            if(w>best) { best=w; sum=v; }
        }
        Vec aim=sum.unit();
        return aim.sq()>0.5?aim:(prediction(focus,0).point()-here).unit();
    }
    Vec strikeDirection(const Route& r,const Path& path,int hit) const {
        if(r.parry>=0 && hit>=1 && hit<=HORIZON)
            return (threats[r.parry].s[hit-1].a-path.p[hit]).unit();
        return r.follow>=0 && hit>=1 && hit<=HORIZON ? meleeAim(path,hit) : r.aim;
    }

    double clashFraction(const Line& own,const Line& hostile) const {
        if(!c->clash || !own.on || !hostile.on) return -1;
        const double radiusSq=4.*c->dart_r*c->dart_r;
        const Vec start=own.a-hostile.a;
        if(start.sq()<=radiusSq) return -1;
        const Vec velocity=own.b-hostile.b-start;
        const double length=velocity.sq();
        if(length<1.) return -1;
        const double at=sat(-start.dot(velocity)/length);
        return (start+velocity*at).sq()<=radiusSq ? at : -1;
    }

    bool parries(const Line& ray,const Path& path,Vec aim,int j,int hit,bool slash) const {
        if(!slash || j+1!=hit || !c->block) return false;
        const Vec v=ray.a-path.p[j+1];
        const double d=v.len();
        return d<=c->slash_reach && v.dot(aim)>=d*c->block_cos/1000. &&
            !wall(ray.a,path.p[j+1],now+j);
    }

    double evaluate(Route r,const Shot& shot) const {
        Path path=routePath(r);
        double value=-path.terrainCost;
        value+=0.20*positionValue(path.p[3],3,path.pickup<3)+0.40*positionValue(path.p[7],7,path.pickup<7)
            +0.40*positionValue(path.p[HORIZON],HORIZON,path.pickup<HORIZON);
        if(!observer && r.action==A_RECALL && focus>=0) {
            const int time=obs->me().st==S_RECALL?int(obs->me().timer):int(c->recall_pre);
            for(int k=0;k<n;++k) if(people[k].active && people[k].enemy && people[k].ready<4){
                Vec enemy=prediction(k,0).point();
                if(!wall(here,enemy,now)) value-=(time>=6?9.:3.5)*sat((5350-(enemy-here).len())/1800);
            }
        }
        if(path.pickup<99 && r.action!=A_RECALL) value+=4.3-0.19*path.pickup;
        const int hit=path.meleeHit;
        const bool strike=hit>=1 && hit<=HORIZON;
        const bool armed=path.meleeArmed;
        bool slash=strike && armed;
        Vec strikeAim=strikeDirection(r,path,hit);
        double melee=0;
        if(strike) {
            melee=meleeValue(path,strikeAim,hit,armed);
            double discount=1/(1+0.085*std::max(0,r.follow));
            value+=discount*melee-(armed?4.1:3.7);
        }
        if(r.action==A_THROW) {
            double need=n==2?0.29:enemies>1?0.235:0.27;
            if(shot.target>=0) {
                const Person& target=people[shot.target];
                if(target.ready>4) need-=n==2?0.083:0.065;
                else need+=0.20*sat((target.dist-3700)/2200);
                if(target.hand && learned[shot.target].parries) need+=0.13*sat((target.dist-3400)/1750.);
                need-=0.075*target.occupied;
                if(target.observed.st!=S_STUN) need+=0.12*sat((now-c->col_start)/90.);
                if(shot.target==focus && target.observed.st!=S_STUN)
                    need+=0.15*pressure*sat((target.dist-2100)/1900);
            }
            if(!observer && shot.target>=0) {
                const Person& foe=people[shot.target];
                const double late=sat((now-c->col_start+50)/100.);
                const double recoverable=foe.observed.st==S_STUN?0.:sat((foe.dist-2000)/1650.);
                need+=recoverable*(foe.ready<=4?0.095:0.033)*(1.+late);
                if(enemies>1) need+=0.087*recoverable;
            }
            value+=24*(shot.quality-(n==2?1.32:1.28)*need);
        }
        if(r.action==A_DASH) {
            value-=1.85-1.1*pressure;
            if(focus>=0 && people[focus].ready<7 && nearest<7900 && !hiddenFrom(focus,now)) value-=4.8;
        }
        if(r.action==A_RECALL) {
            double dist=(pos(obs->my_dart())-here).len()/1000.;
            value+=std::min(6.4,1.2+0.85*dist)+1.6*(1-recovery);
            if(obs->me().st==S_RECALL) value+=(c->recall_pre-obs->me().timer)*0.55;
            if(focus>=0 && people[focus].hand && nearest<6500 && !wall(here,prediction(focus,0).point(),now))
                value-=1.5;
        }
        array<Line,HORIZON> own{};
        {
            Dart d=obs->my_dart();
            int start=0;
            if(r.action==A_THROW || obs->me().st==S_THROW) {
                start=int(r.action==A_THROW?c->throw_pre:obs->me().timer);
                d.x=ir(path.p[start].x); d.y=ir(path.p[start].y);
                d.st=D_OUT; d.left=c->range; d.age=0;
                Vec aim=r.action==A_THROW?r.aim:vec(obs->me().ax,obs->me().ay)*0.001;
                d.vx=ir(aim.x*1000); d.vy=ir(aim.y*1000);
            } else if(r.action==A_RECALL) {
                start=int((obs->me().st==S_RECALL?obs->me().timer:c->recall_pre)-1);
                d.st=D_CALL; d.age=0;
            }
            array<double,MAXP> returnHit{};
            for(int j=start;j<HORIZON && dart_flying(d.st);++j) {
                bool back=d.st==D_BACK || d.st==D_CALL;
                own[j]=fly(d,path.p[j+1],path.p[j],now+j);
                if(back) {
                    for(int k=0;k<n;++k) if(people[k].active) {
                        double hitProb=0;
                        for(int m: {0,1,2,3,4}) {
                            const Model& model=people[k].model[m];
                            double d2=segmentSq(own[j].a-model.b[j].point(),own[j].b-model.b[j+1].point());
                            if(d2<(dartRadius+320)*(dartRadius+320))
                                hitProb+=model.w*sat((dartRadius+320-std::sqrt(d2))/460);
                        }
                        returnHit[k]=std::max(returnHit[k],hitProb/(1+0.04*j));
                    }
                    if(d.st==D_HAND) value+=1.4*(1-j/double(HORIZON));
                }
            }
            for(int k=0;k<n;++k) value+=returnHit[k]*(people[k].enemy?12.0:-24.0);
        }

        // Alternate trajectories of an observed flight share one projectile.
        array<array<double,HORIZON+1>,MAXP> clashMass{};
        array<double,HORIZON> flightMass;
        flightMass.fill(1.);
        const bool orderedClashes=c->mode==M_FFA && !observer;
        if(orderedClashes && c->clash && std::any_of(own.begin(),own.end(),[](const Line& s){return s.on;})) {
            for(const Threat& threat:threats) {
                if(!threat.known) continue;
                for(int j=0;j<HORIZON;++j) {
                    const Line& ray=threat.s[j];
                    if(!ray.on) continue;
                    if(parries(ray,path,strikeAim,j,hit,slash)) break;
                    if(clashFraction(own[j],ray)<0) continue;
                    clashMass[threat.owner][j+1]+=threat.weight;
                    break;
                }
            }
            for(int k=0;k<n;++k) for(int j=1;j<HORIZON;++j) {
                clashMass[k][j]=sat(clashMass[k][j]+clashMass[k][j-1]);
                flightMass[j]*=1.-clashMass[k][j];
            }
        }
        array<array<double,HORIZON+1>,MAXP> defeated{};
        array<double,MAXP> interrupted{};
        if(strike || dart_flying(obs->my_dart().st) || r.action==A_THROW || r.action==A_RECALL) {
            for(int k=0;k<n;++k) {
                const Person& e=people[k];
                if(!e.active || !e.enemy || e.dist>c->range+2100) continue;
                for(int i=0;i<activeModels();++i) {
                    const Model& m=e.model[i];
                    double prev=0;
                    for(int j=0;j<HORIZON;++j) {
                        double chance=0;
                        if(own[j].on) {
                            double d2=segmentSq(own[j].a-m.b[j].point(),own[j].b-m.b[j+1].point());
                            if(d2<(dartRadius+110)*(dartRadius+110)) {
                                double react=(j<=c->delay || m.b[j].st==S_STUN)?0.92:0.55;
                                chance=flightMass[j]*react*sat((dartRadius+110-std::sqrt(d2))/270);
                            }
                        }
                        if(slash && j+1==hit) {
                            Vec d=m.b[hit].point()-path.p[hit];
                            double len=d.len();
                            if(len<c->slash_reach+170 && (len<c->body_r || d.dot(strikeAim)>=len*c->slash_cos/1000.) &&
                                !wall(path.p[hit],m.b[hit].point(),now+j))
                                chance=std::max(chance,0.98*sat((c->slash_reach+170-len)/320));
                        }
                        if(strike && !armed && j+1==hit && !kickProtected(m.b[j])) {
                            Vec d=m.b[hit].point()-path.p[hit];
                            double len=d.len();
                            if(len<c->kick_reach+170 && (len<c->body_r || d.dot(strikeAim)>=len*c->kick_cos/1000.) &&
                                !wall(path.p[hit],m.b[hit].point(),now+j))
                                interrupted[k]+=m.w*sat((c->kick_reach+170-len)/320);
                        }
                        prev=std::max(prev,chance);
                        defeated[k][j+1]+=m.w*prev;
                    }
                }
            }
        }
        double speculative=0;
        array<double,MAXP> maxKnown{},meanKnown{},blockReward{};
        for(const Threat& h:threats) {
            // Releases are processed before melee and damage within the same tick.
            const bool matchEndsOnElimination=enemies==1 &&
                (c->mode==M_DUEL || c->mode==M_FFA) &&
                people[h.owner].active && people[h.owner].enemy;
            double launched=1.;
            if(h.release>0) {
                if(!matchEndsOnElimination) launched-=(h.known || enemies==1 ? 0.92 : 0.80)*defeated[h.owner][h.release];
                if(strike && hit<=h.release &&
                    (h.known || h.signal-c->delay-1<hit+c->kick_stun))
                    launched*=1-0.96*interrupted[h.owner];
            }
            double worst=0, clippedWorst=0, interception=-1;
            for(int j=0;j<HORIZON;++j) {
                const Line& line=h.s[j];
                if(!line.on) continue;
                if(slash && j+1==hit && c->block) {
                    Vec delta=line.a-path.p[j+1];
                    double d=delta.len();
                    if(d<=c->slash_reach && delta.dot(strikeAim)>=d*c->block_cos/1000. && !wall(line.a,path.p[j+1],now+j)) {
                        if(h.known) {
                            double retrieve=people[h.owner].active?(prediction(h.owner,j).point()-line.a).len():0.;
                            double reward=(9.5+8.9*sat((retrieve-900)/3500))/(1+0.095*std::max(0,r.follow));
                            const double continuing=matchEndsOnElimination?1.-0.92*defeated[h.owner][j]:1.;
                            blockReward[h.owner]+=reward*h.weight*launched*continuing;
                        }
                        break;
                    }
                }
                const double clash=interception<0 ? clashFraction(own[j],line) : -1;
                if(!orderedClashes && clash>=0 && (line.a-path.p[j]).len()>dartRadius+c->dart_v*0.72)
                    break;
                if(orderedClashes && clash>=0) {
                    clippedWorst=worst;
                    // A conjectured rethrow can follow the same owner's observed clash.
                    interception=h.known ? 1. : flightMass[j];
                    if(h.known)
                        for(int k=0;k<n;++k) if(k!=h.owner) interception*=1.-clashMass[k][j];
                }
                const auto exposure=[&](Vec to) {
                const double d2=segmentSq(line.a-path.p[j],to-path.p[j+1]);
                double pad=h.known?(h.returning?620:300):430;
                if(d2<(dartRadius+pad)*(dartRadius+pad)) {
                    double d=std::sqrt(d2);
                    double risk;
                    if(h.known) {
                        risk=d<=dartRadius ? 1+0.30*sat((dartRadius-d)/350) : 0.65*sat((dartRadius+pad-d)/pad);
                        risk*=118./(1+0.15*j);
                    } else {
                        int freeTicks=0;
                        for(int u=std::max(0,h.signal);u<=j;++u)
                            if(path.st[u]==S_FREE || path.st[u]==S_RECALL) ++freeTicks;
                        double reaction=freeTicks<=1?1.:freeTicks==2?0.85:freeTicks==3?0.54:0.31;
                        risk=(enemies>1?48.:46.)*reaction*sat((dartRadius+pad-d)/(pad+250))/(1+0.055*j);
                    }
                    // The current tick finishes normally, including airborne impacts.
                    // There is no later tick after the final opponent is eliminated.
                    if(matchEndsOnElimination) risk*=1.-0.92*defeated[h.owner][j];
                    return risk;
                }
                return 0.;
                };
                if(orderedClashes && clash>=0) clippedWorst=std::max(clippedWorst,exposure(line.a+(line.b-line.a)*clash));
                worst=std::max(worst,exposure(line.b));
                if(interception>=1.-1e-9 || (!orderedClashes && clash>=0)) break;
            }
            if(interception>=0) worst+=(clippedWorst-worst)*interception;
            worst*=launched;
            if(h.known) { maxKnown[h.owner]=std::max(maxKnown[h.owner],worst); meanKnown[h.owner]+=h.weight*worst; }
            else speculative+=h.weight*worst;
        }
        for(int k=0;k<n;++k) value+=blockReward[k]-0.48*maxKnown[k]-0.52*meanKnown[k];
        value-=speculative;
        array<double,MAXP> rushRisk{};
        for(const Rush& x:rushes) {
            Vec d=path.p[x.time+1]-x.center;
            if(d.sq()>(c->slash_reach+450)*(c->slash_reach+450)) continue;
            double len=d.len();
            double cone=x.aim.dot(d)/std::max(1.,len);
            double aimFactor=0.35+0.65*sat((cone+0.15)/0.65);
            double risk=sat((c->slash_reach+420-len)/830)*aimFactor/(1+0.09*x.time);
            bool blade=people[x.owner].ready<=x.time;
            if(!blade) {
                bool lethal=pitBehind(path.p[x.time+1],d,now+x.time+1);
                risk*=lethal?1.65:people[x.owner].ready<x.time+c->kick_stun?1.05:0.55;
            }
            risk*=1-0.9*defeated[x.owner][x.time];
            if(x.time>=hit) risk*=1-0.94*interrupted[x.owner];
            if(!blade && (r.action==A_RECALL || path.st[x.time]==S_RECALL)) risk*=1.55;
            if(slash && hit<=x.time+1 && hit>=x.time-2) {
                int ahead=x.time+1-hit;
                double slide=ahead==0?0:ahead==1?c->dash_v-2*c->acc:ahead==2?2*c->dash_v-3*c->acc:3*c->dash_v-3*c->acc;
                Vec counter=x.center-x.heading*std::max(0.,slide)-path.p[hit];
                double l=counter.len();
                if(counter.dot(strikeAim)>=l*c->slash_cos/1000. && l<c->slash_reach) risk*=blade&&ahead==0?0.58:0.13;
            }
            rushRisk[x.owner]=std::max(rushRisk[x.owner],risk*x.weight);
        }
        for(int k=0;k<n;++k) value-=rushRisk[k]*25.;
        for(int k=0;k<n;++k) {
            const Person& e=people[k];
            if(!e.active || !e.enemy || e.dist>8000) continue;
            double risk=0;
            for(int m: {0,1,2}) {
                const Model& model=e.model[m];
                double worst=0;
                for(int j=1;j<=HORIZON;++j) {
                    const Body& opponent=model.b[j];
                    if(opponent.st==S_STUN || opponent.st==S_SLASHED || opponent.st==S_KICKED) continue;
                    bool blade=e.ready<=j-int(c->slash_pre);
                    Vec d=path.p[j]-opponent.point();
                    double d2=d.sq(); double reach=c->slash_reach;
                    if(d2>(reach+550)*(reach+550)) continue;
                    if(wall(path.p[j],opponent.point(),now+j-1)) continue;
                    double strength=blade?29.:10.;
                    if(!blade) {
                        if(pitBehind(path.p[j],d,now+j)) strength=31.;
                        else if(e.ready<j+c->kick_stun) strength=22.;
                    }
                    double danger=sat((reach+550-std::sqrt(d2))/720)*strength/(1+0.09*j);
                    if(strike && j>=hit) {
                        Vec target=model.b[hit].point()-path.p[hit];
                        double l=target.len();
                        if(l<reach+150 && strikeAim.dot(target)>=0.48*l) {
                            danger*=1-0.86*sat((reach+150-l)/340);
                        }
                    }
                    if(r.action==A_THROW && j>=c->throw_pre+1) {
                        bool connected=false;
                        for(int i=int(c->throw_pre);i<j;++i) if(own[i].on &&
                            segmentSq(own[i].a-model.b[i].point(),own[i].b-model.b[i+1].point())<dartRadius*dartRadius) { connected=true; break; }
                        if(connected) danger*=0.22;
                    }
                    danger*=1-0.90*defeated[k][j-1];
                    if(strike && j>hit) danger*=1-0.95*interrupted[k];
                    worst=std::max(worst,danger);
                }
                risk+=(m==0?0.46:m==1?0.25:0.29)*worst;
            }
            if(signals[k].on)risk*=.76+.99*sat(3.8*signals[k].swing);
            value-=risk*e.confidence;
        }
        if(focus>=0 && people[focus].ready<4 && nearest<7300 && !hiddenFrom(focus,now)) {
            Vec radial=(prediction(focus,0).point()-here).unit();
            value+=2.2*std::abs((path.p[4]-here).dot(radial.left()))/1000;
        }
        if(r.move.sq()>0) value+=0.08*r.move.dot(previousMove);
        if(r.turn>=0) value-=0.14;
        return value;
    }
    void incorporateReflection() {
        for(int k=0;k<n;++k) {
            const Reflection& guess=mirror[k];
            Person& e=people[k];
            if(!guess.active || !e.active || !e.enemy) continue;
            double share=0.52*guess.confidence;
            // Allocate one of the prior branches to the action sequence predicted by self play.
            Model& model=e.model[10];
            double sum=1.-model.w;
            if(sum<=0) continue;
            for(int m=0;m<activeModels();++m) e.model[m].w*=(1.-share)/sum;
            model.b=guess.path;
            model.w=share;
            if(guess.swing>=0 && guess.swing<HORIZON) {
                int t=guess.swing;
                rushes.push_back({guess.path[t+1].point(),guess.swingAim,{},1.45*guess.confidence,k,t});
            }
            if(obs->d[k].st!=D_HAND || obs->p[k].st==S_THROW) continue;
            Dart d=guess.dart;
            int release=guess.release;
            if(!dart_flying(d.st) && (release<0 || release>=HORIZON)) continue;
            Threat h; h.owner=k; h.known=false; h.signal=std::max(1,release+int(c->delay)-int(c->throw_pre)+1);
            if(d.st==D_HAND) h.release=release-1;
            h.weight=0.95*guess.confidence;
            for(int t=0;t<HORIZON;++t) {
                if(t==release && d.st==D_HAND) {
                    Vec point=guess.path[t].point();
                    d.st=D_OUT; d.x=ir(point.x); d.y=ir(point.y); d.left=c->range; d.age=0;
                    d.vx=ir(1000*guess.throwAim.x); d.vy=ir(1000*guess.throwAim.y);
                }
                if(dart_flying(d.st)) h.s[t]=fly(d,guess.path[t+1].point(),guess.path[t].point(),now+t);
            }
            threats.push_back(h);
        }
    }
    Action decide(const Obs& o,const TurnClock& clock,int limitUs) {
        searched=false;
        lastRoute=Route();
        wallSlides=0; obs=&o; now=int(o.t); lag=std::min(now,int(c->delay)); seat=o.seat;
        here=pos(o.me()); history[now%HIST].me=o.me(); history[now%HIST].dart=o.my_dart();
        Action result;
        if(!o.me().alive) return result;
        auto carry=[&]() {
            result.mx=ir(previousMove.x*1000); result.my=ir(previousMove.y*1000);
            history[now%HIST].action=result;
            return result;
        };
        if(clock.spent(limitUs)) return carry();
        trackPeople();
        readWake();
        contactObservation();
        if(n==2 && !observer) observeParry();
        threats.clear(); rushes.clear();
        if(!observer) incorporateReflection();
        for(int k=0;k<n;++k) if(k!=seat) {
            if(clock.spent(limitUs)) return carry();
            bool multi=people[k].active && (obs->d[k].st==D_BACK || obs->d[k].st==D_CALL || obs->d[k].st==D_RISE
                || (obs->d[k].st==D_OUT && obs->d[k].left<4000));
            if(multi) {
                knownDart(k,0,0.37); knownDart(k,1,0.20); knownDart(k,2,0.16);
                knownDart(k,3,0.095); knownDart(k,4,0.095); knownDart(k,5,0.08);
            } else knownDart(k,0,1);
            if(people[k].active) {
                imagined(k); learnedRays(k);
                if(now-parryStep[k]>=lag) prepareRush(k);
                crossfire(k);
            }
        }
        recovery=1;
        if(o.my_dart().st==D_GROUND || o.my_dart().st==D_RISE) {
            Vec item=pos(o.my_dart()); double myDist=(item-here).len();
            recovery=1-0.64*sat((myDist-1900)/3200);
            for(int k=0;k<n;++k) if(people[k].active && people[k].enemy && people[k].ready<7) {
                double enDist=(item-prediction(k,1).point()).len();
                if(enDist<myDist+500 && enDist<3300) recovery*=0.45;
            }
            if(pit(item,now+3)) recovery*=0.62;
        }
        if(clock.spent(limitUs)) return carry();
        updateStrategy();
        pressure=0;
        if(focus>=0 && o.my_dart().st==D_HAND) {
            const Person& target=people[focus];
            pressure=sat((target.ready-3)/9.)*target.confidence;
            for(int k=0;k<n;++k) if(k!=focus && people[k].active && people[k].enemy && people[k].ready<7 &&
                people[k].dist<5900) pressure*=0.39;
        }
        bool armed=o.my_dart().st==D_HAND;
        bool free=o.me().st==S_FREE || o.me().st==S_RECALL;
        bool cancel=c->dash_slash && o.me().st==S_DASH && o.me().timer>c->dash_post && o.me().timer<=c->dash_t+c->dash_post;
        bool canMove=free || o.me().st==S_THROW || o.me().st==S_THROWN;
        if(!canMove && !cancel) { searched=true; history[now%HIST].action=result; return result; }
        Route best;
        Shot shot;
        if(armed && free && focus>=0 && nearest<c->range+3500) {
            flight[0]=0;
            for(int j=0;j<FUTURE;++j) {
                i64 speed=j<c->throw_pre ? 0 : imax(c->dart_vmin,c->dart_v-(j-c->throw_pre)*c->dart_dec);
                flight[j+1]=std::min(double(c->range),flight[j]+speed);
            }
            for(int k=0;k<n;++k) if(people[k].active && people[k].dist<c->range+3500) prepareEvasion(k);
            shot=aimShot(here+vel(o.me())*(c->throw_move*0.01*c->throw_pre),clock,limitUs-450);
        }
        array<Route,5> beam{};
        int evaluated=0;
        bool budgetSpent=false;
        auto consider=[&](Vec move,int action=A_NONE,Vec aim=Vec{},int follow=-1,int parry=-1,int turn=-1,Vec after=Vec{}) {
            if(budgetSpent) return;
            if((evaluated++ & 1)==0 && clock.spent(limitUs)) {
                budgetSpent=true;
                return;
            }
            Route r{move,aim,action};
            r.follow=follow; r.parry=parry; r.turn=turn; r.after=after;
            r.value=evaluate(r,shot);
            searched=true;
            if(r.value>best.value) best=r;
            if(turn<0 && follow<0 && (action==A_NONE || action==A_THROW)) {
                for(int j=0;j<(int)beam.size();++j) {
                    if(beam[j].value>=r.value) continue;
                    for(int u=int(beam.size())-1;u>j;--u) beam[u]=beam[u-1];
                    beam[j]=r; break;
                }
            }
        };
        vector<Vec> dirs;
        dirs.reserve(40); dirs.push_back({});
        int stride=n>4?4:2;
        for(int i=0;i<32;i+=stride) dirs.push_back(compass[i]);
        if(focus>=0) {
            Vec toward=(prediction(focus,2).point()-here).unit();
            dirs.push_back(toward); dirs.push_back(toward.left()); dirs.push_back(toward.left()*(-1));
            if(pressure>0.2) {
                dirs.push_back((prediction(focus,6,8).point()-here).unit());
                dirs.push_back((prediction(focus,7,2).point()-here).unit());
            }
        }
        dirs.push_back((home-here).unit());
        if(o.my_dart().st==D_GROUND) dirs.push_back((pos(o.my_dart())-here).unit());
        if(canMove && n<=4 && (flank>0.18 || (now>=c->col_start && land(now).wallNear[land(now).index(here)] &&
            land(now).room[land(now).index(here)]<600))) {
            for(int j=0;j<32;j+=4) {
                Vec d=compass[j]*0.52;
                consider(d);
                if(shot.target>=0) consider(d,A_THROW,shot.dir);
            }
        }
        for(size_t i=0;i<dirs.size();++i) {
            Vec d=dirs[i];
            if(canMove || !i || (cancel && i%2==0)) consider(d);
            if(free && focus>=0 && nearest<(armed?4700:3200) && n<=4 && i) {
                for(int delay: {2,4,6}) {
                    Vec at=here+d*(c->run_v*delay);
                    int impact=delay+int(armed?c->slash_pre:c->kick_pre);
                    if((at-prediction(focus,impact).point()).sq()<2200*2200) consider(d,A_NONE,{},delay);
                }
            }
            if(armed && free && c->block) {
                int slot=-1,frame=-1; double priority=-1;
                for(int u=0;u<(int)threats.size();++u) {
                    const Threat& h=threats[u];
                    if(!h.known || h.weight<0.30) continue;
                    for(int wait=1;wait<=6;++wait) {
                        int j=wait+int(c->slash_pre)-1;
                        if(j>=HORIZON || !h.s[j].on) continue;
                        Vec intercept=here+d*(wait*c->run_v);
                        double dist=(h.s[j].a-intercept).len();
                        if(dist>c->slash_reach+120 || dist<dartRadius-260) continue;
                        double score=1.0-std::abs(dist-0.78*c->slash_reach)/c->slash_reach-0.06*wait;
                        if(score>priority) { priority=score; slot=u; frame=wait; }
                    }
                }
                if(slot>=0) consider(d,A_NONE,{},frame,slot);
            }
            if(shot.target>=0 && (i<=1 || n<=4 || i%2==0)) consider(d,A_THROW,shot.dir);
            if(free && !o.me().cd && i) {
                consider(d,A_DASH,d);
                if(c->dash_slash && focus>=0 && nearest<6600 && (armed || people[focus].ready>2 || now>=c->col_start)) {
                    for(int moved=1;moved<c->dash_t;++moved) {
                        int follow=int(c->dash_pre)+moved;
                        Vec expected=here+d*((moved+1)*c->dash_v);
                        if((prediction(focus,follow).point()-expected).sq()<2700*2700)
                            consider(d,A_DASH,d,follow);
                    }
                }
            }
        }
        if((free||cancel) && (nearest<5000 || !threats.empty())) {
            Route r{{},{1,0},A_MELEE};
            Path p=routePath(r);
            int hit=int(armed?c->slash_pre:c->kick_pre);
            if(focus>=0) consider({},A_MELEE,meleeAim(p,hit));
            if(armed && c->block && hit>=1 && hit<=HORIZON) for(const Threat& h:threats)
                if(h.known && h.s[hit-1].on) consider({},A_MELEE,(h.s[hit-1].a-p.p[hit]).unit());
        }
        if(cancel && focus>=0 && nearest<6600) {
            int remaining=int(o.me().timer-c->dash_post);
            for(int delay=1;delay<remaining;++delay) consider({},A_NONE,{},delay);
        }
        if(!budgetSpent && canMove && n<=4 && nearest<9400) {
            auto shortlist=beam;
            for(const Route& r:shortlist) if(r.value>-1e15 && r.value>best.value-18) {
                // Refine both early evasion and later recovery. Check the same budget per branch.
                for(int turn:{4,2,7}) for(int u=0;u<32;u+=4)
                    consider(r.move,r.action,r.aim,-1,-1,turn,compass[u]);
            }
        }
        if(free && c->recall && (o.my_dart().st==D_GROUND || o.my_dart().st==D_RISE)) {
            consider({},A_RECALL);
            if(o.me().st==S_RECALL && o.me().timer<HORIZON-2)
                for(int i=0;i<32;i+=4) consider(compass[i],A_RECALL);
        }
        if(!searched) return carry();
        if(best.action==A_THROW && !budgetSpent && !clock.spent(limitUs-300)) {
            Vec release=routePath(best).p[c->throw_pre];
            Shot corrected=aimShot(release,clock,limitUs);
            if(corrected.target>=0) best.aim=corrected.dir;
        }
        if(best.action!=A_RECALL) { result.mx=ir(best.move.x*1000); result.my=ir(best.move.y*1000); }
        result.ax=ir(best.aim.x*1000); result.ay=ir(best.aim.y*1000); result.act=best.action;
        lastRoute=best;
        previousMove=best.move;
        history[now%HIST].action=result;
        return result;
    }
};
// Roll the delayed public position forward with a locally modelled opponent.
// The same model is offered to every opponent. One-step discrepancies on observations
// which subsequently arrive determine how much of its prediction enters the policy.
struct Undertide {
    TacticalPolicy player;
    array<std::unique_ptr<TacticalPolicy>,MAXP> policies;
    array<GameInfo,MAXP> perspectives;
    array<Past,HIST> own{};
    array<array<Action,MAXP>,HIST> actions{};
    const GameInfo* info=nullptr;
    void init(const GameInfo& gi) {
        info=&gi;
        player.init(gi);

        if(gi.n>4) return;
        for(int k=0;k<gi.n;++k) if(k!=gi.seat) {
            perspectives[k]=gi;
            perspectives[k].seat=k;
            policies[k]=std::make_unique<TacticalPolicy>();
            policies[k]->observer=true; policies[k]->shared=&player.storage;
            policies[k]->init(perspectives[k]);
        }
    }
    static void projectMelee(TacticalPolicy& policy,Reflection& guess,Body b,const Route& plan,
                             Vec followAim,Vec direction,bool followArmed,int t) {
        for(int j=0;j<FUTURE;++j) {
            if(j==plan.turn) direction=plan.after;
            if(j==plan.follow) policy.begin(b,A_MELEE,followAim,followArmed);
            guess.path[j]=b;
            if(guess.swing<0 && (b.st==S_SLASH || b.st==S_KICK) && b.timer==1) {
                guess.swing=j;
                guess.swingAim=vec(b.ax,b.ay).unit();
            }
            policy.predictStep(b,direction,t+j);
        }
        guess.path[FUTURE]=b;
    }
    Action decide(const Obs& o) {
        const TurnClock clock;
        const int modelLimit=o.t==0 ? 6200 : 1750;
        const int playerLimit=o.t==0 ? 14000 : 5700;
        int n=o.n, seat=o.seat, t=int(o.t), r=std::max(0,t-int(info->cfg.delay));
        own[t%HIST].me=o.me();
        own[t%HIST].dart=o.my_dart();
        if(!o.me().alive || n>4) return player.decide(o,clock,playerLimit);
        Obs old=o;
        old.t=r;
        old.p[seat]=own[r%HIST].me;
        old.d[seat]=own[r%HIST].dart;
        Game base(*info,old);
        Game now=base;
        for(int j=r;j<t;++j) {
            now.p[seat]=own[j%HIST].me;
            now.p[seat].team=info->team[seat];
            now.d[seat]=own[j%HIST].dart;
            now.over=false;
            now.step(actions[j%HIST].data());
        }
        now.p[seat]=o.me();
        now.d[seat]=o.my_dart();
        int target=-1;
        double best=-1;
        for(int k=0;k<n;++k) {
            player.mirror[k].active=false;
            if(k==seat || !now.p[k].alive || !old.p[k].vis || !old.p[k].alive || is_mate(*info,k)) continue;
            double distance=(pos(now.p[k])-pos(o.me())).len();
            double priority=10000.-distance;
            if(priority>best) { best=priority; target=k; }
        }
        for(int k=0;k<n;++k) {
            if(k==seat) continue;
            Obs view=old;
            view.t=t; view.seat=k;
            view.p[k]=now.p[k]; view.p[k].vis=1; view.d[k]=now.d[k];
            for(int j=0;j<n;++j) if(j!=k && (!old.p[j].vis || !base.can_see(k,j))) {
                const Player& p=old.p[j]; auto& q=view.p[j];
                q=Player(); q.vis=0; q.alive=p.alive; q.kills=p.kills;
                if(view.d[j].st==D_HAND) view.d[j].x=view.d[j].y=0;
            }
            TacticalPolicy& policy=*policies[k];
            auto& cmd=actions[t%HIST][k]; cmd=Action();

            if(target!=k || !view.p[k].alive || clock.spent(modelLimit)) {
                policy.history[t%HIST].me=view.p[k];
                policy.history[t%HIST].dart=view.d[k];
                Vec carry=vel(view.p[k])*(1000./std::max<i64>(1,info->cfg.run_v));
                cmd.mx=ir(carry.x); cmd.my=ir(carry.y);
                policy.history[t%HIST].action=cmd;
                continue;
            }
            cmd=policy.decide(view,clock,modelLimit);
            if(!policy.searched) continue;
            // Fixed prior for the symmetric best response. Decay with hidden motion.
            double trust=0.45;
            auto& guess=player.mirror[k];
            guess.active=true; guess.confidence=trust;
            guess.dart=view.d[k]; guess.release=-1; guess.swing=-1;
            Route plan=policy.lastRoute;
            Body b(view.p[k]);
            bool hand=view.d[k].st==D_HAND;
            if(b.st==S_RECALL && (cmd.mx || cmd.my || (cmd.act && cmd.act!=A_RECALL))) { b.st=S_FREE; b.timer=0; }
            policy.begin(b,int(cmd.act),vec(cmd.ax,cmd.ay),hand);
            if(b.st==S_THROW) { guess.release=b.timer; guess.throwAim=vec(b.ax,b.ay).unit(); }
            Vec followAim{};
            bool followArmed=hand;
            if(plan.follow>=0) {
                const auto path=policy.routePath(plan);
                followArmed=path.meleeArmed;
                followAim=policy.strikeDirection(plan,path,path.meleeHit);
            }
            projectMelee(policy,guess,b,plan,followAim,vec(cmd.mx,cmd.my)*0.001,followArmed,t);
        }
        Action chosen=player.decide(o,clock,playerLimit);
        actions[t%HIST][seat]=chosen;
        return chosen;
    }
};
}

DART_MAIN(Undertide)
