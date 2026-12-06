// 社区投稿瘦身版：原文件内嵌 13 份海选策略，超过 256 KB 上限；这里只保留 astra(自身框架)、fable、opus、sol、glm、deepseek、kimi、mimo。
// 内嵌策略来自 boomerang/bots/ 的官方开源代码，只做了去注释、去缩进的等价压缩。
// 为放进上限，Sol 自己的代码也做了同样的等价压缩（不改标识符，编出的机器码与压缩前相同）。
#include "dart.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <limits>
#include <queue>
#include <utility>
#include <vector>

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <limits>
#include <memory>
#include <queue>
#include <utility>
#include <vector>

namespace policy_fable{using namespace dart;namespace{const int MAXT=1100;const i64 INF_LIFE=1000000;enum World{W_CONT=0,W_STOP,W_TOWARD,W_AWAY,W_LEFT,W_RIGHT,W_AGGR,W_N};enum PlanType{P_MOVE=0,
P_THROW,P_MELEE,P_DASH,P_RECALL,P_DASHMELEE};struct Plan{int type=P_MOVE;i64 mx=0,my=0,ax=0,ay=0;int n=0,target= -1;};struct Res{bool dead=false,tkill=false,tstun=false,stunned=false,near1=false,near2
=false,near3=false;int deadStep=0,kills=0,n=0,mateKills=0;double pos=0;i64 x[26],y[26];};struct Ph{i64 rx,ry,ux,uy,maxd,s;double w;};const double WW[6]={0.35,0.13,0.13,0.13,0.13,0.13};
#ifndef HOLD_B
#define HOLD_B 150.0
#endif
#ifndef HOLD_MIN
#define HOLD_MIN 5
#endif
#ifndef HOLD_RND
#define HOLD_RND 8
#endif
}struct Bot{Player hp[MAXT];Dart hd[MAXT];Action ha[MAXT];int me=0,N=0,nx=0,ny=0;Config cf;i64 T=0,cpu0=0,simSteps=0;std::vector<i64>life;std::vector<int>zoneDist,goalCells,dartDist;i64 zoneFallen= -1
,dartKeyX= -1,dartKeyY= -1,dartKeyF= -1;bool dartNoSrc=true;Map liveM;u64 rs=0x9E3779B97F4A7C15ULL;i64 cum[20];Game gw[W_N];i64 otx[MAXP][MAX_DELAY+2],oty[MAXP][MAX_DELAY+2];i64 tpx[6][MAXP][20],tpy[6
][MAXP][20];std::vector<Ph>phs;bool duel=true;int aggrOnly= -1;i64 holdX=0,holdY=0;i64 lastX[MAXP]={},lastY[MAXP]={},lastT[MAXP];bool lastArmed[MAXP]={};int nEval=0;int holdLeft=0;i64 prx[MAXP][MAXT],
pry[MAXP][MAXT];bool prv[MAXP][MAXT]={};double acc[MAXP];double ww[6];std::vector<int>tg;double rnd(){rs^=rs<<13;rs^=rs>>7;rs^=rs<<17;return double(rs>>11)/double(1ULL<<53);}void init(const GameInfo&
gi){me=gi.seat;N=gi.n;cf=gi.cfg;duel=cf.mode==M_DUEL;const Map&M=gi.M();nx=M.nx;ny=M.ny;life.assign(size_t(nx)*ny,0);for(int y=0;y<ny;++y)for(int x=0;x<nx;++x){const int c=M.at(x,y);const i64 f=
cell_fall_step(gi,x,y);life[size_t(y)*nx+x]=(c==C_PIT)?0:(f<0?INF_LIFE:f);}cum[0]=0;{Dart D;D.st=D_OUT;i64 left=cf.range;for(int n=1;n<20;++n){D.age=n-1;const i64 s=imin(dart_step_len(cf,D),left);left
-=s;cum[n]=cum[n-1]+s;}}for(int k=0;k<MAXP;++k){acc[k]=0.35;lastT[k]= -100000;}rs^=u64(gi.spx[me]*7919+gi.spy[me]*104729+me*31+17);for(int i=0;i<8;++i)rnd();}bool okCell(int x,int y,i64 t)const{if(x<0
||y<0||x>=nx||y>=ny)return false;const int c=cell_at_step(cf,info().M(),x,y,t);return c==C_FLOOR||c==C_GRASS;}void dij(const std::vector<int> &src,i64 t,std::vector<int> &dist){dist.assign(size_t(nx)*
ny,-1);typedef std::pair<int,int>PI;std::priority_queue<PI,std::vector<PI>,std::greater<PI>>pq;for(int s:src){dist[size_t(s)]=0;pq.push(PI(0,s));}while(!pq.empty()){const PI top=pq.top();pq.pop();
const int dv=top.first,id=top.second;if(dv!=dist[size_t(id)])continue;const int x=id%nx,y=id/nx;for(int dy= -1;dy<=1;++dy)for(int dx= -1;dx<=1;++dx){if(!dx&& !dy)continue;const int a=x+dx,b=y+dy;if(!
okCell(a,b,t))continue;if(dx&&dy&&(!okCell(x+dx,y,t)|| !okCell(x,y+dy,t)))continue;const int nd=dv+((dx&&dy)?707:500);const int nid=b*nx+a;if(dist[size_t(nid)]<0||nd<dist[size_t(nid)]){dist[size_t(nid
)]=nd;pq.push(PI(nd,nid));}}}}void updateZone(i64 t){i64 fallen,warn;collapse_state(cf,info().M(),t,fallen,warn);if(fallen==zoneFallen)return;zoneFallen=fallen;i64 best= -1;for(int y=0;y<ny;++y)for(
int x=0;x<nx;++x)if(okCell(x,y,t))best=imax(best,life[size_t(y)*nx+x]);goalCells.clear();for(int y=0;y<ny;++y)for(int x=0;x<nx;++x)if(okCell(x,y,t)&&life[size_t(y)*nx+x]==best)goalCells.push_back(y*nx
+x);dij(goalCells,t,zoneDist);liveM=live_map(cf,info().M(),t);}void updateDartDist(const Dart&D,i64 t){if(D.st!=D_GROUND&&D.st!=D_RISE)return;if(D.x==dartKeyX&&D.y==dartKeyY&&zoneFallen==dartKeyF)
return;dartKeyX=D.x;dartKeyY=D.y;dartKeyF=zoneFallen;std::vector<int>src;const int cx=cell_index(D.x),cy=cell_index(D.y);for(int y=cy-2;y<=cy+2;++y)for(int x=cx-2;x<=cx+2;++x){if(!okCell(x,y,t))
continue;if(ilen(cell_center(x)-D.x,cell_center(y)-D.y)<=cf.pick_r-100)src.push_back(y*nx+x);}dartNoSrc=src.empty();dij(src,t,dartDist);}Action oppPolicy(const Game&g,int k,int world){Action a;const
Player&P=g.p[k];if(!P.alive||P.unknown)return a;if(is_mate(info(),k))world=W_CONT;if(world==W_AGGR&&aggrOnly>=0&&k!=aggrOnly)world=W_CONT;const Player&Me=g.p[me];const i64 dx=Me.x-P.x,dy=Me.y-P.y;
const i64 d=ilen(dx,dy);i64 mx=0,my=0;switch(world){case W_CONT:if(ilen(P.vx,P.vy)>=20){mx=P.vx;my=P.vy;}break;case W_STOP:break;case W_TOWARD:case W_AGGR:mx=dx;my=dy;break;case W_AWAY:mx= -dx;my= -dy
;break;case W_LEFT:mx= -dy;my=dx;break;case W_RIGHT:mx=dy;my= -dx;break;default:break;}const Dart&D=g.d[me];if(D.st==D_OUT&&D.age>=3){const i64 rx=P.x-D.x,ry=P.y-D.y;const i64 along=(rx*D.vx+ry*D.vy)/
1000;const i64 cross=(D.vx*ry-D.vy*rx)/1000;if(along> -600&&along<D.left+900&&iabs(cross)<1500){i64 sgn=cross>=0?1: -1;if(iabs(cross)<250){const i64 lv= -D.vy*P.vx+D.vx*P.vy;if(lv>0)sgn=1;else if(lv<0
)sgn= -1;}mx= -D.vy*sgn;my=D.vx*sgn;}}if(D.st==D_OUT&&D.age>=3&&P.st==S_FREE&&g.d[k].st==D_HAND){const i64 sl=imin(dart_step_len(cf,D),D.left);const i64 qx=D.x+D.vx*sl/1000,qy=D.y+D.vy*sl/1000;const
i64 ex=qx-P.x,ey=qy-P.y;const i64 dq=ilen(ex,ey);const i64 cr2=(D.vx*(P.y-D.y)-D.vy*(P.x-D.x))/1000;if(dq<=cf.slash_reach-20&&dq>0&&iabs(cr2)<1000){a.act=A_MELEE;a.ax=ex;a.ay=ey;return a;}}if(world==
W_AGGR){const bool armed=g.d[k].st==D_HAND;if(P.st==S_FREE){if(d<=1300&& !wall_between(liveM,P.x,P.y,Me.x,Me.y)){a.act=A_MELEE;a.ax=dx;a.ay=dy;}else if(d<=(armed?4200:3000)&&P.cd==0&& !wall_between(
liveM,P.x,P.y,Me.x,Me.y)){a.act=A_DASH;a.ax=dx;a.ay=dy;}}else if(P.st==S_DASH&&P.timer>cf.dash_post&&P.timer<cf.dash_t+cf.dash_post&&d<=2150){a.act=A_MELEE;a.ax=dx;a.ay=dy;}if(!armed&&g.d[k].st==
D_GROUND&&d>2500){mx=g.d[k].x-P.x;my=g.d[k].y-P.y;}}if(mx||my){i64 ux,uy;if(scale_to(mx,my,1000,ux,uy)){const i64 sp=(P.st==S_FREE)?cf.run_v:cf.run_v*cf.throw_move/100;const i64 qx=P.x+ux*sp*2/1000,qy
=P.y+uy*sp*2/1000;if(cell_of_point(cf,g.M(),qx,qy,g.t+1)==C_PIT)ux=uy=0;mx=ux;my=uy;}}a.mx=mx;a.my=my;return a;}Action myAct(const Game&g,const Plan&pl,int i){Action a;const Player&P=g.p[me];if(pl.
type==P_RECALL){if(i==0||P.st==S_RECALL)a.act=A_RECALL;return a;}if(i==0){if(pl.type==P_THROW){a.act=A_THROW;a.ax=pl.ax;a.ay=pl.ay;}else if(pl.type==P_MELEE){a.act=A_MELEE;a.ax=pl.ax;a.ay=pl.ay;}else
if(pl.type==P_DASH||pl.type==P_DASHMELEE){a.act=A_DASH;a.ax=pl.ax;a.ay=pl.ay;}}if(pl.type==P_DASHMELEE&&i>0&&P.st==S_DASH&&P.timer>cf.dash_post&&P.timer<=cf.dash_t+cf.dash_post&&(cf.dash_t+cf.
dash_post-P.timer)>=pl.n&&pl.target>=0){const Player&Tg=g.p[pl.target];if(Tg.alive){const i64 sx=P.x+P.vx,sy=P.y+P.vy;a.act=A_MELEE;a.ax=Tg.x-sx;a.ay=Tg.y-sy;if(a.ax==0&&a.ay==0){a.ax=P.ax;a.ay=P.ay;}
return a;}}i64 mx=pl.mx,my=pl.my;if(pl.type==P_THROW&&(i==0||P.st==S_THROW))mx=my=0;if(pl.type==P_MELEE)mx=my=0;if(mx||my){i64 ux,uy;if(scale_to(mx,my,1000,ux,uy)){const i64 sp=(P.st==S_FREE)?cf.run_v
:cf.run_v*cf.throw_move/100;for(int k=1;k<=2;++k){const i64 qx=P.x+ux*sp*k/1000,qy=P.y+uy*sp*k/1000;if(cell_of_point(cf,g.M(),qx,qy,g.t+k)==C_PIT){ux=uy=0;break;}}mx=ux;my=uy;}}a.mx=mx;a.my=my;return
a;}double posval(const Game&g){const Player&P=g.p[me];const Dart&D=g.d[me];double v=0;const int cx=cell_index(P.x),cy=cell_index(P.y);if(cx<0||cy<0||cx>=nx||cy>=ny)return-500;const int c=cy*nx+cx;i64
zd=zoneDist[size_t(c)];if(zd<0){i64 best=1000000;for(int gc:goalCells)best=imin(best,ilen(cell_center(gc%nx)-P.x,cell_center(gc/nx)-P.y));zd=best*3/2+2000;}const i64 lf=life[size_t(c)];if(lf<INF_LIFE)
{const double deficit=double(zd)/double(cf.run_v)+25.0-double(lf-g.t);if(deficit>0)v-=10.0*deficit;}if(T>100)v-=double(zd)*0.004*std::min(1.0,double(T-100)/150.0);static const int ox[8]={1,1,0,-1,-1,-
1,0,1},oy[8]={0,1,1,1,0,-1,-1,-1};for(int i=0;i<8;++i)if(cell_of_point(cf,g.M(),P.x+ox[i]*450,P.y+oy[i]*450,g.t+12)==C_PIT)v-=4;const bool armedMe=D.st==D_HAND;if(D.st==D_GROUND||D.st==D_RISE){const
i64 eu=ilen(D.x-P.x,D.y-P.y);const int pd=dartNoSrc? -1:dartDist[size_t(c)];if(pd<0)v-=0.03*double(eu*3/2+3000);else v-=0.03*double(pd)+0.01*double(eu);if(D.st==D_RISE)v+=9.0*double(cf.recall_pre-P.
timer);}else if(D.st==D_CALL){v+=9.0*double(cf.recall_pre)-0.03*3000-0.01*double(ilen(D.x-P.x,D.y-P.y));}else if(D.st!=D_HAND){v-=10;}bool nearEnemy=false;for(int k=0;k<N;++k){if(k==me|| !g.p[k].alive
)continue;if(g.p[k].unknown){if(!is_mate(info(),k)&&T-lastT[k]<160){const i64 d=ilen(lastX[k]-P.x,lastY[k]-P.y);v-=(lastArmed[k]?90.0:30.0)*std::max(0.0,std::min(1.0,double(4200-d)/2500.0));}continue;
}const Player&Q=g.p[k];const i64 d=ilen(Q.x-P.x,Q.y-P.y);if(is_mate(info(),k)){if(d<1500)v-=20.0*double(1500-d)/1500.0;continue;}if(d<cf.see_r)nearEnemy=true;const bool los= !wall_between(liveM,P.x,P.
y,Q.x,Q.y);const bool armedOpp=g.d[k].st==D_HAND;if(armedOpp){if(los){v-=(duel?120.0:150.0)*std::max(0.0,std::min(1.0,double(5600-d)/3200.0));if(!armedMe)v-=150.0*std::max(0.0,std::min(1.0,double(6800
-d)/3000.0));}if(armedMe&&duel)v-=0.004*double(imax(0,d-6000));}else{if(armedMe){v-=0.012*double(imax(0,d-2800));v-=50.0*std::max(0.0,std::min(1.0,double(1900-d)/900.0));}else{v-=50.0*std::max(0.0,std
::min(1.0,double(2000-d)/1000.0));}}}if(!nearEnemy&&P.expose==0&& !dart_flying(D.st)&&D.st!=D_RISE&&cell_of_point(cf,g.M(),P.x,P.y,g.t)==C_GRASS)v+=12;return v;}void rollout(const Game&g0,const Plan&
pl,int world,int H,Res&r,bool wantPos){Game g=g0;Action acts[MAXP];r=Res();for(int i=0;i<H;++i){for(int k=0;k<N;++k)acts[k]=(k==me)?myAct(g,pl,i):oppPolicy(g,k,world);i64 dx0[MAXP],dy0[MAXP];int dst0[
MAXP];for(int k=0;k<N;++k){dx0[k]=g.d[k].x;dy0[k]=g.d[k].y;dst0[k]=int(g.d[k].st);}const i64 mpx=g.p[me].x,mpy=g.p[me].y;g.over=false;g.step(acts);++simSteps;if(wantPos){const i64 R=cf.body_r+cf.
dart_r;for(int k=0;k<N;++k){if(k==me|| !dart_flying(dst0[k]))continue;const i64 ax0=dx0[k]-mpx,ay0=dy0[k]-mpy,ax1=g.d[k].x-g.p[me].x,ay1=g.d[k].y-g.p[me].y;if(dst0[k]==D_OUT){if(seg_near_origin(ax0,
ay0,ax1,ay1,R+130))r.near3=true;}else{if(seg_near_origin(ax0,ay0,ax1,ay1,R+250))r.near2=true;else if(seg_near_origin(ax0,ay0,ax1,ay1,R+550))r.near1=true;}}}if(i<26){r.x[i]=g.p[me].x;r.y[i]=g.p[me].y;}
r.n=i+1;if(g.p[me].st==S_STUN)r.stunned=true;if(pl.target>=0&&g.p[pl.target].st==S_STUN&&g.p[pl.target].kicked_by==me)r.tstun=true;if(!g.p[me].alive){r.dead=true;r.deadStep=i;break;}}if(!r.dead&&g.p[
me].st==S_STUN){for(int e=0;e<13&&g.p[me].alive&&g.p[me].st==S_STUN;++e){for(int k=0;k<N;++k)acts[k]=(k==me)?Action():oppPolicy(g,k,world);g.over=false;g.step(acts);++simSteps;}if(!g.p[me].alive){r.
dead=true;r.deadStep=H;}}for(int k=0;k<N;++k){if(k==me)continue;if(is_mate(info(),k)){if(g0.p[k].alive&& !g.p[k].alive&&g.p[k].killer==me)++r.mateKills;continue;}if(g0.p[k].alive&& !g.p[k].alive&&g.p[
k].killer==me){++r.kills;if(k==pl.target)r.tkill=true;}}if(!r.dead&&wantPos)r.pos=posval(g);}void recon(const Obs&o,int world,Game&g){g=Game(info(),o);const i64 t0=imax(0,T-cf.delay);g.t=t0;g.p[me]=hp
[t0];g.p[me].team=info().team[me];g.p[me].px=g.p[me].x;g.p[me].py=g.p[me].y;g.d[me]=hd[t0];Action acts[MAXP];if(world==W_CONT)for(int k=0;k<N;++k){otx[k][0]=g.p[k].x;oty[k][0]=g.p[k].y;}for(i64 s=t0;s
<T;++s){for(int k=0;k<N;++k)acts[k]=(k==me)?ha[s]:oppPolicy(g,k,world);g.over=false;g.step(acts);++simSteps;if(world==W_CONT)for(int k=0;k<N;++k){otx[k][s+1-t0]=g.p[k].x;oty[k][s+1-t0]=g.p[k].y;}}
Player m=o.me();m.team=info().team[me];m.px=m.x;m.py=m.y;g.p[me]=m;g.d[me]=o.my_dart();g.over=false;}void buildPhantoms(const Obs&o){phs.clear();const i64 t0=imax(0,T-cf.delay);const Game&g=gw[W_CONT]
;const Map&M=info().M();for(int k=0;k<N;++k){if(k==me||is_mate(info(),k)|| !o.p[k].alive|| !o.p[k].vis)continue;if(o.d[k].st!=D_HAND||o.p[k].st!=S_FREE)continue;for(i64 s=t0;s<=T+3;++s){i64 rx,ry;
const i64 idx=s+1-t0;if(idx<=T-t0){rx=otx[k][idx];ry=oty[k][idx];}else{rx=g.p[k].x+g.p[k].vx*(s+1-T);ry=g.p[k].y+g.p[k].vy*(s+1-T);}const i64 u=imax(0,s-cf.delay);const i64 pmx=hp[u].x,pmy=hp[u].y;i64
vmx=hp[u].vx,vmy=hp[u].vy;if(hp[u].st!=S_FREE){vmx=vmy=0;}const i64 dnow=ilen(pmx-rx,pmy-ry);if(dnow>cf.see_r&&hp[u].expose==0&& !dart_flying(hd[u].st)&&hd[u].st!=D_RISE&&cell_of_point(cf,M,pmx,pmy,u)
==C_GRASS)continue;for(int type=0;type<2;++type){i64 ax=0,ay=0;bool ok=false;if(type==0){for(int n=1;n<=12;++n){const i64 j=(s+2+n)-u;const i64 px=pmx+vmx*j,py=pmy+vmy*j;if(cum[n]+400>=ilen(px-rx,py-
ry)){ax=px-rx;ay=py-ry;ok=true;break;}}}else{ax=pmx-rx;ay=pmy-ry;ok=(vmx||vmy)&&dnow<=cf.range+600;}if(!ok)continue;i64 ux,uy;if(!scale_to(ax,ay,1000,ux,uy))continue;i64 maxd=cf.range,hx,hy;if(
seg_wall(liveM,rx,ry,rx+ux*cf.range/1000,ry+uy*cf.range/1000,hx,hy))maxd=ilen(hx-rx,hy-ry);double w=type==0?0.04:0.02;if(dnow>5000)w*=0.6;phs.push_back(Ph{rx,ry,ux,uy,maxd,s,w});}}}}double phantomPen(
const Res&r,i64 sx,i64 sy){double pen=0;const i64 R=cf.body_r+cf.dart_r+30;for(const Ph&ph:phs){for(int n=1;n<=12;++n){const int i=int(ph.s+1+n-T);if(i<0)continue;if(i>=r.n||i>=26)break;i64 a0=cum[n-1
],a1=cum[n];if(a0>=ph.maxd)break;if(a1>ph.maxd)a1=ph.maxd;const i64 d0x=ph.rx+ph.ux*a0/1000,d0y=ph.ry+ph.uy*a0/1000;const i64 d1x=ph.rx+ph.ux*a1/1000,d1y=ph.ry+ph.uy*a1/1000;const i64 c0x=i==0?sx:r.x[
i-1],c0y=i==0?sy:r.y[i-1];if(seg_near_origin(d0x-c0x,d0y-c0y,d1x-r.x[i],d1y-r.y[i],R)){pen+=ph.w;break;}}}return pen*1000.0;}bool workUp(i64 cap)const{return simSteps*N>cap;}double scorePlan(const
Plan&pl,const Player&M0,int H){Res rc,ra;rollout(gw[W_CONT],pl,W_CONT,H,rc,true);double s=0;const Game&gn=gw[W_CONT];const double wA=duel?0.4:0.3;for(int k:tg){if(ilen(gn.p[k].x-M0.x,gn.p[k].y-M0.y)>(
N>4?4500:6500))continue;aggrOnly=k;rollout(gw[W_AGGR],pl,W_AGGR,H,ra,false);if(ra.dead)s+=wA*(-1000.0+20.0*ra.deadStep);else if(ra.stunned)s-=wA*300.0;}aggrOnly= -1;if(pl.type==P_DASH&& !rc.dead&&(rc.
near1||rc.near2))s-=200;if(pl.type==P_DASH&& !rc.dead&&rc.n>6){for(int k:tg){if(gn.d[k].st!=D_HAND)continue;const i64 d=ilen(gn.p[k].x-rc.x[5],gn.p[k].y-rc.y[5]);if(d<3900&& !wall_between(liveM,gn.p[k
].x,gn.p[k].y,rc.x[5],rc.y[5]))s-=250;}}if(rc.dead)s+=0.6*(-1000.0+5.0*rc.deadStep);else{s+=rc.pos;if(rc.near2)s-=260;else if(rc.near1)s-=100;if(rc.near3)s-=80;}s+=300.0*rc.kills;s-=phantomPen(rc,M0.x
,M0.y);return s;}Action decide(const Obs&o){cpu0=thread_cpu_100ns();simSteps=0;T=o.t;Action out;if(T>=MAXT-2)return out;hp[T]=o.me();hd[T]=o.my_dart();ha[T]=out;const Player M0=o.me();const Dart D0=o.
my_dart();if(!M0.alive)return out;{const i64 tt=T-cf.delay;if(tt>=0)for(int k=0;k<N;++k){if(k==me|| !o.p[k].alive|| !o.p[k].vis|| !prv[k][tt])continue;const i64 err=ilen(o.p[k].x-prx[k][tt],o.p[k].y-
pry[k][tt]);acc[k]=0.92*acc[k]+0.08*(err<650?1.0:0.0);}}for(int k=0;k<N;++k)if(k!=me&&o.p[k].alive&&o.p[k].vis){lastX[k]=o.p[k].x;lastY[k]=o.p[k].y;lastT[k]=T;}for(int k=0;k<N;++k)lastArmed[k]=o.d[k].
st==D_HAND;nEval=0;updateZone(T);updateDartDist(D0,T);const bool freeSt=M0.st==S_FREE;const bool dashMove=M0.st==S_DASH&&M0.timer>cf.dash_post&&M0.timer<=cf.dash_t+cf.dash_post;const bool canMove=
freeSt||M0.st==S_THROW||M0.st==S_THROWN||M0.st==S_RECALL;if(!canMove&& !dashMove)return out;const bool attackPhase=freeSt||dashMove;const int nW=attackPhase?6:1;for(int w=0;w<nW;++w)recon(o,w,gw[w]);
gw[W_AGGR]=gw[W_CONT];const Game&g0=gw[W_CONT];tg.clear();for(int k=0;k<N;++k)if(k!=me&& !is_mate(info(),k)&&g0.p[k].alive&& !g0.p[k].unknown)tg.push_back(k);const bool armed=D0.st==D_HAND;if(
attackPhase&& !tg.empty()){for(int w=0;w<6;++w){Game g=gw[w];Action acts[MAXP];for(int k:tg){tpx[w][k][0]=g.p[k].x;tpy[w][k][0]=g.p[k].y;}for(int j=1;j<=15;++j){for(int k=0;k<N;++k)acts[k]=(k==me)?
Action():oppPolicy(g,k,w);g.over=false;g.step(acts);++simSteps;for(int k:tg){tpx[w][k][j]=g.p[k].x;tpy[w][k][j]=g.p[k].y;}}}for(int k:tg)if(T+6<MAXT&&o.p[k].st==S_FREE){prx[k][T+6]=tpx[W_CONT][k][6];
pry[k][T+6]=tpy[W_CONT][k][6];prv[k][T+6]=true;}auto setW=[&](int k){const double wc=std::max(0.15,std::min(0.75,acc[k]));ww[0]=wc;for(int w=1;w<6;++w)ww[w]=(1.0-wc)/5.0;};{i64 sx=M0.x,sy=M0.y;if(
dashMove){sx+=M0.vx;sy+=M0.vy;}double bestCov=0;Plan bestPl;for(int k:tg){const i64 ex=tpx[W_CONT][k][2]-sx,ey=tpy[W_CONT][k][2]-sy;if(ilen(ex,ey)>1900)continue;Plan pl;pl.type=P_MELEE;pl.ax=ex;pl.ay=
ey;pl.target=k;if(ex==0&&ey==0){pl.ax=1000;}setW(k);double cov=0,dead=0,covKill=0;for(int w=0;w<6;++w){Res r;rollout(gw[w],pl,w,armed?3:15,r,false);if(armed?r.tkill:(r.tstun||r.tkill))cov+=ww[w];if(r.
tkill)covKill+=ww[w];if(r.dead)dead+=ww[w];}cov-=dead*0.5;if(!armed){if(covKill>=0.3)cov=1.0+covKill;else if(!(duel&& !dashMove&&cov>=0.62))cov=0;}if(cov>bestCov){bestCov=cov;bestPl=pl;}}const double
thr=dashMove?(armed?0.45:0.62):0.5;if(bestCov>=thr){out=myAct(g0,bestPl,0);ha[T]=out;return out;}}if(dashMove){ha[T]=out;return out;}if(armed){bool allUnarmed=true;for(int k:tg)if(g0.d[k].st==D_HAND)
allUnarmed=false;double bestCov=0;Plan bestPl;for(int k:tg){if(workUp(7000))break;i64 aimx[3],aimy[3];int na=0,nhit[3]={0,0,0};setW(k);for(int wi=0;wi<2;++wi){const int w=wi==0?W_CONT:W_STOP;for(int n
=1;n<=12;++n){const i64 px=tpx[w][k][n+2],py=tpy[w][k][n+2];if(cum[n]+400>=ilen(px-M0.x,py-M0.y)){i64 ux,uy;if(scale_to(px-M0.x,py-M0.y,1000,ux,uy)&& !wall_between(liveM,M0.x,M0.y,px,py)){aimx[na]=ux;
aimy[na]=uy;nhit[na]=n;++na;}break;}}}if(na==2){if(iabs(aimx[0]-aimx[1])+iabs(aimy[0]-aimy[1])<40)na=1;else{aimx[2]=aimx[0]+aimx[1];aimy[2]=aimy[0]+aimy[1];nhit[2]=std::max(nhit[0],nhit[1]);na=3;}}for
(int ai=0;ai<na;++ai){Plan pl;pl.type=P_THROW;pl.ax=aimx[ai];pl.ay=aimy[ai];pl.target=k;const int H=std::min(18,nhit[ai]+5);double cov=0;bool deadC=false;for(int w=0;w<6;++w){Res r;rollout(gw[w],pl,w,
H,r,false);if(r.kills>0)cov+=ww[w]*(r.tkill?1.0:0.8);if(r.mateKills>0)cov-=1.0;if(r.dead&&w==W_CONT)deadC=true;}if(deadC)cov-=0.35;if(cov>bestCov){bestCov=cov;bestPl=pl;}}}const double thr=allUnarmed?
0.33:0.45;if(bestCov>=thr){out=myAct(g0,bestPl,0);ha[T]=out;return out;}}if(armed&&M0.cd==0&& !workUp(7500)){double bestCov=0;Plan bestPl;for(int k:tg){setW(k);for(int n=1;n<=2;++n){const int jj=4+n;
const i64 ex=tpx[W_CONT][k][jj]-M0.x,ey=tpy[W_CONT][k][jj]-M0.y;const i64 dd=ilen(ex,ey);if(n==1&&(dd<1300||dd>2700))continue;if(n==2&&(dd<=2700||dd>3400))continue;Plan pl;pl.type=P_DASHMELEE;pl.ax=ex
;pl.ay=ey;pl.n=n;pl.target=k;double cov=0;bool bad=false;for(int w=0;w<6;++w){Res r;rollout(gw[w],pl,w,5+n,r,false);if(r.dead){if(w==W_CONT)bad=true;continue;}if(r.tkill)cov+=ww[w];}if(bad)continue;if
(cov>bestCov){bestCov=cov;bestPl=pl;}}}if(bestCov>=0.62){out=myAct(g0,bestPl,0);ha[T]=out;return out;}}}buildPhantoms(o);const int H=N>4?10:14;double bestS= -1e18;Plan bestPl;const i64 vl=ilen(M0.vx,
M0.vy);bool threat=false;for(int k:tg){if(g0.d[k].st!=D_HAND)continue;if(ilen(g0.p[k].x-M0.x,g0.p[k].y-M0.y)<7500&& !wall_between(liveM,g0.p[k].x,g0.p[k].y,M0.x,M0.y))threat=true;}for(int k=0;k<N;++k)
{if(k==me||is_mate(info(),k)|| !o.p[k].alive||o.p[k].vis)continue;if(lastArmed[k]&&T-lastT[k]<240&&ilen(lastX[k]-M0.x,lastY[k]-M0.y)<7000)threat=true;}if(!threat)holdLeft=0;const bool haveHold=threat
&&(holdX||holdY);auto consider=[&](const Plan&pl,double bonus){if(++nEval>13&&workUp(9500))return;double s=scorePlan(pl,M0,H)+bonus+rnd()*3.0;if(threat&&pl.type==P_MOVE){if(!pl.mx&& !pl.my)s-=HOLD_B*
0.7;else if(haveHold){const double c=double(pl.mx*holdX+pl.my*holdY)/1.0e6;if(holdLeft>0)s+=HOLD_B*std::max(0.0,c);else s-=HOLD_B*std::max(0.0,(c-0.3)/0.7);}}if(pl.type==P_MOVE&&vl>=20&&(pl.mx||pl.my)
){const double c=double(pl.mx*M0.vx+pl.my*M0.vy)/(1000.0*double(vl));s-=5.0*(1.0-c);}if(s>bestS){bestS=s;bestPl=pl;}};static const int DX[12]={1000,866,500,0,-500,-866,-1000,-866,-500,0,500,866};
static const int DY[12]={0,500,866,1000,866,500,0,-500,-866,-1000,-866,-500};{Plan pl;consider(pl,0);}for(int i=0;i<12;++i){Plan pl;pl.mx=DX[i];pl.my=DY[i];consider(pl,0);}if(M0.st==S_RECALL){Plan pl;
pl.type=P_RECALL;consider(pl,0);}if(freeSt){if(cf.recall&&D0.st==D_GROUND){const int cx=cell_index(M0.x),cy=cell_index(M0.y);int pd= -1;if(!dartNoSrc&&cx>=0&&cy>=0&&cx<nx&&cy<ny)pd=dartDist[size_t(cy)
*nx+cx];bool allow=pd<0||pd>5500;for(int k:tg)if(g0.d[k].st==D_HAND&&ilen(g0.p[k].x-D0.x,g0.p[k].y-D0.y)<5000)allow=true;if(allow){Plan pl;pl.type=P_RECALL;consider(pl,0);}}if(armed){for(int k:tg){
const Dart&E=g0.d[k];if(!dart_flying(E.st))continue;i64 qx=E.x,qy=E.y;if(E.st==D_OUT){const i64 sl=imin(dart_step_len(cf,E),E.left);qx+=E.vx*sl/1000;qy+=E.vy*sl/1000;}else{qx+=E.vx;qy+=E.vy;}const i64
dd=ilen(qx-M0.x,qy-M0.y);if(dd>1500||dd<300)continue;Plan pl;pl.type=P_MELEE;pl.ax=qx-M0.x;pl.ay=qy-M0.y;consider(pl,-5);}}if(M0.cd==0&& !workUp(8000)){for(int i=0;i<12;i+=(N>4?3:1)){if(i%3==1&&N>2)
continue;Plan pl;pl.type=P_DASH;pl.ax=DX[i];pl.ay=DY[i];pl.mx=DX[i];pl.my=DY[i];consider(pl,-40);if(workUp(8500))break;}}}if(threat&&bestPl.type==P_MOVE&&(bestPl.mx||bestPl.my)){const double c=(holdX
||holdY)?double(bestPl.mx*holdX+bestPl.my*holdY)/1.0e6: -1.0;if(holdLeft<=0||c<0.7){holdX=bestPl.mx;holdY=bestPl.my;holdLeft=HOLD_MIN+int(rnd()*HOLD_RND);}else{--holdLeft;}}else{holdLeft=0;holdX=holdY
=0;}out=myAct(g0,bestPl,0);ha[T]=out;return out;}};}
namespace policy_opus{using namespace dart;namespace{const int HIST=1100;const int H=16;const int OPP_STEPS=30;i64 DX16[16],DY16[16];i64 CUM[64];int CUMN=0;struct LT{i64 x[OPP_STEPS+2],y[OPP_STEPS+2];
bool dead=false;};struct Scen{LT tr;double w;};struct Plan{int type=0;i64 dx=0,dy=0;int K=0;i64 ax=0,ay=0;int meleeAt= -1;double bonus=0;double score=0;};struct HDart{i64 s0;int len;i64 x[24],y[24];
double w;};}struct Bot{Config cf;int me=0,N=2;Player hp[HIST];Dart hd[HIST];Action ha[HIST];bool hv[HIST];i64 lsx[MAXP],lsy[MAXP],lst[MAXP];double armedSteps[MAXP]={0,0,0,0,0,0,0,0},nThrows[MAXP]={0,0
,0,0,0,0,0,0};i64 prevSt[MAXP]={0,0,0,0,0,0,0,0};double thrScale[MAXP]={1,1,1,1,1,1,1,1};std::vector<int>safeField;int nx=0,ny=0;i64 cpu0=0;u64 rng=0x9E3779B97F4A7C15ULL;std::vector<Scen>scen[MAXP];
i64 T=0,t0=0;Obs ob;u64 nextRand(){rng^=rng<<13;rng^=rng>>7;rng^=rng<<17;return rng;}void init(const GameInfo&gi){cf=gi.cfg;me=gi.seat;N=gi.n;nx=gi.M().nx;ny=gi.M().ny;rng^=u64(me+1)*
0x2545F4914F6CDD1DULL;for(int i=0;i<16;++i){const double a=i*3.14159265358979/8.0;DX16[i]=llround(std::cos(a)*1000);DY16[i]=llround(std::sin(a)*1000);}{i64 c=0,left=cf.range;CUM[0]=0;int k=0;while(
left>0&&k<60){const i64 sp=std::max(cf.dart_vmin,cf.dart_v-k*cf.dart_dec);const i64 m=std::min(sp,left);c+=m;left-=m;++k;CUM[k]=c;}CUMN=k;}for(int i=0;i<MAXP;++i){lsx[i]=gi.spx[i];lsy[i]=gi.spy[i];lst
[i]=0;}std::memset(hv,0,sizeof hv);const Map&M=gi.M();int maxw= -1;bool never=false;for(int y=0;y<ny;++y)for(int x=0;x<nx;++x){const int c=M.at(x,y);if(c==C_PIT||c==C_WALL)continue;const int w=M.wave(
x,y);if(w<0)never=true;else maxw=std::max(maxw,w);}safeField.assign(size_t(nx)*ny,999);std::vector<int>q;for(int y=0;y<ny;++y)for(int x=0;x<nx;++x){const int c=M.at(x,y);if(c==C_PIT||c==C_WALL)
continue;const int w=M.wave(x,y);if((never&&w<0)||(!never&&w==maxw)){safeField[size_t(y)*nx+x]=0;q.push_back(y*nx+x);}}for(size_t h=0;h<q.size();++h){const int id=q[h],x=id%nx,y=id/nx;const int dd=
safeField[size_t(id)];static const int ddx[4]={1,-1,0,0},ddy[4]={0,0,1,-1};for(int k=0;k<4;++k){const int a=x+ddx[k],b=y+ddy[k];if(!M.inside(a,b))continue;const int c=M.at(a,b);if(c==C_PIT||c==C_WALL)
continue;if(safeField[size_t(b)*nx+a]<=dd+1)continue;safeField[size_t(b)*nx+a]=dd+1;q.push_back(b*nx+a);}}}int safeAt(i64 x,i64 y)const{const int cx=cell_index(x),cy=cell_index(y);if(cx<0||cy<0||cx>=
nx||cy>=ny)return 60;const int v=safeField[size_t(cy)*nx+cx];return v>60?60:v;}bool cpuOver(i64 lim100ns)const{const i64 c=thread_cpu_100ns();if(cpu0<0||c<0)return false;return c-cpu0>=lim100ns;}
Action predictAct(const Game&g,int k)const{Action a;const Player&P=g.p[k];if(!P.alive||P.unknown)return a;if(P.st==S_FREE||P.st==S_THROW||P.st==S_THROWN){if(ilen(P.vx,P.vy)>=30)scale_to(P.vx,P.vy,1000
,a.mx,a.my);}return a;}Game reconstruct(const Obs&o){const GameInfo&gi=info();Game g(gi,o);if(T>t0&&hv[t0]){g.t=t0;Player P=hp[t0];P.team=gi.team[me];P.px=P.x;P.py=P.y;P.unknown=0;g.p[me]=P;g.d[me]=hd
[t0];for(i64 s=t0;s<T;++s){Action acts[MAXP];for(int k=0;k<N;++k)acts[k]=(k==me)?ha[s%HIST]:predictAct(g,k);g.step(acts);g.over=false;}for(int k=0;k<N;++k){if(k==me)continue;if(o.p[k].alive&& !g.p[k].
alive){g.p[k].alive=1;g.p[k].st=S_FREE;g.p[k].timer=0;}}Player Q=o.p[me];Q.team=gi.team[me];Q.px=Q.x;Q.py=Q.y;g.p[me]=Q;g.d[me]=o.d[me];g.t=T;}g.over=false;return g;}void genOpp(const Player&P,int
steps,int pol,i64 dx,i64 dy,int reactJ,i64 lx,i64 ly,i64 ux,i64 uy,LT&out)const{const GameInfo&gi=info();const Map&M=gi.M();i64 x=P.x,y=P.y,vx=P.vx,vy=P.vy;i64 st=P.st,tm=P.timer;const i64 ax=P.ax,ay=
P.ay;out.dead=false;for(int j=0;j<steps;++j){out.x[j]=x;out.y[j]=y;int ctrl;if(st==S_FREE||st==S_RECALL)ctrl=1;else if(st==S_THROW||st==S_THROWN)ctrl=2;else if(st==S_DASH)ctrl=(tm>cf.dash_post&&tm<=cf
.dash_t+cf.dash_post)?3:0;else if(st==S_STUN)ctrl=4;else ctrl=0;if(ctrl==3){i64 mvx=rdiv(ax*cf.dash_v,UNIT),mvy=rdiv(ay*cf.dash_v,UNIT);move_body(M,cf.body_r,x,y,mvx,mvy);if(tm==cf.dash_post+1){vx=
rdiv(mvx*cf.run_v,imax(1,cf.dash_v));vy=rdiv(mvy*cf.run_v,imax(1,cf.dash_v));}else{vx=mvx;vy=mvy;}}else if(ctrl==4){i64 mvx=vx,mvy=vy;move_body(M,cf.body_r,x,y,mvx,mvy);vx=rdiv(mvx*cf.kick_keep,1000);
vy=rdiv(mvy*cf.kick_keep,1000);}else{i64 tvx=0,tvy=0;if(ctrl==1||ctrl==2){const i64 sp=ctrl==1?cf.run_v:rdiv(cf.run_v*cf.throw_move,100);i64 ddx=0,ddy=0;if(reactJ>=0&&j>=reactJ){const i64 px1= -uy,py1
=ux;const i64 side=(x-lx)*px1+(y-ly)*py1+3*(vx*px1+vy*py1);if(side>=0){ddx=px1;ddy=py1;}else{ddx= -px1;ddy= -py1;}}else if(pol==0){if(ilen(P.vx,P.vy)>=30){ddx=P.vx;ddy=P.vy;}}else if(pol==2){ddx=dx;
ddy=dy;}if(ddx||ddy)scale_to(ddx,ddy,sp,tvx,tvy);}i64 dvx=tvx-vx,dvy=tvy-vy;cap_len(dvx,dvy,cf.acc);i64 nvx=vx+dvx,nvy=vy+dvy;i64 nx2=x,ny2=y;move_body(M,cf.body_r,nx2,ny2,nvx,nvy);if((ctrl==1||ctrl==
2)&& !standable(gi,nx2,ny2,t0+j+6)){vx=vy=0;}else{x=nx2;y=ny2;vx=nvx;vy=nvy;}}if(st!=S_FREE&&st!=S_RECALL){if(--tm<=0){if(st==S_THROW){st=S_THROWN;tm=cf.throw_post;}else if(st==S_SLASH){st=S_SLASHED;
tm=cf.slash_post;}else if(st==S_KICK){st=S_KICKED;tm=cf.kick_post;}else{st=S_FREE;tm=0;}}}}out.x[steps]=x;out.y[steps]=y;}void buildScen(int k,const Obs&o,i64 lx,i64 ly){scen[k].clear();const Player&P
=o.p[k];if(!P.alive|| !P.vis)return;i64 ux=P.x-lx,uy=P.y-ly;if(!scale_to(ux,uy,UNIT,ux,uy)){ux=1000;uy=0;}const int steps=OPP_STEPS;const int reactJ=int(T+cf.delay+1-t0);for(int r=0;r<2;++r){const int
rj=r?reactJ: -1;const double f=r?1.1:0.9;Scen s;genOpp(P,steps,0,0,0,rj,lx,ly,ux,uy,s.tr);s.w=2.0*f;scen[k].push_back(s);genOpp(P,steps,1,0,0,rj,lx,ly,ux,uy,s.tr);s.w=0.6*f;scen[k].push_back(s);for(
int d=0;d<16;d+=2){genOpp(P,steps,2,DX16[d],DY16[d],rj,lx,ly,ux,uy,s.tr);s.w=0.17*f;scen[k].push_back(s);}}}int dartPath(i64 rx,i64 ry,i64 ux,i64 uy,i64*px,i64*py,int maxn)const{const Map&M=info().M()
;px[0]=rx;py[0]=ry;int n=1;const i64 ex=rx+rdiv(ux*CUM[CUMN],UNIT),ey=ry+rdiv(uy*CUM[CUMN],UNIT);i64 hx=0,hy=0;const bool hw=seg_wall(M,rx,ry,ex,ey,hx,hy);const i64 hd=hw?ilen(hx-rx,hy-ry):(1LL<<60);
for(int j=1;j<=CUMN&&n<maxn;++j){if(CUM[j]>=hd){px[n]=hx;py[n]=hy;++n;return-n;}px[n]=rx+rdiv(ux*CUM[j],UNIT);py[n]=ry+rdiv(uy*CUM[j],UNIT);++n;}for(int h=0;h<cf.dart_hang&&n<maxn;++h){px[n]=px[n-1];
py[n]=py[n-1];++n;}return n;}double throwProb(int k,i64 rx,i64 ry,i64 ux,i64 uy)const{if(scen[k].empty())return 0;i64 px[24],py[24];int n=dartPath(rx,ry,ux,uy,px,py,24);if(n<0)n= -n;const i64 R=cf.
body_r+cf.dart_r;double hit=0,tot=0;for(const Scen&s:scen[k]){tot+=s.w;bool h=false;for(int j=1;j<n;++j){const i64 a=T+1+j-t0;if(a+1>OPP_STEPS)break;if(seg_near_origin(px[j-1]-s.tr.x[a],py[j-1]-s.tr.y
[a],px[j]-s.tr.x[a+1],py[j]-s.tr.y[a+1],R)){h=true;break;}}if(h)hit+=s.w;}return tot>0?hit/tot:0;}double meleeProb(int k,int at,i64 mx,i64 my,i64 ux,i64 uy,bool kick,double*pitFrac)const{if(scen[k].
empty())return 0;const GameInfo&gi=info();const i64 reach=kick?cf.kick_reach:cf.slash_reach;const i64 cs=kick?cf.kick_cos:cf.slash_cos;const i64 a=T+at+2-t0;if(a>OPP_STEPS)return 0;if(kick){const
Player&Q=ob.p[k];if(Q.st==S_STUN&&T+at+1<=t0+Q.timer+1)return 0;if(Q.st==S_FREE&&Q.timer>0&&T+at+1<=t0+Q.timer)return 0;}double hit=0,tot=0,pit=0;for(const Scen&s:scen[k]){tot+=s.w;const i64 dx=s.tr.x
[a]-mx,dy=s.tr.y[a]-my;const i64 dd=dx*dx+dy*dy;if(dd>reach*reach)continue;const i64 dl=isqrt(dd);if(dl>cf.body_r&&(dx*ux+dy*uy)*1000<cs*dl*UNIT)continue;if(wall_between(gi.M(),mx,my,s.tr.x[a],s.tr.y[
a]))continue;hit+=s.w;if(kick&&pitFrac){i64 kx,ky;if(!scale_to(dx,dy,cf.kick_v,kx,ky))scale_to(ux,uy,cf.kick_v,kx,ky);i64 x=s.tr.x[a],y=s.tr.y[a];for(int st=0;st<cf.kick_stun;++st){i64 vx=kx,vy=ky;
move_body(gi.M(),cf.body_r,x,y,vx,vy);kx=rdiv(vx*cf.kick_keep,1000);ky=rdiv(vy*cf.kick_keep,1000);}if(!standable(gi,x,y,T+at+1+cf.kick_stun))pit+=s.w;}}if(pitFrac)*pitFrac=tot>0?pit/tot:0;return tot>0
?hit/tot:0;}std::vector<HDart>hdarts;struct OppT{int k;LT tr;i64 freeAt;bool armed;i64 cd;double base;};std::vector<OppT>oppT;void buildThreats(const Obs&o,const Game&now){hdarts.clear();oppT.clear();
const GameInfo&gi=info();for(int k=0;k<N;++k){if(k==me||is_mate(gi,k)|| !o.p[k].alive)continue;const Dart&D=o.d[k];bool armed=D.st==D_HAND;Player P=o.p[k];if(!P.vis){if(T-lst[k]>60)continue;P=Player()
;P.x=lsx[k];P.y=lsy[k];P.st=S_FREE;}if(!armed&&armT[k]<=T+10)armed=true;if(!armed)continue;const i64 dist0=ilen(P.x-o.me().x,P.y-o.me().y);if(dist0>10500)continue;LT tr;genOpp(P,OPP_STEPS,0,0,0,-1,0,0
,0,0,tr);i64 freeAt=t0;if(P.st!=S_FREE&&P.st!=S_RECALL){i64 extra=P.timer;if(P.st==S_THROW)extra+=cf.throw_post;if(P.st==S_SLASH)extra+=cf.slash_post;if(P.st==S_KICK)extra+=cf.kick_post;freeAt=t0+
extra;}freeAt=std::max(freeAt,armT[k]);const double base=(dist0<5000?0.11:dist0<7500?0.08:0.05)*thrScale[k];{OppT ot;ot.k=k;ot.tr=tr;ot.freeAt=freeAt;ot.armed=true;ot.cd=P.cd;ot.base=base;oppT.
push_back(ot);}for(i64 tau=std::max(freeAt,t0);tau<=T+3;++tau){const i64 j1=tau+1-t0;if(j1<0||j1>OPP_STEPS)continue;const i64 rx=tr.x[j1],ry=tr.y[j1];i64 sv=tau-cf.delay;if(sv<0)sv=0;if(sv>T)sv=T;
const Player&Ms=(sv==T)?o.me():hp[sv%HIST];if(!hv[sv%HIST]&&sv!=T)continue;for(int aim=0;aim<3;++aim){i64 txp=Ms.x,typ=Ms.y;const i64 dd=ilen(txp-rx,typ-ry);int fl=1;while(fl<CUMN&&CUM[fl]<dd-300)++fl
;if(aim==1){const i64 lead=fl+2+cf.delay;txp+=Ms.vx*lead;typ+=Ms.vy*lead;}else if(aim==2){const i64 lead=(fl+2+cf.delay)/2;txp+=Ms.vx*lead;typ+=Ms.vy*lead;}i64 ux=txp-rx,uy=typ-ry;if(!scale_to(ux,uy,
UNIT,ux,uy))continue;HDart h;h.s0=tau+1;int n=dartPath(rx,ry,ux,uy,h.x,h.y,20);if(n<0)n= -n;h.len=n;h.w=base*(aim==0?0.9:aim==1?1.2:0.9);hdarts.push_back(h);}}}}struct RDart{i64 x[OPP_STEPS+2],y[
OPP_STEPS+2];int start=0,len=0;double w=0;bool caught=false;};std::vector<RDart>rdarts;i64 armT[MAXP];void simDartLight(Dart D,const LT&owner,int startJ,RDart&out)const{const Map&M=info().M();int j=
startJ;out.start=startJ;out.caught=false;for(;j<OPP_STEPS;++j){out.x[j]=D.x;out.y[j]=D.y;const i64 x0=D.x,y0=D.y;i64 x1=x0,y1=y0;bool end=false;if(D.st==D_OUT){const i64 spd=imax(cf.dart_vmin,cf.
dart_v-D.age*cf.dart_dec);const i64 m1=imin(spd,D.left);x1=x0+rdiv(D.vx*m1,UNIT);y1=y0+rdiv(D.vy*m1,UNIT);D.left-=m1;++D.age;i64 hx,hy;if(seg_wall(M,x0,y0,x1,y1,hx,hy)){x1=hx;y1=hy;end=true;}else if(D
.left<=0){D.st=D_BACK;D.age=0;}}else if(D.st==D_BACK||D.st==D_CALL){const bool call=D.st==D_CALL;const i64 spd=call?imin(cf.recall_v,cf.ret_v0+D.age*cf.ret_acc):(D.age<cf.dart_hang?0:imin(cf.ret_v,cf.
ret_v0+(D.age-cf.dart_hang)*cf.ret_acc));++D.age;const i64 ox=owner.x[j+1],oy=owner.y[j+1];const i64 gx=ox-x0,gy=oy-y0,gl=ilen(gx,gy);bool reach=false;if(spd==0){}else if(gl<=spd){x1=ox;y1=oy;reach=
true;}else{x1=x0+rdiv(gx*spd,gl);y1=y0+rdiv(gy*spd,gl);}i64 hx,hy;if(!(call&&cf.recall_wall)&&seg_wall(M,x0,y0,x1,y1,hx,hy)){x1=hx;y1=hy;end=true;}else if(reach||seg_near_origin(x0-owner.x[j],y0-owner
.y[j],x1-ox,y1-oy,cf.catch_r)){end=true;out.caught=true;}}else{end=true;}D.x=x1;D.y=y1;if(end){++j;break;}}out.x[j]=D.x;out.y[j]=D.y;out.len=j+1;}void buildRealDarts(const Obs&o){rdarts.clear();const
GameInfo&gi=info();for(int k=0;k<MAXP;++k)armT[k]=(k<N&&o.d[k].st==D_HAND)?t0:(1LL<<40);for(int k=0;k<N;++k){if(k==me|| !o.p[k].alive&& !dart_flying(o.d[k].st))continue;if(is_mate(gi,k))continue;const
Player&P=o.p[k];Dart D=o.d[k];int startJ=0;bool have=false;if(dart_flying(D.st)){have=true;}else if(P.alive&&P.vis&&P.st==S_THROW&&D.st==D_HAND){have=true;startJ=int(P.timer);}if(!have)continue;static
const double wts[10]={0.45,0.15,0.05,0.05,0.05,0.05,0.05,0.05,0.05,0.05};for(int sc=0;sc<10;++sc){LT tr;if(P.alive&&P.vis){if(sc==0)genOpp(P,OPP_STEPS,0,0,0,-1,0,0,0,0,tr);else if(sc==1)genOpp(P,
OPP_STEPS,1,0,0,-1,0,0,0,0,tr);else genOpp(P,OPP_STEPS,2,DX16[(sc-2)*2],DY16[(sc-2)*2],-1,0,0,0,0,tr);}else{for(int j=0;j<=OPP_STEPS;++j){tr.x[j]=P.x;tr.y[j]=P.y;}if(sc>0)break;}Dart DD=D;if(startJ>0)
{DD.st=D_OUT;DD.x=tr.x[startJ];DD.y=tr.y[startJ];DD.vx=P.ax;DD.vy=P.ay;DD.left=cf.range;DD.age=0;}RDart r;simDartLight(DD,tr,startJ,r);r.w=(P.alive&&P.vis)?wts[sc]:1.0;if(sc==0&&r.caught&&P.alive)armT
[k]=t0+r.len-1;rdarts.push_back(r);if(D.st==D_OUT&&startJ==0&&D.left>0){if(D.left>6000){rdarts.back().w=1.0;break;}}}}}double realRisk(const i64*mx,const i64*my,int len,bool block,i64 bx,i64 by,i64 ox
,i64 oy)const{const i64 R=cf.body_r+cf.dart_r+30;const i64 off=T-t0;double risk=0;for(const RDart&r:rdarts){int lastStep=1<<30;if(block){const i64 jb=off+1;if(jb>=r.start&&jb<r.len){const i64 dx=r.x[
jb]-ox,dy=r.y[jb]-oy;const i64 dd=dx*dx+dy*dy;if(dd<=cf.slash_reach*cf.slash_reach){const i64 dl=isqrt(dd);if(dl==0||(dx*bx+dy*by)*1000>=cf.block_cos*dl*UNIT)lastStep=0;}}}for(int i=0;i+1<len;++i){if(
i>lastStep)break;const i64 j=off+i;if(j<r.start)continue;if(j+1>=r.len)break;if(seg_near_origin(r.x[j]-mx[i],r.y[j]-my[i],r.x[j+1]-mx[i+1],r.y[j+1]-my[i+1],R)){risk+=r.w*(i<10?1.0:0.7);break;}}}return
risk;}struct HMelee{i64 jT;i64 x,y;i64 ux,uy;bool kick;double w;};std::vector<HMelee>hmelee;struct OppM{LT tr;i64 freeAt;bool armed;i64 cd;i64 armT;};std::vector<OppM>oppM;void buildMelee(const Obs&o)
{hmelee.clear();oppM.clear();const GameInfo&gi=info();for(int k=0;k<N;++k){if(k==me||is_mate(gi,k)|| !o.p[k].alive|| !o.p[k].vis)continue;const Player&P=o.p[k];const i64 dist0=ilen(P.x-o.me().x,P.y-o.
me().y);if(dist0>7500)continue;const bool armed=o.d[k].st==D_HAND;LT tr;genOpp(P,OPP_STEPS,0,0,0,-1,0,0,0,0,tr);i64 freeAt=t0;if(P.st!=S_FREE&&P.st!=S_RECALL){i64 extra=P.timer;if(P.st==S_THROW)extra
+=cf.throw_post;if(P.st==S_SLASH)extra+=cf.slash_post;if(P.st==S_KICK)extra+=cf.kick_post;freeAt=t0+extra;}{OppM om;om.tr=tr;om.freeAt=freeAt;om.armed=armed;om.cd=P.cd;om.armT=armT[k];oppM.push_back(
om);}for(i64 tau=std::max(freeAt,t0);tau<=T+2;++tau){const i64 ja=tau-t0;if(ja>OPP_STEPS)break;i64 sv=tau-cf.delay;if(sv<0)sv=0;if(sv>T)sv=T;if(sv!=T&& !hv[sv%HIST])continue;const Player&Ms=(sv==T)?o.
me():hp[sv%HIST];const i64 Ax=tr.x[ja],Ay=tr.y[ja];{const i64 tx=Ms.x+Ms.vx*(cf.delay+2),ty=Ms.y+Ms.vy*(cf.delay+2);const i64 dd=ilen(tx-Ax,ty-Ay);if(dd<2300){HMelee h;h.jT=tau+1;h.x=Ax;h.y=Ay;if(!
scale_to(tx-Ax,ty-Ay,UNIT,h.ux,h.uy)){h.ux=1000;h.uy=0;}h.kick= !(armed||armT[k]<=tau);h.w=0.12;hmelee.push_back(h);}}if(P.cd<=ja){for(int m=3;m<=5;++m){const i64 tx=Ms.x+Ms.vx*(cf.delay+m+1),ty=Ms.y+
Ms.vy*(cf.delay+m+1);const i64 dd=ilen(tx-Ax,ty-Ay);if(dd<1200||dd>5000)continue;i64 ux,uy;if(!scale_to(tx-Ax,ty-Ay,UNIT,ux,uy))continue;i64 x=Ax,y=Ay;for(int st=0;st<m-2;++st){i64 vx=rdiv(ux*cf.
dash_v,UNIT),vy=rdiv(uy*cf.dash_v,UNIT);move_body(gi.M(),cf.body_r,x,y,vx,vy);}for(i64 sp:{cf.dash_v-cf.acc,cf.dash_v-2*cf.acc}){if(sp<=0)break;i64 vx=rdiv(ux*sp,UNIT),vy=rdiv(uy*sp,UNIT);move_body(gi
.M(),cf.body_r,x,y,vx,vy);}HMelee h;h.jT=tau+m+1;h.x=x;h.y=y;if(!scale_to(tx-x,ty-y,UNIT,h.ux,h.uy)){h.ux=ux;h.uy=uy;}h.kick= !(armed||armT[k]<=tau+m);h.w=0.07;hmelee.push_back(h);}}}}}double meleeOne
(const HMelee&h,const i64*mx,const i64*my,const unsigned char*lk,int len)const{const GameInfo&gi=info();const i64 i=h.jT+1-T;if(i<1||i>=len)return 0;const double lf=lk[i-1]?LOCKF:1.0;const i64 px=mx[i
],py=my[i];const i64 reach=h.kick?cf.kick_reach:cf.slash_reach;const i64 cs=h.kick?cf.kick_cos:cf.slash_cos;const i64 dx=px-h.x,dy=py-h.y;const i64 dd=dx*dx+dy*dy;if(dd>reach*reach)return 0;const i64
dl=isqrt(dd);if(dl>cf.body_r&&(dx*h.ux+dy*h.uy)*1000<cs*dl*UNIT)return 0;if(wall_between(gi.M(),h.x,h.y,px,py))return 0;if(!h.kick)return h.w*lf;i64 kx,ky;if(!scale_to(dx,dy,cf.kick_v,kx,ky))scale_to(
h.ux,h.uy,cf.kick_v,kx,ky);i64 x=px,y=py;for(int st=0;st<cf.kick_stun;++st){i64 vx=kx,vy=ky;move_body(gi.M(),cf.body_r,x,y,vx,vy);kx=rdiv(vx*cf.kick_keep,1000);ky=rdiv(vy*cf.kick_keep,1000);}if(!
standable(gi,x,y,h.jT+cf.kick_stun))return h.w*lf;return h.w*0.15*lf;}double meleeRisk(const i64*mx,const i64*my,const unsigned char*lk,int len)const{double risk=0;for(const HMelee&h:hmelee)risk+=
meleeOne(h,mx,my,lk,len);return risk;}double futureRisk(const i64*mx,const i64*my,const unsigned char*lk,int len)const{const i64 R=cf.body_r+cf.dart_r+40;double risk=0;i64 px[24],py[24];for(const OppT
&ot:oppT){for(i64 tau=std::max(ot.freeAt,T+4);tau<=T+11;++tau){const i64 iv=tau-cf.delay-T;if(iv<1||iv>=len)break;const i64 j1=tau+1-t0;if(j1>OPP_STEPS)break;const i64 rx=ot.tr.x[j1],ry=ot.tr.y[j1];
const i64 vx=mx[iv]-mx[iv-1],vy=my[iv]-my[iv-1];const i64 dd=ilen(mx[iv]-rx,my[iv]-ry);if(dd>8000)continue;int fl=1;while(fl<CUMN&&CUM[fl]<dd-300)++fl;const i64 react=tau+cf.delay+1;const i64 ir=react
-T;const bool lockedAtReact=ir>=len?(lk[len-1]!=0):(lk[ir]!=0);for(int aim=0;aim<2;++aim){i64 tx=mx[iv],ty=my[iv];if(aim==1){const i64 lead=fl+2+cf.delay;tx+=vx*lead;ty+=vy*lead;}i64 ux,uy;if(!
scale_to(tx-rx,ty-ry,UNIT,ux,uy))continue;int n=dartPath(rx,ry,ux,uy,px,py,20);if(n<0)n= -n;for(int j=1;j<n;++j){const i64 st=tau+1+j;const i64 i=st-T;if(i<0)continue;if(i+1>=len)break;if(
seg_near_origin(px[j-1]-mx[i],py[j-1]-my[i],px[j]-mx[i+1],py[j]-my[i+1],R)){if(st<=react+1||lockedAtReact)risk+=ot.base*(aim==0?0.9:1.2);break;}}}}}return risk;}double futureMelee(const i64*mx,const
i64*my,const unsigned char*lk,int len)const{const GameInfo&gi=info();double risk=0;for(const OppM&om:oppM){for(i64 tau=std::max(om.freeAt,T+3);tau<=T+10;++tau){const i64 iv=tau-cf.delay-T;if(iv<1||iv
>=len)break;const i64 ja=tau-t0;if(ja>OPP_STEPS)break;const i64 Ax=om.tr.x[ja],Ay=om.tr.y[ja];const i64 vx=mx[iv]-mx[iv-1],vy=my[iv]-my[iv-1];{const i64 tx=mx[iv]+vx*(cf.delay+2),ty=my[iv]+vy*(cf.
delay+2);if(ilen(tx-Ax,ty-Ay)<2300){HMelee h;h.jT=tau+1;h.x=Ax;h.y=Ay;if(!scale_to(tx-Ax,ty-Ay,UNIT,h.ux,h.uy)){h.ux=1000;h.uy=0;}h.kick= !(om.armed||om.armT<=tau);h.w=0.12;risk+=meleeOne(h,mx,my,lk,
len);}}if(om.cd<=ja){for(int m=3;m<=5;++m){const i64 tx=mx[iv]+vx*(cf.delay+m+1),ty=my[iv]+vy*(cf.delay+m+1);const i64 dd=ilen(tx-Ax,ty-Ay);if(dd<1200||dd>5000)continue;i64 ux,uy;if(!scale_to(tx-Ax,ty
-Ay,UNIT,ux,uy))continue;i64 x=Ax,y=Ay;for(int st=0;st<m-2;++st){i64 vx2=rdiv(ux*cf.dash_v,UNIT),vy2=rdiv(uy*cf.dash_v,UNIT);move_body(gi.M(),cf.body_r,x,y,vx2,vy2);}for(i64 sp:{cf.dash_v-cf.acc,cf.
dash_v-2*cf.acc}){if(sp<=0)break;i64 vx2=rdiv(ux*sp,UNIT),vy2=rdiv(uy*sp,UNIT);move_body(gi.M(),cf.body_r,x,y,vx2,vy2);}HMelee h;h.jT=tau+m+1;h.x=x;h.y=y;if(!scale_to(tx-x,ty-y,UNIT,h.ux,h.uy)){h.ux=
ux;h.uy=uy;}h.kick= !(om.armed||om.armT<=tau+m);h.w=0.07;risk+=meleeOne(h,mx,my,lk,len);}}}}return risk;}double threatRisk(const i64*mx,const i64*my,int len)const{const i64 R=cf.body_r+cf.dart_r+40;
double risk=0;for(const HDart&h:hdarts){for(int j=1;j<h.len;++j){const i64 s=h.s0+j;const i64 i=s-T;if(i<0)continue;if(i+1>=len)break;if(seg_near_origin(h.x[j-1]-mx[i],h.y[j-1]-my[i],h.x[j]-mx[i+1],h.
y[j]-my[i+1],R)){const double decay=i<8?1.0:0.6;risk+=h.w*decay;break;}}}return risk;}bool mateInLine(const Game&g,i64 ux,i64 uy,i64 len,i64 margin)const{const GameInfo&gi=info();const Player&P=g.p[me
];for(int k=0;k<N;++k){if(!is_mate(gi,k)|| !g.p[k].alive)continue;for(int e=0;e<2;++e){const i64 qx=e?g.p[k].x+g.p[k].vx*6:g.p[k].x,qy=e?g.p[k].y+g.p[k].vy*6:g.p[k].y;const i64 dx=qx-P.x,dy=qy-P.y;
const i64 along=(dx*ux+dy*uy)/UNIT;if(along< -600||along>len+600)continue;const i64 perp=iabs(dx*uy-dy*ux)/UNIT;if(perp<margin)return true;}}return false;}int targetK= -1;double LOCKF=3.0;double
evalEnd(const Game&s)const{const GameInfo&gi=info();const Map&M=gi.M();const Player&P=s.p[me];double v=0;const int cx=cell_index(P.x),cy=cell_index(P.y);const i64 f=cell_fall_step(gi,cx,cy);if(f>=0){
const i64 left=f-s.t;if(left<50)v-=double(50-left)*40.0;}int pits=0;for(int dy= -2;dy<=2;++dy)for(int dx= -2;dx<=2;++dx){const int c=cell_at_step(cf,M,cx+dx,cy+dy,s.t+12);if(c==C_PIT)pits+=(iabs(dx)<=
1&&iabs(dy)<=1)?2:1;}v-=pits*10.0;const double wsafe=s.t<cf.col_start-100?4.0:s.t<cf.col_start?10.0:25.0;v-=safeAt(P.x,P.y)*wsafe;const Dart&md=s.d[me];const bool armed=md.st==D_HAND;if(!armed)v-=250;
if(md.st==D_GROUND||md.st==D_RISE)v-=ilen(md.x-P.x,md.y-P.y)*0.20;int nopp=0;for(int k=0;k<N;++k){if(k==me||is_mate(gi,k)|| !s.p[k].alive||s.p[k].unknown)continue;++nopp;const Player&Q=s.p[k];const
i64 d=ilen(Q.x-P.x,Q.y-P.y);const Dart&qd=s.d[k];const bool oarmed=qd.st==D_HAND||((qd.st==D_BACK||qd.st==D_CALL)&&ilen(qd.x-Q.x,qd.y-Q.y)<2000);const bool wall=wall_between(M,P.x,P.y,Q.x,Q.y);if(
oarmed){if(armed){if(d<3800)v-=(3800-d)*(wall?0.05:0.14);else if(k==targetK&&d>6000)v-=(d-6000)*0.04;}else{if(d<7500)v-=(7500-d)*(wall?0.05:0.12);}}else{if(armed){if(k==targetK)v-=iabs(d-3200)*0.05;}
else{if(d<2200)v-=(2200-d)*0.05;}}}(void)nopp;return v;}struct SimOut{bool dead=false;int deadAt=99;i64 mx[H+2],my[H+2];unsigned char lk[H+2];int len=0;double endV=0;int oppDead=0;int mateDead=0;};
Action planAct(const Plan&pl,int i,const Game&s)const{Action a;const Player&P=s.p[me];switch(pl.type){case 0:if(i<pl.K){a.mx=pl.dx;a.my=pl.dy;}break;case 1:if(i==0){a.act=A_DASH;a.ax=pl.ax;a.ay=pl.ay;
}break;case 2:if(i==0){a.act=A_THROW;a.ax=pl.ax;a.ay=pl.ay;}if(i<pl.K){a.mx=pl.dx;a.my=pl.dy;}break;case 3:if(i==0){a.act=A_MELEE;a.ax=pl.ax;a.ay=pl.ay;}break;case 4:if(i==0)a.act=A_RECALL;break;case
5:if(i==0){a.act=A_DASH;a.ax=pl.dx;a.ay=pl.dy;}if(i==pl.meleeAt){a.act=A_MELEE;a.ax=pl.ax;a.ay=pl.ay;}break;default:break;}(void)P;return a;}void simPlan(const Game&now,const Plan&pl,SimOut&out)const{
Game s=now;out.dead=false;out.deadAt=99;int i=0;for(;i<H;++i){out.mx[i]=s.p[me].x;out.my[i]=s.p[me].y;{const Player&Pm=s.p[me];const bool dm=Pm.st==S_DASH&&Pm.timer>cf.dash_post&&Pm.timer<=cf.dash_t+
cf.dash_post;out.lk[i]=(Pm.st==S_FREE||dm)?0:1;}Action acts[MAXP];for(int k=0;k<N;++k)acts[k]=(k==me)?planAct(pl,i,s):predictAct(s,k);s.step(acts);s.over=false;if(!s.p[me].alive){out.dead=true;out.
deadAt=i;++i;out.mx[i]=s.p[me].x;out.my[i]=s.p[me].y;out.lk[i]=1;break;}}if(!out.dead){out.mx[H]=s.p[me].x;out.my[H]=s.p[me].y;out.lk[H]=s.p[me].st==S_FREE?0:1;i=H;}out.len=i+1;out.endV=out.dead?0:
evalEnd(s);int od=0,md=0;for(int k=0;k<N;++k)if(k!=me&&now.p[k].alive&& !s.p[k].alive){++od;if(is_mate(info(),k)&&s.p[k].killer==me)++md;}out.oppDead=od;out.mateDead=md;}Action decide(const Obs&o){
cpu0=thread_cpu_100ns();const GameInfo&gi=info();ob=o;T=o.t;t0=std::max<i64>(0,T-cf.delay);hp[T%HIST]=o.me();hd[T%HIST]=o.my_dart();hv[T%HIST]=true;Action res;const Player&Me=o.me();if(!Me.alive){ha[T
%HIST]=res;return res;}for(int k=0;k<N;++k)if(k!=me&&o.p[k].alive&&o.p[k].vis){lsx[k]=o.p[k].x;lsy[k]=o.p[k].y;lst[k]=T;const Player&Q=o.p[k];const i64 sv=std::max<i64>(0,t0-cf.delay);const Player&Mp=
hv[sv%HIST]?hp[sv%HIST]:o.me();const i64 dd=ilen(Q.x-Mp.x,Q.y-Mp.y);if(Q.st==S_THROW&&prevSt[k]!=S_THROW)nThrows[k]+=1;else if(Q.st==S_FREE&&o.d[k].st==D_HAND&&dd<7500)armedSteps[k]+=1;prevSt[k]=Q.st;
const double rate=(nThrows[k]+1.0)/(armedSteps[k]+nThrows[k]+25.0);thrScale[k]=std::min(3.0,std::max(0.7,rate/0.05));}Game now=reconstruct(o);const Player&NM=now.p[me];const Dart&myD=now.d[me];const
bool haveDart=myD.st==D_HAND;const bool isFree=NM.st==S_FREE;targetK= -1;i64 bestd=1LL<<60;for(int k=0;k<N;++k){if(k==me||is_mate(gi,k)|| !now.p[k].alive||now.p[k].unknown)continue;const i64 d=ilen(
now.p[k].x-NM.x,now.p[k].y-NM.y);if(d<bestd){bestd=d;targetK=k;}}for(int k=0;k<N;++k){scen[k].clear();if(k==me||is_mate(gi,k)|| !o.p[k].alive|| !o.p[k].vis)continue;const i64 d=ilen(now.p[k].x-NM.x,
now.p[k].y-NM.y);if(d>9500)continue;buildScen(k,o,NM.x,NM.y);}buildRealDarts(o);buildThreats(o,now);buildMelee(o);std::vector<Plan>plans;plans.reserve(96);{Plan p;p.type=6;plans.push_back(p);}for(int
d=0;d<16;++d)for(int K:{3,9}){Plan p;p.type=0;p.dx=DX16[d];p.dy=DY16[d];p.K=K;plans.push_back(p);}if(isFree&&NM.cd==0){for(int d=0;d<16;d+=2){Plan p;p.type=1;p.ax=DX16[d];p.ay=DY16[d];p.bonus= -150;
plans.push_back(p);}}if(isFree&&(myD.st==D_GROUND)&&cf.recall){Plan p;p.type=4;p.bonus= -100;plans.push_back(p);}const double KILLV=9000;const double RISKW=7000;if(isFree){for(int k=0;k<N;++k){if(scen
[k].empty())continue;const Player&Q=now.p[k];const i64 dist=ilen(Q.x-NM.x,Q.y-NM.y);if(haveDart&&dist<8000){double bestp= -1;i64 bux=0,buy=0;const i64 rx=NM.x,ry=NM.y;std::vector<std::pair<i64,i64>>
aims;for(int si=0;si<2;++si){const LT&tr=scen[k][si].tr;for(int it=0;it<1;++it){i64 j=T+2-t0;for(int fl=1;fl<=CUMN;++fl){const i64 a=T+1+fl-t0;if(a>OPP_STEPS)break;const i64 dd=ilen(tr.x[a]-rx,tr.y[a]
-ry);j=a;if(CUM[fl]+300>=dd)break;}aims.push_back({tr.x[j]-rx,tr.y[j]-ry});}}aims.push_back({Q.x-rx,Q.y-ry});aims.push_back({ob.p[k].x-rx,ob.p[k].y-ry});const size_t base=aims.size();for(size_t ai=0;
ai<base;++ai){const double ang=std::atan2(double(aims[ai].second),double(aims[ai].first));for(double off:{-0.16,-0.08,0.08,0.16}){aims.push_back({llround(std::cos(ang+off)*1000),llround(std::sin(ang+
off)*1000)});}}for(auto&am:aims){i64 ux,uy;if(!scale_to(am.first,am.second,UNIT,ux,uy))continue;const double pr=throwProb(k,rx,ry,ux,uy);if(pr>bestp){bestp=pr;bux=ux;buy=uy;}}if(bestp>0.05&& !(gi.cfg.
mode==M_TEAM&&mateInLine(now,bux,buy,7400,1500))){const i64 px1= -buy,py1=bux;const i64 mvs[4][2]={{px1,py1},{-px1,-py1},{-bux,-buy},{0,0}};for(auto&mv:mvs){Plan p;p.type=2;p.ax=bux;p.ay=buy;p.dx=mv[0
];p.dy=mv[1];p.K=6;p.bonus=bestp*KILLV-(1-bestp)*2600;plans.push_back(p);}}}if(dist<2600){const bool kick= !haveDart;const i64 a=T+2-t0;if(a<=OPP_STEPS){for(int si=0;si<2;++si){const LT&tr=scen[k][si]
.tr;i64 ux=tr.x[a]-NM.x,uy=tr.y[a]-NM.y;if(!scale_to(ux,uy,UNIT,ux,uy)){ux=Q.x-NM.x;uy=Q.y-NM.y;if(!scale_to(ux,uy,UNIT,ux,uy))continue;}double pit=0;const double pr=meleeProb(k,0,NM.x,NM.y,ux,uy,kick
,&pit);if(pr<0.05)continue;Plan p;p.type=3;p.ax=ux;p.ay=uy;if(kick)p.bonus=pr*400+pit*KILLV-(1-pr)*1500;else p.bonus=pr*KILLV-(1-pr)*2600;plans.push_back(p);}}}if(NM.cd==0&&dist<5200&&dist>1200){const
bool kick= !haveDart;const LT&tr=scen[k][0].tr;for(int m=3;m<=5;++m){const i64 a=T+m+2-t0;if(a>OPP_STEPS)break;i64 ux=tr.x[a]-NM.x,uy=tr.y[a]-NM.y;if(!scale_to(ux,uy,UNIT,ux,uy))continue;i64 x=NM.x,y=
NM.y;const Map&Mp=gi.M();for(int st=0;st<m-2;++st){i64 vx=rdiv(ux*cf.dash_v,UNIT),vy=rdiv(uy*cf.dash_v,UNIT);move_body(Mp,cf.body_r,x,y,vx,vy);}for(i64 sp:{cf.dash_v-cf.acc,cf.dash_v-2*cf.acc}){if(sp
<=0)break;i64 vx=rdiv(ux*sp,UNIT),vy=rdiv(uy*sp,UNIT);move_body(Mp,cf.body_r,x,y,vx,vy);}i64 sx=tr.x[a]-x,sy=tr.y[a]-y;if(!scale_to(sx,sy,UNIT,sx,sy)){sx=ux;sy=uy;}double pit=0;const double pr=
meleeProb(k,m,x,y,sx,sy,kick,&pit);if(pr<0.1)continue;Plan p;p.type=5;p.dx=ux;p.dy=uy;p.ax=sx;p.ay=sy;p.meleeAt=m;if(kick)p.bonus=pr*300+pit*KILLV-(1-pr)*1500-150;else p.bonus=pr*KILLV-(1-pr)*3000-150
;plans.push_back(p);}}}if(haveDart){for(int k=0;k<N;++k){if(k==me)continue;const Dart&D=now.d[k];if(!dart_flying(D.st))continue;const i64 dd=ilen(D.x-NM.x,D.y-NM.y);if(dd>4000)continue;Plan p;p.type=3
;p.ax=D.x-NM.x;p.ay=D.y-NM.y;p.bonus= -200;plans.push_back(p);}}}if(NM.st==S_DASH&&NM.timer>cf.dash_post&&NM.timer<=cf.dash_t+cf.dash_post){Plan p;p.type=3;p.ax=NM.ax;p.ay=NM.ay;p.bonus= -400;plans.
push_back(p);p.ax= -NM.ax;p.ay= -NM.ay;plans.push_back(p);for(int k=0;k<N;++k){if(scen[k].empty())continue;const LT&tr=scen[k][0].tr;const i64 a=T+2-t0;if(a>OPP_STEPS)continue;i64 x=NM.x,y=NM.y;for(
i64 sp:{cf.dash_v-cf.acc,cf.dash_v-2*cf.acc}){if(sp<=0)break;i64 vx=rdiv(NM.ax*sp,UNIT),vy=rdiv(NM.ay*sp,UNIT);move_body(gi.M(),cf.body_r,x,y,vx,vy);}i64 sx=tr.x[a]-x,sy=tr.y[a]-y;if(!scale_to(sx,sy,
UNIT,sx,sy))continue;const bool kick= !haveDart;double pit=0;const double pr=meleeProb(k,0,x,y,sx,sy,kick,&pit);if(pr<0.1)continue;Plan p;p.type=3;p.ax=sx;p.ay=sy;if(kick)p.bonus=pr*300+pit*KILLV-(1-
pr)*1500;else p.bonus=pr*KILLV-(1-pr)*3000;plans.push_back(p);}}double bestS= -1e18;int bestI=0;SimOut so;for(size_t pi=0;pi<plans.size();++pi){Plan&pl=plans[pi];if(pi>40&&cpuOver(65000))break;if(pl.
type==5){Plan pd;pd.type=1;pd.ax=pl.dx;pd.ay=pl.dy;simPlan(now,pd,so);if(so.dead)continue;}simPlan(now,pl,so);double sc=pl.bonus;if(so.dead)sc-=30000-so.deadAt*600;else sc+=so.endV;sc-=so.mateDead*
25000.0;sc-=threatRisk(so.mx,so.my,so.len)*RISKW;{const bool blk=pl.type==3&&haveDart;i64 bx=0,by=0;if(blk&& !scale_to(pl.ax,pl.ay,UNIT,bx,by)){bx=1000;by=0;}const int q2=so.len>2?2:so.len-1;sc-=
realRisk(so.mx,so.my,so.len,blk,bx,by,so.mx[q2],so.my[q2])*20000;}sc-=meleeRisk(so.mx,so.my,so.lk,so.len)*6000;sc-=futureRisk(so.mx,so.my,so.lk,so.len)*RISKW;sc-=futureMelee(so.mx,so.my,so.lk,so.len)*
6000;sc+=double(nextRand()%1000)*0.03;pl.score=sc;if(sc>bestS){bestS=sc;bestI=int(pi);}}
#ifdef DBGT
if(T>=DBGT&&T<=DBGT+2){for(auto&pl:plans)std::cerr<<"T"<<T<<" type "<<pl.type<<" d "<<pl.dx<<","<<pl.dy<<" K"<<pl.K<<" a "<<pl.ax<<","<<pl.ay<<" bonus "<<pl.bonus<<" score "<<pl.score<<"\n";}
#endif
const Plan&bp=plans[size_t(bestI)];res=planAct(bp,0,now);ha[T%HIST]=res;return res;}};}
namespace policy_sol{using namespace dart;namespace{struct V{i64 x=0;i64 y=0;V operator+(V b)const{return{x+b.x,y+b.y};}V operator-(V b)const{return{x-b.x,y-b.y};}V operator-()const{return{-x,-y};}
bool operator==(V b)const{return x==b.x&&y==b.y;}V scaled(double s)const{return{i64(std::lround(x*s)),i64(std::lround(y*s))};}i64 sq()const{return x*x+y*y;}double len()const{return std::sqrt(double(sq
()));}V unit()const{double l=len();return l>0?scaled(1000.0/l):V{};}V left()const{return{-y,x};}double dot(V b)const{return double(x)*b.x+double(y)*b.y;}V rotated(double a)const{double c=std::cos(a),s
=std::sin(a);return{i64(std::lround(x*c-y*s)),i64(std::lround(x*s+y*c))};}};V pos(const Player&p){return{p.x,p.y};}V vel(const Player&p){return{p.vx,p.vy};}V pos(const Dart&d){return{d.x,d.y};}Action
action(V move,int kind=A_NONE,V aim={}){Action a;a.mx=move.x;a.my=move.y;a.act=kind;a.ax=aim.x;a.ay=aim.y;return a;}constexpr double Pi=3.141592653589793;constexpr int Horizon=16;constexpr int NearH=8
;constexpr int Models=4;constexpr int Inf=100000000;constexpr int History=MAX_DELAY+3;double segmentDistance2(V a,V b){V d=b-a;double aa=a.dot(d),dd=d.sq();if(aa>=0||dd==0)return a.sq();if(-aa>=dd)
return b.sq();return std::max(0.0,a.sq()-aa*aa/dd);}struct Stages{const GameInfo*gi=nullptr;std::vector<std::shared_ptr<const Map>>maps;std::vector<std::vector<int>>wallSums;mutable int simulations=0;
void init(const GameInfo&g){gi= &g;maps.push_back(g.map);for(int k=0;k<g.M().nwave;++k){maps.push_back(std::make_shared<const Map>(live_map(g.cfg,g.M(),wave_fall_step(g.cfg,k))));}for(const auto&stage
:maps){const int stride=stage->nx+1;wallSums.emplace_back(stride*(stage->ny+1),0);auto&sums=wallSums.back();for(int y=1;y<=stage->ny;++y){int row=0;for(int x=1;x<=stage->nx;++x){row+=stage->at(x-1,y-1
)==C_WALL;sums[y*stride+x]=sums[(y-1)*stride+x]+row;}}}}int index(i64 t)const{if(t<gi->cfg.col_start)return 0;return int(std::min<i64>(maps.size()-1,1+(t-gi->cfg.col_start)/std::max<i64>(1,gi->cfg.
col_every)));}const Map&map(i64 t)const{return*maps[index(t)];}bool occluded(V a,V b,i64 t)const{const int z=index(t);const Map&m= *maps[z];const int loX=std::max(0,cell_index(std::min(a.x,b.x))-1);
const int loY=std::max(0,cell_index(std::min(a.y,b.y))-1);const int hiX=std::min(m.nx,cell_index(std::max(a.x,b.x))+2);const int hiY=std::min(m.ny,cell_index(std::max(a.y,b.y))+2);if(hiX<=loX||hiY<=
loY)return false;const int stride=m.nx+1;const auto&s=wallSums[z];int count=s[hiY*stride+hiX]-s[hiY*stride+loX]-s[loY*stride+hiX]+s[loY*stride+loX];return count>0&&wall_between(m,a.x,a.y,b.x,b.y);}
void step(Game&g,const Action*a)const{++simulations;g.over=false;const int z=index(g.t);if(g.live_fallen!=z|| !g.live){g.live_fallen=z;g.live=maps[z];}g.step(a);}};struct Navigation{struct Edge{int id
;int cost;};struct Node{V p;int fall= -1;int clear=0;int latest= -1;bool good=false;bool grass=false;std::vector<Edge>edges;};const GameInfo*gi=nullptr;const Stages*stages=nullptr;int w=0,h=0,stage= -
1;i64 now=0;std::vector<Node>nodes;std::vector<std::vector<Node>>prepared;std::vector<int>safe,target;int lastGoal= -1,lastGoalType= -1,lastSafeEpoch= -1;V markedGoal;void init(const GameInfo&g,const
Stages&s){gi= &g;stages= &s;w=g.M().nx;h=g.M().ny;nodes.resize(w*h);for(int k=0;k<w*h;++k){auto&n=nodes[k];n.p={cell_center(k%w),cell_center(k/w)};n.fall=int(cell_fall_step(g,k%w,k/w));}const int
count=std::min<int>(8,int(s.maps.size()));prepared.resize(count);for(int z=0;z<count;++z){now=z==0?0:wave_fall_step(g.cfg,z-1);if(now>=g.cfg.steps)break;rebuild(z);prepared[z]=nodes;}now=0;stage= -1;}
int id(V p)const{int x=cell_index(p.x),y=cell_index(p.y);return x>=0&&y>=0&&x<w&&y<h?y*w+x: -1;}bool on(V p,i64 t)const{return standable(*gi,p.x,p.y,t);}bool body(V p,i64 t)const{return on(p,t)&& !
circle_hits_wall(stages->map(t),gi->cfg.body_r,p.x,p.y);}bool line(V a,V b,i64 t)const{V d=b-a;int k=int(std::max(iabs(d.x),iabs(d.y))/(CELL/3))+1;for(int i=1;i<=k;++i){V p{a.x+d.x*i/k,a.y+d.y*i/k};if
(!body(p,t))return false;}return true;}void rebuild(int z){const Map&m= *stages->maps[z];const Config&c=gi->cfg;for(auto&n:nodes){int x=cell_index(n.p.x),y=cell_index(n.p.y);int cc=m.at(x,y);n.good=(
cc==C_FLOOR||cc==C_GRASS)&& !circle_hits_wall(m,c.body_r,n.p.x,n.p.y);n.grass=cc==C_GRASS;n.edges.clear();if(!n.good)continue;i64 best=2500*2500;const int span=5;for(int yy=y-span;yy<=y+span;++yy)for(
int xx=x-span;xx<=x+span;++xx){if(m.at(xx,yy)!=C_PIT)continue;i64 dx=n.p.x-iclamp(n.p.x,xx*CELL,(xx+1)*CELL);i64 dy=n.p.y-iclamp(n.p.y,yy*CELL,(yy+1)*CELL);best=std::min(best,dx*dx+dy*dy);}n.clear=int
(std::sqrt(double(best)));}const i64 dashLength=c.dash_v*c.dash_t;const int reach=dashLength>m.width()+m.height()?1:std::clamp<int>(int((dashLength+CELL-1)/CELL),1,std::max(w,h));for(int i=0;i<w*h;++i
){auto&n=nodes[i];if(!n.good)continue;int x=i%w,y=i/w;for(int dy= -reach;dy<=reach;++dy)for(int dx= -reach;dx<=reach;++dx){if(!m.inside(x+dx,y+dy)||(!dx&& !dy))continue;int j=(y+dy)*w+x+dx;if(!nodes[j
].good)continue;V d=nodes[j].p-n.p;i64 dd=d.sq();if(std::max(iabs(dx),iabs(dy))==1){if(line(n.p,nodes[j].p,now))n.edges.push_back({j,int(dx&&dy?rdiv(CELL*1414,1000):CELL)});}else{const i64 dash=c.
dash_v*c.dash_t;if(dd<(dash-CELL/2)*(dash-CELL/2)||dd>(dash+CELL/4)*(dash+CELL/4))continue;V land=n.p+d.unit().scaled(dash/1000.0);if(!body(land,now)||wall_between(m,n.p.x,n.p.y,land.x,land.y)||line(n
.p,nodes[j].p,now))continue;n.edges.push_back({j,int(c.run_v*(c.dash_pre+c.dash_t+c.dash_post+4))});}}}std::vector<std::vector<Edge>>incoming(nodes.size());for(int i=0;i<int(nodes.size());++i)for(Edge
e:nodes[i].edges)incoming[e.id].push_back({i,e.cost});for(int i=0;i<int(nodes.size());++i)nodes[i].edges.swap(incoming[i]);updateDeadlines();stage=z;lastGoal=lastGoalType=lastSafeEpoch= -1;}void
updateDeadlines(){using Mark=std::pair<int,int>;std::priority_queue<Mark>queue;const int forever=int(gi->cfg.steps+160);int latestFall= -1;for(auto&a:nodes){a.latest= -1;if(a.good)latestFall=std::max(
latestFall,a.fall<0?forever:a.fall-1);}for(int i=0;i<int(nodes.size());++i){auto&a=nodes[i];if(!a.good||(a.fall<0?forever:a.fall-1)!=latestFall)continue;a.latest=latestFall;queue.emplace(a.latest,i);}
const i64 speed=std::max<i64>(1,gi->cfg.run_v);while(!queue.empty()){auto[latest,node]=queue.top();queue.pop();if(nodes[node].latest!=latest)continue;for(Edge e:nodes[node].edges){auto&prior=nodes[e.
id];const int occupy=prior.fall<0?forever:prior.fall-1;const int travel=int((e.cost+speed-1)/speed);const int value=std::min(occupy,latest-travel);if(value<=prior.latest)continue;prior.latest=value;
queue.emplace(value,e.id);}}}int timeToLeave(V x)const{int i=id(x);if(i>=0&&nodes[i].good)return nodes[i].latest;int best= -1;int gx=cell_index(x.x),gy=cell_index(x.y);for(int y=std::max(0,gy-2);y<=
std::min(h-1,gy+2);++y)for(int u=std::max(0,gx-2);u<=std::min(w-1,gx+2);++u){const auto&node=nodes[y*w+u];if(node.good&&node.latest-7>best&&line(x,node.p,now+4))best=node.latest-7;}return best;}std::
vector<int>field(const std::vector<std::pair<int,int>> &goals,bool refuge)const{using Item=std::pair<int,int>;std::priority_queue<Item,std::vector<Item>,std::greater<Item>>queue;std::vector<int>dist(
nodes.size(),Inf);for(auto[seed,cost]:goals){if(cost>=dist[seed])continue;dist[seed]=cost;queue.emplace(cost,seed);}while(!queue.empty()){auto[d,j]=queue.top();queue.pop();if(d!=dist[j])continue;for(
Edge e:nodes[j].edges){const auto&n=nodes[j];int late=int(now+(d+e.cost)/std::max<i64>(1,gi->cfg.run_v)+5);int penalty=n.fall>=0&&n.fall<=late?(refuge?2100:5000):0;penalty+=std::max(0,740-n.clear)/7;
int cand=d+e.cost+penalty;if(cand>=dist[e.id])continue;dist[e.id]=cand;queue.emplace(cand,e.id);}}return dist;}void update(i64 t){now=t;int z=stages->index(t);if(z!=stage){if(z<int(prepared.size())&&
!prepared[z].empty()){nodes.swap(prepared[z]);stage=z;lastGoal=lastGoalType=lastSafeEpoch= -1;}else{rebuild(z);}}const int epoch=int(t/8);if(lastSafeEpoch<0||(t+90>=gi->cfg.col_start&&epoch!=
lastSafeEpoch)){lastSafeEpoch=epoch;std::vector<std::pair<int,int>>goals;for(int i=0;i<w*h;++i){const auto&n=nodes[i];if(!n.good)continue;const int life=n.fall<0?150:std::min(150,n.fall-int(t));int
cost=std::max(0,130-life)*85;cost+=std::max(0,1750-n.clear);if(n.latest>=0&&n.latest<t+38)cost+=int((t+38-n.latest)*34);if(n.grass)cost-=160;goals.emplace_back(i,cost);}safe=field(goals,true);lastGoal
= -1;}}void setTarget(V p,bool pickup){int i=id(p);if(lastGoal==i&&lastGoalType==int(pickup)&&(p-markedGoal).sq()<CELL*CELL/4)return;lastGoal=i;lastGoalType=int(pickup);markedGoal=p;std::vector<std::
pair<int,int>>goals;double closest=1e10;int best= -1;const i64 pick=gi->cfg.pick_r;for(int k=0;k<w*h;++k){if(!nodes[k].good)continue;i64 dd=(nodes[k].p-p).sq();if(dd<closest){closest=dd;best=k;}if(
pickup&&dd<=pick*pick)goals.emplace_back(k,int(std::sqrt(double(dd))/4));}if(best>=0&&goals.empty()&&(!pickup||closest<(pick+CELL/2)*(pick+CELL/2)))goals.emplace_back(best,0);target=field(goals,false)
;}int value(V p,const std::vector<int> &f,bool connect=false)const{int i=id(p);int best=Inf;if(i>=0&&nodes[i].good&&f[i]<Inf){best=f[i]+int((p-nodes[i].p).len()*0.35);if(!connect)return best;}int x=
cell_index(p.x),y=cell_index(p.y);for(int yy=std::max(0,y-2);yy<=std::min(h-1,y+2);++yy)for(int xx=std::max(0,x-2);xx<=std::min(w-1,x+2);++xx){int j=yy*w+xx;if(!nodes[j].good||f[j]==Inf)continue;int v
=f[j]+int((p-nodes[j].p).len());if(v<best&&(!connect||line(p,nodes[j].p,now)))best=v;}return best;}int clearance(V p)const{int i=id(p);if(i<0|| !nodes[i].good)return 0;return std::max(0,nodes[i].clear
-int((nodes[i].p-p).len()));}V downhill(V p,const std::vector<int> &f)const{if(f.empty())return{};int x=cell_index(p.x),y=cell_index(p.y);int base=value(p,f,true);V answer;double best=0;for(int yy=std
::max(0,y-3);yy<=std::min(h-1,y+3);++yy)for(int xx=std::max(0,x-3);xx<=std::min(w-1,x+3);++xx){int j=yy*w+xx;if(!nodes[j].good||f[j]>=Inf)continue;V delta=nodes[j].p-p;const double r=delta.len();if(r<
120)continue;double merit=(base-f[j]-75)/(r+350);if(merit>best&&line(p,nodes[j].p,now+int(r/gi->cfg.run_v))){best=merit;answer=delta.unit();}}return answer;}std::vector<V>jumpHeadings(V p,bool refuge)
const{const i64 distance=gi->cfg.dash_v*gi->cfg.dash_t;const auto&f=refuge?safe:target;const int gx=cell_index(p.x),gy=cell_index(p.y);const int r=int(distance/CELL+2);const i64 end=now+gi->cfg.
dash_pre+gi->cfg.dash_t-1;std::vector<std::pair<double,V>>choices;for(int y=std::max(0,gy-r);y<=std::min(h-1,gy+r);++y)for(int x=std::max(0,gx-r);x<=std::min(w-1,gx+r);++x){int j=y*w+x;const auto&node
=nodes[j];if(!node.good||f[j]>=Inf)continue;const V d=node.p-p;const double length=d.len();if(std::abs(length-distance)>CELL* .72)continue;const V u=d.unit();const V land=p+u.scaled(distance/1000.0);
if(!body(land,end)||line(p,land,end))continue;if(wall_between(stages->map(end),p.x,p.y,land.x,land.y))continue;double value=f[j]+std::abs(length-distance)* .48-std::min(1300,node.clear)* .25;choices.
emplace_back(value,u);}std::stable_sort(choices.begin(),choices.end(),[](const auto&a,const auto&b){return a.first<b.first;});std::vector<V>result;for(const auto&p:choices){bool close=false;for(V x:
result)if((x-p.second).sq()<124*124)close=true;if(!close)result.push_back(p.second);if(result.size()>=6)break;}return result;}};struct Track{i64 at= -1;Player seen;V drive;V average;double wobble=0.0;
double speed= .69;double turning=0.0;std::array<double,Models>error{710,800,860,860};int guards=0;int offerings=0;};struct Frame{i64 at= -1;Player p;Dart d;Action a;};struct Sample{std::array<V,MAXP>p
;std::array<V,MAXP>v;std::array<Dart,MAXP>d;std::array<int,MAXP>st{},timer{},cd{};std::array<bool,MAXP>ok{};void put(const Game&g){for(int k=0;k<g.n;++k){p[k]=pos(g.p[k]);v[k]=vel(g.p[k]);d[k]=g.d[k];
st[k]=int(g.p[k].st);timer[k]=int(g.p[k].timer);cd[k]=int(g.p[k].cd);ok[k]=g.p[k].alive&& !g.p[k].unknown;}}};struct Plan{Action a;int switchAt= -1;int foe= -1;double quick=0;double risk=0;double seed
= -1e9;};struct Bot{const GameInfo*gi=nullptr;Stages terrain;Navigation nav;std::array<Track,MAXP>track;std::array<Frame,History>history;std::array<V,24>ring;std::array<Game,Models>roots;std::array<
Game,History>pastWorld;std::array<std::array<Sample,Horizon+1>,Models>outlook;std::array<Sample,History>past;struct Prediction{i64 at= -1;std::array<std::array<V,MAXP>,Models>x;std::array<std::array<
bool,MAXP>,Models>open;};std::array<Prediction,History+7>predictions;std::array<std::array<double,Models>,MAXP>belief;std::array<std::array<std::array<V,8>,2>,MAXP>heading;std::array<std::array<V,
Models>,MAXP>hiddenPosition;std::array<std::array<bool,Models>,MAXP>hiddenValid;const Obs*obs=nullptr;int me=0,n=0,numFoes=0,primary= -1;bool armed=false,pickup=false,urgent=false,safeRoute=false;bool
tactical=false,localFight=false;i64 tick=0;V here,wish,objective,lastMove;int handSide=1,lastTarget= -1;double dangerRange=1e9;double objectiveBias=1;int bestSafe=Inf,bestTarget=Inf;const Config&c()
const{return gi->cfg;}void init(const GameInfo&g){gi= &g;n=g.n;me=g.seat;terrain.init(g);nav.init(g,terrain);rays.reserve(112);hazards.reserve(7);for(int i=0;i<int(ring.size());++i)ring[i]=V{1000,0}.
rotated(2*Pi*i/ring.size());u64 salt=u64(g.spx[me])*379+u64(g.spy[me])*643+g.seat;handSide=((salt^(salt>>7))&1)?1: -1;}bool foe(int k)const{return k!=me&&gi->team[k]!=gi->team[me];}const Frame*frame(
i64 t)const{if(t<0)return nullptr;const Frame&f=history[t%History];return f.at==t? &f:nullptr;}bool clear(V a,V b,i64 t)const{return!terrain.occluded(a,b,t);}void updateTracks(const Obs&o,i64 delayed)
{for(int k=0;k<n;++k){if(k==me|| !o.p[k].vis|| !o.p[k].alive)continue;Track&tr=track[k];if(tr.at==delayed)continue;const Player&p=o.p[k];const Prediction&pred=predictions[delayed%predictions.size()];
if(p.st==S_FREE&&pred.at==delayed){for(int m=0;m<Models;++m){if(!pred.open[m][k])continue;const double err=std::min(2100.0,(pos(p)-pred.x[m][k]).len());tr.error[m]= .89*tr.error[m]+ .11*err;}}if(p.st
==S_THROW&&(tr.at<0||tr.seen.st!=S_THROW))++tr.offerings;if(p.st==S_SLASH&&(tr.at<0||tr.seen.st!=S_SLASH)){if(const Frame*f=frame(delayed)){const double dist=(pos(p)-pos(f->p)).len();if(dist>2050&&
dart_flying(f->d.st)&&(pos(p)-pos(f->d)).sq()<3000*3000)++tr.guards;}}if(p.st==S_FREE&&delayed>4)tr.speed= .90*tr.speed+ .10*std::min(1.05,vel(p).len()/c().run_v);if(p.st==S_FREE&&tr.seen.st==S_FREE&&
delayed-tr.at==1&&vel(p).sq()>=162*162&&vel(tr.seen).sq()>=162*162){const V u=vel(tr.seen),v=vel(p);const double a=std::atan2(u.left().dot(v),u.dot(v));const double turn=std::abs(a)<1.04?std::clamp(a,
- .36,.36):0.0;tr.turning= .64*tr.turning+ .36*turn;}else{tr.turning*= .65;}if(p.st==S_FREE||p.st==S_THROW||p.st==S_THROWN){V v=vel(p);if(v.sq()>=35*35){V u=v.unit();if(tr.drive.sq()>0&&p.st==S_FREE)
tr.wobble= .82*tr.wobble+ .18*(1-u.dot(tr.drive)/1e6);const double speed=p.st==S_FREE?std::min(1.0,v.len()/c().run_v):1.0;tr.drive=u.scaled(speed);tr.average=tr.average.scaled(.67)+tr.drive.scaled(.33
);}else{tr.drive=tr.drive.scaled(.35);tr.average=tr.average.scaled(.75);}}tr.at=delayed;tr.seen=p;}}void updateBelief(){const double prior[Models]{.39,.23,.19,.19};for(int k=0;k<n;++k){double total=0;
for(int m=0;m<Models;++m){belief[k][m]=prior[m]*std::exp(- .00135*track[k].error[m]);total+=belief[k][m];}for(int m=0;m<Models;++m)belief[k][m]= .56*prior[m]+ .44*belief[k][m]/total;for(int m=0;m<2;++
m)for(int age=0;age<8;++age)heading[k][m][age]=track[k].drive.rotated(track[k].turning*age*(m==0? .67: .32));}}void rememberForecast(){const i64 t=tick+3;Prediction&pred=predictions[t%predictions.size
()];pred.at=t;for(int m=0;m<Models;++m)for(int k=0;k<n;++k){const auto&f=outlook[m][3];pred.x[m][k]=f.p[k];pred.open[m][k]=f.ok[k]&&f.st[k]==S_FREE;}}void prepareHidden(const Obs&o,i64 delayed){const
Frame*self=frame(delayed);const V viewer=self?pos(self->p):here;for(auto&b:hiddenValid)b.fill(false);for(int k=0;k<n;++k){if(!foe(k)|| !o.p[k].alive||o.p[k].vis)continue;const auto&tr=track[k];const
i64 age=tr.at<0?delayed:delayed-tr.at;if(age>24)continue;const V last=tr.at<0?V{gi->spx[k],gi->spy[k]}:pos(tr.seen);if(age==0){for(int m=0;m<Models;++m){hiddenValid[k][m]=true;hiddenPosition[k][m]=
last;}continue;}if((last-here).len()>6700+age*c().run_v)continue;const double range=age*c().run_v+CELL* .72;const V drive=tr.at<0?(V{gi->M().width()/2,gi->M().height()/2}-last).unit():tr.drive;V bias[
Models]{last+drive.scaled(std::min(5.0,age* .62)*c().run_v/1000.0),last+drive.scaled(std::min(8.0,age* .80)*c().run_v/1000.0),last+drive.rotated(.76).scaled(std::min(8.0,age* .76)*c().run_v/1000.0),
last+drive.rotated(- .76).scaled(std::min(8.0,age* .76)*c().run_v/1000.0)};const Map&m=terrain.map(delayed);double quality[Models]{1e12,1e12,1e12,1e12};const i64 scale=std::min<i64>(12*CELL,i64(range+
CELL));const int lx=std::max(0,cell_index(last.x-scale)),ly=std::max(0,cell_index(last.y-scale));const int rx=std::min(m.nx-1,cell_index(last.x+scale)),ry=std::min(m.ny-1,cell_index(last.y+scale));for
(int y=ly;y<=ry;++y)for(int x=lx;x<=rx;++x){if(m.at(x,y)!=C_GRASS)continue;const V center{cell_center(x),cell_center(y)};if((center-last).sq()>range*range||(center-viewer).sq()<=c().see_r*c().see_r||(
center-here).sq()>6200*6200|| !nav.body(center,delayed))continue;const bool barrier= !clear(last,center,delayed);for(int j=0;j<Models;++j){double q=(center-bias[j]).len()+(center-last).len()* .13+(
barrier?890:0);if(q<quality[j]){quality[j]=q;hiddenPosition[k][j]=center;hiddenValid[k][j]=true;}}}}}V enemyMove(const Game&g,int k,int model,int lead)const{const auto&p=g.p[k];const Dart&d=g.d[k];if(
!p.alive||p.unknown||(p.st!=S_FREE&&p.st!=S_THROW&&p.st!=S_THROWN))return{};const V x=pos(p);V drive=track[k].drive;V own=pos(g.p[me]);V rel=own-x;double dist=rel.len();const V core{gi->M().width()/2,
gi->M().height()/2};if(track[k].at<0||g.t<5)drive=(core-x).unit();V u=drive;const auto&tr=track[k];if(tr.at>=0&&p.st==S_FREE&&u.sq()>480*480){const int elapsed=int(std::clamp<i64>(g.t-tr.at,0,7));u=g.
t>=5?heading[k][model!=0][elapsed]:u.rotated(tr.turning*elapsed*(model==0? .67: .32));}if(d.st==D_GROUND){V dart=pos(d)-x;if(dart.sq()<2600*2600&&clear(x,pos(d),g.t)&&nav.on(x+dart.unit().scaled(.42),
g.t))u=(dart.unit().scaled(.7)+drive.scaled(.3)).unit();}if(model==1&&lead>=0&&dist<5900&&foe(k)&&(d.st==D_HAND||dart_flying(d.st))){V attack=rel.unit();if(d.st!=D_HAND&&dist<2300)attack= -attack;u=(
drive.scaled(.55)+attack.scaled(.65)).unit();}const bool comingBack=d.st==D_BACK||d.st==D_CALL;if(model>=2&&(dist<8500||(comingBack&&(pos(d)-own).sq()<5200*5200))&&foe(k)&&(lead>=0||comingBack||track[
k].wobble> .18)){const double width=std::clamp(tr.wobble* .51,0.0,.24);const double angle=(model==2?1: -1)*(lead>=4? .88+width: .51+width);if(p.st==S_FREE&&(d.st!=D_GROUND||dist<2200)){if(comingBack&&
u.sq()<420*420){u=rel.unit().left().scaled(model==2? .94: - .94);}else{u=u.sq()>140*140?u.rotated(angle):rel.unit().left().scaled(model==2?1: -1);}}}if(u.sq()>0&& !nav.on(x+u.scaled(c().run_v/1000.0),
g.t)){const V toward=(core-x).unit();double best= -1e9;V alt;for(int j:{3,-3,6,-6,9,-9}){V v=u.rotated(j*Pi/12);if(nav.on(x+v.scaled(c().run_v/1000.0),g.t)){double val= .85*u.dot(v)+ .15*toward.dot(v)
;if(val>best){best=val;alt=v;}}}u=alt;}return u;}void fillActions(Game&g,int model,int lead,Action*acts)const{for(int k=0;k<n;++k){if(k!=me)acts[k]=action(enemyMove(g,k,model,lead));}}void reconstruct
(const Obs&o,i64 delayed,int model){Game g(*gi,o);g.t=delayed;for(int k=0;k<n;++k){if(k==me|| !g.p[k].unknown|| !g.p[k].alive)continue;const Track&tr=track[k];if(hiddenValid[k][model]){const V x=
hiddenPosition[k][model];auto&p=g.p[k];p.x=x.x;p.y=x.y;p.px=p.x;p.py=p.y;if(tr.at>=0){p.vx=rdiv(tr.drive.x*c().run_v,1000);p.vy=rdiv(tr.drive.y*c().run_v,1000);p.cd=std::max<i64>(0,tr.seen.cd+tr.at-
delayed);}p.unknown=0;if(g.d[k].st==D_HAND){g.d[k].x=p.x;g.d[k].y=p.y;}}}for(;g.t<tick;){if(const Frame*f=frame(g.t)){g.p[me]=f->p;g.p[me].team=gi->team[me];g.d[me]=f->d;}if(model==0){past[g.t%History
].put(g);pastWorld[g.t%History]=g;}Action acts[MAXP]{};fillActions(g,model,-1,acts);if(const Frame*f=frame(g.t))acts[me]=f->a;terrain.step(g,acts);}g.p[me]=o.me();g.p[me].team=gi->team[me];g.d[me]=o.
my_dart();for(int k=0;k<n;++k){if(k==me|| !g.p[k].alive||foe(k))continue;const i64 code=o.p[k].msg-0xA000;if(code<0||code>=gi->M().nx*gi->M().ny)continue;V sent{cell_center(int(code%gi->M().nx)),
cell_center(int(code/gi->M().nx))};V adjusted=sent+vel(g.p[k]);if((sent-pos(g.p[k])).sq()<1000*1000&&nav.body(adjusted,tick)){g.p[k].x=adjusted.x;g.p[k].y=adjusted.y;}}roots[model]=g;}V continuation(
const Player&p,V u,i64 t)const{if(!u.sq()||(p.st!=S_FREE&&p.st!=S_THROW&&p.st!=S_THROWN))return u;V x=pos(p);double speed=c().run_v/1000.0;if(p.st!=S_FREE)speed*=c().throw_move/100.0;if(nav.on(x+u.
scaled(speed),t)&&nav.on(x+u.scaled(speed*1.75),t+1))return u;for(int j:{1,-1,2,-2}){V v=u.rotated(handSide*j*Pi/4);if(nav.on(x+v.scaled(speed*1.3),t+1))return v;}return{};}void forecast(int model){
Game g=roots[model];const V assumed=vel(g.p[me]).sq()>0?vel(g.p[me]).unit():lastMove;outlook[model][0].put(g);for(int j=0;j<Horizon;++j){Action acts[MAXP]{};fillActions(g,model,j,acts);acts[me]=action
(continuation(g.p[me],assumed,g.t));terrain.step(g,acts);outlook[model][j+1].put(g);}}void chooseObjective(){primary= -1;numFoes=0;dangerRange=1e9;double best=1e9;const Sample&s=outlook[0][0];for(int
k=0;k<n;++k){if(!foe(k)|| !obs->p[k].alive)continue;++numFoes;if(!s.ok[k])continue;double d=(s.p[k]-here).len();bool line=d<8500&&clear(here,s.p[k],tick);double proximity=d+(line?0:1700);if(s.d[k].st
!=D_HAND&&armed)proximity-=400;if(c().mode==M_TEAM){double other=d;for(int j=0;j<n;++j){if(j==me||foe(j)|| !s.ok[j])continue;const double distance=(s.p[j]-s.p[k]).len();if(distance+850<other&&clear(s.
p[j],s.p[k],tick))other=distance;}proximity+=std::clamp((d-other-850)* .38,0.0,880.0);}if(k==lastTarget)proximity-=230;if(obs->p[k].vis==0)proximity+=790;if(proximity<best){best=proximity;primary=k;}
if(line)dangerRange=std::min(dangerRange,d);}lastTarget=primary;tactical=dangerRange<8000;localFight=primary>=0&&dangerRange<4700;for(int k=0;k<n;++k){if(k!=me&&(dart_flying(s.d[k].st)||s.d[k].st==
D_RISE)&&(pos(s.d[k])-here).sq()<7000*7000)tactical=true;}bestSafe=nav.value(here,nav.safe,true);int cell=nav.id(here);const i64 fall=cell>=0?nav.nodes[cell].fall:0;const i64 remaining=fall<0?5000:
fall-tick;urgent=remaining<26||(remaining<65&&bestSafe>3800);const int leave=nav.timeToLeave(here);if(leave>=0&&tick+20>=leave&&bestSafe>1000)urgent=true;pickup=obs->my_dart().st==D_GROUND||obs->
my_dart().st==D_RISE;const V center{gi->M().width()/2,gi->M().height()/2};objective=pickup?pos(obs->my_dart()):primary>=0?s.p[primary]:center;nav.setTarget(objective,pickup);bestTarget=nav.value(here,
nav.target,true);safeRoute=urgent||primary<0||bestTarget>=Inf;if(pickup&&bestTarget<Inf&&remaining>36&&primary<0)safeRoute=false;objectiveBias=1.0;const V delta=objective-here;const V route=nav.
downhill(here,safeRoute?nav.safe:nav.target);const bool direct=delta.sq()<10000*10000&&nav.line(here,here+delta.unit().scaled(std::min(2.6,delta.len()/1000)),tick+7);wish=safeRoute|| !direct||
bestTarget>delta.len()*1.50+850?route:delta.unit();if(primary>=0&& !safeRoute&& !pickup&&direct&&localFight){const bool oppArmed=s.d[primary].st==D_HAND;const double d=delta.len();V dir=delta.unit();
double side= .58*handSide;if((lastMove.dot(dir.left())*handSide)< -350000)side= -side;if(armed&&oppArmed){const double preferred=desirableRange(primary);const double radial=std::clamp((d-preferred)/
1050,-1.1,1.1);wish=(dir.scaled(radial)+dir.left().scaled(side)).unit();objectiveBias= .55;}else if(!armed){const double wanted=oppArmed?5275:3275;const double radial=std::clamp((d-wanted)/700,-1.25,
.35);wish=(dir.scaled(radial)+dir.left().scaled(side)).unit();objectiveBias= .20;}}if(!wish.sq()&& !safeRoute&&direct&&delta.len()>60)wish=delta.unit();if(c().mode==M_TEAM&& !urgent&&tactical){V steer
;for(int k=0;k<n;++k){if(k==me||foe(k)|| !s.ok[k])continue;const V v=here-s.p[k];const double d=v.len();if(d<2450)steer=steer+v.unit().scaled(.90*(2450-d)/2450);}if(steer.sq()>110*110){V aim=(wish+
steer).unit();if(nav.body(here+aim.scaled(.38),tick+1))wish=aim;}}}double desirableRange(int k)const{if(numFoes>1)return 4250;const Track&tr=track[k];return 3780+720*std::clamp((.86-tr.speed)*3.2+ .38
*tr.guards,0.0,1.0);}struct Ray{std::array<V,Horizon+1>start,end;int first=Horizon+1,last=0,attacker= -1;i64 launch=0;V dir;double weight=0;};std::vector<Ray>rays;void makeRay(i64 launch,V origin,V
dir,double weight,int owner){Ray ray;ray.weight=weight;ray.attacker=owner;ray.launch=launch;ray.dir=dir;i64 left=c().range;V p=origin;for(int age=0;left>0&&age<Horizon;++age){const i64 t=launch+c().
throw_pre+age;if(t>=tick+Horizon)break;const i64 flight=std::min(left,std::max(c().dart_vmin,c().dart_v-c().dart_dec*age));left-=flight;V b{p.x+rdiv(dir.x*flight,1000),p.y+rdiv(dir.y*flight,1000)};
const bool hitWall=seg_wall(terrain.map(t),p.x,p.y,b.x,b.y,b.x,b.y);if(t<tick){const Frame*a=frame(t);const Frame*z=frame(t+1);V dest=z?pos(z->p):here;if(a&&segmentDistance2(p-pos(a->p),b-dest)<sqHit(
.97))return;}else{const int i=int(t-tick);ray.first=std::min(ray.first,i);ray.last=i+1;ray.start[i]=p;ray.end[i]=b;}p=b;if(hitWall)break;}if(ray.last>ray.first)rays.push_back(ray);}double sqHit(double
scale=1)const{const double r=(c().body_r+c().dart_r)*scale;return r*r;}void latentShots(i64 delayed){rays.clear();if(!tactical||c().throw_pre>=Horizon)return;const i64 start=std::max(delayed,tick-4);
for(int k=0;k<n;++k){if(!foe(k)|| !obs->p[k].alive|| !outlook[0][0].ok[k])continue;const V center=outlook[0][0].p[k];if((center-here).sq()>7600*7600)continue;for(i64 t=start;t<=tick+5;++t){const
Sample&s=t<tick?past[t%History]:outlook[0][t-tick];if(s.d[k].st!=D_HAND||s.st[k]!=S_FREE|| !s.ok[k])continue;const Frame*seen=frame(std::max<i64>(0,t-c().delay));const Frame*actual=frame(t);V px=
actual?pos(actual->p):here+vel(obs->me()).scaled(double(t-tick));V historic=seen?pos(seen->p):px;V v=seen?vel(seen->p):vel(obs->me());V at=s.p[k];const V origin=at+track[k].drive.scaled(c().run_v*c().
throw_pre*c().throw_move/100000.0);const double d=(px-origin).len();if(d<650||d>7800|| !clear(origin,px,t))continue;const double reach=std::clamp((6800.0-d)/2500,.28,1.0);double weight=reach*(t<=tick?
1.0:t<=tick+1? .74: .48);weight*=(numFoes>1? .87:1);if(track[k].offerings==0)weight*= .91;if(seen&&seen->p.expose==0&& !dart_flying(seen->d.st)&&seen->d.st!=D_RISE&&(historic-at).sq()>(c().see_r+260)*
(c().see_r+260)&&terrain.map(seen->at).at(cell_index(historic.x),cell_index(historic.y))==C_GRASS){weight*= .44;}const double lead=std::min(10.0,c().delay+c().throw_pre+d/c().dart_v);V aims[4]={
historic+v.scaled(lead),historic+v.scaled(lead* .50),historic,px+vel(obs->me()).scaled(2.3)};V prev;for(int a=0;a<4;++a){const V dir=(aims[a]-origin).unit();if(dir.sq()==0||(prev-dir).sq()<46*46)
continue;makeRay(t,origin,dir,weight*(a==0?1.0:a==1? .80:a==2? .57: .76),k);prev=dir;}}}}double latentRisk(const std::array<V,Horizon+1> &path,int end,const Game&g,const Plan&plan)const{double worst[
MAXP]{},sum[MAXP]{};int count[MAXP]{};for(const Ray&r:rays){double close=0;if(!g.p[r.attacker].alive&&g.p[r.attacker].dead_t<tick+r.first-c().throw_pre)continue;for(int i=r.first;i<std::min(end,r.last
);++i){const V d0=r.start[i]-path[i],d1=r.end[i]-path[i+1];if(d0.sq()>3300*3300&&d1.sq()>3300*3300)continue;const double d=segmentDistance2(d0,d1);const double margin=std::clamp((sqHit(1.90)-d)/(sqHit
(1.90)-sqHit(.80)),0.0,1.0);close=std::max(close,margin*(1.0- .042*i));}int k=r.attacker;++count[k];double x=close*r.weight;sum[k]+=x;worst[k]=std::max(worst[k],x);}double risk=0;for(int k=0;k<n;++k)
if(count[k])risk+=25.0*worst[k]+17.0*sum[k]/count[k];if(plan.a.act==A_DASH||plan.a.act==A_RECALL)risk*=1.28;if(plan.a.act==A_MELEE)risk*=armed? .97:1.45;return risk;}struct Trigger{int who= -1,kind=
A_NONE;i64 at=0;V aim;double priority=0,weight=0;};struct Hazard{Trigger trigger;Game world;};std::vector<Hazard>hazards;Action movingMelee(const Game&g,int who)const{const Player&a=g.p[who],&b=g.p[me
];if(!a.alive|| !b.alive||a.unknown|| !g.dash_moving(a)|| !c().dash_slash)return{};bool blade=g.d[who].st==D_HAND;if(!blade&&(b.st==S_STUN||(b.st==S_FREE&&b.timer>0)))return{};V source=pos(a),v=vel(a)
;const i64 pre=blade?c().slash_pre:c().kick_pre;if(pre>=Horizon)return{};for(int i=0;i<pre;++i){V change= -v;cap_len(change.x,change.y,c().acc);v=v+change;move_body(terrain.map(g.t+i),c().body_r,
source.x,source.y,v.x,v.y);if(!nav.on(source,g.t+i))return{};}V target=pos(b)+vel(b).scaled(pre*(b.st==S_FREE? .76:1.0));V diff=target-source;const double r=(blade?c().slash_reach:c().kick_reach)+45;
if(diff.sq()>r*r|| !clear(source,target,g.t+pre-1))return{};return action({},A_MELEE,diff);}Action triggerAction(const Game&g,const Trigger&tr,Action fallback)const{if(g.t==tr.at){const V dir{fallback
.mx,fallback.my};return action(dir,tr.kind,tr.aim);}if(tr.kind==A_DASH&&g.t>tr.at){Action melee=movingMelee(g,tr.who);if(melee.act)return melee;}return fallback;}bool createHazard(Trigger tr){Game g=
tr.at<tick?pastWorld[tr.at%History]:roots[0];if(g.t>tick||(tr.at<tick&&g.t!=tr.at)|| !g.p[tr.who].alive||g.p[tr.who].unknown)return false;double fit=1.0;while(g.t<tick){const Frame*f=frame(g.t);if(!f)
return false;g.p[me]=f->p;g.p[me].team=gi->team[me];g.d[me]=f->d;Action a[MAXP]{};fillActions(g,0,-1,a);a[me]=f->a;a[tr.who]=triggerAction(g,tr,a[tr.who]);terrain.step(g,a);if(!g.p[me].alive)return
false;const Frame*post=frame(g.t);const auto&actual=post?post->p:obs->me();const auto&actualD=post?post->d:obs->my_dart();if((g.p[me].st==S_STUN)!=(actual.st==S_STUN))return false;if((pos(g.p[me])-pos
(actual)).sq()>350*350)fit*= .80;if(g.d[me].st!=actualD.st)fit*= .84;}if(tr.at<tick){if(tr.kind==A_THROW&&g.d[tr.who].st!=D_OUT&&g.p[tr.who].st!=S_THROW)return false;if(tr.kind==A_DASH&&g.p[tr.who].st
!=S_DASH&&g.p[tr.who].st!=S_SLASH&&g.p[tr.who].st!=S_KICK&&g.p[tr.who].st!=S_SLASHED&&g.p[tr.who].st!=S_KICKED)return false;}g.p[me]=obs->me();g.p[me].team=gi->team[me];g.d[me]=obs->my_dart();tr.
weight*=fit;hazards.push_back({tr,std::move(g)});return true;}void chooseHazards(i64 delayed){hazards.clear();if(!tactical||n>4)return;std::vector<Trigger>possibles;const V motion=vel(obs->me());const
V routeMove=wish.scaled(c().run_v/1000.0);for(const Ray&r:rays){double best=0;for(int j=r.first;j<std::min(r.last,10);++j){const V mid=(r.start[j]+r.end[j]).scaled(.5);for(V v:{V{},motion,routeMove,
routeMove.scaled(1.54)}){V ahead=here+v.scaled(j+ .5);const double m=std::clamp((1750-(mid-ahead).len())/1400,0.0,1.0);best=std::max(best,m*(1- .042*j));}}if(best> .24)possibles.push_back({r.attacker,
A_THROW,r.launch,r.dir,best*r.weight,r.weight});}for(int k=0;k<n;++k){if(!foe(k)|| !obs->p[k].alive|| !outlook[0][0].ok[k])continue;const Sample&root=outlook[0][0];if((root.p[k]-here).sq()>5600*5600)
continue;const i64 earliest=std::max(delayed,tick-4);for(i64 t=earliest;t<=tick+1;++t){const Sample&s=t<tick?past[t%History]:outlook[0][t-tick];if(!s.ok[k]||s.st[k]!=S_FREE)continue;const bool blade=s
.d[k].st==D_HAND;const bool active=dart_flying(s.d[k].st)||s.d[k].st==D_RISE;const V x=s.p[k];const Frame*f=frame(t);V y=f?pos(f->p):here+motion.scaled(double(t-tick));V v=f?vel(f->p):motion;const
double d=(x-y).len();if(d>5600|| !clear(x,y,t))continue;V meet=here+motion.scaled(std::max<i64>(1,c().dash_pre+(t-tick)+2));if(const Frame*old=frame(std::max<i64>(0,t-c().delay))){const V pred=pos(old
->p)+vel(old->p).scaled(c().delay+c().dash_pre+c().dash_t* .65);if((pred-meet).sq()<1650*1650&&nav.on(pred,t))meet=meet.scaled(.57)+pred.scaled(.43);}if(c().dash_slash&&(blade||active||nav.clearance(
here)<1400)&&s.cd[k]==0&&d>1600&&(meet-x).sq()<5100*5100&&nav.on(x+(meet-x).unit().scaled(c().dash_v/1000.0),t)){const double p=std::clamp((5400-(meet-x).len())/4500,.14,.91);const double threat=blade
?1.0:active? .77: .58;const double immediacy=t<tick-1?1.08:t>tick? .86:1.0;possibles.push_back({k,A_DASH,t,(meet-x).unit(),p* .91*threat*immediacy,.89*threat});}const double reach=blade?c().
slash_reach:c().kick_reach;if(d<reach+720&&t+(blade?c().slash_pre:c().kick_pre)>tick-2){const V aim=y+v.scaled(blade?c().slash_pre:c().kick_pre)-x;const double p=std::clamp((reach+850-d)/1100,.20,1.0)
;const double threat=blade?1.0:active? .92: .71;possibles.push_back({k,A_MELEE,t,aim.unit(),p*1.08*threat,1.06*threat});}}}std::stable_sort(possibles.begin(),possibles.end(),[](const Trigger&a,const
Trigger&b){return a.priority>b.priority;});const int limit=n>2?5:6;int darts=0,dash=0;for(const Trigger&t:possibles){if(int(hazards.size())>=limit)break;if(t.kind==A_THROW&&darts>=limit-2&&dash==0&&
dangerRange<4700)continue;bool duplicate=false;for(const Hazard&h:hazards){const Trigger&q=h.trigger;if(q.who!=t.who||q.kind!=t.kind)continue;if(t.kind==A_MELEE||(iabs(q.at-t.at)<=1&&(q.aim-t.aim).sq(
)<165*165)||(t.kind==A_DASH&&(q.at<tick-1)==(t.at<tick-1)))duplicate=true;}if(duplicate|| !createHazard(t))continue;darts+=t.kind==A_THROW;dash+=t.kind==A_DASH;}}V ownThrowOrigin(V move)const{const
double pct=c().throw_move/100.0;V v=vel(obs->me());V p=here;for(int j=0;j<c().throw_pre;++j){V w=move.scaled(pct*c().run_v/1000)-v;cap_len(w.x,w.y,c().acc);v=v+w;move_body(terrain.map(tick+j),c().
body_r,p.x,p.y,v.x,v.y);}return p;}V intercept(V origin,int model,int k)const{i64 moved=0;i64 left=c().range;double best=1e9;V aim;const auto&f=outlook[model];for(int j=int(c().throw_pre);j<Horizon&&
left>0;++j){if(!f[j].ok[k])continue;const i64 step=std::min(left,std::max(c().dart_vmin,c().dart_v-c().dart_dec*(j-c().throw_pre)));V p=f[j].p[k]-origin;const double d=p.len();if(d<=moved+step){const
double mix=std::clamp((d-moved)/step,0.0,1.0);return(p+(f[j+1].p[k]-f[j].p[k]).scaled(mix)).unit();}if(d-moved-step<best){best=d-moved-step;aim=(f[j+1].p[k]-origin).unit();}moved+=step;left-=step;}
return best<1300?aim:V{};}double preThrow(V origin,V dir)const{double hits[Models][MAXP]{};V p=origin;i64 left=c().range;double pathLoss=0;for(int j=int(c().throw_pre);j<Horizon&&left>0;++j){i64 step=
std::min(left,std::max(c().dart_vmin,c().dart_v-c().dart_dec*(j-c().throw_pre)));left-=step;V b{p.x+rdiv(dir.x*step,1000),p.y+rdiv(dir.y*step,1000)};bool wall=seg_wall(terrain.map(tick+j),p.x,p.y,b.x,
b.y,b.x,b.y);for(int m=0;m<Models;++m)for(int k=0;k<n;++k){if(k==me|| !outlook[m][j].ok[k])continue;const V s=p-outlook[m][j].p[k],e=b-outlook[m][j+1].p[k];if(s.sq()>3400*3400&&e.sq()>3400*3400)
continue;const double d=segmentDistance2(s,e);const double val=std::clamp((sqHit(1.37)-d)/(sqHit(1.37)-sqHit(.54)),0.0,1.0);const bool canMove=outlook[m][j].st[k]==S_FREE;const double reaction=canMove
?std::clamp((j-c().delay-1)* .038,0.0,.30):0.0;hits[m][k]=std::max(hits[m][k],val*(1.0- .012*j-reaction));}p=b;if(wall){pathLoss=j<7? .10: .04;break;}}double score= -pathLoss;for(int m=0;m<Models;++m)
for(int k=0;k<n;++k){const double value= !foe(k)? -3.5:obs->p[k].vis?1.0: .62;score+=belief[k][m]*hits[m][k]*value;}return score;}struct Local{V land,after;V v;bool ok=true;};Local dashProbe(V aim,int
switchAt)const{Local r;V x=here;V v=vel(obs->me());for(int j=0;j<c().dash_pre+c().dash_t+c().dash_post;++j){const bool switched=switchAt>=0&&j>=switchAt;const bool move= !switched&&j>=c().dash_pre&&j<
c().dash_pre+c().dash_t;if(move){v=aim.scaled(c().dash_v/1000.0);}else{V dec= -v;cap_len(dec.x,dec.y,c().acc);v=v+dec;}move_body(terrain.map(tick+j),c().body_r,x.x,x.y,v.x,v.y);if(!move||j==c().
dash_pre+c().dash_t-1){if(!nav.on(x,tick+j)){r.ok=false;return r;}}if(move&&j==c().dash_pre+c().dash_t-1)v=v.scaled(c().run_v/double(c().dash_v));if(switchAt>=0&&j==switchAt+(armed?c().slash_pre:c().
kick_pre)-1)r.after=x;}r.land=x;if(switchAt<0)r.after=x;r.v=v;return r;}V meleeOrigin()const{const auto&p=obs->me();V x=here;V v=vel(p);for(int j=0;j<(armed?c().slash_pre:c().kick_pre);++j){V dec= -v;
cap_len(dec.x,dec.y,c().acc);v=v+dec;move_body(terrain.map(tick+j),c().body_r,x.x,x.y,v.x,v.y);}return x;}double meleePre(V x,int j,V aim,int activeModel= -1)const{const double reach=armed?c().
slash_reach:c().kick_reach;const double cs=(armed?c().slash_cos:c().kick_cos)*1e-6;const int r=std::min(j,Horizon);double score=0;for(int m=0;m<Models;++m){if(activeModel>=0&&m!=activeModel)continue;
const auto&s=outlook[m][r];const auto&prev=outlook[m][std::max(0,r-1)];double a=0;for(int k=0;k<n;++k){if(k==me)continue;if(s.ok[k]&&(armed||(prev.st[k]!=S_STUN&& !(prev.st[k]==S_FREE&&prev.timer[k]))
)){V d=s.p[k]-x;const double dd=d.sq();if(dd<=(reach+210)*(reach+210)&&(dd<c().body_r*c().body_r||d.dot(aim)>=cs*1000*std::sqrt(dd))&&clear(x,s.p[k],tick+r-1)){double f=std::clamp((reach+180-std::sqrt
(dd))/440.0,.15,1.0);if(foe(k))a+=f;else a-=2.6*f;}}if(armed&&c().block&&dart_flying(prev.d[k].st)){const V p=pos(prev.d[k]);V d=p-x;if(d.sq()<=reach*reach&&d.dot(aim)>=c().block_cos*d.len()&&clear(x,
p,tick+r-1))a+= .63;}}score+=(primary>=0?belief[primary][m]: .25)*a;}return score;}double positionValue(V x,const Sample&s,i64 end)const{const auto&mf=safeRoute?nav.safe:nav.target;const int d0=
safeRoute?bestSafe:bestTarget;const int d1=nav.value(x,mf);const int hs=nav.value(x,nav.safe);double v=0;if(d0<Inf&&d1<Inf)v+=std::clamp((d0-d1)* .0052,-19.0,19.0)*objectiveBias;if(primary>=0&& !
pickup&&localFight&& !safeRoute&&s.ok[primary]){const auto&u=outlook[0][0];const bool oppArmed=s.d[primary].st==D_HAND;const double before=(u.p[primary]-here).len();const double after=(s.p[primary]-x)
.len();double range=armed?(oppArmed?desirableRange(primary):1060):(oppArmed?5050:3050);v+=std::clamp((std::abs(before-range)-std::abs(after-range))* .006,-17.5,14.0);if(armed&& !oppArmed)v+=std::clamp
((before-after)* .004,-8.0,9.0);if(oppArmed&&after<c().slash_reach+(armed?700:2250)&&clear(x,s.p[primary],end)){const double range=c().slash_reach+(armed?700:2250);v-=(armed?16.0:40.0)*std::max(0.0,
1.0-after/range);}}if(!safeRoute&&bestSafe<Inf&&hs<Inf&&tick+80>=c().col_start)v+=std::clamp((bestSafe-hs)* .0025,-10.0,10.0);int cell=nav.id(x);if(cell>=0){int f=nav.nodes[cell].fall;if(f>=0)v-=std::
clamp((int(end)+27-f)* .78,0.0,29.0);const int leave=nav.nodes[cell].latest;if(leave>=0&&leave<end+24&&bestSafe>1000)v-=std::clamp((end+24-leave)* .62,0.0,18.0);if(nav.nodes[cell].grass&&armed&&obs->
me().expose<=end-tick&&(!localFight||dangerRange>c().see_r+430)){double stealth=4.8;if(primary>=0&&s.ok[primary]&&clear(x,s.p[primary],end)&&(s.p[primary]-x).sq()<=5300*5300)stealth+=2.1;v+=numFoes>1?
1.20*stealth:stealth;}}const double edge=nav.clearance(x);v-=(localFight||urgent? .004: .0024)*std::max(0.0,1150.0-edge);int nearArmed=0;for(int k=0;k<n;++k){if(k==me|| !s.ok[k])continue;double d=(s.p
[k]-x).len();if(!foe(k)){if(d<2350)v-=8.2*(1.0-d/2350);continue;}if(numFoes>1&&d<4800&&s.d[k].st==D_HAND)++nearArmed;}if(nearArmed>1)v-=4.2*(nearArmed-1);return v;}V counterAim(const Game&g,int k,int
j,const std::array<V,Horizon+1> &path,V enemyWalk)const{const i64 viewed=std::max<i64>(0,g.t-c().delay);const Frame*f=frame(viewed);const int i=std::max(0,j-int(c().delay));V x=f?pos(f->p):path[i],v=f
?vel(f->p):i>0?path[i]-path[i-1]:vel(obs->me());const Player&phase=f?f->p:g.p[me];if(f&&f->p.expose==0&& !dart_flying(f->d.st)&&(pos(g.p[k])-x).sq()>c().see_r*c().see_r&&terrain.map(viewed).at(
cell_index(x.x),cell_index(x.y))==C_GRASS)return{};const V origin=pos(g.p[k])+enemyWalk.scaled(c().throw_pre*c().run_v*c().throw_move/100000.0);double travel=0;for(int t=0;t<g.t-viewed+10;++t){V
movement=v;if(phase.st==S_DASH&&f){const i64 timer=phase.timer-t;if(timer>c().dash_post&&timer<=c().dash_t+c().dash_post)movement=V{phase.ax,phase.ay}.scaled(c().dash_v/1000.0);else movement={};if(
timer<=0)movement=V{phase.ax,phase.ay}.scaled(c().run_v* .58/1000.0);}else if(phase.st==S_STUN&&f){if(t<phase.timer)v=v.scaled(c().kick_keep/1000.0);else movement={};}else if(phase.st==S_RECALL||phase
.st==S_SLASH||phase.st==S_KICK||phase.st==S_SLASHED||phase.st==S_KICKED){if(t<phase.timer)movement={};}else if(!f&&(g.p[me].st==S_DASH||g.p[me].st==S_STUN)&&t>5){movement=v.scaled(.65);}V next=x;
move_body(terrain.map(viewed+t),c().body_r,next.x,next.y,movement.x,movement.y);if(nav.on(next,viewed+t)||phase.st==S_DASH||phase.st==S_STUN)x=next;const int age=t-int(g.t-viewed+c().throw_pre);if(age
<0)continue;travel=std::min<double>(c().range,travel+std::max(c().dart_vmin,c().dart_v-age*c().dart_dec));if((x-origin).len()<=travel+c().dart_r+c().body_r-240){if(!clear(origin,x,viewed+t)||(x-pos(g.
p[me])).sq()>3300*3300)break;return(x-origin).unit();}}return{};}Action reactiveEnemy(const Game&g,int k,int model,int j,Action a,const std::array<V,Horizon+1> &path)const{const Player&p=g.p[k];if((
model==1||model==3)&&foe(k)&&p.st==S_DASH&&g.dash_moving(p)){Action m=movingMelee(g,k);if(m.act)return m;}if(!foe(k)|| !p.alive||p.unknown||p.st!=S_FREE|| !g.p[me].alive)return a;const V x=pos(p),toUs
=pos(g.p[me])-x;const double dist=toUs.len();const bool hasBlade=g.d[k].st==D_HAND;if(model==1&&dist<(hasBlade?c().slash_reach:c().kick_reach)+80&&(hasBlade||g.p[me].st!=S_STUN)&&clear(x,pos(g.p[me]),
g.t)){return action({},A_MELEE,toUs+vel(g.p[me]).scaled(1.2));}const bool hasOpening=g.p[me].st!=S_FREE||(g.d[me].st!=D_HAND&&(n==4||dist<4350))||(n==4&&track[k].speed> .77);if(model==2&&n<=4&&
hasBlade&&(j<=2||j==5)&&dist>1740&&dist<(g.d[me].st==D_HAND?4320:5500)&&hasOpening&&clear(x,pos(g.p[me]),g.t)){const V go{a.mx,a.my};const V aim=counterAim(g,k,j,path,go);if(aim.sq())return action(go,
A_THROW,aim);}if(model>=1&&g.d[me].st==D_OUT&&g.d[me].age+c().throw_pre>=c().delay+1&&dist<10000){const Dart&d=g.d[me];const V posD=pos(d);const V ray{d.vx,d.vy};const V delta=x-posD;const double
along=delta.dot(ray)/1000;const double side=delta.dot(ray.left())/1000;if(along> -250&&along<d.left+900&&std::abs(side)<1530&&clear(posD,x,g.t)){const V out=ray.left().scaled(side>0?1: -1);const
double speed=std::min(d.left,dart_step_len(c(),d));const V next=posD+ray.scaled(speed/1000);Dart z=d;++z.age;z.left-=int(speed);const V after=next+ray.scaled(std::min(z.left,dart_step_len(c(),z))/
1000.0);if(model!=2&&hasBlade&&c().block&&(next-x).sq()<=c().slash_reach*c().slash_reach&&segmentDistance2(posD-x,next-x)>sqHit(1.02)&&segmentDistance2(next-x,after-x)<sqHit(1.12))return action({},
A_MELEE,next-x);if(nav.on(x+out.scaled(.35),g.t))return action(out);if(model>=2&&nav.on(x-out.scaled(.35),g.t))return action(-out);}}return a;}Action followPlan(const Game&g,const Plan&plan,int j)
const{if(!j)return plan.a;if(j==plan.switchAt&&g.dash_moving(g.p[me])&&plan.foe>=0&&g.p[plan.foe].alive&& !g.p[plan.foe].unknown){V to=pos(g.p[plan.foe])+vel(g.p[plan.foe]).scaled(1.1)-pos(g.p[me])-
vel(g.p[me]).scaled(.68);return action({},A_MELEE,to);}if(g.p[me].st==S_RECALL)return{};const V move{plan.a.mx,plan.a.my};V go=j<=2?move:continuation(g.p[me],move,g.t);if(plan.a.act==A_DASH&&g.p[me].
st==S_FREE)go=continuation(g.p[me],wish,g.t);return action(go);}double hazardRisk(const Plan&plan)const{if(hazards.empty())return 0;double worst=0,total=0;for(const Hazard&h:hazards){Game g=h.world;
int k=h.trigger.who;double loss=0;const int duration=h.trigger.kind==A_DASH?11:9;for(int j=0;j<duration;++j){Action a[MAXP]{};fillActions(g,0,j,a);a[me]=followPlan(g,plan,j);a[k]=triggerAction(g,h.
trigger,a[k]);const Dart d0=g.d[k];const V start=pos(g.p[me]);const int blocks=int(g.p[me].n_block);terrain.step(g,a);if(!g.p[me].alive){const bool trade= !g.p[k].alive&&g.p[k].dead_t==g.p[me].dead_t;
const double hit=trade?37:122;const double commit=plan.a.act==A_DASH||plan.a.act==A_MELEE?1.12:1.0;loss=hit*(1- .041*j)*commit;break;}if(g.over)break;if(g.p[me].st==S_STUN&&obs->me().st!=S_STUN){const
double sting=dart_flying(g.d[k].st)?50:36;loss=std::max(loss,sting*(1- .041*j));}if(dart_flying(d0.st)&&g.p[me].n_block==blocks){V r0=pos(d0)-start;V r1=pos(g.d[k])-pos(g.p[me]);if(r0.sq()<2200*2200||
r1.sq()<2200*2200){const double md=segmentDistance2(r0,r1);const double margin=std::clamp((sqHit(1.73)-md)/(sqHit(1.73)-sqHit()),0.0,1.0);loss=std::max(loss,25.0*margin*(1- .055*j));}}}loss*=h.trigger
.weight;worst=std::max(worst,loss);total+=loss;}return.56*worst+ .44*total/hazards.size();}double evaluate(const Plan&plan,int model,double*riskOut=nullptr)const{const int kind=int(plan.a.act);int h=
kind==A_THROW||kind==A_RECALL?Horizon:kind==A_DASH?11:NearH;if(kind==A_MELEE&& !armed)h=Horizon;if(kind==A_DASH&&plan.switchAt>=0&& !armed)h=Horizon;if(n>4&&kind!=A_THROW&&h>11)h=11;if(c().mode==
M_TEAM&&kind==A_NONE&&dart_flying(obs->my_dart().st))h=12;Game g=roots[model];const V move{plan.a.mx,plan.a.my};std::array<V,Horizon+1>path{};path[0]=here;const int liveAtStart=g.alive_count();int end
=0;int have=g.d[me].st;int tookHold= -1;int oldBlocks=int(g.p[me].n_block);int oldKicks=int(g.p[me].kick_hits);int oldTeamKicks=int(g.p[me].kick_hits_team);double nearMiss[MAXP]{};double friendlyMiss[
MAXP]{};const double hit=c().body_r+c().dart_r;bool wasAlive[MAXP]{};for(int k=0;k<n;++k)wasAlive[k]=g.p[k].alive&& !g.p[k].unknown;for(int j=0;j<h;++j){Action a[MAXP]{};fillActions(g,model,j,a);if(
model)for(int k=0;k<n;++k)if(k!=me)a[k]=reactiveEnemy(g,k,model,j,a[k],path);a[me]=followPlan(g,plan,j);std::array<Dart,MAXP>darts;for(int k=0;k<n;++k)if(k!=me)darts[k]=g.d[k];const Dart mine=g.d[me];
const int blocks=int(g.p[me].n_block);terrain.step(g,a);if(tookHold<0&&(have==D_GROUND||have==D_RISE)&&g.d[me].st==D_HAND)tookHold=j;path[j+1]=pos(g.p[me]);if(c().mode==M_TEAM&&(dart_flying(mine.st)||
(mine.st==D_RISE&&g.d[me].st==D_CALL))){const V a=pos(mine),b=pos(g.d[me]);for(int k=0;k<n;++k){if(k==me||foe(k)|| !wasAlive[k]||(!g.p[k].alive&&g.p[k].dead_t<tick+j))continue;V p0{g.p[k].px,g.p[k].py
};V r0=a-p0,r1=b-pos(g.p[k]);if(r0.sq()>2300*2300&&r1.sq()>2300*2300)continue;const double near=segmentDistance2(r0,r1);const double cost=std::clamp((sqHit(1.68)-near)/(sqHit(1.68)-sqHit()),0.0,1.25);
friendlyMiss[k]=std::max(friendlyMiss[k],32*cost*(1- .021*j));}}for(int k=0;k<n;++k){if(k==me|| !dart_flying(darts[k].st))continue;V p0=pos(darts[k]),p1=pos(g.d[k]);if(g.p[me].n_block>blocks&&g.d[k].
st==D_GROUND&&p0==p1)continue;V r0=p0-path[j],r1=p1-path[j+1];if(r0.sq()>2500*2500&&r1.sq()>2500*2500)continue;const double x=std::sqrt(segmentDistance2(r0,r1));const bool bending=darts[k].st!=D_OUT;
const double margin=bending?735:525;const double loss=std::clamp((hit+margin-x)/margin,0.0,1.35);nearMiss[k]=std::max(nearMiss[k],loss*(bending?33.5:29.0)*(1- .041*j));}end=j+1;if(g.over&&liveAtStart>
1)break;if(!g.p[me].alive&&(c().mode!=M_DUEL||g.p[me].dead_t+1<g.t))break;}double v=positionValue(path[std::min(end,7)],outlook[model][std::min(end,7)],tick+std::min(end,7));for(int k=0;k<n;++k)v-=
nearMiss[k];for(int k=0;k<n;++k)v-=friendlyMiss[k];if(kind==A_NONE&&move.sq()){v+=2.4*wish.dot(move.unit())/1e6;if(lastMove.sq())v+= .82*lastMove.dot(move.unit())/1e6;}if(kind==A_DASH){v-=urgent?3.2:
8.4;if(!armed&& !urgent&&numFoes>0&&primary>=0&&g.p[primary].alive&&(g.d[primary].st==D_HAND||g.d[primary].st==D_OUT)&&g.d[me].st!=D_HAND)v-=13.0;}if(kind==A_THROW){v-=dangerRange<3900?15.5:17.0;if(
primary>=0&&roots[model].p[primary].st==S_FREE&&roots[model].d[primary].st==D_HAND)v-=std::clamp((dangerRange-3900.0)* .023,0.0,72.0);}if(kind==A_MELEE)v-=armed?9.5:9.0;if(kind==A_MELEE&&numFoes<=1&&
have==D_GROUND&&bestTarget<2350&&dangerRange<3900){double seize=std::clamp((2350-bestTarget)* .004,0.0,9.4);v-=5.5+seize*(1.20-std::clamp(plan.quick,0.0,1.0)* .72);if(g.p[me].kick_hits==oldKicks)v-=4;
}if(kind==A_MELEE&&obs->me().st==S_DASH&& !armed)v-=2;if(have==D_HAND&&g.d[me].st==D_GROUND){v-=18.0;if(primary>=0&&g.p[primary].alive&&g.d[primary].st==D_HAND)v-=12;}if(g.p[me].n_block>oldBlocks)v+=
20.2+4*std::min<i64>(2,g.p[me].n_block-oldBlocks-1);if(g.p[me].kick_hits>oldKicks)v+=12*(g.p[me].kick_hits-oldKicks);if(g.p[me].kick_hits_team>oldTeamKicks)v-=48*(g.p[me].kick_hits_team-oldTeamKicks);
if(tookHold>=0&&g.d[me].st==D_HAND){v+=24;if(numFoes<=1)v+=std::max(0,7-tookHold)*(kind==A_RECALL||have==D_RISE? .80:2.25);}if(have==D_GROUND&&g.d[me].st==D_CALL)v+=11;if(have==D_GROUND&&kind==
A_RECALL&&dangerRange<4700)v-=15+std::max(0.0,(4400-dangerRange)* .011);if(have==D_RISE&&g.d[me].st==D_GROUND)v-=2.8;if(dart_flying(have)&&g.d[me].st==D_HAND)v+=9;if(dart_flying(have)&&g.d[me].st==
D_GROUND)v-=5;if(g.p[me].st==S_STUN&&obs->me().st!=S_STUN)v-=18;int opposingDead=0;for(int k=0;k<n;++k){if(k==me|| !wasAlive[k]||g.p[k].alive)continue;const auto&ep=g.p[k];if(!foe(k)){v-=ep.killer==me
?285:15;continue;}++opposingDead;if(ep.killer==me){const double scale=kind==A_THROW? .067: .029;const double immediate=1.0-std::clamp<double>((ep.dead_t-tick-c().delay)*scale,0.0,.53);const bool
uncertain= !obs->p[k].vis;v+=(numFoes<=1?177:101)*immediate*(uncertain? .62:1.0);}else if(c().mode==M_FFA)v+=21;else if(c().mode==M_DUEL&&g.p[me].alive&& !urgent)v+=36;}if(!g.p[me].alive){const auto&p
=g.p[me];if(c().mode==M_DUEL&&opposingDead>0)return-46;double penalty=c().mode==M_FFA&&numFoes>1?227:276;if(p.cause==K_FALL&&p.killer<0)penalty=360;v-=penalty*(1.0-std::clamp<double>((p.dead_t-tick-4)
* .035,0.0,.40));}if(riskOut){*riskOut=latentRisk(path,end,g,plan);v-= *riskOut;}return v;}void addPlan(std::vector<Plan> &set,Action a,double quick=0,int when= -1,int foe= -1)const{set.push_back({a,
when,foe,quick,0,-1e9});}void flightHeadings(std::vector<V> &v)const{if(!tactical||n>4)return;struct Evasion{V perpendicular;double quality=0.0;};Evasion first,second;for(int k=0;k<n;++k){if(k==me)
continue;Evasion best;for(int j=0;j<6;++j){const auto&a=outlook[0][j].d[k];const auto&d=outlook[0][j+1].d[k];if(!dart_flying(a.st)|| !dart_flying(d.st))continue;V start=pos(a),end=pos(d),ray=end-start
;if(ray.sq()<55*55)continue;const double radius=c().body_r+c().dart_r+j*c().run_v* .64+270;const double dd=segmentDistance2(start-here,end-here);if(dd>radius*radius)continue;V away=ray.unit().left();
if((here-start).dot(away)<0)away= -away;const double value=(1.0-std::sqrt(dd)/radius)*(1.0- .085*j);if(value>best.quality)best={away,value};}if(best.quality>first.quality){second=first;first=best;}
else if(best.quality>second.quality){second=best;}}if(first.quality> .04){const V w=first.perpendicular;v.insert(v.end(),{w,-w,w.rotated(.31),w.rotated(- .31)});}if(second.quality> .10){const V w=
second.perpendicular;v.insert(v.end(),{w,-w,(w+first.perpendicular).unit()});}const Dart&item=obs->my_dart();if((item.st==D_BACK||item.st==D_CALL)&&item.age>c().dart_hang&&(pos(item)-here).sq()<4000*
4000&&dangerRange>2350){v.push_back((pos(item)-here).unit());if(primary>=0&&(outlook[0][4].p[primary]-here).sq()<5100*5100){const V e=outlook[0][4].p[primary];v.push_back((e+(e-pos(item)).unit().
scaled(1.18)-here).unit());}}}std::vector<V>moves()const{std::vector<V>v{wish,V{},vel(obs->me()).unit()};const int stride=tactical&&n<=4?1:2;for(int i=0;i<int(ring.size());i+=stride)v.push_back(ring[i
]);flightHeadings(v);if(pickup&&numFoes<=1&& !urgent&&(objective-here).sq()<3150*3150){const V to=(objective-here).unit();v.insert(v.end(),{to,to.scaled(.52),to.rotated(.38),to.rotated(- .38)});}if(
wish.sq()){v.push_back(wish.scaled(.5));v.push_back(wish.rotated(handSide*Pi/6));v.push_back(wish.rotated(-handSide*Pi/6));}std::vector<V>unique;for(V a:v){bool duplicate=false;for(V b:unique)if((a-b)
.sq()<57*57){duplicate=true;break;}if(!duplicate)unique.push_back(a);}return unique;}void generateThrow(std::vector<Plan> &plans)const{if(!armed||dangerRange>7950||urgent||c().throw_pre>=Horizon-1)
return;std::vector<V>ms{wish,vel(obs->me()).unit(),{}};if(primary>=0){V rel=(outlook[0][0].p[primary]-here).unit();ms.push_back(rel.left().scaled(handSide));ms.push_back(-rel.left().scaled(handSide));
}std::vector<Plan>shots;for(size_t i=0;i<ms.size();++i){V move=ms[i];bool duplicate=false;for(size_t j=0;j<i;++j)if((move-ms[j]).sq()<110*110)duplicate=true;if(duplicate)continue;const V origin=
ownThrowOrigin(move);if(!nav.body(origin,tick+c().throw_pre-1))continue;std::vector<V>angles;auto admit=[&](V dir){if(!dir.sq())return;for(V q:angles)if((q-dir).sq()<33*33)return;angles.push_back(dir)
;};for(int k=0;k<n;++k){if(!foe(k)|| !outlook[0][0].ok[k]||(outlook[0][0].p[k]-here).sq()>8500*8500)continue;V center;V front[Models];for(int m=0;m<Models;++m){const V a=intercept(origin,m,k);front[m]
=a;center=center+a.scaled(belief[k][m]);admit(a);if(m==0||m==1){admit(a.rotated(.105));admit(a.rotated(- .105));}}admit(center.unit());if(n<=4){admit((front[0]+front[2]).unit());admit((front[0]+front[
3]).unit());}}for(V dir:angles){double val=preThrow(origin,dir);if(val> .15)addPlan(shots,action(move,A_THROW,dir),val);}}std::stable_sort(shots.begin(),shots.end(),[](const Plan&a,const Plan&b){
return a.quick>b.quick;});int count=0;for(const Plan&p:shots){bool near=false;for(const Plan&q:plans){if(q.a.act!=A_THROW)continue;const V da{p.a.ax-q.a.ax,p.a.ay-q.a.ay};const V dm{p.a.mx-q.a.mx,p.a.
my-q.a.my};if(da.sq()<44*44&&dm.sq()<530*530)near=true;}if(near)continue;addPlan(plans,p.a,p.quick);if(++count>=(n>4?5:9))break;}}void generateMelee(std::vector<Plan> &plans)const{if((armed?c().
slash_pre:c().kick_pre)>=Horizon)return;V x=meleeOrigin();int step=int(std::min<i64>(Horizon,armed?c().slash_pre:c().kick_pre));bool relevant=false;std::vector<V>dirs;auto admit=[&](V dir){if(!dir.sq(
))return;for(V q:dirs)if((q-dir).sq()<140*140)return;dirs.push_back(dir);};const double reach=armed?c().slash_reach:c().kick_reach;for(int m=0;m<Models;++m)for(int k=0;k<n;++k){if(k==me)continue;const
auto&f=outlook[m];V d=f[step].p[k]-x;if(foe(k)&&f[step].ok[k]&&d.sq()<(reach+310)*(reach+310)){admit(d.unit());relevant=true;}const auto&old=f[std::max(0,step-1)].d[k];if(armed&&c().block&&dart_flying
(old.st)){V delta=pos(old)-x;if(delta.sq()<(reach+180)*(reach+180)){admit(delta.unit());relevant=true;}}}if(!relevant)return;const size_t z=dirs.size();for(size_t i=0;i<z;++i)for(size_t j=i+1;j<z;++j)
{if(dirs[i].dot(dirs[j])> - .25e6)admit((dirs[i]+dirs[j]).unit());if(dirs.size()>=20)break;}std::vector<Plan>ps;for(V dir:dirs){double quality=meleePre(x,step,dir);if(quality> .07)addPlan(ps,action(
wish,A_MELEE,dir),quality);}std::stable_sort(ps.begin(),ps.end(),[](const Plan&a,const Plan&b){return a.quick>b.quick;});for(int i=0;i<std::min<int>(7,int(ps.size()));++i)addPlan(plans,ps[i].a,ps[i].
quick);}void generateDash(std::vector<Plan> &plans)const{if(obs->me().cd!=0||c().dash_v==0||c().dash_pre+c().dash_t+c().dash_post>=Horizon)return;std::vector<V>dirs{wish.unit()};for(size_t i=0;i<ring.
size();i+=n>4?3:2)dirs.push_back(ring[i]);if(!localFight||urgent||pickup){for(V u:nav.jumpHeadings(here,safeRoute)){bool same=false;for(V v:dirs)if((u-v).sq()<77*77)same=true;if(!same)dirs.push_back(u
);}}const int pen=int(c().dash_pre+c().dash_t-1);if(primary>=0){const V a=(outlook[0][std::min(pen,Horizon)].p[primary]-here).unit();dirs.push_back(a);dirs.push_back(a.rotated(.20));dirs.push_back(a.
rotated(- .20));}std::vector<Plan>bridges,pounce;for(V u:dirs){if(!u.sq())continue;Local l=dashProbe(u,-1);if(l.ok&&(l.land-here).sq()>750*750){const double merit=positionValue(l.land,outlook[0][std::
min(pen,Horizon)],tick+pen)+3*wish.dot(u)/1e6;addPlan(bridges,action(wish,A_DASH,u),merit);}if(!c().dash_slash|| !localFight||(armed?c().slash_pre:c().kick_pre)>=Horizon)continue;for(int j=int(c().
dash_pre+1);j<=pen;++j){if(j>=Horizon-3)break;Local stop=dashProbe(u,j);if(!stop.ok)continue;const int r=j+int(armed?c().slash_pre:c().kick_pre);if(r>Horizon)continue;for(int k=0;k<n;++k){if(!foe(k)||
!outlook[0][r].ok[k])continue;V d=outlook[0][r].p[k]-stop.after;if(d.sq()>1850*1850)continue;const double merit=meleePre(stop.after,r,d.unit());if(merit> .23)addPlan(pounce,action(wish,A_DASH,u),merit
- .06*(j-c().dash_pre),j,k);}}}std::stable_sort(bridges.begin(),bridges.end(),[](const Plan&a,const Plan&b){return a.quick>b.quick;});std::stable_sort(pounce.begin(),pounce.end(),[](const Plan&a,const
Plan&b){return a.quick>b.quick;});for(int i=0;i<std::min<int>(tactical?6:4,int(bridges.size()));++i)addPlan(plans,bridges[i].a,bridges[i].quick);for(int i=0;i<std::min<int>(n>4?3:6,int(pounce.size()))
;++i)addPlan(plans,pounce[i].a,pounce[i].quick,pounce[i].switchAt,pounce[i].foe);}Action decide(const Obs&o){if(!o.me().alive)return{};obs= &o;tick=o.t;terrain.simulations=0;here=pos(o.me());armed=o.
my_dart().st==D_HAND;const i64 delayed=std::max<i64>(0,tick-c().delay);updateTracks(o,delayed);updateBelief();nav.update(tick);const bool dashActive=c().dash_slash&&o.me().st==S_DASH&&o.me().timer>c()
.dash_post&&o.me().timer<=c().dash_post+c().dash_t;Action response;if(o.me().st==S_FREE||o.me().st==S_RECALL||o.me().st==S_THROW||o.me().st==S_THROWN||dashActive){prepareHidden(o,delayed);for(int m=0;
m<Models;++m){reconstruct(o,delayed,m);forecast(m);}rememberForecast();chooseObjective();latentShots(delayed);chooseHazards(delayed);std::vector<Plan>plans;plans.reserve(64);if(!dashActive){for(V move
:moves())addPlan(plans,action(move));}else{addPlan(plans,action({}));}if(o.me().st==S_FREE){generateDash(plans);generateThrow(plans);if(c().recall&&o.my_dart().st==D_GROUND&&bestTarget>2200&& !urgent
&&(dangerRange>4200||(dangerRange>3100&&roots[0].d[primary].st!=D_HAND)))addPlan(plans,action({},A_RECALL));}if(o.me().st==S_FREE||o.me().st==S_RECALL||dashActive)generateMelee(plans);for(Plan&p:plans
){p.seed=evaluate(p,0,&p.risk);if(p.a.act==A_THROW)p.seed+=14.0*p.quick;}std::stable_sort(plans.begin(),plans.end(),[](const Plan&a,const Plan&b){auto merit=[](const Plan&p){return p.seed+(p.a.act==
A_THROW?29*p.quick:0.0);};return merit(a)>merit(b);});double value= -1e10;int used=0;int counts[6]{};for(const Plan&p:plans){const int group=p.switchAt>=0?5:int(p.a.act);if(++counts[group]>(group==
A_NONE?5:4))continue;if(used>=(n>4?6:13))break;if(used>=5&&terrain.simulations>=(n>4?970:n==4?1650:2010))break;if(p.seed<plans.front().seed-(tactical?260:24))continue;double score=p.seed;if(tactical||
pickup||dashActive){double v1=evaluate(p,1),v2=evaluate(p,2),v3=evaluate(p,3);if(p.a.act==A_THROW){const double q=14.0*p.quick;v1+=q;v2+=q;v3+=q;}const std::array<double,Models>weights=primary>=0?
belief[primary]:std::array<double,Models>{.39,.23,.19,.19};score=weights[0]*p.seed+weights[1]*v1+weights[2]*v2+weights[3]*v3-(1.0-weights[0])*p.risk;const double lo=std::min({p.seed,v1-p.risk,v2-p.
risk,v3-p.risk});if(lo< -50)score+= .18*(lo-score);}score-=hazardRisk(p)*(n==2? .78: .70);if(score>value){value=score;response=p.a;}++used;}}if(c().mode==M_TEAM){int code=nav.id(here);if(code>=0&&code
<4096&&c().msg_max>=0xA000+code)response.msg=0xA000+code;}if(response.mx||response.my)lastMove=V{response.mx,response.my}.unit();Frame&f=history[tick%History];f.at=tick;f.p=o.me();f.d=o.my_dart();f.a=
response;return response;}};}}
namespace policy_glm{using namespace dart;struct Bot{static const int HN=950;struct HRec{Player me;Dart md;Action act;bool valid=false;};HRec hist[HN];std::vector<int>safe_dist;std::vector<unsigned
char>walk0;std::vector<i64>flight_cum;std::vector<int>dmap[8];int dmap_n=0;i64 safe_cx=0,safe_cy=0;i64 cpu0=0;i64 lastx[8]={},lasty[8]={},lastt[8]={};bool ever_seen[8]={};int softn=0;i64 softx[8]={},
softy[8]={};struct Cand{Action a0;i64 mdx=0,mdy=0;bool engage=false;int horizon=14;};void init(const GameInfo&gi){const Map&M=gi.M();const int n=M.nx*M.ny;walk0.assign(n,0);for(int i=0;i<n;++i)walk0[i
]=(M.c[i]==C_FLOOR||M.c[i]==C_GRASS)?1:0;safe_dist.assign(n,-1);std::vector<std::pair<int,int>>heap;auto push=[&](int d,int i){heap.push_back({d,i});std::push_heap(heap.begin(),heap.end(),std::greater
<std::pair<int,int>>());};auto pop=[&](){const std::pair<int,int>p=heap.front();std::pop_heap(heap.begin(),heap.end(),std::greater<std::pair<int,int>>());heap.pop_back();return p;};for(int i=0;i<n;++i
)if(M.w[i]<0&&walk0[i]){safe_dist[i]=0;push(0,i);}if(heap.empty()){int lw= -1;for(int i=0;i<n;++i)if(M.w[i]>=0)lw=std::max(lw,(int)M.w[i]);for(int i=0;i<n;++i)if(M.w[i]==lw&&walk0[i]){safe_dist[i]=0;
push(0,i);}}while(!heap.empty()){const std::pair<int,int>t=pop();if(safe_dist[t.second]!=t.first)continue;const int x=t.second%M.nx,y=t.second/M.nx;for(int dy= -1;dy<=1;++dy)for(int dx= -1;dx<=1;++dx)
{if(!dx&& !dy)continue;const int a=x+dx,b=y+dy;if(a<0||b<0||a>=M.nx||b>=M.ny)continue;const int j=b*M.nx+a;if(!walk0[j])continue;if(dx&&dy&&(!walk0[y*M.nx+a]|| !walk0[b*M.nx+x]))continue;const int nd=
t.first+((dx&&dy)?14:10);if(safe_dist[j]<0||nd<safe_dist[j]){safe_dist[j]=nd;push(nd,j);}}}i64 sx=0,sy=0,cnt=0;for(int y=0;y<M.ny;++y)for(int x=0;x<M.nx;++x)if(safe_dist[y*M.nx+x]==0){sx+=cell_center(
x);sy+=cell_center(y);++cnt;}if(cnt){safe_cx=sx/cnt;safe_cy=sy/cnt;}flight_cum.clear();flight_cum.push_back(0);i64 acc=0;for(int s=1;s<=60;++s){acc+=imax(gi.cfg.dart_vmin,gi.cfg.dart_v-(s-1)*gi.cfg.
dart_dec);flight_cum.push_back(acc);}}static bool dash_moving_st(const Config&cf,const Player&P){return P.st==S_DASH&&P.timer>cf.dash_post&&P.timer<=cf.dash_t+cf.dash_post;}static void predict_pos(
const Config&cf,const Player&E,i64 steps,i64&px,i64&py){px=E.x;py=E.y;if(E.st==S_DASH&&dash_moving_st(cf,E)){const i64 move_left=E.timer-cf.dash_post;const i64 m=imin(steps,move_left);px+=rdiv(E.ax*cf
.dash_v,1000)*m;py+=rdiv(E.ay*cf.dash_v,1000)*m;return;}if(E.st==S_SLASH||E.st==S_SLASHED||E.st==S_KICK||E.st==S_KICKED||E.st==S_STUN||E.st==S_RECALL)return;const i64 pct=(E.st==S_THROW||E.st==
S_THROWN)?cf.throw_move:100;const i64 sp=rdiv(cf.run_v*pct,100);if(ilen(E.vx,E.vy)>20){i64 ux,uy;if(scale_to(E.vx,E.vy,sp,ux,uy)){px+=ux*steps;py+=uy*steps;}}}static void dir16(int i,i64&dx,i64&dy){
const i64 a=(((i%16)+16)%16)*2250;dx=Game::isin_raw(a+9000);dy=Game::isin_raw(a);}static void rotv(i64 x,i64 y,i64 delta,i64&ox,i64&oy){const i64 c=Game::isin_raw(delta+9000),s=Game::isin_raw(delta);
ox=rdiv(x*c+y*s,1000);oy=rdiv(-x*s+y*c,1000);}static i64 seg_point_dist(i64 x0,i64 y0,i64 x1,i64 y1,i64 px,i64 py){const i64 dx=x1-x0,dy=y1-y0;const i64 dd=dx*dx+dy*dy;if(dd==0)return ilen(px-x0,py-y0
);i64 t=(px-x0)*dx+(py-y0)*dy;t=iclamp(t,0,dd);const i64 qx=x0+rdiv(dx*t,dd),qy=y0+rdiv(dy*t,dd);return ilen(px-qx,py-qy);}bool time_up(i64 budget)const{const i64 now=thread_cpu_100ns();if(cpu0<0||now
<0)return false;return now-cpu0>=budget;}void record(const Obs&o,const Action&a){const int t=(int)o.t;if(t>=0&&t<HN){hist[t].me=o.me();hist[t].md=o.my_dart();hist[t].act=a;hist[t].valid=true;}}bool
enemy_throws=true;i64 phantom_lead=1;Action enemy_act(Game&g,int k,int seat,bool dodge,const Player*delayed_me)const{Action a;const Player&P=g.p[k];if(!P.alive||P.unknown)return a;if(P.st==S_RECALL)
return a;if(dodge){const Dart&D=g.d[seat];if(dart_flying(D.st)){const i64 dx=P.x-D.x,dy=P.y-D.y;const i64 d=ilen(dx,dy);i64 dvx=D.vx,dvy=D.vy;if(D.st!=D_OUT){dvx=g.p[seat].x-D.x;dvy=g.p[seat].y-D.y;}
const i64 dl=ilen(dvx,dvy);if(dl>0&&d>1800&&d<2800&&(dx*dvx+dy*dvy)>0&&D.age>=g.cf.delay+1){const i64 cross=dx*dvy-dy*dvx;if(iabs(cross)<=1300*dl){const i64 px= -dvy*1000/dl,py=dvx*1000/dl;const i64
side=(P.vx*px+P.vy*py)>=0?1: -1;a.mx=px*side;a.my=py*side;return a;}}}}if(P.st==S_FREE&&delayed_me){const Player&T= *delayed_me;const i64 ddx=T.x-P.x,ddy=T.y-P.y;const i64 dd=ilen(ddx,ddy);const i64
reach=(g.d[k].st==D_HAND)?g.cf.slash_reach:g.cf.kick_reach;if(dd<reach-100&& !wall_between(g.LM(),P.x,P.y,T.x,T.y)){a.act=A_MELEE;a.ax=ddx;a.ay=ddy;a.mx=a.my=0;return a;}}if(enemy_throws&&P.st==S_FREE
&&g.d[k].st==D_HAND&&delayed_me){const Player&T= *delayed_me;const i64 ddx=T.x-P.x,ddy=T.y-P.y;const i64 dd=ilen(ddx,ddy);if(dd<5200&& !wall_between(g.LM(),P.x,P.y,T.x,T.y)){i64 fl=2;for(int s=1;s<(
int)flight_cum.size();++s)if(flight_cum[s]>=dd){fl=s+1;break;}a.act=A_THROW;a.ax=T.x+T.vx*fl*phantom_lead-P.x;a.ay=T.y+T.vy*fl*phantom_lead-P.y;return a;}}const i64 vx=P.vx,vy=P.vy;if(!vx&& !vy)return
a;const Map&m=g.LM();auto ok_dir=[&](i64 dx,i64 dy){if(!dx&& !dy)return false;for(int s=1;s<=3;++s){const i64 nx=P.x+dx*s,ny=P.y+dy*s;const int c=cell_of_point(g.cf,m,nx,ny,g.t);if(c!=C_FLOOR&&c!=
C_GRASS)return false;}return true;};if(ok_dir(vx,vy)){a.mx=vx*4;a.my=vy*4;return a;}static const i64 COS45=707;const i64 rots[4][4]={{COS45,-COS45,COS45,COS45},{-COS45,COS45,-COS45,COS45},{0,-1000,
1000,0},{0,1000,-1000,0}};for(int r=0;r<4;++r){const i64 dx=rdiv(vx*rots[r][0]+vy*rots[r][1],1000);const i64 dy=rdiv(vx*rots[r][2]+vy*rots[r][3],1000);if(ok_dir(dx,dy)){a.mx=dx*4;a.my=dy*4;return a;}}
return a;}i64 pos_score(Game&g,int seat,i64 t_eval,const Player*delayed_me){const GameInfo&gi=info();const Config&cf=gi.cfg;const Map&M=gi.M();const Player&me=g.p[seat];const Dart&md=g.d[seat];i64 sc=
0;const bool i_armed=(md.st==D_HAND);const bool ffa=(cf.mode==M_FFA);const int mycx=cell_index(me.x),mycy=cell_index(me.y);int n_threat=0;if(ffa){for(int k=0;k<g.n;++k){if(k==seat||is_mate(gi,k))
continue;const Player&E=g.p[k];if(!E.alive||E.unknown||E.st!=S_FREE||g.d[k].st!=D_HAND)continue;const i64 d=ilen(E.x-me.x,E.y-me.y);if(d<=6000&& !wall_between(g.LM(),me.x,me.y,E.x,E.y))++n_threat;}}
i64 nearest= -1;for(int k=0;k<g.n;++k){if(k==seat||is_mate(gi,k))continue;const Player&E=g.p[k];if(!E.alive||E.unknown)continue;const i64 d=ilen(E.x-me.x,E.y-me.y);if(nearest<0||d<nearest)nearest=d;
const bool e_armed=(g.d[k].st==D_HAND);const bool e_free=(E.st==S_FREE);i64 ideal;const i64 early=(ffa&&t_eval<60)?1500:0;if(i_armed&& !(e_free&&e_armed))ideal=ffa?(n_threat>=2?5200:3400):2500;else if
(i_armed)ideal=ffa?(n_threat>=2?6800:5200):4600;else if(e_free&&e_armed)ideal=ffa?(n_threat>=2?8200:7400):6800;else ideal=ffa?(n_threat>=2?5600:4200):3000;ideal+=early;i64 gd= -1;if(dmap_n>k&& !dmap[k
].empty()&&M.inside(mycx,mycy)){const int dv=dmap[k][mycy*M.nx+mycx];if(dv>=0)gd=i64(dv)*50;}if(gd<0)gd=d;sc-=iabs(gd-ideal)/2;sc-=iabs(d-ideal)/2;if(e_free&&e_armed&&d<5600&& !wall_between(g.LM(),me.
x,me.y,E.x,E.y)){const i64 w=ffa?1:2;sc-=(5600-d)*w/2;}if(E.st==S_STUN)sc+=1200;}for(int k=0;k<g.n;++k){if(k==seat|| !is_mate(gi,k))continue;const Player&E=g.p[k];if(!E.alive||E.unknown)continue;const
i64 d=ilen(E.x-me.x,E.y-me.y);if(d<1400)sc-=(1400-d)*2;}if(nearest<0){sc-=ilen(safe_cx-me.x,safe_cy-me.y)/3;}else if(nearest>3200&&cell_of_point(cf,M,me.x,me.y,t_eval)==C_GRASS){sc+=60;}for(int i=0;i<
softn;++i){const i64 d=ilen(softx[i]-me.x,softy[i]-me.y);sc-=iabs(d-5200)/2;}if(delayed_me){for(int k=0;k<g.n;++k){if(k==seat||is_mate(gi,k))continue;const Player&E=g.p[k];if(!E.alive||E.unknown||E.st
!=S_FREE||g.d[k].st!=D_HAND)continue;const i64 d=ilen(E.x-me.x,E.y-me.y);if(d>5600||wall_between(g.LM(),me.x,me.y,E.x,E.y))continue;const i64 dd=ilen(me.x-delayed_me->x,me.y-delayed_me->y);if(dd<1400)
sc-=(1400-dd);}}if(md.st==D_GROUND)sc-=ilen(md.x-me.x,md.y-me.y)/2;else if(md.st==D_HAND)sc+=1500;if(M.inside(mycx,mycy)){const i64 sd=safe_dist[mycy*M.nx+mycx];if(sd>=0)sc-=sd;const i64 cs=cf.cstart(
);if(t_eval>cs-110){if(sd>=0){i64 ramp=(t_eval-(cs-110))/2;if(ramp>100)ramp=100;sc-=sd*ramp;}const i64 fs=cell_fall_step(gi,mycx,mycy);if(fs>=0&&t_eval>=fs-45)sc-=(45-imax(0,fs-t_eval))*260;}}else{sc
-=12000;}return sc;}i64 rollout(const Game&g0,const Game&g1,const Cand&c,int seat,int t_now){phantom_lead=0;const i64 s0=rollout_mode(g0,c,seat,t_now);phantom_lead=1;const i64 s1=rollout_mode(g1,c,
seat,t_now);return s0<s1?s0:s1;}i64 rollout_mode(Game g,const Cand&c,int seat,int t_now){const GameInfo&gi=info();const Config&cf=gi.cfg;Action acts[MAXP];i64 sc=0;Player snaps[40];for(int s=0;s<c.
horizon&&s<40;++s){Action mine;if(s==0){mine=c.a0;}else{mine.mx=c.mdx;mine.my=c.mdy;if(c.engage){const Player&me=g.p[seat];if(me.st==S_DASH&&dash_moving_st(g.cf,me)){i64 bd=1<<30;int bk= -1;for(int k=
0;k<g.n;++k){if(k==seat||is_mate(gi,k)|| !g.p[k].alive||g.p[k].unknown)continue;const i64 d=ilen(g.p[k].x-me.x,g.p[k].y-me.y);if(d<bd){bd=d;bk=k;}}if(bk>=0&&bd<=2500&& !wall_between(g.LM(),me.x,me.y,g
.p[bk].x,g.p[bk].y)){mine.act=A_MELEE;mine.ax=g.p[bk].x-me.x;mine.ay=g.p[bk].y-me.y;mine.mx=mine.my=0;}}}}const Player*delayed=nullptr;if(s<4){const int idx=t_now+s-(int)cf.delay;if(idx>=0&&idx<HN&&
hist[idx].valid)delayed= &hist[idx].me;}else if(s-4<40){delayed= &snaps[s-4];}for(int k=0;k<g.n;++k)acts[k]=(k==seat)?mine:enemy_act(g,k,seat,true,delayed);if(s<40)snaps[s]=g.p[seat];bool was[MAXP];
for(int k=0;k<g.n;++k)was[k]=g.p[k].alive!=0;g.step(acts);if(!g.p[seat].alive)return-100000+s*200;{const Player&menow=g.p[seat];bool threatened=false;for(int k=0;k<g.n;++k){if(k==seat||is_mate(gi,k))
continue;const Player&E=g.p[k];if(!E.alive||E.unknown||E.st!=S_FREE||g.d[k].st!=D_HAND)continue;const i64 d=ilen(E.x-menow.x,E.y-menow.y);if(d<=5600&& !wall_between(g.LM(),menow.x,menow.y,E.x,E.y)){
threatened=true;break;}}if(threatened){if(ilen(menow.vx,menow.vy)<120)sc-=400;const Player*dm=nullptr;if(s>=4)dm= &snaps[s-4];else{const int idx=t_now+s-(int)cf.delay;if(idx>=0&&idx<HN&&hist[idx].
valid)dm= &hist[idx].me;}if(dm){const i64 dd=ilen(menow.x-dm->x,menow.y-dm->y);if(dd<1200)sc-=(1200-dd)*3/4;}}}for(int k=0;k<g.n;++k){if(!was[k]||g.p[k].alive||k==seat)continue;if(is_mate(gi,k)){sc-=
30000;continue;}if(g.p[k].killer==seat){sc+=55000;}else{sc+=3000;}}if(g.over)break;}const Player*dme=(c.horizon>=4&&c.horizon-4<40)? &snaps[c.horizon-4]:nullptr;sc+=pos_score(g,seat,t_now+c.horizon,
dme);return sc;}Action decide(const Obs&o){cpu0=thread_cpu_100ns();const GameInfo&gi=info();const Config&cf=gi.cfg;const int seat=gi.seat;const int t=(int)o.t;Action ret;const Player&me=o.me();if(!me.
alive){record(o,ret);return ret;}for(int k=0;k<o.n;++k){if(k==seat||is_mate(gi,k))continue;if(o.p[k].alive&&o.p[k].vis){lastx[k]=o.p[k].x;lasty[k]=o.p[k].y;lastt[k]=t;ever_seen[k]=true;}}softn=0;for(
int k=0;k<o.n;++k){if(k==seat||is_mate(gi,k)|| !ever_seen[k])continue;if(o.p[k].alive&& !o.p[k].vis&&t-lastt[k]<=150){softx[softn]=lastx[k];softy[softn]=lasty[k];++softn;}}auto reconstruct=[&](Game g,
i64 lead_mode){phantom_lead=lead_mode;const int bt2=(int)imax(0,(i64)t-cf.delay);if(bt2<t&&hist[bt2].valid){g.p[seat]=hist[bt2].me;g.d[seat]=hist[bt2].md;g.p[seat].px=g.p[seat].x;g.p[seat].py=g.p[seat
].y;g.p[seat].unknown=0;g.t=bt2;for(int i=bt2;i<t;++i){Action acts[MAXP];const Player*delayed=nullptr;const int idx=i-(int)cf.delay;if(idx>=0&&idx<HN&&hist[idx].valid)delayed= &hist[idx].me;for(int k=
0;k<g.n;++k)acts[k]=(k==seat)?hist[i].act:enemy_act(g,k,seat,true,delayed);g.step(acts);g.over=false;}}return g;};Game g0=reconstruct(Game(gi,o),0);Game g=reconstruct(Game(gi,o),1);phantom_lead=1;
const Player&mest=g.p[seat];const Dart&mdst=g.d[seat];dmap_n=g.n;for(int k=0;k<g.n;++k){if(k==seat||is_mate(gi,k)|| !g.p[k].alive||g.p[k].unknown){dmap[k].clear();continue;}dmap[k]=grid_dist(gi,
cell_index(g.p[k].x),cell_index(g.p[k].y),t);}if(me.st==S_SLASH||me.st==S_SLASHED||me.st==S_KICK||me.st==S_KICKED||me.st==S_STUN){record(o,ret);return ret;}if(me.st==S_DASH){const bool moving=
dash_moving_st(cf,me);if(moving&&cf.dash_slash){i64 bd=1<<30;int bk= -1;for(int k=0;k<g.n;++k){if(k==seat||is_mate(gi,k)|| !g.p[k].alive||g.p[k].unknown)continue;const i64 d=ilen(g.p[k].x-me.x,g.p[k].
y-me.y);if(d<bd){bd=d;bk=k;}}if(bk>=0&&bd<=2400&& !wall_between(g.LM(),me.x,me.y,g.p[bk].x,g.p[bk].y)){ret.act=A_MELEE;ret.ax=g.p[bk].x-me.x;ret.ay=g.p[bk].y-me.y;}}record(o,ret);return ret;}int eidx[
8],ne=0;i64 ed[8];for(int k=0;k<g.n;++k){if(k==seat||is_mate(gi,k)|| !g.p[k].alive||g.p[k].unknown)continue;eidx[ne]=k;ed[ne]=ilen(g.p[k].x-mest.x,g.p[k].y-mest.y);++ne;}for(int i=1;i<ne;++i)for(int j
=i;j>0&&ed[j]<ed[j-1];--j){std::swap(ed[j],ed[j-1]);std::swap(eidx[j],eidx[j-1]);}const bool free_now=(me.st==S_FREE);const bool heavy=(o.n>=6);std::vector<Cand>cands;if(free_now&&ne>0&&ed[0]<2000){
const Player&E=g.p[eidx[0]];i64 tx,ty;predict_pos(cf,E,2,tx,ty);bool mate_in_cone=false;for(int m=0;m<g.n;++m){if(m==seat|| !is_mate(gi,m)|| !g.p[m].alive||g.p[m].unknown)continue;const i64 dxm=g.p[m]
.x-me.x,dym=g.p[m].y-me.y;const i64 dm=ilen(dxm,dym);if(dm>cf.slash_reach)continue;if((dxm*(tx-me.x)+dym*(ty-me.y))*1000<0)continue;mate_in_cone=true;}if(!mate_in_cone){const int nvar=(mdst.st==D_HAND
)?1:5;for(int vi=0;vi<nvar;++vi){Cand c;c.a0.act=A_MELEE;i64 ax=tx-me.x,ay=ty-me.y;if(vi>0){const i64 delta=(vi%2?1: -1)*3500*((vi+1)/2);rotv(ax,ay,delta,ax,ay);}c.a0.ax=ax;c.a0.ay=ay;c.horizon=16;
cands.push_back(c);}}}if(free_now&&mdst.st==D_HAND){int done=0;const int cap=heavy?5:9;for(int ei=0;ei<imin(ne,2)&&done<cap;++ei){const int k=eidx[ei];const Player&E=g.p[k];if(ed[ei]>6900)continue;if(
wall_between(g.LM(),me.x,me.y,E.x,E.y))continue;bool blocked_mate=false;for(int m=0;m<g.n;++m){if(m==seat|| !is_mate(gi,m)|| !g.p[m].alive||g.p[m].unknown)continue;if(seg_point_dist(me.x,me.y,E.x,E.y,
g.p[m].x,g.p[m].y)<900){blocked_mate=true;break;}}if(blocked_mate)continue;i64 fl=2;for(int s=1;s<(int)flight_cum.size();++s)if(flight_cum[s]>=ed[ei]){fl=s+2;break;}i64 leadset[6];int nl=0;auto addl=[
&](i64 L){if(L<0)L=0;if(L>16)L=16;for(int q=0;q<nl;++q)if(leadset[q]==L)return;if(nl<6)leadset[nl++]=L;};addl(fl-2);addl(fl);addl(fl+2);addl(0);addl(fl+4);for(int li=0;li<nl&&done<cap;++li){i64 tx,ty;
predict_pos(cf,E,leadset[li],tx,ty);Cand c;c.a0.act=A_THROW;c.a0.ax=tx-me.x;c.a0.ay=ty-me.y;i64 rx=me.x-E.x,ry=me.y-E.y;rotv(rx,ry,(li%2?4500: -4500),c.mdx,c.mdy);c.a0.mx=c.mdx;c.a0.my=c.mdy;c.horizon
=heavy?18:22;cands.push_back(c);++done;}}}if(free_now&&mdst.st==D_HAND){i64 bd=1<<30;int bk= -1;i64 bnx=0,bny=0;for(int k=0;k<g.n;++k){if(k==seat)continue;const Dart&D=g.d[k];if(!dart_flying(D.st))
continue;const i64 dx=me.x-D.x,dy=me.y-D.y;const i64 d=ilen(dx,dy);if(d<200)continue;i64 dvx=D.vx,dvy=D.vy;if(D.st==D_BACK||D.st==D_CALL){dvx=g.p[k].x-D.x;dvy=g.p[k].y-D.y;}const i64 dl=ilen(dvx,dvy);
if(dl<=0)continue;if((dx*dvx+dy*dvy)<=0)continue;if(wall_between(g.LM(),me.x,me.y,D.x,D.y))continue;const i64 spd=dart_step_len(cf,D);if(d<600+spd||d>1600+2*spd)continue;if(d<bd){bd=d;bk=k;bnx=D.x+
rdiv(dvx*2*spd,dl)-me.x;bny=D.y+rdiv(dvy*2*spd,dl)-me.y;}}if(bk>=0){Cand c;c.a0.act=A_MELEE;c.a0.ax=bnx;c.a0.ay=bny;c.horizon=14;cands.push_back(c);}}auto dash_ok=[&](i64 dx,i64 dy){i64 ux,uy;if(!
scale_to(dx,dy,cf.dash_v,ux,uy))return false;for(int s=1;s<=cf.dash_t;++s){const i64 px=me.x+ux*s,py=me.y+uy*s;const i64 tt=t+s;const int cx=cell_index(px),cy=cell_index(py);if(!gi.M().inside(cx,cy))
return false;const int c=cell_at_step(cf,gi.M(),cx,cy,tt);if(c!=C_FLOOR&&c!=C_GRASS)return false;for(int ddy= -1;ddy<=1;++ddy)for(int ddx= -1;ddx<=1;++ddx){if(!ddy&& !ddx)continue;const int c2=
cell_at_step(cf,gi.M(),cx+ddx,cy+ddy,tt);if(c2==C_PIT&&(iabs(ddx)+iabs(ddy)==1)&& !gi.M().inside(cx+ddx,cy+ddy))continue;if(c2==C_PIT&&(iabs(ddx)+iabs(ddy)==1))return false;}}return true;};if(free_now
&&me.cd==0){if(ne>0){const Player&E=g.p[eidx[0]];const bool can_punish=(E.st==S_FREE&&g.d[eidx[0]].st==D_HAND);if(!can_punish||ed[0]<4300){if(dash_ok(E.x-me.x,E.y-me.y)){Cand c;c.a0.act=A_DASH;c.a0.ax
=E.x-me.x;c.a0.ay=E.y-me.y;c.engage=true;c.horizon=18;cands.push_back(c);}}if(dash_ok(me.x-E.x,me.y-E.y)){Cand c;c.a0.act=A_DASH;c.a0.ax=me.x-E.x;c.a0.ay=me.y-E.y;c.mdx=me.x-E.x;c.mdy=me.y-E.y;c.
horizon=16;cands.push_back(c);}}if(mdst.st==D_GROUND){if(dash_ok(mdst.x-me.x,mdst.y-me.y)){Cand c;c.a0.act=A_DASH;c.a0.ax=mdst.x-me.x;c.a0.ay=mdst.y-me.y;c.mdx=mdst.x-me.x;c.mdy=mdst.y-me.y;c.horizon=
16;cands.push_back(c);}}if(t>cf.cstart()-140){if(dash_ok(safe_cx-me.x,safe_cy-me.y)){Cand c;c.a0.act=A_DASH;c.a0.ax=safe_cx-me.x;c.a0.ay=safe_cy-me.y;c.mdx=safe_cx-me.x;c.mdy=safe_cy-me.y;c.horizon=16
;cands.push_back(c);}}}if(free_now&&cf.recall&&mdst.st==D_GROUND){bool safe=true;for(int ei=0;ei<ne;++ei)if(ed[ei]<4600){safe=false;break;}for(int i=0;i<softn;++i)if(ilen(softx[i]-me.x,softy[i]-me.y)<
4200)safe=false;const i64 dd=ilen(mdst.x-me.x,mdst.y-me.y);i64 wx,wy;const bool reach=path_next(gi,me.x,me.y,mdst.x,mdst.y,t,wx,wy);if(safe&&(dd>3000|| !reach)){Cand c;c.a0.act=A_RECALL;c.horizon=18;
cands.push_back(c);}}if(me.st==S_RECALL){Cand c;c.a0.act=A_RECALL;c.horizon=16;cands.push_back(c);}if(mdst.st==D_GROUND){i64 wx,wy;if(path_next(gi,me.x,me.y,mdst.x,mdst.y,t,wx,wy)){Cand c;c.a0.mx=wx-
me.x;c.a0.my=wy-me.y;c.mdx=wx-me.x;c.mdy=wy-me.y;c.horizon=heavy?12:14;cands.push_back(c);}}if(t>cf.cstart()-150){i64 wx,wy;if(path_next(gi,me.x,me.y,safe_cx,safe_cy,t,wx,wy)){Cand c;c.a0.mx=wx-me.x;c
.a0.my=wy-me.y;c.mdx=wx-me.x;c.mdy=wy-me.y;c.horizon=heavy?12:14;cands.push_back(c);}}{const int nd=heavy?8:16;for(int i=0;i<nd;++i){Cand c;i64 dx,dy;dir16(i,dx,dy);c.a0.mx=dx;c.a0.my=dy;c.mdx=dx;c.
mdy=dy;c.horizon=heavy?12:14;cands.push_back(c);}Cand c;c.horizon=heavy?12:14;cands.push_back(c);}i64 best= -(1LL<<62);int bi= -1;const i64 budget=heavy?52000:62000;for(size_t i=0;i<cands.size();++i){
if((int)i>3&&time_up(budget))break;const i64 sc=rollout(g0,g,cands[i],seat,t);if(sc>best){best=sc;bi=(int)i;}}if(bi>=0)ret=cands[bi].a0;record(o,ret);return ret;}};}
namespace policy_deepseek{using namespace dart;static const int MAXH=900;struct Bot{Config cf;int n=0,seat=0;i64 W=0,H=0;std::vector<Player>myP;std::vector<Dart>myD;std::vector<Action>myA;std::vector<
char>haveP;Player lastSeen[MAXP];i64 lastSeenT[MAXP];bool everSeen[MAXP];i64 rngState=12345;void init(const GameInfo&gi){cf=gi.cfg;n=gi.n;seat=gi.seat;W=gi.M().width();H=gi.M().height();myP.assign(
MAXH,Player());myD.assign(MAXH,Dart());myA.assign(MAXH,Action());haveP.assign(MAXH,0);for(int k=0;k<MAXP;++k){lastSeen[k]=Player();lastSeenT[k]= -1;everSeen[k]=false;}rngState=0x9E3779B97F4A7C15ULL^(
u64)(seat+1)*1234567ULL;}i64 rnd(){rngState^=rngState<<13;rngState^=rngState>>7;rngState^=rngState<<17;return(i64)(rngState&0x7FFFFFFF);}static void unit(i64 dx,i64 dy,i64&ux,i64&uy){if(!scale_to(dx,
dy,UNIT,ux,uy)){ux=UNIT;uy=0;}}void recordSelf(const Obs&o){if(o.t>=0&&o.t<MAXH){myP[o.t]=o.me();myP[o.t].unknown=0;myD[o.t]=o.my_dart();haveP[o.t]=1;}for(int k=0;k<n;++k){if(k==seat)continue;if(o.p[k
].alive&&o.p[k].vis){lastSeen[k]=o.p[k];lastSeenT[k]=o.t-cf.delay;everSeen[k]=true;}}}void fillHidden(const Obs&o,Game&g,bool*hiddenEst){for(int k=0;k<MAXP;++k)hiddenEst[k]=false;for(int k=0;k<n;++k){
if(k==seat)continue;if(!g.p[k].alive|| !g.p[k].unknown)continue;if(!everSeen[k])continue;const i64 dt=o.t-lastSeenT[k];if(dt<0||dt>30)continue;Player P=lastSeen[k];const i64 st=imin(dt,(i64)16);P.x+=P
.vx*st;P.y+=P.vy*st;P.x=iclamp(P.x,1,W-1);P.y=iclamp(P.y,1,H-1);P.alive=1;P.unknown=0;P.st=S_FREE;P.timer=0;P.vx=0;P.vy=0;P.team=info().team[k];g.p[k]=P;if(g.d[k].st==D_HAND){g.d[k].x=P.x;g.d[k].y=P.y
;}hiddenEst[k]=true;}}bool buildWorld(const Obs&o,Game&out){const i64 T0=imax((i64)0,o.t-cf.delay);Game g(info(),o);g.hist.reset();g.over=false;if(o.t<=0){g.t=o.t;out=g;return true;}if(!haveP[T0]||T0
>=MAXH){g.t=o.t;out=g;return false;}g.t=T0;g.p[seat]=myP[T0];g.p[seat].unknown=0;g.d[seat]=myD[T0];for(i64 s=T0;s<o.t;++s){Action acts[MAXP];for(int k=0;k<g.n;++k){if(k==seat){if(s<MAXH)acts[k]=myA[s]
;continue;}const Player&P=g.p[k];Action a;if(P.alive&& !P.unknown)moveFromVel(P,a);acts[k]=a;}g.step(acts);if(!g.p[seat].alive){Game h(info(),o);h.hist.reset();h.over=false;h.t=o.t;out=h;return false;
}}if(g.t!=o.t)g.t=o.t;g.p[seat]=o.me();g.p[seat].unknown=0;g.d[seat]=o.my_dart();g.over=false;out=g;return true;}void moveFromVel(const Player&P,Action&a){i64 pct=0;if(P.st==S_FREE)pct=100;else if(P.
st==S_THROW||P.st==S_THROWN)pct=cf.throw_move;else return;if(pct<=0)return;const i64 sp=ilen(P.vx,P.vy);if(sp<5)return;const i64 mxv=cf.run_v*pct/100;if(mxv<=0)return;i64 M=rdiv(sp*1000,mxv);if(M>1000
)M=1000;if(M<1)M=1;scale_to(P.vx,P.vy,M,a.mx,a.my);}Action contAction(const Player&P){Action a;if(!P.alive)return a;moveFromVel(P,a);return a;}Action enemyAction(const Game&g,int k){Action a=
contAction(g.p[k]);const Player&P=g.p[k];const Player&T=g.p[seat];if(!P.alive||P.unknown|| !T.alive)return a;if(info().team[k]==info().team[seat])return a;if(P.st!=S_FREE)return a;const i64 dx=T.x-P.x
,dy=T.y-P.y;const i64 dd=ilen(dx,dy);if(dd>5000)return a;if(dd>0&&wall_between(g.M(),P.x,P.y,T.x,T.y))return a;if(g.d[k].st==D_HAND){if(dd<=1450){a.act=A_MELEE;a.ax=dx;a.ay=dy;}else if(dd<=5000){a.act
=A_THROW;a.ax=dx;a.ay=dy;}}else{if(dd<=cf.kick_reach){a.act=A_MELEE;a.ax=dx;a.ay=dy;}}return a;}struct Paths{i64 x[MAXP][20];i64 y[MAXP][20];bool alive[MAXP][20];bool valid[MAXP];};void predictPaths(
const Game&base,int HH,Paths&out){Game g=base;g.hist.reset();g.over=false;for(int k=0;k<g.n;++k){out.valid[k]=g.p[k].alive&& !g.p[k].unknown;for(int s=0;s<20;++s){out.x[k][s]=g.p[k].x;out.y[k][s]=g.p[
k].y;out.alive[k][s]=g.p[k].alive!=0;}}for(int s=1;s<=HH&&s<20;++s){Action acts[MAXP];for(int k=0;k<g.n;++k)acts[k]=(k==seat)?Action():contAction(g.p[k]);g.step(acts);g.over=false;for(int k=0;k<g.n;++
k){out.x[k][s]=g.p[k].x;out.y[k][s]=g.p[k].y;out.alive[k][s]=g.p[k].alive!=0;}}}double cellSafety(const Game&g,i64 x,i64 y){const Map&M=g.M();const int cx=cell_index(x),cy=cell_index(y);if(cx<0||cy<0
||cx>=M.nx||cy>=M.ny)return-1e5;const int c=cell_at_step(cf,M,cx,cy,g.t);if(c==C_PIT||c==C_WALL)return-1e5;const i64 fall=cell_fall_step(info(),cx,cy);if(fall<0)return 400.0;const i64 rem=fall-g.t;if(
rem<0)return-1e5;if(rem>120)return 400.0;return rem*3.0;}i64 dbgEndX=0,dbgEndY=0,dbgN=0;double dbgSafe=0,dbgNd= -1,dbgRisk=0;double evaluate(const Game&base,const Action&first,int HH,double&killOut){
Game g=base;g.hist.reset();g.over=false;const i64 k0=g.p[seat].kills;killOut=0;double score=0;bool dead=false;int deadAt=HH;for(int s=0;s<HH;++s){Action acts[MAXP];for(int k=0;k<g.n;++k){if(k==seat){
if(s==0)acts[k]=first;else{Action a;a.mx=first.mx;a.my=first.my;if(g.p[seat].st==S_RECALL){a.mx=0;a.my=0;}acts[k]=a;}}else{acts[k]=enemyAction(g,k);}}g.step(acts);g.over=false;if(!g.p[seat].alive){
dead=true;deadAt=s;break;}const i64 km=g.p[seat].kills;if(km>k0){const i64 d=km-k0;score+=22000.0*(double)d;}score+=2.0;}dbgEndX=g.p[seat].x;dbgEndY=g.p[seat].y;dbgN=(i64)g.n;killOut=(double)(g.p[seat
].kills-k0);if(dead)return-1.0e8+(double)deadAt*100.0+score*0.01;const Player&me=g.p[seat];const Dart&md=g.d[seat];i64 nearest= -1,nd=0;for(int k=0;k<g.n;++k){if(k==seat|| !g.p[k].alive)continue;const
i64 d=ilen(g.p[k].x-me.x,g.p[k].y-me.y);if(nearest<0||d<nd){nearest=k;nd=d;}}const bool armed=(md.st==D_HAND);dbgNd=(double)nd;dbgRisk=0;if(md.st==D_HAND)score+=150;else if(md.st==D_OUT||md.st==D_BACK
||md.st==D_RISE||md.st==D_CALL)score+=35;else if(md.st==D_GROUND){const i64 dd=ilen(md.x-me.x,md.y-me.y);score-=(double)dd*0.035;if(dd<=cf.pick_r)score+=110;}{double _s=cellSafety(g,me.x,me.y);score+=
_s;dbgSafe=_s;}const i64 bd=imin(imin(me.x,W-me.x),imin(me.y,H-me.y));if(bd<800)score-=(800-bd)*0.06;if(nearest>=0){const bool foeArmed=(g.d[nearest].st==D_HAND);const bool los= !wall_between(g.M(),me
.x,me.y,g.p[nearest].x,g.p[nearest].y);if(armed&&foeArmed){const double pref=(cf.mode==M_FFA)?2800.0:2500.0;if((double)nd>pref+1500)score-=std::min((double)nd-pref-1500,4500.0)*0.05;else if((double)nd
<pref-900)score-=(pref-900.0-(double)nd)*0.08;else score+=40;if(los)score+=25;}else if(armed&& !foeArmed){const double pref=(cf.mode==M_FFA)?2200.0:1250.0;if((double)nd>pref)score-=std::min((double)nd
-pref,6000.0)*0.05;else if((double)nd<750)score-=(750.0-(double)nd)*0.05;else score+=20;if(los)score+=20;}else{if(nd<3000)score-=(3000.0-(double)nd)*0.08;}}if(cf.mode==M_FFA){for(int k=0;k<g.n;++k){if
(k==seat|| !g.p[k].alive)continue;const i64 d=ilen(g.p[k].x-me.x,g.p[k].y-me.y);const bool foeArmed=(g.d[k].st==D_HAND);const bool busy=(g.p[k].st!=S_FREE);if(!armed&&foeArmed&&d<1900)score-=(1900.0-(
double)d)*0.13;if(busy&&d<2700)score+=(2700.0-(double)d)*0.035;if(d<1450)score-=(1450.0-(double)d)*0.05;if(g.p[k].st==S_FREE&&foeArmed&&d<2000)score-=(2000.0-(double)d)*0.12;}}const int mc=
cell_at_step(cf,g.M(),cell_index(me.x),cell_index(me.y),g.t);if(mc==C_GRASS&&md.st==D_HAND)score+=25;return score;}struct Cand{Action a;double score;int kind;i64 ex,ey;double safe,nd,risk;};Action
decide(const Obs&o){recordSelf(o);const Player&me=o.me();Action res;if(!me.alive){myA[o.t]=res;return res;}Game base;buildWorld(o,base);base.hist.reset();base.over=false;bool hiddenEst[MAXP];
fillHidden(o,base,hiddenEst);const int HH=16;const int fgate=(cf.mode==M_FFA)?7:8;Paths paths;predictPaths(base,15,paths);Cand best[256];int nc=0;auto push=[&](const Action&a,double sc,int kind){if(nc
<256){best[nc].a=a;best[nc].score=sc;best[nc].kind=kind;best[nc].ex=dbgEndX;best[nc].ey=dbgEndY;best[nc].safe=dbgSafe;best[nc].nd=dbgNd;best[nc].risk=dbgRisk;++nc;}};auto evalPush=[&](const Action&a,
int kind){double kk=0;double sc=evaluate(base,a,HH,kk);sc+=(double)((rnd()%1000))*0.001;push(a,sc,kind);};i64 dirs[24][2];int ndir=0;for(int i=0;i<16;++i){const i64 ang=i*2250;dirs[ndir][0]=Game::
icos_face(ang);dirs[ndir][1]=Game::isin_face(ang);++ndir;}dirs[ndir][0]=0;dirs[ndir][1]=0;++ndir;int tgt= -1;i64 tgtD=0;for(int k=0;k<n;++k){if(k==seat)continue;if(!base.p[k].alive||base.p[k].unknown)
continue;const i64 d=ilen(base.p[k].x-me.x,base.p[k].y-me.y);if(tgt<0||d<tgtD){tgt=k;tgtD=d;}}const Dart&md=o.my_dart();if(tgt>=0){i64 ux,uy;unit(base.p[tgt].x-me.x,base.p[tgt].y-me.y,ux,uy);dirs[ndir
][0]=ux;dirs[ndir][1]=uy;++ndir;dirs[ndir][0]= -ux;dirs[ndir][1]= -uy;++ndir;}if(md.st==D_GROUND){i64 ux,uy;unit(md.x-me.x,md.y-me.y,ux,uy);dirs[ndir][0]=ux;dirs[ndir][1]=uy;++ndir;}for(int k=0;k<n&&
ndir<23;++k){if(k==seat|| !dart_flying(base.d[k].st))continue;const Dart&D=base.d[k];i64 vx=D.vx,vy=D.vy;if(D.st==D_OUT){i64 ux,uy;unit(D.vx,D.vy,ux,uy);vx=ux;vy=uy;}i64 ux,uy;unit(-vy,vx,ux,uy);dirs[
ndir][0]=ux;dirs[ndir][1]=uy;++ndir;if(ndir<23){dirs[ndir][0]= -ux;dirs[ndir][1]= -uy;++ndir;}i64 ax,ay;unit(me.x-D.x,me.y-D.y,ax,ay);if(ndir<23){dirs[ndir][0]=ax;dirs[ndir][1]=ay;++ndir;}}{i64 ux,uy;
unit(W/2-me.x,H/2-me.y,ux,uy);dirs[ndir][0]=ux;dirs[ndir][1]=uy;++ndir;}for(int i=0;i<ndir;++i){Action a;a.mx=dirs[i][0];a.my=dirs[i][1];evalPush(a,0);}int bestMoveIdx= -1;double bestMoveScore= -1e18;
for(int i=0;i<nc;++i)if(best[i].kind==0&&best[i].score>bestMoveScore){bestMoveScore=best[i].score;bestMoveIdx=i;}const Action bestMove=(bestMoveIdx>=0)?best[bestMoveIdx].a:Action();if(me.st==S_FREE){
for(int k=0;k<n;++k){if(k==seat|| !base.p[k].alive||base.p[k].unknown||hiddenEst[k])continue;for(int j=0;j<=1;++j){if(!paths.alive[k][j])continue;const i64 dx=paths.x[k][j]-me.x,dy=paths.y[k][j]-me.y;
if(ilen(dx,dy)>cf.slash_reach+600)continue;Action a;a.act=A_MELEE;unit(dx,dy,a.ax,a.ay);evalPush(a,2);}}for(int k=0;k<n;++k){if(k==seat|| !dart_flying(base.d[k].st))continue;const i64 dx=base.d[k].x-
me.x,dy=base.d[k].y-me.y;const i64 dd=ilen(dx,dy);if(dd<1700){Action a;a.act=A_MELEE;unit(dx,dy,a.ax,a.ay);evalPush(a,2);}}}if(me.st==S_FREE&&md.st==D_HAND&&cf.mode==M_FFA){int order[MAXP],no=0;for(
int k=0;k<n;++k){if(k==seat|| !base.p[k].alive||base.p[k].unknown||hiddenEst[k])continue;order[no++]=k;}for(int a=0;a<no;++a)for(int b=a+1;b<no;++b){auto pri=[&](int k){double p=0;if(base.p[k].st!=
S_FREE)p+=1200;if(base.d[k].st!=D_HAND)p+=600;p-=(double)ilen(base.p[k].x-me.x,base.p[k].y-me.y)*0.05;return p;};if(pri(order[b])>pri(order[a]))std::swap(order[a],order[b]);}int tried=0;for(int oi=0;
oi<no&&tried<16;++oi){const int k=order[oi];const i64 D=ilen(base.p[k].x-me.x,base.p[k].y-me.y);if(D>4200)continue;i64 cum=0;int arrive=2;for(int i=0;i<14;++i){cum+=imax(cf.dart_vmin,cf.dart_v-i*cf.
dart_dec);if(cum>=D){arrive=2+i;break;}arrive=2+i+1;}for(int dj= -2;dj<=2&&tried<16;++dj){const int j=arrive+dj;if(j<2||j>15)continue;if(base.p[k].st==S_FREE&&j>fgate)continue;if(!paths.alive[k][j])
continue;const i64 dx=paths.x[k][j]-me.x,dy=paths.y[k][j]-me.y;const i64 dd=ilen(dx,dy);if(dd<500||dd>cf.range+1500)continue;if(wall_between(base.M(),me.x,me.y,paths.x[k][j],paths.y[k][j]))continue;
Action a;a.act=A_THROW;unit(dx,dy,a.ax,a.ay);a.mx=bestMove.mx;a.my=bestMove.my;if(dd<4200){i64 ux,uy;unit(dx,dy,ux,uy);a.mx=ux/2;a.my=uy/2;}evalPush(a,1);++tried;}}}if(me.st==S_FREE&&md.st==D_HAND&&cf
.mode!=M_FFA){int tried=0;for(int k=0;k<n&&tried<10;++k){if(k==seat|| !base.p[k].alive||base.p[k].unknown||hiddenEst[k])continue;for(int j=16;j>=2&&tried<12;j-=1){if(!paths.alive[k][j])continue;const
i64 dx=paths.x[k][j]-me.x,dy=paths.y[k][j]-me.y;const i64 dd=ilen(dx,dy);if(dd<800||dd>cf.range+1500)continue;if(j>14)continue;if(base.p[k].st==S_FREE&&j>8)continue;if(wall_between(base.M(),me.x,me.y,
paths.x[k][j],paths.y[k][j]))continue;Action a;a.act=A_THROW;unit(dx,dy,a.ax,a.ay);a.mx=bestMove.mx;a.my=bestMove.my;if(j<=8){i64 ux,uy;unit(dx,dy,ux,uy);a.mx=ux/2;a.my=uy/2;}evalPush(a,1);++tried;}}
if(tgt>=0&&tried<12){for(int j=2;j<=4;++j){if(!paths.alive[tgt][j])continue;Action a;a.act=A_THROW;unit(paths.x[tgt][j]-me.x,paths.y[tgt][j]-me.y,a.ax,a.ay);evalPush(a,1);}}}if(me.st==S_FREE&&me.cd==0
){i64 dashes[12][2];int nd2=0;if(tgt>=0){i64 ux,uy;unit(base.p[tgt].x-me.x,base.p[tgt].y-me.y,ux,uy);dashes[nd2][0]=ux;dashes[nd2][1]=uy;++nd2;}{i64 ux,uy;unit(W/2-me.x,H/2-me.y,ux,uy);dashes[nd2][0]=
ux;dashes[nd2][1]=uy;++nd2;}for(int i=0;i<8&&nd2<12;++i){i64 ux=Game::icos_face(i*4500),uy=Game::isin_face(i*4500);dashes[nd2][0]=ux;dashes[nd2][1]=uy;++nd2;}for(int i=0;i<nd2;++i){Action a;a.act=
A_DASH;a.ax=dashes[i][0];a.ay=dashes[i][1];evalPush(a,3);if(cf.mode==M_FFA)best[nc-1].score-=60.0;}}if(me.st==S_FREE&&md.st==D_GROUND&&cf.recall){Action a;a.act=A_RECALL;evalPush(a,4);}int bi=0;for(
int i=1;i<nc;++i)if(best[i].score>best[bi].score)bi=i;res=best[bi].a;if(o.t<MAXH)myA[o.t]=res;return res;}};}
namespace policy_kimi{using namespace dart;struct Bot{static constexpr int MAXT=805;std::array<Player,MAXT>hp{};std::array<Dart,MAXT>hd{};std::array<Action,MAXT>ha{};std::array<Player,MAXP>last{};std
::array<i64,MAXP>last_t{};i64 W=18000,H=12000;void init(const GameInfo&gi){W=gi.M().width();H=gi.M().height();last_t.fill(-1000);}static i64 dist(const Player&a,const Player&b){return ilen(a.x-b.x,a.y
-b.y);}static i64 dot(i64 ax,i64 ay,i64 bx,i64 by){return ax*bx+ay*by;}static void unit(i64&x,i64&y){if(!x&& !y){x=1000;return;}scale_to(x,y,1000,x,y);}static Action moving(i64 x,i64 y){Action a;a.mx=
x;a.my=y;cap_len(a.mx,a.my,1000000);return a;}Game estimate(const Obs&o,bool threat=false){Game g(info(),o);int back=std::max<i64>(0,o.t-info().cfg.delay);g.p[o.seat]=hp[back];g.d[o.seat]=hd[back];g.p
[o.seat].team=info().team[o.seat];g.t=back;for(int k=0;k<o.n;k++)if(k!=o.seat&&g.p[k].alive&& !o.p[k].vis){if(last_t[k]>=back-8){g.p[k]=last[k];g.p[k].unknown=0;i64 dt=back-last_t[k];g.p[k].x+=g.p[k].
vx*dt;g.p[k].y+=g.p[k].vy*dt;g.p[k].px=g.p[k].x;g.p[k].py=g.p[k].y;}}for(i64 s=back;s<o.t;s++){std::vector<Action>as(o.n);as[o.seat]=ha[s];for(int k=0;k<o.n;k++)if(k!=o.seat&&g.p[k].alive&& !g.p[k].
unknown){if(g.p[k].st==S_FREE){as[k].mx=g.p[k].vx;as[k].my=g.p[k].vy;if(threat&&g.d[k].st==D_HAND&&ilen(g.p[k].x-g.p[o.seat].x,g.p[k].y-g.p[o.seat].y)<4300){as[k].act=A_THROW;as[k].ax=g.p[o.seat].x+g.
p[o.seat].vx*5-g.p[k].x;as[k].ay=g.p[o.seat].y+g.p[o.seat].vy*5-g.p[k].y;}}}g.step(as.data());g.over=false;if(!g.p[o.seat].alive&&s+1<MAXT){g.p[o.seat]=hp[s+1];g.d[o.seat]=hd[s+1];g.p[o.seat].team=
info().team[o.seat];}}g.p[o.seat]=o.me();g.d[o.seat]=o.my_dart();g.t=o.t;g.over=false;g.p[o.seat].team=info().team[o.seat];g.p[o.seat].unknown=0;return g;}int target(const Game&g,int k){int b= -1;i64
bd=0;for(int j=0;j<g.n;j++){if(j==k|| !g.p[j].alive||g.p[j].unknown||g.p[j].team==g.p[k].team)continue;i64 d=dist(g.p[k],g.p[j]);if(b<0||d<bd){b=j;bd=d;}}return b;}std::pair<i64,i64>lead(const Game&g,
int k,int t){i64 dx=g.p[t].x-g.p[k].x,dy=g.p[t].y-g.p[k].y;i64 d=ilen(dx,dy),steps=2;if(d>0){i64 remain=d,age=0;while(remain>0&&steps<20){i64 v=std::max(info().cfg.dart_vmin,info().cfg.dart_v-age*info
().cfg.dart_dec);remain-=v;age++;steps++;}}i64 x=g.p[t].x+g.p[t].vx*steps*2/3;i64 y=g.p[t].y+g.p[t].vy*steps*2/3;return{x-g.p[k].x,y-g.p[k].y};}Action brain(Game&g,int k,bool me=false){Action a;const
Player&p=g.p[k];const Dart&d=g.d[k];if(!p.alive||p.unknown)return a;int t=target(g,k);if(t<0){i64 dx=W/2-p.x,dy=H/2-p.y;unit(dx,dy);a.mx=dx;a.my=dy;return a;}const Player&q=g.p[t];i64 dx=q.x-p.x,dy=q.
y-p.y,dd=ilen(dx,dy);i64 ux=dx,uy=dy;unit(ux,uy);if(p.st==S_DASH&&p.timer>info().cfg.dash_post&&p.timer<=info().cfg.dash_t+info().cfg.dash_post){if(dd<1750){a.act=A_MELEE;a.ax=ux;a.ay=uy;}return a;}if
(p.st!=S_FREE){if(p.st==S_THROW||p.st==S_THROWN){a.mx= -uy;a.my=ux;if((k+int(g.t/30))&1){a.mx= -a.mx;a.my= -a.my;}}return a;}if(d.st==D_GROUND){i64 rx=d.x-p.x,ry=d.y-p.y;if(dd>6000&&ilen(rx,ry)>2600&&
info().cfg.recall){a.act=A_RECALL;return a;}unit(rx,ry);a.mx=rx;a.my=ry;if(dd<1250){a.act=A_MELEE;a.ax=ux;a.ay=uy;}return a;}i64 mx=0,my=0;if(d.st==D_HAND){i64 near=me&&g.cf.mode==M_FFA?2500:1850;i64
far=me&&g.cf.mode==M_FFA?4800:3400;if(dd>far){mx=ux;my=uy;}else if(dd<near){mx= -ux;my= -uy;}int s=((k+int(g.t/45))&1)?1: -1;mx+=s*(-uy)*3/4;my+=s*(ux)*3/4;}else{mx= -ux/2-sgn(ux)*(-uy);my= -uy/2-sgn(
uy)*ux;if(!mx&& !my){mx= -uy;my=ux;}}unit(mx,my);a.mx=mx;a.my=my;if(dd<1400){a.act=A_MELEE;a.ax=ux;a.ay=uy;return a;}if(d.st==D_HAND&&dd<5400&&dd>900&& !wall_between(g.LM(),p.x,p.y,q.x,q.y)){auto z=
lead(g,k,t);unit(z.first,z.second);a.act=A_THROW;a.ax=z.first;a.ay=z.second;}return a;}static int sgn(i64 x){return x>0?1:(x<0? -1:0);}double evaluate(Game&g,int seat,const Action&first,int horizon,
i64 cpu0){std::vector<Action>as(g.n);double score=0;bool was_alive=g.p[seat].alive;int oldkills=g.p[seat].kills;for(int s=0;s<horizon;s++){for(int k=0;k<g.n;k++){if(!g.p[k].alive||g.p[k].unknown){as[k
]=Action();continue;}as[k]=(k==seat&&s==0)?first:brain(g,k,k==seat);}g.step(as.data());if((s&3)==3&&cpu0>=0){auto cn=thread_cpu_100ns();if(cn>=0&&cn-cpu0>30000)return score-80000;}if(!g.p[seat].alive)
{score-=100000.0+(horizon-s)*900.0;was_alive=false;break;}if(g.p[seat].alive){score+=20;i64 fs=cell_fall_step(info(),cell_index(g.p[seat].x),cell_index(g.p[seat].y));if(fs>=0&&fs-g.t<25)score-=400+(25
-(fs-g.t))*30;}if(g.over)break;}if(was_alive){score+=5000;score+=(g.p[seat].kills-oldkills)*14000;for(int k=0;k<g.n;k++)if(k!=seat&&g.p[k].team!=g.p[seat].team&& !g.p[k].alive)score+=6500;for(int k=0;
k<g.n;k++)if(k!=seat&&g.p[k].team==g.p[seat].team&& !g.p[k].alive)score-=9000;int t=target(g,seat);if(t>=0){i64 dd=dist(g.p[seat],g.p[t]);if(g.d[seat].st==D_HAND)score-=std::abs((double)dd-(g.cf.mode
==M_FFA?3900:2900))*0.45;else score-=std::min<i64>(dd,7000)*0.08;}if(g.d[seat].st==D_GROUND)score-=ilen(g.d[seat].x-g.p[seat].x,g.d[seat].y-g.p[seat].y)*0.65;if(g.d[seat].st==D_HAND)score+=180;}return
score;}Action decide(const Obs&o){auto cpu0=thread_cpu_100ns();Action none;if(o.t<MAXT){hp[o.t]=o.me();hd[o.t]=o.my_dart();}i64 old=std::max<i64>(0,o.t-info().cfg.delay);for(int k=0;k<o.n;k++)if(k!=o.
seat&&o.p[k].vis&&o.p[k].alive){last[k]=o.p[k];last_t[k]=old;}if(!o.me().alive)return none;Game base=estimate(o);Game danger=estimate(o,true);base.LM();danger.LM();std::vector<Action>cand;int t=target
(base,o.seat);Action desired=brain(base,o.seat,true);if(base.p[o.seat].st==S_FREE&&(base.d[o.seat].st==D_GROUND||(t>=0&&dist(base.p[o.seat],base.p[t])>3400))){i64 gx=base.d[o.seat].st==D_GROUND?base.d
[o.seat].x:base.p[t].x;i64 gy=base.d[o.seat].st==D_GROUND?base.d[o.seat].y:base.p[t].y;i64 wx,wy;if(path_next(info(),base.p[o.seat].x,base.p[o.seat].y,gx,gy,o.t,wx,wy)){desired.mx=wx-base.p[o.seat].x;
desired.my=wy-base.p[o.seat].y;unit(desired.mx,desired.my);}}double ang0=std::atan2((double)desired.my,(double)desired.mx);int nd=info().cfg.mode==M_TEAM?8:12;for(int j=0;j<nd;j++){double an=ang0+2*
3.141592653589793*j/nd;cand.push_back(moving((i64)std::llround(std::cos(an)*1000),(i64)std::llround(std::sin(an)*1000)));}cand.push_back(desired);cand.push_back(Action());const Player&me=base.p[o.seat
];const Dart&md=base.d[o.seat];if(t>=0){auto z=lead(base,o.seat,t);i64 ax=z.first,ay=z.second;unit(ax,ay);i64 dd=dist(me,base.p[t]);if(me.st==S_FREE&&md.st==D_HAND&&dd<6500&& !wall_between(base.LM(),
me.x,me.y,base.p[t].x,base.p[t].y)){for(int j= -2;j<=2;j++){Action a=desired;a.act=A_THROW;double cs=std::cos(j*0.10),sn=std::sin(j*0.10);a.ax=(i64)std::llround(ax*cs-ay*sn);a.ay=(i64)std::llround(ax*
sn+ay*cs);cand.push_back(a);}}if((me.st==S_FREE&&dd<1900)||(me.st==S_DASH&&me.timer>info().cfg.dash_post&&me.timer<=info().cfg.dash_t+info().cfg.dash_post)){Action a=desired;a.act=A_MELEE;a.ax=ax;a.ay
=ay;cand.push_back(a);}if(me.st==S_FREE&&me.cd==0&&dd<4300&&dd>1400){Action a;a.act=A_DASH;a.ax=ax;a.ay=ay;cand.push_back(a);Action b=desired;b.act=A_DASH;b.ax= -ay;b.ay=ax;cand.push_back(b);}}if(me.
st==S_FREE&&md.st==D_HAND){for(int wi=0;wi<2;wi++){Game&w=wi?danger:base;for(int k=0;k<w.n;k++)if(k!=o.seat&&w.p[k].team!=me.team&&dart_flying(w.d[k].st)){if(wi&&dart_flying(base.d[k].st))continue;
const Dart&d=w.d[k];i64 dd=ilen(d.x-me.x,d.y-me.y);if(dd>3400)continue;i64 nx=d.x,ny=d.y,dx=0,dy=0,len=dart_step_len(info().cfg,d);if(d.st==D_OUT){dx=d.vx;dy=d.vy;unit(dx,dy);len=std::min(len,d.left);
nx+=dx*len/1000;ny+=dy*len/1000;}else if(len>0){dx=w.p[k].x+w.p[k].vx-d.x;dy=w.p[k].y+w.p[k].vy-d.y;unit(dx,dy);nx+=dx*len/1000;ny+=dy*len/1000;}Action a=desired;a.act=A_MELEE;a.ax=nx-me.x;a.ay=ny-me.
y;unit(a.ax,a.ay);cand.push_back(a);if(me.cd==0){i64 vx=nx-d.x,vy=ny-d.y;if(!vx&& !vy){vx=d.x-me.x;vy=d.y-me.y;}unit(vx,vy);for(int s= -1;s<=1;s+=2){Action q;q.act=A_DASH;q.ax= -s*vy;q.ay=s*vx;cand.
push_back(q);}}}}}if(me.st==S_FREE&&md.st==D_GROUND&&info().cfg.recall&&(t<0||dist(me,base.p[t])>6000)){Action a;a.act=A_RECALL;cand.push_back(a);}int horizon=info().cfg.mode==M_DUEL?20:(info().cfg.
mode==M_FFA?16:9);double best= -1e100;Action ba=desired;for(size_t i=0;i<cand.size();i++){Game g=base;double v=evaluate(g,o.seat,cand[i],horizon,cpu0)*0.85;Game q=danger;v+=evaluate(q,o.seat,cand[i],
horizon,cpu0)*0.15;if(cand[i].act==A_THROW)v-=25;if(cand[i].act==A_DASH)v-=35;v+=dot(cand[i].mx,cand[i].my,desired.mx,desired.my)/1000.0*0.10;if(o.t>0){i64 dp=dot(cand[i].mx,cand[i].my,ha[o.t-1].mx,ha
[o.t-1].my);if(dp>0)v+=35;else if(dp<0)v-=25;}if(v>best){best=v;ba=cand[i];}auto cpu=thread_cpu_100ns();if(cpu0>=0&&cpu>=0&&cpu-cpu0>30000&&i>=5)break;}if(t>=0&&me.st==S_DASH&&me.timer>info().cfg.
dash_post&&me.timer<=info().cfg.dash_t+info().cfg.dash_post){i64 dd=dist(me,base.p[t]);if(dd<2600){auto z=lead(base,o.seat,t);unit(z.first,z.second);ba.act=A_MELEE;ba.ax=z.first;ba.ay=z.second;}}if(
info().cfg.mode!=M_FFA&&me.st==S_DASH&&me.timer>info().cfg.dash_post&&me.timer<=info().cfg.dash_t+info().cfg.dash_post&&ba.act==A_MELEE){Game sg=base;bool falls=false;for(int s=0;s<2;s++){std::vector<
Action>sa(sg.n);for(int k=0;k<sg.n;k++)if(sg.p[k].st==S_FREE){sa[k].mx=sg.p[k].vx;sa[k].my=sg.p[k].vy;}if(s==0)sa[o.seat]=ba;sg.step(sa.data());if(!sg.p[o.seat].alive){falls=sg.p[o.seat].cause==K_FALL
;break;}sg.over=false;}if(falls)ba.act=A_NONE;}if(t>=0&&me.st==S_FREE&&ba.act==A_NONE){i64 dd=dist(me,base.p[t]);if(dd<1450){ba.act=A_MELEE;ba.ax=base.p[t].x+base.p[t].vx-me.x;ba.ay=base.p[t].y+base.p
[t].vy-me.y;}else if(md.st==D_HAND&&dd<5000&& !wall_between(base.LM(),me.x,me.y,base.p[t].x,base.p[t].y)){auto z=lead(base,o.seat,t);unit(z.first,z.second);ba.act=A_THROW;ba.ax=z.first;ba.ay=z.second;
}}if(me.st==S_FREE&&me.cd==0&&md.st==D_GROUND&&ba.act==A_NONE){i64 dx=md.x-me.x,dy=md.y-me.y,dd=ilen(dx,dy);unit(dx,dy);if(dd>1300&&dd<2900&&(t<0||dist(me,base.p[t])>3000)&&standable(info(),me.x+dx*3,
me.y+dy*3,o.t+8)){ba.act=A_DASH;ba.ax=dx;ba.ay=dy;ba.mx=ba.my=0;}}if(me.st==S_RECALL){int q= -1;for(int k=0;k<base.n;k++)if(k!=o.seat&&base.p[k].alive&&base.p[k].team!=me.team){i64 dd=dist(me,base.p[k
]);if((dd<6500&&(base.d[k].st==D_HAND||base.p[k].st==S_THROW))||(dd<5000&&dart_flying(base.d[k].st))||(dd<6000&&base.d[k].st==D_GROUND&&ilen(base.d[k].x-base.p[k].x,base.d[k].y-base.p[k].y)<2000)){q=k
;break;}}if(q>=0){i64 dx=me.x-base.p[q].x,dy=me.y-base.p[q].y;unit(dx,dy);ba=Action();ba.mx=dx-dy;ba.my=dy+dx;unit(ba.mx,ba.my);}}if(info().cfg.mode==M_FFA&&ba.act==A_MELEE&&md.st!=D_HAND){bool useful
=false;if(t>=0){i64 dd=dist(me,base.p[t]);i64 ax=ba.ax,ay=ba.ay;unit(ax,ay);i64 lx=base.p[t].x+base.p[t].vx+ax*2797/1000;i64 ly=base.p[t].y+base.p[t].vy+ay*2797/1000;if(dd<1700&& !standable(info(),lx,
ly,o.t+14))useful=true;if(dd<1600&&(base.p[t].st==S_THROW||base.p[t].st==S_RECALL))useful=true;}if(!useful)ba.act=A_NONE;}if(o.t<MAXT)ha[o.t]=ba;return ba;}};}
namespace policy_mimo{using namespace dart;namespace{constexpr int TR=22;struct Trace{i64 x[TR],y[TR];int n=0;void clear(){n=0;}void push(i64 px,i64 py){if(n<TR){x[n]=px;y[n]=py;++n;}}};inline i64
seg_dist_origin(i64 ax,i64 ay,i64 bx,i64 by){const i64 dx=bx-ax,dy=by-ay;const i64 dd=dx*dx+dy*dy;if(dd==0)return ilen(ax,ay);const i64 tnum= -(ax*dx+ay*dy);if(tnum<=0)return ilen(ax,ay);if(tnum>=dd)
return ilen(bx,by);const __int128 num=(__int128)(ax*ax+ay*ay)*dd-(__int128)tnum*tnum;if(num<=0)return 0;return isqrt((i64)(num/dd));}inline void unit_dir(i64 ang,i64&dx,i64&dy){const TrigTable&T=
trig_table();const i64 a=norm_angle(ang);i64 sx,cx;if(a<=9000){cx=T.s[9000-a];sx=T.s[a];}else if(a<=18000){cx= -T.s[a-9000];sx=T.s[18000-a];}else if(a<=27000){cx= -T.s[27000-a];sx= -T.s[a-18000];}else
{cx=T.s[a-27000];sx= -T.s[36000-a];}dx=rdiv(cx*1000,1000000);dy=rdiv(sx*1000,1000000);}struct Hyp{Trace tr;i64 w;};struct Bot{const GameInfo*G=nullptr;Map live;i64 memx[8],memy[8];std::vector<std::
pair<int,int>>safe_cells;i64 safe_x=0,safe_y=0;u64 hs=0x9E3779B97F4A7C15ULL;void init(const GameInfo&gi){G= &gi;for(int k=0;k<8;++k){memx[k]=gi.spx[k];memy[k]=gi.spy[k];}const Map&M=gi.M();i64 sx=0,sy
=0;for(int y=0;y<M.ny;++y)for(int x=0;x<M.nx;++x){if(M.at(x,y)==C_WALL||M.at(x,y)==C_PIT)continue;if(M.wave(x,y)<0){safe_cells.push_back({x,y});sx+=cell_center(x);sy+=cell_center(y);}}if(!safe_cells.
empty()){safe_x=sx/(i64)safe_cells.size();safe_y=sy/(i64)safe_cells.size();}else{safe_x=M.width()/2;safe_y=M.height()/2;}}bool standable_t(i64 x,i64 y,i64 t)const{const int c=cell_of_point(G->cfg,live
,x,y,t);return c==C_FLOOR||c==C_GRASS;}void build_est(const Obs&o,Game&g){const GameInfo&gi=info();const Config&cf=gi.cfg;for(int k=0;k<o.n;++k)if(k!=o.seat&&o.p[k].alive&&o.p[k].vis){memx[k]=o.p[k].x
;memy[k]=o.p[k].y;}g=Game(gi,o);g.t=o.t;for(int k=0;k<o.n;++k){if(k==o.seat)continue;if(g.p[k].alive&&g.p[k].unknown){g.p[k].unknown=0;g.p[k].x=memx[k];g.p[k].y=memy[k];g.p[k].px=g.p[k].x;g.p[k].py=g.
p[k].y;g.p[k].vx=0;g.p[k].vy=0;}}Dart myd=g.d[o.seat];g.d[o.seat].st=D_GROUND;g.d[o.seat].vx=g.d[o.seat].vy=0;const int N=(int)imin(cf.delay,o.t);Action acts[MAXP];for(int s=0;s<N;++s){for(int k=0;k<o
.n;++k){acts[k]=Action();if(k==o.seat|| !g.p[k].alive)continue;const Player&P=g.p[k];if((P.st==S_FREE||P.st==S_THROW||P.st==S_THROWN)&&(P.vx||P.vy))scale_to(P.vx,P.vy,1000,acts[k].mx,acts[k].my);}g.
over=false;g.step(acts);}g.p[o.seat]=o.me();g.p[o.seat].px=o.me().x;g.p[o.seat].py=o.me().y;g.p[o.seat].team=gi.team[o.seat];g.p[o.seat].unknown=0;g.d[o.seat]=myd;g.t=o.t;g.over=false;}void dart_trace
(const Game&g,int k,i64 me_x,i64 me_y,bool worst,Trace&out)const{const Config&cf=g.cf;const Dart&D=g.d[k];out.clear();out.push(D.x,D.y);if(!dart_flying(D.st))return;i64 st=D.st,age=D.age,left=D.left;
i64 px=D.x,py=D.y;const i64 dx=D.vx,dy=D.vy;const i64 ox=g.p[k].x,oy=g.p[k].y,ovx=g.p[k].vx,ovy=g.p[k].vy;for(int s=1;s<TR;++s){i64 nx=px,ny=py;if(st==D_OUT){i64 len=imax(cf.dart_vmin,cf.dart_v-age*cf
.dart_dec);if(len>left)len=left;nx=px+rdiv(dx*len,1000);ny=py+rdiv(dy*len,1000);i64 hx,hy;if(seg_wall(live,px,py,nx,ny,hx,hy)){out.push(hx,hy);return;}left-=len;++age;if(left<=0){st=D_BACK;age=0;}}
else if(st==D_BACK||st==D_CALL){if(st==D_BACK&&age<cf.dart_hang){++age;}else{const i64 len=(st==D_BACK)?imin(cf.ret_v,cf.ret_v0+(age-cf.dart_hang)*cf.ret_acc):imin(cf.recall_v,cf.ret_v0+age*cf.ret_acc
);i64 tx=ox+ovx*s,ty=oy+ovy*s;if(worst){i64 wx=me_x-ox,wy=me_y-oy;const i64 wl=ilen(wx,wy);const i64 adv=imin(cf.run_v*s,wl);if(wl>0){tx=ox+rdiv(wx*adv,wl);ty=oy+rdiv(wy*adv,wl);}}const i64 dd=ilen(tx
-px,ty-py);if(dd<=len){out.push(tx,ty);return;}scale_to(tx-px,ty-py,len,nx,ny);nx+=px;ny+=py;if(st==D_BACK){i64 hx,hy;if(seg_wall(live,px,py,nx,ny,hx,hy)){out.push(hx,hy);return;}}++age;}}else return;
out.push(nx,ny);px=nx;py=ny;}}void enemy_hyps(const Game&g,int k,i64 me_x,i64 me_y,Hyp*out)const{const Config&cf=g.cf;const Player&P=g.p[k];int lock=0,kind=0,pre_left=0,move_left=0;switch(P.st){case
S_THROW:case S_THROWN:kind=2;lock=(int)P.timer;break;case S_SLASH:case S_SLASHED:case S_KICK:case S_KICKED:case S_RECALL:kind=1;lock=(int)P.timer;break;case S_DASH:{kind=3;lock=(int)P.timer;pre_left=(
int)imax(0,P.timer-(cf.dash_t+cf.dash_post));move_left=(int)iclamp(P.timer-cf.dash_post,0,cf.dash_t);break;}case S_STUN:kind=4;lock=(int)P.timer;break;default:kind=0;lock=0;break;}const int react=(int
)imax(5,lock);i64 bdx=P.vx,bdy=P.vy;if(!bdx&& !bdy){bdx=me_x-P.x;bdy=me_y-P.y;}i64 perp_x=0,perp_y=0;scale_to(-bdy,bdx,1000,perp_x,perp_y);static const i64 W[6]={42,13,13,8,12,12};for(int h=0;h<6;++h)
{Hyp&H=out[h];H.w=W[h];H.tr.clear();i64 x=P.x,y=P.y,vx=P.vx,vy=P.vy;H.tr.push(x,y);for(int s=1;s<TR;++s){if(s<=lock){if(kind==1){vx=0;vy=0;}else if(kind==2){if(vx||vy)scale_to(vx,vy,cf.run_v*cf.
throw_move/100,vx,vy);}else if(kind==3){if(s<=pre_left){vx=0;vy=0;}else if(s<=pre_left+move_left)scale_to(P.ax,P.ay,cf.dash_v,vx,vy);else{vx=0;vy=0;}}move_body(live,cf.body_r,x,y,vx,vy);if(kind==4){vx
=vx*cf.kick_keep/1000;vy=vy*cf.kick_keep/1000;}}else{i64 tx=0,ty=0;if(h==0||s<react){if(vx||vy)scale_to(vx,vy,cf.run_v,tx,ty);vx=tx;vy=ty;}else if(h==3){vx=0;vy=0;}else if(h==1)scale_to(perp_x,perp_y,
cf.run_v,vx,vy);else if(h==2)scale_to(-perp_x,-perp_y,cf.run_v,vx,vy);else if(h==4)scale_to(me_x-x,me_y-y,cf.run_v,vx,vy);else scale_to(x-me_x,y-me_y,cf.run_v,vx,vy);move_body(live,cf.body_r,x,y,vx,vy
);}if(!standable_t(x,y,g.t+s)){x=H.tr.x[H.tr.n-1];y=H.tr.y[H.tr.n-1];vx=0;vy=0;}H.tr.push(x,y);}}}int me_trace(const Obs&o,i64 x,i64 y,i64 vx,i64 vy,i64 mx,i64 my,int mode,int pct,Trace&out)const{
const Config&cf=G->cfg;out.clear();out.push(x,y);int death= -1;const int pre=(int)cf.dash_pre,mv=(int)cf.dash_t,po=(int)cf.dash_post;for(int s=1;s<TR;++s){bool pit_check=true;if(mode==1){if(s<=pre){vx
=0;vy=0;}else if(s<=pre+mv){if(mx||my)scale_to(mx,my,cf.dash_v,vx,vy);else{vx=0;vy=0;}pit_check=(s==pre+mv);}else if(s<=pre+mv+po){vx=0;vy=0;}else{i64 tx=0,ty=0;if(mx||my)scale_to(mx,my,cf.run_v,tx,ty
);i64 ddx=tx-vx,ddy=ty-vy;if(ilen(ddx,ddy)>cf.acc)scale_to(ddx,ddy,cf.acc,ddx,ddy);vx+=ddx;vy+=ddy;}move_body(live,cf.body_r,x,y,vx,vy);}else{i64 tx=0,ty=0;if(mx||my)scale_to(mx,my,cf.run_v*pct/100,tx
,ty);i64 ddx=tx-vx,ddy=ty-vy;if(ilen(ddx,ddy)>cf.acc)scale_to(ddx,ddy,cf.acc,ddx,ddy);vx+=ddx;vy+=ddy;move_body(live,cf.body_r,x,y,vx,vy);}out.push(x,y);if(death<0&&pit_check&& !standable_t(x,y,o.t+s)
)death=s;}return death;}i64 throw_eval(const Config&cf,i64 rx,i64 ry,i64 ax,i64 ay,const Hyp*hyps,int nh,int&hit_s)const{scale_to(ax,ay,1000,ax,ay);Trace dt;dt.push(rx,ry);dt.push(rx,ry);dt.push(rx,ry
);i64 px=rx,py=ry;i64 left=cf.range,age=0;for(int s=3;s<TR;++s){i64 len=imax(cf.dart_vmin,cf.dart_v-age*cf.dart_dec);if(len>left)len=left;i64 nx=px+rdiv(ax*len,1000),ny=py+rdiv(ay*len,1000);i64 hx,hy;
if(seg_wall(live,px,py,nx,ny,hx,hy)){dt.push(hx,hy);break;}dt.push(nx,ny);px=nx;py=ny;left-=len;++age;if(left<=0)break;}const i64 R=cf.body_r+cf.dart_r;i64 sw=0,swt=0;for(int i=0;i<nh;++i){swt+=hyps[i
].w;const Trace&hp=hyps[i].tr;const int lim=imin(dt.n,hp.n)-1;for(int s=2;s<lim;++s){if(seg_near_origin(dt.x[s]-hp.x[s],dt.y[s]-hp.y[s],dt.x[s+1]-hp.x[s+1],dt.y[s+1]-hp.y[s+1],R)){sw+=hyps[i].w;if(s<
hit_s)hit_s=s;break;}}}return swt?rdiv(sw*1000,swt):0;}Action decide(const Obs&o){const GameInfo&gi=info();const Config&cf=gi.cfg;const Player&me=o.me();Action a;if(!me.alive)return a;live=live_map(cf
,gi.M(),o.t);hs=hs*6364136223846793005ULL+1442695040888963407ULL;Game g;build_est(o,g);int eidx[8];int ne=0;for(int k=0;k<o.n;++k)if(k!=o.seat&&g.p[k].alive)eidx[ne++]=k;std::vector<Trace>threats;for(
int i=0;i<ne;++i){const Dart&D=g.d[eidx[i]];if(!dart_flying(D.st))continue;Trace t1;dart_trace(g,eidx[i],me.x,me.y,false,t1);threats.push_back(t1);if(D.st!=D_OUT){Trace t2;dart_trace(g,eidx[i],me.x,me
.y,true,t2);threats.push_back(t2);}}for(int i=0;i<ne;++i){const Dart&D=g.d[eidx[i]];if(D.st!=D_HAND)continue;const Player&P=g.p[eidx[i]];if(P.st!=S_FREE&&P.st!=S_THROW&&P.st!=S_THROWN)continue;const
i64 ddx=me.x-P.x,ddy=me.y-P.y;const i64 dd=ilen(ddx,ddy);if(dd<800||dd>7600)continue;Dart ph;ph.st=D_OUT;ph.vx=rdiv(ddx*1000,dd);ph.vy=rdiv(ddy*1000,dd);const i64 flown=2550;ph.x=P.x+rdiv(ph.vx*flown,
1000);ph.y=P.y+rdiv(ph.vy*flown,1000);ph.left=7200-flown;ph.age=3;Game tmp=g;tmp.d[eidx[i]]=ph;Trace t1;dart_trace(tmp,eidx[i],me.x,me.y,false,t1);threats.push_back(t1);}const Dart&md=o.my_dart();
const bool have_dart=(md.st==D_HAND);const bool dart_ground=(md.st==D_GROUND);const i64 hitR=cf.body_r+cf.dart_r;auto trace_clear=[&](const Trace&tr,int steps)->i64{i64 best=(i64)1<<60;for(size_t i=0;
i<threats.size();++i){const Trace&dt=threats[i];const int lim=imin(imin(tr.n,dt.n)-1,steps);for(int s=0;s<lim;++s){const i64 d=seg_dist_origin(dt.x[s]-tr.x[s],dt.y[s]-tr.y[s],dt.x[s+1]-tr.x[s+1],dt.y[
s+1]-tr.y[s+1]);if(d<best)best=d;}}return best;};Trace stay_tr;for(int s=0;s<TR;++s)stay_tr.push(me.x,me.y);const i64 stay_clear=trace_clear(stay_tr,TR);Hyp hyps[8][6];for(int i=0;i<ne;++i)enemy_hyps(
g,eidx[i],me.x,me.y,hyps[i]);if(me.st==S_DASH){if(cf.dash_slash&&me.timer>=cf.dash_post+1&&me.timer<=cf.dash_t+cf.dash_post){const i64 done=cf.dash_t+cf.dash_post-me.timer;i64 jx=me.x,jy=me.y;if(done
>=1){jx+=rdiv(me.ax*cf.dash_v,1000);jy+=rdiv(me.ay*cf.dash_v,1000);}int bestk= -1;i64 bd=(i64)1<<60;i64 bx=0,by=0;for(int i=0;i<ne;++i){const i64 ex=hyps[i][0].tr.x[2],ey=hyps[i][0].tr.y[2];const i64
dx=ex-jx,dy=ey-jy;const i64 dd=ilen(dx,dy);if(dd>cf.slash_reach-100||dd==0)continue;if(wall_between(live,jx,jy,ex,ey))continue;if(dd<bd){bd=dd;bestk=i;bx=ex;by=ey;}}if(bestk>=0){a.act=A_MELEE;a.ax=bx-
jx;a.ay=by-jy;return a;}}return a;}bool recall_lock=false;if(me.st==S_RECALL){bool danger=(stay_clear<1200);for(int i=0;i<ne&& !danger;++i){const i64 dd=ilen(g.p[eidx[i]].x-me.x,g.p[eidx[i]].y-me.y);
if(dd<2800)danger=true;}if(!danger){a.act=A_RECALL;return a;}recall_lock=true;}int tgt= -1;i64 tsc=(i64)1<<60;for(int i=0;i<ne;++i){const Player&P=g.p[eidx[i]];const i64 d=ilen(P.x-me.x,P.y-me.y);
const i64 sc=d+(g.d[eidx[i]].st==D_HAND?0:1200)+(o.p[eidx[i]].vis?0:2600);if(sc<tsc){tsc=sc;tgt=i;}}i64 gx=safe_x,gy=safe_y;if(dart_ground){gx=md.x;gy=md.y;}else if(tgt>=0){const Player&P=g.p[eidx[tgt
]];const i64 dx=P.x-me.x,dy=P.y-me.y;const i64 d=ilen(dx,dy);i64 want=5000;if(g.d[eidx[tgt]].st!=D_HAND)want=3300;if(g.p[eidx[tgt]].st!=S_FREE)want=3000;if(md.st!=D_HAND&&g.d[eidx[tgt]].st==D_HAND)
want=5800;if(o.t>cf.cstart()-40)want=2300;if(d>0){gx=P.x-rdiv(dx*want,d);gy=P.y-rdiv(dy*want,d);}const i64 ov=1;i64 tx= -dy,ty=dx;const i64 l=ilen(tx,ty);if(l>0){gx+=rdiv(tx*ov*1100,l);gy+=rdiv(ty*ov*
1100,l);}}{const i64 fall=cell_fall_step(gi,cell_index(me.x),cell_index(me.y));if(fall>=0&&fall<o.t+55&& !safe_cells.empty()){i64 bd=(i64)1<<60;for(size_t i=0;i<safe_cells.size();++i){const i64 px=
cell_center(safe_cells[i].first),py=cell_center(safe_cells[i].second);const i64 dd=ilen(px-me.x,py-me.y);if(dd<bd){bd=dd;gx=px;gy=py;}}}}{i64 wx,wy;if(path_next(gi,me.x,me.y,gx,gy,o.t,wx,wy)){gx=wx;gy
=wy;}}struct Cand{i64 mx,my;int mode;i64 score;i64 clear;int death;};Cand cands[44];int nc=0;const int pct=(me.st==S_THROW||me.st==S_THROWN)?50:100;auto score_cand=[&](Cand&c,const Trace&tr){c.clear=
trace_clear(tr,TR);i64 sc=0;const i64 dw=(stay_clear<1800)?5:2;if(c.death>=0)sc-=500000;if(c.clear<hitR)sc-=200000+c.clear;else sc+=imin(c.clear,3000)*dw;sc-=ilen(tr.x[6]-gx,tr.y[6]-gy);sc-=ilen(tr.x[
12]-gx,tr.y[12]-gy)/2;if(c.mode==0&&(c.mx||c.my)){for(int i=0;i<ne;++i){if(g.d[eidx[i]].st!=D_HAND)continue;const i64 ex=g.p[eidx[i]].x-me.x,ey=g.p[eidx[i]].y-me.y;const i64 el=ilen(ex,ey);if(el==0||
el>6500)continue;const i64 dot=(c.mx*ex+c.my*ey)/el;sc-=iabs(dot)/2;if(el<=4500){const i64 lxp= -ey,lyp=ex;i64 hx,hy;const int b1=seg_wall(live,tr.x[6],tr.y[6],tr.x[6]+rdiv(lxp*2200,el),tr.y[6]+rdiv(
lyp*2200,el),hx,hy)?1:0;const int b2=seg_wall(live,tr.x[6],tr.y[6],tr.x[6]-rdiv(lxp*2200,el),tr.y[6]-rdiv(lyp*2200,el),hx,hy)?1:0;sc-=(b1+b2)*600;}if(wall_between(live,tr.x[6],tr.y[6],g.p[eidx[i]].x,g
.p[eidx[i]].y))sc+=120;}if(cell_of_point(cf,live,tr.x[6],tr.y[6],o.t+6)==C_GRASS)sc+=80;}c.score=sc;};for(int i=0;i<=32;++i){Cand c;if(i<32)unit_dir(i*1125,c.mx,c.my);else{c.mx=0;c.my=0;}c.mode=0;
Trace tr;c.death=me_trace(o,me.x,me.y,me.vx,me.vy,c.mx,c.my,0,pct,tr);score_cand(c,tr);cands[nc++]=c;}bool dash_ok=(me.st==S_FREE&&me.cd==0&& !recall_lock);if(dash_ok){for(int i=0;i<8;++i){Cand c;
unit_dir(i*4500,c.mx,c.my);c.mode=1;Trace tr;c.death=me_trace(o,me.x,me.y,me.vx,me.vy,c.mx,c.my,1,100,tr);score_cand(c,tr);c.score-=2600;cands[nc++]=c;}}int bi=0;for(int i=1;i<nc;++i)if(cands[i].score
>cands[bi].score)bi=i;a.mx=cands[bi].mx;a.my=cands[bi].my;if(cands[bi].mode==1&&dash_ok){a.act=A_DASH;a.ax=cands[bi].mx;a.ay=cands[bi].my;}if(me.st!=S_FREE&&me.st!=S_THROW&&me.st!=S_THROWN&&me.st!=
S_RECALL){a.act=0;return a;}if(me.st==S_THROW||me.st==S_THROWN){a.act=0;return a;}if(!have_dart&& !recall_lock){for(int i=0;i<ne&&a.act==0;++i){const i64 ex=hyps[i][0].tr.x[2],ey=hyps[i][0].tr.y[2];
const i64 dx=ex-me.x,dy=ey-me.y;const i64 dd=ilen(dx,dy);if(dd>cf.kick_reach-100||dd==0)continue;if(wall_between(live,me.x,me.y,ex,ey))continue;i64 sdx,sdy;scale_to(dx,dy,1000,sdx,sdy);i64 lx=ex,ly=ey
,lvx=sdx*cf.kick_v/1000,lvy=sdy*cf.kick_v/1000;for(int s=0;s<cf.kick_stun;++s){move_body(live,cf.body_r,lx,ly,lvx,lvy);lvx=lvx*cf.kick_keep/1000;lvy=lvy*cf.kick_keep/1000;}const bool pit= !standable_t
(lx,ly,o.t+2+cf.kick_stun);const Player&P=g.p[eidx[i]];bool good=pit;if(P.st==S_RECALL||P.st==S_THROW||P.st==S_DASH||P.st==S_STUN)good=true;if(o.t>cf.cstart())good=true;if(good&& !pit&&stay_clear<hitR
)good=false;if(good){a.act=A_MELEE;a.ax=dx;a.ay=dy;a.mx=a.my=0;}}}if(have_dart&&a.act==0&& !recall_lock){for(int i=0;i<ne&&a.act==0;++i){const i64 ex=hyps[i][0].tr.x[2],ey=hyps[i][0].tr.y[2];const i64
dx=ex-me.x,dy=ey-me.y;const i64 dd=ilen(dx,dy);if(dd>cf.slash_reach-100||dd==0)continue;if(wall_between(live,me.x,me.y,ex,ey))continue;i64 sdx,sdy;scale_to(dx,dy,1000,sdx,sdy);if(dd>cf.body_r&&dx*sdx+
dy*sdy<cf.slash_cos*dd)continue;bool safe=(stay_clear>=hitR+150);bool desperate=(dd<1200);if(safe||desperate){a.act=A_MELEE;a.ax=dx;a.ay=dy;a.mx=a.my=0;}}if(a.act==0&&stay_clear<hitR+120){for(size_t i
=0;i<threats.size()&&a.act==0;++i){const i64 dx=threats[i].x[1]-me.x,dy=threats[i].y[1]-me.y;const i64 dd=ilen(dx,dy);if(dd==0||dd>cf.slash_reach)continue;i64 sdx,sdy;scale_to(dx,dy,1000,sdx,sdy);if(
dd>cf.body_r&&dx*sdx+dy*sdy<cf.block_cos*dd)continue;if(wall_between(live,me.x,me.y,threats[i].x[1],threats[i].y[1]))continue;a.act=A_MELEE;a.ax=dx;a.ay=dy;a.mx=a.my=0;}}}if(have_dart&&a.act==0&& !
recall_lock){Trace mtr;me_trace(o,me.x,me.y,me.vx,me.vy,a.mx,a.my,0,50,mtr);const i64 rx=mtr.x[2],ry=mtr.y[2];i64 best_sc=0,bax=0,bay=0;for(int i=0;i<ne;++i){if(!o.p[eidx[i]].vis)continue;const i64 d=
ilen(g.p[eidx[i]].x-rx,g.p[eidx[i]].y-ry);if(d>7100||d<800)continue;int fs=0;i64 acc2=0;while(acc2<d&&fs<15){acc2+=imax(cf.dart_vmin,cf.dart_v-fs*cf.dart_dec);++fs;}const int arrive=2+fs;for(int hi=0;
hi<6;++hi){const int ss=(int)iclamp(arrive,3,TR-1);i64 ax=hyps[i][hi].tr.x[ss]-rx,ay=hyps[i][hi].tr.y[ss]-ry;if(!ax&& !ay)continue;int hit_s=99;const i64 sc=throw_eval(cf,rx,ry,ax,ay,hyps[i],6,hit_s);
if(sc>best_sc){best_sc=sc;bax=ax;bay=ay;}}for(int q= -1;q<=1;q+=2){const int ss=(int)iclamp(arrive+q,3,TR-1);i64 ax=hyps[i][0].tr.x[ss]-rx,ay=hyps[i][0].tr.y[ss]-ry;if(!ax&& !ay)continue;int hit_s=99;
const i64 sc=throw_eval(cf,rx,ry,ax,ay,hyps[i],6,hit_s);if(sc>best_sc){best_sc=sc;bax=ax;bay=ay;}}}i64 thr=430;if(tgt>=0&&g.p[eidx[tgt]].st!=S_FREE)thr=320;if(stay_clear<hitR-300&&(tgt<0||g.p[eidx[tgt
]].st==S_FREE))thr=900;if(best_sc>=thr){a.act=A_THROW;a.ax=bax;a.ay=bay;}}if(dart_ground&&a.act==0&& !recall_lock&&me.st==S_FREE){const i64 dd=ilen(md.x-me.x,md.y-me.y);const bool unreachable= !
standable_t(md.x,md.y,o.t);bool quiet=(stay_clear>=1400);for(int i=0;i<ne&&quiet;++i){const i64 ed=ilen(g.p[eidx[i]].x-me.x,g.p[eidx[i]].y-me.y);if(ed<4200)quiet=false;}bool hidden=false;if(
cell_of_point(cf,live,me.x,me.y,o.t)==C_GRASS){hidden=true;for(int i=0;i<ne;++i){const i64 ed=ilen(g.p[eidx[i]].x-me.x,g.p[eidx[i]].y-me.y);if(ed<3600)hidden=false;}}if((quiet&&(dd>1600||unreachable))
||(hidden&&dd>1200)){a.act=A_RECALL;a.mx=a.my=0;}}if(dash_ok&&a.act==0&&me.st==S_FREE){const i64 stat_clear=stay_clear;if(have_dart&&cf.dash_slash&&tgt>=0&&stat_clear>hitR+200){const i64 ex=hyps[tgt][
0].tr.x[5],ey=hyps[tgt][0].tr.y[5];const i64 d0=ilen(ex-me.x,ey-me.y);if(d0>=1500&&d0<=4300){i64 dx,dy;scale_to(ex-me.x,ey-me.y,1000,dx,dy);const i64 lx=me.x+dx*3,ly=me.y+dy*3;if(standable_t(lx,ly,o.t
+8)&& !circle_hits_wall(live,cf.body_r,lx,ly)){a.act=A_DASH;a.ax=dx;a.ay=dy;a.mx=dx;a.my=dy;}}}if(a.act==0&&dart_ground&&stat_clear>hitR+200){const i64 dd=ilen(md.x-me.x,md.y-me.y);if(dd>2200&&dd<6500
){i64 dx,dy;scale_to(md.x-me.x,md.y-me.y,1000,dx,dy);const i64 lx=me.x+dx*3,ly=me.y+dy*3;if(standable_t(lx,ly,o.t+8)&& !circle_hits_wall(live,cf.body_r,lx,ly)){a.act=A_DASH;a.ax=dx;a.ay=dy;a.mx=dx;a.
my=dy;}}}}if(a.act==A_MELEE||a.act==A_THROW||a.act==A_RECALL){}return a;}};}}
using namespace dart;using std::array;using std::vector;namespace{struct Vec{double x=0,y=0;Vec operator+(Vec b)const{return{x+b.x,y+b.y};}Vec operator-(Vec b)const{return{x-b.x,y-b.y};}Vec operator*(
double k)const{return{x*k,y*k};}double dot(Vec b)const{return x*b.x+y*b.y;}double sq()const{return dot(*this);}double len()const{return std::sqrt(sq());}Vec unit(double length=1)const{double l=len();
return l>0.00001? *this*(length/l):Vec{};}Vec left()const{return{-y,x};}};Vec vec(i64 x,i64 y){return{double(x),double(y)};}Vec pos(const Player&p){return vec(p.x,p.y);}Vec vel(const Player&p){return
vec(p.vx,p.vy);}Vec pos(const Dart&d){return vec(d.x,d.y);}double sat(double a){return std::clamp(a,0.0,1.0);}i64 ir(double x){return(i64)std::round(x);}double segmentSq(Vec a,Vec b){Vec d=b-a;double
u= -a.dot(d);if(u<=0)return a.sq();double dd=d.sq();if(u>=dd)return b.sq();return(a+d*(u/dd)).sq();}constexpr int FUTURE=22,HORIZON=13,MODES=11,HIST=80;constexpr double PI=3.14159265358979323846;
struct Body{i64 x=0,y=0,vx=0,vy=0,ax=0,ay=0;int st=S_FREE,timer=0;Body()=default;explicit Body(const Player&p):x(p.x),y(p.y),vx(p.vx),vy(p.vy),ax(p.ax),ay(p.ay),st((int)p.st),timer((int)p.timer){}Vec
point()const{return vec(x,y);}Vec speed()const{return vec(vx,vy);}};struct Terrain{Map map;vector<float>room,core;vector<float>wideAccess;vector<char>wallNear;vector<int>wallPrefix;bool wallsInBox(int
x0,int y0,int x1,int y1)const{int stride=map.nx+1;x0=std::clamp(x0,0,map.nx);y0=std::clamp(y0,0,map.ny);x1=std::clamp(x1+1,0,map.nx);y1=std::clamp(y1+1,0,map.ny);return wallPrefix[y1*stride+x1]-
wallPrefix[y1*stride+x0]-wallPrefix[y0*stride+x1]+wallPrefix[y0*stride+x0]>0;}struct Edge{int to;float meters;};vector<vector<Edge>>edges;vector<float>brush;vector<char>usable;int index(int x,int y)
const{return y*map.nx+x;}int index(Vec p)const{return index(std::clamp(int(p.x/CELL),0,map.nx-1),std::clamp(int(p.y/CELL),0,map.ny-1));}double sample(const vector<float> &values,Vec p)const{double gx=
std::clamp(p.x/CELL-0.5,0.0,double(map.nx-1));double gy=std::clamp(p.y/CELL-0.5,0.0,double(map.ny-1));int x=int(gx),y=int(gy),xx=std::min(x+1,map.nx-1),yy=std::min(y+1,map.ny-1);double a=gx-x,b=gy-y;
return(1-a)*((1-b)*values[index(x,y)]+b*values[index(x,yy)])+a*((1-b)*values[index(xx,y)]+b*values[index(xx,yy)]);}};struct Past{Player me;Dart dart;Action action;};struct Line{Vec a,b;bool on=false;}
;struct Threat{array<Line,HORIZON>s{};double weight=0;bool known=false,returning=false;int owner= -1;int signal=0;};struct Model{array<Body,FUTURE+1>b{};array<Body,MAX_DELAY+1>history{};double w=0;};
struct Forecast{int time= -1000,context=0;Vec location;array<array<Vec,3>,MODES>point{};};struct Learning{array<Forecast,HIST>record{};double success[5][MODES]{};array<double,6>aimSkill{};int shots=0,
lastShot= -1000;int parries=0,lastParry= -1000;};struct Fog{int entry= -10000,phase= -1;vector<float>reach;array<Vec,4>center{};array<double,4>weight{};double spread=0;};struct Evasion{array<Vec,
FUTURE+1>point{};};struct Person{Player observed;array<Model,MODES>model;double confidence=1,dist=0;double occupied=0;bool enemy=false,active=false,hand=false;int ready=100;array<array<Evasion,4>,
MODES>evade{};};struct Rush{Vec center,aim,heading;double weight;int owner,time;};struct Route{Vec move,aim;int action=A_NONE;double value= -1e20;int follow= -1;int parry= -1;int turn= -1;Vec after{};
};struct Bot{bool referencePolicy=false;i64 sharedClock= -1;double shrinkingSpace=0;bool tracking=false;Obs currentFrame;Route selected;const GameInfo*gi=nullptr;const Config*c=nullptr;const Obs*obs=
nullptr;vector<Terrain>terrain;array<Vec,32>compass{};array<Past,HIST>history{};array<Player,MAXP>last{};array<int,MAXP>lastSeen{};array<Person,MAXP>people{};array<Learning,MAXP>learned{};array<Fog,
MAXP>fog{};vector<Threat>threats;vector<Rush>rushes;int now=0,lag=0,seat=0,n=0,enemies=0,focus= -1;Vec here,home,previousMove;double nearest=30000;double recovery=1;double pressure=0;vector<float>
strategy;int strategyPhase= -1,strategyTime= -100,strategyDart= -1;vector<i64>kickDisplacement;struct Landing{int x=0,y=0,vx=0,vy=0,first= -1;bool fatal=false;};mutable array<Landing,4096>kickCache{};
mutable int wallSlides=0;double flank=0;int blockedRun=0;array<int,MAXP>contactTime{};array<Vec,MAXP>contactPos{};double dartRadius=0;int phase(int t)const{if(t<c->col_start)return 0;return std::min(
int(terrain.size())-1,1+int((t-c->col_start)/c->col_every));}const Terrain&land(int t)const{return terrain[phase(t)];}bool pit(Vec p,int t)const{return cell_of_point(*c,gi->M(),ir(p.x),ir(p.y),t)==
C_PIT;}bool wall(Vec a,Vec b,int t)const{return wall_between(land(t).map,ir(a.x),ir(a.y),ir(b.x),ir(b.y));}bool pitBehind(Vec victim,Vec direction,int first)const{Vec v=direction.unit(c->kick_v);int
vx=int(ir(v.x)),vy=int(ir(v.y)),x=int(ir(victim.x)),y=int(ir(victim.y));int last=first+int(c->kick_stun)-1;i64 ex=x+(vx<0? -1:1)*kickDisplacement[std::abs(vx)];i64 ey=y+(vy<0? -1:1)*kickDisplacement[
std::abs(vy)];i64 pad=c->body_r+2;const Terrain&z=land(first);if(!z.wallsInBox(cell_index(std::min<i64>(x,ex)-pad),cell_index(std::min<i64>(y,ey)-pad),cell_index(std::max<i64>(x,ex)+pad),cell_index(
std::max<i64>(y,ey)+pad)))return cell_of_point(*c,gi->M(),ex,ey,last)==C_PIT;int tx=int(rdiv(x,40)),ty=int(rdiv(y,40)),ux=int(rdiv(vx,8)),uy=int(rdiv(vy,8));int terrainKey=phase(first)==phase(last)?
phase(first): -1-first;unsigned key=unsigned(tx)*23981u+unsigned(ty)*17077u+unsigned(ux)*1031u+unsigned(uy)*733u+unsigned(terrainKey);Landing&cached=kickCache[(key^(key>>13))%kickCache.size()];if(
cached.first==terrainKey&&cached.x==tx&&cached.y==ty&&cached.vx==ux&&cached.vy==uy)return cached.fatal;if(wallSlides>=70)return cell_of_point(*c,gi->M(),ex,ey,last)==C_PIT&& !wall(victim,vec(ex,ey),
first);++wallSlides;Body b;b.x=x;b.y=y;b.vx=vx;b.vy=vy;b.st=S_STUN;b.timer=int(c->kick_stun);for(int t=first;t<=last;++t)advance(b,{},t);cached={tx,ty,ux,uy,terrainKey,pit(b.point(),last)};return
cached.fatal;}bool kickProtected(const Body&b)const{return b.st==S_STUN||(b.st==S_FREE&&b.timer>0);}void init(const GameInfo&game){gi= &game;c= &gi->cfg;seat=gi->seat;n=gi->n;dartRadius=c->body_r+c->
dart_r;kickDisplacement.resize(c->kick_v+1);for(int initial=0;initial<=c->kick_v;++initial){i64 speed=initial,distance=0;for(int j=0;j<c->kick_stun&&speed;++j){distance+=speed;speed=rdiv(speed*c->
kick_keep,1000);}kickDisplacement[initial]=distance;}for(int i=0;i<32;++i)compass[i]={std::cos(2*PI*i/32),std::sin(2*PI*i/32)};const Map&base=gi->M();terrain.resize(base.nwave+1);Vec sum{};double
total=0;for(int y=0;y<base.ny;++y)for(int x=0;x<base.nx;++x){if(base.wave(x,y)<0&&(base.at(x,y)==C_GRASS||base.at(x,y)==C_FLOOR)){sum=sum+vec(cell_center(x),cell_center(y));total++;}}home=total?sum*(1
/total):vec(base.width()/2,base.height()/2);for(int f=0;f<=base.nwave;++f)makeTerrain(f);if(!referencePolicy&&n==2&&hasNarrowCrossing(base))buildShelterAccess();lastSeen.fill(-1000);contactTime.fill(-
1000);for(int k=0;k<n;++k){last[k].x=gi->spx[k];last[k].y=gi->spy[k];lastSeen[k]=0;}threats.reserve(140);}static bool hasNarrowCrossing(const Map&map){for(bool transpose:{false,true}){const int length
=transpose?map.ny:map.nx;const int width=transpose?map.nx:map.ny;int narrowRun=0;for(int line=length/5;line<length-length/5;++line){int extent=0;int run=0;for(int offset=0;offset<width;++offset){const
int cell=transpose?map.at(offset,line):map.at(line,offset);run=(cell==C_FLOOR||cell==C_GRASS)?run+1:0;extent=std::max(extent,run);}narrowRun=(extent>0&&extent*CELL<=1000)?narrowRun+1:0;if(narrowRun*
CELL>=2500)return true;}}return false;}void buildShelterAccess(){const Terrain&finalLand=terrain.back();const int remaining=int(std::count(finalLand.usable.begin(),finalLand.usable.end(),1));const int
initial=int(std::count(terrain.front().usable.begin(),terrain.front().usable.end(),1));if(!remaining|| !initial)return;shrinkingSpace=1. -sat((remaining/double(initial)-0.12)/0.27);double widest=0;for
(size_t cell=0;cell<finalLand.usable.size();++cell)if(finalLand.usable[cell])widest=std::max(widest,double(finalLand.room[cell]));if(widest<650){shrinkingSpace=0;return;}const double cutoff=std::min(
1375.,0.80*widest);using Node=std::pair<float,int>;for(Terrain&land:terrain){const int cells=int(land.usable.size());land.wideAccess.assign(cells,1e6f);vector<vector<Terrain::Edge>>reverse(cells);std
::priority_queue<Node,vector<Node>,std::greater<Node>>queue;for(int cell=0;cell<cells;++cell){if(!land.usable[cell])continue;for(const auto&edge:land.edges[cell])reverse[edge.to].push_back({cell,edge.
meters});if(finalLand.usable[cell]&&finalLand.room[cell]>=cutoff){land.wideAccess[cell]=0;queue.push({0,cell});}}while(!queue.empty()){const auto[amount,cell]=queue.top();queue.pop();if(amount!=land.
wideAccess[cell])continue;for(const auto&edge:reverse[cell]){const float candidate=amount+edge.meters;if(candidate>=land.wideAccess[edge.to])continue;land.wideAccess[edge.to]=candidate;queue.push({
candidate,edge.to});}}for(int cell=0;cell<cells;++cell)if(land.wideAccess[cell]>40)land.wideAccess[cell]=0.001f*land.core[cell]+1.f;}}double shelterPull()const{return shrinkingSpace*sat((now-c->
col_start+90.)/100.)*(n==2?1. :0.52);}void makeTerrain(int f){Terrain&z=terrain[f];const Map&base=gi->M();int t=f?int(c->col_start+(f-1)*c->col_every):0;z.map=live_map(*c,base,t);int nx=base.nx,ny=
base.ny,N=nx*ny;z.room.resize(N);z.core.assign(N,1e5f);z.wallNear.resize(N);z.wallPrefix.assign((nx+1)*(ny+1),0);for(int y=0;y<ny;++y){int row=0;for(int x=0;x<nx;++x){row+=z.map.at(x,y)==C_WALL;z.
wallPrefix[(y+1)*(nx+1)+x+1]=z.wallPrefix[y*(nx+1)+x+1]+row;}}vector<char>okay(N);using Node=std::pair<float,int>;std::priority_queue<Node,vector<Node>,std::greater<Node>>pq;for(int y=0;y<ny;++y)for(
int x=0;x<nx;++x){int j=y*nx+x;Vec p=vec(cell_center(x),cell_center(y));int near=0;double minSq=3500*3500;for(int dy= -5;dy<=5;++dy)for(int dx= -5;dx<=5;++dx){int cell=z.map.at(x+dx,y+dy);if(cell==
C_WALL&&std::abs(dx)<=2&&std::abs(dy)<=2)near=1;if(cell!=C_PIT&&cell!=C_WALL)continue;double a=std::max(0.0,std::abs(dx)*double(CELL)-CELL*0.5);double b=std::max(0.0,std::abs(dy)*double(CELL)-CELL*0.5
);minSq=std::min(minSq,a*a+b*b);}z.wallNear[j]=char(near);z.room[j]=float(std::sqrt(minSq));int cell=z.map.at(x,y);okay[j]=(cell==C_GRASS||cell==C_FLOOR);if(!okay[j])continue;if(base.wave(x,y)<0){
float priority=float(0.13*(p-home).len()+0.33*std::max(0.0,1300-z.room[j]*1.0));z.core[j]=priority;pq.push({priority,j});}}while(!pq.empty()){auto[value,j]=pq.top();pq.pop();if(value!=z.core[j])
continue;int x=j%nx,y=j/nx;for(int dy= -1;dy<=1;++dy)for(int dx= -1;dx<=1;++dx){if((!dx&& !dy)|| !base.inside(x+dx,y+dy))continue;int k=(y+dy)*nx+x+dx;if(!okay[k])continue;float cost=dx&&dy?707.f:
float(CELL);if(dx&&dy&&(!okay[y*nx+x+dx]|| !okay[(y+dy)*nx+x]))cost+=500;float nv=value+cost+(z.room[k]<300?85:0);if(nv<z.core[k]){z.core[k]=nv;pq.push({nv,k});}}}for(int j=0;j<N;++j){if(z.core[j]>
50000){Vec p=vec(cell_center(j%nx),cell_center(j/nx));z.core[j]=float((p-home).len()+650);}}z.edges.resize(N);z.brush.resize(N);z.usable=okay;for(int y=0;y<ny;++y)for(int x=0;x<nx;++x){int j=y*nx+x;if
(!okay[j])continue;Vec from=vec(cell_center(x),cell_center(y));if(z.map.at(x,y)==C_GRASS){int count=0;for(int dy= -2;dy<=2;++dy)for(int dx= -2;dx<=2;++dx)count+=z.map.at(x+dx,y+dy)==C_GRASS;z.brush[j]
=0.7f+0.3f*count/25.f;}for(int dy= -1;dy<=1;++dy)for(int dx= -1;dx<=1;++dx){if((!dx&& !dy)|| !base.inside(x+dx,y+dy))continue;int q=(y+dy)*nx+x+dx;if(!okay[q])continue;float cost=(dx&&dy?1.4142f:1.f)*
CELL/1000.f;if(dx&&dy&&(!okay[y*nx+x+dx]|| !okay[(y+dy)*nx+x]))cost+=0.28f;if(z.wallNear[q]&&circle_hits_wall(z.map,c->body_r,cell_center(x+dx),cell_center(y+dy)))cost+=0.52f;z.edges[j].push_back({q,
cost});}double jump=c->dash_t*c->dash_v;for(int u=0;u<32;u+=2){Vec end=from+compass[u]*jump;int xx=cell_index(ir(end.x)),yy=cell_index(ir(end.y));if(!base.inside(xx,yy)|| !okay[yy*nx+xx])continue;bool
crosses=false,clear=true;for(int p=1;p<=6;++p){Vec v=from+compass[u]*(jump*p/6);int tx=cell_index(ir(v.x)),ty=cell_index(ir(v.y));crosses|=z.map.at(tx,ty)==C_PIT;if(circle_hits_wall(z.map,c->body_r,ir
(v.x),ir(v.y))){clear=false;break;}}if(clear&&crosses)z.edges[j].push_back({yy*nx+xx,2.45f});}}}void updateStrategy(){int f=phase(now),ds=int(obs->my_dart().st);if(focus>=0&&wall(here,prediction(focus
,0).point(),now))blockedRun=std::min(100,blockedRun+1);else blockedRun=std::max(0,blockedRun-6);flank=sat((blockedRun-24)/40.);if(strategyPhase==f&&strategyDart==ds&&now-strategyTime<7)return;
strategyPhase=f;strategyDart=ds;strategyTime=now;const Terrain&z=terrain[f];int nx=z.map.nx,ny=z.map.ny,N=nx*ny;strategy.assign(N,-100);using Node=std::pair<float,int>;std::priority_queue<Node>pq;bool
hand=ds==D_HAND;double late=sat((now-c->col_start+70)/110.);for(int i=0;i<N;++i){if(!z.usable[i])continue;int x=i%nx,y=i/nx;Vec p=vec(cell_center(x),cell_center(y));double q= -(0.25+0.64*late)*z.core[
i]/1000+0.53*std::min(2.,z.room[i]/1000.);if(shrinkingSpace>0)q-=1.20*shelterPull()*z.wideAccess[i];i64 fall=cell_fall_step(*gi,x,y);if(fall>=0)q-=12*sat((now+48+std::min(22.,(p-here).len()/c->run_v)-
fall)/42.);double closest=100,second=100;for(int k=0;k<n;++k)if(people[k].active&&people[k].enemy){double d=(p-prediction(k,2).point()).len()/1000.;if(d<closest){second=closest;closest=d;}else second=
std::min(second,d);if(people[k].ready<7)q-=(hand?0.75:1.35)*std::max(0.,3.9-d);}if(closest<90){q-=(hand?0.46:0.17)*std::max(0.,closest-5.1);if(closest>c->see_r/1000. +0.15)q+=z.brush[i]*(hand?5.2:2.4)
;}if(focus>=0&&closest<9.1&&flank>0.10){bool blocked=wall(p,prediction(focus,2).point(),now);if(hand&& !blocked)q+=4.9*flank*sat((8.4-closest)/3.0);if(!hand&&blocked&&people[focus].ready<6)q+=2.7*
flank*sat((8.6-closest)/3.0);}q-=0.86*std::max(0.,5.4-second);if(ds==D_GROUND||ds==D_RISE)q-=recovery*0.63*std::min(6.,(pos(obs->my_dart())-p).len()/1000.);strategy[i]=float(q);pq.push({float(q),i});}
while(!pq.empty()){auto[value,i]=pq.top();pq.pop();if(value!=strategy[i])continue;for(auto e:z.edges[i]){float candidate=value-e.meters*0.54f;if(candidate>strategy[e.to]){strategy[e.to]=candidate;pq.
push({candidate,e.to});}}}for(int i=0;i<N;++i)if(!z.usable[i]){float v= -99;for(int dy= -1;dy<=1;++dy)for(int dx= -1;dx<=1;++dx){int x=i%nx+dx,y=i/nx+dy;if(z.map.inside(x,y)&&z.usable[y*nx+x])v=std::
max(v,strategy[y*nx+x]);}strategy[i]=v-0.6f;}}void begin(Body&b,int act,Vec aim,bool hand)const{bool cancel=b.st==S_DASH&&c->dash_slash&&b.timer>c->dash_post&&b.timer<=c->dash_post+c->dash_t&&act==
A_MELEE;if(b.st!=S_FREE&& !cancel&&b.st!=S_RECALL)return;if(act==A_NONE)return;Vec dir=aim.unit(1000);b.ax=ir(dir.x);b.ay=ir(dir.y);if(act==A_DASH){b.st=S_DASH;b.timer=int(c->dash_pre+c->dash_t+c->
dash_post);}else if(act==A_THROW){b.st=S_THROW;b.timer=int(c->throw_pre);}else if(act==A_MELEE){b.st=hand?S_SLASH:S_KICK;b.timer=int(hand?c->slash_pre:c->kick_pre);}else if(act==A_RECALL&&b.st!=
S_RECALL){b.st=S_RECALL;b.timer=int(c->recall_pre);}}bool advance(Body&b,Vec move,int t)const{const Terrain&z=land(t);bool dash=b.st==S_DASH&&b.timer>c->dash_post&&b.timer<=c->dash_post+c->dash_t;bool
airborne=(dash&&b.timer>c->dash_post+1)||(b.st==S_STUN&&b.timer>1);i64 vx,vy;if(dash){vx=rdiv(b.ax*c->dash_v,1000);vy=rdiv(b.ay*c->dash_v,1000);}else if(b.st==S_STUN){vx=b.vx;vy=b.vy;}else{double
speed=b.st==S_FREE?c->run_v:(b.st==S_THROW||b.st==S_THROWN)?c->run_v*c->throw_move/100. :0;Vec target=move*speed;vx=ir(target.x);vy=ir(target.y);i64 dx=vx-b.vx,dy=vy-b.vy;i64 q=dx*dx+dy*dy;if(q>=(c->
acc+1)*(c->acc+1)){i64 l=(i64)std::sqrt(double(q));vx=b.vx+rdiv(dx*c->acc,l);vy=b.vy+rdiv(dy*c->acc,l);}}if(z.wallNear[z.index(b.point())]||z.wallNear[z.index(vec(b.x+vx,b.y+vy))])move_body(z.map,c->
body_r,b.x,b.y,vx,vy);else{b.x+=vx;b.y+=vy;}b.vx=vx;b.vy=vy;if(dash&&b.timer==c->dash_post+1){b.vx=rdiv(vx*c->run_v,c->dash_v);b.vy=rdiv(vy*c->run_v,c->dash_v);}else if(b.st==S_STUN){b.vx=rdiv(vx*c->
kick_keep,1000);b.vy=rdiv(vy*c->kick_keep,1000);}if(b.st!=S_FREE&&b.st!=S_DEAD&& --b.timer<=0){if(b.st==S_THROW){b.st=S_THROWN;b.timer=int(c->throw_post);}else if(b.st==S_SLASH){b.st=S_SLASHED;b.timer
=int(c->slash_post);}else if(b.st==S_KICK){b.st=S_KICKED;b.timer=int(c->kick_post);}else{b.timer=b.st==S_STUN?1:0;b.st=S_FREE;}}else if(b.st==S_FREE&&b.timer>0)--b.timer;return airborne|| !pit(b.point
(),t);}void predictStep(Body&b,Vec intent,int t)const{Body old=b;if(advance(b,intent,t))return;if(old.st==S_FREE||old.st==S_THROW||old.st==S_THROWN){Body bx=old,by=old;bool x=advance(bx,{intent.x,0},t
),y=advance(by,{0,intent.y},t);if(x&&(!y||(bx.point()-old.point()).sq()>(by.point()-old.point()).sq()))b=bx;else if(y)b=by;else{b.x=old.x;b.y=old.y;b.vx=b.vy=0;}}else{b.x=old.x;b.y=old.y;}}Vec selfAt(
int t)const{return t>=now?here:pos(history[std::max(0,t)%HIST].me);}Player hiddenPlayer(int k,int t){Player p=last[k];Vec old=pos(p),myPast=selfAt(t);int age=std::max(0,t-lastSeen[k]);Vec estimate=old
+vel(p)*std::min(4,age);const Terrain&z=land(t);const Map&m=z.map;int N=m.nx*m.ny;Fog&f=fog[k];if(f.entry!=lastSeen[k]||f.phase!=phase(t)){f.entry=lastSeen[k];f.phase=phase(t);f.reach.assign(N,1e7f);
using Node=std::pair<float,int>;std::priority_queue<Node,vector<Node>,std::greater<Node>>pq;double closest=1e20;for(int i=0;i<N;++i)if(m.c[i]==C_GRASS){Vec pt=vec(cell_center(i%m.nx),cell_center(i/m.
nx));closest=std::min(closest,(pt-old).len());}for(int i=0;i<N;++i)if(m.c[i]==C_GRASS){Vec pt=vec(cell_center(i%m.nx),cell_center(i/m.nx));double dist=(pt-old).len();if(dist<=std::max(closest+180.,
double(c->run_v)+CELL*0.72)){f.reach[i]=float(dist);pq.push({float(dist),i});}}while(!pq.empty()){auto[d,i]=pq.top();pq.pop();if(d!=f.reach[i])continue;for(auto edge:z.edges[i])if(m.c[edge.to]==
C_GRASS&&edge.meters<1.35){float nd=d+edge.meters*1000;if(nd<f.reach[edge.to]){f.reach[edge.to]=nd;pq.push({nd,edge.to});}}}}vector<std::pair<Vec,double>>locations;double minD=1e30,bestWeight= -1,
reach=age*c->run_v+CELL*0.82;Vec likely=estimate,danger=estimate;for(int i=0;i<N;++i){if(m.c[i]!=C_GRASS||f.reach[i]>reach)continue;Vec q=vec(cell_center(i%m.nx),cell_center(i/m.nx));double dist=(q-
myPast).len();if(dist<c->see_r-CELL*0.59)continue;double stay=(q-estimate).len(),sigma=410+std::min(35,age)*47.;double w=0.20+0.78*std::exp(-stay/sigma)+0.85*std::exp(-std::abs(dist-4200)/2500)+0.48*
std::exp(-z.core[i]/3300.);w*=0.12+0.88*sat((dist-c->see_r+CELL*0.65)/CELL);if(w>bestWeight){bestWeight=w;likely=q;}if(dist<minD){minD=dist;danger=q;}locations.push_back({q,w});}if(locations.empty()){
double err=1e30;Vec best=estimate;for(int i=0;i<N;++i)if(m.c[i]==C_GRASS){Vec q=vec(cell_center(i%m.nx),cell_center(i/m.nx));double v=(q-estimate).len()+5*std::max(0.,c->see_r-(q-myPast).len());if(v<
err){err=v;best=q;}}locations.push_back({best,1});likely=danger=best;}f.center[0]=likely;f.center[1]=danger;for(int j=2;j<4;++j){double best= -1;for(auto[q,w]:locations){double d=1e30;for(int u=0;u<j;
++u)d=std::min(d,(q-f.center[u]).sq());if(d*w>best){best=d*w;f.center[j]=q;}}}for(int iter=0;iter<3;++iter){array<Vec,4>sums{};f.weight.fill(0);for(auto[q,w]:locations){int idx=0;for(int j=1;j<4;++j)
if((q-f.center[j]).sq()<(q-f.center[idx]).sq())idx=j;sums[idx]=sums[idx]+q*w;f.weight[idx]+=w;}for(int i=0;i<4;++i)if(f.weight[i]){Vec mean=sums[i]*(1/f.weight[i]);double best=1e30;for(auto[q,w]:
locations)if((q-mean).sq()<best){best=(q-mean).sq();f.center[i]=q;}}}double total=0;for(double w:f.weight)total+=w;for(double&w:f.weight)w/=total;int central=0;for(int j=1;j<4;++j)if(f.weight[j]>f.
weight[central])central=j;std::swap(f.center[0],f.center[central]);std::swap(f.weight[0],f.weight[central]);f.spread=0;for(auto[q,w]:locations)f.spread+=(q-f.center[0]).len()*w/total;Vec h=f.center[0]
;p.x=ir(h.x);p.y=ir(h.y);p.vx=p.vy=0;p.st=S_FREE;p.timer=0;p.expose=0;p.cd=0;return p;}Vec priorAim(int policy,int seen,double travel)const{Vec base=selfAt(seen);const Player&self=history[seen%HIST].
me;double lead=policy==0?0:policy==1?double(c->delay):policy==2?double(c->delay+c->throw_pre)+0.5*travel:double(c->delay+c->throw_pre)+travel;Vec v=vel(self);if(policy==4&&seen>=3)v=(base-selfAt(seen-
3))*(1. /3);if(v.len()>c->run_v)v=v.unit(c->run_v);if(self.st==S_DASH||self.st==S_STUN){Body b(self);for(int j=0;j<int(lead+0.5)&&b.st!=S_FREE;++j)predictStep(b,{},seen+j);return b.point();}return
base+v*lead;}Vec modeledAim(Vec origin,int seen,double travel)const{const Past&own=history[seen%HIST];Vec start=pos(own.me),toward=(origin-start).unit();Vec drift=vel(own.me)*(1. /c->run_v);if(drift.
sq()>1)drift=drift.unit();Vec smooth=seen>=4?(start-selfAt(seen-4))*(1. /(4*c->run_v)):drift;if(smooth.sq()>1)smooth=smooth.unit();Vec goal=own.dart.st==D_GROUND?(pos(own.dart)-start).unit():(home-
start).unit();const array<Vec,7>motion={drift,Vec{},smooth,goal,toward,toward.left(),toward.left()*(-1)};const array<double,7>weight={0.22,0.18,0.19,0.13,0.12,0.08,0.08};array<Vec,7>positions{};Vec
mean{};int len=std::clamp(int(std::round(c->delay+c->throw_pre+travel)),3,20);for(int m=0;m<7;++m){Body b(own.me);for(int j=0;j<len;++j){if(b.st==S_FREE&& !motion[m].sq()&& !b.vx&& !b.vy)break;
predictStep(b,motion[m],seen+j);}positions[m]=b.point();mean=mean+b.point()*weight[m];}double best= -1;Vec result=mean;for(int m= -1;m<7;++m){Vec target=m<0?mean:positions[m];Vec axis=(target-origin).
unit();double score=0;for(int i=0;i<7;++i){double error=std::abs((positions[i]-origin).dot(axis.left()));score+=weight[i]*sat((dartRadius+325-error)/(dartRadius+180));}if(score>best){best=score;result
=target;}}return result;}void learnAim(int k,int r,const Player&p){int when=r-int(c->throw_pre-p.timer);Learning&l=learned[k];if(p.st!=S_THROW||when<0||l.lastShot==when)return;l.lastShot=when;int seen
=std::max(0,when-int(c->delay));Vec origin=pos(p),dir=vec(p.ax,p.ay).unit(),personal=selfAt(seen);if((personal-origin).dot(dir)<0||(personal-origin).len()>c->range+2200)return;double travel=(personal-
origin).len()/(0.81*c->dart_v);array<double,6>errors{};for(int j=0;j<5;++j)errors[j]=std::abs((priorAim(j,seen,travel)-origin).dot(dir.left()));errors[5]=std::abs((modeledAim(origin,seen,travel)-
origin).dot(dir.left()));if(*std::min_element(errors.begin(),errors.end())>1450)return;++l.shots;for(int j=0;j<6;++j){double likelihood=std::exp(-errors[j]/600);l.aimSkill[j]=0.65*l.aimSkill[j]+0.35*
likelihood;}}void trackPeople(){const int r=now-lag;enemies=0;nearest=1e9;focus= -1;double minCost=1e30;for(int k=0;k<n;++k){Person&e=people[k];e.active=k!=seat&&obs->p[k].alive;e.enemy= !is_mate(*gi,
k)&&k!=seat;if(!e.active)continue;if(obs->p[k].vis){e.observed=obs->p[k];last[k]=e.observed;lastSeen[k]=r;}else e.observed=hiddenPlayer(k,r);e.confidence=obs->p[k].vis?1:0.93/(1+fog[k].spread/3600);e.
hand=obs->d[k].st==D_HAND&&e.observed.st!=S_THROW;e.ready=e.hand? -lag:100;if(obs->d[k].st==D_GROUND){double need=(pos(e.observed)-pos(obs->d[k])).len()-c->pick_r;e.ready=int(std::ceil(std::max(0.,
need)/c->run_v))-lag;if(need>3600)e.ready=100;}Player&p=e.observed;Learning&learning=learned[k];if(obs->p[k].vis)learnAim(k,r,p);if(obs->p[k].vis&&(p.st==S_SLASH||p.st==S_SLASHED)&&r-learning.
lastParry>c->slash_post+c->slash_pre){const Dart&ours=history[r%HIST].dart;if(dart_flying(ours.st)&&(pos(ours)-pos(p)).len()<c->slash_reach+2*c->dart_v){++learning.parries;learning.lastParry=r;}}Vec
target=here;for(int j=0;j<n;++j)if(j!=seat&&j!=k&&gi->team[j]!=gi->team[k]&&obs->p[j].alive&&obs->p[j].vis&&(pos(obs->p[j])-pos(p)).sq()<(target-pos(p)).sq())target=pos(obs->p[j]);Vec v=vel(p);Vec
carry=v*(1.0/c->run_v);if(carry.sq()>1)carry=carry.unit();if((p.st==S_THROW||p.st==S_THROWN)&&v.sq()>100)carry=v.unit();if(p.st==S_DASH)carry=vec(p.ax,p.ay).unit();Vec chase=(target-pos(p)).unit(),
side=chase.left();Vec item=chase;if(obs->d[k].st==D_GROUND)item=(pos(obs->d[k])-pos(p)).unit();bool still=v.sq()<1600;Vec smooth=carry;if(r>=4&&learning.record[(r-4)%HIST].time==r-4){smooth=(pos(p)-
learning.record[(r-4)%HIST].location)*(1. /(4*c->run_v));if(smooth.sq()>1)smooth=smooth.unit();}Vec radial=(home-pos(p)).unit();array<Vec,MODES>dir={carry,Vec{},chase,side,side*(-1),chase*(-1),item,(
carry+chase*0.6).unit(),smooth,radial,chase};array<double,MODES>w={0.24,0.12,0.10,0.055,0.055,0.045,0.045,0.07,0.16,0.07,0.04};if(still){w[0]=0.15;w[1]=0.24;}if(obs->d[k].st==D_GROUND){w[6]+=0.24;w[0]
*=0.75;w[2]*=0.5;}const int times[3]={4,8,13};int context=p.st==S_DASH||p.st==S_STUN?4:e.hand?((here-pos(p)).len()>7700?0:1):obs->d[k].st==D_GROUND?3:2;Forecast&forecast=learning.record[r%HIST];if(obs
->p[k].vis&&forecast.time!=r){for(int u=0;u<3;++u){if(r<times[u])continue;const Forecast&old=learning.record[(r-times[u])%HIST];if(old.time!=r-times[u])continue;for(int m=0;m<MODES;++m){double score=
std::exp(-(old.point[m][u]-pos(p)).len()/(380+times[u]*46));double&q=learning.success[old.context][m];q+=0.04*(score-q);}}forecast.time=r;forecast.context=context;forecast.location=pos(p);}for(int m=0
;m<MODES;++m)w[m]*=std::exp(4.8*learning.success[context][m]);if(!obs->p[k].vis){array<double,4>group{};for(int m=0;m<MODES;++m)group[m%4]+=w[m];for(int m=0;m<MODES;++m)w[m]*=fog[k].weight[m%4]/group[
m%4];}double sum=0;for(double a:w)sum+=a;for(int m=0;m<MODES;++m){Model&model=e.model[m];model.w=w[m]/sum;Body b(p);if(!obs->p[k].vis){Vec q=fog[k].center[m%4];b.x=ir(q.x);b.y=ir(q.y);}model.history[0
]=b;for(int j=0;j<lag+FUTURE;++j){if(j==lag)model.b[0]=b;Vec intent=dir[m];if(m!=0&&m!=1&&j<2&& !still)intent=carry;if(m==6&&obs->d[k].st==D_GROUND)intent=(pos(obs->d[k])-b.point()).unit();if(m==10&&
!j&&p.st==S_FREE&& !p.cd&&(target-pos(p)).len()<6300)begin(b,A_DASH,(e.hand?chase:item),e.hand);if((m==10||m==2)&&p.st==S_DASH&&b.st==S_DASH&&b.timer<=c->dash_post+c->dash_t-1&&b.timer>c->dash_post&&(
b.point()+b.speed()-target).len()<c->slash_reach)begin(b,A_MELEE,chase,e.hand);predictStep(b,intent,r+j);if(obs->p[k].vis)for(int u=0;u<3;++u)if(j+1==times[u])forecast.point[m][u]=b.point();if(j<lag)
model.history[j+1]=b;if(j>=lag)model.b[j-lag+1]=b;}}e.dist=(e.model[0].b[0].point()-here).len();e.occupied=(target-here).sq()>500*500?sat((e.dist-(pos(p)-target).len()+350)/3500.):0;if(e.enemy){
enemies++;nearest=std::min(nearest,e.dist);double cost=e.dist+1000*(1-e.confidence)+(wall(here,e.model[0].b[0].point(),now)?1300:0);if(cost<minCost){minCost=cost;focus=k;}}}}const Body&prediction(int
k,int dt,int m=0)const{return dt<0?people[k].model[m].history[std::max(0,lag+dt)]:people[k].model[m].b[std::min(FUTURE,dt)];}void alignCurrentFrame(const Game&exact,const Action*orders){currentFrame=
*obs;Game accepted=exact;accepted.hist.reset();for(int other=0;other<n;++other)if(other!=seat&&accepted.p[other].alive)accepted.start_action(other,orders[other]);obs= &currentFrame;lag=0;focus= -1;
enemies=0;nearest=1e9;double minimum=1e30;for(int other=0;other<n;++other){if(other==seat)continue;const Player&body=accepted.p[other];const Dart&weapon=accepted.d[other];currentFrame.p[other]=body;
currentFrame.d[other]=weapon;Person&person=people[other];person.active=body.alive;if(!person.active)continue;person.enemy= !is_mate(*gi,other);person.observed=body;person.confidence=1;person.hand=
weapon.st==D_HAND&&body.st!=S_THROW;person.ready=person.hand?0:100;if(weapon.st==D_GROUND){const double distance=(pos(weapon)-pos(body)).len()-c->pick_r;if(distance<3600)person.ready=int(std::ceil(std
::max(0.,distance)/c->run_v));}Vec destination=here;for(int rival=0;rival<n;++rival)if(rival!=seat&&rival!=other&&accepted.p[rival].alive){const Vec alt=pos(accepted.p[rival]);if((alt-pos(body)).sq()<
(destination-pos(body)).sq())destination=alt;}person.dist=(pos(body)-here).len();person.occupied=(destination-here).sq()>500*500?sat((person.dist-(destination-pos(body)).len()+350)/3500.):0.;Vec move=
vec(orders[other].mx,orders[other].my)*0.001;if(move.sq()>1)move=move.unit();Vec chase=(destination-pos(body)).unit();Vec side=chase.left();Vec pickup=weapon.st==D_GROUND?(pos(weapon)-pos(body)).unit(
):chase;Vec smooth=(move+vel(body)*(1. /c->run_v)).unit();array<Vec,MODES>intents={move,Vec{},chase,side,side*(-1),chase*(-1),pickup,(move+chase*0.60).unit(),smooth,(home-pos(body)).unit(),chase};
array<double,MODES>weights={0.31,0.16,0.11,0.063,0.063,0.059,0.055,0.052,0.074,0.032,0.024};if(weapon.st==D_GROUND)weights[6]+=0.18;double sum=0;for(double weight:weights)sum+=weight;for(int mode=0;
mode<MODES;++mode){Model&model=person.model[mode];Body cursor(body);model.b[0]=model.history[0]=cursor;model.w=weights[mode]/sum;for(int offset=0;offset<FUTURE;++offset){Vec intent=offset?intents[mode
]:move;if(offset&&mode==6&&weapon.st==D_GROUND)intent=(pos(weapon)-cursor.point()).unit();if(mode==10&&offset==1&& !body.cd&&person.dist<5800&&cursor.st==S_FREE)begin(cursor,A_DASH,pickup,person.hand)
;if(mode!=0&&mode!=1&&cursor.st==S_DASH&&cursor.timer<=c->dash_post+c->dash_t-1&&cursor.timer>c->dash_post&&(cursor.point()+cursor.speed()-destination).len()<c->slash_reach+200)begin(cursor,A_MELEE,
destination-cursor.point(),person.hand);predictStep(cursor,intent,now+offset);model.b[offset+1]=cursor;}}if(!person.enemy)continue;++enemies;nearest=std::min(nearest,person.dist);const double cost=
person.dist+(wall(here,pos(body),now)?1300:0);if(cost<minimum){minimum=cost;focus=other;}}}void contactObservation(){if(now<=0)return;const Past&prev=history[(now-1)%HIST];const Action&a=prev.action;
Body solo(prev.me);if(solo.st==S_RECALL&&(a.mx||a.my||(a.act!=A_RECALL&&a.act!=A_NONE))){solo.st=S_FREE;solo.timer=0;}if(a.act)begin(solo,int(a.act),vec(a.ax,a.ay),prev.dart.st==D_HAND);Vec motion=vec
(a.mx,a.my)*0.001;if(motion.sq()>1)motion=motion.unit();advance(solo,motion,now-1);Vec push=here-solo.point();double len=push.len();if(len>12&&len<c->body_r+36&& !circle_hits_wall(land(now-1).map,c->
body_r+34,ir(here.x),ir(here.y))){Vec other=here-push.unit(2*c->body_r);int owner= -1;double first=1e30,second=1e30;for(int k=0;k<n;++k)if(people[k].active){double nearestModel=1e30;for(const Model&m:
people[k].model)nearestModel=std::min(nearestModel,(m.b[0].point()-other).sq());if(nearestModel<first){second=first;first=nearestModel;owner=k;}else second=std::min(second,nearestModel);}if(owner>=0&&
first<3450*3450&&(second>2400*2400||first<0.18*second)){contactTime[owner]=now;contactPos[owner]=other;}}for(int k=0;k<n;++k){Person&e=people[k];int age=now-contactTime[k];if(!e.active||age>=lag)
continue;for(Model&m:e.model){Body base=age?m.history[lag-age]:m.b[0];base.x=ir(contactPos[k].x);base.y=ir(contactPos[k].y);for(int j= -age;j<FUTURE;++j){Body&current=j<0?m.history[lag+j]:m.b[j];const
Body&next=j+1<0?m.history[lag+j+1]:m.b[j+1];Vec intent=next.speed()*(1. /c->run_v);if(intent.sq()>1)intent=intent.unit();current=base;predictStep(base,intent,now+j);}m.b[FUTURE]=base;}e.dist=(e.model[
0].b[0].point()-here).len();e.confidence=1;if(e.enemy&&(focus<0||e.dist<nearest+300)){nearest=e.dist;focus=k;}}}Line fly(Dart&d,Vec owner,Vec oldOwner,int t)const{if(!dart_flying(d.st))return{};i64
speed=dart_step_len(*c,d);i64 x=d.x,y=d.y,st=d.st;Vec a=pos(d);bool caught=false;if(st==D_OUT){speed=imin(speed,d.left);d.left-=speed;x+=rdiv(d.vx*speed,1000);y+=rdiv(d.vy*speed,1000);}else if(speed){
i64 dx=ir(owner.x)-x,dy=ir(owner.y)-y;i64 len=(i64)std::sqrt(double(dx*dx+dy*dy));if(len<=speed){x=ir(owner.x);y=ir(owner.y);caught=true;}else{x+=rdiv(dx*speed,len);y+=rdiv(dy*speed,len);}}i64 hx,hy;
bool hitWall=(st!=D_CALL|| !c->recall_wall)&&seg_wall(land(t).map,d.x,d.y,x,y,hx,hy);if(hitWall){x=hx;y=hy;}d.x=x;d.y=y;d.age++;Vec end=pos(d);if(hitWall)d.st=D_GROUND;else if(st==D_OUT&&d.left<=0){d.
st=D_BACK;d.age=0;d.vx=d.vy=0;}else if(st!=D_OUT&&(caught||segmentSq(a-oldOwner,end-owner)<=c->catch_r*c->catch_r))d.st=D_HAND;return{a,end,true};}void knownDart(int k,int model,double weight){Dart d=
obs->d[k];const Player&p=obs->p[k];if(!dart_flying(d.st)&&p.st!=S_THROW&&p.st!=S_RECALL)return;Threat h;h.known=true;h.weight=weight;h.owner=k;h.returning=d.st==D_BACK||d.st==D_CALL||d.st==D_RISE;bool
any=false;for(int j= -lag;j<HORIZON;++j){Vec a,b;if(people[k].active){a=prediction(k,j,model).point();b=prediction(k,j+1,model).point();}else a=b=pos(p);if(j+lag+1==p.timer&&p.st==S_THROW&&d.st==
D_HAND){d.st=D_OUT;d.left=c->range;d.age=0;d.x=ir(b.x);d.y=ir(b.y);d.vx=p.ax;d.vy=p.ay;continue;}if(j+lag+1==p.timer&&p.st==S_RECALL&&d.st==D_RISE){d.st=D_CALL;d.age=0;}Line s=fly(d,b,a,now+j);if(s.on
&&d.st==D_HAND)people[k].ready=std::min(people[k].ready,j+1);if(j>=0&&s.on){h.s[j]=s;any=true;}if(j<0&&s.on){const auto&old=history[(now+j)%HIST];const auto&next=history[(now+j+1)%HIST];if(old.me.st==
S_SLASH&&old.me.timer==1&&c->block){Vec delta=s.a-pos(next.me);if(delta.len()<=c->slash_reach&&delta.dot(vec(old.me.ax,old.me.ay))>=c->block_cos*delta.len()&& !wall(pos(next.me),s.a,now+j))return;}if(
dart_flying(old.dart.st)&&next.dart.st==D_GROUND&&(pos(next.dart)-s.b).len()<c->dart_v+2*c->dart_r){int pickup=int(std::ceil(std::max(0.,(b-pos(next.dart)).len()-c->pick_r-350)/c->run_v));people[k].
ready=std::min(people[k].ready,j+1+pickup);return;}}}if(any)threats.push_back(h);}bool hiddenFrom(int k,int t)const{const Player&p=history[std::clamp(t,0,now)%HIST].me;if(p.expose||dart_flying(history
[std::clamp(t,0,now)%HIST].dart.st))return false;return cell_of_point(*c,gi->M(),p.x,p.y,t)==C_GRASS&&(pos(p)-prediction(k,std::clamp(t-now,-lag,FUTURE)).point()).len()>c->see_r;}void imagined(int k){
const Person&e=people[k];if(e.ready>=HORIZON-3|| !e.enemy||e.dist>c->range+3800)return;int start=std::max(e.ready,tracking?1: -lag);if(e.observed.st!=S_FREE)start=std::max(start,int(e.observed.timer)-
lag);if(start>=HORIZON-3)return;double interest=1;for(int q=0;q<n;++q)if(q!=k&&q!=seat&&people[q].active&&gi->team[q]!=gi->team[k]){double dist=(prediction(q,0).point()-prediction(k,0).point()).len();
if(dist<e.dist-700)interest=std::min(interest,0.48);}const int shots[4]={start,start+2,start+5,start+9};const array<double,6>prior={0.19,0.12,0.14,0.15,0.12,0.28};array<double,6>weights{};double total
=0;for(int a=0;a<6;++a){weights[a]=prior[a]*std::exp(5.5*learned[k].aimSkill[a]);total+=weights[a];}for(int u=0;u<4;++u)for(int m=0;m<(obs->p[k].vis?1:n>4?2:4);++m){double place=obs->p[k].vis?1:fog[k]
.weight[m];if(place<0.055)continue;int at=shots[u],seen=std::clamp(now+at-int(c->delay),0,now);if(at+c->throw_pre>=HORIZON)continue;Vec origin=prediction(k,at,m).point();Vec self=selfAt(seen);double
distance=(self-origin).len();if(distance>c->range+2400)continue;bool hidden=hiddenFrom(k,seen);array<Vec,6>dirs{};array<double,6>mass{};int count=0;for(int a=0;a<6;++a){Vec target=a==5&&n<=4&&(m==0||
place>0.25)?modeledAim(origin,seen,distance/(0.81*c->dart_v)):priorAim(std::min(a,4),seen,distance/(0.81*c->dart_v));Vec dir=(target-origin).unit();int i=0;while(i<count&&dirs[i].dot(dir)<0.9987)++i;
if(i==count)dirs[count++]=dir;mass[i]+=weights[a]/total;}for(int a=0;a<count;++a){Vec dir=dirs[a]*1000;Vec release=origin+prediction(k,at,m).speed()*(0.40*c->throw_pre);Dart d;d.st=D_OUT;d.x=ir(
release.x);d.y=ir(release.y);d.vx=ir(dir.x);d.vy=ir(dir.y);d.left=c->range;Threat h;h.owner=k;h.signal=at+int(c->delay)+1;h.weight=interest*place*(hidden?0.14:1.0)*(u==0?0.34:u==1?0.26:u==2?0.23:0.17)
*mass[a];bool any=false;for(int j=at+int(c->throw_pre);j<HORIZON&&d.st==D_OUT;++j){Line line=fly(d,origin,origin,now+j);double possible=c->run_v*(j+1)+c->dash_t*(c->dash_v-c->run_v)+dartRadius+600;if(
j>=0&&segmentSq(line.a-here,line.b-here)<possible*possible){h.s[j]=line;any=true;}}if(any)threats.push_back(h);}}}void crossfire(int k){const Person&shooter=people[k];if(n!=4|| !shooter.active||
shooter.ready>=6||shooter.occupied<0.15)return;int first=std::max(tracking?1: -lag,shooter.ready);if(shooter.observed.st!=S_FREE)first=std::max(first,int(shooter.observed.timer)-lag);for(int q=0;q<n;
++q)if(q!=k&&q!=seat&&people[q].active&&gi->team[q]!=gi->team[k]){for(int at:{first,first+3,first+6}){if(at+c->throw_pre>=HORIZON)continue;Vec origin=prediction(k,at).point(),target=prediction(q,at+3)
.point();Vec v=target-origin;if(v.len()>c->range+1300||(here-origin).dot(v)<0||std::abs((here-origin).dot(v.unit().left()))>3400)continue;Vec dir=v.unit(1000);Dart d;d.st=D_OUT;d.x=ir(origin.x);d.y=ir
(origin.y);d.vx=ir(dir.x);d.vy=ir(dir.y);d.left=c->range;Threat h;h.owner=k;h.signal=at+int(c->delay)+1;h.weight=0.18*shooter.occupied;bool any=false;for(int j=at+int(c->throw_pre);j<HORIZON&&d.st==
D_OUT;++j){Line s=fly(d,origin,origin,now+j);if(j>=0){h.s[j]=s;any=true;}}if(any)threats.push_back(h);}}}void prepareRush(int k){const Person&e=people[k];if(!e.active|| !e.enemy||e.dist>7600)return;
const Player&p=e.observed;int pre=int(c->dash_pre),travel=int(c->dash_t);int total=int(c->dash_pre+c->dash_t+c->dash_post);bool known=p.st==S_DASH;for(int seed=0;seed<(known?1:3);++seed){int at=known?
-lag-(total-int(p.timer)):std::max(tracking?1: -lag,-lag+int(p.cd)+seed*4);if(!known&&p.st!=S_FREE)at=std::max(at,int(p.timer)-lag);if(at+pre+3>=HORIZON)continue;int seen=std::clamp(now+at-int(c->
delay),0,now);Vec origin=known?pos(p):prediction(k,at).point();if(known){int moved=std::clamp(total-int(p.timer)-pre,0,travel);origin=origin-vec(p.ax,p.ay)*(double(moved)*c->dash_v/1000);}if(!known&&(
origin-selfAt(seen)).len()>5700)continue;for(int m=0;m<(known?1:2);++m){Vec d=known?vec(p.ax,p.ay).unit():(selfAt(seen)+vel(history[seen%HIST].me)*(m?5. :0.)-origin).unit();for(int move=1;move<travel;
++move){int hit=at+pre+move+int(c->slash_pre)-1;if(hit<0||hit>=HORIZON)continue;Vec point=origin+d*((move+1)*c->dash_v);if(pit(point,now+hit)||wall(origin,point,now+hit))continue;int sight=std::clamp(
now+hit-int(c->slash_pre)-int(c->delay)+1,0,now);Vec aim=(selfAt(sight)-point).unit();double w=known?1.0:(m?0.38:0.62)*(seed?0.32:0.36);if(!known&&hiddenFrom(k,seen))w*=0.28;rushes.push_back({point,
aim,d,w,k,hit});}}}}array<double,FUTURE+1>flight{};struct Shot{Vec dir;double quality=0;int target= -1;};void prepareEvasion(int k){Person&e=people[k];int react=std::min(FUTURE-1,int(c->delay)+1);for(
int m=0;m<MODES;++m){Vec side=(e.model[m].b[react].point()-here).unit().left();for(int option=0;option<4;++option){Body b=e.model[m].b[react];if(b.st==S_RECALL){b.st=S_FREE;b.timer=0;}Evasion&ev=e.
evade[m][option];Vec move=option%2?side:side*(-1);ev.point[react]=b.point();bool canDash=option>=2&&e.observed.cd<=lag+react;for(int j=react;j<FUTURE;++j){if(canDash&&b.st==S_FREE){begin(b,A_DASH,move
,e.hand);canDash=false;}predictStep(b,move,now+j);ev.point[j+1]=b.point();}}}}double testAim(int k,Vec origin,Vec aim,double cutoff)const{const Person&e=people[k];double sum=0;int begin=int(c->
throw_pre);const int react=int(c->delay)+1;for(int m=0;m<MODES;++m){const Model&model=e.model[m];double natural=0,early=0,parry=0;array<double,4>evasive{};auto contact=[&](Vec a,Vec b){double d2=
segmentSq(a,b);if(d2>(dartRadius+180)*(dartRadius+180))return 0.;return sat((dartRadius+180-std::sqrt(d2))/340);};for(int j=begin;j<FUTURE;++j){double a=flight[j],b=std::min(cutoff,flight[j+1]);if(a>
cutoff||b<a||a>=c->range)break;Vec from=origin+aim*a,to=origin+aim*b;const Body&p=model.b[j];double cover=contact(from-p.point(),to-model.b[j+1].point());natural=std::max(natural,cover);if(j<react)
early=std::max(early,cover);else{for(int u=0;u<4;++u){const auto&ep=e.evade[m][u].point;evasive[u]=std::max(evasive[u],contact(from-ep[j],to-ep[j+1]));}int canStart=j+1-int(c->slash_pre);if(c->block&&
canStart>=react&&e.ready<=canStart&&model.b[canStart].st==S_FREE){Vec base=model.b[canStart].point();double sep=(from-base).len();if(sep<=c->slash_reach+200){double chance=sat((c->slash_reach+200-sep)
/420);parry=std::max(parry,chance);}}}}double average=0,least=1;for(double q:evasive){average+=q*0.25;least=std::min(q,least);}double distracted=e.occupied*0.19;double late=((0.44+distracted)*natural+
(0.29-0.4*distracted)*average+(0.27-0.6*distracted)*least)*(1-(0.58-0.18*e.occupied)*parry);sum+=model.w*(e.enemy?std::max(early,late):std::max(natural,average));}return sum;}Shot aimShot(Vec origin)
const{Shot result;for(int k=0;k<n;++k){const Person&e=people[k];if(!e.active|| !e.enemy||e.dist>c->range+3500||e.confidence<0.17)continue;array<Vec,30>dirs{};int count=0;auto add=[&](Vec v){v=v.unit()
;if(v.sq()<0.5)return;for(int i=0;i<count;++i)if(dirs[i].dot(v)>0.99985)return;if(count<(int)dirs.size())dirs[count++]=v;};Vec average{};for(int m=0;m<MODES;++m){const Model&model=e.model[m];double
error=1e30;Vec best;for(int j=int(c->throw_pre)+1;j<=FUTURE&&flight[j-1]<c->range;++j){Vec delta=model.b[j].point()-origin;double dd=std::abs(flight[j]-delta.len());if(dd<error){error=dd;best=delta;}}
add(best);average=average+best.unit()*model.w;}add(average);add(e.model[0].b[0].point()-origin);add(average+average.left()*0.085);add(average-average.left()*0.085);for(int m:{0,1,8})for(int u=0;u<2;++
u){Vec at{};double err=1e30;for(int j=int(c->delay)+2;j<=FUTURE&&flight[j-1]<c->range;++j){Vec d=e.evade[m][u].point[j]-origin;double delta=std::abs(d.len()-flight[j]);if(delta<err){err=delta;at=d;}}
add(at);}for(int i=0;i<count;++i){Vec aim=dirs[i],end=origin+aim*double(c->range);i64 hx,hy;double cutoff=c->range;if(seg_wall(land(now).map,ir(origin.x),ir(origin.y),ir(end.x),ir(end.y),hx,hy))cutoff
=std::min(cutoff,(vec(hx,hy)-origin).len());if(cutoff<100)continue;double v=testAim(k,origin,aim,cutoff)*e.confidence;for(int q=0;q<n;++q){if(q==k|| !people[q].active||people[q].dist>c->range+2200)
continue;Vec rel=prediction(q,0).point()-origin;double along=rel.dot(aim);if(along< -600||along>cutoff+2000||std::abs(rel.dot(aim.left()))>3400)continue;v+=testAim(q,origin,aim,cutoff)*(people[q].
enemy?0.30: -1.8)*people[q].confidence;}if(cutoff<c->range-10&&cutoff>c->pick_r+200)v-=0.042;if(v>result.quality)result={aim,v,k};}}return result;}double positionValue(Vec q,int dt,bool picked=false)
const{const Terrain&z=land(now+dt);double room=z.sample(z.room,q)/1000;double center=z.sample(z.core,q)/1000;double late=sat((now-c->col_start+75)/110.);double v= -(0.72+0.92*late)*center+0.9*std::min
(1.7,room);if(shrinkingSpace>0)v-=(1.55+0.45*late)*shelterPull()*z.sample(z.wideAccess,q);v+=(1.0+2.4*flank)*terrain[strategyPhase].sample(strategy,q);if(room<0.38)v-=1.65*(0.38-room);int cell=
cell_of_point(*c,gi->M(),ir(q.x),ir(q.y),now+dt);int wave=gi->M().wave(cell_index(ir(q.x)),cell_index(ir(q.y)));i64 fall=wave_fall_step(*c,wave);if(fall>=0)v-=17*sat(1-(fall-now-dt)/36.);bool armed=
obs->my_dart().st==D_HAND||picked;double near=100,second=100,distFocus=0;for(int k=0;k<n;++k){if(!people[k].active)continue;Vec en=prediction(k,dt).point();double dist=(q-en).len()/1000.;if(!people[k]
.enemy){v-=1.5*std::max(0.,1.8-dist);continue;}if(dist<near){second=near;near=dist;}else second=std::min(second,dist);if(k==focus)distFocus=dist;if(people[k].ready<=dt+1)v-=(armed?1.55:2.65)*std::max(
0.,(armed?2.55:4.65)-dist);if(n==2&&armed&&k==focus&&obs->d[k].st==D_GROUND&&dist<8.0){Vec item=pos(obs->d[k]);double enemyWalk=(en-item).len()/1000.;double myWalk=(q-item).len()/1000.;double open= !
wall(q,item,now+dt)&& !wall(q,en,now+dt)?1. :0.35;double guard=sat((enemyWalk-1.2)/2.6)*sat((7. -enemyWalk)/2.);v+=2.3*open*guard*sat((enemyWalk+0.6-myWalk)/2.2);}if(people[k].ready>dt-1&&dist<5.15){
Vec dir=q-en;double danger=pitBehind(q,dir,now+dt);double nearKick=sat((5.15-dist)/2.9);double cost=n==2?3.1+7.3*late:2.4+5.8*late;v-=cost*danger*nearKick;if(!armed&&dist<4.6)v+=(1.7+2.3*late)*
pitBehind(en,dir*(-1),now+dt)*nearKick;}}if(focus>=0){double range=people[focus].ready<dt+3?4.0:2.6-1.2*pressure;if(armed)v-=(enemies>1?0.67+0.95*pressure:1.38+2.35*pressure)*std::max(0.,distFocus-
range);if(!armed&&obs->my_dart().st!=D_GROUND&&obs->my_dart().st!=D_RISE)v-=0.38*std::max(0.,distFocus-6.0);}if(enemies>1)v-=1.55*std::max(0.,5.8-second);if(cell==C_GRASS&&near>c->see_r/1000.){v+=
armed?1.7:0.55;if(obs->me().expose<=dt&&armed)v+=0.8;}const Dart&d=obs->my_dart();if(!picked&&(d.st==D_GROUND||d.st==D_RISE)){double dist=(pos(d)-q).len()/1000.;v-=recovery*1.42*std::min(6.0,std::max(
0.,dist-c->pick_r/1000.));}return v;}struct Path{array<Vec,HORIZON+1>p{};array<int,HORIZON+1>st{};double terrainCost=0;int pickup=99;};Path routePath(const Route&r)const{Path path;Body b(obs->me());
bool hand=obs->my_dart().st==D_HAND;if(b.st==S_RECALL&&r.action!=A_RECALL&&(r.move.sq()>0||r.action)){b.st=S_FREE;b.timer=0;}begin(b,r.action,r.aim,hand);Vec move=r.move;path.p[0]=here;path.st[0]=b.st
;for(int j=0;j<HORIZON;++j){if(r.turn==j)move=r.after;if(r.follow==j)begin(b,A_MELEE,{1,0},hand);Body old=b;if(!advance(b,move,now+j)){bool locked=(old.st!=S_FREE&&old.st!=S_THROW&&old.st!=S_THROWN);
if(j==0||locked)path.terrainCost=std::max(path.terrainCost,280.0-4*j);else path.terrainCost=std::max(path.terrainCost,std::max(0.,(6.0-j)*0.73));b=old;move={};if(!advance(b,move,now+j)){b.x=old.x;b.y=
old.y;b.vx=b.vy=0;}}path.p[j+1]=b.point();path.st[j+1]=b.st;if(obs->my_dart().st==D_GROUND&&path.pickup>j&&(b.point()-pos(obs->my_dart())).sq()<=c->pick_r*c->pick_r)path.pickup=j;}return path;}double
meleeValue(const Path&p,Vec aim,int hit,bool armed)const{if(hit<1||hit>HORIZON)return 0;Vec self=p.p[hit];double result=0;for(int k=0;k<n;++k){const Person&e=people[k];if(!e.active||e.dist>7500)
continue;double score=0;for(int m=0;m<MODES;++m){const Body&b=e.model[m].b[hit];Vec delta=b.point()-self;double d=delta.len();double reach=armed?c->slash_reach:c->kick_reach;if(d>reach+270||(!armed&&
kickProtected(e.model[m].b[hit-1])))continue;if(d>c->body_r&&delta.dot(aim)<d*(armed?c->slash_cos:c->kick_cos)/1000.)continue;if(wall(self,b.point(),now+hit-1))continue;double late=sat((now-c->
col_start+10)/90.);double strength=armed?32.0+13.0*pressure:12.2+5.0*late;if(!armed){strength+=(15+6*late)*pitBehind(b.point(),delta,now+hit);if(b.st==S_DASH||b.st==S_RECALL||b.st==S_SLASHED||b.st==
S_KICKED)strength+=2.2;}score+=strength*sat((reach+220-d)/440)*e.model[m].w;}result+=score*(e.enemy?e.confidence: -1.8);}return result;}Vec meleeAim(const Path&p,int hit)const{if(focus<0)return{1,0};
Vec sum{};double best= -1;for(int k=0;k<n;++k)if(people[k].active&&people[k].enemy){Vec v{};double w=0;for(const Model&m:people[k].model){Vec d=m.b[hit].point()-p.p[hit];double factor=m.w*sat((c->
slash_reach+750-d.len())/800);v=v+d.unit()*factor;w+=factor;}w*=people[k].confidence;if(w>best){best=w;sum=v;}}Vec aim=sum.unit();return aim.sq()>0.5?aim:(prediction(focus,0).point()-here).unit();}
double evaluate(Route r,const Shot&shot)const{Path path=routePath(r);double value= -path.terrainCost;value+=0.20*positionValue(path.p[3],3,path.pickup<3)+0.40*positionValue(path.p[7],7,path.pickup<7)+
0.40*positionValue(path.p[HORIZON],HORIZON,path.pickup<HORIZON);bool armed=obs->my_dart().st==D_HAND;if(path.pickup<99&&r.action!=A_RECALL)value+=4.3-0.19*path.pickup;bool strike=r.action==A_MELEE||r.
follow>=0;bool slash=strike&&armed;int hit=(armed?int(c->slash_pre):int(c->kick_pre))+std::max(0,r.follow);Vec strikeAim=r.follow>=0?meleeAim(path,hit):r.aim;if(r.parry>=0)strikeAim=(threats[r.parry].
s[hit-1].a-path.p[hit]).unit();double melee=0;if(strike){melee=meleeValue(path,strikeAim,hit,armed);double discount=1/(1+0.085*std::max(0,r.follow));value+=discount*melee-(armed?4.1:3.7);}if(r.action
==A_THROW){double need=n==2?0.29:enemies>1?0.235:0.27;if(shot.target>=0){const Person&target=people[shot.target];if(target.ready>4)need-=n==2?0.083:0.065;else need+=0.20*sat((target.dist-3700)/2200);
if(target.hand&&learned[shot.target].parries)need+=0.13*sat((target.dist-3400)/1750.);need-=0.075*target.occupied;if(target.observed.st!=S_STUN)need+=0.12*sat((now-c->col_start)/90.);if(shot.target==
focus&&target.observed.st!=S_STUN)need+=0.15*pressure*sat((target.dist-2100)/1900);}value+=24*(shot.quality-(n==2?1.32:1.28)*need);}if(r.action==A_DASH){value-=1.85-1.1*pressure;if(focus>=0&&people[
focus].ready<7&&nearest<7900&& !hiddenFrom(focus,now))value-=4.8;}if(r.action==A_RECALL){double dist=(pos(obs->my_dart())-here).len()/1000.;value+=std::min(6.4,1.2+0.85*dist)+1.6*(1-recovery);if(obs->
me().st==S_RECALL)value+=(c->recall_pre-obs->me().timer)*0.55;if(focus>=0&&people[focus].hand&&nearest<6500&& !wall(here,prediction(focus,0).point(),now))value-=1.5;}array<Line,HORIZON>own{};{Dart d=
obs->my_dart();int start=0;if(r.action==A_THROW||obs->me().st==S_THROW){start=int(r.action==A_THROW?c->throw_pre:obs->me().timer);d.x=ir(path.p[start].x);d.y=ir(path.p[start].y);d.st=D_OUT;d.left=c->
range;d.age=0;Vec aim=r.action==A_THROW?r.aim:vec(obs->me().ax,obs->me().ay)*0.001;d.vx=ir(aim.x*1000);d.vy=ir(aim.y*1000);}else if(r.action==A_RECALL){start=int((obs->me().st==S_RECALL?obs->me().
timer:c->recall_pre)-1);d.st=D_CALL;d.age=0;}array<double,MAXP>returnHit{};for(int j=start;j<HORIZON&&dart_flying(d.st);++j){bool back=d.st==D_BACK||d.st==D_CALL;own[j]=fly(d,path.p[j+1],path.p[j],now
+j);if(back){for(int k=0;k<n;++k)if(people[k].active){double hitProb=0;for(int m:{0,1,2,3,4}){const Model&model=people[k].model[m];double d2=segmentSq(own[j].a-model.b[j].point(),own[j].b-model.b[j+1]
.point());if(d2<(dartRadius+320)*(dartRadius+320))hitProb+=model.w*sat((dartRadius+320-std::sqrt(d2))/460);}returnHit[k]=std::max(returnHit[k],hitProb/(1+0.04*j));}if(d.st==D_HAND)value+=1.4*(1-j/
double(HORIZON));}}for(int k=0;k<n;++k)value+=returnHit[k]*(people[k].enemy?12.0: -24.0);}array<array<double,HORIZON+1>,MAXP>defeated{};array<double,MAXP>interrupted{};if(strike||dart_flying(obs->
my_dart().st)||r.action==A_THROW||r.action==A_RECALL){for(int k=0;k<n;++k){const Person&e=people[k];if(!e.active|| !e.enemy||e.dist>c->range+2100)continue;for(const Model&m:e.model){double prev=0;for(
int j=0;j<HORIZON;++j){double chance=0;if(own[j].on){double d2=segmentSq(own[j].a-m.b[j].point(),own[j].b-m.b[j+1].point());if(d2<(dartRadius+110)*(dartRadius+110)){double react=(j<=c->delay||m.b[j].
st==S_STUN)?0.92:0.55;chance=react*sat((dartRadius+110-std::sqrt(d2))/270);}}if(slash&&j+1==hit){Vec d=m.b[hit].point()-path.p[hit];double len=d.len();if(len<c->slash_reach+170&&(len<c->body_r||d.dot(
strikeAim)>=len*c->slash_cos/1000.)&& !wall(path.p[hit],m.b[hit].point(),now+j))chance=std::max(chance,0.98*sat((c->slash_reach+170-len)/320));}if(strike&& !armed&&j+1==hit&& !kickProtected(m.b[j])){
Vec d=m.b[hit].point()-path.p[hit];double len=d.len();if(len<c->kick_reach+170&&(len<c->body_r||d.dot(strikeAim)>=len*c->kick_cos/1000.)&& !wall(path.p[hit],m.b[hit].point(),now+j))interrupted[k]+=m.w
*sat((c->kick_reach+170-len)/320);}prev=std::max(prev,chance);defeated[k][j+1]+=m.w*prev;}}}}double speculative=0;array<double,MAXP>maxKnown{},meanKnown{},blockReward{};for(const Threat&h:threats){
double worst=0;for(int j=0;j<HORIZON;++j){const Line&line=h.s[j];if(!line.on)continue;if(slash&&j+1==hit&&c->block){Vec delta=line.a-path.p[j+1];double d=delta.len();if(d<=c->slash_reach&&delta.dot(
strikeAim)>=d*c->block_cos/1000. && !wall(line.a,path.p[j+1],now+j)){if(h.known){double retrieve=people[h.owner].active?(prediction(h.owner,j).point()-line.a).len():0.;double reward=(9.5+8.9*sat((
retrieve-900)/3500))/(1+0.095*std::max(0,r.follow));blockReward[h.owner]+=reward*h.weight;}break;}}bool clash=c->clash&&own[j].on&&(own[j].a-line.a).sq()>4*c->dart_r*c->dart_r&&segmentSq(own[j].a-line
.a,own[j].b-line.b)<=4*c->dart_r*c->dart_r;double d2=segmentSq(line.a-path.p[j],line.b-path.p[j+1]);if(clash){if((line.a-path.p[j]).len()>dartRadius+c->dart_v*0.72)break;}double pad=h.known?(h.
returning?620:300):430;if(d2<(dartRadius+pad)*(dartRadius+pad)){double d=std::sqrt(d2);double risk;if(h.known){risk=d<=dartRadius?1+0.30*sat((dartRadius-d)/350):0.65*sat((dartRadius+pad-d)/pad);risk*=
118. /(1+0.15*j);}else{int freeTicks=0;for(int u=std::max(0,h.signal);u<=j;++u)if(path.st[u]==S_FREE||path.st[u]==S_RECALL)++freeTicks;double reaction=freeTicks<=1?1. :freeTicks==2?0.85:freeTicks==3?
0.54:0.31;risk=(enemies>1?48. :46.)*reaction*sat((dartRadius+pad-d)/(pad+250))/(1+0.055*j);}if(enemies==1)risk*=1-0.92*defeated[h.owner][j];else if(!h.known)risk*=1-0.8*defeated[h.owner][std::clamp(h.
signal-int(c->delay)-1,0,HORIZON)];if(!h.known&&h.signal-c->delay-1>=hit)risk*=1-0.96*interrupted[h.owner];worst=std::max(worst,risk);}if(clash)break;}if(h.known){maxKnown[h.owner]=std::max(maxKnown[h
.owner],worst);meanKnown[h.owner]+=h.weight*worst;}else speculative+=h.weight*worst;}for(int k=0;k<n;++k)value+=blockReward[k]-0.48*maxKnown[k]-0.52*meanKnown[k];value-=speculative;array<double,MAXP>
rushRisk{};for(const Rush&x:rushes){Vec d=path.p[x.time+1]-x.center;if(d.sq()>(c->slash_reach+450)*(c->slash_reach+450))continue;double len=d.len();double cone=x.aim.dot(d)/std::max(1.,len);double
aimFactor=0.35+0.65*sat((cone+0.15)/0.65);double risk=sat((c->slash_reach+420-len)/830)*aimFactor/(1+0.09*x.time);bool blade=people[x.owner].ready<=x.time;if(!blade){bool lethal=pitBehind(path.p[x.
time+1],d,now+x.time+1);risk*=lethal?1.65:people[x.owner].ready<x.time+c->kick_stun?1.05:0.55;}risk*=1-0.9*defeated[x.owner][x.time];if(x.time>=hit)risk*=1-0.94*interrupted[x.owner];if(!blade&&(r.
action==A_RECALL||path.st[x.time]==S_RECALL))risk*=1.55;if(slash&&hit<=x.time+1&&hit>=x.time-2){int ahead=x.time+1-hit;double slide=ahead==0?0:ahead==1?c->dash_v-2*c->acc:ahead==2?2*c->dash_v-3*c->acc
:3*c->dash_v-3*c->acc;Vec counter=x.center-x.heading*std::max(0.,slide)-path.p[hit];double l=counter.len();if(counter.dot(strikeAim)>=l*c->slash_cos/1000. &&l<c->slash_reach)risk*=blade&&ahead==0?0.58
:0.13;}rushRisk[x.owner]=std::max(rushRisk[x.owner],risk*x.weight);}for(int k=0;k<n;++k)value-=rushRisk[k]*25.;for(int k=0;k<n;++k){const Person&e=people[k];if(!e.active|| !e.enemy||e.dist>8000)
continue;if(tracking&&(e.observed.st==S_SLASH||e.observed.st==S_KICK)){const bool cut=e.observed.st==S_SLASH;const int frame=int(e.observed.timer);if(frame>=1&&frame<=HORIZON){const double reach=cut?c
->slash_reach:c->kick_reach;const double cosine=(cut?c->slash_cos:c->kick_cos)/1000.;const Vec direction=vec(e.observed.ax,e.observed.ay)*0.001;const Vec opponent=prediction(k,frame).point();const Vec
delta=path.p[frame]-opponent;const double distance=delta.len();if(distance<reach+235&&(distance<c->body_r||direction.dot(delta)>=distance*(cosine-0.04))&& !wall(path.p[frame],opponent,now+frame-1)){
const double loss=cut?145. :pitBehind(path.p[frame],delta,now+frame)?112. :41.;value-=loss*sat((reach+235-distance)/350)*(1-0.96*defeated[k][frame-1]);}}}double risk=0;for(int m:{0,1,2}){const Model&
model=e.model[m];double worst=0;for(int j=1;j<=HORIZON;++j){const Body&opponent=model.b[j];if(opponent.st==S_STUN||opponent.st==S_SLASHED||opponent.st==S_KICKED)continue;bool blade=e.ready<=j-int(c->
slash_pre);Vec d=path.p[j]-opponent.point();double d2=d.sq();double reach=c->slash_reach;if(d2>(reach+550)*(reach+550))continue;if(wall(path.p[j],opponent.point(),now+j-1))continue;double strength=
blade?29. :10.;if(!blade){if(pitBehind(path.p[j],d,now+j))strength=31.;else if(e.ready<j+c->kick_stun)strength=22.;}double danger=sat((reach+550-std::sqrt(d2))/720)*strength/(1+0.09*j);if(strike&&j>=
hit){Vec target=model.b[hit].point()-path.p[hit];double l=target.len();if(l<reach+150&&strikeAim.dot(target)>=0.48*l){danger*=1-0.86*sat((reach+150-l)/340);}}if(r.action==A_THROW&&j>=c->throw_pre+1){
bool connected=false;for(int i=int(c->throw_pre);i<j;++i)if(own[i].on&&segmentSq(own[i].a-model.b[i].point(),own[i].b-model.b[i+1].point())<dartRadius*dartRadius){connected=true;break;}if(connected)
danger*=0.22;}danger*=1-0.90*defeated[k][j-1];if(j>hit)danger*=1-0.95*interrupted[k];worst=std::max(worst,danger);}risk+=(m==0?0.46:m==1?0.25:0.29)*worst;}value-=risk*e.confidence;}if(focus>=0&&people
[focus].ready<4&&nearest<7300&& !hiddenFrom(focus,now)){Vec radial=(prediction(focus,0).point()-here).unit();value+=2.2*std::abs((path.p[4]-here).dot(radial.left()))/1000;}if(r.move.sq()>0)value+=0.08
*r.move.dot(previousMove);if(r.turn>=0)value-=0.14;return value;}Action decide(const Obs&o,const Game*exact=nullptr,const Action*orders=nullptr){wallSlides=0;obs= &o;now=int(o.t);lag=std::min(now,int(
c->delay));seat=o.seat;tracking=exact!=nullptr;selected=Route{};here=pos(o.me());history[now%HIST].me=o.me();history[now%HIST].dart=o.my_dart();Action result;if(!o.me().alive)return result;const auto
started=std::chrono::steady_clock::now();const i64 cpuStart=thread_cpu_100ns();trackPeople();if(tracking)alignCurrentFrame(*exact,orders);else contactObservation();threats.clear();rushes.clear();for(
int k=0;k<n;++k)if(k!=seat){bool multi=people[k].active&&(obs->d[k].st==D_BACK||obs->d[k].st==D_CALL||obs->d[k].st==D_RISE||(obs->d[k].st==D_OUT&&obs->d[k].left<4000));if(multi){knownDart(k,0,0.37);
knownDart(k,1,0.20);knownDart(k,2,0.16);knownDart(k,3,0.095);knownDart(k,4,0.095);knownDart(k,5,0.08);}else knownDart(k,0,1);if(people[k].active){imagined(k);prepareRush(k);crossfire(k);}}recovery=1;
if(o.my_dart().st==D_GROUND||o.my_dart().st==D_RISE){Vec item=pos(o.my_dart());double myDist=(item-here).len();recovery=1-0.64*sat((myDist-1900)/3200);for(int k=0;k<n;++k)if(people[k].active&&people[k
].enemy&&people[k].ready<7){double enDist=(item-prediction(k,1).point()).len();if(enDist<myDist+500&&enDist<3300)recovery*=0.45;}if(pit(item,now+3))recovery*=0.62;}updateStrategy();pressure=0;if(focus
>=0&&o.my_dart().st==D_HAND){const Person&target=people[focus];pressure=sat((target.ready-3)/9.)*target.confidence;for(int k=0;k<n;++k)if(k!=focus&&people[k].active&&people[k].enemy&&people[k].ready<7
&&people[k].dist<5900)pressure*=0.39;}bool armed=o.my_dart().st==D_HAND;bool free=o.me().st==S_FREE||o.me().st==S_RECALL;bool cancel=c->dash_slash&&o.me().st==S_DASH&&o.me().timer>c->dash_post&&o.me()
.timer<=c->dash_t+c->dash_post;bool canMove=free||o.me().st==S_THROW||o.me().st==S_THROWN;if(!canMove&& !cancel){history[now%HIST].action=result;return result;}Route best;Shot shot;if(armed&&free&&
focus>=0&&nearest<c->range+3500){flight[0]=0;for(int j=0;j<FUTURE;++j){i64 speed=j<c->throw_pre?0:imax(c->dart_vmin,c->dart_v-(j-c->throw_pre)*c->dart_dec);flight[j+1]=std::min(double(c->range),flight
[j]+speed);}for(int k=0;k<n;++k)if(people[k].active&&people[k].dist<c->range+3500)prepareEvasion(k);shot=aimShot(here+vel(o.me())*(c->throw_move*0.01*c->throw_pre));}array<Route,5>beam{};int evaluated
=0;bool budgetSpent=false;auto consider=[&](Vec move,int action=A_NONE,Vec aim=Vec{},int follow= -1,int parry= -1,int turn= -1,Vec after=Vec{}){if(budgetSpent)return;if(++evaluated%8==0&&cpuStart>=0){
const i64 clock=thread_cpu_100ns();i64 used=clock-cpuStart;if((sharedClock>=0&&clock-sharedClock>75000)||(used>=62000&&std::chrono::steady_clock::now()-started>=std::chrono::milliseconds(5))){
budgetSpent=true;return;}}Route r{move,aim,action};r.follow=follow;r.parry=parry;r.turn=turn;r.after=after;r.value=evaluate(r,shot);if(r.value>best.value)best=r;if(turn<0&&follow<0&&(action==A_NONE||
action==A_THROW)){for(int j=0;j<(int)beam.size();++j){if(beam[j].value>=r.value)continue;for(int u=int(beam.size())-1;u>j;--u)beam[u]=beam[u-1];beam[j]=r;break;}}};vector<Vec>dirs;dirs.reserve(40);
dirs.push_back({});int stride=n>4?4:2;for(int i=0;i<32;i+=stride)dirs.push_back(compass[i]);if(focus>=0){Vec toward=(prediction(focus,2).point()-here).unit();dirs.push_back(toward);dirs.push_back(
toward.left());dirs.push_back(toward.left()*(-1));if(pressure>0.2){dirs.push_back((prediction(focus,6,8).point()-here).unit());dirs.push_back((prediction(focus,7,2).point()-here).unit());}}dirs.
push_back((home-here).unit());if(o.my_dart().st==D_GROUND)dirs.push_back((pos(o.my_dart())-here).unit());if(!referencePolicy&&(free||cancel)&&(nearest<5000|| !threats.empty())){Route strike{{},{1,0},
A_MELEE};Path path=routePath(strike);int hit=int(armed?c->slash_pre:c->kick_pre);if(focus>=0){consider({},A_MELEE,meleeAim(path,hit));for(int enemy=0;enemy<n;++enemy){if(!people[enemy].active|| !
people[enemy].enemy)continue;Vec target=prediction(enemy,hit).point()-path.p[hit];if(target.sq()<2050*2050)consider({},A_MELEE,target.unit());}}if(armed&&c->block&&hit>=1&&hit<=HORIZON)for(const
Threat&threat:threats){if(!threat.known|| !threat.s[hit-1].on)continue;Vec toDart=threat.s[hit-1].a-path.p[hit];if(toDart.sq()<(c->slash_reach+160)*(c->slash_reach+160)){consider({},A_MELEE,toDart.
unit());for(double offset:{-0.23,0.23})consider({},A_MELEE,(toDart.unit()+toDart.unit().left()*offset).unit());}}}if(canMove&&n<=4&&(flank>0.18||(now>=c->col_start&&land(now).wallNear[land(now).index(
here)]&&land(now).room[land(now).index(here)]<600))){for(int j=0;j<32;j+=4){Vec d=compass[j]*0.52;consider(d);if(shot.target>=0)consider(d,A_THROW,shot.dir);}}for(size_t i=0;i<dirs.size();++i){Vec d=
dirs[i];if(canMove|| !i||(cancel&&i%2==0))consider(d);if(free&&focus>=0&&nearest<(armed?4700:3200)&&n<=4&&i){for(int delay:{2,4,6}){Vec at=here+d*(c->run_v*delay);int impact=delay+int(armed?c->
slash_pre:c->kick_pre);if((at-prediction(focus,impact).point()).sq()<2200*2200)consider(d,A_NONE,{},delay);}}if(armed&&free&&c->block){int slot= -1,frame= -1;double priority= -1;for(int u=0;u<(int)
threats.size();++u){const Threat&h=threats[u];if(!h.known||h.weight<0.30)continue;for(int wait=1;wait<=6;++wait){int j=wait+int(c->slash_pre)-1;if(j>=HORIZON|| !h.s[j].on)continue;Vec intercept=here+d
*(wait*c->run_v);double dist=(h.s[j].a-intercept).len();if(dist>c->slash_reach+120||dist<dartRadius-260)continue;double score=1.0-std::abs(dist-0.78*c->slash_reach)/c->slash_reach-0.06*wait;if(score>
priority){priority=score;slot=u;frame=wait;}}}if(slot>=0)consider(d,A_NONE,{},frame,slot);}if(shot.target>=0&&(i<=1||n<=4||i%2==0))consider(d,A_THROW,shot.dir);if(free&& !o.me().cd&&i){consider(d,
A_DASH,d);if(c->dash_slash&&focus>=0&&nearest<6600&&(armed||people[focus].ready>2||now>=c->col_start)){for(int moved=1;moved<c->dash_t;++moved){int follow=int(c->dash_pre)+moved;Vec expected=here+d*((
moved+1)*c->dash_v);if((prediction(focus,follow).point()-expected).sq()<2700*2700)consider(d,A_DASH,d,follow);}}}}if(referencePolicy&&(free||cancel)&&(nearest<5000|| !threats.empty())){Route r{{},{1,0
},A_MELEE};Path p=routePath(r);int hit=int(armed?c->slash_pre:c->kick_pre);if(focus>=0)consider({},A_MELEE,meleeAim(p,hit));if(armed&&c->block&&hit>=1&&hit<=HORIZON)for(const Threat&h:threats)if(h.
known&&h.s[hit-1].on)consider({},A_MELEE,(h.s[hit-1].a-p.p[hit]).unit());}if(cancel&&focus>=0&&nearest<6600){int remaining=int(o.me().timer-c->dash_post);for(int delay=1;delay<remaining;++delay)
consider({},A_NONE,{},delay);}if(!budgetSpent&&canMove&&n<=4&&nearest<9400){auto shortlist=beam;for(const Route&r:shortlist)if(r.value> -1e15&&r.value>best.value-18){for(int u=0;u<32;u+=4)consider(r.
move,r.action,r.aim,-1,-1,4,compass[u]);}}if(free&&c->recall&&(o.my_dart().st==D_GROUND||o.my_dart().st==D_RISE)){consider({},A_RECALL);if(o.me().st==S_RECALL&&o.me().timer<HORIZON-2)for(int i=0;i<32;
i+=4)consider(compass[i],A_RECALL);}if(best.action==A_THROW&& !budgetSpent){Vec release=routePath(best).p[c->throw_pre];Shot corrected=aimShot(release);if(corrected.target>=0)best.aim=corrected.dir;}
if(best.action!=A_RECALL){result.mx=ir(best.move.x*1000);result.my=ir(best.move.y*1000);}selected=best;result.ax=ir(best.aim.x*1000);result.ay=ir(best.aim.y*1000);result.act=best.action;previousMove=
best.move;history[now%HIST].action=result;return result;}};bool samePlayer(const Player&observed,const Player&predicted){if(observed.vis!=predicted.vis||observed.alive!=predicted.alive||observed.kills
!=predicted.kills)return false;if(!observed.vis)return true;return observed.x==predicted.x&&observed.y==predicted.y&&observed.vx==predicted.vx&&observed.vy==predicted.vy&&observed.st==predicted.st&&
observed.timer==predicted.timer&&observed.ax==predicted.ax&&observed.ay==predicted.ay&&observed.face==predicted.face&&observed.cd==predicted.cd&&observed.expose==predicted.expose;}bool sameDart(const
Dart&observed,const Dart&predicted){return observed.st==predicted.st&&observed.x==predicted.x&&observed.y==predicted.y&&observed.vx==predicted.vx&&observed.vy==predicted.vy&&observed.age==predicted.
age&&observed.left==predicted.left;}struct DuelPolicy{virtual Action decide(const Obs&observation)=0;virtual std::unique_ptr<DuelPolicy>clone()const=0;virtual~DuelPolicy()=default;};template<class
Strategy>struct PublicStrategy final:DuelPolicy{Strategy bot;explicit PublicStrategy(const GameInfo&game){if constexpr(std::is_same_v<Strategy,Bot>)bot.referencePolicy=true;call_init(bot,game,0);}
Action decide(const Obs&observation)override{return bot.decide(observation);}std::unique_ptr<DuelPolicy>clone()const override{return std::make_unique<PublicStrategy>(*this);}};constexpr int
POLICY_COUNT=8;std::unique_ptr<DuelPolicy>makePolicy(int index,const GameInfo&game){switch(index){case 0:return std::make_unique<PublicStrategy<Bot>>(game);case 1:return std::make_unique<
PublicStrategy<policy_fable::Bot>>(game);case 2:return std::make_unique<PublicStrategy<policy_opus::Bot>>(game);case 3:return std::make_unique<PublicStrategy<policy_sol::Bot>>(game);case 4:return std
::make_unique<PublicStrategy<policy_glm::Bot>>(game);case 5:return std::make_unique<PublicStrategy<policy_deepseek::Bot>>(game);case 6:return std::make_unique<PublicStrategy<policy_kimi::Bot>>(game);
case 7:return std::make_unique<PublicStrategy<policy_mimo::Bot>>(game);default:return nullptr;}}struct Mirror{Game world;GameInfo rivalInfo;std::unique_ptr<DuelPolicy>replica;array<Action,MAX_DELAY+1>
primer{};int seat=0,rival=1,confirmations=0;int primed= -1;Action next;bool trusted()const{return replica&&confirmations>=7;}void init(const GameInfo&game,int index){seat=game.seat;rival=1-seat;
rivalInfo=game;rivalInfo.seat=rival;const GameInfo*previous=current_info();current_info()= &rivalInfo;replica=makePolicy(index,rivalInfo);const double startDistance=(vec(game.spx[seat],game.spy[seat])
-vec(game.spx[rival],game.spy[rival])).len();const Config&cfg=game.cfg;const i64 ticks=cfg.delay+1;const i64 bodyTravel=imax(cfg.run_v*ticks,cfg.dash_v*imax(0,ticks-cfg.dash_pre));const i64 dartTravel
=cfg.dart_v*imax(0,ticks-cfg.throw_pre);Game preview(cfg,game.map,false);const int prefix=startDistance>2*(bodyTravel+dartTravel+cfg.body_r+cfg.dart_r)?int(cfg.delay):0;for(int tick=0;tick<=prefix;++
tick){primer[tick]=replica->decide(preview.observe(rival));primed=tick;if(tick==prefix)break;Action orders[MAXP]{};orders[rival]=primer[tick];preview.step(orders);}current_info()=previous;world=Game(
game.cfg,game.map,false);}void validate(const Obs&observation){if(!replica)return;Obs expected=world.observe(seat);if(world.t!=observation.t|| !samePlayer(observation.me(),expected.me())|| !sameDart(
observation.my_dart(),expected.my_dart())|| !samePlayer(observation.p[rival],expected.p[rival])|| !sameDart(observation.d[rival],expected.d[rival])){replica.reset();return;}if(observation.t>world.cf.
delay&&observation.p[rival].vis)++confirmations;}void forecast(){if(world.t<=primed){next=primer[world.t];return;}const GameInfo*previous=current_info();current_info()= &rivalInfo;next=replica->decide
(world.observe(rival));current_info()=previous;}void advance(const Action&action){if(!replica)return;Action orders[MAXP]{};orders[seat]=action;orders[rival]=next;world.step(orders);}};struct
GroupMirror{static constexpr int BOOT_CAPACITY=MAX_DELAY*2+48;struct Trial{std::unique_ptr<DuelPolicy>replica;array<Action,BOOT_CAPACITY>orders{};array<Player,BOOT_CAPACITY>people{};array<Dart,
BOOT_CAPACITY>weapons{};int made=0;int checked=0;};struct Slot{GameInfo info;array<Trial,POLICY_COUNT>trials;int selected= -1;};array<Slot,MAXP>slots;array<Obs,BOOT_CAPACITY>observations{};array<
Action,BOOT_CAPACITY>history{};array<Action,MAXP>next{};Game world;int lag=0,seat=0,settled=0;bool possible=false,aligned=false,ready=false;void init(const GameInfo&game){if(game.n!=4)return;seat=game
.seat;lag=int(game.cfg.delay);const auto clockStart=thread_cpu_100ns();const GameInfo*previous=current_info();possible=true;world=Game(game.cfg,game.map,false);for(int other=0;other<game.n;++other){if
(other==seat)continue;Slot&slot=slots[other];slot.info=game;slot.info.seat=other;current_info()= &slot.info;for(int index=0;index<POLICY_COUNT;++index){if(clockStart>=0&&thread_cpu_100ns()-clockStart>
6300000){current_info()=previous;possible=false;return;}Trial&trial=slot.trials[index];trial.replica=makePolicy(index,slot.info);Game preview(game.cfg,game.map,false);trial.people[0]=preview.p[other];
trial.weapons[0]=preview.d[other];for(int tick=0;tick<=lag;++tick){trial.orders[tick]=trial.replica->decide(preview.observe(other));Action orders[MAXP]{};orders[other]=trial.orders[tick];preview.step(
orders);trial.people[tick+1]=preview.p[other];trial.weapons[tick+1]=preview.d[other];trial.made=tick+1;}}}current_info()=previous;}void stop(){possible=false;ready=false;for(Slot&slot:slots)for(Trial&
trial:slot.trials)trial.replica.reset();}bool verifies(const Obs&obs,bool selfOnly)const{const Obs expected=world.observe(seat);for(int other=0;other<obs.n;++other){if(selfOnly&&other!=seat)continue;
if(!samePlayer(obs.p[other],expected.p[other])|| !sameDart(obs.d[other],expected.d[other]))return false;}return true;}bool visible(const Player&observer,const Player&subject,const Dart&dart,int turn)
const{if(!subject.alive||subject.expose||dart_flying(dart.st)||dart.st==D_RISE)return true;if(cell_of_point(world.cf,world.M(),subject.x,subject.y,turn)!=C_GRASS)return true;const i64 dx=observer.x-
subject.x;const i64 dy=observer.y-subject.y;return dx*dx+dy*dy<=world.cf.see_r*world.cf.see_r;}bool agrees(int other,const Trial&trial,int turn)const{const Obs&delayed=observations[turn+lag];const
Player&seen=delayed.p[other];const Player&candidate=trial.people[turn];const Dart&weapon=trial.weapons[turn];if(seen.vis)return samePlayer(seen,candidate)&&sameDart(delayed.d[other],weapon);if(seen.
alive!=candidate.alive||seen.kills!=candidate.kills||delayed.d[other].st!=weapon.st)return false;return!visible(observations[turn].me(),candidate,weapon,turn);}void extend(int other,Slot&slot,Trial&
trial){const int turn=trial.made;const int old=std::max(0,turn-lag);Obs estimate=observations[turn];estimate.seat=other;estimate.p[other]=trial.people[turn];estimate.d[other]=trial.weapons[turn];const
Player viewer=trial.people[old];for(int subject=0;subject<world.n;++subject)if(subject!=other){Player body=subject==seat?observations[old].me():observations[turn].p[subject];Dart weapon=subject==seat?
observations[old].my_dart():observations[turn].d[subject];bool known=body.vis;if(!known){const Trial*representative=nullptr;bool separated=false;for(const Trial&rival:slots[subject].trials)if(rival.
replica&&rival.made>=old){if(!representative)representative= &rival;else if((pos(rival.people[old])-pos(representative->people[old])).sq()>125*125)separated=true;}if(representative&& !separated){body=
representative->people[old];if(weapon.st==D_HAND)weapon=representative->weapons[old];known=true;}}if(!known|| !visible(viewer,body,weapon,old)){Player masked;masked.vis=0;masked.alive=body.alive;
masked.kills=body.kills;masked.team=world.p[subject].team;body=masked;if(weapon.st==D_HAND){weapon=Dart{};}}body.msg=0;estimate.p[subject]=body;estimate.d[subject]=weapon;}const GameInfo*previous=
current_info();current_info()= &slot.info;trial.orders[turn]=trial.replica->decide(estimate);current_info()=previous;Game solo=world;solo.hist.reset();solo.t=turn;solo.p[other]=trial.people[turn];solo
.d[other]=trial.weapons[turn];for(int subject=0;subject<solo.n;++subject)if(subject!=other){solo.p[subject].unknown=1;solo.d[subject].st=D_GONE;}array<Action,MAXP>orders{};orders[other]=trial.orders[
turn];solo.step(orders.data());trial.people[++trial.made]=solo.p[other];trial.weapons[trial.made]=solo.d[other];}bool compute(array<Action,MAXP> &orders,i64 clock){for(int other=0;other<world.n;++
other){if(other==seat|| !world.p[other].alive)continue;if(clock>=0&&thread_cpu_100ns()-clock>45000)return false;Slot&slot=slots[other];Trial&trial=slot.trials[slot.selected];if(world.t<trial.made)
orders[other]=trial.orders[world.t];else{const GameInfo*previous=current_info();current_info()= &slot.info;orders[other]=trial.replica->decide(world.observe(other));current_info()=previous;}}return
true;}void observe(const Obs&obs,i64 clock){if(!possible)return;if(obs.t<(int)observations.size())observations[obs.t]=obs;if(!aligned){if(obs.t<=lag)return;const int delayed=int(obs.t)-lag;if(obs.t>=
std::min(BOOT_CAPACITY-3,lag+34)){stop();return;}bool allUnique=true;for(int other=0;other<obs.n;++other){if(other==seat)continue;Slot&slot=slots[other];int count=0;for(const Trial&trial:slot.trials)
if(trial.replica)++count;const bool ambiguous=count>1;count=0;for(int index=0;index<POLICY_COUNT;++index){Trial&trial=slot.trials[index];if(!trial.replica)continue;while(ambiguous&&trial.made<delayed
&&(!obs.p[other].vis?trial.made+2<delayed:true)&&(clock<0||thread_cpu_100ns()-clock<32500))extend(other,slot,trial);const int available=std::min(delayed,trial.made);for(int time=trial.checked+1;time<=
available;++time){if(!agrees(other,trial,time)){trial.replica.reset();break;}trial.checked=time;}if(!trial.replica)continue;++count;slot.selected=index;}if(!count){stop();return;}if(count!=1)allUnique
=false;}if(!allUnique)return;aligned=true;settled=int(obs.t);}while(world.t<obs.t){if(world.t>=(int)history.size()|| !verifies(observations[world.t],false)){stop();return;}array<Action,MAXP>orders{};
if(clock>=0&&thread_cpu_100ns()-clock>37000)return;if(!compute(orders,clock)){stop();return;}orders[seat]=history[world.t];world.step(orders.data());if(world.over){stop();return;}}if(!verifies(obs,
false)|| !compute(next,clock)){stop();return;}ready=obs.t>=std::max(lag+5,settled+2);}void advance(const Obs&obs,const Action&action){if(!possible)return;if(obs.t<(int)history.size())history[obs.t]=
action;if(aligned&&world.t==obs.t){next[seat]=action;world.step(next.data());if(world.over)ready=false;}}};struct TacticalPlay{Action opening;int follow= -1;double score=0;int turn= -1;Vec after;};
struct Projection{struct Step{array<Player,MAXP>people{};array<Dart,MAXP>weapons{};array<Action,MAXP>actions{};bool matches(const Game&game,int other)const{return samePlayer(game.p[other],people[other
])&&sameDart(game.d[other],weapons[other]);}};array<Step,4>frames;int count=1;void compute(const Game&state,int seat,const Action&base,const array<Action,MAXP> &next,const array<const DuelPolicy*,MAXP
> &rivals,const array<const GameInfo*,MAXP> &infos,i64 clock){if(clock>=0&&thread_cpu_100ns()-clock>44000)return;const Vec here=pos(state.p[seat]);bool relevant=false;for(int other=0;other<state.n;++
other)if(other!=seat){if(state.p[other].alive&&(pos(state.p[other])-here).sq()<6150*6150)relevant=true;if(dart_flying(state.d[other].st)&&(pos(state.d[other])-here).sq()<5750*5750)relevant=true;}const
Player&self=state.p[seat];if(!relevant||(self.st!=S_FREE&&self.st!=S_RECALL&&self.st!=S_THROW&&self.st!=S_THROWN&&self.st!=S_DASH))return;Game world=state;world.hist=std::make_shared<std::vector<Game
::Snap>>(*state.hist);array<std::unique_ptr<DuelPolicy>,MAXP>copies;frames[0].actions=next;frames[0].actions[seat]=base;const int horizon=std::min<int>(state.cf.delay,state.n==2?3:2);for(int tick=1;
tick<=horizon;++tick){world.step(frames[tick-1].actions.data());if(world.over)return;Step&frame=frames[tick];frame.actions[seat].mx=base.mx;frame.actions[seat].my=base.my;for(int other=0;other<state.n
;++other){if(other==seat|| !world.p[other].alive)continue;if(!rivals[other]||(clock>=0&&thread_cpu_100ns()-clock>51500))return;if(!copies[other])copies[other]=rivals[other]->clone();frame.people[other
]=world.p[other];frame.weapons[other]=world.d[other];const GameInfo*previous=current_info();current_info()=infos[other];frame.actions[other]=copies[other]->decide(world.observe(other));current_info()=
previous;}count=tick+1;}}};struct Tactics{const Game&state;const Config&cfg;const Action enemyOrder;const int seat,enemy;const i64 clockStart;const Vec center,target;const bool armed,blade;array<
Action,MAXP>simultaneous{};const Projection*projection=nullptr;bool isolatedFight()const{return state.alive_count()==2;}Tactics(const Mirror&mirror,i64 clock,const Projection&future):state(mirror.
world),cfg(state.cf),enemyOrder(mirror.next),seat(mirror.seat),enemy(mirror.rival),clockStart(clock),center(pos(state.p[seat])),target(pos(state.p[enemy])),armed(state.d[seat].st==D_HAND),blade(state.
d[enemy].st==D_HAND),projection(&future){simultaneous[enemy]=enemyOrder;}Tactics(const GroupMirror&group,int rival,i64 clock,const Projection&future):state(group.world),cfg(state.cf),enemyOrder(group.
next[rival]),seat(group.seat),enemy(rival),clockStart(clock),center(pos(state.p[seat])),target(pos(state.p[enemy])),armed(state.d[seat].st==D_HAND),blade(state.d[enemy].st==D_HAND),simultaneous(group.
next),projection(&future){}static void movement(Action&order,Vec direction){order.mx=ir(direction.x*1000);order.my=ir(direction.y*1000);}static void attack(Action&order,int action,Vec heading){heading
=heading.unit(1000);order.act=action;order.ax=ir(heading.x);order.ay=ir(heading.y);}bool dashAttack(const Player&body)const{return cfg.dash_slash&&body.st==S_DASH&&body.timer>cfg.dash_post&&body.timer
<=cfg.dash_post+cfg.dash_t;}bool exhausted()const{return clockStart>=0&&thread_cpu_100ns()-clockStart>87000;}Vec aimAt(const Game&world,int attacker,int victim,int ticks)const{Vec finish=pos(world.p[
victim]);const Player&opponent=world.p[victim];if(opponent.st==S_FREE||opponent.st==S_THROW||opponent.st==S_THROWN||opponent.st==S_STUN||dashAttack(opponent))finish=finish+vel(opponent)*ticks;Vec
start=pos(world.p[attacker]);if(dashAttack(world.p[attacker])){Vec speed=vel(world.p[attacker]);for(int frame=1;frame<=ticks;++frame)start=start+speed.unit(std::max(0.,speed.len()-frame*cfg.acc));}
return finish-start;}void counter(Action&order,Game&world,int rival,int tick,int scenario)const{const Player&body=world.p[rival];const Player&self=world.p[seat];if(!body.alive||(body.st!=S_FREE&& !
dashAttack(body)))return;const Vec relative=pos(self)-pos(body);const double distance=relative.len();const bool hasDart=world.d[rival].st==D_HAND;if(distance<cfg.slash_reach+220&&(hasDart||scenario==4
)){attack(order,A_MELEE,aimAt(world,rival,seat,int(hasDart?cfg.slash_pre:cfg.kick_pre)));return;}if(!hasDart)return;const Dart&weapon=world.d[seat];if((scenario==1||scenario==3)&&cfg.block&&
dart_flying(weapon.st)&&(tick>=cfg.delay+1||dart_flying(state.d[seat].st))){Vec aim=pos(weapon)-pos(body);Vec direction=weapon.st==D_OUT?vec(weapon.vx,weapon.vy).unit():(pos(self)-pos(weapon)).unit();
aim=aim+direction*(dart_step_len(cfg,weapon)*std::max<i64>(0,cfg.slash_pre-1));if(aim.sq()<cfg.slash_reach*cfg.slash_reach&&direction.dot(aim)<0){attack(order,A_MELEE,aim);return;}}if(scenario==4&&
body.st==S_FREE&&distance<4250){const bool pinned=self.st==S_STUN||self.st==S_KICKED||self.st==S_SLASHED||self.st==S_RECALL||(self.st==S_DASH&&self.timer>cfg.dash_post+1);if(!pinned)return;const int
frames=int(cfg.throw_pre)+std::max(1,int(std::ceil((distance-cfg.body_r-cfg.dart_r)/cfg.dart_v)));Vec predicted=pos(self);if(self.st==S_STUN){Vec speed=vel(self);for(int frame=0;frame<std::min<int>(
frames,self.timer);++frame){predicted=predicted+speed;speed=speed*(cfg.kick_keep/1000.);}}else if(self.st==S_DASH){int moves=std::max<int>(0,std::min<int>(frames-std::max<i64>(0,self.timer-cfg.dash_t-
cfg.dash_post),std::min(cfg.dash_t,self.timer-cfg.dash_post)));predicted=predicted+vec(self.ax,self.ay)*(0.001*cfg.dash_v*moves);}const Vec origin=pos(body);if(!wall_between(world.LM(),ir(origin.x),ir
(origin.y),ir(predicted.x),ir(predicted.y)))attack(order,A_THROW,predicted-origin);}}double score(const TacticalPlay&plan,int scenario)const{Game world=state;world.hist.reset();const Vec heading=(
target-center).unit();Vec continuation=vec(enemyOrder.mx,enemyOrder.my)*0.001;if(continuation.sq()>1)continuation=continuation.unit();double latest=0;double highest=0;bool kicked=false;array<Action,
MAXP>recent=simultaneous;array<bool,MAXP>compatible;compatible.fill(true);int horizon=9;for(int tick=0;tick<horizon;++tick){Action orders[MAXP]{};if(!tick){std::copy_n(simultaneous.begin(),state.n,
orders);orders[seat]=plan.opening;}else{for(int other=0;other<state.n;++other)if(other!=seat&&other!=enemy){orders[other].mx=recent[other].mx;orders[other].my=recent[other].my;if(scenario){if(
isolatedFight())counter(orders[other],world,other,tick,scenario);else if(world.p[other].alive&&world.p[other].st==S_FREE&&world.d[other].st==D_HAND&&(pos(world.p[seat])-pos(world.p[other])).sq()<cfg.
slash_reach*cfg.slash_reach)attack(orders[other],A_MELEE,aimAt(world,other,seat,int(cfg.slash_pre)));}}orders[seat].mx=plan.opening.mx;orders[seat].my=plan.opening.my;if(plan.opening.act==A_DASH){
orders[seat].mx=plan.opening.ax;orders[seat].my=plan.opening.ay;}if(plan.turn>=0&&tick>=plan.turn)movement(orders[seat],plan.after);if(tick==plan.follow&&(world.p[seat].st==S_FREE||dashAttack(world.p[
seat]))){attack(orders[seat],A_MELEE,aimAt(world,seat,enemy,int(cfg.slash_pre)));}Vec opponentMove=tick==1?continuation:vec(recent[enemy].mx,recent[enemy].my)*0.001;if(scenario&&world.p[enemy].st!=
S_RECALL){if(scenario==1)opponentMove={};if(scenario==2)opponentMove=heading.left();if(scenario==3)opponentMove=heading.left()*(-1);if(scenario==4)opponentMove=heading*(blade? -1:1);}movement(orders[
enemy],opponentMove);if(scenario){if(isolatedFight())counter(orders[enemy],world,enemy,tick,scenario);else if((world.p[enemy].st==S_FREE||dashAttack(world.p[enemy]))&&(pos(world.p[seat])-pos(world.p[
enemy])).sq()<(cfg.slash_reach+200)*(cfg.slash_reach+200)&&(world.d[enemy].st==D_HAND||scenario==4))attack(orders[enemy],A_MELEE,aimAt(world,enemy,seat,int(cfg.slash_pre)));}if(projection&&tick<
projection->count){const Projection::Step&frame=projection->frames[tick];for(int other=0;other<state.n;++other)if(other!=seat&&world.p[other].alive){compatible[other]=(!isolatedFight()||compatible[
other])&&frame.matches(world,other);if(!compatible[other])continue;orders[other]=frame.actions[other];recent[other]=orders[other];}}}world.step(orders);const double discount=1/(1+0.035*tick);if(state.
n>2){const double kills=world.p[seat].kills-state.p[seat].kills;if(!world.p[seat].alive)return(-145. +31. *kills-9. *world.alive_count())*discount;if(world.over)return(140. +22. *kills)*discount;if(
kills>0)latest=std::max(latest,(72. +25. *(kills-1))*discount);}else{if(!world.p[seat].alive)return(world.p[enemy].alive? -150. : -41.)*discount;if(!world.p[enemy].alive)return 125. *discount;}if(
world.p[enemy].st==S_STUN&&world.p[enemy].kicked_by==seat&&state.p[enemy].st!=S_STUN)kicked=true;if(world.p[seat].st==S_STUN&&state.p[seat].st!=S_STUN)highest=13.;if(world.p[seat].st==S_STUN||world.p[
enemy].st==S_STUN)horizon=std::max(horizon,std::min(16,tick+1+int(std::max(world.p[seat].st==S_STUN?world.p[seat].timer:0,world.p[enemy].st==S_STUN?world.p[enemy].timer:0))));if(world.p[enemy].st==
S_STUN&&world.p[enemy].kicked_by==seat&&world.p[enemy].timer<=2)latest+=1.;}if(world.d[enemy].st==D_GROUND&&state.d[enemy].st!=D_GROUND){double pickup=(pos(world.d[enemy])-pos(world.p[enemy])).len();
latest+=4.5+5.0*sat((pickup-cfg.pick_r)/2600.);}if(world.d[seat].st==D_GROUND&&state.d[seat].st!=D_GROUND)latest-=10.;if(world.d[seat].st==D_HAND&& !armed)latest+=7.;if(world.d[seat].st!=D_HAND&&armed
)latest-=5.5;if(kicked)latest+=world.d[seat].st==D_HAND?13. :6.;return latest-highest;}Action choose(const Action&fallback,const Bot&base)const{const auto&compass=base.compass;const double distance=(
target-center).len();const Player&self=state.p[seat];auto isMissile=[&](int other){const Dart&danger=state.d[other];return other!=seat&&dart_flying(danger.st)&&(pos(danger)-center).len()<5300;};bool
missile=false;for(int other=0;other<state.n;++other)missile|=isMissile(other);if(exhausted()||(distance>5450&& !missile))return fallback;const bool free=self.st==S_FREE||self.st==S_RECALL;const bool
cancel=dashAttack(self);const bool mobile=free||self.st==S_THROW||self.st==S_THROWN;if(!mobile&& !cancel)return fallback;vector<TacticalPlay>plans;plans.reserve(98);plans.push_back({fallback});plans[0
].follow=base.selected.follow;plans[0].turn=base.selected.turn;plans[0].after=base.selected.after;auto append=[&](Vec move,int action=0,Vec aim={},int follow= -1){Action order;movement(order,move);
attack(order,action,aim);plans.push_back({order,follow});};const Vec toward=(target-center).unit();if(mobile){append({});for(int index=0;index<32;index+=2)append(compass[index]);append(toward);append(
toward*(-1));}if(free||cancel)for(int other=0;other<state.n;++other)if(other!=seat&&state.p[other].alive&&(pos(state.p[other])-center).sq()<2850*2850){Vec lead=aimAt(state,seat,other,int(armed?cfg.
slash_pre:cfg.kick_pre));append({},A_MELEE,lead);append({},A_MELEE,pos(state.p[other])-center);}if(armed&&(free||cancel)&&missile)for(int other=0;other<state.n;++other)if(isMissile(other)){const Dart&
danger=state.d[other];Vec ray=pos(danger)-center;Vec travel=danger.st==D_OUT?vec(danger.vx,danger.vy).unit():(pos(state.p[other])-pos(danger)).unit();for(int tick=0;tick<int(cfg.slash_pre);++tick){
append({},A_MELEE,ray);ray=ray+travel*dart_step_len(cfg,danger);}}if(free&&armed&&distance<5800&&isolatedFight()){for(int other=0;other<state.n;++other){if(other==seat|| !state.p[other].alive||(other
!=enemy&&state.n==2))continue;if((pos(state.p[other])-center).sq()>5800*5800|| !base.people[other].active)continue;const Vec facing=(pos(state.p[other])-center).unit();Vec moves[]={vec(fallback.mx,
fallback.my)*0.001,Vec{},facing,facing.left(),facing.left()*(-1),facing*(-1)};for(int choice=0;choice<6;++choice){if(other!=enemy&&choice>3)break;Vec move=moves[choice];Route throwRoute{move,facing,
A_THROW};Vec release=base.routePath(throwRoute).p[cfg.throw_pre];double closest=1e20;Vec intercept=facing;double traveled=0;Dart projectile;projectile.st=D_OUT;for(int tick=int(cfg.throw_pre)+1;tick<=
11&&traveled<cfg.range;++tick){traveled=std::min(double(cfg.range),traveled+dart_step_len(cfg,projectile));++projectile.age;Vec finish=base.prediction(other,tick).point();if(projection&&tick<
projection->count&&projection->frames[tick].people[other].alive)finish=pos(projection->frames[tick].people[other]);const Vec delta=finish-release;const double error=std::abs(delta.len()-traveled);if(
error<closest){closest=error;intercept=delta.unit();}}for(double offset:{0.,-0.105,0.105,-0.20,0.20})append(move,A_THROW,intercept+intercept.left()*offset);}}}if(free&&armed&&distance<5300&& !
isolatedFight()){Vec steer=vec(enemyOrder.mx,enemyOrder.my).unit(cfg.run_v);if(vel(state.p[enemy]).sq()<600&&steer.sq()<600)steer={};Vec moves[]={Vec{},toward,toward.left(),toward.left()*(-1),toward*(
-1)};const double frames=cfg.throw_pre+std::max(1.,(distance-cfg.body_r-cfg.dart_r)/cfg.dart_v);for(Vec move:moves){Vec lead=(target+steer*frames)-(center+move*(0.01*cfg.throw_move*cfg.run_v*cfg.
throw_pre));for(double offset:{0.,-0.12,0.12,-0.24,0.24}){Vec axis=lead.unit();append(move,A_THROW,axis+axis.left()*offset);}}}if(free&& !self.cd&&cfg.dash_slash&&distance<5600){for(double offset:{0.,
-0.26,0.26,-0.54,0.54}){Vec direction=(toward+toward.left()*offset).unit();for(int length=1;length<cfg.dash_t;++length)append({},A_DASH,direction,int(cfg.dash_pre)+length);}}if(cancel&&distance<3700)
for(int steps=1;steps<self.timer-cfg.dash_post;++steps)append({},A_NONE,{},steps);if(free&& !self.cd&&(missile||(distance<5150&&enemyOrder.act==A_THROW))){for(int direction=0;direction<32;direction+=4
)append({},A_DASH,compass[direction]);}double defaultScore=score(plans[0],0);plans[0].score=defaultScore;bool defaultLosing=defaultScore< -75;vector<size_t>shortlist{0};for(size_t index=1;index<plans.
size();++index){if(index%8==0&&exhausted())break;TacticalPlay&plan=plans[index];plan.score=score(plan,0);if(plan.score>defaultScore+(defaultLosing?12. :3.)&&(plan.score>65||defaultLosing||plan.score>
5.))shortlist.push_back(index);}if(shortlist.size()==1||exhausted())return fallback;std::stable_sort(shortlist.begin()+1,shortlist.end(),[&](size_t first,size_t second){return plans[first].score>plans
[second].score;});auto check=[&](const TacticalPlay&plan){double total=0.42*plan.score;for(int scenario=1;scenario<=4;++scenario)total+=0.145*score(plan,scenario);return total;};Action chosen=fallback
;double best=check(plans[0])+(defaultLosing?5. :13.);array<int,5>perAction{};int inspected=0;for(size_t place=1;place<shortlist.size()&&inspected<(isolatedFight()?14:11)&& !exhausted();++place){const
TacticalPlay&plan=plans[shortlist[place]];if(isolatedFight()&&perAction[plan.opening.act]>=6)continue;++perAction[plan.opening.act];++inspected;double expected=check(plan);if(expected>best){best=
expected;chosen=plan.opening;}}return chosen;}};struct MatchBot{Bot base;array<Mirror,POLICY_COUNT>models;GroupMirror group;void init(const GameInfo&game){base.init(game);if(game.n==2)for(int index=0;
index<POLICY_COUNT;++index)models[index].init(game,index);if(game.n==4)group.init(game);}Action decide(const Obs&observation){const auto clock=thread_cpu_100ns();Mirror*predicted=nullptr;int matches=0
;if(observation.n==2){for(Mirror&model:models)model.validate(observation);for(Mirror&model:models){if(!model.replica)continue;if(model.world.t>model.primed&&clock>=0&&thread_cpu_100ns()-clock>47000){
model.replica.reset();continue;}model.forecast();if(model.trusted()){predicted= &model;++matches;}}}if(observation.n==4)group.observe(observation,clock);base.sharedClock=clock;array<Action,MAXP>
forecast{};const Game*exact=nullptr;if(matches==1){exact= &predicted->world;forecast[predicted->rival]=predicted->next;}if(observation.n==4&&group.ready){exact= &group.world;forecast=group.next;}
Action order=base.decide(observation,exact,forecast.data());Projection future;if(exact){array<const DuelPolicy*,MAXP>rivals{};array<const GameInfo*,MAXP>infos{};if(matches==1){rivals[predicted->rival]
=predicted->replica.get();infos[predicted->rival]= &predicted->rivalInfo;}else for(int other=0;other<4;++other)if(other!=group.seat&&group.world.p[other].alive){const auto&slot=group.slots[other];
rivals[other]=slot.trials[slot.selected].replica.get();infos[other]= &slot.info;}future.compute(*exact,observation.seat,order,forecast,rivals,infos,clock);}if(matches==1)order=Tactics(*predicted,clock
,future).choose(order,base);if(observation.n==4&&group.ready){int closest= -1;double distance=1e30;for(int other=0;other<4;++other)if(other!=group.seat&&group.world.p[other].alive){const double cost=(
pos(group.world.p[other])-pos(observation.me())).sq();if(cost<distance){closest=other;distance=cost;}}if(closest>=0)order=Tactics(group,closest,clock,future).choose(order,base);}base.history[
observation.t%HIST].action=order;base.previousMove=vec(order.mx,order.my)*0.001;if(observation.n==2)for(Mirror&model:models)model.advance(order);if(observation.n==4)group.advance(observation,order);
return order;}};}DART_MAIN(MatchBot)
