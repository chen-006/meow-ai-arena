#include "fight.hpp"
#include <chrono>
#include <cmath>
#include <algorithm>
using namespace fight;
using namespace std;
struct Bot{
 static constexpr int SKILL=K_BLINK;
 Obs hist[16]; Action past[16];
 double guardRate[MAXP]={}; int me,n,bar; bool ffa,boss; int startHP[MAXP],cap[MAXP];
 void init(const GameInfo& gi){
  me=gi.me();n=gi.n;bar=gi.cf.en_bar;ffa=gi.cf.mode==1;boss=gi.boss()==me;
  for(int i=0;i<n;i++)startHP[i]=gi.initial_hp(i),cap[i]=gi.max_hp(i);
 }
 // Lightweight policies for hidden inputs and continuation
 Action policy(Game& g,int i,int k,int h){
  auto&p=g.p[i]; Action a;
  if(!p.hp)return a;
  if(g.can_cancel(p)){
   if(p.st==S_L1)a.act=1;
   else if(p.st==S_L2||p.st==S_AIRL)a.act=2;
   return a;
  }
  if(!can_act(p)){
   if(p.st==S_HIT&&p.combo&&p.en>=bar&&k%3==1&&i!=me)a.act=8;
   return a;
  }
  int j=g.nearest(i); if(j<0)return a;
  auto&q=g.p[j];int d=q.x>=p.x?1:-1,x=abs(q.x-p.x),y=q.y-p.y;
  a.face=d;a.mx=d;
  bool gr=g.ground(p);
  if(q.st==S_SUPER&&q.skill==K_BLINK&&q.f>=8&&q.f<=11&&q.tg==i&&h>=6){
   if(gr&&!p.dcd)a.act=5;
   else if(p.en>=3*bar)a.act=7;
   else if(p.skill==K_BLINK&&!p.scd&&p.en>=bar)a.act=6;
   return a;
  }
  if(k==0&&h<1){a.mx=isign(p.vx);a.face=p.face;if(p.st==S_GUARD)a.act=3;return a;}
  if(boss&&!gr&&k==9&&h<=1){a.mx=isign(p.vx);return a;}
  if(boss&&!gr&&k==8&&h<=1&&x<1900&&y< -600){a.my=-1;a.act=2;return a;}
  if(k==4&&h<4){a.mx=-d;return a;}
  if(k==5&&h<1&&gr&&!p.dcd&&x<5400){a.act=5;return a;}
  if((k==6||(k==9&&x>1800))&&h<1){a.my=1;return a;}
  if(k==7&&h<1&&p.en>=bar){
   if(p.en>=3*bar&&x<5600)a.act=7;
   else if(!p.scd)a.act=6;
   if(a.act)return a;
  }
  if(gr){
   if(k==3&&x<1950&&abs(y)<2100&&h<7){a.act=3;return a;}
   if((k==8||k==7)&&x<=1150&&abs(y)<300&&!q.tprot){a.act=4;return a;}
   if(x<1750&&y>500&&y<3900&&q.vy<180){a.act=2;a.my=1;return a;}
   if(x<=(k==1||k==9?2170:k==2?1640:1300)&&abs(y)<1500&&!g.invul(q)){
    a.act=(k==9?2:1);return a;
   }
   if(y>2600&&x>1800)a.my=1;
   if(y< -1800)a.my=-1;
  }else{
   if(y< -1800&&x<2200&&k%2){a.act=2;a.my=-1;}
   else if(abs(q.x-p.x-4*p.vx)<1550&&abs(y+4*(q.vy-p.vy))<1600)a.act=1;
  }
  return a;
 }
 double vulnerable(Game&g,int i){
  auto&p=g.p[i];
  if(p.st==S_LOCKED)return 166-31*p.aux;
  if(p.st==S_PULLED)return 88;
  if(g.invul(p))return -5;
  int rem=frames_left(p);
  if(p.st==S_HIT)return min(75,rem*6);
  if(p.st==S_AIRHIT)return p.kd?7:28;
  if(p.st==S_BREAK)return 125;
  if(can_act(p))return 0;
  int j=g.nearest(i);if(j<0)return 0;
  auto&q=g.p[j];int dist=abs(q.x-p.x)+max<i64>(0,abs(q.y-p.y)-1300);
  if(g.can_cancel(p))return p.hit==1?-18:2;
  if(p.st==S_SUPER&&p.sub!=2)return 0;
  int m=attack_move(p.st);
  if(m>=0&&p.f<=g.mv(m).s+g.mv(m).a)return 2;
  return clamp((rem-3)*6.-max(0,dist-1200)*.022,0.,94.);
 }
 double score(Game&g,Game&b,const Obs&o,int live,bool hide){
  double val=0;auto&m=g.p[me];int near=50000;
  for(int i=0;i<n;i++){
   auto&p=g.p[i];auto&r=b.p[i];if(!r.hp)continue;
   double hurt=r.hp-p.hp+vulnerable(g,i);
   if(!p.hp)hurt+=i==me?430:180;
   if(i==me){
    val-=hurt*(hide?1.85:boss?1.18:1.07);
    val+=(p.en-r.en)*.036;
    if(p.dcd&&!r.dcd)val-=6;
    if(p.plat==-2)val-=5;
    if(p.st==S_SUPER&&p.sub==2&&p.f<22)val-=54;
   }else if(o.ally(i))val-=hurt*1.08;
   else{
    int dx=abs(p.x-m.x),dy=abs(p.y-m.y);
    near=min(near,dx+dy);
    if(hide)val+=min(6800,dx+dy)*(boss?.005:.003);
    if(!p.hp&&g.killer[i]==me&&ffa)val+=370;
    if(p.st==S_LOCKED&&p.lk==me)hurt=210;
    val+=hurt*(hide?.53:1.)*(r.hp<190?1.24:1.);
   }
  }
  if(!hide)val-=min(near,9500)*.003;
  return val;
 }
 Action think(const Obs&o){
  auto begin=chrono::steady_clock::now();
  auto&p=o.me();int j=o.nearest(); Action a;
  if(j<0||!p.hp)return a;
  Game now(info(),o);
  bool free=can_act(p),cancel=now.can_cancel(p),gr=now.ground(p);
  if(!free&&!cancel){
   if((p.st==S_HIT||p.st==S_PULLED||p.st==S_AIRHIT)&&!p.kd&&p.combo&&p.en>=bar&&frames_left(p)>5)a.act=8;
   if(p.st==S_PULLED)a.act=8;
   if(p.st==S_AIRHIT&&p.y<500&&p.vy<0)a.act=0;
   if(n==2&&p.st==S_HIT&&o.p[j].st==S_HIT)a.act=0;
   return a;
  }
  int live=0;for(int i=0;i<n;i++)live+=!o.ally(i)&&o.alive(i);
  bool hide=(ffa||boss)&&live>1;
  auto&q=o.p[j];int d=q.x>=p.x?1:-1,x=abs(q.x-p.x),y=q.y-p.y;
  if(cancel&&p.hit==1&&p.st==S_L1){a.act=1;return a;}
  if(cancel&&p.hit==1&&p.st==S_L2&&p.en<3*bar){a.act=2;return a;}
  if(cancel&&p.en<bar&&p.st!=S_L1&&p.st!=S_L2&&p.st!=S_AIRL)return a;
  if(x+abs(y)>9200&&now.no==0&&!cancel){
   a.face=d;a.mx=hide?-d:d;
   if(!hide&&x<6000&&y<-2000)a.my=-1;
   if(!hide&&x<6000&&y>2800&&(gr||abs(p.vy)<80))a.my=1;
   return a;
  }
  vector<Action> opts;
  auto add=[&](int act,int dir,int my=0,int mx=0){opts.push_back(Action{mx,my,act,dir});};
  add(0,d,0,free?d:0);
  if(free&&gr)add(3,d);
  add(1,d);add(2,d);
  if(p.en>=3*bar)add(7,d);
  if(p.en>=bar&&!p.scd)add(6,d);
  if(gr)add(2,d,1);else add(2,d,-1);
  if(free){
   add(0,-d,0,-d);
   if(gr&&!p.dcd){add(5,d,0,d);add(5,-d,0,-d);}
   if(gr&&x<2850)add(4,d);
   if(gr||(!p.jumps&&p.jt>=now.cf.jump2_gap)){add(0,d,1,d);add(0,-d,1,-d);}
   if(p.plat>=0)add(0,d,-1,d);
   if(x<2700||n>2){add(1,-d);if(gr){add(3,-d);add(2,-d,1);}else add(2,-d,-1);}
   add(0,d);
  }
  // Rewind allied state, then condition each hidden trajectory on current feedback.
  int delay=min<i64>(o.t,now.cf.delay),t=o.t-delay;
  Game root=now;root.t=t;root.no=0;
  auto&old=hist[t%16];
  for(int i=0;i<n;i++)if(o.ally(i))root.p[i]=old.p[i];
  for(auto&w:o.objs)if(!o.ally(w.owner))root.add_obj(w);
  for(auto&w:old.objs)if(o.ally(w.owner))root.add_obj(w);
  vector<double> sum(opts.size()),worst(opts.size(),1e6);
  double tot=0;
  Action acts[MAXP];
  int count=n<=2?10:8;
  for(int k=0;k<count;k++){
   Game b=root;
   for(int h=-delay;h<0;h++){
    for(int i=0;i<n;i++)acts[i]=i==me?past[(o.t+h)%16]:policy(b,i,k,h);
    b.step(acts);
   }
   auto&pred=b.p[me];
   double w=(k==0?2.2:k==1?1.5:1.);
   if(k==3&&q.st==S_GUARD)w+=4+18*guardRate[j];
   if(pred.hp!=p.hp||pred.hit!=p.hit||pred.st!=p.st)w*=.012;
   if(abs(pred.x-p.x)>40)w*=.12;
   for(int i=0;i<n;i++)if(o.ally(i))b.p[i]=o.p[i];
   b.over=false;
   tot+=w;
   for(int z=0;z<(int)opts.size();z++){
    Game g=b;auto opt=opts[z];
    int horizon=14;
    for(int h=0;h<horizon&&!g.over;h++){
     for(int i=0;i<n;i++){
      if(i!=me)acts[i]=policy(g,i,k,h);
      else if(!h||(!opt.act&&!opt.my&&h<3)||(opt.act==3&&h<5))acts[i]=opt;
      else acts[i]=policy(g,i,2,h);
     }
     g.step(acts);
    }
    double s=score(g,b,o,live,hide);
    sum[z]+=s*w;
    if(w>.2)worst[z]=min(worst[z],s);
   }
   if(chrono::duration<double,milli>(chrono::steady_clock::now()-begin).count()>4.3)break;
  }
  // Mild downside penalty prevents a single optimistic line dominating.
  double best=-1e9;
  for(int z=0;z<(int)opts.size();z++){
   auto u=opts[z];double s=sum[z]/tot;
   if(worst[z]<1e5)s+=.1*(worst[z]-s);
   if(u.act==1)s+=2;
   if(u.act==4)s-=5;
   if(u.act==2)s-=gr&&!u.my&&!cancel?(boss?56:42):gr&&u.my?(boss?30:9):5;
   if(boss&&gr&&u.act==1)s-=4;
   if(guardRate[j]>.25&&q.st==S_GUARD&&x>1100&&u.act==0&&!u.my&&u.mx==d)s+=18;
   if(u.act==3&&gr&&u.face==d&&x<2400&&q.plat==-2)s+=6;
   if(u.act==1&&free&&gr&&x>2250)s-=12;
   if(u.act==0&&u.my==1)s-=4;
   if(s>best)best=s,a=u;
  }
  return a;
 }
 Action decide(const Obs&o){
  hist[o.t%16]=o;
  for(int i=0;i<n;i++)if(!o.ally(i)&&o.alive(i)&&can_act(o.p[i])&&o.p[i].plat>=-1){
    guardRate[i]=.94*guardRate[i]+.06*(o.p[i].st==S_GUARD);
  }
  Action a=think(o);past[o.t%16]=a;
  int j=o.nearest();
  if(info().cf.mode==2&&j>=0)a.msg=Message{1,int(o.me().x<o.p[j].x?-1:1),j};
  if(!o.t){a.say=boss?"一池风浪，尽管来。":"水面上，是六帧前的我。";a.victory="江湖再大，也在我一跃之间。";a.last_words="这一池水，倒是深。";}
  else a.say=a.act==7?"鱼跃龙门，五影归一！":"收竿。";
  return a;
 }
};
FIGHT_MAIN(Bot)

