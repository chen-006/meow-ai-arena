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
bool measured[4];
bool kickoff;
Ball ball;
int idx,tick,remaining,score,against,msg;
double protect,urgency;

void init() {
    for (int t=1;t<=N;t++) {
        glide[t]=1+0.9*glide[t-1];
        travel[t]=travel[t-1]+39.0*glide[t];
    }
    for (int i=0;i<360;i++) heading[i]={std::cos(i*PI/180),std::sin(i*PI/180)};
}

void rebuild_reach() {
    for(int i=0;i<4;i++) for(int t=0;t<=N;t++) {
        V c=p[i].pos+p[i].vel*glide[t];
        V next=c+lastAccel[i]*(0.75*glide[t]);
        anticipated[i][t]={limit(next.x,300,W-300),limit(next.y,300,H-300)};
        c.x=limit(c.x,300,W-300); c.y=limit(c.y,300,H-300);
        reach[i][t]={c,travel[t]};
    }
}
void make_reach() {
    kickoff=ball.x==6000 && ball.vx==0 && ball.vy==0 && p[0].vel.sq()+p[2].vel.sq()==0;
    for(int i=0;i<4;i++) {
        V a=p[i].pos-previous[i].pos-previous[i].vel;
        measured[i]=!kickoff && tick>0 && a.sq()<43*43;
        lastAccel[i]=measured[i] ? a : V{};
        previous[i]=p[i];
    }
    rebuild_reach();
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
constexpr int MODELS=14;
struct MotionHistory {
    double error[4][MODELS]{};
    int examples[4]{};
    V forecasts[MODELS];
    int role=-1;
};
MotionHistory history[2];
struct Opening {
    bool ours;
    double ys[3];
    V motion[2];
    Ball next{};
};
std::vector<Opening> openings;
Opening observedOpening{};
bool recordingOpening=false;

void forecast_motion(const Intercept it[4]) {
    if(recordingOpening && !kickoff) {
        for(int j=0;j<2;j++) observedOpening.motion[j]=lastAccel[j+2];
        observedOpening.next=ball; openings.push_back(observedOpening);
    }
    recordingOpening=kickoff;
    if(kickoff) {
        observedOpening.ours=p[0].pos.x==5500;
        observedOpening.ys[0]=ball.y-MID;
        observedOpening.ys[1]=(observedOpening.ours?p[2]:p[0]).pos.y-MID;
        observedOpening.ys[2]=p[1].pos.y-MID;
    }
    int front=it[2].t<it[3].t || (it[2].t==it[3].t && it[2].gap<it[3].gap) ? 2:3;
    int friendly=it[0].t<=it[1].t?0:1;
    bool ours=it[friendly].t+1<it[front].t;
    V threat=it[friendly].point;
    for(int j=0;j<2;j++) {
        int i=2+j;
        auto& h=history[j];
        if(h.role>=0 && measured[i]) {
            int n=++h.examples[h.role];
            double rate=1./std::min(n,48);
            for(int m=0;m<MODELS;m++) {
                double e=(lastAccel[i]-h.forecasts[m]).sq();
                h.error[h.role][m]+=rate*(e-h.error[h.role][m]);
            }
        }
        h.role=(i==front ? 0:2)+(ours?1:0);
        V* f=h.forecasts;
        f[0]=lastAccel[i];
        f[1]=run_to(i,it[i].point,it[i].aim);
        f[2]=accelerate(ball.pos()-p[i].pos);
        f[3]=accelerate(ball.pos()+V{double(ball.vx),double(ball.vy)}*4-p[i].pos-p[i].vel*3);
        V press=threat+(V{W,MID}-threat).unit()*510;
        f[4]=run_to(i,press,std::clamp(it[friendly].aim+3,3,20));
        f[5]=settle(i,press);
        for(int m=6;m<13;m++) {
            double dist=W-threat.x;
            double x;
            switch(m) {
                case 6: x=450; break;
                case 7: x=1000; break;
                case 8: x=1800; break;
                case 9: x=limit(0.15*dist+150,420,1950); break;
                case 10: x=limit(0.29*dist,550,3500); break;
                case 11: x=limit(0.47*dist,650,5300); break;
                default: x=limit(0.68*dist,600,7600);
            }
            double y=MID+(threat.y-MID)*x/std::max(900.,dist);
            f[m]=settle(i,{W-x,limit(y,2400,5600)});
        }
        f[13]={0,0};
        V forecast{};
        double weight=0;
        for(int m=0;m<MODELS;m++) {
            double e=h.error[h.role][m]+105;
            double w=(m==0?1.7:1.0)/(e*e);
            forecast=forecast+f[m]*w; weight+=w;
        }
        double trust=0.84*limit(h.examples[h.role]/30.,0,1);
        V next=lastAccel[i]*(1-trust)+forecast*(trust/weight);
        if(kickoff) {
            V prior=j==0 ? accelerate(ball.pos()-p[i].pos) : settle(i,{W-950.,MID});
            V sum=prior*0.25;
            double votes=0.25;
            for(const Opening& o:openings) if(o.ours==observedOpening.ours) {
                for(int sign : {1,-1}) {
                    double d=0;
                    for(int y=0;y<3;y++) {
                        double delta=sign*o.ys[y]-observedOpening.ys[y];
                        d+=delta*delta;
                    }
                    double w=1./(1+d/150000); w*=w;
                    sum=sum+V{o.motion[j].x,sign*o.motion[j].y}*w; votes+=w;
                }
            }
            next=sum*(1./votes);
        }
        lastAccel[i]=accelerate(next);
    }
    rebuild_reach();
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

struct Choice { Kick kick; double value=-1e20; V run{}; };
double rate_finish(int shooter,Kick k,V a) {
    Ball s=ball;
    s.vx=k.x; s.vy=k.y;
    double margin=1e5,loss=-0.30;
    for(int n=1;n<=36;n++) {
        s.x+=s.vx; s.y+=s.vy;
        if(n==1) first_touch(s,shooter,a);
        int goal=walls(s);
        if(goal) {
            if(goal<0) break;
            double prob=chance((margin+110)/590);
            return prob*(1.14-0.002*n)+(1-prob)*(loss+0.065);
        }
        V q=s.pos();
        for(int i=2;i<4;i++) {
            double d=(q-anticipated[i][n]).len()-travel[n-1]-(p[i].cd>n ? 360:500);
            if(d<margin) { margin=d; loss=handover(q); }
        }
        if(margin<-640) break;
        if(n==2 || n==3) {
            V c=reach[shooter^1][n].center;
            if((c-q).sq()<340*340) margin=std::min(margin,-180.0);
        }
    }
    return -2;
}
Choice shooting_options(int who) {
    Choice best;
    auto test=[&](Kick k,V a) {
        double s=rate_finish(who,k,a);
        if(s>best.value) best={k,s,a};
    };
    for(int power : {800,765,712,644}) for(int bank=-1;bank<=1;bank++) {
        double wall=bank<0?150:7850;
        for(int target=2470;target<=5540;target+=102) {
            double y=bank ? wall+(wall-target)/0.8 : target;
            Kick k=vector_kick({W+180.-ball.x,y-ball.y},power);
            test(k,kick_run(who,k));
        }
    }
    for(int a=0;a<360;a+=3) {
        Kick k=vector_kick(heading[a],800);
        test(k,kick_run(who,k));
    }
    if(best.value>-0.5) {
        double angle=std::atan2(best.kick.y,best.kick.x);
        double speed=std::sqrt(double(best.kick.x*best.kick.x+best.kick.y*best.kick.y));
        for(int j=-5;j<=5;j++) {
            double theta=angle+j*0.0055;
            V dir{std::cos(theta),std::sin(theta)};
            for(int delta : {-26,0,26}) {
                Kick k=vector_kick(dir,int(limit(speed+delta,90,800)));
                test(k,kick_run(who,k));
            }
        }
    }
    return best;
}
struct Offer {
    Kick k{};
    double base=-2, pass=-2, shot=-2, safe=0;
    V point;
    int at=0,receiver=-1;
};
// An opponent still needs to reach the clearance and then get back to our
// goal. In the closing seconds this can be worth the entire game.
Choice run_out_clock(int who) {
    Choice best;
    if(score<=against || remaining>36) return best;
    for(int i=2;i<4;i++) if(!p[i].cd && (p[i].pos-ball.pos()).sq()<=250000) return best;
    for(int speed : {800,625,410}) for(int ang=0;ang<360;ang+=5) {
        Kick k=vector_kick(heading[ang],speed);
        V a=kick_run(who,k);
        Ball s{ball.x,ball.y,k.x,k.y};
        double firstDanger=remaining+25,after=0;
        bool ownGoal=false;
        for(int n=1;n<=remaining;n++) {
            s.x+=s.vx; s.y+=s.vy;
            if(n==1) first_touch(s,who,a);
            int goal=walls(s);
            if(goal) {
                if(goal<0) ownGoal=true;
                break;
            }
            V q=s.pos();
            for(int i=2;i<4;i++) if(gap(i,n,q)<160) {
                double bound=n+std::max(0.,(q.x-500)/900.);
                firstDanger=std::min(firstDanger,bound);
            }
            after+=q.x/(12000.*remaining);
        }
        if(!ownGoal && firstDanger>=remaining+2.2) {
            double v=1.5+0.008*std::min(15.,firstDanger-remaining)+0.04*after;
            if(v>best.value) best={k,v,a};
        }
    }
    return best;
}
double kick_value(Kick k,int shooter,Offer& offer) {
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
            offer.shot=shot;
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
            v+=protect*(0.15*(prob-0.8)+0.0025*std::min(t,25)+0.045*chance((worst-500)/900));
            v+=urgency*(0.000018*(q.x-ball.x)-0.002*t);
            if(v>offer.pass) {
                offer.pass=v; offer.safe=prob;
                offer.point=q; offer.at=t; offer.receiver=i;
            }
            best=std::max(best,v);
        }
        if(reached) best=std::max(best,loss-0.02);
        if(worst<-950 && reached) {
            break;
        }
    }
    return best;
}

soccer::Game snapshot() {
    soccer::Game g;
    g.cfg.stall=0;
    g.bx=ball.x; g.by=ball.y; g.bvx=ball.vx; g.bvy=ball.vy;
    for(int i=0;i<4;i++) {
        g.px[i]=int(p[i].pos.x); g.py[i]=int(p[i].pos.y);
        g.pvx[i]=int(p[i].vel.x); g.pvy[i]=int(p[i].vel.y); g.cd[i]=p[i].cd;
    }
    return g;
}
Player read_player(const soccer::Game& g,int i) {
    return {{double(g.px[i]),double(g.py[i])},{double(g.pvx[i]),double(g.pvy[i])},int(g.cd[i])};
}
// Estimate the best finish available at a possible second touch.
double finish_value(const soccer::Game& g,int who) {
    V origin{double(g.bx),double(g.by)};
    V center[2][31];
    for(int j=0;j<2;j++) {
        Player op=read_player(g,j+2);
        for(int n=1;n<=30;n++) {
            V c=op.pos+op.vel*glide[n];
            center[j][n]={limit(c.x,300,W-300),limit(c.y,300,H-300)};
        }
    }
    double best=-1;
    auto try_shot=[&](Kick k) {
        Ball s{int(g.bx),int(g.by),k.x,k.y};
        double margin=2e4;
        for(int n=1;n<=30;n++) {
            int goal=advance(s);
            if(goal) {
                if(goal>0) best=std::max(best,chance((margin+90)/650)*(1.09-0.002*n));
                break;
            }
            V q=s.pos();
            if(n<=2) {
                V c=read_player(g,who).pos+read_player(g,who).vel*glide[n];
                if((q-c).sq()<414*414) return;
            }
            for(int j=0;j<2;j++) margin=std::min(margin,(q-center[j][n]).len()-travel[n-1]-495);
            if(margin<-720) break;
        }
    };
    for(int bank=-1;bank<=1;bank++) {
        double w=bank<0?150:7850;
        for(int y=2630;y<5400;y+=230) {
            double aim=bank ? w+(w-y)/0.8 : y;
            try_shot(vector_kick({W-origin.x,aim-origin.y},800));
        }
    }
    for(int a=0;a<360;a+=10) try_shot(vector_kick(heading[a],800));
    return best;
}

// Both teams give chase until the first new kick opportunity. A free ball
// uses integer physics, including body deflections and the five dead ticks.
struct Recovery {
    soccer::Game game;
    std::array<V,4> accel{};
    int owner=-1,at=0;
};
void install(const soccer::Game& g,const std::array<V,4>& accelerations) {
    for(int i=0;i<4;i++) { p[i]=read_player(g,i); lastAccel[i]=accelerations[i]; }
    ball={int(g.bx),int(g.by),int(g.bvx),int(g.bvy)};
    rebuild_reach();
}
double continuation(const Offer& off,int shooter,const soccer::Game& initial,Recovery* recovery=nullptr) {
    soccer::Game g=initial;
    const int horizon=std::min(30,off.at+7);
    for(int step=0;step<=horizon;step++) {
        Player pl[4];
        for(int i=0;i<4;i++) pl[i]=read_player(g,i);
        V here{double(g.bx),double(g.by)};
        if(step>0) {
            int owner=-1;
            bool enemy=false;
            for(int i=0;i<4;i++) if(pl[i].cd==0 && (pl[i].pos-here).sq()<=250000) {
                if(i<2) owner=i; else enemy=true;
            }
            if(owner>=0) {
                if(recovery && !enemy) {
                    recovery->game=g; recovery->owner=owner; recovery->at=step;
                }
                double shot=finish_value(g,owner);
                double positional=0.41+(here.x-6000)*0.000042;
                double after=std::max(positional,0.10+0.85*shot);
                double prob=0.32+0.68*off.safe;
                if(enemy) prob*=0.50;
                return prob*after+(1-prob)*handover(here)-step*0.003;
            }
            if(enemy) return 0.35*off.base+0.65*handover(here);
        }
        soccer::Action act[4];
        if(step==0) {
            for(int i=0;i<4;i++) {
                V a=lastAccel[i];
                if(i==shooter) a=kick_run(i,off.k);
                else if(i==off.receiver) a=run_to(i,off.point,off.at);
                act[i].ax=int(i<2?a.x:-a.x); act[i].ay=int(a.y);
            }
            act[shooter].kx=off.k.x; act[shooter].ky=off.k.y;
        } else {
            Ball b{int(g.bx),int(g.by),int(g.bvx),int(g.bvy)};
            int times[4]={35,35,35,35};
            V targets[4]={here,here,here,here};
            for(int n=1;n<=33;n++) {
                int goal=advance(b);
                for(int i=0;i<4;i++) if(times[i]==35 && n>=pl[i].cd) {
                    V c=pl[i].pos+pl[i].vel*glide[n];
                    c.x=limit(c.x,300,W-300); c.y=limit(c.y,300,H-300);
                    targets[i]=b.pos();
                    double r=travel[n]+490;
                    if((b.pos()-c).sq()<=r*r) times[i]=n;
                }
                if(goal || (times[0]<35 && times[1]<35 && times[2]<35 && times[3]<35)) break;
            }
            int ours=times[0]<=times[1]?0:1;
            int theirs=times[2]<=times[3]?2:3;
            for(int i=0;i<4;i++) {
                V a;
                if(i==ours || i==theirs) {
                    a=accelerate(targets[i]-pl[i].pos-pl[i].vel*glide[times[i]]);
                } else {
                    int other=i<2 ? theirs : ours;
                    V q=targets[other];
                    double fromGoal=i<2?q.x:W-q.x;
                    double x=limit(160+0.15*fromGoal,420,1950);
                    double y=MID+(q.y-MID)*x/std::max(900.,fromGoal);
                    V home{i<2?x:W-x,limit(y,2700,5300)};
                    a=accelerate((home-pl[i].pos)*0.14-pl[i].vel*0.95);
                }
                act[i].ax=int(i<2?a.x:-a.x); act[i].ay=int(a.y);
            }
        }
        if(recovery) for(int i=0;i<4;i++)
            recovery->accel[i]={double(i<2?act[i].ax:-act[i].ax),double(act[i].ay)};
        int goal=g.step(act);
        if(goal>=0) return goal==0 ? 1.06-step*0.002 : -1.05;
    }
    return off.base-0.10;
}

// At the second touch there may be no shot yet. Try several different outlets
// and allow a third player-ball contact to supply the finish.
double following_play(const Recovery& rec) {
    int owner=rec.owner;
    Offer options[144];
    int count=0;
    double best=finish_value(rec.game,owner)*1.06-0.06;
    if(best>0.98) return best;
    auto sample=[&](Kick k) {
        Offer& off=options[count++];
        off.k=k; off.base=kick_value(k,owner,off);
        best=std::max(best,off.shot);
    };
    for(int power : {185,315,458,625,800}) for(int a=0;a<360;a+=16)
        sample(vector_kick(heading[a],power));
    Player mate=p[owner^1];
    for(int n : {5,11,18}) {
        V d=mate.pos+mate.vel*glide[n]-ball.pos();
        sample(vector_kick(d,int(limit(d.len()/(0.93*n),100,800))));
    }
    std::sort(options,options+count,[](const Offer& a,const Offer& b){return a.base>b.base;});
    V tested[3];
    int ntest=0;
    for(int j=0;j<count && ntest<3;j++) {
        const Offer& off=options[j];
        if(off.receiver<0 || off.safe<0.34) continue;
        bool similar=false;
        for(int u=0;u<ntest;u++) if((tested[u]-off.point).sq()<950*950) similar=true;
        if(similar) continue;
        tested[ntest++]=off.point;
        best=std::max(best,0.28*off.base+0.72*continuation(off,owner,rec.game));
    }
    return std::max(best,0.77*options[0].base-0.04);
}

// Taking a touch without kicking leaves the foot available on the next frame.
// Search short carries, including the first-step acceleration that creates them.
void consider_carries(int who,const soccer::Game& initial,Choice& pick) {
    if(pick.value>1.015) return;
    for(int i=2;i<4;i++) if(!p[i].cd && (p[i].pos-ball.pos()).sq()<=250000) return;
    V bestRun;
    double best=pick.value;
    for(int mode=0;mode<12;mode++) {
        static constexpr int angles[]={0,28,55,90,140,180,220,270,305,332};
        soccer::Game g=initial;
        V first;
        double nearest=1e6;
        for(int n=1;n<=7;n++) {
            V q{double(g.bx),double(g.by)},bv{double(g.bvx),double(g.bvy)};
            Player carrier=read_player(g,who);
            V drive;
            if(mode<10) drive=accelerate(heading[angles[mode]]*40);
            else if(mode==10) drive=accelerate(q+bv*2.7-carrier.pos-carrier.vel*2.7);
            else drive=accelerate(carrier.vel*(-0.8));
            if(n==1) first=drive;
            soccer::Action act[4];
            act[who].ax=int(drive.x); act[who].ay=int(drive.y);
            int front=2;
            double close=1e20;
            for(int i=2;i<4;i++) {
                Player z=read_player(g,i);
                double dist=(z.pos+z.vel*4.0-q-bv*3.0).len();
                if(dist<close) { close=dist; front=i; }
            }
            for(int i=0;i<4;i++) if(i!=who) {
                Player z=read_player(g,i);
                V a;
                if(n==1) a=lastAccel[i];
                else if(i==front) a=accelerate(q+bv*3.5-z.pos-z.vel*3.8);
                else {
                    double dist=i<2?q.x:W-q.x;
                    double x=limit(150+0.16*dist,420,1900);
                    V home{i<2?x:W-x, MID+(q.y-MID)*x/std::max(950.,dist)};
                    a=accelerate((home-z.pos)*0.14-z.vel*0.95);
                }
                act[i].ax=int(i<2?a.x:-a.x); act[i].ay=int(a.y);
            }
            int goal=g.step(act);
            if(goal>=0) {
                if(goal==0 && nearest>100 && 1.08-n*0.005>best) {
                    best=1.08-n*0.005; bestRun=first;
                }
                break;
            }
            q={double(g.bx),double(g.by)};
            bool challenged=false;
            for(int i=2;i<4;i++) {
                Player z=read_player(g,i);
                if(!z.cd && (z.pos-q).sq()<=250000) challenged=true;
                nearest=std::min(nearest,enemy_gap(i,n,q,false));
            }
            if(challenged || nearest<-400) break;
            carrier=read_player(g,who);
            if((q-carrier.pos).sq()>250000) continue;
            double s=finish_value(g,who);
            double field=0.40+(q.x-6000)*0.000042;
            double safety=chance((nearest+150)/510);
            double future=std::max(field,0.97*s-0.035);
            double v=safety*future+(1-safety)*handover(q)-0.012*n-0.042;
            if(v>best) {best=v; bestRun=first;}
        }
    }
    if(best>pick.value) pick={{0,0},best,bestRun};
}
Choice select_kick(int shooter) {
    Choice clearance=run_out_clock(shooter);
    if(clearance.value>1.4) return clearance;
    Choice direct=shooting_options(shooter);
    if(direct.value>1.073) return direct;
    Choice pick;
    Offer offers[620];
    int size=0;
    auto test=[&](Kick k) {
        Offer& off=offers[size++];
        off.k=k;
        double v=kick_value(k,shooter,off);
        off.base=v;
        if(v>pick.value) pick={k,v,kick_run(shooter,k)};
    };
    for(int y=2620;y<=5380;y+=62) test(vector_kick({double(W-ball.x),double(y-ball.y)},800));
    for(int a=0;a<360;a+=2) test(vector_kick(heading[a],800));
    for(int speed : {665,535,435,350,275,205,135,65}) for(int a=0;a<360;a+=8) test(vector_kick(heading[a],speed));
    if(pick.value>1.065) return direct.value>pick.value ? direct : pick;
    std::sort(offers,offers+size,[](const Offer& a,const Offer& b){return a.base>b.base;});
    int used=0;
    constexpr int WIDTH=15;
    Offer plans[WIDTH];
    Recovery leaves[WIDTH];
    double ratings[WIDTH];
    soccer::Game initial=snapshot();
    pick=direct;
    for(int j=0;j<size;j++) {
        const Offer& off=offers[j];
        if(off.shot>pick.value) pick={off.k,off.shot,kick_run(shooter,off.k)};
        if(off.receiver<0 || off.safe<0.32 || used>=WIDTH) continue;
        bool similar=false;
        for(int u=0;u<used;u++) {
            if(plans[u].receiver==off.receiver && (plans[u].point-off.point).sq()<740*740 &&
               std::abs(plans[u].at-off.at)<6) { similar=true; break; }
        }
        if(similar) continue;
        plans[used]=off;
        ratings[used]=0.22*off.base+0.78*continuation(off,shooter,initial,&leaves[used]);
        ++used;
    }
    std::array<V,4> original;
    std::copy(lastAccel,lastAccel+4,original.begin());
    bool wasKickoff=kickoff;
    int order[WIDTH];
    for(int j=0;j<used;j++) order[j]=j;
    std::sort(order,order+used,[&](int a,int b){return ratings[a]>ratings[b];});
    for(int rank=0;rank<std::min(used,5);rank++) {
        int j=order[rank];
        const Offer& off=plans[j];
        const Recovery& rec=leaves[j];
        double v=ratings[j];
        if(rec.owner>=0) {
            kickoff=false; install(rec.game,rec.accel);
            double after=following_play(rec);
            double prob=0.32+0.68*off.safe;
            double longer=prob*(0.055+0.91*after)+(1-prob)*handover(ball.pos())-0.0035*rec.at;
            v=0.34*v+0.66*longer;
            double retain=0.32+0.32*off.safe+0.006*std::min(rec.at,25)+0.000006*ball.x;
            if(ball.x<2300) retain-=0.13;
            v=(1-0.60*protect)*v+0.60*protect*retain;
        }
        if(v>pick.value) pick={off.k,v,{}};
    }
    kickoff=wasKickoff; install(initial,original);
    pick.run=kick_run(shooter,pick.kick);
    if(pick.value<-1) pick={offers[0].k,offers[0].base,kick_run(shooter,offers[0].k)};
    consider_carries(shooter,initial,pick);
    return pick;
}

struct ShotLane {
    V points[33];
    int length;
    bool bank;
};
// Cover the strongest open shots from the opponent's projected first touch.
// The waiting move is fixed until the ball leaves their foot. Every line may
// then be met with a different, maximally accelerated run.
V cover(int i,V origin,int release,V guard) {
    release=std::max(0,release);
    if(release>19 || origin.x<80) return settle(i,guard);
    ShotLane lanes[58];
    int count=0;
    for(int bank=-1;bank<=1;bank++) {
        double wall=bank<0?150:7850;
        for(int target=2640;target<=5360;target+=160) {
            double y=bank ? wall+(wall-target)/0.8 : target;
            Kick k=vector_kick({-origin.x,y-origin.y},800);
            Ball s{int(origin.x),int(origin.y),k.x,k.y};
            ShotLane& lane=lanes[count];
            for(int n=1;n<=31;n++) {
                int goal=advance(s);
                if(goal) {
                    if(goal==-1 && n>1) {
                        lane.bank=bank!=0; lane.length=n-1; ++count;
                    }
                    break;
                }
                lane.points[n-1]=s.pos();
            }
        }
    }
    if(!count) return settle(i,guard);
    V take=settle(i,guard);
    double best=1e20;
    auto consider=[&](V to) {
        Player z=p[i];
        V first;
        for(int u=0;u<=release;u++) {
            V a=accelerate((to-z.pos)*0.14-z.vel*0.95);
            if(u==0) first=a;
            z.vel=z.vel+a; z.pos=z.pos+z.vel;
            if(z.pos.x<300 || z.pos.x>11700) z.vel.x=0;
            if(z.pos.y<300 || z.pos.y>7700) z.vel.y=0;
            z.pos.x=limit(z.pos.x,300,11700); z.pos.y=limit(z.pos.y,300,7700);
            z.vel=z.vel*0.9;
        }
        V centers[32];
        for(int j=0;j<32;j++) {
            centers[j]=z.pos+z.vel*glide[j];
            centers[j].x=limit(centers[j].x,300,11700);
            centers[j].y=limit(centers[j].y,300,7700);
        }
        double highest=-1e20,avg=0;
        for(int l=0;l<count;l++) {
            const ShotLane& lane=lanes[l];
            double clearance=1e6;
            for(int j=0;j<lane.length;j++) {
                V q=lane.points[j];
                double g=(centers[j]-q).len()-travel[j]-485;
                clearance=std::min(clearance,g);
            }
            double danger=limit(clearance+165,-140,2100);
            if(lane.bank) danger=0.85*danger-40;
            highest=std::max(highest,danger);
            avg+=danger;
        }
        double value=0.60*highest+0.40*avg/count
            +0.041*(z.pos+z.vel*3.3-guard).len()+0.045*z.vel.len();
        if(value<best) { best=value; take=first; }
    };
    consider(guard);
    for(double ratio : {0.05,0.17,0.32,0.52,0.73}) {
        double x=limit(origin.x*ratio,320,5400);
        double y=MID+(origin.y-MID)*x/std::max(350.0,origin.x);
        for(double offset : {-630.,0.,630.}) consider({x,limit(y+offset,420,7580)});
    }
    consider(p[i].pos);
    return take;
}

// A tackle and a save happen after movement. For the last step into contact,
// compare actual leg and shoulder deflections using one exact referee step.
V contact_move(int who,V planned) {
    V nextBall=ball.pos()+V{double(ball.vx),double(ball.vy)};
    V nextBody=p[who].pos+p[who].vel;
    if((nextBall-nextBody).sq()>690*690) return planned;
    for(int i=2;i<4;i++) if(!p[i].cd && (p[i].pos-ball.pos()).sq()<=250000) return planned;
    soccer::Game initial=snapshot();
    soccer::Action act[4];
    for(int i=0;i<4;i++) {
        act[i].ax=int(i<2?lastAccel[i].x:-lastAccel[i].x);
        act[i].ay=int(lastAccel[i].y);
    }
    V bestMove=planned;
    double best=-1e9;
    auto test=[&](V a) {
        soccer::Game g=initial;
        act[who].ax=int(a.x); act[who].ay=int(a.y);
        int goal=g.step(act);
        double value=0;
        if(goal>=0) value=goal==0?8:-8;
        else {
            Ball b{int(g.bx),int(g.by),int(g.bvx),int(g.bvy)};
            Player z[4];
            double times[4]={32,32,32,32};
            V points[4]={b.pos(),b.pos(),b.pos(),b.pos()};
            for(int i=0;i<4;i++) z[i]=read_player(g,i);
            int line=0,ends=0;
            double redGap=1e5,blueGap=1e5;
            for(int j=0;j<=29;j++) {
                for(int i=0;i<4;i++) {
                    V center=z[i].pos+z[i].vel*glide[j];
                    center.x=limit(center.x,300,11700); center.y=limit(center.y,300,7700);
                    double d=(b.pos()-center).len()-travel[j]-500;
                    if(i<2) blueGap=std::min(blueGap,d); else redGap=std::min(redGap,d);
                    if(times[i]>31 && j>=z[i].cd && d<=0) {
                        times[i]=j-0.45*limit(-d/330,0,1); points[i]=b.pos();
                    }
                }
                line=advance(b); ends=j+1;
                if(line || (times[0]<31 && times[1]<31 && times[2]<31 && times[3]<31)) break;
            }
            int ours=times[0]<=times[1]?0:1;
            double us=times[ours],op=std::min(times[2],times[3]);
            double adv=limit((op-us)/5,-1,1);
            value=0.52*adv-0.027*std::min(us,20.0)
                +0.000045*points[ours].x;
            if(us<=0 && op>0) {
                value+=0.76;
                if(op>1.5) value+=0.50*std::max(0.,finish_value(g,ours));
            }
            if(op<=0 && us>0) value-=0.78;
            if(line==-1 && us>=ends) value-=2.4+0.001*limit(blueGap,0,600);
            if(line==1 && op>=ends) value+=2.4+0.001*limit(redGap,0,600);
        }
        value-=0.00175*(a-planned).len();
        if(value>best) {best=value;bestMove=a;}
    };
    test(planned);
    test({0,0});
    for(int a=0;a<360;a+=15) test(accelerate(heading[a]*40));
    return bestMove;
}

struct Outgoing {
    V points[29];
    double control[29]{};
    int length=0,goal=0;
    double nominal=0;
    Kick kick;
};
using WaitingCenters=std::array<std::array<V,30>,2>;
void waiting_centers(WaitingCenters& out,int i,V a) {
    for(int n=1;n<=29;n++) {
        V c=p[i].pos+(p[i].vel+a)*glide[n];
        out[i][n]={limit(c.x,300,W-300),limit(c.y,300,H-300)};
    }
}
double danger(const Outgoing& path,const WaitingCenters& c) {
    double margin=1e5, value=-0.4;
    for(int j=0;j<path.length;j++) {
        V q=path.points[j];
        double d=std::min((q-c[0][j+1]).sq(),(q-c[1][j+1]).sq());
        margin=std::min(margin,std::sqrt(d)-travel[j]-495);
        if(path.control[j]>0) {
            double prob=chance((margin+125)/620);
            double v=prob*path.control[j]-(1-prob)*0.21;
            value=std::max(value,v);
        }
        if(margin<-790) return value;
    }
    if(path.goal==-1) {
        double prob=chance((margin+100)/590);
        value=std::max(value,prob*(1.11-0.002*path.length)-(1-prob)*0.13);
    }
    return value;
}
// Our first step must be chosen before their kick is revealed. Compare the
// two defenders' moves jointly across shots, dribbles, and passes.
void defend_release(int kicker,int chaser,V moves[2]) {
    Outgoing paths[250];
    int size=0;
    WaitingCenters c;
    for(int i=0;i<2;i++) waiting_centers(c,i,moves[i]);
    auto add=[&](Kick k) {
        Outgoing& path=paths[size++];
        path.kick=k;
        Ball s{ball.x,ball.y,k.x,k.y};
        int first=100;
        for(int n=1;n<=29;n++) {
            s.x+=s.vx; s.y+=s.vy;
            if(n==1) first_touch(s,kicker,lastAccel[kicker]);
            path.goal=walls(s);
            if(path.goal) break;
            V q=s.pos();
            path.points[path.length++]=q;
            for(int i=2;i<4;i++) {
                if(n<(i==kicker?6:p[i].cd) || n>first+3) continue;
                if(gap(i,n,q)<-25) {
                    first=std::min(first,n);
                    path.control[n-1]=0.29+0.000037*(W-q.x)-0.0025*n
                                      +0.05*chance((3000-q.x)/1600);
                }
            }
        }
        path.nominal=danger(path,c);
    };
    for(int bank=-1;bank<=1;bank++) {
        double wall=bank<0?150:7850;
        for(int y=2530;y<5500;y+=190) {
            double to=bank ? wall+(wall-y)/0.8:y;
            add(vector_kick({-double(ball.x)-160,to-ball.y},800));
        }
    }
    for(int a=0;a<360;a+=6) add(vector_kick(heading[a],800));
    for(int speed:{210,350,520,670}) for(int a=0;a<360;a+=12) add(vector_kick(heading[a],speed));
    int rank[250];
    for(int j=0;j<size;j++) rank[j]=j;
    std::sort(rank,rank+size,[&](int a,int b){return paths[a].nominal>paths[b].nominal;});
    int selected[30],count=0;
    for(int j=0;j<size && count<30;j++) {
        const Outgoing& row=paths[rank[j]];
        bool duplicate=false;
        for(int u=0;u<count;u++) {
            Kick k=paths[selected[u]].kick;
            int dx=k.x-row.kick.x,dy=k.y-row.kick.y;
            if(dx*dx+dy*dy<75*75) {duplicate=true;break;}
        }
        if(!duplicate) selected[count++]=rank[j];
    }
    for(int who : {chaser,chaser^1}) {
        V base=moves[who],take=base;
        double lowest=1e9;
        auto test=[&](V a) {
            waiting_centers(c,who,a);
            double maxRisk=-1e9,mean=0,normalizer=0;
            for(int u=0;u<count;u++) {
                const Outgoing& row=paths[selected[u]];
                double risk=danger(row,c);
                maxRisk=std::max(maxRisk,risk);
                double w=1./(3+u);
                mean+=w*risk; normalizer+=w;
            }
            double loss=0.61*maxRisk+0.39*mean/normalizer+0.00023*(a-base).len();
            if(loss<lowest) {lowest=loss;take=a;}
        };
        test(base); test({0,0});
        for(int d=0;d<360;d+=24) test(accelerate(heading[d]*40));
        moves[who]=take;
        waiting_centers(c,who,take);
    }
}

Command decide() {
    protect=score>against ? limit((760.-remaining)/600.+0.28*(score-against-1),0,1):0;
    urgency=score<against ? limit((390.-remaining)/320.,0,1):0;
    make_reach();
    Route path; path.predict(ball);
    Intercept it[4];
    for(int i=0;i<4;i++) it[i]=intercept(path,i,p[i].cd);
    forecast_motion(it);
    int shooter=-1;
    if(it[0].t==0) shooter=0;
    if(it[1].t==0 && (shooter<0 || p[1].pos.x<p[0].pos.x)) shooter=1;
    Command a;
    V plannedRun{};
    if(shooter>=0) {
        Choice shot=select_kick(shooter);
        bool kicks=shot.kick.x || shot.kick.y;
        plannedRun=shot.run;
        if(idx==shooter) { a.kx=shot.kick.x; a.ky=shot.kick.y; }
        if(kicks) {
            Ball out=ball; out.vx=shot.kick.x; out.vy=shot.kick.y;
            path.predict(out);
            for(int i=0;i<4;i++) it[i]=intercept(path,i,i==shooter?6:p[i].cd);
        }
    }
    int chaser=(it[0].t<it[1].t || (it[0].t==it[1].t && it[0].gap<it[1].gap)) ? 0:1;
    if(it[0].t>N && it[1].t>N) chaser=(it[0].gap<it[1].gap)?0:1;
    int opp=it[2].t<=it[3].t?2:3;
    V threat=it[opp].point;
    double backX=limit(0.20*threat.x+200,430,2700);
    if(it[chaser].t+4<it[opp].t) backX=limit(0.37*threat.x,650,4500);
    double backY=MID+(threat.y-MID)*backX/std::max(950.0,threat.x);
    V guard{backX,limit(backY,2830,5170)};
    V support=guard;
    double advantage=it[opp].t-it[chaser].t;
    if(path.goal>=0 && it[chaser].t<=26) {
        V next=it[chaser].point;
        double attack=limit((advantage+1.0+2.1*urgency)/7.0,0,1);
        double x=limit(2100+0.70*next.x,3000,9600);
        x=x*(1-protect)+limit(900+0.50*next.x,2200,6600)*protect;
        double y=limit(MID-0.38*(next.y-MID),2500,5500);
        support=guard*(1-attack)+V{x,y}*attack;
    }
    double homeTime[2];
    for(int i=0;i<2;i++) homeTime[i]=(p[i].pos+p[i].vel*4.0-guard).len();
    int keeper=homeTime[0]<homeTime[1]?0:1;
    bool emergency=path.goal==-1 && it[opp].t>=std::min(path.end,it[chaser].t);
    if(!emergency && chaser==keeper && it[opp].t<=it[keeper].t+2
       && homeTime[keeper^1]>1200 && (it[keeper].point-guard).len()>1000)
        chaser=keeper^1;
    auto positional_move=[&](int i) {
      V move;
      if(i==chaser || (emergency && it[i].t<=path.end)) {
        V q=it[i].point;
        if(!emergency && it[opp].t+1<it[i].t) {
            q=threat+(V{0,MID}-threat).unit()*440;
            if((q-p[i].pos).len()<550) move=settle(i,q);
            else move=run_to(i,q,std::clamp(it[opp].aim+2,4,18));
        } else move=run_to(i,q,it[i].aim);
      } else move=cover(i,threat,it[opp].t,support);
      return move;
    };
    V move=positional_move(idx);
    if(shooter<0 && it[opp].t==0) {
        V pair[2];
        pair[idx]=move; pair[idx^1]=positional_move(idx^1);
        defend_release(opp,chaser,pair);
        move=pair[idx];
    }
    if(idx==shooter) move=plannedRun;
    else if(shooter<0) move=contact_move(idx,move);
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
