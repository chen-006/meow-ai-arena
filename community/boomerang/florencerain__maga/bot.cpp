// Drift. Derived from Undertow and three public policy models.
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

#include <functional>
// MIT boomerang/bots/gpt-6.2-astra/player.cpp
namespace Search {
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
struct Bot {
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
for(int q=0;q<n;++q) {
if(q==k || !people[q].active || people[q].dist>c->range+2200) continue;
Vec rel=prediction(q,0).point()-origin;
double along=rel.dot(aim);
if(along < -600 || along>cutoff+2000 || std::abs(rel.dot(aim.left()))>3400) continue;
v+=testAim(q,origin,aim,cutoff)*(people[q].enemy?0.30:-1.8)*people[q].confidence;
}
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
Route best;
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
if(used>=62000 && std::chrono::steady_clock::now()-started>=std::chrono::milliseconds(5)) {
budgetSpent=true; return;
}
}
Route r{move,aim,action};
r.follow=follow; r.parry=parry; r.turn=turn; r.after=after;
r.value=evaluate(r,shot);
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
if(corrected.target>=0) best.aim=corrected.dir;
}
if(best.action!=A_RECALL) { result.mx=ir(best.move.x*1000); result.my=ir(best.move.y*1000); }
result.ax=ir(best.aim.x*1000); result.ay=ir(best.aim.y*1000); result.act=best.action;
previousMove=best.move;
history[now%HIST].action=result;
return result;
}
};
}
}
// MIT boomerang/bots/claude-fable-5.2/player.cpp
namespace Rollout {
const GameInfo* modelInfo=nullptr;
using namespace dart;
namespace {
const int MAXT = 1100;
const i64 INF_LIFE = 1000000;
enum World { W_CONT = 0, W_STOP, W_TOWARD, W_AWAY, W_LEFT, W_RIGHT, W_AGGR, W_N };
enum PlanType { P_MOVE = 0, P_THROW, P_MELEE, P_DASH, P_RECALL, P_DASHMELEE };
struct Plan {
int type = P_MOVE;
i64 mx = 0, my = 0, ax = 0, ay = 0;
int n = 0, target = -1;
};
struct Res {
bool dead = false, tkill = false, tstun = false, stunned = false, near1 = false, near2 = false, near3 = false;
int deadStep = 0, kills = 0, n = 0, mateKills = 0;
double pos = 0;
i64 x[26], y[26];
};
struct Ph {
i64 rx, ry, ux, uy, maxd, s;
double w;
};
const double WW[6] = {0.35, 0.13, 0.13, 0.13, 0.13, 0.13};
#ifndef HOLD_B
#define HOLD_B 150.0
#endif
#ifndef HOLD_MIN
#define HOLD_MIN 5
#endif
#ifndef HOLD_RND
#define HOLD_RND 8
#endif
}
struct Bot {
Player hp[MAXT];
Dart hd[MAXT];
Action ha[MAXT];
int me = 0, N = 0, nx = 0, ny = 0;
Config cf;
i64 T = 0, cpu0 = 0, simSteps = 0;
std::vector<i64> life;
std::vector<int> zoneDist, goalCells, dartDist;
i64 zoneFallen = -1, dartKeyX = -1, dartKeyY = -1, dartKeyF = -1;
bool dartNoSrc = true;
Map liveM;
u64 rs = 0x9E3779B97F4A7C15ULL;
i64 cum[20];
Game gw[W_N];
i64 otx[MAXP][MAX_DELAY + 2], oty[MAXP][MAX_DELAY + 2];
i64 tpx[6][MAXP][20], tpy[6][MAXP][20];
std::vector<Ph> phs;
bool duel = true;
int aggrOnly = -1;
i64 holdX = 0, holdY = 0;
i64 lastX[MAXP] = {}, lastY[MAXP] = {}, lastT[MAXP];
bool lastArmed[MAXP] = {};
int nEval = 0;
int holdLeft = 0;
i64 prx[MAXP][MAXT], pry[MAXP][MAXT];
bool prv[MAXP][MAXT] = {};
double acc[MAXP];
double ww[6];
std::vector<int> tg;
double rnd() {
rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17;
return double(rs >> 11) / double(1ULL << 53);
}
void init(const GameInfo& gi) {
me = gi.seat; N = gi.n; cf = gi.cfg;
duel = cf.mode == M_DUEL;
const Map& M = gi.M();
nx = M.nx; ny = M.ny;
life.assign(size_t(nx) * ny, 0);
for (int y = 0; y < ny; ++y)
for (int x = 0; x < nx; ++x) {
const int c = M.at(x, y);
const i64 f = cell_fall_step(gi, x, y);
life[size_t(y) * nx + x] = (c == C_PIT) ? 0 : (f < 0 ? INF_LIFE : f);
}
cum[0] = 0;
{
Dart D; D.st = D_OUT;
i64 left = cf.range;
for (int n = 1; n < 20; ++n) {
D.age = n - 1;
const i64 s = imin(dart_step_len(cf, D), left);
left -= s;
cum[n] = cum[n - 1] + s;
}
}
for (int k = 0; k < MAXP; ++k) { acc[k] = 0.35; lastT[k] = -100000; }
rs ^= u64(gi.spx[me] * 7919 + gi.spy[me] * 104729 + me * 31 + 17);
for (int i = 0; i < 8; ++i) rnd();
}
bool okCell(int x, int y, i64 t) const {
if (x < 0 || y < 0 || x >= nx || y >= ny) return false;
const int c = cell_at_step(cf, (*modelInfo).M(), x, y, t);
return c == C_FLOOR || c == C_GRASS;
}
void dij(const std::vector<int>& src, i64 t, std::vector<int>& dist) {
dist.assign(size_t(nx) * ny, -1);
typedef std::pair<int, int> PI;
std::priority_queue<PI, std::vector<PI>, std::greater<PI>> pq;
for (int s : src) { dist[size_t(s)] = 0; pq.push(PI(0, s)); }
while (!pq.empty()) {
const PI top = pq.top(); pq.pop();
const int dv = top.first, id = top.second;
if (dv != dist[size_t(id)]) continue;
const int x = id % nx, y = id / nx;
for (int dy = -1; dy <= 1; ++dy)
for (int dx = -1; dx <= 1; ++dx) {
if (!dx && !dy) continue;
const int a = x + dx, b = y + dy;
if (!okCell(a, b, t)) continue;
if (dx && dy && (!okCell(x + dx, y, t) || !okCell(x, y + dy, t))) continue;
const int nd = dv + ((dx && dy) ? 707 : 500);
const int nid = b * nx + a;
if (dist[size_t(nid)] < 0 || nd < dist[size_t(nid)]) { dist[size_t(nid)] = nd; pq.push(PI(nd, nid)); }
}
}
}
void updateZone(i64 t) {
i64 fallen, warn;
collapse_state(cf, (*modelInfo).M(), t, fallen, warn);
if (fallen == zoneFallen) return;
zoneFallen = fallen;
i64 best = -1;
for (int y = 0; y < ny; ++y)
for (int x = 0; x < nx; ++x)
if (okCell(x, y, t)) best = imax(best, life[size_t(y) * nx + x]);
goalCells.clear();
for (int y = 0; y < ny; ++y)
for (int x = 0; x < nx; ++x)
if (okCell(x, y, t) && life[size_t(y) * nx + x] == best) goalCells.push_back(y * nx + x);
dij(goalCells, t, zoneDist);
liveM = live_map(cf, (*modelInfo).M(), t);
}
void updateDartDist(const Dart& D, i64 t) {
if (D.st != D_GROUND && D.st != D_RISE) return;
if (D.x == dartKeyX && D.y == dartKeyY && zoneFallen == dartKeyF) return;
dartKeyX = D.x; dartKeyY = D.y; dartKeyF = zoneFallen;
std::vector<int> src;
const int cx = cell_index(D.x), cy = cell_index(D.y);
for (int y = cy - 2; y <= cy + 2; ++y)
for (int x = cx - 2; x <= cx + 2; ++x) {
if (!okCell(x, y, t)) continue;
if (ilen(cell_center(x) - D.x, cell_center(y) - D.y) <= cf.pick_r - 100) src.push_back(y * nx + x);
}
dartNoSrc = src.empty();
dij(src, t, dartDist);
}
Action oppPolicy(const Game& g, int k, int world) {
Action a;
const Player& P = g.p[k];
if (!P.alive || P.unknown) return a;
if (is_mate((*modelInfo), k)) world = W_CONT;
if (world == W_AGGR && aggrOnly >= 0 && k != aggrOnly) world = W_CONT;
const Player& Me = g.p[me];
const i64 dx = Me.x - P.x, dy = Me.y - P.y;
const i64 d = ilen(dx, dy);
i64 mx = 0, my = 0;
switch (world) {
case W_CONT: if (ilen(P.vx, P.vy) >= 20) { mx = P.vx; my = P.vy; } break;
case W_STOP: break;
case W_TOWARD: case W_AGGR: mx = dx; my = dy; break;
case W_AWAY: mx = -dx; my = -dy; break;
case W_LEFT: mx = -dy; my = dx; break;
case W_RIGHT: mx = dy; my = -dx; break;
default: break;
}
const Dart& D = g.d[me];
if (D.st == D_OUT && D.age >= 3) {
const i64 rx = P.x - D.x, ry = P.y - D.y;
const i64 along = (rx * D.vx + ry * D.vy) / 1000;
const i64 cross = (D.vx * ry - D.vy * rx) / 1000;
if (along > -600 && along < D.left + 900 && iabs(cross) < 1500) {
i64 sgn = cross >= 0 ? 1 : -1;
if (iabs(cross) < 250) {
const i64 lv = -D.vy * P.vx + D.vx * P.vy;
if (lv > 0) sgn = 1; else if (lv < 0) sgn = -1;
}
mx = -D.vy * sgn; my = D.vx * sgn;
}
}
if (D.st == D_OUT && D.age >= 3 && P.st == S_FREE && g.d[k].st == D_HAND) {
const i64 sl = imin(dart_step_len(cf, D), D.left);
const i64 qx = D.x + D.vx * sl / 1000, qy = D.y + D.vy * sl / 1000;
const i64 ex = qx - P.x, ey = qy - P.y;
const i64 dq = ilen(ex, ey);
const i64 cr2 = (D.vx * (P.y - D.y) - D.vy * (P.x - D.x)) / 1000;
if (dq <= cf.slash_reach - 20 && dq > 0 && iabs(cr2) < 1000) {
a.act = A_MELEE; a.ax = ex; a.ay = ey;
return a;
}
}
if (world == W_AGGR) {
const bool armed = g.d[k].st == D_HAND;
if (P.st == S_FREE) {
if (d <= 1300 && !wall_between(liveM, P.x, P.y, Me.x, Me.y)) { a.act = A_MELEE; a.ax = dx; a.ay = dy; }
else if (d <= (armed ? 4200 : 3000) && P.cd == 0 && !wall_between(liveM, P.x, P.y, Me.x, Me.y)) { a.act = A_DASH; a.ax = dx; a.ay = dy; }
} else if (P.st == S_DASH && P.timer > cf.dash_post && P.timer < cf.dash_t + cf.dash_post && d <= 2150) {
a.act = A_MELEE; a.ax = dx; a.ay = dy;
}
if (!armed && g.d[k].st == D_GROUND && d > 2500) { mx = g.d[k].x - P.x; my = g.d[k].y - P.y; }
}
if (mx || my) {
i64 ux, uy;
if (scale_to(mx, my, 1000, ux, uy)) {
const i64 sp = (P.st == S_FREE) ? cf.run_v : cf.run_v * cf.throw_move / 100;
const i64 qx = P.x + ux * sp * 2 / 1000, qy = P.y + uy * sp * 2 / 1000;
if (cell_of_point(cf, g.M(), qx, qy, g.t + 1) == C_PIT) ux = uy = 0;
mx = ux; my = uy;
}
}
a.mx = mx; a.my = my;
return a;
}
Action myAct(const Game& g, const Plan& pl, int i) {
Action a;
const Player& P = g.p[me];
if (pl.type == P_RECALL) {
if (i == 0 || P.st == S_RECALL) a.act = A_RECALL;
return a;
}
if (i == 0) {
if (pl.type == P_THROW) { a.act = A_THROW; a.ax = pl.ax; a.ay = pl.ay; }
else if (pl.type == P_MELEE) { a.act = A_MELEE; a.ax = pl.ax; a.ay = pl.ay; }
else if (pl.type == P_DASH || pl.type == P_DASHMELEE) { a.act = A_DASH; a.ax = pl.ax; a.ay = pl.ay; }
}
if (pl.type == P_DASHMELEE && i > 0 && P.st == S_DASH && P.timer > cf.dash_post && P.timer <= cf.dash_t + cf.dash_post &&
(cf.dash_t + cf.dash_post - P.timer) >= pl.n && pl.target >= 0) {
const Player& Tg = g.p[pl.target];
if (Tg.alive) {
const i64 sx = P.x + P.vx, sy = P.y + P.vy;
a.act = A_MELEE; a.ax = Tg.x - sx; a.ay = Tg.y - sy;
if (a.ax == 0 && a.ay == 0) { a.ax = P.ax; a.ay = P.ay; }
return a;
}
}
i64 mx = pl.mx, my = pl.my;
if (pl.type == P_THROW && (i == 0 || P.st == S_THROW)) mx = my = 0;
if (pl.type == P_MELEE) mx = my = 0;
if (mx || my) {
i64 ux, uy;
if (scale_to(mx, my, 1000, ux, uy)) {
const i64 sp = (P.st == S_FREE) ? cf.run_v : cf.run_v * cf.throw_move / 100;
for (int k = 1; k <= 2; ++k) {
const i64 qx = P.x + ux * sp * k / 1000, qy = P.y + uy * sp * k / 1000;
if (cell_of_point(cf, g.M(), qx, qy, g.t + k) == C_PIT) { ux = uy = 0; break; }
}
mx = ux; my = uy;
}
}
a.mx = mx; a.my = my;
return a;
}
double posval(const Game& g) {
const Player& P = g.p[me];
const Dart& D = g.d[me];
double v = 0;
const int cx = cell_index(P.x), cy = cell_index(P.y);
if (cx < 0 || cy < 0 || cx >= nx || cy >= ny) return -500;
const int c = cy * nx + cx;
i64 zd = zoneDist[size_t(c)];
if (zd < 0) {
i64 best = 1000000;
for (int gc : goalCells) best = imin(best, ilen(cell_center(gc % nx) - P.x, cell_center(gc / nx) - P.y));
zd = best * 3 / 2 + 2000;
}
const i64 lf = life[size_t(c)];
if (lf < INF_LIFE) {
const double deficit = double(zd) / double(cf.run_v) + 25.0 - double(lf - g.t);
if (deficit > 0) v -= 10.0 * deficit;
}
if (T > 100) v -= double(zd) * 0.004 * std::min(1.0, double(T - 100) / 150.0);
static const int ox[8] = {1, 1, 0, -1, -1, -1, 0, 1}, oy[8] = {0, 1, 1, 1, 0, -1, -1, -1};
for (int i = 0; i < 8; ++i)
if (cell_of_point(cf, g.M(), P.x + ox[i] * 450, P.y + oy[i] * 450, g.t + 12) == C_PIT) v -= 4;
const bool armedMe = D.st == D_HAND;
if (D.st == D_GROUND || D.st == D_RISE) {
const i64 eu = ilen(D.x - P.x, D.y - P.y);
const int pd = dartNoSrc ? -1 : dartDist[size_t(c)];
if (pd < 0) v -= 0.03 * double(eu * 3 / 2 + 3000);
else v -= 0.03 * double(pd) + 0.01 * double(eu);
if (D.st == D_RISE) v += 9.0 * double(cf.recall_pre - P.timer);
} else if (D.st == D_CALL) {
v += 9.0 * double(cf.recall_pre) - 0.03 * 3000 - 0.01 * double(ilen(D.x - P.x, D.y - P.y));
} else if (D.st != D_HAND) {
v -= 10;
}
bool nearEnemy = false;
for (int k = 0; k < N; ++k) {
if (k == me || !g.p[k].alive) continue;
if (g.p[k].unknown) {
if (!is_mate((*modelInfo), k) && T - lastT[k] < 160) {
const i64 d = ilen(lastX[k] - P.x, lastY[k] - P.y);
v -= (lastArmed[k] ? 90.0 : 30.0) * std::max(0.0, std::min(1.0, double(4200 - d) / 2500.0));
}
continue;
}
const Player& Q = g.p[k];
const i64 d = ilen(Q.x - P.x, Q.y - P.y);
if (is_mate((*modelInfo), k)) {
if (d < 1500) v -= 20.0 * double(1500 - d) / 1500.0;
continue;
}
if (d < cf.see_r) nearEnemy = true;
const bool los = !wall_between(liveM, P.x, P.y, Q.x, Q.y);
const bool armedOpp = g.d[k].st == D_HAND;
if (armedOpp) {
if (los) {
v -= (duel ? 120.0 : 150.0) * std::max(0.0, std::min(1.0, double(5600 - d) / 3200.0));
if (!armedMe) v -= 150.0 * std::max(0.0, std::min(1.0, double(6800 - d) / 3000.0));
}
if (armedMe && duel) v -= 0.004 * double(imax(0, d - 6000));
} else {
if (armedMe) {
v -= 0.012 * double(imax(0, d - 2800));
v -= 50.0 * std::max(0.0, std::min(1.0, double(1900 - d) / 900.0));
} else {
v -= 50.0 * std::max(0.0, std::min(1.0, double(2000 - d) / 1000.0));
}
}
}
if (!nearEnemy && P.expose == 0 && !dart_flying(D.st) && D.st != D_RISE && cell_of_point(cf, g.M(), P.x, P.y, g.t) == C_GRASS) v += 12;
return v;
}
void rollout(const Game& g0, const Plan& pl, int world, int H, Res& r, bool wantPos) {
Game g = g0;
Action acts[MAXP];
r = Res();
for (int i = 0; i < H; ++i) {
for (int k = 0; k < N; ++k) acts[k] = (k == me) ? myAct(g, pl, i) : oppPolicy(g, k, world);
i64 dx0[MAXP], dy0[MAXP]; int dst0[MAXP];
for (int k = 0; k < N; ++k) { dx0[k] = g.d[k].x; dy0[k] = g.d[k].y; dst0[k] = int(g.d[k].st); }
const i64 mpx = g.p[me].x, mpy = g.p[me].y;
g.over = false;
g.step(acts);
++simSteps;
if (wantPos) {
const i64 R = cf.body_r + cf.dart_r;
for (int k = 0; k < N; ++k) {
if (k == me || !dart_flying(dst0[k])) continue;
const i64 ax0 = dx0[k] - mpx, ay0 = dy0[k] - mpy, ax1 = g.d[k].x - g.p[me].x, ay1 = g.d[k].y - g.p[me].y;
if (dst0[k] == D_OUT) {
if (seg_near_origin(ax0, ay0, ax1, ay1, R + 130)) r.near3 = true;
} else {
if (seg_near_origin(ax0, ay0, ax1, ay1, R + 250)) r.near2 = true;
else if (seg_near_origin(ax0, ay0, ax1, ay1, R + 550)) r.near1 = true;
}
}
}
if (i < 26) { r.x[i] = g.p[me].x; r.y[i] = g.p[me].y; }
r.n = i + 1;
if (g.p[me].st == S_STUN) r.stunned = true;
if (pl.target >= 0 && g.p[pl.target].st == S_STUN && g.p[pl.target].kicked_by == me) r.tstun = true;
if (!g.p[me].alive) { r.dead = true; r.deadStep = i; break; }
}
if (!r.dead && g.p[me].st == S_STUN) {
for (int e = 0; e < 13 && g.p[me].alive && g.p[me].st == S_STUN; ++e) {
for (int k = 0; k < N; ++k) acts[k] = (k == me) ? Action() : oppPolicy(g, k, world);
g.over = false;
g.step(acts);
++simSteps;
}
if (!g.p[me].alive) { r.dead = true; r.deadStep = H; }
}
for (int k = 0; k < N; ++k) {
if (k == me) continue;
if (is_mate((*modelInfo), k)) {
if (g0.p[k].alive && !g.p[k].alive && g.p[k].killer == me) ++r.mateKills;
continue;
}
if (g0.p[k].alive && !g.p[k].alive && g.p[k].killer == me) {
++r.kills;
if (k == pl.target) r.tkill = true;
}
}
if (!r.dead && wantPos) r.pos = posval(g);
}
void recon(const Obs& o, int world, Game& g) {
g = Game((*modelInfo), o);
const i64 t0 = imax(0, T - cf.delay);
g.t = t0;
g.p[me] = hp[t0];
g.p[me].team = (*modelInfo).team[me];
g.p[me].px = g.p[me].x; g.p[me].py = g.p[me].y;
g.d[me] = hd[t0];
Action acts[MAXP];
if (world == W_CONT)
for (int k = 0; k < N; ++k) { otx[k][0] = g.p[k].x; oty[k][0] = g.p[k].y; }
for (i64 s = t0; s < T; ++s) {
for (int k = 0; k < N; ++k) acts[k] = (k == me) ? ha[s] : oppPolicy(g, k, world);
g.over = false;
g.step(acts);
++simSteps;
if (world == W_CONT)
for (int k = 0; k < N; ++k) { otx[k][s + 1 - t0] = g.p[k].x; oty[k][s + 1 - t0] = g.p[k].y; }
}
Player m = o.me();
m.team = (*modelInfo).team[me];
m.px = m.x; m.py = m.y;
g.p[me] = m;
g.d[me] = o.my_dart();
g.over = false;
}
void buildPhantoms(const Obs& o) {
phs.clear();
const i64 t0 = imax(0, T - cf.delay);
const Game& g = gw[W_CONT];
const Map& M = (*modelInfo).M();
for (int k = 0; k < N; ++k) {
if (k == me || is_mate((*modelInfo), k) || !o.p[k].alive || !o.p[k].vis) continue;
if (o.d[k].st != D_HAND || o.p[k].st != S_FREE) continue;
for (i64 s = t0; s <= T + 3; ++s) {
i64 rx, ry;
const i64 idx = s + 1 - t0;
if (idx <= T - t0) { rx = otx[k][idx]; ry = oty[k][idx]; }
else { rx = g.p[k].x + g.p[k].vx * (s + 1 - T); ry = g.p[k].y + g.p[k].vy * (s + 1 - T); }
const i64 u = imax(0, s - cf.delay);
const i64 pmx = hp[u].x, pmy = hp[u].y;
i64 vmx = hp[u].vx, vmy = hp[u].vy;
if (hp[u].st != S_FREE) { vmx = vmy = 0; }
const i64 dnow = ilen(pmx - rx, pmy - ry);
if (dnow > cf.see_r && hp[u].expose == 0 && !dart_flying(hd[u].st) && hd[u].st != D_RISE &&
cell_of_point(cf, M, pmx, pmy, u) == C_GRASS) continue;
for (int type = 0; type < 2; ++type) {
i64 ax = 0, ay = 0;
bool ok = false;
if (type == 0) {
for (int n = 1; n <= 12; ++n) {
const i64 j = (s + 2 + n) - u;
const i64 px = pmx + vmx * j, py = pmy + vmy * j;
if (cum[n] + 400 >= ilen(px - rx, py - ry)) { ax = px - rx; ay = py - ry; ok = true; break; }
}
} else {
ax = pmx - rx; ay = pmy - ry;
ok = (vmx || vmy) && dnow <= cf.range + 600;
}
if (!ok) continue;
i64 ux, uy;
if (!scale_to(ax, ay, 1000, ux, uy)) continue;
i64 maxd = cf.range, hx, hy;
if (seg_wall(liveM, rx, ry, rx + ux * cf.range / 1000, ry + uy * cf.range / 1000, hx, hy)) maxd = ilen(hx - rx, hy - ry);
double w = type == 0 ? 0.04 : 0.02;
if (dnow > 5000) w *= 0.6;
phs.push_back(Ph{rx, ry, ux, uy, maxd, s, w});
}
}
}
}
double phantomPen(const Res& r, i64 sx, i64 sy) {
double pen = 0;
const i64 R = cf.body_r + cf.dart_r + 30;
for (const Ph& ph : phs) {
for (int n = 1; n <= 12; ++n) {
const int i = int(ph.s + 1 + n - T);
if (i < 0) continue;
if (i >= r.n || i >= 26) break;
i64 a0 = cum[n - 1], a1 = cum[n];
if (a0 >= ph.maxd) break;
if (a1 > ph.maxd) a1 = ph.maxd;
const i64 d0x = ph.rx + ph.ux * a0 / 1000, d0y = ph.ry + ph.uy * a0 / 1000;
const i64 d1x = ph.rx + ph.ux * a1 / 1000, d1y = ph.ry + ph.uy * a1 / 1000;
const i64 c0x = i == 0 ? sx : r.x[i - 1], c0y = i == 0 ? sy : r.y[i - 1];
if (seg_near_origin(d0x - c0x, d0y - c0y, d1x - r.x[i], d1y - r.y[i], R)) { pen += ph.w; break; }
}
}
return pen * 1000.0;
}
bool workUp(i64 cap) const { return simSteps * N > cap; }
double scorePlan(const Plan& pl, const Player& M0, int H) {
Res rc, ra;
rollout(gw[W_CONT], pl, W_CONT, H, rc, true);
double s = 0;
const Game& gn = gw[W_CONT];
const double wA = duel ? 0.4 : 0.3;
for (int k : tg) {
if (ilen(gn.p[k].x - M0.x, gn.p[k].y - M0.y) > (N > 4 ? 4500 : 6500)) continue;
aggrOnly = k;
rollout(gw[W_AGGR], pl, W_AGGR, H, ra, false);
if (ra.dead) s += wA * (-1000.0 + 20.0 * ra.deadStep);
else if (ra.stunned) s -= wA * 300.0;
}
aggrOnly = -1;
if (pl.type == P_DASH && !rc.dead && (rc.near1 || rc.near2)) s -= 200;
if (pl.type == P_DASH && !rc.dead && rc.n > 6) {
for (int k : tg) {
if (gn.d[k].st != D_HAND) continue;
const i64 d = ilen(gn.p[k].x - rc.x[5], gn.p[k].y - rc.y[5]);
if (d < 3900 && !wall_between(liveM, gn.p[k].x, gn.p[k].y, rc.x[5], rc.y[5])) s -= 250;
}
}
if (rc.dead) s += 0.6 * (-1000.0 + 5.0 * rc.deadStep);
else {
s += rc.pos;
if (rc.near2) s -= 260; else if (rc.near1) s -= 100;
if (rc.near3) s -= 80;
}
s += 300.0 * rc.kills;
s -= phantomPen(rc, M0.x, M0.y);
return s;
}
Action decide(const Obs& o) {
cpu0 = thread_cpu_100ns();
simSteps = 0;
T = o.t;
Action out;
if (T >= MAXT - 2) return out;
hp[T] = o.me(); hd[T] = o.my_dart(); ha[T] = out;
const Player M0 = o.me();
const Dart D0 = o.my_dart();
if (!M0.alive) return out;
{
const i64 tt = T - cf.delay;
if (tt >= 0)
for (int k = 0; k < N; ++k) {
if (k == me || !o.p[k].alive || !o.p[k].vis || !prv[k][tt]) continue;
const i64 err = ilen(o.p[k].x - prx[k][tt], o.p[k].y - pry[k][tt]);
acc[k] = 0.92 * acc[k] + 0.08 * (err < 650 ? 1.0 : 0.0);
}
}
for (int k = 0; k < N; ++k)
if (k != me && o.p[k].alive && o.p[k].vis) { lastX[k] = o.p[k].x; lastY[k] = o.p[k].y; lastT[k] = T; }
for (int k = 0; k < N; ++k) lastArmed[k] = o.d[k].st == D_HAND;
nEval = 0;
updateZone(T);
updateDartDist(D0, T);
const bool freeSt = M0.st == S_FREE;
const bool dashMove = M0.st == S_DASH && M0.timer > cf.dash_post && M0.timer <= cf.dash_t + cf.dash_post;
const bool canMove = freeSt || M0.st == S_THROW || M0.st == S_THROWN || M0.st == S_RECALL;
if (!canMove && !dashMove) return out;
const bool attackPhase = freeSt || dashMove;
const int nW = attackPhase ? 6 : 1;
for (int w = 0; w < nW; ++w) recon(o, w, gw[w]);
gw[W_AGGR] = gw[W_CONT];
const Game& g0 = gw[W_CONT];
tg.clear();
for (int k = 0; k < N; ++k)
if (k != me && !is_mate((*modelInfo), k) && g0.p[k].alive && !g0.p[k].unknown) tg.push_back(k);
const bool armed = D0.st == D_HAND;
if (attackPhase && !tg.empty()) {
for (int w = 0; w < 6; ++w) {
Game g = gw[w];
Action acts[MAXP];
for (int k : tg) { tpx[w][k][0] = g.p[k].x; tpy[w][k][0] = g.p[k].y; }
for (int j = 1; j <= 15; ++j) {
for (int k = 0; k < N; ++k) acts[k] = (k == me) ? Action() : oppPolicy(g, k, w);
g.over = false;
g.step(acts);
++simSteps;
for (int k : tg) { tpx[w][k][j] = g.p[k].x; tpy[w][k][j] = g.p[k].y; }
}
}
for (int k : tg)
if (T + 6 < MAXT && o.p[k].st == S_FREE) { prx[k][T + 6] = tpx[W_CONT][k][6]; pry[k][T + 6] = tpy[W_CONT][k][6]; prv[k][T + 6] = true; }
auto setW = [&](int k) {
const double wc = std::max(0.15, std::min(0.75, acc[k]));
ww[0] = wc;
for (int w = 1; w < 6; ++w) ww[w] = (1.0 - wc) / 5.0;
};
{
i64 sx = M0.x, sy = M0.y;
if (dashMove) { sx += M0.vx; sy += M0.vy; }
double bestCov = 0; Plan bestPl;
for (int k : tg) {
const i64 ex = tpx[W_CONT][k][2] - sx, ey = tpy[W_CONT][k][2] - sy;
if (ilen(ex, ey) > 1900) continue;
Plan pl; pl.type = P_MELEE; pl.ax = ex; pl.ay = ey; pl.target = k;
if (ex == 0 && ey == 0) { pl.ax = 1000; }
setW(k);
double cov = 0, dead = 0, covKill = 0;
for (int w = 0; w < 6; ++w) {
Res r;
rollout(gw[w], pl, w, armed ? 3 : 15, r, false);
if (armed ? r.tkill : (r.tstun || r.tkill)) cov += ww[w];
if (r.tkill) covKill += ww[w];
if (r.dead) dead += ww[w];
}
cov -= dead * 0.5;
if (!armed) {
if (covKill >= 0.3) cov = 1.0 + covKill;
else if (!(duel && !dashMove && cov >= 0.62)) cov = 0;
}
if (cov > bestCov) { bestCov = cov; bestPl = pl; }
}
const double thr = dashMove ? (armed ? 0.45 : 0.62) : 0.5;
if (bestCov >= thr) {
out = myAct(g0, bestPl, 0);
ha[T] = out;
return out;
}
}
if (dashMove) { ha[T] = out; return out; }
if (armed) {
bool allUnarmed = true;
for (int k : tg) if (g0.d[k].st == D_HAND) allUnarmed = false;
double bestCov = 0; Plan bestPl;
for (int k : tg) {
if (workUp(7000)) break;
i64 aimx[3], aimy[3]; int na = 0, nhit[3] = {0, 0, 0};
setW(k);
for (int wi = 0; wi < 2; ++wi) {
const int w = wi == 0 ? W_CONT : W_STOP;
for (int n = 1; n <= 12; ++n) {
const i64 px = tpx[w][k][n + 2], py = tpy[w][k][n + 2];
if (cum[n] + 400 >= ilen(px - M0.x, py - M0.y)) {
i64 ux, uy;
if (scale_to(px - M0.x, py - M0.y, 1000, ux, uy) && !wall_between(liveM, M0.x, M0.y, px, py)) {
aimx[na] = ux; aimy[na] = uy; nhit[na] = n; ++na;
}
break;
}
}
}
if (na == 2) {
if (iabs(aimx[0] - aimx[1]) + iabs(aimy[0] - aimy[1]) < 40) na = 1;
else { aimx[2] = aimx[0] + aimx[1]; aimy[2] = aimy[0] + aimy[1]; nhit[2] = std::max(nhit[0], nhit[1]); na = 3; }
}
for (int ai = 0; ai < na; ++ai) {
Plan pl; pl.type = P_THROW; pl.ax = aimx[ai]; pl.ay = aimy[ai]; pl.target = k;
const int H = std::min(18, nhit[ai] + 5);
double cov = 0; bool deadC = false;
for (int w = 0; w < 6; ++w) {
Res r;
rollout(gw[w], pl, w, H, r, false);
if (r.kills > 0) cov += ww[w] * (r.tkill ? 1.0 : 0.8);
if (r.mateKills > 0) cov -= 1.0;
if (r.dead && w == W_CONT) deadC = true;
}
if (deadC) cov -= 0.35;
if (cov > bestCov) { bestCov = cov; bestPl = pl; }
}
}
const double thr = allUnarmed ? 0.33 : 0.45;
if (bestCov >= thr) {
out = myAct(g0, bestPl, 0);
ha[T] = out;
return out;
}
}
if (armed && M0.cd == 0 && !workUp(7500)) {
double bestCov = 0; Plan bestPl;
for (int k : tg) {
setW(k);
for (int n = 1; n <= 2; ++n) {
const int jj = 4 + n;
const i64 ex = tpx[W_CONT][k][jj] - M0.x, ey = tpy[W_CONT][k][jj] - M0.y;
const i64 dd = ilen(ex, ey);
if (n == 1 && (dd < 1300 || dd > 2700)) continue;
if (n == 2 && (dd <= 2700 || dd > 3400)) continue;
Plan pl; pl.type = P_DASHMELEE; pl.ax = ex; pl.ay = ey; pl.n = n; pl.target = k;
double cov = 0; bool bad = false;
for (int w = 0; w < 6; ++w) {
Res r;
rollout(gw[w], pl, w, 5 + n, r, false);
if (r.dead) { if (w == W_CONT) bad = true; continue; }
if (r.tkill) cov += ww[w];
}
if (bad) continue;
if (cov > bestCov) { bestCov = cov; bestPl = pl; }
}
}
if (bestCov >= 0.62) {
out = myAct(g0, bestPl, 0);
ha[T] = out;
return out;
}
}
}
buildPhantoms(o);
const int H = N > 4 ? 10 : 14;
double bestS = -1e18; Plan bestPl;
const i64 vl = ilen(M0.vx, M0.vy);
bool threat = false;
for (int k : tg) {
if (g0.d[k].st != D_HAND) continue;
if (ilen(g0.p[k].x - M0.x, g0.p[k].y - M0.y) < 7500 && !wall_between(liveM, g0.p[k].x, g0.p[k].y, M0.x, M0.y)) threat = true;
}
for (int k = 0; k < N; ++k) {
if (k == me || is_mate((*modelInfo), k) || !o.p[k].alive || o.p[k].vis) continue;
if (lastArmed[k] && T - lastT[k] < 240 && ilen(lastX[k] - M0.x, lastY[k] - M0.y) < 7000) threat = true;
}
if (!threat) holdLeft = 0;
const bool haveHold = threat && (holdX || holdY);
auto consider = [&](const Plan& pl, double bonus) {
if (++nEval > 13 && workUp(9500)) return;
double s = scorePlan(pl, M0, H) + bonus + rnd() * 3.0;
if (threat && pl.type == P_MOVE) {
if (!pl.mx && !pl.my) s -= HOLD_B * 0.7;
else if (haveHold) {
const double c = double(pl.mx * holdX + pl.my * holdY) / 1.0e6;
if (holdLeft > 0) s += HOLD_B * std::max(0.0, c);
else s -= HOLD_B * std::max(0.0, (c - 0.3) / 0.7);
}
}
if (pl.type == P_MOVE && vl >= 20 && (pl.mx || pl.my)) {
const double c = double(pl.mx * M0.vx + pl.my * M0.vy) / (1000.0 * double(vl));
s -= 5.0 * (1.0 - c);
}
if (s > bestS) { bestS = s; bestPl = pl; }
};
static const int DX[12] = {1000, 866, 500, 0, -500, -866, -1000, -866, -500, 0, 500, 866};
static const int DY[12] = {0, 500, 866, 1000, 866, 500, 0, -500, -866, -1000, -866, -500};
{ Plan pl; consider(pl, 0); }
for (int i = 0; i < 12; ++i) { Plan pl; pl.mx = DX[i]; pl.my = DY[i]; consider(pl, 0); }
if (M0.st == S_RECALL) { Plan pl; pl.type = P_RECALL; consider(pl, 0); }
if (freeSt) {
if (cf.recall && D0.st == D_GROUND) {
const int cx = cell_index(M0.x), cy = cell_index(M0.y);
int pd = -1;
if (!dartNoSrc && cx >= 0 && cy >= 0 && cx < nx && cy < ny) pd = dartDist[size_t(cy) * nx + cx];
bool allow = pd < 0 || pd > 5500;
for (int k : tg)
if (g0.d[k].st == D_HAND && ilen(g0.p[k].x - D0.x, g0.p[k].y - D0.y) < 5000) allow = true;
if (allow) { Plan pl; pl.type = P_RECALL; consider(pl, 0); }
}
if (armed) {
for (int k : tg) {
const Dart& E = g0.d[k];
if (!dart_flying(E.st)) continue;
i64 qx = E.x, qy = E.y;
if (E.st == D_OUT) {
const i64 sl = imin(dart_step_len(cf, E), E.left);
qx += E.vx * sl / 1000; qy += E.vy * sl / 1000;
} else { qx += E.vx; qy += E.vy; }
const i64 dd = ilen(qx - M0.x, qy - M0.y);
if (dd > 1500 || dd < 300) continue;
Plan pl; pl.type = P_MELEE; pl.ax = qx - M0.x; pl.ay = qy - M0.y;
consider(pl, -5);
}
}
if (M0.cd == 0 && !workUp(8000)) {
for (int i = 0; i < 12; i += (N > 4 ? 3 : 1)) {
if (i % 3 == 1 && N > 2) continue;
Plan pl; pl.type = P_DASH; pl.ax = DX[i]; pl.ay = DY[i]; pl.mx = DX[i]; pl.my = DY[i];
consider(pl, -40);
if (workUp(8500)) break;
}
}
}
if (threat && bestPl.type == P_MOVE && (bestPl.mx || bestPl.my)) {
const double c = (holdX || holdY) ? double(bestPl.mx * holdX + bestPl.my * holdY) / 1.0e6 : -1.0;
if (holdLeft <= 0 || c < 0.7) {
holdX = bestPl.mx; holdY = bestPl.my;
holdLeft = HOLD_MIN + int(rnd() * HOLD_RND);
} else {
--holdLeft;
}
} else {
holdLeft = 0; holdX = holdY = 0;
}
out = myAct(g0, bestPl, 0);
ha[T] = out;
return out;
}
};
}
// MIT boomerang/bots/glm-5.3/player.cpp
namespace Greedy {
const GameInfo* modelInfo=nullptr;
using namespace dart;
struct Bot {
static const int HN = 950;
struct HRec {
Player me;
Dart md;
Action act;
bool valid = false;
};
HRec hist[HN];
std::vector<int> safe_dist;
std::vector<unsigned char> walk0;
std::vector<i64> flight_cum;
std::vector<int> dmap[8];
int dmap_n = 0;
i64 safe_cx = 0, safe_cy = 0;
i64 cpu0 = 0;
i64 lastx[8] = {}, lasty[8] = {}, lastt[8] = {};
bool ever_seen[8] = {};
int softn = 0;
i64 softx[8] = {}, softy[8] = {};
struct Cand {
Action a0;
i64 mdx = 0, mdy = 0;
bool engage = false;
int horizon = 14;
};
void init(const GameInfo& gi) {
const Map& M = gi.M();
const int n = M.nx * M.ny;
walk0.assign(n, 0);
for (int i = 0; i < n; ++i) walk0[i] = (M.c[i] == C_FLOOR || M.c[i] == C_GRASS) ? 1 : 0;
safe_dist.assign(n, -1);
std::vector<std::pair<int, int>> heap;
auto push = [&](int d, int i) {
heap.push_back({d, i});
std::push_heap(heap.begin(), heap.end(), std::greater<std::pair<int, int>>());
};
auto pop = [&]() {
const std::pair<int, int> p = heap.front();
std::pop_heap(heap.begin(), heap.end(), std::greater<std::pair<int, int>>());
heap.pop_back();
return p;
};
for (int i = 0; i < n; ++i)
if (M.w[i] < 0 && walk0[i]) {
safe_dist[i] = 0;
push(0, i);
}
if (heap.empty()) {
int lw = -1;
for (int i = 0; i < n; ++i)
if (M.w[i] >= 0) lw = std::max(lw, (int)M.w[i]);
for (int i = 0; i < n; ++i)
if (M.w[i] == lw && walk0[i]) {
safe_dist[i] = 0;
push(0, i);
}
}
while (!heap.empty()) {
const std::pair<int, int> t = pop();
if (safe_dist[t.second] != t.first) continue;
const int x = t.second % M.nx, y = t.second / M.nx;
for (int dy = -1; dy <= 1; ++dy)
for (int dx = -1; dx <= 1; ++dx) {
if (!dx && !dy) continue;
const int a = x + dx, b = y + dy;
if (a < 0 || b < 0 || a >= M.nx || b >= M.ny) continue;
const int j = b * M.nx + a;
if (!walk0[j]) continue;
if (dx && dy && (!walk0[y * M.nx + a] || !walk0[b * M.nx + x])) continue;
const int nd = t.first + ((dx && dy) ? 14 : 10);
if (safe_dist[j] < 0 || nd < safe_dist[j]) {
safe_dist[j] = nd;
push(nd, j);
}
}
}
i64 sx = 0, sy = 0, cnt = 0;
for (int y = 0; y < M.ny; ++y)
for (int x = 0; x < M.nx; ++x)
if (safe_dist[y * M.nx + x] == 0) {
sx += cell_center(x);
sy += cell_center(y);
++cnt;
}
if (cnt) {
safe_cx = sx / cnt;
safe_cy = sy / cnt;
}
flight_cum.clear();
flight_cum.push_back(0);
i64 acc = 0;
for (int s = 1; s <= 60; ++s) {
acc += imax(gi.cfg.dart_vmin, gi.cfg.dart_v - (s - 1) * gi.cfg.dart_dec);
flight_cum.push_back(acc);
}
}
static bool dash_moving_st(const Config& cf, const Player& P) {
return P.st == S_DASH && P.timer > cf.dash_post && P.timer <= cf.dash_t + cf.dash_post;
}
static void predict_pos(const Config& cf, const Player& E, i64 steps, i64& px, i64& py) {
px = E.x;
py = E.y;
if (E.st == S_DASH && dash_moving_st(cf, E)) {
const i64 move_left = E.timer - cf.dash_post;
const i64 m = imin(steps, move_left);
px += rdiv(E.ax * cf.dash_v, 1000) * m;
py += rdiv(E.ay * cf.dash_v, 1000) * m;
return;
}
if (E.st == S_SLASH || E.st == S_SLASHED || E.st == S_KICK || E.st == S_KICKED || E.st == S_STUN || E.st == S_RECALL) return;
const i64 pct = (E.st == S_THROW || E.st == S_THROWN) ? cf.throw_move : 100;
const i64 sp = rdiv(cf.run_v * pct, 100);
if (ilen(E.vx, E.vy) > 20) {
i64 ux, uy;
if (scale_to(E.vx, E.vy, sp, ux, uy)) {
px += ux * steps;
py += uy * steps;
}
}
}
static void dir16(int i, i64& dx, i64& dy) {
const i64 a = (((i % 16) + 16) % 16) * 2250;
dx = Game::isin_raw(a + 9000);
dy = Game::isin_raw(a);
}
static void rotv(i64 x, i64 y, i64 delta, i64& ox, i64& oy) {
const i64 c = Game::isin_raw(delta + 9000), s = Game::isin_raw(delta);
ox = rdiv(x * c + y * s, 1000);
oy = rdiv(-x * s + y * c, 1000);
}
static i64 seg_point_dist(i64 x0, i64 y0, i64 x1, i64 y1, i64 px, i64 py) {
const i64 dx = x1 - x0, dy = y1 - y0;
const i64 dd = dx * dx + dy * dy;
if (dd == 0) return ilen(px - x0, py - y0);
i64 t = (px - x0) * dx + (py - y0) * dy;
t = iclamp(t, 0, dd);
const i64 qx = x0 + rdiv(dx * t, dd), qy = y0 + rdiv(dy * t, dd);
return ilen(px - qx, py - qy);
}
bool time_up(i64 budget) const {
const i64 now = thread_cpu_100ns();
if (cpu0 < 0 || now < 0) return false;
return now - cpu0 >= budget;
}
void record(const Obs& o, const Action& a) {
const int t = (int)o.t;
if (t >= 0 && t < HN) {
hist[t].me = o.me();
hist[t].md = o.my_dart();
hist[t].act = a;
hist[t].valid = true;
}
}
bool enemy_throws = true;
i64 phantom_lead = 1;
Action enemy_act(Game& g, int k, int seat, bool dodge, const Player* delayed_me) const {
Action a;
const Player& P = g.p[k];
if (!P.alive || P.unknown) return a;
if (P.st == S_RECALL) return a;
if (dodge) {
const Dart& D = g.d[seat];
if (dart_flying(D.st)) {
const i64 dx = P.x - D.x, dy = P.y - D.y;
const i64 d = ilen(dx, dy);
i64 dvx = D.vx, dvy = D.vy;
if (D.st != D_OUT) {
dvx = g.p[seat].x - D.x;
dvy = g.p[seat].y - D.y;
}
const i64 dl = ilen(dvx, dvy);
if (dl > 0 && d > 1800 && d < 2800 && (dx * dvx + dy * dvy) > 0 && D.age >= g.cf.delay + 1) {
const i64 cross = dx * dvy - dy * dvx;
if (iabs(cross) <= 1300 * dl) {
const i64 px = -dvy * 1000 / dl, py = dvx * 1000 / dl;
const i64 side = (P.vx * px + P.vy * py) >= 0 ? 1 : -1;
a.mx = px * side;
a.my = py * side;
return a;
}
}
}
}
if (P.st == S_FREE && delayed_me) {
const Player& T = *delayed_me;
const i64 ddx = T.x - P.x, ddy = T.y - P.y;
const i64 dd = ilen(ddx, ddy);
const i64 reach = (g.d[k].st == D_HAND) ? g.cf.slash_reach : g.cf.kick_reach;
if (dd < reach - 100 && !wall_between(g.LM(), P.x, P.y, T.x, T.y)) {
a.act = A_MELEE;
a.ax = ddx;
a.ay = ddy;
a.mx = a.my = 0;
return a;
}
}
if (enemy_throws && P.st == S_FREE && g.d[k].st == D_HAND && delayed_me) {            const Player& T = *delayed_me;
const i64 ddx = T.x - P.x, ddy = T.y - P.y;
const i64 dd = ilen(ddx, ddy);
if (dd < 5200 && !wall_between(g.LM(), P.x, P.y, T.x, T.y)) {
i64 fl = 2;
for (int s = 1; s < (int)flight_cum.size(); ++s)
if (flight_cum[s] >= dd) {
fl = s + 1;
break;
}
a.act = A_THROW;
a.ax = T.x + T.vx * fl * phantom_lead - P.x;
a.ay = T.y + T.vy * fl * phantom_lead - P.y;
return a;
}
}
const i64 vx = P.vx, vy = P.vy;
if (!vx && !vy) return a;
const Map& m = g.LM();
auto ok_dir = [&](i64 dx, i64 dy) {
if (!dx && !dy) return false;
for (int s = 1; s <= 3; ++s) {
const i64 nx = P.x + dx * s, ny = P.y + dy * s;
const int c = cell_of_point(g.cf, m, nx, ny, g.t);
if (c != C_FLOOR && c != C_GRASS) return false;
}
return true;
};
if (ok_dir(vx, vy)) {
a.mx = vx * 4;
a.my = vy * 4;
return a;
}
static const i64 COS45 = 707;
const i64 rots[4][4] = {{COS45, -COS45, COS45, COS45}, {-COS45, COS45, -COS45, COS45}, {0, -1000, 1000, 0}, {0, 1000, -1000, 0}};
for (int r = 0; r < 4; ++r) {
const i64 dx = rdiv(vx * rots[r][0] + vy * rots[r][1], 1000);
const i64 dy = rdiv(vx * rots[r][2] + vy * rots[r][3], 1000);
if (ok_dir(dx, dy)) {
a.mx = dx * 4;
a.my = dy * 4;
return a;
}
}
return a;
}
i64 pos_score(Game& g, int seat, i64 t_eval, const Player* delayed_me) {
const GameInfo& gi = (*modelInfo);
const Config& cf = gi.cfg;
const Map& M = gi.M();
const Player& me = g.p[seat];
const Dart& md = g.d[seat];
i64 sc = 0;
const bool i_armed = (md.st == D_HAND);
const bool ffa = (cf.mode == M_FFA);
const int mycx = cell_index(me.x), mycy = cell_index(me.y);
int n_threat = 0;
if (ffa) {
for (int k = 0; k < g.n; ++k) {
if (k == seat || is_mate(gi, k)) continue;
const Player& E = g.p[k];
if (!E.alive || E.unknown || E.st != S_FREE || g.d[k].st != D_HAND) continue;
const i64 d = ilen(E.x - me.x, E.y - me.y);
if (d <= 6000 && !wall_between(g.LM(), me.x, me.y, E.x, E.y)) ++n_threat;
}
}
i64 nearest = -1;
for (int k = 0; k < g.n; ++k) {
if (k == seat || is_mate(gi, k)) continue;
const Player& E = g.p[k];
if (!E.alive || E.unknown) continue;
const i64 d = ilen(E.x - me.x, E.y - me.y);
if (nearest < 0 || d < nearest) nearest = d;
const bool e_armed = (g.d[k].st == D_HAND);
const bool e_free = (E.st == S_FREE);
i64 ideal;
const i64 early = (ffa && t_eval < 60) ? 1500 : 0;
if (i_armed && !(e_free && e_armed))
ideal = ffa ? (n_threat >= 2 ? 5200 : 3400) : 2500;
else if (i_armed)
ideal = ffa ? (n_threat >= 2 ? 6800 : 5200) : 4600;
else if (e_free && e_armed)
ideal = ffa ? (n_threat >= 2 ? 8200 : 7400) : 6800;
else
ideal = ffa ? (n_threat >= 2 ? 5600 : 4200) : 3000;
ideal += early;
i64 gd = -1;
if (dmap_n > k && !dmap[k].empty() && M.inside(mycx, mycy)) {
const int dv = dmap[k][mycy * M.nx + mycx];
if (dv >= 0) gd = i64(dv) * 50;
}
if (gd < 0) gd = d;
sc -= iabs(gd - ideal) / 2;
sc -= iabs(d - ideal) / 2;
if (e_free && e_armed && d < 5600 && !wall_between(g.LM(), me.x, me.y, E.x, E.y)) {
const i64 w = ffa ? 1 : 2;
sc -= (5600 - d) * w / 2;
}
if (E.st == S_STUN) sc += 1200;
}
for (int k = 0; k < g.n; ++k) {
if (k == seat || !is_mate(gi, k)) continue;
const Player& E = g.p[k];
if (!E.alive || E.unknown) continue;
const i64 d = ilen(E.x - me.x, E.y - me.y);
if (d < 1400) sc -= (1400 - d) * 2;
}
if (nearest < 0) {
sc -= ilen(safe_cx - me.x, safe_cy - me.y) / 3;
} else if (nearest > 3200 && cell_of_point(cf, M, me.x, me.y, t_eval) == C_GRASS) {
sc += 60;
}
for (int i = 0; i < softn; ++i) {
const i64 d = ilen(softx[i] - me.x, softy[i] - me.y);
sc -= iabs(d - 5200) / 2;
}
if (delayed_me) {
for (int k = 0; k < g.n; ++k) {
if (k == seat || is_mate(gi, k)) continue;
const Player& E = g.p[k];
if (!E.alive || E.unknown || E.st != S_FREE || g.d[k].st != D_HAND) continue;
const i64 d = ilen(E.x - me.x, E.y - me.y);
if (d > 5600 || wall_between(g.LM(), me.x, me.y, E.x, E.y)) continue;
const i64 dd = ilen(me.x - delayed_me->x, me.y - delayed_me->y);
if (dd < 1400) sc -= (1400 - dd);
}
}
if (md.st == D_GROUND)
sc -= ilen(md.x - me.x, md.y - me.y) / 2;
else if (md.st == D_HAND)
sc += 1500;
if (M.inside(mycx, mycy)) {
const i64 sd = safe_dist[mycy * M.nx + mycx];
if (sd >= 0) sc -= sd;
const i64 cs = cf.cstart();
if (t_eval > cs - 110) {
if (sd >= 0) {
i64 ramp = (t_eval - (cs - 110)) / 2;
if (ramp > 100) ramp = 100;
sc -= sd * ramp;
}
const i64 fs = cell_fall_step(gi, mycx, mycy);
if (fs >= 0 && t_eval >= fs - 45) sc -= (45 - imax(0, fs - t_eval)) * 260;
}
} else {
sc -= 12000;
}
return sc;
}
i64 rollout(const Game& g0, const Game& g1, const Cand& c, int seat, int t_now) {
phantom_lead = 0;
const i64 s0 = rollout_mode(g0, c, seat, t_now);
phantom_lead = 1;
const i64 s1 = rollout_mode(g1, c, seat, t_now);
return s0 < s1 ? s0 : s1;
}
i64 rollout_mode(Game g, const Cand& c, int seat, int t_now) {
const GameInfo& gi = (*modelInfo);
const Config& cf = gi.cfg;
Action acts[MAXP];
i64 sc = 0;
Player snaps[40];
for (int s = 0; s < c.horizon && s < 40; ++s) {
Action mine;
if (s == 0) {
mine = c.a0;
} else {
mine.mx = c.mdx;
mine.my = c.mdy;
if (c.engage) {
const Player& me = g.p[seat];
if (me.st == S_DASH && dash_moving_st(g.cf, me)) {
i64 bd = 1 << 30;
int bk = -1;
for (int k = 0; k < g.n; ++k) {
if (k == seat || is_mate(gi, k) || !g.p[k].alive || g.p[k].unknown) continue;
const i64 d = ilen(g.p[k].x - me.x, g.p[k].y - me.y);
if (d < bd) {
bd = d;
bk = k;
}
}
if (bk >= 0 && bd <= 2500 && !wall_between(g.LM(), me.x, me.y, g.p[bk].x, g.p[bk].y)) {
mine.act = A_MELEE;
mine.ax = g.p[bk].x - me.x;
mine.ay = g.p[bk].y - me.y;
mine.mx = mine.my = 0;
}
}
}
}
const Player* delayed = nullptr;
if (s < 4) {
const int idx = t_now + s - (int)cf.delay;
if (idx >= 0 && idx < HN && hist[idx].valid) delayed = &hist[idx].me;
} else if (s - 4 < 40) {
delayed = &snaps[s - 4];
}
for (int k = 0; k < g.n; ++k) acts[k] = (k == seat) ? mine : enemy_act(g, k, seat, true, delayed);
if (s < 40) snaps[s] = g.p[seat];
bool was[MAXP];
for (int k = 0; k < g.n; ++k) was[k] = g.p[k].alive != 0;
g.step(acts);
if (!g.p[seat].alive) return -100000 + s * 200;
{
const Player& menow = g.p[seat];
bool threatened = false;
for (int k = 0; k < g.n; ++k) {
if (k == seat || is_mate(gi, k)) continue;
const Player& E = g.p[k];
if (!E.alive || E.unknown || E.st != S_FREE || g.d[k].st != D_HAND) continue;
const i64 d = ilen(E.x - menow.x, E.y - menow.y);
if (d <= 5600 && !wall_between(g.LM(), menow.x, menow.y, E.x, E.y)) {
threatened = true;
break;
}
}
if (threatened) {
if (ilen(menow.vx, menow.vy) < 120) sc -= 400;
const Player* dm = nullptr;
if (s >= 4)
dm = &snaps[s - 4];
else {
const int idx = t_now + s - (int)cf.delay;
if (idx >= 0 && idx < HN && hist[idx].valid) dm = &hist[idx].me;
}
if (dm) {
const i64 dd = ilen(menow.x - dm->x, menow.y - dm->y);
if (dd < 1200) sc -= (1200 - dd) * 3 / 4;
}
}
}
for (int k = 0; k < g.n; ++k) {
if (!was[k] || g.p[k].alive || k == seat) continue;
if (is_mate(gi, k)) {
sc -= 30000;
continue;
}
if (g.p[k].killer == seat) {
sc += 55000;
} else {
sc += 3000;
}
}
if (g.over) break;
}
const Player* dme = (c.horizon >= 4 && c.horizon - 4 < 40) ? &snaps[c.horizon - 4] : nullptr;
sc += pos_score(g, seat, t_now + c.horizon, dme);
return sc;
}
Action decide(const Obs& o) {
cpu0 = thread_cpu_100ns();
const GameInfo& gi = (*modelInfo);
const Config& cf = gi.cfg;
const int seat = gi.seat;
const int t = (int)o.t;
Action ret;
const Player& me = o.me();
if (!me.alive) {
record(o, ret);
return ret;
}
for (int k = 0; k < o.n; ++k) {
if (k == seat || is_mate(gi, k)) continue;
if (o.p[k].alive && o.p[k].vis) {
lastx[k] = o.p[k].x;
lasty[k] = o.p[k].y;
lastt[k] = t;
ever_seen[k] = true;
}
}
softn = 0;
for (int k = 0; k < o.n; ++k) {
if (k == seat || is_mate(gi, k) || !ever_seen[k]) continue;
if (o.p[k].alive && !o.p[k].vis && t - lastt[k] <= 150) {
softx[softn] = lastx[k];
softy[softn] = lasty[k];
++softn;
}
}
auto reconstruct = [&](Game g, i64 lead_mode) {
phantom_lead = lead_mode;
const int bt2 = (int)imax(0, (i64)t - cf.delay);
if (bt2 < t && hist[bt2].valid) {
g.p[seat] = hist[bt2].me;
g.d[seat] = hist[bt2].md;
g.p[seat].px = g.p[seat].x;
g.p[seat].py = g.p[seat].y;
g.p[seat].unknown = 0;
g.t = bt2;
for (int i = bt2; i < t; ++i) {
Action acts[MAXP];
const Player* delayed = nullptr;
const int idx = i - (int)cf.delay;
if (idx >= 0 && idx < HN && hist[idx].valid) delayed = &hist[idx].me;
for (int k = 0; k < g.n; ++k) acts[k] = (k == seat) ? hist[i].act : enemy_act(g, k, seat, true, delayed);
g.step(acts);
g.over = false;
}
}
return g;
};
Game g0 = reconstruct(Game(gi, o), 0);
Game g = reconstruct(Game(gi, o), 1);
phantom_lead = 1;
const Player& mest = g.p[seat];
const Dart& mdst = g.d[seat];
dmap_n = g.n;
for (int k = 0; k < g.n; ++k) {
if (k == seat || is_mate(gi, k) || !g.p[k].alive || g.p[k].unknown) {
dmap[k].clear();
continue;
}
dmap[k] = grid_dist(gi, cell_index(g.p[k].x), cell_index(g.p[k].y), t);
}
if (me.st == S_SLASH || me.st == S_SLASHED || me.st == S_KICK || me.st == S_KICKED || me.st == S_STUN) {
record(o, ret);
return ret;
}
if (me.st == S_DASH) {
const bool moving = dash_moving_st(cf, me);
if (moving && cf.dash_slash) {
i64 bd = 1 << 30;
int bk = -1;
for (int k = 0; k < g.n; ++k) {
if (k == seat || is_mate(gi, k) || !g.p[k].alive || g.p[k].unknown) continue;
const i64 d = ilen(g.p[k].x - me.x, g.p[k].y - me.y);
if (d < bd) {
bd = d;
bk = k;
}
}
if (bk >= 0 && bd <= 2400 && !wall_between(g.LM(), me.x, me.y, g.p[bk].x, g.p[bk].y)) {
ret.act = A_MELEE;
ret.ax = g.p[bk].x - me.x;
ret.ay = g.p[bk].y - me.y;
}
}
record(o, ret);
return ret;
}
int eidx[8], ne = 0;
i64 ed[8];
for (int k = 0; k < g.n; ++k) {
if (k == seat || is_mate(gi, k) || !g.p[k].alive || g.p[k].unknown) continue;
eidx[ne] = k;
ed[ne] = ilen(g.p[k].x - mest.x, g.p[k].y - mest.y);
++ne;
}
for (int i = 1; i < ne; ++i)
for (int j = i; j > 0 && ed[j] < ed[j - 1]; --j) {
std::swap(ed[j], ed[j - 1]);
std::swap(eidx[j], eidx[j - 1]);
}
const bool free_now = (me.st == S_FREE);
const bool heavy = (o.n >= 6);
std::vector<Cand> cands;
if (free_now && ne > 0 && ed[0] < 2000) {
const Player& E = g.p[eidx[0]];
i64 tx, ty;
predict_pos(cf, E, 2, tx, ty);
bool mate_in_cone = false;
for (int m = 0; m < g.n; ++m) {
if (m == seat || !is_mate(gi, m) || !g.p[m].alive || g.p[m].unknown) continue;
const i64 dxm = g.p[m].x - me.x, dym = g.p[m].y - me.y;
const i64 dm = ilen(dxm, dym);
if (dm > cf.slash_reach) continue;
if ((dxm * (tx - me.x) + dym * (ty - me.y)) * 1000 < 0) continue;
mate_in_cone = true;
}
if (!mate_in_cone) {
const int nvar = (mdst.st == D_HAND) ? 1 : 5;
for (int vi = 0; vi < nvar; ++vi) {
Cand c;
c.a0.act = A_MELEE;
i64 ax = tx - me.x, ay = ty - me.y;
if (vi > 0) {
const i64 delta = (vi % 2 ? 1 : -1) * 3500 * ((vi + 1) / 2);
rotv(ax, ay, delta, ax, ay);
}
c.a0.ax = ax;
c.a0.ay = ay;
c.horizon = 16;
cands.push_back(c);
}
}
}
if (free_now && mdst.st == D_HAND) {
int done = 0;
const int cap = heavy ? 5 : 9;
for (int ei = 0; ei < imin(ne, 2) && done < cap; ++ei) {
const int k = eidx[ei];
const Player& E = g.p[k];
if (ed[ei] > 6900) continue;
if (wall_between(g.LM(), me.x, me.y, E.x, E.y)) continue;
bool blocked_mate = false;
for (int m = 0; m < g.n; ++m) {
if (m == seat || !is_mate(gi, m) || !g.p[m].alive || g.p[m].unknown) continue;
if (seg_point_dist(me.x, me.y, E.x, E.y, g.p[m].x, g.p[m].y) < 900) {
blocked_mate = true;
break;
}
}
if (blocked_mate) continue;
i64 fl = 2;
for (int s = 1; s < (int)flight_cum.size(); ++s)
if (flight_cum[s] >= ed[ei]) {
fl = s + 2;
break;
}
i64 leadset[6];
int nl = 0;
auto addl = [&](i64 L) {
if (L < 0) L = 0;
if (L > 16) L = 16;
for (int q = 0; q < nl; ++q)
if (leadset[q] == L) return;
if (nl < 6) leadset[nl++] = L;
};
addl(fl - 2);
addl(fl);
addl(fl + 2);
addl(0);
addl(fl + 4);
for (int li = 0; li < nl && done < cap; ++li) {
i64 tx, ty;
predict_pos(cf, E, leadset[li], tx, ty);
Cand c;
c.a0.act = A_THROW;
c.a0.ax = tx - me.x;
c.a0.ay = ty - me.y;
i64 rx = me.x - E.x, ry = me.y - E.y;
rotv(rx, ry, (li % 2 ? 4500 : -4500), c.mdx, c.mdy);
c.a0.mx = c.mdx;
c.a0.my = c.mdy;
c.horizon = heavy ? 18 : 22;
cands.push_back(c);
++done;
}
}
}
if (free_now && mdst.st == D_HAND) {
i64 bd = 1 << 30;
int bk = -1;
i64 bnx = 0, bny = 0;
for (int k = 0; k < g.n; ++k) {
if (k == seat) continue;
const Dart& D = g.d[k];
if (!dart_flying(D.st)) continue;
const i64 dx = me.x - D.x, dy = me.y - D.y;
const i64 d = ilen(dx, dy);
if (d < 200) continue;
i64 dvx = D.vx, dvy = D.vy;
if (D.st == D_BACK || D.st == D_CALL) {
dvx = g.p[k].x - D.x;
dvy = g.p[k].y - D.y;
}
const i64 dl = ilen(dvx, dvy);
if (dl <= 0) continue;
if ((dx * dvx + dy * dvy) <= 0) continue;
if (wall_between(g.LM(), me.x, me.y, D.x, D.y)) continue;
const i64 spd = dart_step_len(cf, D);
if (d < 600 + spd || d > 1600 + 2 * spd) continue;
if (d < bd) {
bd = d;
bk = k;
bnx = D.x + rdiv(dvx * 2 * spd, dl) - me.x;
bny = D.y + rdiv(dvy * 2 * spd, dl) - me.y;
}
}
if (bk >= 0) {
Cand c;
c.a0.act = A_MELEE;
c.a0.ax = bnx;
c.a0.ay = bny;
c.horizon = 14;
cands.push_back(c);
}
}
auto dash_ok = [&](i64 dx, i64 dy) {
i64 ux, uy;
if (!scale_to(dx, dy, cf.dash_v, ux, uy)) return false;
for (int s = 1; s <= cf.dash_t; ++s) {
const i64 px = me.x + ux * s, py = me.y + uy * s;
const i64 tt = t + s;
const int cx = cell_index(px), cy = cell_index(py);
if (!gi.M().inside(cx, cy)) return false;
const int c = cell_at_step(cf, gi.M(), cx, cy, tt);
if (c != C_FLOOR && c != C_GRASS) return false;
for (int ddy = -1; ddy <= 1; ++ddy)
for (int ddx = -1; ddx <= 1; ++ddx) {
if (!ddy && !ddx) continue;
const int c2 = cell_at_step(cf, gi.M(), cx + ddx, cy + ddy, tt);
if (c2 == C_PIT && (iabs(ddx) + iabs(ddy) == 1) && !gi.M().inside(cx + ddx, cy + ddy)) continue;
if (c2 == C_PIT && (iabs(ddx) + iabs(ddy) == 1)) return false;
}
}
return true;
};
if (free_now && me.cd == 0) {
if (ne > 0) {
const Player& E = g.p[eidx[0]];
const bool can_punish = (E.st == S_FREE && g.d[eidx[0]].st == D_HAND);
if (!can_punish || ed[0] < 4300) {
if (dash_ok(E.x - me.x, E.y - me.y)) {
Cand c;
c.a0.act = A_DASH;
c.a0.ax = E.x - me.x;
c.a0.ay = E.y - me.y;
c.engage = true;
c.horizon = 18;
cands.push_back(c);
}
}
if (dash_ok(me.x - E.x, me.y - E.y)) {
Cand c;
c.a0.act = A_DASH;
c.a0.ax = me.x - E.x;
c.a0.ay = me.y - E.y;
c.mdx = me.x - E.x;
c.mdy = me.y - E.y;
c.horizon = 16;
cands.push_back(c);
}
}
if (mdst.st == D_GROUND) {
if (dash_ok(mdst.x - me.x, mdst.y - me.y)) {
Cand c;
c.a0.act = A_DASH;
c.a0.ax = mdst.x - me.x;
c.a0.ay = mdst.y - me.y;
c.mdx = mdst.x - me.x;
c.mdy = mdst.y - me.y;
c.horizon = 16;
cands.push_back(c);
}
}
if (t > cf.cstart() - 140) {
if (dash_ok(safe_cx - me.x, safe_cy - me.y)) {
Cand c;
c.a0.act = A_DASH;
c.a0.ax = safe_cx - me.x;
c.a0.ay = safe_cy - me.y;
c.mdx = safe_cx - me.x;
c.mdy = safe_cy - me.y;
c.horizon = 16;
cands.push_back(c);
}
}
}
if (free_now && cf.recall && mdst.st == D_GROUND) {
bool safe = true;
for (int ei = 0; ei < ne; ++ei)
if (ed[ei] < 4600) {
safe = false;
break;
}
for (int i = 0; i < softn; ++i)
if (ilen(softx[i] - me.x, softy[i] - me.y) < 4200) safe = false;
const i64 dd = ilen(mdst.x - me.x, mdst.y - me.y);
i64 wx, wy;
const bool reach = path_next(gi, me.x, me.y, mdst.x, mdst.y, t, wx, wy);
if (safe && (dd > 3000 || !reach)) {
Cand c;
c.a0.act = A_RECALL;
c.horizon = 18;
cands.push_back(c);
}
}
if (me.st == S_RECALL) {
Cand c;
c.a0.act = A_RECALL;
c.horizon = 16;
cands.push_back(c);
}
if (mdst.st == D_GROUND) {
i64 wx, wy;
if (path_next(gi, me.x, me.y, mdst.x, mdst.y, t, wx, wy)) {
Cand c;
c.a0.mx = wx - me.x;
c.a0.my = wy - me.y;
c.mdx = wx - me.x;
c.mdy = wy - me.y;
c.horizon = heavy ? 12 : 14;
cands.push_back(c);
}
}
if (t > cf.cstart() - 150) {
i64 wx, wy;
if (path_next(gi, me.x, me.y, safe_cx, safe_cy, t, wx, wy)) {
Cand c;
c.a0.mx = wx - me.x;
c.a0.my = wy - me.y;
c.mdx = wx - me.x;
c.mdy = wy - me.y;
c.horizon = heavy ? 12 : 14;
cands.push_back(c);
}
}
{
const int nd = heavy ? 8 : 16;
for (int i = 0; i < nd; ++i) {
Cand c;
i64 dx, dy;
dir16(i, dx, dy);
c.a0.mx = dx;
c.a0.my = dy;
c.mdx = dx;
c.mdy = dy;
c.horizon = heavy ? 12 : 14;
cands.push_back(c);
}
Cand c;
c.horizon = heavy ? 12 : 14;
cands.push_back(c);
}
i64 best = -(1LL << 62);
int bi = -1;
const i64 budget = heavy ? 52000 : 62000;
for (size_t i = 0; i < cands.size(); ++i) {
if ((int)i > 3 && time_up(budget)) break;
const i64 sc = rollout(g0, g, cands[i], seat, t);
if (sc > best) {
best = sc;
bi = (int)i;
}
}
if (bi >= 0) ret = cands[bi].a0;
record(o, ret);
return ret;
}
};
}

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
struct TacticalPolicy {
    bool observer=false, searched=false;
    Route lastRoute;
    array<Reflection,MAXP> mirror{};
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

    int activeModels() const { return n==2 && !observer?MODES:11; }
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
        lastSeen.fill(-1000); contactTime.fill(-1000); parryStep.fill(-1000);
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
                h.weight=interest*place*(hidden?0.14:1.0)*(u==0?0.34:u==1?0.26:u==2?0.23:0.17)*mass[a];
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
                for(int i=0;i<count;++i) if(dirs[i].dot(v)>0.99985) return;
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
            double share=std::min(0.98,0.52*guess.confidence);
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
            Threat h; h.owner=k; h.known=guess.confidence>1.55; h.signal=std::max(1,release+int(c->delay)-int(c->throw_pre)+1);
            if(d.st==D_HAND) h.release=release-1;
            h.weight=std::min(1.,0.95*guess.confidence);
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
                imagined(k);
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
                for(int u=0;u<32;u+=4) consider(r.move,r.action,r.aim,-1,-1,4,compass[u]);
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
// Independent shadow trajectories. Score predictions only after the delayed
// observation arrives. Stop spending time on inconsistent models.
struct Shadow {
    array<Player,HIST> state{};
    array<Dart,HIST> darts{};
    array<bool,HIST> valid{};
    array<Action,HIST> cmd{};
    double good=0, total=0;
    int last=-1;
    double quality() const {return good/(total+0.3);}
    template<class M>
    double advance(M& model, const GameInfo& gi, const Obs& old, const Obs& o,
                   const array<Past,HIST>& own,const array<array<Action,MAXP>,HIST>& acts,
                   Obs& view) {
        int k=gi.seat, me=o.seat, r=old.t, t=o.t;
        if(r!=last && valid[r%HIST] && old.p[k].vis) {
            auto& a=state[r%HIST]; auto& b=old.p[k];
            double err=(pos(a)-pos(b)).len()+0.4*(vel(a)-vel(b)).len();
            double hit=(a.st==b.st && darts[r%HIST].st==old.d[k].st)?std::exp(-err/65.):0.;
            good=0.94*good+hit; total=0.94*total+1;
        }
        last=r;
        if(total>7 && quality()<0.42) return 0;
        Obs start=old;
        if(!old.p[k].vis) {
            if(!valid[r%HIST]) return 0;
            start.p[k]=state[r%HIST]; start.p[k].vis=1;
        }
        Game g(gi,start);
        view=g.observe(k);
        for(int j=r;j<t;++j) {
            g.p[me]=own[j%HIST].me;
            g.d[me]=own[j%HIST].dart;
            array<Action,MAXP> a{};
            a[me]=acts[j%HIST][me]; a[k]=cmd[j%HIST];
            g.over=false; g.step(a.data());
        }
        view.t=t; view.p[k]=g.p[k]; view.p[k].vis=1; view.d[k]=g.d[k];
        if(!g.p[k].alive) return 0;
        auto& a=cmd[t%HIST];
        a=model.decide(view);
        g.p[me]=o.me(); g.d[me]=o.my_dart();
        array<Action,MAXP> step{}; step[k]=a;
        g.over=false; g.step(step.data());
        int slot=(t+1)%HIST;
        state[slot]=g.p[k]; darts[slot]=g.d[k]; valid[slot]=true;
        return quality();
    }
};
struct Bot {
    Search::Bot search;
    Rollout::Bot rollout;
    Greedy::Bot greedy;
    array<Shadow,3> shadows{};
    TacticalPolicy player;
    array<std::unique_ptr<TacticalPolicy>,MAXP> policies;
    array<GameInfo,MAXP> perspectives;
    array<Past,HIST> own{};
    array<array<Action,MAXP>,HIST> actions{};
    array<array<bool,MAXP>,HIST> tested{};
    array<double,MAXP> accuracy{};
    array<int,MAXP> samples{};
    Obs previous;
    int previousTime=-1;
    const GameInfo* info=nullptr;
    void init(const GameInfo& gi) {
        info=&gi;
        player.init(gi);
        accuracy.fill(0.4);
        if(gi.n>4) return;
        for(int k=0;k<gi.n;++k) if(k!=gi.seat) {
            perspectives[k]=gi;
            perspectives[k].seat=k;
            policies[k]=std::make_unique<TacticalPolicy>();
            policies[k]->observer=true;
            policies[k]->init(perspectives[k]);
            if(gi.n==2) {
                Rollout::modelInfo=Greedy::modelInfo=&perspectives[k];
                search.init(perspectives[k]); rollout.init(perspectives[k]); greedy.init(perspectives[k]);
            }
        }
    }
    // For the next delay ticks the other policy can only see our past.
    // Simulate a copy so conjectural state never contaminates the real track.
    template<class Model>
    void project(const Model& src,Reflection& pred,const GameInfo& gi,const Obs& view,
                 const Obs& o,const Action& cmd,TacticalPolicy& engine,const TurnClock& clock) {
        auto model=std::make_unique<Model>(src);
        int me=o.seat,k=gi.seat,t=o.t;
        Obs cur=o; cur.p[k]=view.p[k]; cur.d[k]=view.d[k];
        Game g(gi,cur);
        array<Action,MAXP> moves{}; moves[k]=cmd;
        Vec v=vel(o.me())*(1000./gi.cfg.run_v);
        moves[me].mx=ir(v.x); moves[me].my=ir(v.y);
        int last=0;
        for(int u=1;u<=gi.cfg.delay+1 && u<=FUTURE;++u) {
            g.step(moves.data());
            if(g.over || !g.p[k].alive) break;
            pred.path[u]=Body(g.p[k]); last=u;
            if(g.p[k].st==S_THROW && pred.release<0) {
                pred.release=u+g.p[k].timer; pred.throwAim=vec(g.p[k].ax,g.p[k].ay).unit();
            }
            if(u>gi.cfg.delay || clock.spent(4100)) break;
            int prev=std::max(0,t+u-int(gi.cfg.delay));
            Obs old=cur;
            old.t=prev; old.p[me]=own[prev%HIST].me; old.d[me]=own[prev%HIST].dart;
            old.p[k]=stateAt[prev%HIST]; old.d[k]=dartAt[prev%HIST];
            Game delayed(gi,old);
            Obs next=delayed.observe(k);
            next.t=t+u; next.p[k]=g.p[k]; next.p[k].vis=1; next.d[k]=g.d[k];
            moves[k]=model->decide(next);
        }
        if(last>0) {
            Body b=pred.path[last]; Vec drift=b.speed()*(1./gi.cfg.run_v);
            if(drift.sq()>1) drift=drift.unit();
            for(int j=last;j<FUTURE;++j) {
                engine.predictStep(b,drift,t+j); pred.path[j+1]=b;
            }
        }
    }
    array<Player,HIST> stateAt{};
    array<Dart,HIST> dartAt{};
    void assess(const Obs& old,int r) {
        if(r!=previousTime+1 || previousTime<0) return;
        Game before(*info,previous);
        before.t=previousTime;
        auto& cmd=actions[previousTime%HIST];
        before.step(cmd.data());
        for(int k=0;k<info->n;++k) {
            if(k==info->seat || !tested[previousTime%HIST][k] || !previous.p[k].vis || !old.p[k].vis ||
               !old.p[k].alive || previous.p[k].st!=S_FREE) continue;
            const Player& predicted=before.p[k];
            const Player& actual=old.p[k];
            double err=(pos(predicted)-pos(actual)).len()+0.45*(vel(predicted)-vel(actual)).len();
            double quality=(predicted.st==actual.st && before.d[k].st==old.d[k].st)?std::exp(-err/175.):0.;
            accuracy[k]+=0.12*(quality-accuracy[k]);
            ++samples[k];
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
        const int modelLimit=o.t==0 ? 6200 : 2200;
        const int playerLimit=o.t==0 ? 14000 : 7050;
        int n=o.n, seat=o.seat, t=int(o.t), r=std::max(0,t-int(info->cfg.delay));
        own[t%HIST].me=o.me();
        own[t%HIST].dart=o.my_dart();
        if(!o.me().alive || n>4) return player.decide(o,clock,playerLimit);
        Obs old=o;
        old.t=r;
        old.p[seat]=own[r%HIST].me;
        old.d[seat]=own[r%HIST].dart;
        if(r!=previousTime) {
            assess(old,r);
            previous=old;
            previousTime=r;
        }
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
            double priority=10000.-distance+1200.*accuracy[k];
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
            tested[t%HIST][k]=false;
            if((target!=k && n!=2) || !view.p[k].alive || clock.spent(modelLimit)) {
                policy.history[t%HIST].me=view.p[k];
                policy.history[t%HIST].dart=view.d[k];
                Vec carry=vel(view.p[k])*(1000./std::max<i64>(1,info->cfg.run_v));
                cmd.mx=ir(carry.x); cmd.my=ir(carry.y);
                policy.history[t%HIST].action=cmd;
                continue;
            }
            double score=0; int selected=-1;
            if(n==2) {
                auto probe=[&](auto& model,int i) {
                    if(clock.spent(t==0?40000:3200)) return;
                    Obs trial;
                    double q=shadows[i].advance(model,perspectives[k],old,o,own,actions,trial);
                    if(q>score && q>0.89 && shadows[i].total>4) {
                        score=q; selected=i; view=trial; cmd=shadows[i].cmd[t%HIST];
                    }
                };
                probe(search,0); probe(rollout,1); probe(greedy,2);
            }
            if(!old.p[k].vis && !score) continue;
            if(score==0) cmd=policy.decide(view,clock,modelLimit);
            else {
                policy.history[t%HIST].me=view.p[k]; policy.history[t%HIST].dart=view.d[k];
                policy.history[t%HIST].action=cmd; policy.searched=true;
            }
            if(!policy.searched) continue;
            tested[t%HIST][k]=true;
            double trust=sat((accuracy[k]-0.37)/0.50)*sat(samples[k]/10.);
            if(score>0) trust=1.9;
            if(trust<0.15) continue;
            auto& guess=player.mirror[k];
            guess.active=true; guess.confidence=trust;
            guess.dart=view.d[k]; guess.release=-1; guess.swing=-1;
            Route plan=score>0?Route{}:policy.lastRoute;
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
            if(selected>=0 && !clock.spent(3200)) {
                stateAt[t%HIST]=view.p[k]; dartAt[t%HIST]=view.d[k];
                auto extend=[&](const auto& m){ project(m,guess,perspectives[k],view,o,cmd,policy,clock); };
                if(selected==0) extend(search);
                if(selected==1) extend(rollout);
                if(selected==2) extend(greedy);
            }
        }
        Action chosen=player.decide(o,clock,playerLimit);
        actions[t%HIST][seat]=chosen;
        return chosen;
    }
};
}

DART_MAIN(Bot)
