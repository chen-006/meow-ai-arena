// Two copies use the same shirt numbers and derive the same team decision.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <vector>
#include "soccer.hpp"

namespace pitch {
constexpr int W = 12000, H = 8000, MID = 4000, N = 56;
constexpr double PI = 3.14159265358979323846;
struct V {
    double x = 0, y = 0;
    V operator+(V p) const { return {x+p.x,y+p.y}; }
    V operator-(V p) const { return {x-p.x,y-p.y}; }
    V operator*(double k) const { return {x*k,y*k}; }
    double sq() const { return x*x+y*y; }
    double len() const { return std::sqrt(sq()); }
    V unit() const { double d=len(); return d>0.0001 ? *this*(1/d) : V{}; }
};
double limit(double x,double lo,double hi) { return std::max(lo,std::min(x,hi)); }
struct Player { V pos,vel; int cd; };
struct Ball {
    int x,y,vx,vy;
    V pos() const { return {double(x),double(y)}; }
};
struct Command { int ax=0,ay=0,kx=0,ky=0,msg=0; };
struct Kick { int x=0,y=0; };
struct Reach { V center; double r; };
struct Intercept { int t; V point; double gap; int aim; };
std::array<double,N+1> glide{},travel{};
std::array<V,360> heading{};
Reach reach[4][N+1];
Player p[4];
Player previous[4];
V lastAccel[4], anticipated[4][N+1];
bool kickoff;
Ball ball;
int idx,tick,remaining,score,against,msg;

void init() {
    for (int t=1;t<=N;t++) {
        glide[t]=1+0.9*glide[t-1];
        travel[t]=travel[t-1]+39.0*glide[t];
    }
    for (int i=0;i<360;i++) heading[i]={std::cos(i*PI/180),std::sin(i*PI/180)};
}

void make_reach() {
    kickoff=ball.x==6000 && ball.vx==0 && ball.vy==0 && p[0].vel.sq()+p[2].vel.sq()==0;
    for(int i=0;i<4;i++) {
        V a=p[i].pos-previous[i].pos-previous[i].vel;
        lastAccel[i]=!kickoff && tick>0 && a.sq()<43*43 ? a : V{};
        previous[i]=p[i];
    }
    for(int i=0;i<4;i++) for(int t=0;t<=N;t++) {
        V c=p[i].pos+p[i].vel*glide[t];
        V next=c+lastAccel[i]*(0.75*glide[t]);
        anticipated[i][t]={limit(next.x,300,W-300),limit(next.y,300,H-300)};
        c.x=limit(c.x,300,W-300); c.y=limit(c.y,300,H-300);
        reach[i][t]={c,travel[t]};
    }
}

// Keep the referee's integer truncation, wall order, and centre-crossing rule.
template<int a,int b> void corner(Ball &s,int c) {
    int pen=212-(a*s.x+b*s.y-c);
    if(pen<=0) return;
    s.x+=a*((pen+1)/2); s.y+=b*((pen+1)/2);
    int dot=a*s.vx+b*s.vy;
    if(dot<0) { s.vx-=9*dot*a/10; s.vy-=9*dot*b/10; }
}
int walls(Ball& s) {
    if(s.y>=3000 && s.y<=5000) {
        if(s.x<0) return -1;
        if(s.x>W) return 1;
    } else {
        if(s.x<150) { s.x=150; if(s.vx<0) s.vx=-4*s.vx/5; }
        if(s.x>W-150) { s.x=W-150; if(s.vx>0) s.vx=-4*s.vx/5; }
    }
    if(s.y<150) { s.y=150; if(s.vy<0) s.vy=-4*s.vy/5; }
    if(s.y>H-150) { s.y=H-150; if(s.vy>0) s.vy=-4*s.vy/5; }
    if(s.x<1220 || s.x>W-1220) {
        corner<1,1>(s,1000); corner<-1,1>(s,1000-W);
        corner<1,-1>(s,1000-H); corner<-1,-1>(s,1000-W-H);
    }
    s.vx=s.vx*97/100; s.vy=s.vy*97/100;
    return 0;
}
int advance(Ball& s) { s.x+=s.vx; s.y+=s.vy; return walls(s); }

double gap(int i,int t,V q,int lag=0) {
    const Reach& r=reach[i][t];
    return (q-r.center).len()-travel[std::max(0,t-lag)]-500;
}

struct Route {
    std::array<Ball,N+1> state;
    int end=N,goal=0;
    void predict(Ball b) {
        state[0]=b; end=N; goal=0;
        for(int k=1;k<=N;k++) {
            goal=advance(b); state[k]=b;
            if(goal) { end=k; break; }
        }
    }
};

Intercept intercept(const Route& path,int i,int cd) {
    Intercept best{N+12,path.state[path.end].pos(),1e9,path.end};
    for(int t=0;t<=path.end;t++) {
        V q=path.state[t].pos();
        double d=gap(i,t,q);
        if(t>=cd && d<=0) return {t,q,d,t};
        if(d<best.gap) { best.point=q; best.gap=d; best.aim=t; }
    }
    return best;
}

V accelerate(V force) {
    double len=force.len();
    if(len>40) force=force*(40/len);
    return {std::round(force.x),std::round(force.y)};
}
V run_to(int i,V q,int t) {
    t=std::clamp(t,1,N);
    V dir=q-p[i].pos-p[i].vel*glide[t];
    return accelerate(dir);
}
V settle(int i,V q) {
    V d=q-p[i].pos;
    return accelerate(d*0.14-p[i].vel*0.95);
}
Kick vector_kick(V d,int power) {
    d=d.unit()*power;
    int x=std::lround(d.x),y=std::lround(d.y);
    if(x*x+y*y>800*800) {
        int len=int(std::sqrt(double(x*x+y*y)));
        x=x*800/len; y=y*800/len;
    }
    return {x,y};
}

double chance(double x) {
    x=limit(0.5+0.5*x,0,1);
    return x*x*(3-2*x);
}
V kick_run(int i,Kick k) {
    return accelerate(ball.pos()+V{double(k.x),double(k.y)}*4-p[i].pos-p[i].vel*3.6);
}
struct Body { int x,y,vx,vy; };
void first_touch(Ball& b,int shooter,V ownA) {
    int oldX=b.x,oldY=b.y,oldVX=b.vx,oldVY=b.vy;
    for(int i=0;i<4;i++) {
        V a=i==shooter ? ownA : lastAccel[i];
        V vel=p[i].vel+a;
        int x=std::clamp(int(p[i].pos.x+vel.x),300,W-300);
        int y=std::clamp(int(p[i].pos.y+vel.y),300,H-300);
        int dx=oldX-x,dy=oldY-y,d2=dx*dx+dy*dy;
        if(d2>=450*450) continue;
        if(!d2) { dx=0; dy=1; d2=1; }
        int d=int(std::sqrt(double(d2)));
        int pen=451-d;
        b.x+=pen*dx/d; b.y+=pen*dy/d;
        long long dot=(oldVX-int(vel.x))*dx+(oldVY-int(vel.y))*dy;
        if(dot<0) {
            b.vx-=int(3*dot*dx/(2*d2)); b.vy-=int(3*dot*dy/(2*d2));
        }
    }
}
// Return the best first touch or a shot that goes all the way through.
double enemy_gap(int i,int t,V q,bool goal) {
    if(goal && q.x>W+149) return 5000;
    double radius=travel[t-1]+(goal || t<p[i].cd ? 446 : 500);
    return (q-anticipated[i][t]).len()-radius;
}
double handover(V q) {
    return -0.54+0.000038*q.x-0.10*chance((2800-q.x)/1800);
}
double control_value(V q,int t,int receiver) {
    double forward=(q.x-6000)/6000;
    double behind=12000;
    for(int i=2;i<4;i++) {
        V d=anticipated[i][t]-q;
        double weighted=d.x+0.40*std::abs(d.y);
        behind=std::min(behind,weighted);
    }
    double breakaway=chance((-behind-350)/1650);
    double motion=limit((q.x-p[receiver].pos.x)/2200,-1.,1.);
    return 0.42+0.25*forward+0.13*breakaway+0.045*motion
           -0.035*std::abs(q.y-MID)/4000;
}

struct Choice { Kick kick; double value=-1e20; };
double kick_value(Kick k,int shooter) {
    Ball b=ball;
    b.vx=k.x; b.vy=k.y;
    const V firstA=kick_run(shooter,k);
    double worst=1e6,best=-2,loss=-0.45;
    bool reached=false;
    for(int t=1;t<=42;t++) {
        b.x+=b.vx; b.y+=b.vy;
        if(t==1) first_touch(b,shooter,firstA);
        int goal=walls(b);
        V q=b.pos();
        double en=std::min(enemy_gap(2,t,q,goal!=0),enemy_gap(3,t,q,goal!=0));
        worst=std::min(worst,en);
        if(en<0 && !reached) { loss=handover(q); reached=true; }
        if(goal) {
            if(goal<0) return std::max(best,-1.2);
            double prob=chance((worst+100)/640);
            double shot=prob*(1.13-0.002*t)+(1-prob)*(loss+0.08);
            return std::max(best,shot);
        }
        for(int i=0;i<2;i++) {
            if(t<(i==shooter ? 6:p[i].cd)) continue;
            V center=i==shooter ? p[i].pos+(p[i].vel+firstA)*glide[t] : reach[i][t].center;
            if(i==shooter) { center.x=limit(center.x,300,W-300); center.y=limit(center.y,300,H-300); }
            double radius=travel[t-(i==shooter)]+480;
            if((q-center).sq()>radius*radius) continue;
            double prob=chance((worst+120)/650);
            double v=prob*control_value(q,t,i)+(1-prob)*handover(q)-0.003*t;
            best=std::max(best,v);
        }
        if(reached) best=std::max(best,loss-0.02);
        if(worst<-950 && reached) {
            break;
        }
    }
    return best;
}
Choice select_kick(int shooter) {
    Choice pick;
    auto test=[&](Kick k) {
        double v=kick_value(k,shooter);
        if(v>pick.value) pick={k,v};
    };
    for(int y=2620;y<=5380;y+=62) test(vector_kick({double(W-ball.x),double(y-ball.y)},800));
    for(int a=0;a<360;a+=2) test(vector_kick(heading[a],800));
    for(int speed : {665,535,435,350,275,205,135,65}) for(int a=0;a<360;a+=8) test(vector_kick(heading[a],speed));
    return pick;
}

Command decide() {
    make_reach();
    Route path; path.predict(ball);
    Intercept it[4];
    for(int i=0;i<4;i++) it[i]=intercept(path,i,p[i].cd);
    int shooter=-1;
    if(it[0].t==0) shooter=0;
    if(it[1].t==0 && (shooter<0 || p[1].pos.x<p[0].pos.x)) shooter=1;
    Command a;
    if(shooter>=0) {
        Choice shot=select_kick(shooter);
        if(idx==shooter) { a.kx=shot.kick.x; a.ky=shot.kick.y; }
        Ball out=ball; out.vx=shot.kick.x; out.vy=shot.kick.y;
        path.predict(out);
        for(int i=0;i<4;i++) it[i]=intercept(path,i,i==shooter?6:p[i].cd);
    }
    int chaser=(it[0].t<it[1].t || (it[0].t==it[1].t && it[0].gap<it[1].gap)) ? 0:1;
    if(it[0].t>N && it[1].t>N) chaser=(it[0].gap<it[1].gap)?0:1;
    int opp=it[2].t<=it[3].t?2:3;
    V threat=it[opp].point;
    double backX=limit(0.125*threat.x+120,360,1650);
    double backY=MID+(threat.y-MID)*backX/std::max(950.0,threat.x);
    V guard{backX,limit(backY,2830,5170)};
    double homeTime[2];
    for(int i=0;i<2;i++) homeTime[i]=(p[i].pos+p[i].vel*4.0-guard).len();
    int keeper=homeTime[0]<homeTime[1]?0:1;
    bool emergency=path.goal==-1 && it[opp].t>=std::min(path.end,it[chaser].t);
    if(!emergency && chaser==keeper && it[opp].t<=it[keeper].t+2
       && homeTime[keeper^1]>1200 && (it[keeper].point-guard).len()>1000)
        chaser=keeper^1;
    V move;
    if(idx==chaser || (emergency && it[idx].t<=path.end)) {
        V q=it[idx].point;
        if(!emergency && it[opp].t+1<it[idx].t) {
            q=threat+(V{0,MID}-threat).unit()*440;
            if((q-p[idx].pos).len()<550) move=settle(idx,q);
            else move=run_to(idx,q,std::clamp(it[opp].aim+2,4,18));
        } else move=run_to(idx,q,it[idx].aim);
    } else move=settle(idx,guard);
    if(idx==shooter) move=kick_run(idx,{a.kx,a.ky});
    a.ax=int(move.x); a.ay=int(move.y); a.msg=chaser+1;
    return a;
}
} // namespace pitch

int main() {
    using namespace pitch;
    char line[512];
    for(int i=0;i<7;i++) {
        if(!std::fgets(line,sizeof(line),stdin)) return 0;
        if(i==6 && std::sscanf(line,"%d",&idx)!=1) return 0;
    }
    init();
    while(std::scanf("%d%d%d%d%d",&tick,&remaining,&score,&against,&msg)==5) {
        if(std::scanf("%d%d%d%d",&ball.x,&ball.y,&ball.vx,&ball.vy)!=4) break;
        for(int i=0;i<4;i++) {
            int x,y,vx,vy,cd;
            if(std::scanf("%d%d%d%d%d",&x,&y,&vx,&vy,&cd)!=5) return 0;
            p[i<2?(i^idx):i]={{double(x),double(y)},{double(vx),double(vy)},cd};
        }
        Command a=decide();
        std::printf("%d %d %d %d %d\n",a.ax,a.ay,a.kx,a.ky,a.msg);
        std::fflush(stdout);
    }
}
