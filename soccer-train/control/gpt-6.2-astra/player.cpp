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
Kick capped(int x,int y);
Kick vector_kick(V d,int power);
struct Reach { V center; };
struct Intercept { int t; V point; double gap; int aim; };
std::array<double,N+1> glide{},travel{};
std::array<V,360> heading{};
Kick polar[801][360];
V fullRun[360];
int rolloutFrames=0;
Reach reach[4][N+1];
Player p[4];
Player previous[4];
V lastAccel[4], anticipated[4][N+1];
bool measured[4];
bool kickoff;
Ball ball;
int idx,tick,remaining,score,against,msg;
int boardEpoch=0;
double protect,urgency;
bool deadline=false;
int simulatedTime=0;
std::array<double,45> flightSquared{};

void init() {
    for(int n=1,v=800,distance=0;n<int(flightSquared.size());n++,v=v*97/100) {
        distance+=v;
        flightSquared[n]=double(distance)*distance;
    }
    for (int t=1;t<=N;t++) {
        glide[t]=1+0.9*glide[t-1];
        travel[t]=travel[t-1]+39.0*glide[t];
    }
    for (int i=0;i<360;i++) {
        heading[i]={std::cos(i*PI/180),std::sin(i*PI/180)};
        fullRun[i]={std::round(40*heading[i].x),std::round(40*heading[i].y)};
        for(int speed : {65,135,185,205,210,230,275,315,350,400,410,420,435,458,
                         520,535,600,625,650,665,670,800})
            polar[speed][i]=vector_kick(heading[i],speed);
    }
}

void rebuild_reach() {
    ++boardEpoch;
    for(int i=0;i<4;i++) for(int t=0;t<=N;t++) {
        V c=p[i].pos+p[i].vel*glide[t];
        V next=c+lastAccel[i]*(0.75*glide[t]);
        anticipated[i][t]={limit(next.x,300,W-300),limit(next.y,300,H-300)};
        c.x=limit(c.x,300,W-300); c.y=limit(c.y,300,H-300);
        reach[i][t]={c};
    }
}
void make_reach() {
    kickoff=ball.x==6000 && ball.vx==0 && ball.vy==0 && p[0].vel.sq()+p[2].vel.sq()==0
        && p[1].pos.x==2000 && p[3].pos.x==10000 && p[2].pos.x-p[0].pos.x==2000
        && (p[0].pos.x==4500 || p[0].pos.x==5500);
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
V contain_runner(const Player& defender,const Player& attacker,V source,int release,int arrival,V goal) {
    release=std::clamp(release,0,22);
    V inward=(goal-source).unit();
    V run=(source-attacker.pos-attacker.vel*glide[release]).unit();
    double friction=1-0.10*glide[release];
    V velocity=attacker.vel*friction+run*(352*(1-friction));
    V course=(inward*0.87+velocity*(0.43/350.)).unit();
    int lead=std::clamp(arrival-release-1,0,10);
    V q;int horizon=1;
    for(int k=0;k<=lead;k++) {
        q=source+inward*390+course*std::min(230.*k,0.62*(goal-source).len());
        q.x=limit(q.x,350,W-350);q.y=limit(q.y,380,H-380);
        horizon=std::clamp(release+k,1,N);
        V center=defender.pos+defender.vel*glide[horizon];
        if((q-center).len()<=travel[horizon]+430) break;
    }
    if((q-defender.pos).len()<470)
        return accelerate((q-defender.pos)*0.14-defender.vel*0.88);
    horizon=std::clamp(horizon+1,3,23);
    return accelerate(q-defender.pos-defender.vel*glide[horizon]);
}
constexpr int MODELS=18;
struct MotionHistory {
    double error[4][MODELS]{};
    int examples[4]{};
    V forecasts[MODELS];
    int role=-1;
};
MotionHistory history[2];
int preferredHome[2][2]={{9,9},{9,9}};
double homeTrust[2][2]={};
V away_home(int model,V ref) {
    double dist=W-ref.x;
    double depth=1000,yWeight=0;
    switch(model) {
        case 6: depth=450; break;
        case 7: depth=1000; break;
        case 8: depth=1800; break;
        case 9: depth=limit(0.15*dist+150,420,1950); break;
        case 10: depth=limit(0.29*dist,550,3500); break;
        case 11: depth=limit(0.47*dist,650,5300); break;
        case 12: depth=limit(0.68*dist,600,7600); break;
        case 14: depth=limit(0.52*dist+650,1500,7200); break;
        case 15: depth=limit(0.70*dist+2100,3000,9600); break;
        case 16: depth=limit(0.86*dist+1550,2500,10800); break;
        default: depth=1000;
    }
    if(model!=17) yWeight=model>=14?-0.38:depth/std::max(900.,dist);
    return {W-depth,limit(MID+(ref.y-MID)*yWeight,2100,5900)};
}
struct Opening {
    bool ours;
    double ys[3];
    V motion[2];
};
std::vector<Opening> openings;
Opening observedOpening{};
bool recordingOpening=false;

void forecast_motion(const Intercept it[4]) {
    if(recordingOpening && !kickoff) {
        for(int j=0;j<2;j++) observedOpening.motion[j]=lastAccel[j+2];
        openings.push_back(observedOpening);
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
        for(int m=6;m<MODELS;m++) f[m]=settle(i,away_home(m,ours?threat:it[front].point));
        f[13]={0,0};
        for(int context=0;context<2;context++) {
            int role=2+context, bestModel=9;
            for(int m=6;m<MODELS;m++) if(m!=13 && h.error[role][m]<h.error[role][bestModel])
                bestModel=m;
            preferredHome[j][context]=bestModel;
            homeTrust[j][context]=0.80*limit(h.examples[role]/34.,0,1)
                *limit(1.40-h.error[role][bestModel]/2800.,0.25,1);
        }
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
void shorten(int& x,int& y,int m);
void resolve_bodies(const Body moved[4],Body z[4]);
void push_ball(Ball& b,const Ball& before,const Body& body) {
    int dx=before.x-body.x,dy=before.y-body.y,d2=dx*dx+dy*dy;
    if(d2>=202500) return;
    if(!d2) { dy=1;d2=1; }
    int d=int(std::sqrt(double(d2))),pen=451-d;
    b.x+=pen*dx/d; b.y+=pen*dy/d;
    long long dot=(before.vx-body.vx)*dx+(before.vy-body.vy)*dy;
    if(dot<0) {
        b.vx-=int(3*dot*dx/(2*d2)); b.vy-=int(3*dot*dy/(2*d2));
    }
}
struct FirstFrame { int epoch; Body bodies[4]; };
FirstFrame frameCache[4][81][81];
void first_touch(Ball& b,int shooter,V ownA) {
    int ix=std::clamp(int(ownA.x),-40,40),iy=std::clamp(int(ownA.y),-40,40);
    FirstFrame& f=frameCache[shooter][ix+40][iy+40];
    if(f.epoch!=boardEpoch) {
        Body moved[4];
        for(int i=0;i<4;i++) {
            int ax=i==shooter?ix:int(lastAccel[i].x);
            int ay=i==shooter?iy:int(lastAccel[i].y);
            shorten(ax,ay,40);
            int vx=int(p[i].vel.x)+ax,vy=int(p[i].vel.y)+ay;
            moved[i]={int(p[i].pos.x)+vx,int(p[i].pos.y)+vy,vx,vy};
        }
        resolve_bodies(moved,f.bodies);
        f.epoch=boardEpoch;
    }
    Ball before=b;
    for(const Body& body:f.bodies) push_ball(b,before,body);
}
void outgoing_route(Route& path,Ball b,int shooter,V run) {
    path.end=N;path.goal=0;path.state[0]=b;
    for(int t=1;t<=N;t++) {
        b.x+=b.vx;b.y+=b.vy;
        if(t==1) first_touch(b,shooter,run);
        path.goal=walls(b);path.state[t]=b;
        if(path.goal) {path.end=t;break;}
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
double time_cost(V q,int left) {
    if(!deadline) return 0;
    double dy=std::max(0.,std::abs(q.y-MID)-1000);
    double dx=W-q.x,sq=dx*dx+dy*dy;
    int steps=int(std::upper_bound(flightSquared.begin(),flightSquared.end(),sq)-flightSquared.begin());
    int slack=left-steps;
    if(slack>=5) return 0;
    if(slack<0) return (score<against?0.91:0.60)+0.018*std::min(8,-slack);
    return (score<against?0.076:0.052)*(5-slack);
}
double terminal_value() {return score<against?-0.79:0.055;}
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
           -0.035*std::abs(q.y-MID)/4000-time_cost(q,remaining-simulatedTime-t);
}
double exposed_transition(const Player& left,const Player& right,V next) {
    double rear=std::max(left.pos.x+3.5*left.vel.x,right.pos.x+3.5*right.vel.x);
    double advanced=limit((W-rear-1750)/4100.,0,1);
    double solo=limit((next.x-rear+150)/1900.,0,1);
    return std::max(advanced,0.82*solo);
}

struct Choice {
    Kick kick;
    double value=-1e20;
    V run{};
    int receiver=-1,delay=0;
    V receivingPoint{};
    int receivingTime=0;
};
double rate_finish(int shooter,Kick k,V a) {
    Ball s=ball;
    s.vx=k.x; s.vy=k.y;
    double margin=1e5,loss=-0.30;
    int horizon=deadline?std::min(36,remaining-simulatedTime):36;
    for(int n=1;n<=horizon;n++) {
        s.x+=s.vx; s.y+=s.vy;
        if(n==1) first_touch(s,shooter,a);
        int goal=walls(s);
        if(goal) {
            if(goal<0) break;
            double prob=chance((margin+110)/590);
            double gain=1.14;
            if(deadline && score<against) gain+=0.20*limit((23.-horizon)/17.,0,1);
            return prob*(gain-0.002*n)+(1-prob)*(loss+0.065);
        }
        V q=s.pos();
        if((p[2].cd>n)==(p[3].cd>n)) {
            double sq=std::min((q-anticipated[2][n]).sq(),(q-anticipated[3][n]).sq());
            double d=std::sqrt(sq)-travel[n-1]-(p[2].cd>n?360:500);
            if(d<margin) { margin=d; loss=handover(q); }
        } else {
            for(int i=2;i<4;i++) {
                double d=(q-anticipated[i][n]).len()-travel[n-1]-(p[i].cd>n?360:500);
                if(d<margin) {margin=d;loss=handover(q);}
            }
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
        Kick k=polar[800][a];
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
        Kick k=polar[speed][ang];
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
    int horizon=deadline?std::min(42,remaining-simulatedTime):42;
    for(int t=1;t<=horizon;t++) {
        b.x+=b.vx; b.y+=b.vy;
        if(t==1) first_touch(b,shooter,firstA);
        int goal=walls(b);
        V q=b.pos();
        double en;
        if((p[2].cd<=t && p[3].cd<=t) && !goal) {
            double d=std::min((q-anticipated[2][t]).sq(),(q-anticipated[3][t]).sq());
            en=std::sqrt(d)-travel[t-1]-500;
        } else en=std::min(enemy_gap(2,t,q,goal!=0),enemy_gap(3,t,q,goal!=0));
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
        if(deadline && t==horizon && !reached) best=std::max(best,terminal_value());
        if((worst<-950 && reached) || (worst<-580 && best>0.22)) {
            break;
        }
    }
    return best;
}

soccer::Game snapshot() {
    soccer::Game g;
    g.t=simulatedTime;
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
template<int a,int b> void player_corner(Body& z,int c) {
    int pen=424-(a*z.x+b*z.y-c);
    if(pen<=0) return;
    z.x+=a*((pen+1)/2); z.y+=b*((pen+1)/2);
    int dot=a*z.vx+b*z.vy;
    if(dot<0) { z.vx-=dot*a/2; z.vy-=dot*b/2; }
}
void player_walls(Body& z) {
    if(z.x<300) { z.x=300; z.vx=std::max(0,z.vx); }
    if(z.x>W-300) { z.x=W-300; z.vx=std::min(0,z.vx); }
    if(z.y<300) { z.y=300; z.vy=std::max(0,z.vy); }
    if(z.y>H-300) { z.y=H-300; z.vy=std::min(0,z.vy); }
    if(z.x<1425 || z.x>W-1425) {
        player_corner<1,1>(z,1000); player_corner<-1,1>(z,1000-W);
        player_corner<1,-1>(z,1000-H); player_corner<-1,-1>(z,1000-W-H);
    }
}
void shorten(int& x,int& y,int m) {
    int s=x*x+y*y;
    if(s>m*m) { int d=int(std::sqrt(double(s))); x=x*m/d; y=y*m/d; }
}
void resolve_bodies(const Body moved[4],Body z[4]) {
    std::copy(moved,moved+4,z);
    for(int i=0;i<4;i++) for(int j=i+1;j<4;j++) {
        const Body& a=moved[i]; const Body& o=moved[j];
        int dx=o.x-a.x,dy=o.y-a.y,d2=dx*dx+dy*dy;
        if(d2>=360000) continue;
        int pen=601;
        if(!d2) {
            dx=a.vx-o.vx;dy=a.vy-o.vy;
            if(!dx && !dy) { if(i/2!=j/2) dx=1; else dy=1; }
            d2=dx*dx+dy*dy;
        } else pen-=int(std::sqrt(double(d2)));
        int d=int(std::sqrt(double(d2)));
        int sx=pen*dx/(2*d),sy=pen*dy/(2*d);
        z[i].x-=sx;z[i].y-=sy;z[j].x+=sx;z[j].y+=sy;
        long long dot=(o.vx-a.vx)*dx+(o.vy-a.vy)*dy;
        if(dot<0) {
            int jx=int(3*dot*dx/(4*d2)),jy=int(3*dot*dy/(4*d2));
            z[i].vx+=jx;z[i].vy+=jy;z[j].vx-=jx;z[j].vy-=jy;
        }
    }
    for(int i=0;i<4;i++) player_walls(z[i]);
}
// Forecast frames use the fixed competition dimensions. A goal ends the
// branch immediately, so kickoff bookkeeping is outside this inner loop.
int forecast_step(soccer::Game& g,const soccer::Action act[4]) {
    ++rolloutFrames;
    Body moved[4],z[4];
    Ball b{int(g.bx),int(g.by),int(g.bvx),int(g.bvy)};
    bool kicks=false;
    int kx=0,ky=0;
    for(int i=0;i<4;i++) {
        int x=int(g.px[i]),y=int(g.py[i]),vx=int(g.pvx[i]),vy=int(g.pvy[i]);
        int ax=int(act[i].ax),ay=int(act[i].ay),sx=int(act[i].kx),sy=int(act[i].ky);
        if(i>=2) {ax=-ax;sx=-sx;}
        int dx=b.x-x,dy=b.y-y;
        if((sx || sy) && !g.cd[i] && dx*dx+dy*dy<=250000) {
            shorten(sx,sy,800); kx+=sx;ky+=sy;kicks=true;g.cd[i]=5;
        } else if(g.cd[i]) --g.cd[i];
        shorten(ax,ay,40);
        vx+=ax;vy+=ay;
        moved[i]={x+vx,y+vy,vx,vy};
    }
    if(kicks) {shorten(kx,ky,800);b.vx=kx;b.vy=ky;}
    b.x+=b.vx;b.y+=b.vy;
    resolve_bodies(moved,z);
    Ball before=b;
    for(int i=0;i<4;i++) {
        const Body& body=z[i];
        push_ball(b,before,body);
        g.px[i]=body.x;g.py[i]=body.y;
        g.pvx[i]=body.vx*9/10;g.pvy[i]=body.vy*9/10;
    }
    int goal=walls(b);
    g.bx=b.x;g.by=b.y;g.bvx=b.vx;g.bvy=b.vy;
    ++g.t;
    return goal==0 ? -1 : goal==1 ? 0:1;
}
// Estimate the best finish available at a possible second touch.
double finish_value(const soccer::Game& g,int who) {
    V origin{double(g.bx),double(g.by)};
    V center[2][31];
    Player shooter=read_player(g,who);
    V nearShooter[3]={{},shooter.pos+shooter.vel*glide[1],shooter.pos+shooter.vel*glide[2]};
    int earliest=1+int((W-std::max(1450.,origin.x))/802.);
    double upper=1.09-0.002*std::max(1,earliest);
    for(int j=0;j<2;j++) {
        Player op=read_player(g,j+2);
        for(int n=1;n<=30;n++) {
            V c=op.pos+op.vel*glide[n];
            center[j][n]={limit(c.x,300,W-300),limit(c.y,300,H-300)};
        }
    }
    double best=-1;
    int horizon=deadline?std::min(30,remaining-int(g.t)):30;
    auto try_shot=[&](Kick k) {
        if(best>=upper) return;
        Ball s{int(g.bx),int(g.by),k.x,k.y};
        double margin=2e4;
        for(int n=1;n<=horizon;n++) {
            int goal=advance(s);
            if(goal) {
                if(goal>0) best=std::max(best,chance((margin+90)/650)*(1.09-0.002*n));
                break;
            }
            V q=s.pos();
            if(n<=2) {
                if((q-nearShooter[n]).sq()<414*414) return;
            }
            double dist=std::min((q-center[0][n]).sq(),(q-center[1][n]).sq());
            margin=std::min(margin,std::sqrt(dist)-travel[n-1]-495);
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
    for(int a=0;a<360;a+=10) try_shot(polar[800][a]);
    return best;
}

// Both teams give chase until the first new kick opportunity. A free ball
// uses integer physics, including body deflections and the five dead ticks.
struct Recovery {
    soccer::Game game;
    std::array<V,4> accel{};
    int owner=-1,at=0;
    double finish=-2;
};
void install(const soccer::Game& g,const std::array<V,4>& accelerations) {
    simulatedTime=int(g.t);
    for(int i=0;i<4;i++) { p[i]=read_player(g,i); lastAccel[i]=accelerations[i]; }
    ball={int(g.bx),int(g.by),int(g.bvx),int(g.bvy)};
    rebuild_reach();
}
double continuation(const Offer& off,int shooter,const soccer::Game& initial,Recovery* recovery=nullptr,
                    bool alternate=false) {
    soccer::Game g=initial;
    const int horizon=std::min(30,off.at+7);
    Ball trace[64];
    int traceGoal[64],traceTail=-1;
    for(int step=0;step<=horizon;step++) {
        Player pl[4];
        for(int i=0;i<4;i++) pl[i]=read_player(g,i);
        V here{double(g.bx),double(g.by)};
        if(step>0) {
            if(deadline && g.t>=remaining) return terminal_value();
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
                if(recovery && !enemy) recovery->finish=shot;
                double positional=0.41+(here.x-6000)*0.000042-time_cost(here,remaining-int(g.t));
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
                else if(alternate && i>=2) {
                    V q=p[i].pos.x>p[i^1].pos.x ? V{W-900.,MID}:here;
                    a=accelerate(a*0.45+settle(i,q)*0.55);
                }
                act[i].ax=int(i<2?a.x:-a.x); act[i].ay=int(a.y);
            }
            act[shooter].kx=off.k.x; act[shooter].ky=off.k.y;
        } else {
            Ball b{int(g.bx),int(g.by),int(g.bvx),int(g.bvy)};
            if(traceTail<step || trace[step].x!=b.x || trace[step].y!=b.y ||
               trace[step].vx!=b.vx || trace[step].vy!=b.vy) {
                trace[step]=b;traceTail=step;
            }
            int times[4]={35,35,35,35};
            V targets[4]={here,here,here,here};
            for(int n=1;n<=33;n++) {
                int k=step+n;
                if(k>traceTail) {
                    trace[k]=trace[k-1];
                    traceGoal[k]=advance(trace[k]);
                    traceTail=k;
                }
                V q=trace[k].pos();
                for(int i=0;i<4;i++) if(times[i]==35 && n>=pl[i].cd) {
                    V c=pl[i].pos+pl[i].vel*glide[n];
                    c.x=limit(c.x,300,W-300); c.y=limit(c.y,300,H-300);
                    targets[i]=q;
                    double r=travel[n]+490;
                    if((q-c).sq()<=r*r) times[i]=n;
                }
                if(traceGoal[k] || (times[0]<35 && times[1]<35 && times[2]<35 && times[3]<35)) break;
            }
            int ours=times[0]<=times[1]?0:1;
            int theirs=times[2]<=times[3]?2:3;
            V guard[2];
            for(int team=0;team<2;team++) {
                int candidate=team?theirs:ours, rival=team?ours:theirs;
                V src=targets[rival];
                double dist=team?W-src.x:src.x;
                double depth=limit(0.20*dist+200,430,2700);
                guard[team]={team?W-depth:depth,
                             limit(MID+(src.y-MID)*depth/std::max(950.,dist),2830,5170)};
                V home=guard[team];
                int deep=(pl[2*team].pos+pl[2*team].vel*4-home).len()<
                         (pl[2*team+1].pos+pl[2*team+1].vel*4-home).len()?2*team:2*team+1;
                if((!alternate || team==0) && candidate==deep && times[rival]<=times[candidate]+2 &&
                   (pl[deep^1].pos+pl[deep^1].vel*4-home).len()>1200 &&
                   (targets[deep]-home).len()>1000) {
                    if(team) theirs^=1; else ours^=1;
                }
            }
            for(int i=0;i<4;i++) {
                V a;
                int team=i/2,our=team?theirs:ours,other=team?ours:theirs;
                V theirPoint=targets[other],ownPoint=targets[our];
                if(i==ours || i==theirs) {
                    if((!alternate || team==0) && times[other]+1<times[i]) {
                        V goal{team?double(W):0.,MID};
                        if(team==0) a=contain_runner(pl[i],pl[other],theirPoint,times[other],times[i],goal);
                        else {
                            V q=theirPoint+(goal-theirPoint).unit()*440;
                            int n=std::clamp(times[other]+2,4,18);
                            a=accelerate(q-pl[i].pos-pl[i].vel*glide[n]);
                        }
                    } else a=accelerate(targets[i]-pl[i].pos-pl[i].vel*glide[times[i]]);
                } else {
                    V home=guard[team];
                    double advantage=times[other]-times[our];
                    if(team==0) {
                        double w=limit((advantage+1.)/7,0,1);
                        w*=1-0.35*exposed_transition(pl[2],pl[3],ownPoint);
                        V outlet{limit(2100+0.70*ownPoint.x,3000,9600),
                                 limit(MID-0.38*(ownPoint.y-MID),2500,5500)};
                        home=home*(1-w)+outlet*w;
                    } else {
                        int context=times[other]+1<times[our];
                        V ref=context?theirPoint:ownPoint;
                        V fitted=away_home(preferredHome[i-2][context],ref);
                        V normal=away_home(9,theirPoint);
                        double w=homeTrust[i-2][context];
                        home=normal*(1-w)+fitted*w;
                        if(alternate) {
                            double dist=W-theirPoint.x;
                            double depth=limit(0.10*dist+165,360,1350);
                            home={W-depth,MID+(theirPoint.y-MID)*depth/std::max(900.,dist)};
                        }
                    }
                    a=accelerate((home-pl[i].pos)*0.14-pl[i].vel*0.95);
                }
                act[i].ax=int(i<2?a.x:-a.x); act[i].ay=int(a.y);
            }
        }
        if(recovery) for(int i=0;i<4;i++)
            recovery->accel[i]={double(i<2?act[i].ax:-act[i].ax),double(act[i].ay)};
        int goal=forecast_step(g,act);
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
    double best=rec.finish*1.06-0.06;
    if(best>0.98) return best;
    auto sample=[&](Kick k) {
        Offer& off=options[count++];
        off.k=k; off.base=kick_value(k,owner,off);
        best=std::max(best,off.shot);
    };
    int stride=rolloutFrames>480?24:16;
    for(int power : {185,315,458,625,800}) for(int a=0;a<360;a+=stride)
        sample(polar[power][a]);
    Player mate=p[owner^1];
    for(int n : {5,11,18}) {
        V d=mate.pos+mate.vel*glide[n]-ball.pos();
        sample(vector_kick(d,int(limit(d.len()/(0.93*n),100,800))));
    }
    std::sort(options,options+count,[](const Offer& a,const Offer& b){return a.base>b.base;});
    V tested[3];
    int ntest=0;
    int limitTests=rolloutFrames>640?0:rolloutFrames>460?1:3;
    for(int j=0;j<count && ntest<limitTests;j++) {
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
    struct Carry { Recovery next; double rank=-2,safe=0; V move; };
    Carry cases[12];
    for(int mode=0;mode<12;mode++) {
        static constexpr int angles[]={0,28,55,90,140,180,220,270,305,332};
        soccer::Game g=initial;
        V first;
        double nearest=1e6;
        for(int n=1;n<=7;n++) {
            if(deadline && g.t>=remaining) break;
            V q{double(g.bx),double(g.by)},bv{double(g.bvx),double(g.bvy)};
            Player carrier=read_player(g,who);
            V drive;
            if(mode<10) drive=fullRun[angles[mode]];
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
            int goal=forecast_step(g,act);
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
            double field=0.40+(q.x-6000)*0.000042-time_cost(q,remaining-int(g.t));
            double safety=chance((nearest+150)/510);
            double future=std::max(field,0.97*s-0.035);
            double v=safety*future+(1-safety)*handover(q)-0.012*n-0.042;
            if(v>best) {best=v; bestRun=first;}
            double potential=v+0.055*limit((q.x-ball.x)/850.,-1,1);
            if(safety>0.70 && potential>cases[mode].rank) {
                auto& c=cases[mode];
                c.rank=potential;c.safe=safety;c.move=first;
                c.next.game=g;c.next.owner=who;c.next.at=n;
                c.next.finish=s;
                for(int i=0;i<4;i++) c.next.accel[i]={double(i<2?act[i].ax:-act[i].ax),double(act[i].ay)};
            }
        }
    }
    std::sort(cases,cases+12,[](const Carry& a,const Carry& b){return a.rank>b.rank;});
    std::array<V,4> original;
    std::copy(lastAccel,lastAccel+4,original.begin());
    bool opening=kickoff;
    V checked[3];int used=0;
    for(const Carry& c:cases) {
        if(used==3 || c.next.owner<0 || rolloutFrames>630) break;
        V at{double(c.next.game.bx),double(c.next.game.by)};
        bool duplicate=false;
        for(int j=0;j<used;j++) if((checked[j]-at).sq()<150*150) duplicate=true;
        if(duplicate) continue;
        checked[used++]=at; kickoff=false; install(c.next.game,c.next.accel);
        double after=following_play(c.next);
        double v=c.safe*(0.028+0.98*after)+(1-c.safe)*handover(at)-0.010*c.next.at-0.028;
        if(v>best) {best=v;bestRun=c.move;}
    }
    if(used) {kickoff=opening; install(initial,original);}
    if(best>pick.value) pick={{0,0},best,bestRun};
}
Choice select_kick(int shooter) {
    rolloutFrames=0;
    Choice flowing;
    if(ball.vx!=0 || ball.vy!=0) {
        Route flight; flight.predict(ball);
        if(flight.goal>0 && flight.end<=remaining) {
            for(int angle=0;angle<360;angle+=45) {
                V a=fullRun[angle];
                double value=rate_finish(shooter,{ball.vx,ball.vy},a)+0.004;
                if(value>flowing.value) flowing={{0,0},value,a};
            }
            if(flowing.value>1.085) return flowing;
        }
    }
    Choice clearance=run_out_clock(shooter);
    if(clearance.value>1.4) return clearance;
    Choice direct=shooting_options(shooter);
    if(direct.value>1.073) return direct;
    Choice pick;
    Offer offers[850];
    int size=0;
    auto test=[&](Kick k) {
        Offer& off=offers[size++];
        off.k=k;
        double v=kick_value(k,shooter,off);
        off.base=v;
        if(v>pick.value) pick={k,v,kick_run(shooter,k)};
    };
    for(int y=2620;y<=5380;y+=62) test(vector_kick({double(W-ball.x),double(y-ball.y)},800));
    for(int a=0;a<360;a+=2) test(polar[800][a]);
    for(int speed : {665,535,435,350,275,205,135,65}) for(int a=0;a<360;a+=8) test(polar[speed][a]);
    for(int r=0;r<2;r++) {
        V goal=(V{W,MID}-p[r].pos).unit(),across{-goal.y,goal.x};
        V near=p[(p[r].pos-p[2].pos).sq()<(p[r].pos-p[3].pos).sq()?2:3].pos;
        V away=(p[r].pos-near).unit();
        V directions[]={goal,(goal+across*0.85).unit(),(goal-across*0.85).unit(),
                        p[r].vel.unit(),(goal+away*1.2).unit()};
        for(int n : {6,9,13,18,24}) {
            double glideBall=(1-std::pow(0.97,n))/0.03;
            for(V dir:directions) {
                V q=p[r].pos+p[r].vel*glide[n]+dir*(0.81*travel[n]+330);
                q.x=limit(q.x,250,11750);q.y=limit(q.y,250,7750);
                for(int bank=0;bank<=int(n>=13);bank++) {
                    double wall=ball.y+q.y<H?150:7850;
                    double y=bank ? wall+(wall-q.y)/0.8 : q.y;
                    V delta{q.x-ball.x,y-ball.y};
                    if(delta.len()>glideBall*855) continue;
                    V v=delta*(1./glideBall)+delta.unit()*(0.31*n);
                    test(capped(int(std::round(v.x)),int(std::round(v.y))));
                }
            }
        }
    }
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
    for(int rank=0;rank<std::min(3,used) && rolloutFrames<340;rank++) {
        int j=order[rank];
        if(leaves[j].owner<0 || ratings[j]>0.99) continue;
        V v{double(plans[j].k.x),double(plans[j].k.y)},dir=v.unit(),perp{-dir.y,dir.x};
        for(V shift : {dir*27,dir*(-27),perp*22,perp*(-22)}) {
            V trial=v+shift;
            Offer off; off.k=capped(int(std::round(trial.x)),int(std::round(trial.y)));
            off.base=kick_value(off.k,shooter,off);
            if(off.receiver<0 || off.safe<0.32 || off.base+0.17<plans[j].base) continue;
            Recovery refined;
            double rating=0.22*off.base+0.78*continuation(off,shooter,initial,&refined);
            if(rating>ratings[j]+0.004) {
                plans[j]=off; leaves[j]=refined; ratings[j]=rating;
            }
        }
    }
    std::sort(order,order+used,[&](int a,int b){return ratings[a]>ratings[b];});
    Recovery alternative[WIDTH];
    double altRating[WIDTH]{},robust[WIDTH]{};
    int shortlist=std::min(used,7);
    for(int rank=0;rank<shortlist;rank++) {
        int j=order[rank];
        const Offer& off=plans[j];
        altRating[j]=0.22*off.base+0.78*continuation(off,shooter,initial,&alternative[j],true);
        robust[j]=0.66*ratings[j]+0.34*altRating[j]-0.08*std::abs(ratings[j]-altRating[j]);
    }
    std::sort(order,order+shortlist,[&](int a,int b){return robust[a]>robust[b];});
    for(int rank=0;rank<std::min(shortlist,5);rank++) {
        int j=order[rank];
        const Offer& off=plans[j];
        const Recovery& rec=leaves[j];
        auto evaluate=[&](const Recovery& state,double v) {
            if(state.owner<0) return v;
            kickoff=false; install(state.game,state.accel);
            double after=following_play(state);
            double prob=0.32+0.68*off.safe;
            double longer=prob*(0.055+0.91*after)+(1-prob)*handover(ball.pos())-0.0035*state.at;
            v=0.34*v+0.66*longer;
            double retain=0.32+0.32*off.safe+0.006*std::min(state.at,25)+0.000006*ball.x;
            if(ball.x<2300) retain-=0.13;
            return (1-0.60*protect)*v+0.60*protect*retain;
        };
        double primary=evaluate(rec,ratings[j]);
        const auto& other=alternative[j];
        double alt=altRating[j];
        if(other.owner>=0 && rank<3) alt=evaluate(other,alt);
        else if(rec.owner>=0 && other.owner==rec.owner)
            alt+=0.70*(primary-ratings[j]);
        double v=0.68*primary+0.32*alt-0.065*std::abs(primary-alt);
        if(v>pick.value) {
            int receiver=rec.owner>=0?rec.owner:off.receiver;
            int at=rec.owner>=0?rec.at:off.at;
            pick={off.k,v,{},receiver,at};
            if(receiver==(shooter^1) && off.receiver==receiver) {
                pick.receivingPoint=off.point;pick.receivingTime=off.at;
            }
        }
    }
    kickoff=wasKickoff; install(initial,original);
    pick.run=kick_run(shooter,pick.kick);
    if(pick.value<-1) pick={offers[0].k,offers[0].base,kick_run(shooter,offers[0].k)};
    consider_carries(shooter,initial,pick);
    return flowing.value>pick.value?flowing:pick;
}

struct Contest {
    Kick kick{},net{};
    V run{};
    bool two=false;
};
Kick capped(int x,int y) {
    int d=int(std::sqrt(double(x*x+y*y)));
    if(d>800) { x=x*800/d; y=y*800/d; }
    return {x,y};
}
Contest contest(int who,int opponent) {
    soccer::Game real=snapshot(),reversed=real;
    std::array<V,4> original,turn;
    for(int i=0;i<4;i++) {
        int j=i^2;
        original[i]=lastAccel[i]; turn[i]={-lastAccel[j].x,lastAccel[j].y};
        reversed.px[i]=W-real.px[j]; reversed.py[i]=real.py[j];
        reversed.pvx[i]=-real.pvx[j]; reversed.pvy[i]=real.pvy[j];
        reversed.cd[i]=real.cd[j];
    }
    reversed.bx=W-real.bx; reversed.bvx=-real.bvx;
    bool closing=deadline;deadline=false;
    install(reversed,turn);
    int theirId=opponent^2;
    Offer opts[175];
    int cnt=0;
    auto scout=[&](Kick k) {
        Offer& o=opts[cnt++]; o.k=k; o.base=kick_value(k,theirId,o);
    };
    for(int power:{230,420,600,800}) for(int ang=0;ang<360;ang+=12)
        scout(polar[power][ang]);
    for(int y=2550;y<=5480;y+=170)
        scout(vector_kick({W+140.-ball.x,y-double(ball.y)},800));
    std::sort(opts,opts+cnt,[](const Offer& a,const Offer& b){return a.base>b.base;});
    install(real,original);deadline=closing;
    struct Hypothesis { Kick k; double weight; };
    Hypothesis enemy[10];
    int hypotheses=0;
    auto add=[&](Kick k,double weight) {
        for(int n=0;n<hypotheses;n++) {
            int x=enemy[n].k.x-k.x,y=enemy[n].k.y-k.y;
            if(x*x+y*y<130*130) { enemy[n].weight+=weight; return; }
        }
        enemy[hypotheses++]={k,weight};
    };
    // Diverse high-rated kicks, plus straight clearances that are hard to lose.
    for(int j=0;j<cnt && hypotheses<4;j++) {
        Kick k{-opts[j].k.x,opts[j].k.y};
        bool fresh=true;
        for(int n=0;n<hypotheses;n++) {
            int dx=enemy[n].k.x-k.x,dy=enemy[n].k.y-k.y;
            if(dx*dx+dy*dy<210*210) fresh=false;
        }
        if(fresh) add(k,hypotheses==0?3.0:1.15);
    }
    add(vector_kick(V{0,MID}-ball.pos(),800),2.2);
    add({-800,0},1.4); add({-580,-545},0.65); add({-580,545},0.65);
    add({0,0},0.60);
    bool both=!p[who^1].cd && (p[who^1].pos-ball.pos()).sq()<=250000;
    int friendlyCount=both?2:1;
    bool twoEnemy=!p[opponent^1].cd && (p[opponent^1].pos-ball.pos()).sq()<=250000;
    int active=twoEnemy?2:1;
    double best=-1e8;
    Contest result;
    if(both) p[who^1].cd=6;
    auto test=[&](Kick own) {
        double avg=0,total=0,worst=2;
        Kick likely{};
        for(int n=0;n<hypotheses;n++) {
            Kick e=enemy[n].k;
            bool fires=e.x || e.y;
            p[opponent].cd=fires?6:0;
            if(twoEnemy) p[opponent^1].cd=fires?6:0;
            Kick net=capped(friendlyCount*own.x+active*e.x,friendlyCount*own.y+active*e.y);
            if(n==0) likely=net;
            Offer off;
            double v=kick_value(net,who,off);
            v+=0.09*net.x/800.;
            worst=std::min(worst,v); avg+=enemy[n].weight*v; total+=enemy[n].weight;
        }
        double caution=0.21+0.21*limit((6500.-ball.x)/6500.,0,1);
        double score=(1-caution)*avg/total+caution*worst;
        if(score>best) { best=score; result={own,likely,kick_run(who,likely),both}; }
    };
    for(int power:{400,650,800}) for(int ang=0;ang<360;ang+=9)
        test(polar[power][ang]);
    for(int n=0;n<hypotheses;n++) {
        Kick e=enemy[n].k;
        for(int y=2770;y<=5220;y+=310) {
            Kick want=vector_kick({W+160.-ball.x,y-double(ball.y)},800);
            test(capped((want.x-active*e.x)/friendlyCount,(want.y-active*e.y)/friendlyCount));
        }
    }
    install(real,original);
    return result;
}

struct ShotLane {
    V points[33];
    int length;
    bool bank;
    Kick initial;
};
// Cover the strongest open shots from the opponent's projected first touch.
// The waiting move is fixed until the ball leaves their foot. Every line may
// then be met with a different, maximally accelerated run.
V cover(int i,V origin,int release,V guard) {
    release=std::max(0,release);
    if(release>19 || origin.x<80) return settle(i,guard);
    ShotLane lanes[94];
    int count=0;
    auto add_lane=[&](Kick k,bool bank,bool screen) {
        if(count>=94) return;
        Ball s{int(origin.x),int(origin.y),k.x,k.y};
        ShotLane& lane=lanes[count];
        for(int n=1;n<=31;n++) {
            int goal=advance(s);
            lane.points[n-1]=s.pos();
            if(!goal) continue;
            if(goal!=-1) return;
            if(screen) for(int j=0;j<count;j++) {
                const Kick& old=lanes[j].initial;
                int dx=k.x-old.x,dy=k.y-old.y;
                if(dx*dx+dy*dy<43*43 && std::abs(n-lanes[j].length)<=1) return;
            }
            lane.bank=bank;lane.length=n;lane.initial=k;
            ++count;
            return;
        }
    };
    for(int bank=-1;bank<=1;bank++) {
        double wall=bank<0?150:7850;
        for(int target=2640;target<=5360;target+=160) {
            double y=bank ? wall+(wall-target)/0.8 : target;
            Kick k=vector_kick({-origin.x,y-origin.y},800);
            add_lane(k,bank!=0,false);
        }
    }
    if(origin.x<5100 && std::abs(origin.y-MID)>650) {
        for(int a=0;a<360;a+=6) add_lane(polar[800][a],true,true);
        for(int a=66;a<=294;a+=9) add_lane(polar[650][a],false,true);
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
                double radius=travel[j]+(j+1==lane.length?450:485);
                double d2=(centers[j]-q).sq();
                if(d2<=(radius-305)*(radius-305)) {clearance=-305; break;}
                double g=std::sqrt(d2)-radius;
                clearance=std::min(clearance,g);
            }
            double danger=limit(clearance+165,-140,2100);
            if(lane.bank) danger=0.92*danger-25;
            highest=std::max(highest,danger);
            avg+=danger;
        }
        double value=0.64*highest+0.36*avg/count
            +0.041*(z.pos+z.vel*3.3-guard).len()+0.045*z.vel.len();
        if(value<best) { best=value; take=first; }
    };
    consider(guard);
    for(double ratio : {0.05,0.17,0.32,0.52,0.73}) {
        double x=limit(origin.x*ratio,320,5400);
        double y=MID+(origin.y-MID)*x/std::max(350.0,origin.x);
        for(double offset : {-630.,0.,630.}) consider({x,limit(y+offset,420,7580)});
    }
    if(origin.x<5500) {
        V aim=(V{0,3000}-origin).unit()+(V{0,5000}-origin).unit();
        if(aim.x<-0.01) for(double x : {315.,660.,1180.}) {
            x=std::min(x,std::max(315.,origin.x*0.75));
            double y=origin.y+(x-origin.x)*aim.y/aim.x;
            consider({x,limit(y,950,7050)});
        }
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
        int goal=forecast_step(g,act);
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
    for(int a=0;a<360;a+=15) test(fullRun[a]);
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
    for(int a=0;a<360;a+=6) add(polar[800][a]);
    for(int speed:{210,350,520,670}) for(int a=0;a<360;a+=12) add(polar[speed][a]);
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
        for(int d=0;d<360;d+=24) test(fullRun[d]);
        moves[who]=take;
        waiting_centers(c,who,take);
    }
}

void drift_player(Player& z,V a) {
    z.vel=z.vel+a; z.pos=z.pos+z.vel;
    if(z.pos.x<300 || z.pos.x>W-300) z.vel.x=0;
    if(z.pos.y<300 || z.pos.y>H-300) z.vel.y=0;
    z.pos.x=limit(z.pos.x,300,W-300); z.pos.y=limit(z.pos.y,300,H-300);
    z.vel=z.vel*0.9;
}
// Choose a run that the ball carrier can actually find with a pass. The
// arrival point depends on the runner's momentum and the time of the kick.
V outlet_target(int carrier,const Intercept it[4],V usual) {
    int runner=carrier^1, f=it[carrier].t;
    if(f>20 || std::min(it[2].t,it[3].t)<f+2) return usual;
    V source=it[carrier].point;
    int presser=it[2].t<=it[3].t?2:3;
    Player defenders[2]={p[2],p[3]};
    for(int j=0;j<2;j++) {
        Player& z=defenders[j];
        for(int t=0;t<f;t++) {
            V a;
            if(j+2==presser) {
                int left=std::clamp(it[presser].aim-t,2,N);
                a=accelerate(it[presser].point-z.pos-z.vel*glide[left]);
            } else {
                double dist=W-source.x;
                double depth=limit(160+0.17*dist,420,2350);
                V to{W-depth,MID+(source.y-MID)*depth/std::max(950.,dist)};
                double trust=homeTrust[j][1];
                to=to*(1-trust)+away_home(preferredHome[j][1],source)*trust;
                a=accelerate((to-z.pos)*0.14-z.vel*0.95);
            }
            drift_player(z,a);
        }
    }
    double ballTravel[22]={};
    V coverCenters[2][22];
    for(int n=1;n<=21;n++) {
        ballTravel[n]=1+0.97*ballTravel[n-1];
        for(int j=0;j<2;j++) {
            V c=defenders[j].pos+defenders[j].vel*glide[n];
            coverCenters[j][n]={limit(c.x,300,W-300),limit(c.y,300,H-300)};
        }
    }
    V chosen=usual;
    double best=-1e10;
    auto try_run=[&](V to) {
        Player z=p[runner];
        double value=-1e6;
        for(int n=1;n<=f+20;n++) {
            drift_player(z,accelerate((to-z.pos)*0.14-z.vel*0.95));
            int d=n-f;
            if(d!=5 && d!=8 && d!=11 && d!=15 && d!=20) continue;
            V delta=z.pos-source;
            double speed=delta.len()/ballTravel[d];
            if(speed<95 || speed>805) continue;
            double margin=1e4;
            for(int j=1;j<=d;j++) {
                V q=source+delta*(ballTravel[j]/ballTravel[d]);
                double dis=std::min((q-coverCenters[0][j]).sq(),(q-coverCenters[1][j]).sq());
                margin=std::min(margin,std::sqrt(dis)-travel[j-1]-488);
            }
            double safe=chance((margin+85)/760.);
            double lane=-1e6;
            for(int gy : {3080,4000,4920}) {
                V goal{W+170.,double(gy)},dir=(goal-z.pos).unit();
                double clear=3e3;
                for(int j=0;j<2;j++) {
                    V rel=coverCenters[j][d]-z.pos;
                    double along=rel.x*dir.x+rel.y*dir.y;
                    if(along<-350 || along>(goal-z.pos).len()+300) continue;
                    clear=std::min(clear,std::abs(rel.x*dir.y-rel.y*dir.x)-0.16*std::max(0.,along));
                }
                lane=std::max(lane,clear);
            }
            double attack=0.30+0.000061*z.pos.x+0.26*chance((lane-450)/1050);
            double leftBehind=std::min(z.pos.x,source.x)-0.47*source.x-830;
            double exposure=0.00014*std::max(0.,leftBehind)*(1+protect);
            double v=safe*attack-(1-safe)*0.32-exposure-0.003*d;
            value=std::max(value,v);
        }
        value-=0.000034*(to-usual).len();
        if(value>best) { best=value; chosen=to; }
    };
    try_run(usual);
    for(double off : {-2500.,-500.,1400.,3200.}) {
        double x=limit(source.x+off,1350,11100);
        for(double y : {1600.,2900.,4200.,5500.,6800.}) try_run({x,y});
    }
    return chosen;
}

V sprint(V dir) {
    double len=dir.len();
    if(len<40) return accelerate(dir);
    V ideal=dir*(40.72/len);
    int x=int(std::round(ideal.x)),y=int(std::round(ideal.y));
    if(x*x+y*y>=41*41) {
        int sx=x-(x>0?1:-1), sy=y-(y>0?1:-1);
        if(sx*sx+y*y<1681 && (x*sx==0 || std::abs(ideal.x-sx)-std::abs(ideal.x-x) <
                               std::abs(ideal.y-sy)-std::abs(ideal.y-y))) x=sx;
        else y=sy;
    }
    x=std::clamp(x,-40,40);y=std::clamp(y,-40,40);
    return {double(x),double(y)};
}
V timed_drive(const Player& z,V target,int time) {
    V center=z.pos+z.vel*glide[std::clamp(time,1,N)];
    center.x=limit(center.x,300,W-300);center.y=limit(center.y,300,H-300);
    return sprint(target-center);
}
V race_move(int who,const Route& path,const Intercept it[4],V nominal) {
    int enemy=it[2].t<=it[3].t?2:3, at=it[who].t;
    if(at<2 || at>18 || it[enemy].t+1<at) return nominal;
    int horizon=std::min(23,at+4);
    soccer::Game initial=snapshot();
    V takes=nominal;
    double best=-1e9;
    auto attempt=[&](int time,V offset,double bend,bool original) {
        V target=path.state[time].pos()+offset;
        soccer::Game g=initial;
        V first;
        double closest=1e6,scoreRun=-1e5;
        for(int n=0;n<horizon;n++) {
            soccer::Action a[4];
            V here{double(g.bx),double(g.by)};
            for(int i=0;i<4;i++) {
                Player z=read_player(g,i);
                V thrust;
                if(i==who) {
                    V q=n<=time ? target:here+V{double(g.bvx),double(g.bvy)};
                    thrust=timed_drive(z,q,time-n);
                    if(n<3 && bend!=0)
                        thrust=sprint(thrust+V{-thrust.y,thrust.x}*bend);
                    if(n==0 && original) thrust=nominal;
                    if(n==0) first=thrust;
                } else if(n==0) thrust=lastAccel[i];
                else if(i==enemy) thrust=timed_drive(z,it[i].point,it[i].aim-n);
                else {
                    bool away=i>=2;
                    double dist=away?W-here.x:here.x;
                    double depth=limit(0.16*dist+210,420,2300);
                    V to{away?W-depth:depth,MID+(here.y-MID)*depth/std::max(900.,dist)};
                    thrust=accelerate((to-z.pos)*0.14-z.vel*0.95);
                }
                a[i].ax=int(i<2?thrust.x:-thrust.x);a[i].ay=int(thrust.y);
            }
            int goal=forecast_step(g,a);
            if(goal>=0) {scoreRun=goal==0?5.5:-5.5; break;}
            here={double(g.bx),double(g.by)};
            bool blue=false,red=false;
            double opposition=1e6,distance=0;
            for(int i=0;i<4;i++) {
                Player z=read_player(g,i);
                double d=(z.pos-here).len();
                if(i==who) distance=d;
                if(i>=2) opposition=std::min(opposition,d);
                if(!z.cd && d<=500) { if(i<2) blue=true; else red=true;}
            }
            closest=std::min(closest,distance);
            if(blue || red) {
                scoreRun=blue ? (red ? 0.67:1.80) : -1.35;
                scoreRun-=0.071*(n+1);
                scoreRun+=0.000045*here.x+0.00020*limit(opposition-500,-50,1200);
                if(blue && !red && distance<=500)
                    scoreRun+=0.34*std::max(0.,finish_value(g,who));
                if(!blue) scoreRun-=0.00027*std::min(distance,2500.);
                break;
            }
        }
        if(scoreRun<-1e4) scoreRun=-2.7-0.00055*std::min(closest,2500.);
        scoreRun-=0.0018*(first-nominal).len();
        if(scoreRun>best) {best=scoreRun;takes=first;}
    };
    attempt(std::min(at,path.end),{},0,true);
    V cross=(it[who].point-p[who].pos).unit();cross={-cross.y,cross.x};
    for(int d=-1;d<=2;d++) {
        int t=std::clamp(at+d,1,path.end);
        attempt(t,{},0,false);
        attempt(t,cross*335,0,false);attempt(t,cross*(-335),0,false);
    }
    int t=std::min(at,path.end);
    attempt(t,{},0.42,false);attempt(t,{},-0.42,false);
    return takes;
}
V clear_lane(int i,const Route& path,V nominal) {
    if(path.goal!=1 || path.end>28) return nominal;
    for(int j=1;j<path.end;j++) for(int e=2;e<4;e++)
        if(gap(e,j,path.state[j].pos())<90) return nominal;
    auto clearance=[&](V a) {
        Player z=p[i];
        double margin=1e6;
        for(int n=1;n<=std::min(8,path.end);n++) {
            drift_player(z,n<=3?a:V{});
            margin=std::min(margin,(path.state[n].pos()-z.pos).len());
        }
        return margin;
    };
    double best=clearance(nominal);
    if(best>575) return nominal;
    V take=nominal;
    for(int angle=0;angle<360;angle+=24) {
        V a=fullRun[angle];
        double v=std::min(655.,clearance(a))-0.40*(a-nominal).len();
        if(v>best) {best=v;take=a;}
    }
    return take;
}

Command decide() {
    simulatedTime=0;
    deadline=remaining<=40 && score<=against;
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
    V receivingRun{};
    bool receivingNow=false;
    int receiver=-1,delay=0;
    if((msg&128) && !kickoff && p[2].cd!=5 && p[3].cd!=5) {
        receiver=(msg>>5)&1;
        delay=(msg&31)-1;
        if(delay<0) receiver=-1;
    }
    if(shooter>=0) {
        int opposing=it[2].t==0?2:it[3].t==0?3:-1;
        Choice shot;
        Kick expected;
        bool both=false;
        if(opposing>=0) {
            Contest c=contest(shooter,opposing);
            shot={c.kick,0,c.run}; expected=c.net; both=c.two;
        } else {
            shot=select_kick(shooter); expected=shot.kick;
        }
        bool kicks=shot.kick.x || shot.kick.y;
        receiver=shot.receiver;delay=shot.delay;
        if(idx!=shooter && receiver==idx && shot.receivingTime>0) {
            receivingRun=run_to(idx,shot.receivingPoint,shot.receivingTime);
            receivingNow=true;
        }
        plannedRun=shot.run;
        if(idx==shooter || both) { a.kx=shot.kick.x; a.ky=shot.kick.y; }
        if(kicks) {
            Ball out=ball; out.vx=expected.x; out.vy=expected.y;
            outgoing_route(path,out,shooter,plannedRun);
            for(int i=0;i<4;i++) {
                int cd=(i==shooter || (i<2 && both) || i==opposing)?6:p[i].cd;
                it[i]=intercept(path,i,cd);
            }
        }
    }
    int chaser=(it[0].t<it[1].t || (it[0].t==it[1].t && it[0].gap<it[1].gap)) ? 0:1;
    if(it[0].t>N && it[1].t>N) chaser=(it[0].gap<it[1].gap)?0:1;
    int opp=it[2].t<=it[3].t?2:3;
    if(path.goal==0 && receiver>=0 && it[receiver].t<=it[chaser].t+2 &&
       it[receiver].t<=it[opp].t+1 && it[receiver].t<=delay+4) chaser=receiver;
    else {
        receiver=-1;
        if(shooter<0 && !kickoff && path.goal==0 && (msg==1 || msg==2)) {
            int previous=msg-1;
            if(it[previous].t<=it[chaser].t+1 && it[previous].t<=it[opp].t+1 &&
               it[previous].t<19) chaser=previous;
        }
    }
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
    if(path.goal==0 && advantage>=2 && it[chaser].t<=20)
        support=outlet_target(chaser,it,support);
    double transition=exposed_transition(p[2],p[3],it[chaser].point)*(1-0.55*urgency);
    if(path.goal==0 && support.x>guard.x+600) {
        double retreat=0.38*transition;
        support=support*(1-retreat)+guard*retreat;
    }
    auto positional_move=[&](int i) {
      V move;
      if(i==chaser || (emergency && it[i].t<=path.end)) {
        V q=it[i].point;
        if(!emergency && it[opp].t+1<it[i].t) {
            move=contain_runner(p[i],p[opp],threat,it[opp].aim,it[i].t,{0,MID});
        } else move=run_to(i,q,it[i].aim);
      } else {
        double release=path.goal==0 && it[chaser].t<=16 ?
            limit((it[opp].t-it[chaser].t-2.3)/6.,0,1) : 0;
        release*=1-0.50*protect;
        release*=1-0.82*transition;
        V run=settle(i,support);
        if(release>=0.98) move=run;
        else {
            move=cover(i,threat,it[opp].t,support);
            if(release>0) move=accelerate(move*(1-release)+run*release);
        }
      }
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
    else if(receivingNow && idx==chaser && !emergency) move=receivingRun;
    else if(shooter<0) {
        if(idx==chaser && it[opp].t>0) move=race_move(idx,path,it,move);
        move=contact_move(idx,move);
    }
    if(idx!=shooter) move=clear_lane(idx,path,move);
    a.ax=int(move.x); a.ay=int(move.y);
    a.msg=(receiver==chaser && delay>0)?(128|(receiver<<5)|std::clamp(delay,1,31)):chaser+1;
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
    return 0;
}
