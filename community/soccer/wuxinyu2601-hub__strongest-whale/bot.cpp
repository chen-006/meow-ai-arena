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
V pickkick(const Config& c,const Obs& o,V accel,int attacker){
 V ball{double(o.bx),double(o.by)},bestk{800,0}; double best=-1e30;
 Game base=state(c,o);
 std::vector<V> cand;
 for(int mirror=0;mirror<3;mirror++)for(int y=3070;y<=4930;y+=155){
  double yy=mirror==0?y:(mirror==1?300-y:15700-y);
  cand.push_back(unit(V{12080.-o.bx,yy-o.by},800));
 }
 for(int i=-11;i<=11;i++){double an=i*.14; for(double speed:{280.,460.,800.})cand.push_back({speed*cos(an),speed*sin(an)});}
 V lead=pos(o.pl[1])+vel(o.pl[1])*5;
 for(double speed:{400.,600.,800.})cand.push_back(unit(lead-ball,speed));
 double decay[36],reach[36];for(int t=0;t<36;t++){decay[t]=10*(1-pow(.9,t));reach[t]=400*(t-decay[t]);}
 for(V k:cand){
  Game g=base;double score=0; bool done=false;double nearest=1e9;int friendly=99,enemy=99;
  for(int t=0;t<30;t++){
   Action acts[4]{};
   for(int j=0;j<4;j++){
    auto p=view(g,j);V b{double(g.bx),double(g.by)};
    V target=b+V{double(g.bvx),double(g.bvy)}*2;
    if(j==1 && attacker==0)target={std::clamp(g.bx*.32,650.,3300.),std::clamp(4000+(g.by-4000)*.22,3000.,5000.)};
    V a=t==0&&j==0?accel:drive(p,target);
    acts[j].ax=llround(j>=2?-a.x:a.x);acts[j].ay=llround(a.y);
    double d=len(b-pos(p));
    if(t>0 && p.cd==0 && d<=500){
     if(j>=2){enemy=std::min(enemy,t);score-= (g.bx<4000?22000:12500)/(1+t*.12);done=true;}
     else{friendly=std::min(friendly,t);if(j==1){score+=3500+g.bx*.28;done=true;}}
    }
   }
   if(done)break;
   if(t==0){acts[0].kx=llround(k.x);acts[0].ky=llround(k.y);}
   int goal=g.step(acts);
   if(goal>=0){score+=goal==0?100000-t*500:-150000;done=true;break;}
   // Envelope estimates a defender's ability to change direction before a collision.
   if(t<18)for(int j=2;j<4;j++){
    V pp=pos(o.pl[j])+vel(o.pl[j])*decay[t+1];
    double slack=len(V{double(g.bx),double(g.by)}-pp)-500-reach[t+1]*.8;
    if(t+1>=o.pl[j].cd)nearest=std::min(nearest,slack);
   }
  }
  score+=(g.bx-o.bx)*.65-std::abs(g.by-4000)*.08;
  score+=std::clamp(nearest,-2000.,1000.)*2;
  if(g.bvx<0)score-=1200;
  if(score>best){best=score;bestk=k;}
 }
 return bestk;
}
int main(){std::ios::sync_with_stdio(false);std::cin.tie(nullptr); Config c;std::string magic;int ver,idx; i64 ms,first;
 if(!(std::cin>>magic>>ver))return 0;
 std::cin>>c.w>>c.h>>c.goal>>c.chamfer>>c.rp>>c.rb>>c.acc_max>>c.pf_n>>c.pf_d>>c.bf_n>>c.bf_d>>c.kick_max>>c.kick_reach>>c.kick_cooldown>>c.e_wall_n>>c.e_wall_d>>c.e_ball_n>>c.e_ball_d>>c.e_pp_n>>c.e_pp_d>>c.steps>>c.stall>>c.msg_max>>idx>>ms>>first;
 Obs o; while(std::cin>>o.t>>o.left>>o.my_score>>o.opp_score>>o.mate_msg>>o.bx>>o.by>>o.bvx>>o.bvy){for(auto &p:o.pl)std::cin>>p.x>>p.y>>p.vx>>p.vy>>p.cd;
 V ball={(double)o.bx,(double)o.by}; auto me=o.pl[0],mate=o.pl[1];
 std::vector<BallPt> future;future.push_back({o.bx,o.by,o.bvx,o.bvy});std::vector<BallPt> tmp;int danger=predict_ball(c,o.bx,o.by,o.bvx,o.bvy,30,tmp);future.insert(future.end(),tmp.begin(),tmp.end());
 Reach r[2]={intercept(me,future),intercept(mate,future)};
 int attacker=std::abs(r[0].t-r[1].t)<=3?(idx==0?0:1):(r[0].t<r[1].t?0:1);
 V target=r[0].target;
 if(attacker!=0){double x=std::clamp(o.bx*.35,650.,4200.);if(o.bx<4500||o.bvx< -350)x=std::min(x,850.);
 double enemyDist=std::min(len(ball-pos(o.pl[2])),len(ball-pos(o.pl[3]))); if(enemyDist<1800) x=650;
 double y=4000+(o.by-4000)*x/std::max(500.,(double)o.bx);target={x,std::clamp(y,2900.,5100.)};
 if((o.bx<mate.x && o.bvx<0 && r[0].t<8)||r[0].t+4<=r[1].t)target=r[0].target;
 if(len(pos(me)-pos(mate))<1200 && len(target-pos(mate))<850)target.y+=me.y<mate.y?-900:900;
 // Track the crossing of a real incoming shot rather than current ball height.
 if(o.bvx< -100 && danger==-1){ target=r[0].target; }
 else if(std::abs(o.by-4000)>2000 && o.bx>3000){target.y=4000+(o.by-4000)*.12;}
 }
 // Approach a slow ball from the own-goal side when immediate kicking is impossible.
 if(o.bx<2200 && me.x>o.bx && (me.cd>0||len(ball-pos(me))>500) && len(target-ball)<600){target={std::max(330.,o.bx-500.),o.by+(me.y<o.by?-650.:650.)};}
 if(danger==-1 && o.bvx<0 && attacker==0) target=r[0].target;
 V a=drive(me,target),kick{0,0};
 bool can=me.cd==0&&len(ball-pos(me))<=500;
 bool mateCan=mate.cd==0&&len(ball-pos(mate))<=500;
 if(can&&(!mateCan||attacker==0)){
 kick=pickkick(c,o,a,attacker);
 }
 std::cout<<std::llround(a.x)<<' '<<std::llround(a.y)<<' '<<std::llround(kick.x)<<' '<<std::llround(kick.y)<<' '<<(attacker==0?1:2)<<std::endl;
 }
}
