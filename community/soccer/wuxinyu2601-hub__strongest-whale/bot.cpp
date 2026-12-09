#include "soccer.hpp"
#include <iostream>
#include <cmath>
#include <algorithm>
using namespace soccer;
struct V {double x,y; V operator+(V b)const{return {x+b.x,y+b.y};} V operator-(V b)const{return {x-b.x,y-b.y};} V operator*(double s)const{return {x*s,y*s};}};
double len(V a){return std::hypot(a.x,a.y);} V unit(V a,double m){double d=len(a);return d>0?a*(m/d):V{0,0};}
V pos(PlayerView p){return {(double)p.x,(double)p.y};} V vel(PlayerView p){return {(double)p.vx,(double)p.vy};}
V drive(PlayerView p,V target){V d=target-pos(p); double dist=len(d); double speed=std::min(355.,std::sqrt(dist*65.)); V wanted=unit(d,speed); return unit(wanted-vel(p),std::min(40.,len(wanted-vel(p))));}
struct Reach{int t; V target;};
Reach intercept(PlayerView p,const std::vector<BallPt>& b){
 double bestMiss=1e20; V fallback{};
 for(int t=0;t<=30;++t){auto q=b[std::min(t,(int)b.size()-1)]; V x=pos(p),v=vel(p),target={(double)q.x,(double)q.y};
  for(int k=0;k<t;++k){PlayerView tmp{(i64)x.x,(i64)x.y,(i64)v.x,(i64)v.y,0}; V a=drive(tmp,target);v=v+a;x=x+v;v=v*.9;}
  double miss=len(x-target); if(miss<bestMiss){bestMiss=miss;fallback=target;}
  if(miss<=480 && t>=p.cd)return {t,target};
 }
 return {31+(int)(bestMiss/355),fallback};
}

Game state(const Config& c,const Obs& o){
 Game g(c,0,0,false);g.bx=o.bx;g.by=o.by;g.bvx=o.bvx;g.bvy=o.bvy;g.t=0;g.last_kick_t=0;
 for(int j=0;j<4;j++){g.px[j]=o.pl[j].x;g.py[j]=o.pl[j].y;g.pvx[j]=o.pl[j].vx;g.pvy[j]=o.pl[j].vy;g.cd[j]=o.pl[j].cd;}
 return g;
}
PlayerView view(const Game& g,int j){return {g.px[j],g.py[j],g.pvx[j],g.pvy[j],g.cd[j]};}
struct ReachModel {
 V center[4][41];
 double radius[41]{};
 ReachModel(const Game& g) {
  double coast=0;
  for(int t=0;t<=40;t++){
   for(int j=0;j<4;j++){
    V free=pos(view(g,j))+vel(view(g,j))*coast;
    center[j][t]={std::clamp(free.x,300.,11700.),std::clamp(free.y,300.,7700.)};
   }
   coast=1+.9*coast;
   if(t<40)radius[t+1]=radius[t]+40*coast;
  }
 }
};

// Value the next touch by the shot it opens. Coast the defenders from
// their simulated receiving-time velocities and test both posts.
double nextShot(const Game& g){
 double best=0;
 for(double y:{3050.,3500.,4000.,4500.,4950.}){
  V run=unit({12130.-g.bx,y-g.by},800);
  V b={double(g.bx),double(g.by)};
  double coast=0,radius=0,clearance=1800;
  for(int t=1;t<=24;t++){
   b=b+run;run=run*.97;
   if(b.x>12000){
    if(b.y>=3000 && b.y<=5000)
     best=std::max(best,std::clamp((clearance+600.)/1200.,0.,1.)*(1.-.018*t));
    break;
   }
   coast=1+.9*coast;radius+=40*coast;
   for(int j=2;j<4;j++){
    V center=pos(view(g,j))+vel(view(g,j))*coast;
    center.x=std::clamp(center.x,300.,11700.);
    center.y=std::clamp(center.y,300.,7700.);
    clearance=std::min(clearance,len(b-center)-480-radius*.82);
   }
  }
 }
 return best;
}

struct KickPlan {
 V kick,receive;
 int receiver, ticks;
 double value,fallback;
};

double followup(Game g,const KickPlan& plan,Action actions[4]){
 actions[0].kx=llround(plan.kick.x);
 actions[0].ky=llround(plan.kick.y);
 int keeper=g.px[2]>g.px[3]?2:3;
 for(int t=0;t<=std::min(24,plan.ticks+4);t++){
  if(t){
   V b={double(g.bx),double(g.by)};
   for(int j=2;j<4;j++)
    if(!g.cd[j] && len(pos(view(g,j))-b)<=500)return plan.fallback;
   for(int j=0;j<2;j++){
    if(!g.cd[j] && len(pos(view(g,j))-b)<=500){
     return 3300+g.bx*.62-std::abs(g.by-4000)*.14-65*t+9500*nextShot(g);
    }
   }
   for(int j=0;j<4;j++){
    V target=b+V{double(g.bvx),double(g.bvy)}*2;
    if(j==plan.receiver)target=plan.receive;
    if(j==keeper && g.bx<8500)
     target={11150.,std::clamp(4000+(g.by-4000)*.28,3050.,4950.)};
    V a=drive(view(g,j),target);
    actions[j]={llround(j>=2?-a.x:a.x),llround(a.y)};
   }
  }
  int goal=g.step(actions);
  if(goal>=0)return goal==0?22000:-40000;
 }
 return plan.fallback;
}

V pickkick(const Config& c,const Obs& o,V accel){
 V ball{double(o.bx),double(o.by)}, bestKick{800,0};
 Game initial=state(c,o);
 std::vector<V> candidates;
 for(int side=0;side<3;side++){
  for(int y=3010;y<=4990;y+=60){
   double aim=y;
   if(side==1)aim=c.rb-(y-c.rb)/.8;
   if(side==2)aim=c.h-c.rb+(c.h-c.rb-y)/.8;
   candidates.push_back(unit({c.w+180.-ball.x,aim-ball.y},800));
  }
 }
 for(int i=-16;i<=16;i++){
  double angle=i*.115;
  V dir={cos(angle),sin(angle)};
  for(double speed:{200.,320.,430.,530.,650.,800.})candidates.push_back(dir*speed);
 }
 V lead=pos(o.pl[1])+vel(o.pl[1])*6-ball;
 for(double speed:{430.,650.,800.})candidates.push_back(unit(lead,speed));
 candidates.push_back({0,0});

 Action actions[4]{};
 for(int j=0;j<4;j++){
  V move=j==0?accel:drive(o.pl[j],ball);
  actions[j].ax=llround(j>=2?-move.x:move.x);
  actions[j].ay=llround(move.y);
  if(j>=2 && !o.pl[j].cd && len(pos(o.pl[j])-ball)<=500){
   V reply=unit(V{-120.,4000.}-ball,800);
   actions[j].kx=-llround(reply.x);
   actions[j].ky=llround(reply.y);
  }
 }
 // The first tick includes body deflections. Player motion on this tick is
 // independent of kick direction, so all candidates share a reach model.
 Game first=initial;
 first.step(actions);
 ReachModel model(first);
 double best=-1e30;
 std::vector<KickPlan> plans;
 std::vector<BallPt> path;
 for(V k:candidates){
  Game g=initial;
  actions[0].kx=llround(k.x);
  actions[0].ky=llround(k.y);
  int immediate=g.step(actions);
  if(immediate==0)return k;
  if(immediate==1)continue;
  int goal=predict_ball(c,g.bx,g.by,g.bvx,g.bvy,40,path);
  double worstLane=3000, possession=-1e20, turnover=-1e20;
  KickPlan plan{k,ball,0,0,0,0};
  int firstEnemy=99;
  V end={double(g.bx),double(g.by)};
  for(int t=0;t<=int(path.size());t++){
   if(t>0)end={double(path[t-1].x),double(path[t-1].y)};
   if(goal && t==int(path.size()))break;
   double clearance=1e10;
   for(int j=2;j<4;j++){
    if(t<g.cd[j])continue;
    // A reacting defender loses one acceleration tick to the change of direction.
    double slack=len(end-model.center[j][t])-500-model.radius[std::max(0,t-1)]*.92;
    clearance=std::min(clearance,slack);
   }
   worstLane=std::min(worstLane,clearance);
   if(clearance<=0 && firstEnemy==99){
    firstEnemy=t;
    turnover=-3200+end.x*.55-std::abs(4000-end.y)*.07;
   }
   if(firstEnemy+1<t)continue;
   for(int j=0;j<2;j++){
    if(t<g.cd[j])continue;
    double own=len(end-model.center[j][t])-475-model.radius[t]*.93;
    if(own>0)continue;
    double safety=std::clamp(clearance/650.,0.,1.);
    double chance=std::clamp((worstLane+260.)/600.,0.,1.);
    double value=2000+end.x*.68-std::abs(end.y-4000)*.18-55*t+1400*safety;
    value=value*chance+(1-chance)*(-2000+end.x*.45);
    if(value>possession){
     possession=value;plan.receiver=j;plan.ticks=t+1;plan.receive=end;
    }
   }
  }
  double value=firstEnemy==99?end.x*.52-1600:turnover;
  if(goal>0){
   double quality=std::clamp((worstLane+1100.)/1450.,0.,1.);
   value+=quality*(18000-110*path.size());
  }
  if(goal<0 && firstEnemy==99 && possession<0)value-=40000;
  if(possession>value && plan.ticks<=22){
   plan.value=possession;
   plan.fallback=value;
   plans.push_back(plan);
  }
  if(value>best){best=value;bestKick=k;}
 }
 std::sort(plans.begin(),plans.end(),[](const KickPlan& a,const KickPlan& b){return a.value>b.value;});
 std::vector<V> tested;
 for(const KickPlan& plan:plans){
  bool similar=false;
  for(V k:tested)if(len(k-plan.kick)<90)similar=true;
  if(similar)continue;
  tested.push_back(plan.kick);
  Action replay[4];
  std::copy(actions,actions+4,replay);
  double result=followup(initial,plan,replay);
  double value=.8*result+.2*plan.value;
  if(len(plan.kick)==0)value-=1100;
  if(value>best){best=value;bestKick=plan.kick;}
  if(tested.size()==16)break;
 }
 return bestKick;
}
int main(){std::ios::sync_with_stdio(false);std::cin.tie(nullptr); Config c;std::string magic;int ver,idx; i64 ms,first;
 if(!(std::cin>>magic>>ver))return 0;
 std::cin>>c.w>>c.h>>c.goal>>c.chamfer>>c.rp>>c.rb>>c.acc_max>>c.pf_n>>c.pf_d>>c.bf_n>>c.bf_d>>c.kick_max>>c.kick_reach>>c.kick_cooldown>>c.e_wall_n>>c.e_wall_d>>c.e_ball_n>>c.e_ball_d>>c.e_pp_n>>c.e_pp_d>>c.steps>>c.stall>>c.msg_max>>idx>>ms>>first;
 Obs o; while(std::cin>>o.t>>o.left>>o.my_score>>o.opp_score>>o.mate_msg>>o.bx>>o.by>>o.bvx>>o.bvy){for(auto &p:o.pl)std::cin>>p.x>>p.y>>p.vx>>p.vy>>p.cd;
 V ball={(double)o.bx,(double)o.by}; auto me=o.pl[0],mate=o.pl[1];
 std::vector<BallPt> future;future.push_back({o.bx,o.by,o.bvx,o.bvy});std::vector<BallPt> tmp;int danger=predict_ball(c,o.bx,o.by,o.bvx,o.bvy,30,tmp);future.insert(future.end(),tmp.begin(),tmp.end());
 Reach r[4];
 for(int j=0;j<4;j++)r[j]=intercept(o.pl[j],future);
 int attacker=std::abs(r[0].t-r[1].t)<=2?idx:(r[0].t<r[1].t?0:1);
 int enemy=r[2].t<r[3].t?2:3;
 int ourTime=r[attacker].t, theirTime=r[enemy].t;
 V contest=r[enemy].target;
 V target=r[0].target;
 if(attacker==0 && theirTime+1<ourTime && danger!=-1){
  // Get between the opponent's first touch and our goal before the shot.
  V towardGoal=unit(V{0.,4000.}-contest,1.);
  double screen=std::clamp(450.+(ourTime-theirTime)*200.,600.,2350.);
  target=contest+towardGoal*screen;
 }
 if(attacker!=0){
  double x=std::clamp(contest.x*.22,450.,1550.);
  double y=4000+(contest.y-4000)*x/std::max(600.,contest.x);
  target={x,std::clamp(y,2950.,5050.)};
  if(ourTime+2<theirTime && danger!=-1){
   // Run ahead on the free side when the teammate wins the ball race.
   V take=r[1].target;
   target={std::clamp(take.x+2600.,2500.,10300.),
           std::clamp(4000.-(take.y-4000.)*.55,2250.,5750.)};
  }
  if(danger==-1 && o.bvx< -80){
   // Cut across the shot from the current position, including lateral drift.
   double best=1e20, coast=0,radius=0;
   for(int t=1;t<(int)future.size();t++){
    coast=1+.9*coast;
    radius+=40*coast;
    V gap=V{double(future[t].x),double(future[t].y)}-pos(me)-vel(me)*coast;
    double miss=len(gap)-radius;
    if(miss<best){best=miss;target=pos(me)+vel(me)*2+gap;}
    if(miss<360)break;
   }
  }
 }
 V a=drive(me,target),kick{0,0};

 bool can=me.cd==0&&len(ball-pos(me))<=500;
 bool mateCan=mate.cd==0&&len(ball-pos(mate))<=500;
 if(can&&(!mateCan||attacker==0)){
 kick=pickkick(c,o,a);
 }
 std::cout<<std::llround(a.x)<<' '<<std::llround(a.y)<<' '<<std::llround(kick.x)<<' '<<std::llround(kick.y)<<' '<<(attacker==0?1:2)<<std::endl;
 }
}
