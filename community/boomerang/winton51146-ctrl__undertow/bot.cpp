/*
Undertow / 逆潮
Community entry for meow-ai-arena, boomerang.
C++17, standard library + dart.hpp. No model files or shared game state.

Changes in this version:
- Fit a latent movement mixture from observed practice games. The labels
  describe overlap with trajectories at four different prediction horizons.
- Estimate the probability of actions inside the four-step observation gap.
- Blend a second network's angular coverage with geometric evasion tests.
- Preserve options against counters and favor quiet flanks in four-player games.
The numeric tables below are signed fixed-point coefficients (scale 4096)
for the two feed-forward networks. Both are trained off-line on separate
practice seeds, not on any run of the published challenge schedule.
Adapted by GPT-6.3 Astra (Persistent) from GPT-6.2 Astra:
chen-006/meow-ai-arena, boomerang/bots/gpt-6.2-astra/player.cpp
commit c82243dacb86d62c3570a0054a05b5e7e0b33bef.

MIT License

Copyright (c) 2026 meow-ai-arena contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/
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
constexpr int FUTURE=22, HORIZON=13, MODES=11, HIST=80;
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

struct Undertow {
    const GameInfo* gi=nullptr;
    const Config* c=nullptr;
    const Obs* obs=nullptr;
    vector<Terrain> terrain;
    array<Vec,32> compass{};
    array<Past,HIST> history{};
    array<Player,MAXP> last{};
    array<int,MAXP> lastSeen{};
    array<Person,MAXP> people{};
    array<Learning,MAXP> learned{};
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

    int phase(int t) const {
        if(t<c->col_start) return 0;
        return std::min(int(terrain.size())-1,1+int((t-c->col_start)/c->col_every));
    }
    const Terrain& land(int t) const { return terrain[phase(t)]; }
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
        terrain.resize(base.nwave+1);
        Vec sum{}; double total=0;
        for(int y=0;y<base.ny;++y) for(int x=0;x<base.nx;++x) {
            if(base.wave(x,y)<0 && (base.at(x,y)==C_GRASS || base.at(x,y)==C_FLOOR)) {
                sum=sum+vec(cell_center(x),cell_center(y)); total++;
            }
        }
        home=total?sum*(1/total):vec(base.width()/2,base.height()/2);
        for(int f=0;f<=base.nwave;++f) makeTerrain(f);
        lastSeen.fill(-1000); contactTime.fill(-1000);
        for(int k=0;k<n;++k) {
            last[k].x=gi->spx[k]; last[k].y=gi->spy[k]; lastSeen[k]=0;
        }
        threats.reserve(140);
    }
    void makeTerrain(int f) {
        Terrain& z=terrain[f];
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
        const Terrain& z=terrain[f];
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
            if(n==4 && enemies>=2) {
                double freedom=1.-sat((now-c->col_start+70.)/100.);
                double space=std::min(7.8,second)+0.65*std::min(5.9,closest);
                q+=1.0*freedom*(0.86*space+0.24*z.core[i]/1000.);
                if(closest>3.2 && hand) q+=2.0*z.brush[i]*freedom;
            }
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
    // Undertow: local, rotation-equivariant features of the delayed observation.
    // There are no map, seed, player identity, or seat indicators. All mutable
    // history is per match. The prediction heads share a small dense network.
    static constexpr int INPUTS=96;
    using Features=array<float,INPUTS>;
    struct Style {
        int frame=-1;
        double throws=0, dashes=0, kicks=0, swipes=0, armed=0, empty=0, side=0;
    };
    array<Style,MAXP> style{};
    struct Currents {
        double shot=0, rush=0, kick=0, swipe=0, fireSoon=0;
    };
    array<Currents,MAXP> flow{};
    Features features(int k) {
        const Person& e=people[k];
        const Player& p=e.observed;
        const Dart& d=obs->d[k];
        const Learning& l=learned[k];
        const int r=now-lag, seen=std::max(0,r-int(c->delay));
        const Past& us=history[r%HIST];
        const Past& then=history[seen%HIST];
        const Terrain& z=land(r);
        Vec pt=pos(p), delta=pos(us.me)-pt;
        Vec f=delta.unit(), s=f.left();
        auto drift=[&](int frames) {
            if(r>=frames && l.record[(r-frames)%HIST].time==r-frames)
                return (pt-l.record[(r-frames)%HIST].location)*(1./frames);
            return vel(p);
        };
        Vec v3=drift(3), v7=drift(7);
        Style& styleK=style[k];
        if(styleK.frame<r && obs->p[k].vis) {
            styleK.frame=r;
            styleK.throws+=p.st==S_THROW && p.timer==c->throw_pre-1;
            styleK.dashes+=p.st==S_DASH && p.timer==c->dash_t+c->dash_pre+c->dash_post-1;
            styleK.kicks+=p.st==S_KICK && p.timer==c->kick_pre-1;
            styleK.swipes+=p.st==S_SLASH && p.timer==c->slash_pre-1;
            styleK.armed+=p.st==S_FREE && e.hand;
            styleK.empty+=p.st==S_FREE && !e.hand;
            styleK.side=0.96*styleK.side+0.04*std::abs(vel(p).dot(s))/c->run_v;
        }
        int index=0;Features a{};
        auto add=[&](double v) { if(index<INPUTS) a[index++]=float(std::clamp(v,-3.,3.)); };
        auto pair=[&](Vec v,double norm) { add(v.dot(f)/norm); add(v.dot(s)/norm); };
        add((delta.len()-4200)/2200);
        add((here-pt).len()/5500);
        pair(here-pos(us.me),1000.);
        pair(pos(then.me)-pos(us.me),1000.);
        pair(vel(p),c->run_v); pair(v3,c->run_v); pair(v7,c->run_v);
        pair(vel(p)-v3,c->run_v);pair(vel(us.me),c->run_v);
        pair(vel(then.me),c->run_v);
        pair(vec(p.ax,p.ay),1000);
        pair((home-pt).unit(),1);add((home-pt).len()/5000);
        add(p.cd*1./c->dash_cd);add(p.cd<=lag);
        add(p.st==S_FREE);add(p.st==S_THROW||p.st==S_THROWN);
        add(p.st==S_DASH);add(p.st==S_STUN);
        add(p.st==S_KICKED||p.st==S_SLASHED);
        add(p.st==S_RECALL);add(p.timer/8.);
        add(e.hand);add(d.st==D_GROUND);add(d.st==D_OUT);add(d.st==D_BACK);
        add(d.age/10.);
        pair(d.st==D_HAND?Vec{}:pos(d)-pt,4000.);
        add(us.dart.st==D_HAND);add(us.dart.st==D_GROUND);add(us.dart.st==D_OUT);
        add(us.dart.st==D_BACK);add(us.me.st==S_DASH);add(us.me.st==S_STUN);
        add(then.dart.st==D_HAND);add(then.me.st==S_FREE);
        add(then.me.expose==0&&cell_of_point(*c,gi->M(),then.me.x,then.me.y,seen)==C_GRASS);
        add(p.expose==0&&cell_of_point(*c,gi->M(),p.x,p.y,r)==C_GRASS);
        add(wall(pt,pos(us.me),r)); add(z.sample(z.room,pt)/1200);
        add(sat((r-c->col_start+40.)/120));add(sat((r-c->col_start+20.)/35));
        add(n>2);add(e.occupied);
        double other=14000;
        for(int q=0;q<n;++q) if(q!=k && q!=seat && people[q].active)
            other=std::min(other,(pos(people[q].observed)-pt).len());
        add(sat((other-delta.len()+1750)/3500));
        add(styleK.throws*30/(styleK.armed+40));
        add(styleK.dashes*60/(styleK.armed+styleK.empty+40));
        add(styleK.kicks*24/(styleK.empty+40));
        add(styleK.swipes*24/(styleK.armed+40)); add(styleK.side);
        // Directional free-space estimates: the same movement intent is quite
        // different in a narrow lane and on an open island.
        for(Vec dir:{f,s,f*(-1),s*(-1),vel(p).unit(),v7.unit(),(s+f).unit(),(f-s).unit()}) {
            double free=0,wallHit=0;
            for(int j=1;j<=5;++j) {
                Vec at=pt+dir*(j*c->run_v*1.5);
                if(pit(at,r+j))break;
                if(z.wallNear[z.index(at)] && circle_hits_wall(z.map,c->body_r,ir(at.x),ir(at.y))) {
                    wallHit=1;break;
                }
                free+=0.2;
            }
            add(free);add(wallHit);
        }
        for(const Model& m:e.model) add(m.w);
        pair(e.model[0].b[5].point()-pt,2200.);
        pair(e.model[8].b[5].point()-pt,2200.);
        add((e.model[0].b[5].point()-e.model[8].b[5].point()).len()/1300.);
        return a;
    }
    // Fixed-point parameters of a 96-56-40-16 MLP, fitted to 301,780
    // samples from 3,328 practice replays on two non-challenge seed sets.
    // Shared trunk; 11-way latent path mixture + five action hazards.
    // No consultations with opponent code or any external resource at runtime.
    static array<float,16> infer(Features input) {
        static constexpr short center[96]={
            2455,4056,-481,4,201,-19,390,-8,328,-10,254,-9,63,2,-259,10,-83,24,403,5,
            3143,-113,3506,702,3002,2821,215,488,55,133,358,720,1632,825,653,470,648,1779,2,1989,
            482,614,579,340,31,2042,2964,296,12,1130,2513,467,587,1905,513,3345,3018,3532,218,327,
            1609,2738,1184,2721,1236,2784,900,2781,1104,3474,580,3032,892,2649,1250,2681,1211,821,863,317,
            183,183,132,305,239,681,250,120,462,-13,397,-11,1691,0,0,0,
        };
        static constexpr short inverse[96]={
            4478,11924,7546,7304,7362,7144,6367,5856,6991,6238,8602,7715,9833,9232,6561,6113,6490,6146,11768,14517,
            9214,8878,10138,14136,9258,8845,18372,12640,24094,23106,14498,12104,8366,10212,11191,12854,12818,6230,8913,8195,
            12713,11475,11753,14838,24094,8192,9159,15807,24094,9165,11642,15234,12192,8212,13631,11406,5330,4821,24094,16583,
            20014,9899,9036,10593,8924,11149,9891,10528,9231,13843,11752,11105,9926,10035,8896,10125,8976,24094,24094,24094,
            24094,24094,24094,24094,24094,24094,24094,24094,8083,7264,9343,8496,9320,24094,24094,24094,
        };
        static constexpr short w0[5376]={
            -968,1484,742,-201,495,-332,-1047,895,640,-1367,1916,-720,-221,767,-1486,1074,582,-934,855,-290,
            -365,-1234,-795,441,-360,-535,-339,1167,-1890,462,2540,1359,1508,-80,815,1076,-1862,-163,-389,25,
            251,-3709,777,-2810,-124,-1880,306,-1353,-1909,-25,146,-150,-570,288,853,1228,-2299,1073,1763,401,
            383,-954,1311,399,-243,-2455,679,-884,-17,816,-1181,1082,1507,1127,237,421,-397,-1710,82,-348,
            -727,-129,43,-277,-2640,1227,1746,2109,1739,-587,351,803,-2729,-497,-940,1732,-238,-2293,385,-1186,
            612,-2448,-230,-1151,-1211,551,952,155,1000,-442,-375,1160,-302,-335,-737,-58,-479,-308,930,871,
            369,1268,351,-45,-722,433,1280,-299,31,393,559,160,-847,-768,-292,267,-380,-145,-627,32,
            -109,1142,-732,470,668,595,365,-91,-916,144,-463,102,475,956,664,1714,706,374,-239,430,
            -639,1765,-311,-213,-753,-316,-219,1745,182,1142,-91,-108,-572,-361,133,-416,-193,-276,2035,80,
            73,2960,-44,72,-249,-335,-474,542,448,428,348,-438,-131,-144,156,-246,-433,-516,-145,-471,
            436,-1115,-465,-405,1188,820,552,724,-969,513,-102,-1339,1313,802,-783,457,300,1298,505,315,
            1793,-1795,-554,-715,924,204,7,490,487,227,-145,-218,330,223,558,-1764,-57,86,433,565,
            -69,-1448,-603,-114,-111,18,145,599,170,248,1222,227,97,44,256,372,575,-984,-97,856,
            -434,-130,350,-48,369,710,-189,-635,-522,23,-101,244,-164,-1623,-604,-252,-372,-2444,-713,-691,
            36,-162,-39,-97,-95,-307,-49,183,-597,-163,-106,18,-196,26,817,720,-23,474,833,75,
            -209,-79,553,31,258,318,-199,588,177,-90,-736,377,-34,1053,-305,482,-82,853,-516,-653,
            23,-385,760,408,-738,-727,-437,219,-48,-1700,-445,208,32,1140,387,101,916,-932,28,-310,
            772,-245,277,602,-431,-415,-420,-664,420,-368,683,-739,-215,-330,421,1088,-1469,-425,457,1038,
            266,85,-325,237,217,-227,254,-386,-71,-352,-39,105,-229,505,44,-130,-266,11,1029,723,
            -106,1,-272,-485,-133,111,790,-363,430,-200,-947,-849,-632,96,-130,-251,116,-46,205,876,
            660,-23,-498,732,-122,193,-208,130,519,346,26,218,-2076,194,366,-91,-149,202,274,-375,
            -21,-1062,-124,455,106,-719,73,31,303,-1042,236,258,1088,311,-884,631,997,18,940,-431,
            -374,-633,-163,210,531,-638,-470,-632,-72,-41,37,172,-419,-572,-324,1071,-148,181,469,-128,
            -278,480,305,642,590,1020,788,-863,-741,-492,83,1107,-1001,360,-179,-193,253,-232,297,401,
            -406,-72,127,-392,-89,-589,-361,-588,-198,-774,-290,43,480,797,-813,92,-326,-601,207,246,
            -585,163,-297,1103,279,428,336,-38,390,354,445,1140,1262,525,-290,-306,-134,-122,-9,1017,
            -316,-44,-240,122,-749,-161,-112,666,244,-114,374,127,38,305,293,-301,-501,572,458,-707,
            -178,-337,527,309,-534,-406,-1340,411,-264,-288,225,208,383,342,559,-62,-790,106,-269,238,
            -903,-400,272,302,-484,-156,-206,818,873,-276,-234,213,-763,-68,132,937,396,797,427,-220,
            -53,151,-1334,684,474,-49,2815,433,663,624,-608,-105,217,-224,-129,419,-571,-429,300,-1368,
            -345,334,497,-842,276,-404,-243,-8,174,802,-248,-1090,-100,34,-1319,508,-256,-362,-359,41,
            967,-58,185,2113,340,-87,188,122,274,31,-590,-480,-843,-621,260,-587,278,-456,-160,263,
            -125,2,540,781,431,453,-1035,-742,2,-276,-988,-639,874,-155,-395,540,-717,-146,-1560,-564,
            771,-2,170,617,-458,-424,329,-131,-59,-111,-312,147,-153,157,535,-19,4,142,-278,-170,
            -995,534,-388,-793,97,26,-229,-331,-74,-285,311,-727,269,-461,375,395,424,-190,-188,78,
            62,-177,259,-89,28,111,-445,-132,92,-431,-193,1257,-72,-361,-735,258,-474,16,-138,403,
            569,-192,17,176,-366,-262,-54,-2,61,276,112,292,-422,-89,173,-499,-98,162,300,32,
            48,-495,167,-569,-486,21,-26,-202,382,-22,-305,174,-77,-599,-354,256,-153,142,-33,-207,
            -142,417,-127,-262,-52,-159,-169,-380,-536,-268,772,253,-228,29,-136,359,345,221,242,-266,
            115,137,-229,506,-364,56,388,199,-450,369,1212,-473,-131,380,-202,-835,635,-353,-119,733,
            -275,49,-162,-151,553,-229,459,-71,-206,263,-359,-474,-724,-491,209,288,569,19,29,-65,
            52,-38,507,400,-1050,423,-277,326,17,-145,437,224,401,-387,288,92,667,-790,338,245,
            37,-749,13,-125,679,-196,172,189,273,13,-1072,-425,264,-1636,-45,322,-100,-156,122,-201,
            20,-130,-90,-176,16,330,228,-64,-17,196,353,9,26,321,414,444,-181,-736,-227,-66,
            273,-310,59,833,128,-169,282,-252,346,311,231,43,124,271,239,416,68,23,-289,-173,
            -387,-111,430,-300,138,-190,13,534,-202,-138,135,231,133,312,-197,75,-136,135,232,-345,
            -302,19,-858,199,161,-203,145,17,102,610,193,-271,-349,-650,625,539,81,-299,-172,-300,
            232,260,131,0,51,92,-354,-161,16,686,363,227,-167,189,258,-35,-29,-24,102,-305,
            355,-95,-115,425,261,-303,-2,625,-111,-168,373,-191,-128,-5,-25,-408,-135,22,-119,81,
            -209,-93,262,211,-144,209,370,117,-242,1,-144,9,-202,-46,-51,106,140,40,-129,80,
            -24,730,424,-121,80,-732,-158,-628,5,-711,22,-173,-424,448,-94,-91,-302,77,-934,-880,
            26,203,221,70,-265,494,-223,372,-452,-1143,952,-580,927,-154,372,-77,465,-662,-91,217,
            309,668,539,-499,562,1290,-194,571,-1135,-271,-1,141,592,-1050,710,495,14,-173,-13,-244,
            -315,-543,227,-12,-250,51,-367,161,-913,-14,-731,-651,193,-70,-396,139,285,-806,260,-398,
            -77,472,-172,-136,1230,413,-200,-246,356,-244,13,-108,226,441,-279,365,-436,1,207,286,
            -626,-1037,25,220,24,409,424,20,-480,638,173,19,-335,491,585,-117,-454,910,261,30,
            197,-961,-43,-219,1836,291,-189,616,-1046,-794,3066,624,264,350,-539,-1244,-480,-1229,-160,172,
            -311,56,1469,1404,188,193,266,231,92,728,-1024,-246,-67,-41,-1709,-1194,-412,-653,3963,697,
            1450,637,1097,-294,38,112,-477,939,-575,1684,-542,73,507,1521,1939,-280,-107,-192,-165,46,
            1576,492,-479,-1566,-993,52,-2670,-438,-202,1216,-776,147,161,-1380,-224,-83,-1279,11,-664,-14,
            262,-136,282,337,-83,926,69,292,-71,344,-74,-252,-809,1145,-89,-822,621,126,1281,507,
            273,321,782,49,-309,-122,-1151,117,-86,-67,378,335,225,906,-347,307,1895,-527,746,-318,
            1268,274,126,1796,482,-4026,-801,224,685,-1802,-796,-242,604,1030,1080,-1467,-2704,-21,513,532,
            -233,-2236,-954,-1068,87,605,-1216,1202,-2408,227,2093,737,-1976,-97,-952,-2716,797,1627,-446,508,
            3166,-718,-863,-183,216,-1476,1030,-999,-1875,-713,1431,-40,165,272,854,163,-1998,448,-2144,859,
            -3272,-1142,108,-566,-28,-2395,2318,1500,-285,1276,39,1523,-938,-784,-2730,39,-123,-936,-745,440,
            3331,-3040,2316,504,726,-1683,-1861,-91,-1188,777,-1110,-225,-923,483,1631,3362,2544,-510,369,412,
            495,436,-615,-816,47,132,-1058,-139,333,-21,-2232,-306,2770,84,252,-1630,1313,207,-1138,437,
            101,916,802,-92,-377,245,-668,-1387,172,-145,945,-440,-168,182,481,-707,-730,521,-93,-659,
            707,317,-42,703,-448,62,-383,488,-767,235,159,-959,404,-1826,-535,533,-1195,-347,-436,172,
            602,1044,-1374,-1300,-1060,1484,1189,-132,1039,181,-39,1321,751,960,2448,258,-7,948,1410,188,
            261,700,-276,443,-911,575,819,-632,-867,-145,-711,-2290,-750,248,-254,1350,-443,-1100,349,-169,
            239,2605,434,856,-860,-453,1192,-720,-293,663,-316,1169,1734,-119,-639,-834,-424,452,-4317,-1591,
            245,-2031,961,221,860,671,1198,-123,1181,606,435,344,1008,1129,-534,-1712,775,1914,180,1627,
            158,-1119,851,-1727,-923,652,355,-920,-232,-2093,-661,-582,215,-252,410,-816,88,1208,221,482,
            -2857,-885,-2111,-1122,283,361,83,813,-1161,590,1079,240,-167,1049,-2283,-820,584,1341,-98,839,
            -611,-557,-628,119,1586,-674,708,-1162,258,-2248,716,2135,-929,42,124,-397,-1136,648,-146,148,
            -247,-1413,1608,-1443,64,991,951,-645,658,-1434,-37,1202,38,1931,-1208,1543,972,-1092,861,255,
            2589,-176,-3065,-691,-825,-201,430,-694,634,1918,441,-718,3268,1708,1192,2217,-223,115,-335,-3488,
            1314,1726,986,1268,-1616,135,-864,1429,-752,2397,-582,-1156,-1900,118,-1373,256,-362,-1,-479,168,
            592,293,767,936,833,352,65,-677,-2526,1461,-728,491,1085,1107,689,-1039,-2814,973,-216,341,
            1661,-961,421,-965,1925,171,-368,-381,586,1051,1110,1405,-416,-625,91,-1246,2737,726,1663,259,
            -489,1147,114,1831,1172,2198,-41,961,-1884,664,-1239,886,16,-761,-829,-813,-274,-2728,-96,1046,
            872,828,-425,-413,288,-348,6,77,-266,397,-593,276,167,-976,-203,305,1173,824,-322,-627,
            1403,-1070,-1044,-1231,2050,-1636,-1384,76,1211,48,433,-1294,206,-7,2849,1343,640,-580,-697,510,
            -1361,-659,1423,636,-1444,-1146,755,305,1413,381,-1435,-1337,71,793,-2115,-956,547,-235,-458,-159,
            -1911,1032,-426,128,548,-1092,-983,-3313,-1289,1068,-144,-7508,-920,924,903,477,-2057,-3248,2250,-468,
            -1286,-1473,-2401,-912,-458,2532,-910,408,-5674,-148,-2443,-1660,-1546,20,2412,-3501,-1023,-3665,-1231,-2097,
            535,-252,-1052,220,-669,-1075,-1726,-286,-318,701,1827,-516,-2021,-766,-1114,83,-336,-541,1200,-3427,
            758,-1185,187,800,1970,-140,226,7520,494,-1486,-2478,-420,-2486,1869,1504,488,1180,-919,-116,-498,
            598,-2838,-764,36,1060,-64,464,-1243,-697,459,1515,1776,846,2168,159,5,-40,761,-1104,-100,
            809,-162,-681,-3165,-2034,399,-671,-1251,-503,-198,-660,-24,-546,2424,-864,-82,1339,-1710,1628,-2084,
            -482,-165,-402,-173,442,225,97,132,743,2682,712,457,-226,-2436,649,425,-222,-1172,1149,-252,
            -751,373,-452,-515,-802,82,84,-3357,-398,-411,942,-1380,-1141,876,768,3217,-1807,185,-613,675,
            815,721,1265,128,-767,-512,157,-699,1004,-606,597,1178,-1085,1230,-2508,1043,901,-401,-718,-420,
            -1388,-726,-1694,1281,1008,-396,3044,2194,746,-4278,-428,117,-1171,1609,-14,906,-713,-358,-783,974,
            2721,633,241,-3101,123,682,-1528,-1386,680,22,1549,462,-962,-492,-757,1200,-1314,1169,-1170,-256,
            377,-338,552,-237,438,-911,549,-99,216,613,-2219,585,697,902,685,-1820,-2358,-571,-906,957,
            1465,-1366,650,567,-149,-212,-19,-195,-284,-43,819,576,371,340,-824,1262,-174,-64,-1527,-96,
            -752,-2391,-306,228,-31,-1,358,-1114,-433,743,201,23,31,-457,993,-263,-249,1451,-13,179,
            -1162,356,-690,-676,986,2,-2024,738,-236,46,163,-312,-938,-116,-206,-104,1207,-300,13,-1652,
            -3,2330,14,-213,643,-1374,-343,523,904,308,-1099,-741,-2172,-824,-1593,1993,352,-598,273,411,
            -97,-887,-21,-971,-430,-164,339,-1497,-249,-81,790,-315,-26,-268,125,6,26,-18,354,840,
            -86,-1471,-156,218,620,-302,-219,123,563,-127,47,-364,-1516,-268,3501,7633,225,1412,-468,335,
            -1051,469,449,1301,205,87,-333,-548,-3342,-394,-503,2714,-107,-111,-323,267,-2968,6687,1490,-925,
            -252,-1162,2849,-3338,1652,59,1337,703,291,673,626,-1002,1057,1025,-146,-735,-432,279,1470,280,
            -73,-1302,331,-1048,245,311,1120,1436,-324,647,2917,-4488,686,-874,188,-709,-201,1274,-505,821,
            642,-880,-574,-1318,1346,737,519,184,1146,-977,281,774,108,6638,-666,819,711,839,-65,-1780,
            471,-174,-241,47,-1167,-1183,-222,-174,-527,-69,795,-285,-1124,-417,130,455,-874,-1811,1462,-4051,
            -353,1172,-540,202,2888,-1645,-1254,-10,1485,423,-194,-143,190,771,-970,223,-840,-495,-457,4,
            313,-370,-500,-660,-320,-1256,2886,401,-1013,-90,-324,136,-435,1032,228,267,-1435,1337,-622,-838,
            1779,-385,371,-525,1851,-53,421,-620,-703,-681,-413,-883,407,456,833,-12,1097,-621,-35,-285,
            313,111,24,241,-844,-676,-259,484,-692,796,428,-609,-10,25,-1017,1295,1209,31,19,1110,
            700,298,-686,-1149,216,29,-719,-119,302,-1150,-218,33,486,-255,479,2008,-343,720,-528,-207,
            574,510,166,1202,-1200,-420,163,577,-732,754,-215,105,-333,589,-407,902,-253,-677,-241,85,
            507,-133,857,-467,-326,244,-358,-429,-116,258,-634,171,-410,-711,-862,649,977,326,-3556,211,
            370,126,378,-180,223,-1881,-1326,109,588,-754,-334,-487,-1396,10,348,-1317,-146,1655,-542,-255,
            -1152,1188,659,533,-807,443,-312,544,-1093,45,471,82,136,244,-185,37,488,228,535,185,
            -829,627,-38,-48,-194,-448,-644,-61,-221,-480,-209,386,194,838,356,462,57,-159,-464,285,
            718,-123,93,880,249,-12,411,-586,561,-500,161,-655,-21,149,145,-250,-28,188,-310,95,
            -1226,512,128,433,96,-362,329,1170,791,602,253,165,-439,1016,82,46,667,515,-278,-187,
            -987,-2391,-700,588,217,190,589,522,245,591,223,-390,206,-80,663,-242,110,-620,-585,1155,
            873,17,-267,56,415,-205,595,859,-1756,-269,901,561,-337,-210,-32,105,161,-129,620,-154,
            -666,-1469,140,509,422,318,-26,-20,-827,-61,-1276,-412,826,-142,595,-766,296,232,-465,-74,
            164,-629,680,1097,-223,1222,-748,1513,873,-222,429,1338,-283,-773,284,581,-509,333,-555,28,
            645,-628,409,-1411,-492,-369,1067,-667,-773,1269,-680,167,71,-341,-539,116,1209,1528,-1424,705,
            -243,-42,-533,165,168,-202,-1034,970,487,-125,1553,649,818,-491,1697,3,-176,718,217,317,
            2303,-1006,491,-374,-284,256,-1059,227,-220,-183,806,-527,-121,-16,442,-1125,-375,-733,-401,136,
            1760,572,129,-432,190,-156,399,-170,-945,5,-354,859,493,-158,767,-856,288,101,-566,-98,
            1191,-204,-11,-360,664,-237,7,108,1,-7,-731,379,730,655,106,102,866,266,-546,-164,
            -27,-38,-133,13,518,-690,256,353,-94,-505,220,430,-182,-957,501,155,929,-288,-91,-214,
            668,-66,-560,107,229,680,-1044,179,62,689,34,453,-302,677,330,-205,281,263,65,-163,
            -46,333,-141,-598,-67,64,799,-496,-485,-321,-31,-83,407,703,349,-226,143,-54,825,-207,
            78,-943,957,-614,573,248,-95,-163,498,-212,-805,-21,-1765,-1755,734,376,581,-667,-630,526,
            -578,1075,-68,335,-696,417,-648,1088,-701,-1487,229,-790,372,-261,-784,707,-802,678,660,258,
            529,-61,-1209,-339,817,651,1249,-97,49,-662,-362,-78,802,-357,-415,226,272,516,460,-1264,
            827,-525,-184,-929,1650,-220,641,-1183,518,-28,261,79,-2233,-138,-731,81,222,-3,596,21,
            -711,898,203,1405,-1376,376,1049,-169,78,-140,339,135,-400,-590,-131,931,-1010,609,63,-1991,
            -1306,-682,758,150,-1151,-239,-2164,-1210,-180,170,531,462,-2402,1106,-536,-791,-132,990,807,-1733,
            -965,814,-1301,301,-386,-221,980,-2441,1728,1569,-2182,-998,373,3,1149,281,-182,975,218,-55,
            7,56,-137,-54,404,307,185,749,872,409,-1209,-3,11,-619,-826,659,-305,-449,-109,-16,
            -182,-118,425,231,791,455,168,-120,-718,-1177,213,-67,-193,204,329,360,-663,262,-88,350,
            -205,-46,208,242,451,-241,-18,-1187,-339,-112,-168,48,310,-1240,-232,-780,-1144,-239,81,405,
            -1120,587,-1747,-884,623,851,330,407,1669,-705,-878,2124,-62,-4532,-414,-771,133,93,69,81,
            -223,140,-284,-246,320,956,-171,-243,-1086,-1547,404,-734,374,82,-1416,864,1005,256,328,-599,
            -1779,630,185,-385,-280,651,424,125,562,-438,1656,-311,-782,686,-171,-370,-1049,-6,294,658,
            -140,-145,372,510,834,195,-414,-1348,-1174,-1514,-348,-281,374,694,638,643,396,-433,45,287,
            37,533,150,660,-179,93,-149,-758,-84,-275,-1488,136,364,250,-245,51,1365,-576,93,63,
            -355,626,999,-157,-166,753,-438,826,458,662,-559,-239,-434,-153,-408,407,487,40,-1003,75,
            3,-2764,643,-419,443,110,823,41,2,554,294,-688,820,-321,-732,1485,-111,-1100,-59,-16,
            -702,488,774,-1071,584,657,-23,-179,-692,-1225,386,-305,-557,533,73,-952,-124,-113,759,462,
            -773,-553,-372,234,2285,24,-1569,439,506,498,-876,-671,-474,2743,-1698,1267,399,-26,473,-727,
            -780,272,1548,-55,-306,63,-793,663,315,926,668,-984,2526,-1372,-1489,-1250,-1622,250,321,-627,
            -8,-697,-511,-695,-840,1500,-520,2153,-1449,907,-1313,1283,1900,-575,-131,-583,-1081,-292,-466,-1370,
            -165,-470,700,495,-518,-1260,533,1495,-769,-511,929,462,-28,-392,251,-517,-382,890,-878,-554,
            -1034,-1724,2241,-858,-562,48,-133,320,172,1669,1542,186,1094,-274,-732,909,972,-313,116,304,
            948,1162,359,-238,-243,-999,1569,-548,-734,3963,-546,-354,-37,1620,1042,-784,646,625,-688,333,
            -1078,844,1148,535,1222,772,-1364,493,-100,-786,-643,-516,-2436,-900,186,453,-388,-669,693,1130,
            -213,300,-136,-189,463,-591,1544,527,1817,-3132,-710,745,1287,-447,2069,623,-1823,-345,261,6,
            -2509,1198,0,-310,-393,-478,-1041,16,1591,-497,608,1072,151,423,706,-297,1507,-1486,2116,-389,
            -604,1149,1074,511,2860,1390,-467,579,655,1572,-807,-157,-1441,3273,-1300,2335,-333,-447,2550,-671,
            -1194,-1047,-345,-434,-697,1982,400,-1509,-1293,-1957,224,-1679,512,-2687,945,-154,191,-1790,219,1515,
            -142,196,-180,150,-1427,-2512,752,-57,113,170,-820,-68,-481,455,-798,10,-672,154,1139,-513,
            -739,-663,242,-622,-331,543,2049,-365,-106,-1441,1061,-30,-50,35,-442,-853,649,482,-620,667,
            176,-861,269,-25,-594,267,-1552,762,668,1080,-180,320,959,1544,-1144,-805,804,799,540,-377,
            -137,696,641,-560,-1429,433,-47,167,554,544,500,-17,-1378,485,451,-2065,296,-1014,1749,367,
            -1481,582,1064,254,1012,-108,192,-1326,152,653,-838,-947,755,-411,-116,532,1079,-626,1391,-943,
            -299,368,335,23,-64,778,94,-260,1358,886,-372,481,91,306,-13,-230,-2937,69,599,-171,
            -1147,-220,-795,-245,-697,106,71,-682,510,433,-476,-369,-341,109,-1587,-54,1061,-2200,844,-763,
            -966,45,1990,496,278,265,390,-1933,653,-260,764,528,342,1593,-490,-1155,136,-1017,-875,562,
            1766,-747,-217,1096,208,608,-838,-499,-748,1688,-647,-1247,499,1074,-3,834,-508,544,65,122,
            -482,334,-725,-196,122,558,1091,-360,-428,1374,1240,1364,681,418,-788,95,135,464,-466,1622,
            -74,-251,-685,13,272,96,600,-1389,-1004,-113,540,319,361,-353,-632,231,836,545,-144,203,
            -196,877,88,473,-250,114,-352,-220,-642,613,-256,82,-625,-542,737,-111,-804,-279,586,310,
            478,34,1133,45,-461,752,345,1007,-403,-56,-465,-519,-719,570,-707,354,-281,-83,18,135,
            -46,1421,540,-595,-581,555,-653,-628,-609,627,-967,-270,562,743,226,-201,85,618,-617,548,
            731,726,-480,-599,-514,413,-234,58,-1030,477,-423,42,-271,149,587,-1023,-620,60,-446,74,
            -471,103,-912,-364,-17,-144,367,117,32,-535,675,-358,328,-70,356,502,-291,-676,821,770,
            615,-821,-1582,524,450,784,768,-843,-417,-479,548,245,268,-41,167,151,-44,-1324,201,-96,
            -510,252,1751,-290,-545,78,63,71,43,-96,311,-1208,-382,-302,208,-504,-649,258,-947,-139,
            390,-107,156,380,68,-934,202,-477,891,-110,190,427,-341,-781,46,226,-59,-1048,-1362,673,
            268,-389,310,-339,-752,-228,1002,689,469,-104,787,-248,62,-1545,-416,-499,-1,1215,895,534,
            241,548,127,-44,231,-407,-27,419,212,-668,266,133,-180,-9,187,-680,411,229,425,-851,
            561,-81,-661,888,-855,230,-661,-374,428,-329,688,-185,119,-36,479,60,-11,1351,-67,-972,
            20,337,-209,-360,-121,599,2,-241,938,-551,-474,450,-309,-119,-933,-653,843,234,162,123,
            199,731,528,1004,-182,-102,95,-215,-483,95,-349,-827,706,450,131,-826,95,599,475,790,
            -582,352,-618,-147,-565,-700,865,314,372,-46,801,-11,-461,565,315,-1258,-665,280,41,-328,
            110,-230,-473,-843,586,-558,-560,705,136,-197,-163,-14,190,-650,-451,-71,324,-68,585,296,
            -174,273,-25,206,527,-386,-850,-1092,724,-283,921,-498,502,98,251,-191,228,-399,16,-665,
            -748,899,1235,-41,501,-705,895,514,445,-151,944,1785,-140,-613,-1239,-403,42,1116,843,-255,
            124,56,-599,197,-655,-1268,309,51,133,-892,-21,-45,571,-288,1130,323,-218,209,-402,342,
            123,-99,-524,-328,226,-404,-272,-517,587,-221,-39,-355,296,122,181,64,-566,554,286,45,
            555,-23,125,469,437,164,650,1391,-1130,-408,-1048,850,-149,22,639,-930,87,107,-1273,218,
            674,-450,-339,789,1245,-564,-142,-15,76,-74,-121,37,-239,65,358,-63,140,-183,191,-168,
            432,-26,371,-28,-249,-597,265,-437,-387,-127,-534,954,-862,1,52,-443,530,70,-332,-116,
            -303,-301,938,-732,-106,188,-40,-210,244,217,449,891,-69,-722,1816,-188,866,-361,-1323,879,
            371,83,-50,1,23,-96,-223,44,133,-56,123,268,-173,-230,-134,-455,306,-121,-293,-153,
            -276,-797,-76,-451,-61,-164,-339,40,-848,43,-23,-88,114,-85,-183,236,44,-238,274,-173,
            -430,21,-12,-272,37,112,641,-244,-298,-1048,1059,-19,700,-158,-881,-213,174,-751,328,-107,
            464,291,271,456,-123,-146,-93,282,754,316,-402,-86,10,598,621,1,106,-525,-61,-47,
            -762,299,-683,162,-35,472,-448,627,78,466,-67,109,-41,-329,27,-646,-95,197,218,464,
            417,-136,252,874,522,138,758,-183,418,-55,-770,421,-82,-593,32,-220,761,74,616,91,
            -168,95,322,833,466,379,100,-380,-75,485,-99,135,26,207,-298,-82,-318,359,-526,557,
            -269,-121,-193,253,-127,310,-138,-264,136,-432,385,-559,176,-117,-176,539,277,-239,285,428,
            325,-633,-120,187,189,-40,-512,234,-158,162,-395,73,782,-310,-383,-1434,-609,49,-995,685,
            -739,855,-261,503,502,-52,-188,17,-297,104,518,-619,705,-423,595,912,510,321,489,-297,
            -410,-1003,207,8,1156,-262,119,-1200,-745,-28,458,627,-852,665,149,408,-128,-519,-860,-236,
            55,1076,286,279,124,-591,-81,56,-1611,-80,1004,-1966,-145,92,380,1315,-237,842,260,378,
            -216,-492,-77,139,-450,506,559,-677,187,33,-364,669,348,468,281,-533,573,-172,-66,-202,
            103,-257,60,-586,-453,148,1006,865,1223,733,-443,454,-52,-403,-1232,78,650,-260,365,408,
            -1011,-554,481,177,-398,-49,-372,-69,-383,-190,938,-591,-406,-520,-68,-899,-454,922,-385,864,
            -49,-129,882,-757,195,-363,296,-695,-513,895,-700,472,176,-1069,-22,17,1657,245,-465,1626,
            -376,787,-1261,1169,-394,536,-197,627,170,325,-257,329,-420,-453,270,1589,109,-481,-180,-125,
            -61,-497,-541,1012,1190,-349,-1601,976,-48,189,61,-694,-1194,370,-28,-58,114,-411,-229,-371,
            -42,-29,174,271,-564,271,-53,126,642,594,-1050,-651,-123,-515,267,761,370,333,-1062,536,
            -112,-270,350,452,-46,-174,833,-133,-93,-625,-179,754,147,-1455,259,-714,-656,-989,959,391,
            -431,-41,-983,-571,215,-762,2618,-1179,397,-1490,476,-225,-2504,1060,1297,-981,-725,852,1827,-1851,
            -143,1063,157,-1151,2203,479,-2356,-1211,-1930,-43,614,-762,-225,131,-1452,-1853,-664,-264,-1543,1205,
            -2511,2168,730,-822,687,1065,-1176,1156,-1736,317,-792,-173,1621,-128,617,862,962,-737,1105,143,
            -657,-140,255,243,-185,-746,-2595,270,-494,315,268,-442,1678,878,-717,1430,626,1920,-238,353,
            -313,1012,-846,483,317,-945,662,-213,-816,500,1445,672,596,-250,495,-245,149,3,983,563,
            -284,-872,1207,1189,-413,-1085,147,-311,-2187,-1041,-2395,181,-437,2081,-869,879,-1076,-506,-1157,2386,
            1950,0,310,-573,2295,-1170,-374,471,-1139,-724,1682,-1001,-592,293,22,2291,336,-217,-1029,-902,
            465,1138,-2830,452,-491,-2098,1436,-1052,2346,-1875,1049,-1588,1691,-1951,1272,2249,-2187,1979,816,-3808,
            -5766,-1661,-4011,-418,-1538,-5,-1757,2042,1930,-58,3205,233,1565,-1211,777,2145,1950,5003,2985,552,
            -262,161,2982,1583,2819,142,-1049,-3845,1497,-2283,3063,1576,1655,-1577,-1342,-1954,410,-3715,-1070,37,
            1677,622,2804,3478,-1620,676,1165,5408,-4516,114,-6350,1365,1675,2490,-193,560,-1119,-3491,1449,902,
            -2215,1428,-2164,-1106,-2658,1109,53,925,551,1366,-110,1672,2144,-1453,2501,2392,-2900,-79,-536,4307,
            622,-950,-16,-5130,1596,-4671,1215,1253,-2832,818,83,-3810,-1542,-475,1744,670,3539,305,-125,2355,
            -1692,-1019,-986,2702,-889,-1238,-3532,-1504,1980,743,-670,-106,-1222,-1163,-1496,749,1455,1053,-3354,-1504,
            -1953,2730,-1450,-4968,-171,-2267,2752,3098,2849,1330,4108,-734,-2466,2381,2078,-2658,3656,-1068,3230,-3561,
            1071,-3525,2133,-3621,-228,-2803,3079,-3633,-365,-4319,268,408,-353,-4544,-1602,-1967,-1917,-3575,-1485,2034,
            -689,-258,-7305,550,4432,-1816,-3517,1689,2802,2071,362,-59,918,-1012,1784,-949,-205,-1045,1231,1364,
            -1743,510,-742,-818,-1381,1467,977,-2690,762,-228,-900,-557,-3081,320,-415,3250,-309,115,-711,187,
            492,-458,2222,-162,-1517,-836,-1240,-1249,-608,476,482,1063,-457,1550,-2130,-1892,692,341,980,-386,
            -993,-398,743,-2155,1234,-907,-906,-843,-1303,-1151,1446,-1118,-1841,686,-295,-2159,685,141,1780,-836,
            -774,-285,3617,-629,476,-3202,-2141,-8,1833,673,-2794,-678,-648,-1015,1730,-2199,4369,-4157,292,2503,
            2117,2711,2128,1595,-3890,-2736,-1588,-387,-908,2595,22,-2105,1119,-4335,961,-559,3986,3093,-1509,-1333,
            2354,2971,886,728,1294,1549,321,-2757,265,1179,675,-1292,-1735,206,367,1657,-1294,2219,-139,-422,
            3130,898,438,-1124,-260,-818,-1074,3344,1259,-684,-206,1707,52,1806,564,1788,367,1890,650,-1450,
            1016,130,-3344,-2693,798,-861,-1025,3716,-101,2262,2180,435,-848,-3738,3190,3888,-529,702,1265,1029,
            -2343,699,-5439,118,-752,-308,-3058,2343,275,-5790,-4750,-4812,692,-3318,1475,3063,2090,-113,-1617,657,
            -1714,1526,-2941,1908,-2347,-4411,-4423,398,-3454,5155,-1362,-332,2276,1569,48,2423,-3515,182,-2263,-3361,
            1885,2862,1418,-3083,-1966,-1689,2817,-126,-474,-3000,-322,1896,3497,1180,1088,-2217,2648,3143,438,2014,
            2539,2192,-1027,1866,1026,4533,-3378,2861,-3915,1820,-2437,1677,1395,2675,-3004,2114,-3958,2255,5128,-3190,
            3458,-914,-3488,-5548,-2310,-928,-1086,4501,1459,2618,-1950,-1533,1989,4000,-869,-409,-3100,2519,2668,-5525,
            664,-1896,-49,-3120,-39,-1030,-993,-4360,-378,1088,-358,-132,-593,-387,487,-1075,1134,-77,24,-511,
            -113,678,-637,-141,930,762,1336,-222,-602,635,-1490,-315,172,-337,506,-1108,607,919,275,197,
            1075,432,-271,39,82,280,-67,437,366,1338,-81,4,-447,360,461,-667,-173,-8,789,-124,
            -560,557,-1327,-856,856,84,54,75,1007,169,-393,-784,140,-182,700,-398,-336,1054,95,2360,
            -247,-88,165,-562,-790,-216,326,-831,-156,-249,-400,158,-82,-921,317,714,299,-389,-617,502,
            -634,1041,47,-298,709,122,652,-64,44,-279,979,279,505,-925,75,116,-536,298,780,-43,
            -166,-80,-862,-657,-101,621,32,876,1128,1330,-814,-2443,64,-486,-488,-334,613,306,169,-908,
            -530,147,-139,536,292,188,498,-81,753,-82,-1096,226,1176,-441,-326,-95,957,719,683,-2136,
            -731,992,425,-714,-324,-208,419,280,1336,268,807,1551,314,79,-3089,-1244,-229,223,-632,649,
            1057,345,505,3582,-281,-160,219,-390,-57,-775,-106,1300,-39,-596,92,-252,-1743,-205,-173,-709,
            -189,-656,366,-48,-384,100,94,-125,-409,923,333,216,1945,-335,-249,2826,1091,45,-3553,-147,
            -468,86,1414,-948,1193,-676,502,432,-348,546,-825,-189,394,750,-376,-168,653,2,-975,-5,
            34,-327,442,-146,-220,-387,-21,-35,-758,-15,-306,-181,925,74,361,-232,-81,54,350,-2417,
            99,401,-728,624,292,-407,377,-301,-81,-487,-257,-169,-265,55,18,-574,331,-287,-513,-92,
            53,-268,-689,61,-16,793,556,-276,-574,364,341,-312,-337,370,-732,-695,31,-484,142,665,
            706,-89,-127,904,208,-928,523,407,-175,-150,-158,-75,37,80,-216,-384,50,-283,-382,279,
            599,392,26,-19,576,-80,1172,-684,354,-75,-429,-607,1092,-303,608,1104,41,147,-369,635,
            87,199,-375,-117,-171,-622,341,171,644,150,789,-211,-783,3,598,184,364,-344,711,626,
            446,-45,-802,-506,-1129,-633,-261,519,305,147,-77,392,-822,502,884,-959,1057,-1062,32,760,
            633,-524,-362,-300,1062,-26,-153,342,-605,252,-105,690,-197,-332,324,870,134,157,-290,-877,
            -398,526,-241,420,-110,322,186,545,284,425,-264,-1074,-156,89,34,506,-614,446,230,251,
            -39,-459,342,-230,2,-745,489,490,264,220,186,710,865,285,-580,1064,-54,-22,667,95,
            -101,675,-794,-415,-965,-80,100,131,-14,-577,379,-476,-712,-234,-348,47,
        };
        static constexpr short b0[56]={
            -283,483,1305,3022,-1404,1200,1459,-857,516,-2340,260,-1427,77,-4142,367,-1120,-14,-1539,-9,353,
            -523,-999,-514,-60,1544,226,-846,-584,-926,-1421,-935,208,647,-775,1518,1181,-2298,2645,22,239,
            -1588,-1104,-359,-1370,258,1165,794,-229,767,-2358,1478,-1008,43,-1783,-1556,1104,
        };
        static constexpr short w1[2240]={
            -474,654,-1742,668,-452,-2636,-265,-640,-314,-1994,-1190,-357,-975,-646,846,-18,238,1785,404,-228,
            -1292,-177,-104,-1669,-187,-137,1067,801,-207,-464,-1567,-364,-1274,414,428,135,349,-2417,-91,-306,
            -1064,-1383,738,102,-109,-2102,-405,-2235,716,88,-1753,-533,-500,1556,300,833,-1336,744,-1097,-1107,
            -971,-714,677,255,1482,177,1120,986,-1199,-1644,311,-328,-330,265,-632,-78,-15,717,250,225,
            1454,-1047,722,-659,-167,118,863,-81,-282,-817,-596,-2300,-822,-14,-493,-177,-172,256,294,59,
            1184,1384,-845,200,1279,1146,851,-1128,90,1158,959,51,1403,454,-256,-916,-1355,-213,201,-2239,
            -741,986,529,331,-1310,-133,2459,163,-1226,334,433,-5777,-224,-1529,-3655,862,-718,548,-816,-22,
            -304,3884,-1822,996,349,2007,2856,-155,-289,346,265,-918,1328,-1837,-195,-1217,-2130,180,113,-6563,
            408,-117,-576,1076,74,1269,-610,-865,193,490,1914,-1063,-463,895,-285,-110,-313,-938,-911,-1301,
            220,37,35,-818,-1204,855,-335,670,235,218,-774,941,120,528,-1043,637,-264,1229,1433,97,
            525,-1395,-31,-437,217,2159,-1358,-739,573,-337,665,458,-139,501,-762,1136,458,28,-196,12,
            643,-435,1249,-80,-328,490,-1096,917,-1372,-1173,-627,981,-517,699,-71,44,1227,595,-1544,2571,
            -2600,870,-582,-351,472,884,-613,-1281,385,-939,648,-511,-2113,-120,1549,383,-1849,584,157,-16,
            803,-501,240,-1294,210,48,-362,545,-736,858,-1228,427,-1344,-1927,-1606,-216,69,-1706,1062,326,
            -416,509,419,-347,-659,-571,164,1497,809,-1982,1010,518,1302,1270,-622,-838,91,-2376,-2571,1121,
            -163,-245,-1759,599,1310,-105,-281,514,484,506,-835,263,958,-113,-1232,-12,-317,-195,-337,-227,
            247,-338,201,45,1527,-303,1003,97,952,-940,-325,770,-638,-2041,-894,-19,63,-656,-850,-361,
            -1224,-1210,492,657,-703,829,118,379,-344,-623,341,523,-86,-269,124,1151,1617,-1216,1136,611,
            -890,609,-1762,1246,-1775,-1557,468,-913,-653,1508,-1772,-1909,-3139,-1519,-724,-878,899,99,-533,-398,
            200,-451,-1158,75,452,11,-342,-1441,627,-441,-393,-16,328,144,-1760,-545,-1630,-247,-422,-2148,
            -17,360,1208,-179,-2156,1356,2,2027,324,-300,1148,-316,-156,781,-994,-566,-1447,-138,-1014,-58,
            1,352,917,1261,176,351,1444,576,-1109,-4,-666,174,178,-1068,1151,448,353,-2298,816,64,
            -2319,-260,747,837,-914,-58,240,-322,825,667,-424,119,366,-813,-1851,-582,1037,-149,-1283,366,
            1336,326,745,-2063,542,638,-157,-1119,934,-125,772,1289,119,653,-2877,895,-196,-116,-207,85,
            903,-457,-700,550,-196,626,-111,-156,-1021,-228,-83,-38,-1511,-193,914,-226,-462,625,-58,-459,
            -2513,-601,1122,-1150,1017,-1488,5,2291,-453,1065,1698,467,-919,-1877,419,973,-296,-683,-268,872,
            973,-1412,1479,-27,126,21,857,3908,1885,-2747,1251,-719,420,370,707,-1315,347,-405,-2365,1440,
            223,135,-1212,1410,-32,-612,1157,992,371,2122,-638,728,1107,-3078,-182,-1346,102,-2555,-117,-643,
            1982,-279,-1288,593,984,412,-82,-43,586,-968,1994,-242,750,151,1610,1371,-1491,251,130,1380,
            835,-373,-911,1331,-1903,107,-334,1352,-955,-1356,-51,633,-178,1246,1739,269,-899,-666,-561,237,
            -1207,896,1517,537,-1145,-420,-346,-1470,-738,1497,-544,935,-129,281,-2399,-72,413,888,1825,1881,
            663,823,852,-1493,1602,-205,-271,294,-813,-354,1129,-164,953,869,-3917,-694,-143,699,530,-499,
            533,704,161,-783,432,311,1393,-54,-361,-1499,933,346,507,-808,-561,203,1095,-176,2093,209,
            -97,-1003,-1381,1115,-128,861,-430,390,182,926,1643,-232,1322,88,227,-1914,-1358,-246,131,-2256,
            634,-275,7,974,1202,-398,-454,-1149,-950,-2322,-1304,289,144,-124,521,-1150,495,1495,741,960,
            -978,1285,32,-1269,754,-453,-508,704,-398,1685,-119,7,146,-856,891,-303,-410,-1277,1090,-385,
            -488,-483,-2273,-261,2013,-112,-400,1098,188,1377,-2216,572,849,1201,473,-217,727,813,-1080,623,
            -58,-138,611,-425,-1494,1130,-339,-383,603,161,-788,-1443,-800,250,139,776,150,-2021,-511,781,
            -1813,-1791,-1710,-1265,1457,-237,-205,-1351,580,-504,-597,882,-560,276,11,-1239,-1085,-222,-638,-1793,
            -668,-669,2072,-2280,897,71,-697,-499,-1171,735,2016,-490,-1976,-111,197,1005,30,-716,-567,2430,
            -1225,-251,576,1058,1266,138,5,950,110,-1402,1049,-894,1093,821,-1490,-29,-784,984,-188,516,
            673,-147,-285,-626,419,257,-389,-225,-441,-1392,-110,-555,1030,-2201,307,415,-343,605,591,-314,
            76,1082,-1388,-360,1443,-1057,-493,-422,400,-835,-1035,1666,-2757,-767,-1539,-1511,-724,-76,-2789,469,
            379,-1356,252,-2555,-480,387,799,679,1513,-645,-1154,-522,-28,-2349,-722,-1344,1064,-427,-309,615,
            469,-2164,464,-2172,517,1057,1151,1346,-240,1257,546,-650,-3829,-160,-2064,800,-2146,379,-1330,411,
            409,56,-229,1029,-296,-1103,-427,-496,98,-1792,420,-358,515,591,312,-2361,775,563,-305,-395,
            -688,77,767,113,-332,277,339,-732,1386,-638,-456,61,1114,614,-2069,-984,1395,-92,210,-1845,
            2768,361,5,-853,-767,515,-86,644,-225,-388,-1004,643,1164,-1470,-1966,357,232,1409,387,260,
            -1085,-1092,737,1471,349,285,-84,1078,613,559,502,-1075,-2116,74,98,1603,870,27,-1045,-1508,
            223,754,-504,-11,-214,951,695,716,-390,-316,-1343,533,965,-228,-290,345,-912,820,331,-943,
            -1776,995,115,416,-382,218,2074,-204,-841,662,-2312,-3045,-1712,-833,-1862,677,573,128,-153,-2915,
            -1131,4144,-1199,1096,-519,655,3086,92,426,-233,-1056,-771,312,724,-789,-471,-1944,-1206,-798,-4940,
            1060,-361,443,375,-605,167,477,-812,-660,-171,-1431,-298,635,-1073,86,-1320,-1369,233,-718,1259,
            -840,-342,-502,-360,306,-919,-449,397,-367,71,2013,631,-2183,-268,-1334,-1264,461,28,-54,59,
            1401,696,698,-576,-1431,-2084,-482,-290,-1142,-433,984,-360,-377,127,2355,302,-138,378,648,-291,
            -37,-694,-240,1167,266,671,1033,-202,155,674,1080,-1585,147,294,967,694,1436,651,1747,-352,
            701,2264,-1095,513,602,1064,-835,-786,652,803,-1423,498,-1335,-173,-2016,-619,405,-888,-212,7,
            -1229,568,127,-158,-832,406,147,-335,196,-993,-267,1788,-1302,-2626,-1999,-1081,730,704,-564,24,
            844,903,166,1021,1059,55,-18,997,1642,-1129,601,640,128,1091,801,928,-858,2087,1554,582,
            887,1362,474,-497,108,585,908,-342,1256,188,763,142,1050,-2370,20,483,861,2060,1499,144,
            -766,2203,1129,-357,-733,-784,244,-778,-337,-1212,-241,-2464,404,791,-2093,1000,-784,970,198,640,
            -1106,1231,446,631,2126,-1427,856,-2919,-8,151,295,738,-683,-1211,-3255,-1770,-168,1140,-718,-709,
            -390,-895,-169,-1087,-1291,952,2342,-1767,-1104,-220,-2163,134,1840,-1384,125,-576,-1482,-102,-2630,-1046,
            365,-92,-828,191,-271,-699,779,-1106,547,-646,572,476,795,979,-1333,981,-991,120,-17,-1628,
            -1389,517,460,-81,-281,1379,-537,-1854,-352,-119,-3190,1075,-13,235,-158,-796,-1169,-280,187,1814,
            1511,113,750,-2577,195,578,-946,-41,1364,1065,2685,-1797,156,-295,-3055,990,879,314,572,1044,
            -1501,-402,-360,723,-260,784,1548,1079,-396,835,-393,-1286,-267,228,-43,-224,-52,338,-548,-1229,
            -846,-252,-1396,190,683,-752,685,1289,436,1188,-791,377,1405,38,1427,226,306,-218,356,-611,
            490,-381,-144,-1,-952,454,-635,1648,1189,793,-1040,91,-1099,634,204,-203,-61,-1997,69,-1717,
            1358,-89,332,-659,-431,245,1241,-641,795,-771,-587,-91,-810,-985,-2277,914,1059,-409,1216,720,
            1140,-581,26,438,402,723,202,1501,1295,918,2060,814,-1116,-200,759,-358,15,-195,-913,438,
            997,370,1571,-915,67,675,-591,-242,47,932,-697,1977,236,-308,725,-442,1453,-1083,401,1282,
            -1086,1515,-954,216,896,-1246,1004,2078,677,739,-1514,1329,-1053,441,-1270,572,-1343,-837,-3353,-380,
            -282,-160,-991,-228,-1513,1027,-40,439,1186,-638,-829,379,182,-895,436,-694,1130,-192,-699,-240,
            -246,-677,408,372,392,-354,394,-2027,464,-1989,-270,-861,1068,-174,235,1342,-616,178,1488,-140,
            -1281,-843,694,-642,165,641,-593,257,-302,962,-1451,254,-116,1305,315,1885,438,1351,965,702,
            1679,-1323,510,-126,143,987,214,299,712,1802,449,234,334,880,363,1203,-494,152,380,-76,
            -595,162,697,1749,-497,-1020,363,-715,-387,36,-973,1483,582,-58,890,695,-417,815,10,498,
            -82,-629,-350,-276,576,-1024,131,-762,205,-850,-1555,-342,1320,310,-763,1239,456,-2115,-235,392,
            -97,-33,-176,60,2354,-402,620,-223,60,790,117,199,-8,946,397,-191,607,-1470,-360,-302,
            -671,1882,-120,612,-544,613,1068,-1533,825,1837,-550,242,-2269,774,-37,729,-1309,1165,485,-327,
            468,-23,297,91,-97,-304,-138,198,525,-2609,93,673,464,489,-1858,-1028,791,1314,-119,-398,
            144,571,-2978,1442,50,382,-164,-1088,113,2352,360,1246,-366,946,-232,-790,-548,84,-178,-1477,
            -893,-1182,966,-2444,213,798,-84,1105,1350,-84,-380,-393,-1578,1507,-754,673,632,-2357,-278,973,
            -1794,1042,-315,-435,848,-525,-749,-2037,352,-270,866,800,1392,880,111,-680,-318,245,609,450,
            -731,407,-2609,1439,1034,1012,-1067,56,217,-377,-710,998,-715,-3327,-1050,651,280,550,872,-554,
            1917,-508,29,971,-1143,-2017,-122,-1417,-491,-1483,-367,886,924,1037,18,-418,10,230,-714,-567,
            -51,-528,1456,1333,386,590,263,-224,720,667,-4922,674,-607,-3863,-403,-308,949,874,-5,439,
            -156,-1500,-358,-260,223,-739,697,-1360,30,3,830,-1149,610,-287,-2390,825,-1352,409,162,-750,
            -268,-438,732,1922,904,648,-267,199,1122,741,96,-604,713,935,-1148,-60,-1205,890,1063,-564,
            -2852,384,850,-128,-565,-377,420,982,-1341,-224,-1299,6,246,627,-342,806,-932,1166,652,-692,
            -435,1040,-68,-1625,369,-828,369,1300,405,947,-647,413,988,-3711,1110,-43,868,424,429,-639,
            -467,-1956,-466,-42,2593,311,-222,366,985,-88,-1875,252,93,-489,468,-745,-2148,245,1248,-1604,
            171,867,492,-245,-853,-189,634,601,-728,236,-406,-1682,-715,1265,-1338,1610,135,650,592,842,
            1957,-364,-609,-88,-558,-889,714,1451,768,574,1280,-499,-2740,248,-402,1016,-1693,419,244,-608,
            1443,272,-412,2794,16,1263,1069,-2020,1371,-1220,-578,-462,211,-630,353,479,1434,1530,-62,-828,
            -1073,195,814,1529,36,423,362,-2873,1434,570,1107,-422,-2206,840,278,905,-433,-545,-1342,-1670,
            916,416,-2061,-123,-360,202,8,-722,-20,-1009,-2113,5,-330,-2250,-489,743,-65,-1162,-357,-173,
            -1141,-1260,687,769,-643,-887,923,2011,939,-1697,-846,-124,493,158,1707,-1253,-557,-96,1551,-886,
            269,578,131,1398,-498,-1222,884,-71,-1053,1460,-602,-498,700,969,-1298,-141,-427,185,-1027,-205,
            -1346,34,572,-80,-309,-197,189,-1713,-672,-1269,1292,-956,-1002,-1729,-693,272,61,788,-494,718,
            841,-233,1200,-462,-589,-137,766,-699,-829,301,1152,627,677,-1550,60,1823,788,-351,103,453,
            -4252,-741,-805,-989,534,407,688,-3766,-314,1648,-1157,-3362,-267,-1486,622,-469,-1461,493,392,-88,
            -582,3143,-99,-1224,-1213,1361,421,-1084,2273,147,391,42,638,1329,715,660,-981,-1366,-123,-1716,
            1315,-828,-695,-2270,932,614,-1179,104,-614,-106,-1440,1419,1272,220,-249,571,720,-1337,564,1287,
            1747,-78,-512,-429,798,-747,-532,-872,-311,-818,830,583,80,556,564,277,-118,908,934,116,
            555,-2580,217,-984,-478,-379,337,-769,-766,106,914,-58,-2768,-359,-582,375,-569,996,230,2407,
            835,192,666,1611,627,-983,-547,111,176,855,1874,-411,-538,-325,-1280,84,-126,977,152,142,
            1110,-1198,-387,-608,-442,-1198,368,509,595,140,51,169,-873,193,-1171,-1869,-2193,29,561,43,
            -136,-447,-1300,1222,1700,1020,-315,302,310,-230,-497,-12,-865,-933,-2605,1340,694,493,278,-67,
            -1148,-1654,1464,-1235,1216,-566,309,-1284,-18,507,327,-658,1062,-73,-699,1408,-548,760,502,-208,
            -1289,450,-340,-557,-95,-637,-12,143,-2298,-714,-183,339,854,597,2415,806,-191,-863,-299,163,
        };
        static constexpr short b1[40]={
            187,-1360,1599,-1522,1255,772,216,-371,839,-1594,105,-1509,-490,-32,17,737,17,1258,-161,-492,
            1054,89,2074,-837,-156,-986,-1094,892,-2660,-488,-671,811,722,108,-136,1964,913,-34,1962,-1356,
        };
        static constexpr short w2[640]={
            -679,-2619,-1359,3717,1844,570,-3131,-855,-1804,-1925,1273,570,1393,54,310,-551,-633,639,-920,-1295,
            -975,1744,-2112,-427,-953,1298,-693,-1615,-465,-577,-1671,-2917,-563,1650,-727,-769,-446,190,-142,-1028,
            812,-63,572,-196,-979,-83,527,-71,-203,789,1269,-1110,-241,1605,630,193,191,-622,1088,-807,
            -102,2260,604,-1132,178,636,-732,-382,592,-77,-1198,58,167,-289,-2105,870,-969,-4077,582,495,
            35,185,-1659,-650,1062,1509,-1435,-804,675,-1878,-1685,-144,-339,45,-1315,953,-185,156,64,165,
            1853,-2398,89,96,49,572,-646,-1841,242,100,-3007,-2069,-466,-1869,-654,-5278,3278,-686,-956,3547,
            732,-344,-1020,-634,-353,-210,-566,-209,47,1052,111,-35,315,-385,-972,-1295,-351,-897,629,1000,
            -1248,-268,1657,1177,-450,-1422,363,646,-191,-1668,-854,770,425,-92,2199,-1374,351,910,2234,-1143,
            1995,544,-1213,-3940,-1574,-88,-2188,-1016,1561,-1229,-1428,-419,-585,-4178,2678,-89,-510,567,-193,-1472,
            -1145,1048,354,-695,-631,5,-862,1830,-1778,-1278,-1463,-2105,-56,-4096,311,-1937,1348,-775,1121,3048,
            1108,595,879,-769,1521,-968,-3471,-572,-509,468,-393,545,284,-520,828,196,-979,-245,-629,1816,
            205,570,964,-86,1159,1004,-662,-1348,1051,3,-1151,-537,969,-946,-2026,-328,-1310,-175,2116,394,
            1720,1123,-256,787,688,623,97,1672,1579,-404,-1234,-1419,-1133,-164,644,-623,-1365,780,-1636,971,
            2258,-2810,-272,-576,-1042,-1048,-1119,2814,-197,-1047,-1273,907,611,-208,-123,1474,-2669,-164,-64,563,
            1427,372,335,-408,448,657,468,-437,-1140,283,1344,2056,1189,1578,2173,-1790,-1753,1981,-76,282,
            430,-3430,-760,137,-269,-1434,2135,-2975,432,647,2014,926,-513,428,493,751,-495,-2288,-1882,1375,
            -1,-171,-63,-537,-169,-1028,18,406,782,-60,-561,113,-6906,476,535,-17,-122,747,1334,992,
            524,-321,678,403,35,500,351,-5219,69,-383,-2560,467,303,312,136,-400,-1082,-1475,-539,-400,
            1590,-375,-580,1236,-110,-383,1133,1863,454,239,-579,2040,239,1039,-643,-666,-429,-1143,-1487,-3197,
            -1113,-850,-2642,-1734,-482,459,1590,224,-188,42,560,732,-1477,1706,1523,-929,600,-754,-682,-509,
            866,776,407,1055,-1074,1988,-557,-57,275,868,642,-1568,-257,800,-1165,-465,1380,364,-887,-588,
            1187,2155,466,299,952,-460,121,-2474,175,151,-1228,-1728,-241,113,976,-18,118,-403,414,-219,
            -296,1620,1248,-160,1732,902,2169,-289,-265,247,-662,626,-772,1960,1350,-125,-474,-375,-147,-1914,
            -2363,199,1146,252,870,-1946,717,-1215,-435,-857,338,1675,33,-710,1105,-370,392,-613,-1584,43,
            1645,-2088,548,21,-1014,242,298,1320,623,1691,841,-1660,1108,-698,-862,-289,247,835,-791,881,
            756,496,-1503,-709,-502,-555,-1117,241,1386,400,-1745,522,414,763,392,-1330,89,1208,-696,-462,
            738,971,-160,-1015,-948,-1702,-3711,-1800,1416,-1596,293,1540,-2245,2901,429,1907,2015,1216,365,-94,
            272,-2751,-1473,-694,111,842,-1798,1290,-499,686,-1988,-2750,-150,472,-712,1400,-911,4006,-2550,1080,
            -459,485,647,-1564,-475,-1004,46,94,-532,1611,124,476,-475,500,1238,1313,-78,-27,-189,-706,
            1055,666,1346,-307,-137,202,-406,2268,-350,470,-695,2098,-219,71,-846,2479,-3305,-208,-1245,341,
            -44,-528,-817,-195,-876,-965,-98,91,337,1043,539,994,105,-1379,2106,223,608,-928,741,581,
            291,-1845,-1427,-1084,37,144,33,391,-228,-153,7,444,30,-787,554,-548,379,-1684,-1743,-5360,
        };
        static constexpr short b2[16]={
            367,665,-365,-641,-757,-2609,-469,-652,1824,-354,-953,-10647,-8895,-19397,-19214,-8770,
        };
        constexpr float scale=1.f/4096;
        for(int i=0;i<INPUTS;++i)
            input[i]=std::clamp((input[i]-center[i]*scale)*(inverse[i]*scale),-4.f,4.f);
        auto layer=[](const auto& src,auto& dst,const short* weights,const short* bias,bool rectify) {
            for(size_t j=0;j<dst.size();++j) dst[j]=bias[j];
            for(float x:src) {
                for(size_t j=0;j<dst.size();++j) dst[j]+=x*weights[j];
                weights+=dst.size();
            }
            for(float& x:dst) x=(rectify?std::max(0.f,x):x)*(1.f/4096);
        };
        array<float,56> a;array<float,40> b;array<float,16> y;
        layer(input,a,w0,b0,true);layer(a,b,w1,b1,true);layer(b,y,w2,b2,false);
        float largest=*std::max_element(y.begin(),y.begin()+MODES),sum=0;
        for(int i=0;i<MODES;++i) sum+=(y[i]=std::exp(std::max(-20.f,y[i]-largest)));
        for(int i=0;i<MODES;++i) y[i]/=sum;
        for(int i=MODES;i<16;++i) y[i]=1.f/(1.f+std::exp(std::clamp(-y[i],-20.f,20.f)));
        return y;
    }
    // Fixed-point parameters of a 96-64-56-41 MLP, fitted to 263,332
    // local examples from the same non-challenge practice data.
    // For each angular sector, predict a decayed probability of overlap.
    // No consultations with opponent code or any external resource at runtime.
    static array<float,41> sectorNet(Features input) {
        static constexpr short center[96]={
            1749,3792,-355,-7,69,1,339,-15,280,-15,210,-13,60,0,-136,-2,15,5,405,3,
            3089,-107,3395,688,3015,2822,220,469,44,135,381,721,1565,845,662,478,660,1851,2,1909,
            509,631,592,302,28,1962,2979,261,13,1102,2516,500,630,1796,334,3538,3125,3624,226,337,
            1675,2755,1171,2718,1253,2769,950,2781,1123,3471,602,3020,923,2659,1241,2687,1213,818,873,314,
            184,185,132,307,238,680,249,118,409,-21,344,-17,1734,0,0,0,
        };
        static constexpr short inverse[96]={
            5699,15231,8157,7116,7909,7048,6555,5816,7177,6212,8953,7711,10089,9176,6969,5971,6749,6038,11796,14757,
            8940,8716,10213,14316,9293,8848,18188,12865,24094,22923,14103,12047,8430,10122,11128,12757,12727,6210,8994,8211,
            12418,11348,11649,15666,24094,8199,9198,16772,24094,9235,11674,14868,11851,8255,17098,13190,5281,4831,24094,16314,
            20379,9886,9064,10586,8888,11125,9704,10543,9181,13854,11567,11078,9803,10034,8914,10115,8971,24094,24094,24094,
            24094,24094,24094,24094,24094,24094,24094,24094,8257,7182,9630,8435,9269,24094,24094,24094,
        };
        static constexpr short w0[6144]={
            457,300,922,-782,455,-403,-558,-950,1131,-1042,-1092,1626,-1349,-60,319,1066,3548,-145,-712,1520,
            85,-8,-1310,113,2297,687,-536,2228,159,575,529,1147,-913,1298,-1077,953,-2143,-1329,-180,-1199,
            790,1118,1593,1758,4467,723,528,-1975,501,1690,1170,7,-914,432,1225,461,807,868,-794,222,
            701,-1023,-460,3371,1330,-861,553,-877,-1583,-328,-451,-667,2087,-383,-1329,3021,-1036,35,-181,-343,
            5011,-233,-825,897,607,-230,-1975,-74,2593,2462,610,2173,840,-151,-1194,919,-1136,2707,-101,917,
            -2683,-1043,685,-1221,-87,1858,2500,234,4578,828,-814,-2676,97,920,670,116,41,1001,842,1052,
            1846,342,-1235,-675,1021,-704,-512,3949,1851,809,-119,555,-715,-426,-578,765,567,253,-1732,1347,
            -591,794,1549,-1060,623,46,-141,1694,-579,1535,-1227,-209,-463,-55,-424,-1011,-373,-63,-633,-783,
            -489,182,293,292,-1152,-324,1103,-412,1527,903,848,-186,1512,974,-207,-461,304,989,30,-974,
            744,-269,-1618,1806,1672,-618,-848,-558,-786,972,220,-71,-345,-484,-3793,-2777,943,-1500,-745,519,
            -774,1039,2170,-1710,-349,749,3292,1416,23,-1462,98,-335,881,-216,-1146,-423,1141,748,4675,-1849,
            -78,1377,-3680,-1724,-821,178,240,-529,-497,-893,338,-348,800,-1199,375,-94,963,1573,260,-257,
            -2470,358,-1200,2768,517,3515,15,2141,-225,4082,2385,-1918,-534,-71,-741,-711,86,-659,58,547,
            1808,-313,-594,76,-173,-378,395,-768,-6,-212,-10,1634,90,151,470,-22,271,-218,75,547,
            -150,777,-808,1464,-771,-296,-383,1303,149,40,199,-552,363,-246,-1074,-949,122,904,-688,-1054,
            3,-228,-308,-195,-85,-1476,-295,859,-586,-242,875,605,-349,1211,402,710,-15,57,-659,-218,
            449,1054,1455,-270,-704,-1606,191,-326,1123,-248,-25,1139,193,583,-1026,-1021,82,-400,389,-1174,
            -54,945,158,403,178,-58,80,1427,169,-555,1013,101,621,-1018,-616,162,280,-146,134,-407,
            -83,110,-286,238,-585,-159,229,66,-549,1,1389,338,128,-771,112,-591,-604,-449,140,46,
            735,654,-1078,-411,1086,-764,-309,-179,-287,-567,-52,-626,15,-261,-782,837,456,-356,71,1032,
            605,439,1381,1029,467,254,826,415,-462,1014,-791,746,-365,-484,325,-1855,472,-309,499,-275,
            -68,238,656,324,-172,970,-294,-191,910,-281,-375,1356,243,-354,432,-186,-428,261,905,-466,
            -37,444,176,566,209,35,641,1212,-36,28,-1431,60,493,-796,-391,521,901,1356,-511,879,
            -252,23,346,-745,-681,32,-131,19,-789,-358,-118,113,-51,586,712,863,-1182,-439,-1056,-791,
            -20,-681,-406,298,965,-247,52,-1003,849,976,231,1347,158,-133,35,-125,-181,1100,-230,-54,
            -621,1368,105,-137,-776,700,-763,-877,498,-168,-185,198,-439,-370,-546,-266,-2271,66,39,-13,
            104,-196,-1153,592,618,76,-148,494,1328,348,860,775,251,-1327,-428,65,305,1015,-249,1814,
            686,-766,-266,-1062,598,-38,-8,-50,-1403,-123,1448,-644,-263,864,-839,47,577,1452,1034,1151,
            -834,-186,-149,-777,275,313,-546,116,1087,-302,142,402,853,290,517,607,-923,-192,-373,98,
            677,-523,-436,411,1311,743,-1119,244,812,-301,340,-571,-545,-1047,467,-472,153,-436,617,-835,
            1635,684,663,457,-263,-674,-341,-249,452,-1588,754,-623,-392,37,834,153,-191,-1045,1671,1185,
            235,195,1199,-1018,966,1123,147,-324,-894,1064,581,719,-926,1302,163,-1008,-439,-338,-880,-391,
            -346,336,-1125,-115,-168,552,471,1220,2334,-1124,1199,816,-234,60,-751,424,904,-936,902,-1089,
            27,267,560,1856,1111,-65,-1415,817,378,-6,572,238,-60,236,-965,844,-296,-403,185,-548,
            -202,-2016,-112,-96,91,478,-585,-937,-1006,1299,484,-678,639,-690,-615,-1354,-1253,-604,640,-523,
            1068,-684,137,-2213,-237,561,-439,-349,185,798,855,-416,-275,-297,998,95,51,-954,194,43,
            -128,-1526,-1261,991,383,1390,127,-1314,-253,1823,506,-1032,862,-888,268,-548,263,599,-351,178,
            -173,92,1642,-299,-872,-666,674,-154,406,325,-461,-178,-830,-58,1170,535,-433,-891,628,-185,
            741,-582,1644,-514,-435,914,-1,501,-87,-382,771,-29,-393,45,33,191,-268,504,-249,-737,
            -468,178,-18,-656,-67,17,-780,-521,-294,-165,-113,-163,-68,43,-288,262,-169,-259,69,747,
            -695,-196,-539,344,-42,153,377,107,57,528,109,233,413,383,251,831,-196,458,95,1007,
            108,117,481,336,13,-348,-753,-236,-191,-406,-253,-142,-496,-571,-71,-73,94,-587,497,38,
            185,614,2158,-8,302,588,10,22,4,364,923,258,97,188,-457,466,830,-384,211,-490,
            201,453,353,483,-185,-412,144,-902,-648,140,-129,124,-343,-196,-236,-890,52,204,225,-415,
            -4,-236,-358,-107,-218,-614,867,191,-187,-239,-901,-303,923,594,-307,-189,-399,-556,71,-429,
            101,628,-185,408,-65,337,-342,63,294,313,-80,87,469,215,-995,119,-278,-182,281,-131,
            -130,-550,-224,257,-326,53,132,-534,151,640,-726,-936,-517,-306,417,244,-817,41,111,214,
            -299,-170,391,-117,-672,183,-57,-154,360,-388,-88,60,759,58,-183,96,25,240,-56,-231,
            -96,131,616,486,-318,-367,101,-205,-23,15,-181,358,193,-122,371,-93,-531,-117,121,68,
            -191,-110,26,881,478,-511,-442,-395,-252,923,-353,115,-520,-340,-100,-90,260,173,348,783,
            8,223,-33,725,-281,-77,14,-102,-262,268,-404,-176,-637,5,186,101,45,155,246,-758,
            -52,414,345,425,-86,201,111,-556,-862,520,291,120,-355,700,233,-104,10,460,-141,-183,
            -38,323,-124,280,-725,332,95,663,30,566,-543,-250,-122,151,-81,-648,273,281,-315,124,
            4,-100,92,156,626,-77,544,612,-348,360,565,578,-472,13,-407,-736,-58,1019,21,-314,
            -34,-621,-255,298,498,-25,-76,179,182,-480,279,352,-41,873,-758,409,-325,369,339,-652,
            -141,330,257,437,97,-268,-282,251,-147,-797,153,723,-80,-373,-199,137,93,241,-133,-78,
            -859,183,-211,136,64,206,177,570,409,314,-115,-34,-474,-375,-278,-1029,427,220,-136,635,
            -449,485,120,-2,-68,229,-582,-206,-669,145,174,716,-810,520,-10,1098,21,-872,493,173,
            -417,-965,876,555,86,-43,31,-1860,-1376,-1864,260,-688,-441,-891,1128,-1016,-580,-578,1233,-709,
            165,727,306,-465,377,799,-1399,140,-131,57,-129,-1540,-1910,850,398,-1139,1078,-1689,844,104,
            104,632,-358,1322,-497,-59,15,-729,961,-574,416,-1378,-359,-994,-1558,78,318,-80,1377,1582,
            -2909,3238,1670,-504,-1395,-1258,-1229,2295,536,-880,-1249,-127,170,18,-1100,1123,-659,333,353,-141,
            -1961,-3057,-890,-657,217,1142,971,1317,710,1360,-98,1894,-706,-567,1061,543,-1020,438,-578,360,
            -1423,1000,-139,884,786,-1899,1562,-405,-449,-85,-767,-256,2200,-2641,-91,1007,361,428,685,-138,
            271,771,1059,-849,401,-360,-355,605,477,-929,-630,-979,-686,-481,984,734,436,1323,-191,-86,
            -759,411,-859,242,-283,-701,-156,-308,1161,-1683,-224,-481,548,538,-1049,-359,-312,-1879,291,1275,
            486,-287,-288,1460,-940,-418,1391,907,736,-933,562,1611,137,-348,24,190,-66,-1170,-497,-997,
            -396,603,606,158,538,1586,369,230,1253,219,-466,-412,404,1807,-212,392,48,171,-545,-1156,
            602,418,168,-2620,-586,370,-43,1247,-522,1343,-2223,-511,-187,703,-1110,-327,-55,-199,-4138,-129,
            -625,227,-570,922,254,-559,-493,-428,309,553,-1045,-153,4658,210,535,839,214,419,-129,-930,
            552,-393,684,566,910,-762,700,540,1507,3045,-1104,-1233,2097,696,457,4978,1462,1566,2031,2303,
            1724,-712,771,546,-1719,-1124,-404,450,1941,-1344,-1726,-440,1301,2808,-1930,-187,657,17,-252,-1147,
            774,881,-279,-1054,47,1443,-1020,-1390,-464,846,514,-1801,-1214,447,1498,2026,1083,-927,615,64,
            -1344,-710,97,1719,-841,2113,621,108,-547,-42,1105,-326,-2056,-195,829,646,1049,-825,650,-583,
            1,358,284,64,416,1239,462,-273,-184,1364,-698,1650,-1299,-806,477,-644,551,-648,-123,144,
            -3392,1161,179,755,159,-338,291,-841,-1529,-1915,305,-437,-89,-430,1304,56,654,-607,-714,104,
            86,780,-1767,1340,1320,1011,493,-1856,1490,-276,2021,265,142,-235,-1117,72,725,1088,107,-1048,
            -467,-2300,-1175,-45,-713,-340,-653,-1593,-300,-757,-839,89,-715,-1433,-1381,-1147,633,-44,-475,-835,
            -620,329,182,-9,1346,-74,452,-61,-351,-301,499,384,4020,1243,-602,-783,-542,282,80,-421,
            847,-539,569,-364,-786,-855,789,-263,-799,1434,-82,-311,1320,-2324,-222,-1915,-864,-194,-468,476,
            486,235,534,-792,1406,-197,629,-706,120,-902,-798,539,-1350,751,582,84,-604,-493,-1510,-1006,
            1389,-1314,-538,-353,-227,642,-639,-789,768,1794,1032,151,-1183,-102,-1561,997,-805,168,-1462,367,
            81,744,-188,-323,158,-44,-755,-1402,-10,1253,932,134,-2373,907,80,757,2140,-665,-759,507,
            -154,71,-412,-742,617,263,710,-1226,-520,-1816,392,-18,477,230,190,-646,-893,605,564,709,
            754,801,209,-629,913,-1586,-589,667,1399,826,-827,-876,420,-1639,467,-425,1088,-1643,112,765,
            -650,763,-807,558,444,-157,-1032,-802,-929,888,-244,-859,-376,83,-128,686,-1547,-362,-154,299,
            489,-1303,-1028,1229,772,1056,697,-290,-276,-375,97,-2556,2046,117,-77,-823,-214,-1066,-1146,1246,
            -180,129,-888,344,502,-828,364,844,-2106,-958,-867,40,-806,1119,-938,2040,-444,491,1196,-1166,
            -1686,604,169,-1128,533,-205,-674,287,-360,-886,-96,-1441,-60,-863,-69,-217,233,197,-1332,676,
            -2419,715,1379,678,152,1121,640,385,1444,-921,154,-49,1875,-1359,-318,126,-3048,-1572,798,-854,
            1416,1419,-2991,-258,1586,-1964,-413,2340,-691,-1996,1950,843,-580,-797,578,144,-2518,775,-390,-53,
            551,699,386,680,-1602,1123,-1743,-1923,342,1663,-1092,172,-859,4057,2934,2285,-3790,53,-1713,-190,
            -1023,-355,-783,-1422,403,3016,675,-1888,2514,-16,135,2169,656,3172,-259,-3642,-73,810,-2242,-130,
            -692,1209,460,-1259,320,476,1005,367,799,-1054,662,-125,569,840,-840,-468,-1064,205,-1106,810,
            177,281,-2470,225,1802,-828,-1420,-718,-861,-114,227,-233,138,42,142,2094,-648,535,-46,1573,
            -2516,854,-879,-1825,-504,-415,164,403,-1200,482,-349,-2297,-1313,-958,285,1091,1440,502,823,-1594,
            -353,-569,-62,-2652,-494,1055,1742,-259,-104,-946,-1641,-713,-1419,-591,-1282,293,507,-500,372,-732,
            1423,-387,-978,1748,-1055,-1160,470,1419,-290,-311,-402,-70,2095,539,680,-293,-504,907,-46,2556,
            352,-219,-427,-1474,680,1479,-227,-117,902,1175,498,574,-911,999,642,299,-1219,1106,-947,107,
            1877,920,2526,234,-792,776,597,1864,897,-497,-1541,-1309,-463,29,-1458,-1687,1389,2653,-440,185,
            -1057,-231,45,1272,-984,1922,1542,-2096,-981,-847,1204,1431,-3494,2420,2120,2455,478,801,-1700,-383,
            1284,-1538,-2844,-2133,1139,-924,1784,-1818,27,-647,1161,-1044,-5,1164,-39,-60,2367,965,2303,-832,
            1738,-1045,366,-2148,-3183,-2943,-1275,-377,-685,-449,-915,1412,812,-346,73,-240,-460,-305,318,770,
            1348,-180,486,859,385,-318,601,-21,-1315,951,742,333,-206,802,980,-972,929,483,-490,191,
            -777,667,-35,282,749,705,1524,-975,-626,1492,-487,734,101,-490,1372,1288,774,-506,-16,681,
            1150,-1424,55,-142,-1047,1234,504,-806,23,-677,-959,-1653,-658,-540,487,-500,-177,-378,-400,-84,
            -579,-126,-785,-554,592,958,-82,-168,449,2121,-67,512,534,1348,805,676,-675,-498,140,711,
            -2483,960,1179,356,-1187,-967,302,-1241,1265,-708,-1948,219,21,-1243,-498,674,472,1488,-1229,-657,
            -246,-531,-429,-1322,1236,646,-1181,316,-153,-189,-454,-516,-481,226,2425,748,-644,606,-52,26,
            -711,493,-736,578,-894,0,210,-1472,434,-504,-39,-616,-368,-127,-103,-1318,424,2009,-599,-632,
            379,-734,-42,-826,1470,1142,571,-251,-2011,-259,-88,-296,1540,-1075,-837,-42,994,701,647,-726,
            -90,603,-815,-1014,169,579,-702,123,38,846,-733,-939,609,164,-494,-1103,-697,50,800,224,
            -1427,-535,-431,-274,-341,241,625,392,380,65,829,-133,-511,-167,311,-502,-50,540,1351,-596,
            933,-185,-509,-1329,831,-79,366,-111,226,1737,-319,55,-332,-434,562,-32,938,863,585,299,
            -1380,587,-187,-304,51,-376,-516,678,146,1114,-560,447,1950,-227,1201,-701,-573,-800,-327,251,
            -408,-494,-1344,-317,101,865,-597,207,217,753,-296,467,891,218,-174,441,72,-189,626,-382,
            505,1338,216,794,-87,-1580,178,-219,-84,1342,583,-33,529,-378,-381,186,152,282,944,43,
            84,258,414,236,-392,662,-783,1186,-269,-650,-346,415,170,-724,396,701,1065,-555,522,507,
            122,-312,333,-7,-209,-622,-1351,339,1325,0,2704,322,205,1470,23,-1295,440,-9,-113,-893,
            -1046,-428,527,-386,-263,-1344,265,878,79,-1319,316,712,-403,1265,-606,-68,-213,-359,412,557,
            124,-311,-2413,-539,1674,-7,562,-349,-5376,108,-648,439,205,-2559,-492,-704,-551,-500,591,1250,
            -45,987,-854,635,49,-131,697,409,666,1287,-452,496,2640,-1142,-1039,-608,-521,849,-783,-1438,
            -572,-1096,524,-834,137,-305,6,163,1181,1961,-1266,167,12,526,-144,1952,-1040,204,647,1124,
            -309,-1289,1446,191,-682,-937,83,265,-1289,269,-1309,-852,-2138,-112,-811,-656,-142,6343,-361,638,
            -928,810,-1049,799,-275,-1993,-1161,-875,-93,-489,612,735,41,-791,-6029,-197,656,-1215,-756,642,
            914,1764,1709,585,765,1779,1514,755,-196,287,-708,1488,1927,559,901,-233,-49,-1602,-497,-4,
            -1031,773,-495,28,-867,489,309,-1740,-830,-831,-360,-271,-123,-1906,-3002,-402,-126,-38,44,-672,
            358,-351,-712,718,406,-1199,934,883,-992,-1379,-675,-288,39,-1588,990,-2209,1111,-637,728,-979,
            280,648,517,472,-137,-415,-540,-783,416,104,527,-434,-872,-681,278,-703,-720,405,326,-325,
            515,-564,888,-39,-769,236,-165,800,641,-730,203,270,454,-253,954,-1153,46,989,-557,941,
            92,559,297,3,44,-716,152,-683,-17,-354,-171,177,888,-496,554,-1322,461,334,66,437,
            1093,-92,-408,639,1451,265,-600,1492,1100,-711,-1349,-790,830,-685,518,-1415,-323,1387,368,-684,
            -197,-706,-506,179,103,-1113,758,1384,-301,-1220,-177,229,-653,-408,-223,35,678,1287,206,-455,
            -383,480,-563,448,-889,-182,588,-904,-579,625,168,406,157,-968,-2720,-903,404,-626,832,-663,
            -929,1012,-150,483,495,2481,194,399,-603,-270,-514,288,807,-384,255,-338,-347,398,643,46,
            -1049,308,223,496,668,-855,-237,122,-1673,-1423,-291,340,507,-857,-1949,-334,-1050,-1252,-623,213,
            675,301,85,-735,-94,-929,-798,-607,-1171,-154,395,-153,-630,341,319,1051,-124,-987,411,-161,
            -308,-1171,318,-127,784,723,-94,-631,920,1152,-310,-557,1367,-808,1049,-541,486,-1023,208,-856,
            83,163,-381,838,473,28,85,-229,-677,576,651,-420,499,784,813,-396,-466,-1258,-1338,-554,
            -240,186,-591,571,-152,-570,672,-110,466,-437,629,-1214,-41,907,-117,1724,-421,804,-273,349,
            326,-383,-1157,-139,-524,-396,-365,1176,-1238,-247,372,233,-39,-232,725,-882,430,-1355,-1860,-776,
            862,-1404,-828,792,144,-646,879,-3167,930,-1901,-284,-901,-965,-1103,504,-153,-923,1075,25,-1356,
            1306,2615,-587,87,100,-931,367,-307,1291,783,-1285,406,-320,-533,-2072,-1714,1419,-926,2072,-1922,
            349,299,-454,790,-230,238,697,-1018,-1245,1071,308,-1429,-613,1835,-43,858,636,1456,328,-330,
            -266,-542,-716,-127,337,1441,776,453,-27,708,494,317,201,261,-177,967,930,1005,59,-867,
            388,1008,60,936,-811,876,-639,417,421,615,80,-635,-194,-843,442,357,-453,582,-364,364,
            -85,705,-1323,229,-166,-396,-508,-318,159,41,-352,1071,199,-276,-564,-437,-570,-367,-203,-1011,
            549,-298,525,-47,-312,346,-139,-81,-446,442,-571,634,198,96,274,-58,-118,-598,5,434,
            -133,-75,-630,-320,374,246,524,-622,864,387,8,-158,721,-745,-51,-640,-512,130,-190,-460,
            335,-597,-637,-525,15,-476,-346,176,623,255,-466,1273,-76,-365,106,-322,-1081,-20,-449,266,
            284,278,-541,-280,422,-274,621,160,95,-1476,-896,-164,63,88,420,169,-74,-718,-1210,1085,
            640,119,280,-334,703,1282,-228,-62,79,165,625,-207,-945,194,817,-459,-436,688,701,134,
            934,300,645,-337,-207,103,-519,233,24,-1903,887,300,-289,32,-629,134,-412,33,-918,332,
            -301,-461,-1136,-102,628,715,-156,-163,-334,-191,-285,-550,1347,213,-403,134,-8,-180,875,-790,
            721,-148,622,955,310,-111,-568,622,-872,1736,-1500,276,-854,-3132,-265,1435,-691,165,903,81,
            592,-179,-79,1383,127,-1528,-2167,625,-2231,-260,-82,833,737,992,-813,75,656,-2258,-1590,2036,
            -622,394,-215,-195,930,-1986,1074,-787,-2600,2187,-449,1518,-3286,460,380,754,1194,-964,-877,-2305,
            710,748,-3003,104,292,-1978,1349,328,854,-475,-2128,-730,-1291,-635,1620,-541,-544,759,1522,-1963,
            -709,-153,351,-658,1214,917,-943,-847,436,1824,808,743,24,-1319,49,572,-538,-4,1341,-1851,
            -146,763,562,-135,-1512,-700,1564,-1648,979,-337,-740,-1747,-502,105,-646,720,-157,908,411,1282,
            426,7,321,-103,1411,-801,-35,-609,-1331,33,38,-619,778,-253,-1008,-576,-1196,-500,606,60,
            1747,147,-216,65,-219,1746,-331,821,-184,609,-362,369,-1168,267,96,747,435,-30,920,-469,
            -186,1912,344,695,649,22,-7,-367,-566,-444,1035,-214,-3,48,307,-141,-42,1367,57,261,
            1373,817,1382,-343,-987,932,522,929,1759,866,304,-230,91,-172,-441,-45,-1269,-1592,1001,1831,
            -1545,443,-53,-1280,1742,-916,-100,456,-1003,362,1115,-1153,483,824,696,508,-921,564,1544,969,
            -453,1368,-253,-62,-52,-1381,-301,-421,1167,-388,1896,1081,335,-1104,1067,172,-326,258,139,-501,
            276,-169,114,-2056,1279,42,-153,471,344,719,-426,-353,1356,321,989,-247,-132,613,-1693,-1273,
            638,679,323,-935,419,-807,89,-146,-1020,7,-1261,-81,1102,138,-418,766,-837,61,-968,-275,
            -710,-10,136,949,-552,562,-757,212,539,154,-79,967,194,854,71,379,725,-1412,-125,-41,
            -436,-186,704,502,-330,-432,-178,-1042,491,-89,-121,-1027,-1289,-1215,899,-269,191,-372,-575,-250,
            142,-126,-20,360,724,1684,-386,-1190,415,-666,-887,494,-1537,-975,-384,-648,266,-302,542,191,
            921,1960,308,746,3152,-570,3497,258,760,880,430,-2260,-1397,-535,442,310,-132,-57,720,-440,
            415,375,226,-220,-147,325,-40,-419,1129,995,259,-1448,371,46,38,515,162,-985,-1480,-885,
            -410,728,1060,263,-1239,-911,-289,810,1330,-886,-1879,-739,580,-1738,227,-2450,-697,-198,874,380,
            -282,-1935,-904,1280,-367,-125,302,1161,1023,619,-186,678,1253,-652,-164,585,458,9,-634,-1772,
            -823,-801,-120,-305,-852,-837,266,-211,-843,798,1134,-704,1442,1700,245,-1274,744,1237,-370,-408,
            -1176,-500,815,1610,-653,-757,-183,993,-78,-417,44,-2099,-1121,-552,-876,1658,638,1669,782,-531,
            1257,1585,-290,-290,-382,1055,732,-514,1818,-1584,-1035,-485,-2074,335,186,1684,-857,-159,-109,1143,
            -96,993,322,1832,-562,467,1690,-444,449,1942,1574,1075,-59,-714,-804,-354,-982,-1537,-473,511,
            -893,248,470,-807,406,898,562,1117,178,1097,953,-1103,443,315,74,57,-894,-1283,1049,1119,
            -1198,139,-114,-146,-651,-1474,-275,2535,1535,983,-596,-650,-548,176,-670,544,1130,-1410,39,-750,
            1104,-366,-775,-910,-2323,64,58,32,436,28,330,23,-698,-1024,699,-337,15,93,553,-1118,
            -453,424,-27,-1496,-372,731,166,-301,1245,-2294,541,-208,370,-265,563,-369,-1005,-1475,338,-1667,
            1670,-333,319,-3015,1283,-2106,-1792,416,1527,-1923,-577,1456,-1181,-299,10,247,3471,-252,74,-2216,
            -389,-82,-826,-343,1965,888,1364,-1167,4,-918,-90,-504,-1399,415,38,2023,147,907,-922,-195,
            -170,-978,428,1585,757,113,297,-467,1640,-1706,490,174,359,775,495,-42,-1269,903,-375,-815,
            70,724,574,-1244,-857,1126,-154,1130,726,914,845,872,-617,636,666,850,-435,-707,-1102,-466,
            -1000,373,-368,-305,-1713,0,1391,-162,176,-905,433,1369,490,1462,-416,-678,902,375,338,-613,
            375,1062,-1594,140,63,25,-294,587,-695,-901,377,-183,700,476,623,-185,1157,406,-148,239,
            -540,228,118,1162,-567,2051,1040,477,-93,-149,27,700,-455,299,-139,-161,687,609,354,483,
            721,-848,-1584,-471,436,143,-479,-1373,-340,-81,369,-1088,-416,-42,-183,-2869,-1243,512,611,312,
            974,598,173,-670,-171,-164,522,-534,-491,165,-580,-1415,-28,-913,287,-100,448,-11,-83,-246,
            2265,-376,238,-454,-270,-653,470,-1600,418,-759,1619,1175,830,212,-1269,-562,138,520,-241,-594,
            -231,-1399,1239,826,427,1389,-1182,706,451,98,325,-514,-771,-432,692,1620,-1880,-14,-154,828,
            998,-1532,309,-428,449,-326,1035,128,-246,-1101,1541,-392,-3485,-443,-942,141,-264,173,-600,-466,
            -370,622,911,-659,-1173,1476,1338,1108,-1256,-1171,-860,-580,367,-1060,1159,-658,-1124,-1044,1016,-620,
            -410,295,-796,-989,-261,-650,698,-1635,-946,-53,6,-118,81,-347,887,159,2677,-814,-159,345,
            231,1285,1094,602,-380,-250,-223,881,2231,-1087,2249,163,1282,1069,-634,668,1422,1486,-1064,-389,
            -2014,-696,459,4,-922,-1106,-466,378,632,750,-386,483,-964,-57,-1375,592,-238,-1256,-275,41,
            -1044,-761,-432,-1333,-1432,983,492,887,-115,277,-149,-225,-691,972,745,-375,-535,-1471,160,273,
            -1065,477,-343,902,81,571,22,638,-228,-317,381,-386,1386,-782,145,540,-798,276,-389,-626,
            -236,1107,-522,-1645,-954,555,-126,97,955,-45,-333,856,113,404,-778,-166,-316,-289,-387,-551,
            2100,1124,357,916,1087,-15,183,502,-656,834,777,-1149,168,1282,787,-481,851,-558,-141,30,
            574,143,-805,-500,609,-837,25,1132,-38,-275,-388,96,-34,-35,-632,394,159,-18,-184,-843,
            127,-840,1077,-1501,-1035,883,740,1156,-449,724,-860,-16,3938,710,-1660,-240,-1425,164,79,-877,
            -242,-117,-1399,58,232,1199,61,58,1519,923,-1151,513,801,735,-1745,1017,-940,891,190,1314,
            -386,1219,244,317,666,10,-1476,812,1356,-438,-88,1067,-236,592,629,636,542,-456,-1201,-304,
            -1078,404,390,-461,-604,-1037,-349,-789,-1118,1325,751,910,-202,170,-725,-208,-1856,1412,-1158,-398,
            -537,841,-75,1028,50,451,93,-1025,686,-247,602,-415,305,-1592,-132,-712,283,-134,670,-196,
            32,-88,-72,-1196,345,185,-662,527,516,-97,303,597,-347,-691,229,213,-258,224,-823,-642,
            -362,-1368,983,570,659,9,-561,239,-1197,188,-44,-1367,877,502,-140,-61,415,273,1170,-734,
            -1038,-681,178,-330,-1410,395,-839,237,-89,342,275,-1421,-1145,1064,305,738,-872,84,-76,-76,
            57,-613,-84,439,-177,434,370,598,453,16,-636,302,265,-796,200,1191,-411,-51,210,-266,
            -561,297,-441,-2021,-709,-448,272,729,-363,453,513,100,-174,-163,743,-783,404,548,521,837,
            -330,644,-8,115,74,416,-407,-60,-740,-843,1289,-823,997,1375,2117,-71,-492,765,-126,8,
            -1036,194,-607,-68,629,-1403,846,-480,-880,453,717,670,370,1036,-664,-45,-52,-881,780,814,
            641,1212,900,-461,-1220,979,-79,663,499,1588,-25,937,515,517,1454,-1520,-289,-309,-716,1131,
            145,-1085,86,-1044,544,-688,1109,750,-1063,43,1057,-195,-1089,32,511,-1401,64,-286,467,-315,
            -1973,-117,-684,1723,1852,811,1211,361,-734,-630,775,968,-512,793,800,-40,712,-297,-1065,-530,
            305,-1040,1570,-555,-392,48,74,153,207,1411,-2496,69,-125,239,-76,1151,199,499,-454,-914,
            -588,501,180,532,-809,-1084,-1553,392,-561,-159,561,311,172,-496,1804,2,-284,19,-205,-22,
            128,91,89,-274,321,-19,134,516,-266,67,233,-300,518,692,311,373,-950,450,-59,283,
            -282,-106,-202,671,-391,18,-577,144,328,-300,380,-481,293,-25,493,-145,355,-465,-214,303,
            -757,-404,-732,-115,-102,339,-551,-927,-142,-389,-505,413,666,623,767,85,-550,1491,315,667,
            -556,296,249,335,-110,248,205,-281,-182,169,174,632,601,1027,-205,-200,351,306,-171,792,
            -1047,-775,-146,-122,84,778,27,640,-552,104,-450,-382,481,194,30,-279,513,183,-138,-17,
            121,-679,-382,1084,-540,-297,162,209,-216,584,216,-922,110,212,-224,140,-16,474,5,-353,
            -166,993,-226,575,368,-375,-336,-523,-265,-328,-636,491,-470,-759,131,567,219,27,-233,-383,
            -87,214,-354,1106,-470,-418,-481,1175,-61,-484,-400,142,-589,-570,-224,-353,-182,277,-82,-595,
            37,466,-152,363,-154,-798,-500,939,-365,-64,-676,212,-353,348,-511,-196,204,-226,107,622,
            294,-366,-464,-517,-175,624,-322,363,-600,-162,349,-521,-603,-93,-73,335,-491,-690,-65,450,
            334,570,323,-179,199,-136,-882,1033,-679,-489,-138,1371,26,-90,-554,-247,-57,-233,-146,-465,
            -296,-322,-64,-462,59,635,83,-230,104,-391,-268,1087,-942,194,-395,1151,-135,-145,1030,-409,
            -96,523,-393,514,-145,-42,-290,-291,-114,570,-347,706,-67,984,279,-1125,394,-1219,127,-674,
            3269,3033,-78,150,-723,-1274,441,273,-818,83,515,211,-447,-1147,-249,1136,-177,-771,1160,-1281,
            -559,-2677,99,30,-1953,662,-1263,-990,-1255,530,2567,1127,-83,-1826,-834,-1578,34,1967,326,1043,
            2940,567,1562,1256,-1141,275,892,-423,-2235,3,-381,-1544,373,1173,6,297,-535,-1142,-162,-389,
            863,80,10,-1236,-11,597,-559,639,1142,-1141,-767,35,847,1431,98,-590,-211,-418,245,-75,
            -452,436,51,-318,-509,-67,173,-994,1671,741,-1215,-805,459,-884,-922,283,-872,-493,357,101,
            1393,-224,1181,811,488,296,-296,-725,-419,1196,82,-1065,-621,315,-154,-353,719,135,180,-323,
            601,-3142,-239,-25,774,1175,3773,1048,-695,-2026,-557,-1368,35,-876,596,-735,-997,1241,-1127,-1018,
            -310,-684,-59,-539,1274,48,-249,-149,-362,-237,718,-71,1515,57,455,-888,233,-1133,-2171,1517,
            -20,2200,-609,-212,-328,-870,1754,-169,995,846,-222,-129,129,738,-3212,367,634,-498,-622,2046,
            -678,-1279,-366,174,370,-1072,-117,-858,-215,1515,40,-498,-1237,-2831,474,-246,1230,-345,-511,-805,
            -1371,-500,340,169,135,571,990,-1582,-982,-850,357,-90,-396,-416,691,453,-973,1105,-136,1126,
            -471,-423,142,-53,28,460,13,-708,611,-13,-72,-584,896,952,-279,759,-1196,-154,-1785,-1267,
            73,631,1057,-36,510,32,450,-310,528,-442,675,924,1026,-846,273,-2150,-1242,661,-41,537,
            1466,766,1199,-930,327,-795,1127,-1106,-481,-872,35,-334,-268,-76,610,679,1184,2309,267,1097,
            846,111,587,-1352,403,721,-1683,-310,-1620,150,-237,-245,156,-1053,-173,-21,1403,21,-1868,-1799,
            -922,-1815,294,1606,-477,-1063,354,-76,-1079,1599,-508,254,277,-596,-310,-220,472,539,-364,-1609,
            1,-985,628,384,-181,-723,-378,-1042,-1025,120,12,-2068,-1556,2089,-176,119,-361,310,2217,70,
            -2152,-830,813,-305,72,735,-206,1606,246,2357,224,-50,-894,-95,304,370,682,-1349,1197,1082,
            867,-1043,1143,912,-1012,-553,1016,296,323,296,-875,-86,-653,-2078,-278,1570,-1512,-980,600,-1100,
            -462,2538,-778,2481,-183,833,1847,157,-108,-1170,833,-589,-2375,649,457,410,-696,-2032,-510,2951,
            1100,627,-1498,-1164,-864,-637,-1517,-891,-550,788,246,-104,-2407,1952,1668,1362,-347,-1616,1832,1095,
            -1095,26,2785,-235,2101,2038,1799,-1535,-1561,-1672,1502,-2338,-384,236,370,2949,1231,1557,-1157,-1620,
            175,-46,3068,2674,-1222,2365,3421,-3424,-1086,-1010,1903,1063,-4769,-2649,-863,2887,1478,590,-2355,2229,
            -426,-2668,-3027,1529,-3291,2052,1142,-1071,2209,-2382,-66,949,-3781,-2220,1119,-882,-1295,-2420,2478,-314,
            1259,1446,-2823,1274,1130,-230,35,2439,-1130,92,1773,305,-581,-795,1234,2040,1802,-3088,705,-2987,
            -1612,140,-129,-1569,-2170,604,3052,-1412,-2218,-4367,-2247,-1886,1788,-1899,-1457,-1643,598,2017,-1984,426,
            2314,3626,2031,-4524,2528,-4023,-1026,532,2088,-1518,-906,2125,623,56,493,-2193,-2514,-3776,-1599,5652,
            -1754,704,2030,1762,1603,2138,-353,1564,-1819,-4668,-935,1816,1873,-611,4177,-2438,-99,1001,-1486,2486,
            -147,-425,-1350,327,3988,-428,-674,2184,2254,3278,-2627,937,-3049,-1242,1891,-3739,-2186,-5681,-381,-1338,
            6214,1337,-2428,-2470,-768,-357,-407,861,4515,-670,-4939,-2279,-1791,-1170,-3582,5228,421,-9,514,4725,
            3776,-2719,-2250,-1651,-4644,4018,5927,-2993,-3439,3601,-1949,1007,-2061,-2084,-7544,-2058,93,4431,868,-1122,
            -2911,373,-3861,2826,5062,2148,1819,1816,-1308,-350,-2921,-698,-1612,263,-1703,58,-581,-405,-382,1361,
            1132,-1254,347,354,-843,120,354,-906,164,803,-897,605,1638,1364,-255,643,-673,-2050,-586,-508,
            314,-1056,182,-135,-275,-1763,-137,-397,931,-1323,-126,1323,2202,303,614,-1088,-1072,1696,-462,-155,
            -1237,-1131,-784,-442,1230,1678,15,-1615,-1210,1172,-605,-332,-1181,679,1083,-179,1545,-717,502,-336,
            1521,-1639,-14,248,-3419,1400,-5050,262,34,1274,440,3373,184,-466,1789,2698,-1148,-469,2425,-222,
            2830,251,2145,567,2819,1293,1374,1521,-1220,-1221,-557,-3600,846,-2885,-177,-482,-2335,1004,116,-2310,
            -697,-80,1779,-1811,-2535,2648,-681,-630,1160,346,-1545,5761,2472,-2061,1387,-881,-2598,-1154,-1341,-1444,
            -129,2198,914,2679,2469,-342,952,2578,3266,915,302,-294,1143,2701,716,2319,-192,419,322,1204,
            -2439,472,1518,-2664,-169,-1699,2150,53,411,-248,-3039,-2546,2267,305,1579,-4023,-171,-1442,-1957,-1858,
            -1896,-1873,619,598,301,41,-778,-656,-1067,252,-2316,687,3722,-1833,2525,1576,-2109,1174,-1439,1447,
            935,1469,-905,440,-1171,-19,2203,3791,1154,1502,-4071,235,-2167,654,-1135,562,128,-2131,1098,1102,
            -1286,-1711,-4138,3767,880,-642,1340,-1412,3552,2330,-539,-1481,-659,-13,-1044,2459,-2046,-897,-851,875,
            -786,-1583,798,-1477,207,3463,397,1832,2027,1375,180,-346,-2574,999,-107,343,-535,-809,-93,-4682,
            124,1968,3014,3236,2026,1374,86,1381,1678,-501,-1376,-2250,1504,-215,46,802,1054,-3244,-1286,1635,
            -628,-1880,-905,-3270,-1884,-117,-67,389,3544,-1817,-1363,2160,2172,-1843,-1714,1099,-288,-1796,-14,-215,
            -600,940,2319,-3198,6060,2324,993,-2174,-568,-1327,-1350,-3941,-6280,729,-3205,108,209,-830,-2443,1242,
            -3507,1451,-626,-1304,257,-1399,-21,52,112,436,2352,-2051,-1291,111,747,325,493,154,-822,654,
            -1398,-90,-427,-1349,-2052,-94,444,-1661,37,-294,-510,208,333,548,1265,-253,35,-643,219,-520,
            -292,-465,773,-2164,-783,909,640,-358,960,-773,-185,-102,-231,-772,-710,-91,-62,-13,798,-1163,
            167,1575,-508,-105,-865,1191,1437,14,1660,-1585,336,-164,-390,67,31,-951,615,830,2051,939,
            -739,-680,352,114,-1437,26,-1133,-373,919,-1830,-738,70,16,-113,645,1906,351,46,633,-209,
            -311,-101,-742,-2388,-236,2658,2104,1480,-167,3016,-516,-1388,558,-68,-404,1208,423,-68,-2744,1,
            -1375,-155,-282,-20,134,-644,144,-195,1029,-1149,-85,-1234,660,-796,-2289,-368,404,-122,647,-266,
            -233,375,580,-367,2493,-1205,-557,-127,-1813,-496,-1073,-2587,-2017,331,1284,-2530,-943,-380,-1745,723,
            -1184,891,1462,-1797,103,258,400,-1885,-1530,-539,1005,-501,-568,404,-956,-511,2103,-471,-1198,-1945,
            390,-1658,-97,-199,1252,-796,-648,-918,937,1716,-821,380,-739,1491,1040,821,1376,-1685,-323,-78,
            -1034,634,-1426,217,540,-24,899,773,-997,236,1252,245,-612,-1664,94,-301,301,-1618,-927,663,
            976,-255,1352,2443,-472,828,-780,-1510,-941,820,-1306,-1750,227,3760,2064,1123,-253,5002,1053,-2591,
            -999,302,-551,454,391,-1763,-3825,-238,623,-558,1095,-174,1525,-1158,-1935,152,350,-623,211,-711,
            826,286,-2540,-111,1466,59,1559,138,65,-424,521,217,-419,190,224,-317,341,-310,145,12,
            -478,-236,83,-266,107,-104,-218,-506,382,-979,-166,-263,641,-526,458,-52,-681,558,239,253,
            60,-728,129,322,-574,445,380,93,-216,-555,-831,-1248,365,-207,300,914,16,249,255,857,
            -706,-216,-243,350,451,456,-260,-331,-612,344,-115,-359,-873,289,-27,-227,-325,-187,-913,500,
            559,414,132,-463,357,-43,-810,-828,114,-943,858,534,-90,144,-118,-677,-323,804,-122,252,
            -160,-977,23,-397,293,-110,-916,331,729,-168,226,435,27,118,125,379,661,-122,302,86,
            -152,-84,-913,755,-587,-420,-711,574,633,-474,-1073,-751,603,-962,130,152,-148,563,-337,-354,
            -755,95,-631,285,381,-123,643,-81,-797,-971,-72,-263,-224,9,-238,115,-332,-584,-10,388,
            986,-860,-441,-709,1028,-702,-178,-597,-405,-834,896,-485,728,-421,127,-51,-632,-373,-182,-213,
            427,323,-32,597,-347,-106,326,-844,7,-658,413,333,-1119,321,-50,-522,396,54,-684,415,
            -701,535,167,458,-67,-318,749,-135,-212,-1067,483,560,417,-373,-403,321,-144,-16,-405,-1027,
            -481,-545,-762,-193,-392,-1132,0,73,-559,1200,163,-723,661,230,787,55,620,37,-256,314,
            -189,-126,863,301,334,33,-288,-577,-219,148,-514,630,-70,341,348,737,663,421,422,1249,
            -458,610,-27,401,
        };
        static constexpr short b0[64]={
            -604,-577,-312,-2040,-438,142,-2212,-116,-1477,-2344,-659,-1430,484,298,-154,-1294,1882,-275,165,-248,
            -262,464,644,-1301,-782,-659,-1240,-596,-602,-1411,-1827,489,-1405,-3079,-850,-2825,-484,-1984,-282,-861,
            -3180,-1172,-1575,-1541,1555,-931,252,-1340,-1720,102,-2108,-218,-334,-352,-1791,-264,235,-117,-915,-193,
            -1051,-31,-984,1794,
        };
        static constexpr short w1[3584]={
            -1624,-514,1053,-1227,-780,-2268,1087,124,511,1281,-1115,310,-2401,-1075,411,922,-113,1091,495,-1499,
            -507,-33,-971,-155,-907,-1950,-1302,-1562,-63,-407,1470,-1132,328,240,-358,-449,-331,1477,-2291,-928,
            -78,-1098,-1063,88,-7,-1315,-1342,-710,-175,-582,302,899,-404,2067,-3557,-1173,-42,392,-384,1737,
            1680,599,-987,-692,78,1235,-2253,-556,-1489,-959,131,356,-340,-618,-25,216,-97,-1263,36,-269,
            453,-215,-1378,-2459,381,197,-1993,198,-193,-718,899,186,-1363,-1872,-937,52,324,446,156,1243,
            674,-240,1733,-731,-499,428,-517,-1956,457,586,-1739,-730,523,-366,-666,-1790,305,-521,-2386,-1440,
            -90,630,-860,161,-395,-1642,870,3,342,1346,180,-1944,410,-1051,-65,-1421,441,-20,653,-519,
            -791,-654,107,-379,-98,920,94,-715,-549,-1851,-4614,211,-244,-1979,558,228,315,-20,865,-730,
            861,704,-989,-2887,590,-594,-2028,97,1044,797,-1347,-1461,763,-380,-2992,-1514,270,-113,-1755,-237,
            -426,-1121,-30,-676,-91,-1202,393,-720,-400,-1063,-1122,-2023,852,-3927,939,407,-1221,2507,1750,84,
            -187,-245,-847,1068,-1501,-203,314,-134,42,546,665,495,1228,928,642,-1401,-444,-120,279,-2912,
            316,113,35,607,-201,764,-1500,-1258,-1429,-253,518,1284,638,-1779,-2887,742,-1104,-427,-663,-540,
            -227,-4153,-1824,759,933,871,915,730,-443,2176,214,70,-641,1124,-1328,-1231,-230,572,-4615,1211,
            217,-1017,49,32,1416,-737,-212,622,-3049,-882,733,482,-427,1256,-257,-1275,-1247,165,-1825,-85,
            -61,61,-1418,-89,209,-875,-1043,231,-516,-481,-2147,1181,-218,-679,180,322,-142,736,295,-1309,
            -1067,-221,58,-721,-798,239,713,789,-1008,-1759,-198,130,642,-2045,1065,-128,64,-977,-893,589,
            -1425,-3285,-1018,-796,80,465,389,1449,642,-1259,650,-703,-2032,-987,-1908,-882,962,-754,707,-914,
            97,-2025,1771,874,-1428,92,248,-1035,-705,-1388,147,268,-997,-1752,73,117,-322,1156,620,271,
            -1345,-1390,-630,-1084,-817,-1097,-1158,404,1493,432,-26,-1282,759,-1774,976,-670,255,1591,-817,1542,
            -793,-14,-257,-709,1271,-200,1544,1072,-294,-259,106,-1091,613,451,-3764,-495,1783,696,-851,26,
            749,-1903,-1788,-443,-38,-3280,-141,433,754,-2272,-148,-173,-276,-158,843,-909,-375,144,1672,1595,
            -1853,-96,635,1184,626,-1218,1151,335,-256,-5978,413,661,-2019,-2406,-1502,-2900,1002,-900,-223,2124,
            465,374,-1854,-447,822,-715,-136,508,354,314,-1695,-1021,-901,269,1229,101,239,-4101,-1337,-644,
            -504,-2406,4,-448,-150,-1664,-503,180,702,420,-2179,2318,639,2000,1063,779,-569,-1969,-874,-513,
            -735,2686,403,269,-312,1767,363,-975,-1178,707,1199,-7,-1046,-541,-130,-525,-886,297,-1480,16,
            559,1060,-2492,900,-602,-133,399,-377,288,-2355,-49,-1440,-107,-2061,-2258,-2219,-1699,-451,-1859,-1227,
            -220,-139,497,-1262,2085,-843,644,-297,1187,-2242,-137,1497,1962,1670,-1198,-449,-507,254,379,-405,
            651,29,-2080,420,-1268,-155,1339,-822,-1084,384,-601,737,-334,1782,-316,466,442,1353,-942,875,
            1212,279,-874,-527,1184,-2453,-517,-309,131,-646,-186,-1946,-290,32,1528,493,921,-1938,871,243,
            -1861,-431,-1695,-848,-359,137,-1254,-1878,-76,-392,1354,-939,-1066,603,-2081,-675,-935,-870,-1883,858,
            -993,-2450,824,-765,376,-1142,-1453,-159,210,-1080,158,606,-598,-2110,324,-3476,-1718,-1285,927,2309,
            -721,-1461,-1252,439,-639,-1433,-1130,-2343,542,-667,-1618,-2082,-718,-1004,1311,364,66,2590,186,1743,
            652,-2416,-693,-1044,-298,-1166,-141,700,737,-1515,-1264,911,974,-2930,-2938,836,331,1769,-265,-1251,
            -827,620,1028,1233,-76,-1849,846,564,-118,-863,203,1284,1313,-229,-308,310,-132,-1474,-435,263,
            248,-1470,664,-196,524,-227,478,-544,49,-1307,-59,-2394,218,-2244,706,138,1561,-1790,1032,-68,
            -1586,711,622,-1517,-207,-1214,-105,519,-269,-3183,-2052,637,-52,-1502,328,-1505,1676,2396,-1585,278,
            1061,61,-2052,575,888,196,1115,-1596,-290,-370,-496,1165,-1014,111,358,1009,-601,223,415,-898,
            -117,-133,-600,-393,-516,50,560,-752,60,1269,-651,727,-507,-2724,930,-1423,-624,1145,-1059,-1918,
            1230,-3259,-2192,-421,836,850,-209,1002,-90,-64,-402,-928,520,890,1356,-954,1078,-1485,586,737,
            -1713,-749,14,-2178,1177,943,512,1095,-1620,-839,552,530,226,-419,-2008,-614,1141,280,-1024,784,
            -194,-1101,350,-606,-134,484,126,395,-55,187,-334,596,1294,-316,-1495,2024,60,-1957,-1619,261,
            630,-194,-955,367,-837,-2169,-922,-728,557,-778,126,420,808,-1741,205,216,-1644,-502,598,-5159,
            -361,848,1315,-10,1508,-107,1285,1374,136,2461,-499,1693,-1086,1561,1317,-25,-279,-1557,1363,2194,
            1154,1656,-20,282,457,-560,-1027,-998,-586,-969,339,-1787,1271,-1616,-1143,-1319,825,131,-87,-475,
            1304,340,638,-895,-1151,56,596,-1422,801,824,353,59,1139,932,1265,292,721,-594,-1317,36,
            -12,1881,-2865,-2443,-2257,248,1811,-1468,1051,1140,-1352,-501,-111,1194,709,1287,-614,-890,-4533,-1963,
            70,-2929,-320,-705,341,1901,759,1179,-855,-2704,-262,-2259,-654,1518,303,-1394,-2920,-2065,341,-888,
            29,-218,-1229,-118,-491,109,935,-1870,391,1091,-156,450,494,864,354,-1198,845,1155,-2288,-24,
            497,-248,-572,385,1428,1932,687,-1301,-461,505,-423,-905,250,-948,313,-447,1323,127,-2014,-734,
            1030,65,461,657,-767,-1187,-4947,-1318,1440,1725,45,-157,-528,1074,447,1632,-119,98,-194,844,
            741,813,-421,-2312,399,-789,57,-156,527,136,1095,-2435,-242,247,-2404,-689,-52,-148,-1351,94,
            424,140,3,-90,-55,1344,-666,438,1326,-2102,-1394,-483,329,-2373,223,1174,-137,405,1506,692,
            -827,-869,-948,-6,-725,-2044,-992,-117,-258,-2093,899,-462,740,-1297,-680,572,-2,-28,-1110,-306,
            -171,-73,292,1441,998,789,-1091,-662,5,-2339,-949,-440,77,-606,-818,1301,283,-1357,2303,-159,
            302,-2162,496,289,-95,-1168,-1294,-694,883,-2138,-1853,799,347,-1026,-753,-165,-139,1370,-1255,-617,
            -934,-1276,-814,775,-229,-3616,694,-526,679,-1333,708,244,267,1321,622,-722,-136,-799,-154,-1056,
            -10,713,-2169,-1593,273,-287,-585,-310,-18,-291,-592,48,-186,-1111,319,544,443,675,1441,1091,
            387,-658,-198,-782,450,-3291,-846,-1172,-886,-226,-91,-1185,-340,-1185,-1141,-489,-576,-1879,177,1360,
            1064,-3552,-949,-180,568,-1373,1943,176,-519,-24,1079,-1238,-529,848,-271,595,-646,1046,409,1275,
            304,577,-1054,318,515,1267,846,99,1590,805,1956,1899,-648,640,589,117,-118,85,1443,-350,
            598,1627,265,324,-800,751,483,1447,553,832,-280,-296,-429,-2465,608,498,478,-3087,746,351,
            224,67,6,1123,900,171,1225,456,-582,-1462,357,-80,70,744,-230,170,76,-616,482,1555,
            -36,-1336,127,-147,536,-1613,190,-878,-377,-714,-1632,242,665,835,-95,1565,-691,-2698,-374,1927,
            -966,1309,-35,-1311,-652,798,-1302,-1709,1123,101,-3004,565,608,37,516,-261,-631,-1477,461,-6,
            433,1156,-561,-81,-2,432,161,-856,845,69,-314,901,191,-1143,38,-58,-72,-540,-4536,672,
            -78,937,252,1149,-393,-750,-327,-142,1188,-1388,-436,312,1327,-2849,943,68,-1472,-1224,-724,-439,
            -229,251,-1163,-1516,-1237,1013,1493,-263,-251,628,-30,432,1101,-210,581,-90,420,1152,-1515,54,
            948,208,-436,382,-560,-1710,-1786,-227,-502,-677,-1760,480,-667,-847,-354,342,-1007,-658,-1401,-957,
            -404,-4071,1056,-595,-567,292,-1124,-1162,219,-1288,753,1140,532,-1423,35,-2146,901,-1544,-1475,-405,
            263,-122,-1814,-979,-2613,-2967,-1114,-364,-982,299,-1594,-1166,83,-864,-2096,117,-225,495,-2367,-2324,
            -272,209,-1622,1193,938,-544,-1236,66,549,1019,786,-280,2182,304,-1160,-1035,-855,-506,1382,-1789,
            159,936,-1393,-1119,276,1448,1777,-2478,-214,-705,-226,344,-17,-1112,507,-2183,254,693,-1323,-290,
            -1946,-1878,-698,-1521,945,-507,959,-870,578,-1579,47,470,-878,1190,-1538,265,-424,994,13,-824,
            -481,-328,1387,-570,-570,-417,-1094,-1217,-995,1037,-627,-510,117,1501,348,1277,-664,358,992,1428,
            -757,911,81,938,-346,-287,1601,1645,-108,-2355,-683,-130,151,-780,-804,-1,639,-2314,-2602,-4208,
            1432,1354,445,825,-379,317,1394,760,857,511,-2615,783,-850,-741,-1216,-1126,-225,-51,209,-1416,
            -4,-1106,-1287,1199,-402,-1805,307,676,-230,336,637,-1374,-808,1415,-2145,-349,114,-860,256,56,
            329,-3196,780,-694,1668,-1327,1035,-2371,669,-2554,-1475,-283,-91,-3415,-1023,-2150,-955,-1381,138,-322,
            -356,-1687,-1610,-210,-49,30,-3021,670,-940,144,278,-4292,-2335,1328,1636,-157,1652,-455,-1250,-1554,
            308,-1135,998,631,-1639,530,-93,494,-12,199,119,-159,-1967,-1053,54,-1028,-643,-373,-759,-2869,
            -253,-620,-2350,1298,579,-56,-1654,-497,-433,-708,130,-669,-235,-1907,-613,-2393,-259,-221,677,883,
            -1828,950,-507,1006,-315,78,-1891,139,581,608,-927,-616,604,1186,146,104,-10,-639,320,628,
            -1078,49,199,-316,1006,-1649,-497,-1796,400,1090,-451,-120,-427,-437,-1950,-1326,-885,1824,-587,-1742,
            -199,-475,117,-261,-537,543,2058,-1683,-1894,-3,-603,-115,-1696,1254,-2911,-3655,829,-72,-1493,-345,
            -396,7,-446,69,-1146,-815,-2167,-1252,-1133,1417,1168,413,-677,-845,629,286,-927,-429,715,676,
            1141,-1738,-901,-2279,928,-3340,-1030,-1520,1037,21,-197,-1125,-1832,1243,-1446,379,-1225,-4444,-346,370,
            249,1174,73,-425,-386,-2085,-78,-2186,-230,1021,-363,1490,1154,328,-1721,1798,-71,-535,-394,-418,
            674,-1289,-504,-359,547,-1457,29,-954,-2093,-1179,-926,-839,-1493,-818,1076,-1539,-943,-817,-2692,-204,
            996,-3070,-444,605,-256,-307,-77,-2500,317,-2169,-1941,-105,-136,-2203,103,-390,-1257,786,-1223,-27,
            173,1166,862,-415,-338,-1100,106,-380,827,-548,-3676,-1110,-647,256,-2533,-1581,385,-307,-1700,-1393,
            716,401,1103,346,-938,-2542,38,-183,-198,-1646,-361,-742,-427,-2361,-89,-1598,-684,-950,-1472,-1499,
            240,-270,-1984,-623,-736,-1371,-976,34,-1528,-1473,193,265,-1070,-33,98,588,754,-418,-988,83,
            -79,1014,-2301,-83,-1935,-336,-2209,-995,-2487,-740,205,-625,-591,1470,-4235,-2432,-895,1152,-815,108,
            -910,2403,-850,385,-840,-462,-202,-2101,1039,-1263,-461,-2476,624,-941,615,-621,952,-144,388,-761,
            -215,1122,-1700,-1071,-2259,-1128,-205,-937,257,-1719,533,-4165,-1354,-939,-614,-1351,-3,-1,-719,-424,
            1849,952,1176,-700,-598,-828,-1972,-1311,124,-684,-1907,461,-395,673,543,226,-363,-606,-1062,451,
            -653,-1118,-360,-2430,-553,491,-241,153,-811,-44,873,129,-756,383,-1110,-553,525,-1317,-4017,-493,
            -169,-1246,-2036,121,-799,-2257,-1046,-1547,-12,660,-58,-846,779,-713,1761,595,-1971,-400,-2351,-1234,
            642,426,1944,359,584,-2723,-257,-1088,54,347,1897,161,-813,359,1649,760,-141,1246,844,408,
            147,-627,-741,-801,132,587,357,574,-475,1296,-1209,-4293,-712,1521,-2507,-571,124,1619,1408,-985,
            -104,258,1184,-25,237,-621,-96,-2305,-503,740,-185,-1963,1364,-417,1086,-1451,-1798,-20,-2534,242,
            135,469,63,-756,-349,842,-2969,-1009,-1755,1075,-1231,1146,-854,-1630,547,-680,-222,616,798,495,
            -1607,547,662,1676,-1057,460,48,-133,-1011,780,996,334,1035,-343,2209,-348,-412,1377,-1404,-1755,
            -1029,479,309,915,-2396,601,-2412,-427,614,1517,556,-28,-1878,-118,-474,-220,399,755,-545,360,
            -999,-1357,-2242,760,-1786,-2048,-1479,1858,672,-4,-1524,-32,-562,-954,398,-1908,419,412,-209,522,
            267,-164,-755,1661,-112,-1336,-261,1758,441,1806,-447,765,-293,-285,-1388,837,396,1590,296,1288,
            -1380,-346,-880,-341,-1495,-923,597,334,1059,136,190,802,-2534,1448,-1657,-710,-1149,688,1219,-3493,
            -2531,1835,-1554,-27,259,-91,-576,-953,-220,-1153,-2233,-1308,27,-190,53,-1526,1243,954,-2033,-2403,
            -73,-1544,976,936,-1018,324,724,-227,-763,-90,-641,479,-264,-1130,-932,-549,-83,-565,-619,-208,
            -1370,972,-1922,1086,503,406,582,-3334,-704,-129,1235,808,-630,-1817,-1530,12,2350,-1184,103,98,
            -518,1977,-1326,862,-107,505,395,1373,-704,1175,-811,727,-1000,-591,-73,-673,-384,743,-1070,-1667,
            10,-44,657,116,774,1179,326,1341,-563,358,-352,-1008,1077,862,164,1908,396,18,1212,-378,
            315,-855,-1823,-97,-1217,1461,-1954,502,-935,-1525,1952,-349,-529,-115,-297,-1218,203,1543,1436,76,
            -253,-145,1683,-107,432,469,-2310,1511,-569,1393,1414,-513,290,-460,-205,2876,492,224,-1249,66,
            -2905,-1046,288,785,402,9,-507,-4160,209,-1217,294,1204,-683,976,-1059,36,-1864,-241,279,-1679,
            -1069,947,-1367,-619,-55,-1724,-975,-154,-2505,-470,417,554,-225,-1823,197,-1608,-332,356,-2998,-655,
            -276,2255,535,177,120,-313,-2165,-1950,872,657,642,107,542,1943,-1162,415,-1071,1279,39,-2241,
            -454,-570,-309,-393,-103,583,-4062,-2380,355,-473,1473,-371,-988,-447,-528,-694,-329,475,2016,293,
            -303,97,-2899,-1083,-2988,399,-1224,-1424,-250,-471,488,706,-2572,1168,-1186,1644,334,-3457,560,-446,
            133,-1911,-2,340,552,-4638,-1036,-1728,579,400,-2480,-946,82,-2099,-641,-1322,-805,1548,-403,-612,
            -220,-3164,-436,618,107,-535,407,-1204,953,166,32,-2308,1667,59,-553,378,811,1598,1788,-1239,
            120,829,-1065,190,292,-660,-1376,275,-80,-1257,296,-202,-1390,-421,-799,-1181,-610,319,921,-16,
            425,-1097,-545,1355,-2776,619,-188,-382,940,434,957,-450,-147,-941,-816,1079,-213,-547,997,-344,
            -686,-847,876,1059,1381,-466,-3274,1073,2364,-249,-951,486,542,-2129,-673,-397,-2032,-248,137,-2697,
            -35,-138,330,-424,-709,-1005,-3777,111,1022,1013,572,-2340,-2405,133,-1888,369,-196,-2598,-183,0,
            105,1416,-786,-238,-710,-667,124,-1415,-23,1724,154,-747,894,-1483,-296,-300,-404,-1394,-200,196,
            -157,774,-896,1924,-1339,-1437,-1625,-1612,-464,44,-1568,3230,-589,-726,987,68,166,-1475,340,-1125,
            1028,-1465,-307,-2652,1929,-2448,-332,212,186,-18,417,90,-1192,1206,-5290,-2101,-427,-330,-1830,-789,
            -474,558,1347,-1229,-1181,-1426,263,-379,-1523,1293,-2594,-1199,-182,-25,458,-2459,788,588,-1094,-1663,
            -1263,1282,229,1197,1142,246,435,603,-2603,-21,614,991,-716,-107,-481,-5,633,681,165,661,
            173,133,331,916,-1367,-50,365,-749,1487,669,-480,-527,889,-550,-2721,1456,515,794,183,14,
            651,665,221,504,648,443,47,436,-436,-688,-511,1982,519,193,1292,1126,-2526,-2184,-470,960,
            11,-1544,-1708,160,-1476,-1328,586,135,-417,-794,-340,-349,162,137,-583,455,-1694,-1122,-519,331,
            1496,1153,-852,-1353,-522,170,-856,-633,948,-132,-1182,824,-724,-657,-329,17,1211,-2409,-573,-843,
            8,986,-661,831,355,-479,835,1234,604,-185,-935,-1013,-2407,-2379,-1600,-1658,-2071,-71,1281,-559,
            797,135,-165,444,-369,501,-274,-1039,780,-1236,-1571,-2022,613,-790,-1137,-423,910,464,1539,973,
            -735,940,-550,-478,1562,-778,-204,565,-555,1306,780,1604,-596,-197,-528,-346,-575,-243,-1908,-174,
            439,-242,-389,-2007,-775,1183,-2031,-311,-1801,404,882,1,1425,-581,-292,-234,167,-1912,216,627,
            -724,-2156,-1172,1642,1185,-18,932,244,-658,-2524,-2098,-2597,-2088,-1125,538,-691,347,12,1974,76,
            1255,-867,1208,448,890,-873,181,-957,377,1741,-253,-611,410,-7,-1253,679,90,-290,109,-545,
            465,1197,1797,-2196,1002,176,493,-319,-364,1909,-266,476,-332,1113,288,-1107,-1270,-21,-674,-638,
            248,-1022,427,-1018,1125,-1407,-1696,742,109,-611,1441,-1808,-561,94,-1461,-2314,-1981,-257,-210,-329,
            -625,252,-548,476,412,-183,-1299,-484,69,1422,149,-225,-370,215,358,-1063,-841,-405,987,-104,
            -1195,397,483,1683,107,705,-286,-76,227,374,-602,302,-1103,-2935,1105,-377,1418,458,-595,1260,
            -479,110,-1195,-2018,-586,55,-626,-1921,116,-1603,110,-770,-245,-1477,520,-71,-783,-1780,423,670,
            -647,883,506,-99,956,-82,1538,419,-704,105,194,-706,2132,318,-1011,-52,-257,-783,-80,1763,
            301,-1046,670,-613,236,-501,314,1229,-212,579,628,-33,-693,-892,-235,-602,751,-9,1737,1075,
            426,1458,-1438,1560,930,48,863,772,-1525,-2630,1648,495,1361,-469,-543,-1755,1424,1005,552,78,
            -301,-201,250,-716,1966,-39,628,-663,-1175,204,-1757,-1945,-1104,-1327,718,921,658,-1875,-6335,-2148,
            -238,-741,-952,663,-452,-255,-125,72,-295,1261,-3037,1208,-928,-506,-877,-1250,-753,-461,646,-758,
            363,-863,-181,727,880,-4687,-616,740,594,-978,-966,-2119,-617,1122,115,-948,-53,-799,1059,403,
            -1097,-310,-1037,-1873,-281,1527,2368,1927,-263,-812,900,1163,786,222,-261,-525,-1769,-611,813,-339,
            38,163,76,1538,416,593,546,966,815,-1485,1537,-1091,541,-2604,-339,-971,-1063,2283,987,-635,
            521,1157,43,344,1700,-916,35,-394,-1369,345,235,423,-860,1617,297,-1735,25,809,-3414,245,
            -1574,-887,473,1103,761,-1644,-127,-252,334,182,-274,1087,-2142,1571,-3312,112,-740,41,441,-195,
            -97,-15,-996,-1507,583,-816,856,-172,879,-2282,-1805,-635,-403,210,1426,-724,306,461,756,-872,
            -68,2489,-30,-2348,356,939,-1788,-2158,-619,7,871,684,1089,803,899,225,140,-9,-809,-1235,
            -485,645,1127,-41,118,1198,-2510,395,754,-4833,1088,1181,-984,-1024,783,1014,1137,-866,-4635,285,
            604,-1509,-49,-956,-1889,-1275,-1460,-1543,1089,-144,-1556,541,367,-1707,-2509,1127,1214,-1875,1373,-4963,
            386,-1186,1628,-728,-243,353,-1193,-471,86,678,1259,-1194,259,-392,-687,115,390,-2479,-2953,-1871,
            -841,-1914,-2084,-532,-1117,-2370,968,53,-276,-583,1,-3355,-36,-1245,-2479,-2142,317,-91,-288,-1176,
            235,186,-407,-122,617,467,-2754,153,-964,-982,326,965,-1423,-19,368,1325,-235,-395,-521,-602,
            -3,-724,-3671,-896,-387,-493,1821,-1586,241,-463,791,126,-353,501,-44,-54,-728,-1181,-348,-761,
            38,648,-1536,-671,-2,-2958,-1309,-1846,-1236,350,1280,784,-42,29,-376,227,-111,633,163,-1645,
            1749,-1572,701,-1562,855,-698,-559,-864,493,-671,-1524,-2670,1087,313,-5,254,570,-2078,-439,-1264,
            349,-718,-249,-3660,29,-373,-238,-1170,836,781,162,131,-509,1113,1062,-482,-363,-1406,-1212,579,
            -593,-2278,-782,-545,-81,-349,812,270,-492,590,-12,-64,893,-1636,-2682,-1778,1047,-796,-1194,666,
            -133,-2264,-61,429,88,175,-12,-976,-620,-1025,271,-912,737,-255,106,1162,-1342,-626,-863,-95,
            215,1276,-524,-1243,-2931,-2187,-2664,-804,489,-801,769,607,-1087,-172,288,-172,-652,488,627,-784,
            -334,-1398,-2544,-655,988,-443,-444,-480,-1433,-461,-220,68,-1072,-1176,272,-1095,-362,-1077,-854,-601,
            -1723,-1746,15,-371,-1215,-1021,-461,-1387,79,-855,-420,434,45,174,-483,-2227,-957,1091,950,-247,
            -313,-117,61,398,811,-671,-1588,-9,1541,-3611,340,344,-345,-1577,-917,593,532,-44,-1441,240,
            -788,-368,-703,159,745,-490,-629,-1077,-207,24,-143,586,41,-3313,-2287,-671,1381,-3610,270,-23,
            -963,-53,25,-1874,778,698,307,200,-1606,715,-1533,331,-1425,-335,-2434,191,-34,-1184,-734,1276,
            783,-331,-496,-1823,-4696,75,-1852,276,-241,46,408,430,-138,1392,99,1281,-532,1127,544,-311,
            791,-974,413,18,1312,-2297,392,865,524,-1987,13,-211,-59,-1061,-1679,-3274,213,-466,-121,-170,
            91,-878,536,-2546,-1007,900,-36,-1132,-734,-721,-1561,205,561,-252,-2672,219,-377,288,-2424,1490,
            -2708,-1557,606,-2180,-83,620,803,688,-602,-500,-578,-182,485,-443,-467,92,1184,639,427,89,
            542,-2185,2128,-955,-300,-1969,575,-18,-1866,96,26,844,162,784,-471,2178,-907,-884,1238,349,
            622,686,-1699,2097,
        };
        static constexpr short b1[56]={
            441,1686,342,-822,87,-363,-1714,1057,1050,-32,-564,-243,284,-1209,97,866,-386,-574,-216,689,
            1396,-2651,129,-720,-408,-436,-288,-545,-141,-648,-133,-841,-568,-1847,-1339,-261,600,-1013,647,1956,
            1164,-715,-281,-48,296,-714,1692,131,1242,-469,528,-636,-2251,-713,-441,31,
        };
        static constexpr short w2[2296]={
            -1443,-1283,-1067,-866,-722,-585,-480,-392,-267,-139,-17,102,177,230,269,289,301,308,290,256,
            225,187,133,51,-10,-82,-179,-265,-343,-458,-615,-796,-961,-1165,-1423,-1654,-1880,-2112,-2275,-2434,
            -2603,-30,-4,50,107,193,254,323,404,473,537,604,665,720,763,808,847,900,904,842,
            747,638,509,389,271,132,-15,-112,-194,-235,-235,-195,-160,-132,-88,0,79,150,224,284,
            328,375,-1863,-2236,-2349,-2375,-2224,-1894,-1634,-1407,-1198,-1093,-1032,-958,-886,-775,-669,-544,-484,-431,
            -364,-262,-93,107,309,480,652,893,1204,1488,1862,2172,2357,2487,2403,2339,2265,2132,1941,1714,
            1357,811,476,-1289,-1220,-1204,-1208,-1183,-1159,-1182,-1159,-1104,-1020,-920,-824,-689,-517,-396,-150,154,
            294,368,432,474,525,554,580,581,443,282,214,233,329,522,662,741,822,963,1001,983,
            987,956,892,793,-1964,-2027,-2082,-2093,-2034,-1923,-1750,-1543,-1319,-1093,-875,-643,-415,-229,-84,88,
            236,293,301,289,272,266,263,237,172,78,-26,-155,-325,-487,-636,-787,-942,-1105,-1257,-1380,
            -1448,-1454,-1458,-1456,-1454,1707,1657,1601,1505,1421,1328,1242,1210,1207,1171,1140,1144,1148,1174,1254,
            1286,1247,1235,1235,1185,1080,960,821,662,513,346,119,-165,-494,-826,-1117,-1352,-1536,-1709,-1836,
            -1901,-1956,-2007,-1989,-1983,-1972,-2325,-2427,-2420,-2618,-2394,-2561,-2761,-2543,-2515,-2320,-2240,-2051,-1836,-1542,
            -1499,-1472,-1420,-1390,-1382,-1451,-1593,-1733,-1907,-2090,-2258,-2401,-2485,-2503,-2409,-2282,-2079,-1821,-1504,-1118,
            -811,-554,-256,-12,281,517,651,-244,-408,-555,-746,-871,-938,-1024,-1085,-1121,-1104,-1094,-1061,-1038,
            -986,-879,-721,-580,-412,-217,-12,209,403,609,780,902,950,939,888,824,752,636,493,352,
            244,173,131,106,85,84,113,146,-744,-765,-746,-716,-687,-634,-536,-447,-325,-204,-88,19,
            124,224,318,388,413,402,393,390,372,351,304,242,187,146,164,208,248,266,273,287,
            323,366,378,385,400,429,447,432,413,-903,-1027,-1099,-1160,-1220,-1324,-1374,-1403,-1390,-1336,-1292,
            -1266,-1206,-1126,-1011,-883,-767,-618,-449,-275,-100,81,259,411,531,626,767,882,999,1098,1117,
            1078,1043,1003,995,1008,982,916,896,870,842,-7017,-6849,-6176,-5814,-5804,-5882,-5611,-5098,-4519,-4081,
            -3947,-3707,-3342,-2996,-2616,-2085,-1684,-1309,-930,-526,-111,240,561,909,1174,1371,1594,1753,1781,1739,
            1596,1499,1302,868,283,-335,-1030,-1677,-2478,-3772,-5201,-450,-544,-620,-719,-808,-872,-923,-943,-967,
            -974,-972,-937,-914,-880,-792,-658,-501,-342,-161,0,155,293,416,537,656,767,865,916,919,
            891,868,826,783,748,723,681,617,589,615,655,669,1303,1473,1715,1906,1968,2056,2113,2195,
            2301,2364,2396,2297,2154,1958,1680,1200,650,159,-328,-785,-1133,-1420,-1705,-1934,-2164,-2228,-2189,-2126,
            -2011,-1786,-1591,-1468,-1323,-1233,-1302,-1236,-1040,-962,-944,-952,-865,-3703,-3536,-3412,-3083,-2383,-1776,-1229,
            -737,-290,48,433,842,1214,1574,1769,1765,1839,1873,1784,1666,1442,1099,737,307,-180,-694,-1284,
            -1827,-2403,-2907,-3274,-3520,-3562,-3298,-2805,-2445,-2111,-1717,-1355,-946,-509,932,961,961,962,959,943,
            907,875,825,786,773,734,676,620,530,416,295,148,20,-99,-226,-342,-458,-594,-731,-918,
            -1111,-1239,-1370,-1494,-1619,-1724,-1803,-1898,-2013,-2098,-2158,-2207,-2289,-2306,-2318,1261,1235,1172,1085,987,
            871,739,610,517,429,340,255,169,91,41,5,4,-1,2,19,58,126,223,324,400,
            448,516,585,640,704,750,795,825,817,814,818,818,818,818,830,852,489,-488,-297,-1021,
            684,398,-1098,69,587,-734,330,516,-125,-557,69,-27,127,-707,1017,288,-261,1458,-1121,256,
            -399,82,-123,1109,-906,112,265,276,-568,-13,382,-1137,-291,-450,552,51,1712,-2797,-3171,-3235,
            -3004,-2862,-2822,-2663,-2513,-2340,-2005,-1644,-1242,-747,-249,370,712,850,1110,1292,1308,1247,1117,875,
            456,-49,-430,-893,-1659,-2204,-2508,-2771,-2945,-2904,-2718,-2544,-2483,-2353,-2214,-2125,-2014,-1855,291,246,
            199,130,61,-20,-103,-192,-272,-363,-464,-553,-619,-678,-721,-719,-699,-702,-707,-717,-717,-705,
            -669,-630,-606,-601,-567,-507,-444,-367,-288,-214,-144,-90,-37,34,88,120,144,175,197,-574,
            -462,-402,-345,-306,-262,-204,-111,-4,109,194,223,252,307,343,343,341,394,441,502,581,
            678,803,927,1052,1242,1419,1547,1665,1771,1846,1903,1970,2028,2020,1961,1890,1788,1635,1462,1331,
            799,783,769,756,766,794,803,797,783,773,745,694,622,557,495,402,291,208,170,152,
            130,136,130,116,108,142,176,176,143,92,15,-60,-154,-249,-359,-456,-545,-625,-694,-729,
            -721,-989,-913,-901,-930,-841,-774,-810,-823,-814,-820,-872,-884,-793,-731,-655,-636,-691,-725,-806,
            -972,-1203,-1449,-1665,-1873,-2112,-2252,-2316,-2244,-2060,-1826,-1603,-1366,-1132,-905,-664,-477,-280,-78,62,
            176,308,-549,-300,-220,-231,-424,-414,-403,-410,-689,-1070,-1277,-1235,-1017,-700,-530,193,1332,1721,
            1921,2070,2162,2074,1828,1516,1000,-75,-773,-934,-1224,-1398,-1655,-1754,-1713,-1763,-1976,-2147,-2194,-2163,
            -2067,-1969,-1785,-1060,-1150,-1228,-1250,-1359,-1453,-1518,-1584,-1633,-1696,-1716,-1779,-1856,-1909,-1957,-1956,-1936,
            -1944,-1935,-1856,-1709,-1517,-1279,-962,-612,-291,20,291,438,526,631,724,773,755,701,677,599,
            477,352,253,163,-734,-670,-590,-502,-419,-336,-241,-156,-71,12,87,147,179,190,180,131,
            58,-18,-94,-149,-218,-284,-362,-446,-517,-585,-641,-703,-756,-816,-882,-946,-973,-1005,-1058,-1113,
            -1149,-1192,-1245,-1314,-1386,-11,69,-168,-592,-776,-1007,-879,-843,-1247,-1090,-951,-976,-1108,-1050,-637,
            -833,-1579,-1672,-1776,-1804,-1729,-1583,-1410,-1216,-915,-63,829,1411,1984,2409,2760,2976,3115,3325,3492,
            3581,3687,3859,3873,3767,3670,-1132,-1146,-1169,-1189,-1193,-1213,-1316,-1384,-1452,-1505,-1503,-1477,-1363,-1208,
            -1041,-698,-457,-331,-152,12,143,238,291,316,366,403,448,466,472,467,458,434,405,367,
            326,285,233,204,182,159,169,-1749,-1764,-1766,-1820,-1842,-1802,-1745,-1645,-1522,-1363,-1219,-1043,-813,
            -516,-216,46,304,476,743,935,993,996,834,619,475,178,3,-145,-330,-541,-685,-853,-992,
            -1150,-1220,-1253,-1304,-1372,-1418,-1486,-1558,-1142,-940,-695,-501,-331,-124,78,228,337,407,449,492,
            569,605,617,620,621,583,546,519,457,383,280,150,11,-212,-426,-570,-687,-819,-968,-1137,
            -1278,-1398,-1532,-1578,-1658,-1779,-1850,-1962,-2037,-1583,-1702,-1784,-1842,-1833,-1816,-1705,-1565,-1420,-1253,-1073,
            -881,-636,-379,-165,34,260,409,580,676,680,586,397,216,63,-198,-480,-685,-823,-968,-1144,
            -1298,-1316,-1334,-1415,-1520,-1570,-1625,-1688,-1684,-1669,-298,-356,-325,-374,-397,-384,-433,-590,-732,-805,
            -945,-988,-980,-932,-779,-587,-312,74,395,642,858,1032,1156,1250,1236,1125,844,400,-37,-508,
            -971,-1358,-1816,-2291,-2628,-2841,-2889,-2827,-2708,-2599,-2573,-379,-854,-1200,-1760,-2251,-2476,-2994,-2936,-3545,
            -3578,-3472,-3460,-3340,-3042,-2780,-767,289,325,181,63,-33,-32,64,231,225,-694,-2425,-3010,-3488,
            -3932,-3934,-3640,-3329,-3008,-2747,-2538,-2444,-2411,-2377,-2323,-2204,-1153,-1092,-1038,-1015,-999,-1025,-1033,-1029,
            -1048,-1033,-1002,-980,-975,-951,-931,-896,-830,-772,-708,-637,-551,-442,-326,-212,-102,-1,88,167,
            221,258,309,342,348,349,347,308,245,177,114,45,2,748,609,442,267,81,-118,-338,
            -577,-851,-1138,-1429,-1679,-1894,-2076,-2210,-2321,-2417,-2431,-2381,-2274,-2169,-2078,-1946,-1849,-1767,-1772,-1836,
            -1975,-2063,-2047,-1950,-1865,-1753,-1565,-1394,-1207,-1015,-898,-741,-595,-467,-2554,-2660,-2778,-2894,-2896,-2977,
            -3145,-3267,-3328,-3342,-3348,-3361,-3147,-2650,-2079,-898,320,709,781,785,799,810,841,870,555,-766,
            -2108,-2852,-3410,-3726,-4053,-4326,-4392,-4578,-4668,-4484,-4235,-3946,-3691,-3512,-3426,1217,1206,1249,1387,1490,
            1592,1661,1697,1680,1627,1590,1554,1516,1471,1407,1271,1104,948,752,594,466,317,218,123,10,
            -78,-181,-274,-409,-511,-565,-639,-669,-712,-745,-757,-721,-709,-734,-793,-866,-109,-112,-97,-60,
            -35,-35,-44,-57,-42,-49,-89,-122,-137,-159,-194,-222,-262,-255,-248,-244,-205,-147,-72,22,
            142,290,412,515,638,759,879,976,1070,1167,1236,1277,1298,1328,1368,1406,1395,-627,-54,510,
            923,1151,1325,1551,1728,1750,1759,1664,1458,1149,817,475,182,-161,-587,-944,-1285,-1630,-2025,-2341,
            -2584,-2714,-2702,-2635,-2581,-2452,-2361,-2238,-2228,-2668,-3435,-3925,-4171,-4401,-4591,-5121,-5623,-6252,58,-23,
            360,1307,2056,2106,2081,1991,1730,824,389,116,-271,-592,-955,-1397,-1716,-2001,-2238,-2405,-2499,-2531,
            -2293,-1947,-1643,-1370,-898,-402,-60,136,314,558,1030,1443,1809,2125,2593,2858,3029,3008,2898,-662,
            -607,-542,-458,-350,-253,-170,-89,-18,66,149,238,327,427,529,614,693,776,823,827,812,
            780,730,671,595,512,434,351,280,207,137,78,34,-29,-126,-241,-325,-434,-533,-642,-753,
            1162,1186,1195,1207,1202,1169,1128,1095,1076,1050,1044,1055,1026,986,919,848,767,655,588,550,
            505,464,427,406,434,470,511,589,665,742,792,821,848,855,890,889,842,830,816,814,
            841,5007,4720,4335,3906,3351,2697,2056,1232,361,-396,-926,-1243,-1596,-1879,-1997,-2067,-2060,-2114,-2139,
            -2206,-2248,-2487,-2670,-2652,-2840,-3273,-3573,-3760,-3651,-3365,-3303,-3400,-3101,-2353,-2030,-2018,-1828,-1509,-1210,
            -1084,-1096,500,563,614,609,585,540,478,429,370,282,185,101,3,-103,-210,-296,-367,-441,
            -541,-625,-668,-688,-668,-655,-664,-669,-674,-739,-785,-772,-781,-848,-905,-938,-929,-924,-958,-948,
            -908,-948,-1071,1557,1639,1648,1721,1833,1864,1813,1811,1751,1665,1619,1520,1395,1212,865,485,-15,
            -476,-920,-1290,-1564,-1783,-2002,-2113,-2157,-2126,-2061,-1913,-1788,-1574,-1356,-1144,-1056,-1188,-1272,-1309,-1232,
            -1151,-1136,-1159,-1256,-752,-834,-871,-982,-1061,-1106,-1137,-1136,-1076,-981,-886,-786,-691,-568,-400,-169,
            43,213,371,504,590,630,613,556,473,321,178,25,-140,-304,-423,-539,-647,-669,-669,-653,
            -620,-625,-594,-518,-438,-1533,-1412,-1320,-1274,-1222,-1140,-1059,-974,-847,-697,-578,-492,-433,-399,-340,
            -277,-222,-178,-134,-132,-138,-158,-176,-197,-248,-334,-445,-580,-670,-758,-841,-920,-987,-1026,-1054,
            -1036,-987,-925,-853,-775,-695,484,444,378,276,175,107,44,-14,-62,-98,-137,-155,-135,-105,
            -48,55,184,326,459,564,652,737,808,858,869,841,797,734,680,623,571,525,474,438,
            406,418,450,472,498,517,520,-1320,-1214,-1252,-1267,-1278,-1306,-1245,-1244,-1189,-1174,-1162,-1072,-899,
            -770,-602,54,836,912,814,707,619,545,474,364,106,-833,-1543,-1675,-1709,-1717,-1722,-1746,-1709,
            -1632,-1569,-1521,-1497,-1431,-1340,-1241,-1222,-1725,-1576,-1349,-1147,-975,-778,-569,-405,-245,-129,-56,2,
            31,65,75,69,66,55,82,114,142,184,240,301,390,497,612,694,751,791,800,767,
            720,667,567,430,275,67,-166,-421,-692,518,568,621,654,668,686,718,741,775,802,800,
            775,736,659,559,422,243,21,-227,-446,-629,-790,-921,-1007,-1059,-1128,-1188,-1193,-1152,-1087,-1002,
            -922,-813,-678,-565,-441,-305,-188,-91,-27,29,-3558,-3523,-3462,-3443,-3328,-3202,-3090,-2975,-2791,-2614,
            -2468,-2308,-2207,-2138,-1955,-1658,-1384,-1235,-1080,-937,-807,-623,-429,-249,-98,58,209,323,452,602,
            756,867,965,1008,964,915,867,792,772,752,672,667,644,456,233,36,-63,-166,-276,-393,
            -591,-773,-980,-1182,-1344,-1491,-1728,-1964,-2026,-1967,-1854,-1652,-1391,-1112,-771,-401,37,435,746,1002,
            1233,1447,1647,1815,1912,1938,1962,1958,1931,1799,1628,1493,-184,-285,-389,-488,-615,-727,-822,-923,
            -1029,-1111,-1158,-1220,-1263,-1249,-1263,-1285,-1354,-1297,-949,-672,-608,-602,-893,-1268,-1285,-1101,-1029,-1068,
            -1191,-1337,-1467,-1506,-1484,-1444,-1412,-1406,-1433,-1434,-1470,-1527,-1531,509,505,489,455,429,395,344,
            295,238,182,137,99,39,-17,-70,-133,-198,-249,-305,-360,-406,-448,-500,-535,-537,-522,-508,
            -488,-444,-375,-294,-205,-90,44,170,277,386,449,508,534,533,2222,2608,2811,2901,2845,2768,
            2742,2649,2422,2146,1947,1647,1316,953,611,209,-223,-588,-920,-1144,-1259,-1310,-1255,-1124,-919,-587,
            -381,-217,7,132,225,383,411,191,-56,-322,-497,-637,-1035,-1775,-2359,2136,2184,2199,2192,2194,
            2208,2174,2090,2024,1921,1736,1484,1198,855,528,165,-235,-560,-808,-964,-1098,-1242,-1317,-1307,-1227,
            -1101,-977,-789,-562,-354,-107,149,398,634,906,1121,1278,1458,1575,1646,1648,
        };
        static constexpr short b2[41]={
            -12549,-12016,-11593,-11028,-10544,-10051,-9559,-9061,-8591,-8091,-7549,-6995,-6412,-5849,-5310,-4771,-4264,-3856,-3577,-3400,
            -3296,-3310,-3388,-3598,-3948,-4440,-4994,-5522,-6084,-6704,-7365,-8005,-8671,-9319,-9915,-10453,-10982,-11443,-11894,-12303,
            -12722,
        };
        constexpr float scale=1.f/4096;
        for(int i=0;i<INPUTS;++i)
            input[i]=std::clamp((input[i]-center[i]*scale)*(inverse[i]*scale),-4.f,4.f);
        auto layer=[](const auto& src,auto& dst,const short* weights,const short* bias,bool rectify) {
            for(size_t j=0;j<dst.size();++j) dst[j]=bias[j];
            for(float x:src) {
                for(size_t j=0;j<dst.size();++j) dst[j]+=x*weights[j];
                weights+=dst.size();
            }
            for(float& x:dst) x=(rectify?std::max(0.f,x):x)*(1.f/4096);
        };
        array<float,64> a;array<float,56> b;array<float,41> y;
        layer(input,a,w0,b0,true);layer(a,b,w1,b1,true);layer(b,y,w2,b2,false);
        for(float& v:y) v=1.f/(1.f+std::exp(std::clamp(-v,-20.f,20.f)));
        return y;
    }

    struct Sweep {
        array<float,41> y{};
        Vec axis{};
        double radius=0, scale=0;
        bool valid=false;
        Vec point(int i) const {
            double angle=(i-20)*155./scale;
            return (axis*std::cos(angle)+axis.left()*std::sin(angle))*radius;
        }
        double read(Vec from, Vec aim) const {
            Vec intercept=from+aim*radius;
            double x=20.+std::atan2(axis.left().dot(intercept),axis.dot(intercept))*scale/155.;
            if(x<0 || x>40)return 0;
            int j=std::min(39,int(x));return y[j]+(y[j+1]-y[j])*(x-j);
        }
    };
    array<Sweep,MAXP> sweeps{};
    void updateFlow() {
        for(int k=0;k<n;++k) {
            auto& e=people[k];flow[k]={};sweeps[k].valid=false;
            if(!e.active || !obs->p[k].vis)continue;
            auto f=features(k);
            if(lag!=c->delay || e.dist>10600 || n>4)continue;
            auto y=infer(f);
            if(obs->my_dart().st==D_HAND && obs->me().st==S_FREE && e.enemy) {
                auto& sweep=sweeps[k];
                Vec d=pos(e.observed)-here;
                double r=d.len();
                if(r>1250 && r<7900 && e.observed.st!=S_STUN) {
                    sweep.valid=true;sweep.axis=d.unit();sweep.radius=r;
                    sweep.scale=std::max(1650.,r);sweep.y=sectorNet(f);
                }
            }
            // Keep a broad prior even when the learned prediction is confident:
            // unseen opponents and sudden changes of tactic are both possible.
            double mix=0.68;
            for(int i=0;i<MODES;++i)
                e.model[i].w=(1-mix)*e.model[i].w+mix*y[i];
            flow[k]={y[11],y[12],y[13],y[14],y[15]};
        }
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
            if(obs->d[k].st==D_GROUND) {
                double need=(pos(e.observed)-pos(obs->d[k])).len()-c->pick_r;
                e.ready=int(std::ceil(std::max(0.,need)/c->run_v))-lag;
                if(need>3600) e.ready=100;
            }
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
                    for(int m=0;m<MODES;++m) {
                        double score=std::exp(-(old.point[m][u]-pos(p)).len()/(380+times[u]*46));
                        double& q=learning.success[old.context][m];
                        q+=0.04*(score-q);
                    }
                }
                forecast.time=r; forecast.context=context; forecast.location=pos(p);
            }
            for(int m=0;m<MODES;++m) w[m]*=std::exp(4.8*learning.success[context][m]);
            if(!obs->p[k].vis) {
                array<double,4> group{};
                for(int m=0;m<MODES;++m) group[m%4]+=w[m];
                for(int m=0;m<MODES;++m) w[m]*=fog[k].weight[m%4]/group[m%4];
            }
            double sum=0; for(double a:w) sum+=a;
            for(int m=0;m<MODES;++m) {
                Model& model=e.model[m]; model.w=w[m]/sum;
                Body b(p);
                if(!obs->p[k].vis) { Vec q=fog[k].center[m%4]; b.x=ir(q.x); b.y=ir(q.y); }
                model.history[0]=b;
                for(int j=0;j<lag+FUTURE;++j) {
                    if(j==lag) model.b[0]=b;
                    Vec intent=dir[m];
                    if(m!=0 && m!=1 && j<2 && !still) intent=carry;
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
                for(const Model& m:people[k].model) nearestModel=std::min(nearestModel,(m.b[0].point()-other).sq());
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
            for(Model& m:e.model) {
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
    // Trace closed swept segments, including the stationary part of a returning dart.
    Line fly(Dart& d,Vec owner,Vec oldOwner,int t) const {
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
        if(hitWall) d.st=D_GROUND;
        else if(st==D_OUT && d.left<=0) { d.st=D_BACK; d.age=0; d.vx=d.vy=0; }
        else if(st!=D_OUT && (caught || segmentSq(a-oldOwner,end-owner)<=c->catch_r*c->catch_r)) d.st=D_HAND;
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
                d.st=D_OUT; d.left=c->range; d.age=0; d.x=ir(b.x); d.y=ir(b.y); d.vx=p.ax; d.vy=p.ay;
                continue;
            }
            if(j+lag+1==p.timer && p.st==S_RECALL && d.st==D_RISE) { d.st=D_CALL; d.age=0; }
            Line s=fly(d,b,a,now+j);
            if(s.on && d.st==D_HAND) people[k].ready=std::min(people[k].ready,j+1);
            if(j>=0 && s.on) { h.s[j]=s; any=true; }
            if(j<0 && s.on) {
                const auto& old=history[(now+j)%HIST];
                const auto& next=history[(now+j+1)%HIST];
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
                h.weight=interest*place*(hidden?0.14:1.0)*(u==0?0.34:u==1?0.26:u==2?0.23:0.17)*mass[a];
                if(obs->p[k].vis && lag==c->delay) {
                    // Distinguish shots already inside the blind interval from
                    // future shots, for which there is still a chance to react.
                    double q=at<0?flow[k].shot:flow[k].fireSoon;
                    double factor=std::clamp(0.54+2.15*q,0.55,2.35);
                    h.weight*=1.+0.75*(factor-1.);
                }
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
                    if(!known && at<0 && obs->p[k].vis && lag==c->delay)
                        w*=1.+0.75*(std::clamp(0.76+2.65*flow[k].rush,0.65,2.2)-1.);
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
        for(int m=0;m<MODES;++m) {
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
        for(int m=0;m<MODES;++m) {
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
    Shot aimShot(Vec origin) const {
        Shot result;
        for(int k=0;k<n;++k) {
            const Person& e=people[k];
            if(!e.active || !e.enemy || e.dist>c->range+3500 || e.confidence<0.17) continue;
            array<Vec,30> dirs{};
            int count=0;
            auto add=[&](Vec v) {
                v=v.unit();
                if(v.sq()<0.5) return;
                for(int i=0;i<count;++i) if(dirs[i].dot(v)>0.99985) return;
                if(count<(int)dirs.size()) dirs[count++]=v;
            };
            Vec average{};
            for(int m=0;m<MODES;++m) {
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
            const Sweep& sweep=sweeps[k];
            if(sweep.valid) {
                // Phase-shift the highest-probability firing arcs from the
                // current center to the predicted release location.
                int best=int(std::max_element(sweep.y.begin(),sweep.y.end())-sweep.y.begin());
                for(int offset:{0,-1,1,-3,3}) {
                    int u=best+offset;
                    if(u>=0 && u<=40)add(here+sweep.point(u)-origin);
                }
            }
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
                Vec aim=dirs[i],end=origin+aim*double(c->range);
                i64 hx,hy;
                double cutoff=c->range;
                if(seg_wall(land(now).map,ir(origin.x),ir(origin.y),ir(end.x),ir(end.y),hx,hy))
                    cutoff=std::min(cutoff,(vec(hx,hy)-origin).len());
                if(cutoff<100) continue;
                double v=testAim(k,origin,aim,cutoff)*e.confidence;
                if(sweep.valid) {
                    double p=sweep.read(origin-here,aim);
                    double freeLine=sat((cutoff-sweep.radius+1300.)/1300.);
                    double block=e.ready<6 && e.observed.st==S_FREE ?
                        1.-0.47*sat((sweep.radius-3500.)/1900.):1.;
                    double mix=0.55*sat((sweep.radius-1300.)/1000.)*
                        sat((7800.-sweep.radius)/1800.);
                    v=(1.-mix)*v+mix*p*freeLine*block;
                }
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
        }
        return result;
    }
    double positionValue(Vec q,int dt,bool picked=false) const {
        const Terrain& z=land(now+dt);
        double room=z.sample(z.room,q)/1000;
        double center=z.sample(z.core,q)/1000;
        double late=sat((now-c->col_start+75)/110.);
        double v=-(0.72+0.92*late)*center + 0.9*std::min(1.7,room);
        v+=(1.0+2.4*flank)*terrain[strategyPhase].sample(strategy,q);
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
        if(enemies>1) v-=1.55*std::max(0.,5.8-second);
        // With multiple rivals, preserve options on a quiet flank. The
        // extra value fades before the first wave and vanishes in a duel.
        if(n==4 && enemies>1) {
            double freedom=1.-sat((now+dt-c->col_start+65.)/100.);
            double shade=cell==C_GRASS && near>3.1 && armed && obs->me().expose<=dt ? 1.:0.;
            double cushion=std::max(0.,7.3-second)+0.60*std::max(0.,5.3-near);
            v+=1.0*freedom*(0.63*center-1.10*cushion)+2.0*shade*freedom;
        }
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
    };
    Path routePath(const Route& r) const {
        Path path;
        Body b(obs->me());
        bool hand=obs->my_dart().st==D_HAND;
        if(b.st==S_RECALL && r.action!=A_RECALL && (r.move.sq()>0 || r.action)) { b.st=S_FREE; b.timer=0; }
        begin(b,r.action,r.aim,hand);
        Vec move=r.move;
        path.p[0]=here; path.st[0]=b.st;
        for(int j=0;j<HORIZON;++j) {
            if(r.turn==j) move=r.after;
            if(r.follow==j) begin(b,A_MELEE,{1,0},hand);
            Body old=b;
            if(!advance(b,move,now+j)) {
                bool locked=(old.st!=S_FREE && old.st!=S_THROW && old.st!=S_THROWN);
                if(j==0 || locked) path.terrainCost=std::max(path.terrainCost,280.0-4*j);
                else path.terrainCost=std::max(path.terrainCost, std::max(0.,(6.0-j)*0.73));
                b=old; move={};
                if(!advance(b,move,now+j)) { b.x=old.x; b.y=old.y; b.vx=b.vy=0; }
            }
            path.p[j+1]=b.point(); path.st[j+1]=b.st;
            if(obs->my_dart().st==D_GROUND && path.pickup>j && (b.point()-pos(obs->my_dart())).sq()<=c->pick_r*c->pick_r)
                path.pickup=j;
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
            for(int m=0;m<MODES;++m) {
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
            for(const Model& m:people[k].model) {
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
    double evaluate(Route r,const Shot& shot) const {
        Path path=routePath(r);
        double value=-path.terrainCost;
        value+=0.20*positionValue(path.p[3],3,path.pickup<3)+0.40*positionValue(path.p[7],7,path.pickup<7)
            +0.40*positionValue(path.p[HORIZON],HORIZON,path.pickup<HORIZON);
        bool armed=obs->my_dart().st==D_HAND;
        if(path.pickup<99 && r.action!=A_RECALL) value+=4.3-0.19*path.pickup;
        bool strike=r.action==A_MELEE || r.follow>=0;
        bool slash=strike && armed;
        int hit=(armed?int(c->slash_pre):int(c->kick_pre))+std::max(0,r.follow);
        Vec strikeAim=r.follow>=0?meleeAim(path,hit):r.aim;
        if(r.parry>=0) strikeAim=(threats[r.parry].s[hit-1].a-path.p[hit]).unit();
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
                // A miss costs far more than a missed chance when a rival
                // can counter before our dart comes back. Don't trade the
                // option to block for a speculative long chip shot.
                if(target.observed.st!=S_STUN) {
                    double ready=sat((7-target.ready)/7.);
                    double counter=flow[shot.target].shot+flow[shot.target].rush;
                    double danger=ready*(0.067+0.071*sat(counter*1.8));
                    if(enemies>1) danger+=0.026*sat((5000-nearest)/1800.);
                    need+=(danger+0.016)*(1-0.4*target.occupied);
                }
                if(target.hand && learned[shot.target].parries) need+=0.13*sat((target.dist-3400)/1750.);
                need-=0.075*target.occupied;
                if(target.observed.st!=S_STUN) need+=0.12*sat((now-c->col_start)/90.);
                if(shot.target==focus && target.observed.st!=S_STUN)
                    need+=0.15*pressure*sat((target.dist-2100)/1900);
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
        array<array<double,HORIZON+1>,MAXP> defeated{};
        array<double,MAXP> interrupted{};
        if(strike || dart_flying(obs->my_dart().st) || r.action==A_THROW || r.action==A_RECALL) {
            for(int k=0;k<n;++k) {
                const Person& e=people[k];
                if(!e.active || !e.enemy || e.dist>c->range+2100) continue;
                for(const Model& m:e.model) {
                    double prev=0;
                    for(int j=0;j<HORIZON;++j) {
                        double chance=0;
                        if(own[j].on) {
                            double d2=segmentSq(own[j].a-m.b[j].point(),own[j].b-m.b[j+1].point());
                            if(d2<(dartRadius+110)*(dartRadius+110)) {
                                double react=(j<=c->delay || m.b[j].st==S_STUN)?0.92:0.55;
                                chance=react*sat((dartRadius+110-std::sqrt(d2))/270);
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
            double worst=0;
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
                            blockReward[h.owner]+=reward*h.weight;
                        }
                        break;
                    }
                }
                bool clash=c->clash && own[j].on && (own[j].a-line.a).sq()>4*c->dart_r*c->dart_r &&
                    segmentSq(own[j].a-line.a,own[j].b-line.b)<=4*c->dart_r*c->dart_r;
                double d2=segmentSq(line.a-path.p[j],line.b-path.p[j+1]);
                if(clash) {
                    if((line.a-path.p[j]).len()>dartRadius+c->dart_v*0.72) break;
                }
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
                    if(enemies==1) risk*=1-0.92*defeated[h.owner][j];
                    else if(!h.known) risk*=1-0.8*defeated[h.owner][std::clamp(h.signal-int(c->delay)-1,0,HORIZON)];
                    if(!h.known && h.signal-c->delay-1>=hit) risk*=1-0.96*interrupted[h.owner];
                    worst=std::max(worst,risk);
                }
                if(clash) break;
            }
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
                    if(j>hit) danger*=1-0.95*interrupted[k];
                    worst=std::max(worst,danger);
                }
                risk+=(m==0?0.46:m==1?0.25:0.29)*worst;
            }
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
    Action decide(const Obs& o) {
        wallSlides=0; obs=&o; now=int(o.t); lag=std::min(now,int(c->delay)); seat=o.seat;
        here=pos(o.me()); history[now%HIST].me=o.me(); history[now%HIST].dart=o.my_dart();
        Action result;
        if(!o.me().alive) return result;
        const auto started=std::chrono::steady_clock::now();
        const i64 cpuStart=thread_cpu_100ns();
        trackPeople();
        updateFlow();
        contactObservation();
        threats.clear(); rushes.clear();
        for(int k=0;k<n;++k) if(k!=seat) {
            bool multi=people[k].active && (obs->d[k].st==D_BACK || obs->d[k].st==D_CALL || obs->d[k].st==D_RISE
                || (obs->d[k].st==D_OUT && obs->d[k].left<4000));
            if(multi) {
                knownDart(k,0,0.37); knownDart(k,1,0.20); knownDart(k,2,0.16);
                knownDart(k,3,0.095); knownDart(k,4,0.095); knownDart(k,5,0.08);
            } else knownDart(k,0,1);
            if(people[k].active) { imagined(k); prepareRush(k); crossfire(k); }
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
        if(!canMove && !cancel) { history[now%HIST].action=result; return result; }
        Route best, fallback;
        Shot shot;
        if(armed && free && focus>=0 && nearest<c->range+3500) {
            flight[0]=0;
            for(int j=0;j<FUTURE;++j) {
                i64 speed=j<c->throw_pre ? 0 : imax(c->dart_vmin,c->dart_v-(j-c->throw_pre)*c->dart_dec);
                flight[j+1]=std::min(double(c->range),flight[j]+speed);
            }
            for(int k=0;k<n;++k) if(people[k].active && people[k].dist<c->range+3500) prepareEvasion(k);
            shot=aimShot(here+vel(o.me())*(c->throw_move*0.01*c->throw_pre));
        }
        array<Route,5> beam{};
        int evaluated=0;
        bool budgetSpent=false;
        auto consider=[&](Vec move,int action=A_NONE,Vec aim=Vec{},int follow=-1,int parry=-1,int turn=-1,Vec after=Vec{}) {
            if(budgetSpent) return;
            if(++evaluated%12==0 && cpuStart>=0) {
                i64 used=thread_cpu_100ns()-cpuStart;
                // Some systems report thread time in coarse ticks. A single thread cannot
                // spend six milliseconds of CPU in less than five milliseconds of real time.
                if(used>=62000 && std::chrono::steady_clock::now()-started>=std::chrono::milliseconds(5)) {
                    budgetSpent=true; return;
                }
            }
            Route r{move,aim,action};
            r.follow=follow; r.parry=parry; r.turn=turn; r.after=after;
            r.value=evaluate(r,shot);
            if(r.value>best.value) best=r;
            if(r.action!=A_THROW && r.value>fallback.value) fallback=r;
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
                for(int u=0;u<32;u+=4) consider(r.move,r.action,r.aim,-1,-1,4,compass[u]);
            }
        }
        if(free && c->recall && (o.my_dart().st==D_GROUND || o.my_dart().st==D_RISE)) {
            consider({},A_RECALL);
            if(o.me().st==S_RECALL && o.me().timer<HORIZON-2)
                for(int i=0;i<32;i+=4) consider(compass[i],A_RECALL);
        }
        if(best.action==A_THROW && !budgetSpent) {
            Vec release=routePath(best).p[c->throw_pre];
            Shot corrected=aimShot(release);
            if(corrected.target>=0) {
                best.aim=corrected.dir;
                // A release translated by a wall slide or a sharp turn may
                // no longer be worthwhile. Compare to a no-throw route.
                best.value=evaluate(best,corrected);
                if(best.value+0.35<fallback.value) best=fallback;
            } else best=fallback;
        }
        if(best.action!=A_RECALL) { result.mx=ir(best.move.x*1000); result.my=ir(best.move.y*1000); }
        result.ax=ir(best.aim.x*1000); result.ay=ir(best.aim.y*1000); result.act=best.action;
        previousMove=best.move;
        history[now%HIST].action=result;
        return result;
    }
};
}

DART_MAIN(Undertow)

