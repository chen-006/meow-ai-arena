#include "dart.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <limits>
#include <vector>
using namespace dart;

struct Bot {
    struct Vec {
        double x=0,y=0;
        Vec operator+(Vec b) const {return {x+b.x,y+b.y};}
        Vec operator-(Vec b) const {return {x-b.x,y-b.y};}
        Vec operator*(double s) const {return {x*s,y*s};}
        double sq() const {return x*x+y*y;}
        double len() const {return std::sqrt(sq());}
        Vec unit() const {double l=len();return l>1e-6?(*this)*(1/l):Vec{};}
        Vec perp() const {return {-y,x};}
    };
    static Vec pos(const Player& p){return {double(p.x),double(p.y)};}
    static Vec vel(const Player& p){return {double(p.vx),double(p.vy)};}
    static Vec rotate(Vec v,double a){
        double c=std::cos(a),s=std::sin(a);return {v.x*c-v.y*s,v.x*s+v.y*c};
    }
    static void movement(Action& a,Vec d){
        d=d.unit();a.mx=llround(d.x*1000);a.my=llround(d.y*1000);
    }
    static void aim(Action& a,Vec d){
        d=d.unit();a.ax=llround(d.x*1000);a.ay=llround(d.y*1000);
        if(!a.ax&&!a.ay)a.ax=1000;
    }
    struct Frame {i64 t=-100;Player me;Dart dart;Action action;};
    static constexpr int CAP=2*MAX_DELAY+8;
    std::array<Frame,CAP> history{};
    struct Track {i64 t=-100;Player p;Dart d;};
    std::array<Track,MAXP> tracks{};
    struct Field {
        int x=-999,y=-999;
        i64 phase=-999,updated=-999;
        std::vector<int> dist;
    };
    std::array<Field,MAXP+2> fields;
    std::vector<i64> fall;
    Vec safeGoal;
    i64 phase=-999;
    std::array<Vec,16> dirs{};
    using Clock=std::chrono::steady_clock;
    Clock::time_point deadline;
    i64 cpuStart=-1;
    int stepsUsed=0;

    void init(const GameInfo& gi){
        for(int i=0;i<16;i++){
            double a=i*6.283185307179586/16;
            dirs[i]={std::cos(a),std::sin(a)};
        }
        const Map& m=gi.M();
        fall.resize(size_t(m.nx)*m.ny);
        i64 latest=-1;
        double best=1e100;
        for(int y=0;y<m.ny;y++)for(int x=0;x<m.nx;x++){
            int id=y*m.nx+x;
            i64 f=cell_fall_step(gi,x,y);
            if(f<0)f=gi.cfg.steps+1000;
            fall[id]=f;
            int c=m.at(x,y);
            if(c!=C_FLOOR&&c!=C_GRASS)continue;
            Vec p{double(cell_center(x)),double(cell_center(y))};
            double center=(p-Vec{m.width()*.5,m.height()*.5}).len();
            // Prefer the longest-lived connected center of the arena.
            double cost=center;
            if(f>latest||(f==latest&&cost<best)){
                latest=f;best=cost;safeGoal=p;
            }
        }
    }
    bool outOfTime() const {
        if(Clock::now()>=deadline)return true;
        i64 now=thread_cpu_100ns();
        i64 limit=info().cfg.mode==M_DUEL?65000:45000;
        return cpuStart>=0&&now>=cpuStart&&now-cpuStart>=limit;
    }
    static int ringIndex(i64 t){return int((t%CAP+CAP)%CAP);}
    const Frame* frame(i64 t) const {
        if(t<0)return nullptr;
        const Frame& f=history[ringIndex(t)];
        return f.t==t?&f:nullptr;
    }
    int idAt(Vec v) const {
        const Map& m=info().M();
        int x=cell_index(i64(v.x)),y=cell_index(i64(v.y));
        return m.inside(x,y)?y*m.nx+x:-1;
    }
    i64 fallAt(Vec v) const {
        int id=idAt(v);
        return id<0?0:fall[size_t(id)];
    }
    double pitClearance(Vec p,i64 t) const {
        const Map& m=info().M();
        int x=cell_index(i64(p.x)),y=cell_index(i64(p.y));
        double best=800.0*800.0;
        for(int b=y-2;b<=y+2;b++)for(int a=x-2;a<=x+2;a++){
            bool pit=!m.inside(a,b);
            if(!pit){
                int id=b*m.nx+a;
                pit=m.at(a,b)==C_PIT||fall[size_t(id)]<=t;
            }
            if(!pit)continue;
            double qx=std::clamp(p.x,double(a*CELL),double((a+1)*CELL));
            double qy=std::clamp(p.y,double(b*CELL),double((b+1)*CELL));
            best=std::min(best,(p-Vec{qx,qy}).sq());
        }
        return std::sqrt(best);
    }
    double legacyDashRisk(const Game& g,Vec dir) const {
        const Config& c=g.cf;
        const Map& m=g.live?*g.live:g.M();
        i64 x=g.p[info().seat].x,y=g.p[info().seat].y;
        Vec u=dir.unit();
        i64 vx=llround(u.x*c.dash_v),vy=llround(u.y*c.dash_v);
        for(i64 t=0;t<c.dash_t;t++){
            i64 dx=vx,dy=vy;
            move_body(m,c.body_r,x,y,dx,dy);
        }
        i64 land=g.t+c.dash_pre+c.dash_t-1;
        if(cell_of_point(c,g.M(),x,y,land)==C_PIT)return 1000;
        double edge=pitClearance({double(x),double(y)},land+c.dash_post+2);
        if(edge<200)return 18;
        if(edge<400)return 4*(400-edge)/200;
        return 0;
    }
    // A dash is a commitment. Its full landing must be safe even if a
    // predicted mid-dash melee never becomes available.
    double dashRisk(const Game& g,Vec dir,int slashAt=-1) const {
        const Config& c=g.cf;
        const Map& m=g.live?*g.live:g.M();
        const Player& p=g.p[info().seat];
        i64 x=p.x,y=p.y,vx=p.vx,vy=p.vy;
        Vec u=dir.unit();
        int end=slashAt<0?int(c.dash_pre+c.dash_t+c.dash_post):slashAt+int(c.slash_pre)+4;
        for(int t=0;t<end;t++){
            bool moving=t>=c.dash_pre&&t<c.dash_pre+c.dash_t&&(slashAt<0||t<slashAt);
            if(moving){
                vx=llround(u.x*c.dash_v);vy=llround(u.y*c.dash_v);
                move_body(m,c.body_r,x,y,vx,vy);
                if(t==c.dash_pre+c.dash_t-1){vx=rdiv(vx*c.run_v,c.dash_v);vy=rdiv(vy*c.run_v,c.dash_v);}
            }else{
                i64 dx=-vx,dy=-vy;cap_len(dx,dy,c.acc);vx+=dx;vy+=dy;
                move_body(m,c.body_r,x,y,vx,vy);
            }
            bool protectedStep=moving&&t<c.dash_pre+c.dash_t-1;
            if(!protectedStep&&cell_of_point(c,g.M(),x,y,g.t+t)==C_PIT)return 1000;
        }
        i64 land=g.t+end;
        double edge=pitClearance({double(x),double(y)},land+c.dash_post+2);
        if(edge<200)return 18;
        if(edge<400)return 4*(400-edge)/200;
        return 0;
    }
    double kickDanger(const Game& g,Vec here) const {
        const Config& c=g.cf;
        if(pitClearance(here,g.t+int(c.kick_stun))>double(c.kick_v)*5.5)return 0;
        double danger=0;
        const Map& m=g.live?*g.live:g.M();
        for(int k=0;k<g.n;k++){
            if(k==info().seat||!g.p[k].alive||g.p[k].unknown||g.d[k].st==D_HAND)continue;
            const Player& q=g.p[k];
            if(q.st!=S_FREE&&q.st!=S_KICK&&q.st!=S_DASH)continue;
            Vec delta=here-pos(q);
            double d=delta.len();
            if(d>double(c.kick_reach)+650||d<1)continue;
            Vec dir=delta*(1/d);
            double total=0,speed=double(c.kick_v);
            for(i64 n=0;n<c.kick_stun;n++){total+=speed;speed*=double(c.kick_keep)/1000;}
            for(double angle:{0.0,-.22,.22}){
                Vec v=rotate(dir,angle);
                i64 x=i64(here.x),y=i64(here.y),dx=llround(v.x*total),dy=llround(v.y*total);
                move_body(m,c.body_r,x,y,dx,dy);
                double edge=pitClearance({double(x),double(y)},g.t+c.kick_stun);
                if(cell_of_point(c,g.M(),x,y,g.t+c.kick_stun)==C_PIT)edge=0;
                double proximity=std::clamp((double(c.kick_reach)+650-d)/800,0.0,1.0);
                danger=std::max(danger,proximity*(edge<250?1.0:edge<450?.45:0.0));
            }
        }
        return danger;
    }
    void updateField(int slot,Vec goal,i64 t,i64 ph){
        const Map& m=info().M();
        int x=cell_index(i64(goal.x)),y=cell_index(i64(goal.y));
        if(!m.inside(x,y))return;
        if(cell_at_step(info().cfg,m,x,y,t)!=C_FLOOR&&cell_at_step(info().cfg,m,x,y,t)!=C_GRASS){
            double best=1e100;int bx=-1,by=-1;
            for(int dy=-3;dy<=3;dy++)for(int dx=-3;dx<=3;dx++){
                int a=x+dx,b=y+dy,c=cell_at_step(info().cfg,m,a,b,t);
                if(c!=C_FLOOR&&c!=C_GRASS)continue;
                double d=(Vec{double(cell_center(a)),double(cell_center(b))}-goal).sq();
                if(d<best){best=d;bx=a;by=b;}
            }
            if(bx<0)return;
            x=bx;y=by;
        }
        Field& f=fields[slot];
        int change=std::abs(x-f.x)+std::abs(y-f.y);
        if(f.phase!=ph||f.dist.empty()||change>=3||(change>0&&t-f.updated>=10)){
            f.dist=grid_dist(info(),x,y,t);
            f.x=x;f.y=y;f.phase=ph;f.updated=t;
        }
    }
    double fieldDist(int slot,Vec p,Vec goal) const {
        const Field& f=fields[slot];const Map& m=info().M();
        int id=idAt(p);
        double eu=(p-goal).len();
        if(id<0||f.dist.empty())return eu+3000;
        int d=f.dist[size_t(id)];
        if(d<0)return eu+3500;
        // The grid is a route guide, with the exact distance retained in open ground.
        double route=double(d)*double(CELL)/10;
        return std::max(eu,route*.85);
    }
    Vec fieldDir(int slot,Vec p,Vec goal) const {
        const Field& f=fields[slot];const Map& m=info().M();
        int x=cell_index(i64(p.x)),y=cell_index(i64(p.y));
        if(f.dist.empty()||!m.inside(x,y))return (goal-p).unit();
        if(x==f.x&&y==f.y)return (goal-p).unit();
        double best=1e100;Vec v=goal-p;
        for(int dy=-1;dy<=1;dy++)for(int dx=-1;dx<=1;dx++){
            if(!dx&&!dy)continue;
            int a=x+dx,b=y+dy;
            if(!m.inside(a,b))continue;
            int d=f.dist[size_t(b)*m.nx+a];
            if(d<0)continue;
            if(dx&&dy&&(f.dist[size_t(y)*m.nx+a]<0||f.dist[size_t(b)*m.nx+x]<0))continue;
            Vec q{double(cell_center(a)),double(cell_center(b))};
            double cost=d*50+(q-p).len()*.25;
            if(cost<best){best=cost;v=q-p;}
        }
        return v.unit();
    }
    // Intercept estimate for a projectile that slows on its outward leg.
    Vec lead(Vec from,const Player& p,double confidence=1.0,int extra=0) const {
        const Config& c=info().cfg;
        Vec target=pos(p),v=vel(p);
        if(p.st!=S_FREE&&p.st!=S_THROW&&p.st!=S_THROWN)v=v*.35;
        int flight=1;
        for(int it=0;it<3;it++){
            double delay=std::min(10.0,double(flight+c.throw_pre+extra));
            double dist=(target+v*(confidence*delay)-from).len();
            i64 sum=0;flight=0;
            while(flight<18&&sum<dist){
                sum+=std::max(c.dart_vmin,c.dart_v-i64(flight)*c.dart_dec);
                flight++;
            }
        }
        return target+v*(confidence*std::min(10.0,double(flight+c.throw_pre+extra)));
    }
    static constexpr int NM=7, FH=18;
    struct Motion {
        i64 t=-100;
        Player p;
        Vec goal;
        double turn=0;
        std::array<double,NM> error{};
        bool trained=false;
    };
    std::array<Motion,MAXP> motion{};
    std::array<std::array<double,NM>,MAXP> weight{};
    std::array<std::array<std::array<Vec,FH+1>,NM>,MAXP> path{};
    const Map* predictionMap=nullptr;

    // One movement step, using the same acceleration and wall response as the judge.
    void predictStep(Player& p,Vec goal,int model,double turn,const Map& m) const {
        const Config& c=info().cfg;
        if(p.st==S_DASH&&p.timer>c.dash_post&&p.timer<=c.dash_t+c.dash_post){
            i64 vx=rdiv(p.ax*c.dash_v,UNIT),vy=rdiv(p.ay*c.dash_v,UNIT);
            move_body(m,c.body_r,p.x,p.y,vx,vy);p.vx=vx;p.vy=vy;
        }else if(p.st==S_STUN){
            i64 vx=p.vx,vy=p.vy;move_body(m,c.body_r,p.x,p.y,vx,vy);
            p.vx=rdiv(vx*c.kick_keep,UNIT);p.vy=rdiv(vy*c.kick_keep,UNIT);
        }else{
            Vec u=(goal-pos(p)).unit(),v=vel(p),dir;
            double d=(goal-pos(p)).len();
            if(model==0)dir=v.unit();
            if(model==1)dir=u;
            if(model==2||model==3){
                double sign=model==2?1.0:-1.0;
                dir=u*std::clamp((d-2750)/1500.0,-1.0,1.0)+u.perp()*sign;
            }
            if(model==4)dir=u*(-1);
            if(model==5)dir={};
            if(model==6)dir=rotate(v.unit(),turn);
            i64 pct=p.st==S_FREE?100:(p.st==S_THROW||p.st==S_THROWN?c.throw_move:0);
            dir=dir.unit();
            i64 tx=llround(dir.x*double(c.run_v*pct)/100),ty=llround(dir.y*double(c.run_v*pct)/100);
            i64 dx=tx-p.vx,dy=ty-p.vy;cap_len(dx,dy,c.acc);
            i64 vx=p.vx+dx,vy=p.vy+dy;
            move_body(m,c.body_r,p.x,p.y,vx,vy);p.vx=vx;p.vy=vy;
        }
        if(p.st!=S_FREE&&p.timer>0&&--p.timer==0){
            if(p.st==S_THROW){p.st=S_THROWN;p.timer=c.throw_post;}
            else {p.st=S_FREE;p.timer=0;}
        }
    }
    static double dot(Vec a,Vec b){return a.x*b.x+a.y*b.y;}
    static double segmentDistance(Vec a,Vec b){
        Vec d=b-a;double n=d.sq();
        double f=n>1e-9?std::clamp(-dot(a,d)/n,0.0,1.0):0;
        return (a+d*f).len();
    }
    // Fit a small mixture of movement models to successive delayed observations.
    void learnMotion(const Obs& o,i64 t){
        const Map& m=info().M();
        for(int k=0;k<o.n;k++)if(k!=o.seat){
            Motion& z=motion[k];const Player& p=o.p[k];
            if(!p.alive||!p.vis){z.t=-100;continue;}
            if(z.t==t)continue;
            if(z.t+1==t&&z.p.st==S_FREE&&p.st==S_FREE&&(pos(p)-pos(z.p)).len()<700){
                for(int j=0;j<NM;j++){
                    Player pred=z.p;predictStep(pred,z.goal,j,z.turn,m);
                    double e=std::min(16.0,(pos(pred)-pos(p)).sq()/62500.0);
                    z.error[j]=z.trained?.89*z.error[j]+.11*e:e;
                }
                z.trained=true;
                Vec a=vel(z.p),b=vel(p);
                if(a.len()>100&&b.len()>100){
                    double ang=std::atan2(a.x*b.y-a.y*b.x,dot(a,b));
                    z.turn=.65*z.turn+.35*std::clamp(ang,-.7,.7);
                }else z.turn*=.65;
            }
            z.t=t;z.p=p;
            Vec here=pos(p),goal=pos(o.me());double best=1e30;
            if(const Frame* f=frame(t))goal=pos(f->me);
            for(int j=0;j<o.n;j++)if(j!=k&&o.p[j].alive&&(j==o.seat||o.p[j].vis)){
                Vec q=j==o.seat?goal:pos(o.p[j]);double d=(q-here).sq();
                if(d<best){best=d;z.goal=q;}
            }
        }
    }
    void forecast(const Game& base){
        const Map& m=base.live?*base.live:base.M();int me=info().seat;
        predictionMap=&m;
        for(int k=0;k<base.n;k++)if(k!=me&&base.p[k].alive&&!base.p[k].unknown){
            const Motion& z=motion[k];
            double lo=*std::min_element(z.error.begin(),z.error.end()),sum=0;
            for(int j=0;j<NM;j++)sum+=(weight[k][j]=std::exp(-.65*(z.error[j]-lo)));
            for(int j=0;j<NM;j++){
                weight[k][j]=.90*weight[k][j]/sum+.10/NM;
                Player p=base.p[k];path[k][j][0]=pos(p);
                for(int t=0;t<FH;t++){
                    Vec goal=pos(base.p[me])+vel(base.p[me])*double(std::min(3,t));
                    double best=(goal-pos(p)).sq();
                    for(int q=0;q<base.n;q++)if(q!=me&&q!=k&&base.p[q].alive&&!base.p[q].unknown){
                        Vec v=pos(base.p[q])+vel(base.p[q])*double(std::min(3,t));
                        double d=(v-pos(p)).sq();if(d<best){best=d;goal=v;}
                    }
                    predictStep(p,goal,j,z.turn,m);path[k][j][t+1]=pos(p);
                }
            }
        }
    }
    Vec throwOrigin(Player p,Vec move) const {
        const Config& c=info().cfg;const Map& m=*predictionMap;
        Vec u=move.unit();
        for(int t=0;t<c.throw_pre;t++){
            i64 tx=llround(u.x*double(c.run_v*c.throw_move)/100);
            i64 ty=llround(u.y*double(c.run_v*c.throw_move)/100);
            i64 dx=tx-p.vx,dy=ty-p.vy;cap_len(dx,dy,c.acc);
            i64 vx=p.vx+dx,vy=p.vy+dy;move_body(m,c.body_r,p.x,p.y,vx,vy);
            p.vx=vx;p.vy=vy;
        }
        return pos(p);
    }
    Vec pathAim(Vec from,int k,int model) const {
        const Config& c=info().cfg;double travel=0;int f=0;
        for(;f<FH-int(c.throw_pre)-1;f++){
            travel+=double(std::max(c.dart_vmin,c.dart_v-i64(f)*c.dart_dec));
            Vec q=path[k][model][size_t(c.throw_pre+f+1)];
            if(travel>=(q-from).len()||travel>=c.range)break;
        }
        return path[k][model][size_t(std::min(FH,int(c.throw_pre)+f+1))]-from;
    }
    double shotChance(Vec from,Vec dir,int k) const {
        const Config& c=info().cfg;Vec u=dir.unit();
        if(u.sq()<.5)return 0;
        i64 hx=0,hy=0;
        double limit=double(c.range);
        if(seg_wall(*predictionMap,i64(from.x),i64(from.y),i64(from.x+u.x*limit),
                    i64(from.y+u.y*limit),hx,hy))limit=std::min(limit,(Vec{double(hx),double(hy)}-from).len());
        double answer=0;
        for(int j=0;j<NM;j++){
            double travel=0,best=0;
            for(int f=0;f+int(c.throw_pre)+1<=FH;f++){
                double next=std::min(limit,travel+double(std::max(c.dart_vmin,c.dart_v-i64(f)*c.dart_dec)));
                Vec a=from+u*travel-path[k][j][size_t(c.throw_pre+f)];
                Vec b=from+u*next-path[k][j][size_t(c.throw_pre+f+1)];
                double d=segmentDistance(a,b);
                double sigma=100+45*double(f+c.throw_pre);
                double hit=std::clamp((double(c.body_r+c.dart_r)+sigma-d)/(2*sigma),0.0,1.0);
                best=std::max(best,hit/(1+.025*f));
                travel=next;if(travel>=limit-1)break;
            }
            answer+=weight[k][j]*best;
        }
        return answer;
    }
    // Several plausible opponent policies used only for short local rollouts.
    Action opponent(Game& g,int k,int model,const std::array<Player,MAXP>& seen,int tick,
                    const std::array<Dart,MAXP>* seenD=nullptr) const {
        const Player& p=g.p[k];Action a;
        if(!p.alive||p.unknown)return a;
        if(model==0){
            movement(a,vel(p));
            return a;
        }
        int target=-1;double nearest=1e30;
        Vec here=pos(p);
        for(int j=0;j<g.n;j++){
            if(j==k||!seen[j].alive||g.p[j].unknown||g.p[j].team==p.team)continue;
            Vec q=pos(seen[j])+vel(seen[j])*double(info().cfg.delay);
            double d=(q-here).sq();
            if(d<nearest){nearest=d;target=j;}
        }
        if(target<0){movement(a,vel(p));return a;}
        const Player& q=seen[target];
        Vec delta=pos(q)+vel(q)*double(info().cfg.delay)-here;
        double dist=delta.len();Vec u=delta.unit();
        double sign=((k+model+(int(info().seat)&1))&1)?1.0:-1.0;
        Vec move;
        if(model==1){
            move=dist>1250?u:u*(-.35)+u.perp()*(sign*.8);
        } else if(model==2){
            double bias=std::clamp((dist-3000)/1700.0,-1.0,1.0);
            move=u*bias+u.perp()*sign;
        } else {
            move=dist>3900?u:(u*(-.65)+u.perp()*(sign*.6));
        }
        if(model>=2&&seenD){
            // A responsive opponent may sidestep a visible incoming projectile.
            double closest=1e30;Vec escape;
            for(int j=0;j<g.n;j++){
                if(j==k||!dart_flying((*seenD)[j].st))continue;
                const Dart& d=(*seenD)[j];
                Vec v{double(d.vx),double(d.vy)};
                if(v.sq()<1)continue;
                double speed=double(dart_step_len(g.cf,d));
                if(d.st==D_OUT)v=v.unit()*speed;
                else v=v.unit()*std::max(150.0,speed);
                Vec start{double(d.x),double(d.y)};
                start=start+v*double(g.cf.delay);
                Vec rel=here-start;
                double when=std::clamp((rel.x*v.x+rel.y*v.y)/v.sq(),0.0,4.0);
                Vec nearestPoint=start+v*when;
                Vec away=here-nearestPoint;
                double gap=away.len();
                if(gap<1250&&gap<closest){
                    closest=gap;
                    Vec side=v.perp().unit();
                    if(side.x*away.x+side.y*away.y<0)side=side*(-1);
                    escape=side;
                }
            }
            if(closest<1250)move=escape;
        }
        movement(a,move);
        if(p.st!=S_FREE)return a;
        const Config& c=g.cf;
        Vec meleeTarget=pos(q)+vel(q)*double(c.delay+c.slash_pre-1)-here;
        if(meleeTarget.len()<=double(c.slash_reach)+100 &&
           !wall_between(g.LM(),p.x,p.y,i64(here.x+meleeTarget.x),i64(here.y+meleeTarget.y))){
            if((g.t+3*k+model)%5!=0){
                a.act=A_MELEE;aim(a,meleeTarget);return a;
            }
        }
        if(g.d[k].st==D_HAND&&dist>1350&&dist<5500&&
           (g.t+7*k+model*3)%7<(model==1?5:3)&&
           !wall_between(g.LM(),p.x,p.y,i64(here.x+delta.x),i64(here.y+delta.y))){
            a.act=A_THROW;aim(a,lead(here,q,.85,c.delay)-here);
        }
        return a;
    }
    Game belief(const Obs& o,int model){
        const GameInfo& gi=info();
        i64 t0=std::max<i64>(0,o.t-gi.cfg.delay);
        Obs old=o;old.t=t0;
        if(const Frame* f=frame(t0)){old.p[o.seat]=f->me;old.d[o.seat]=f->dart;}
        // Preserve a short, uncertain track through grass.
        for(int k=0;k<o.n;k++)if(k!=o.seat&&o.p[k].alive&&!o.p[k].vis){
            Track& tr=tracks[k];
            if(tr.t>=0&&t0-tr.t>=0&&t0-tr.t<=14){
                Player p=tr.p;
                i64 vx=p.vx,vy=p.vy;
                for(i64 z=tr.t;z<t0;z++){
                    i64 dx=vx,dy=vy;
                    move_body(gi.M(),gi.cfg.body_r,p.x,p.y,dx,dy);
                    vx=dx;vy=dy;
                }
                p.alive=1;p.vis=1;p.unknown=0;p.st=S_FREE;p.timer=0;
                p.vx=vx;p.vy=vy;p.team=gi.team[k];
                old.p[k]=p;
                old.d[k]=o.d[k];
                if(old.d[k].st==D_HAND){old.d[k].x=p.x;old.d[k].y=p.y;}
            }
        }
        Game g(gi,old);g.hist.reset();g.record=false;
        (void)g.LM();
        for(i64 t=t0;t<o.t;t++){
            const Frame* f=frame(t);
            if(f){g.p[o.seat]=f->me;g.p[o.seat].team=gi.team[o.seat];g.d[o.seat]=f->dart;}
            std::array<Player,MAXP> seen;
            std::array<Dart,MAXP> seenD;
            for(int k=0;k<o.n;k++){seen[k]=g.p[k];seenD[k]=g.d[k];}
            std::array<Action,MAXP> acts{};
            if(f)acts[o.seat]=f->action;
            for(int k=0;k<o.n;k++)if(k!=o.seat)
                acts[k]=opponent(g,k,model,seen,int(t-t0),&seenD);
            std::array<Player,MAXP> before;
            std::array<Dart,MAXP> beforeD;
            for(int k=0;k<o.n;k++){before[k]=g.p[k];beforeD[k]=g.d[k];}
            g.over=false;g.step(acts.data());
            // Deaths within the unobserved interval are uncertain.
            for(int k=0;k<o.n;k++)if(before[k].alive&&!g.p[k].alive){
                i64 x=g.p[k].x,y=g.p[k].y;
                g.p[k]=before[k];g.p[k].x=x;g.p[k].y=y;g.d[k]=beforeD[k];
            }
        }
        g.p[o.seat]=o.p[o.seat];g.p[o.seat].team=gi.team[o.seat];
        g.d[o.seat]=o.d[o.seat];g.t=o.t;g.over=false;
        return g;
    }
    struct Plan {
        Action first;
        int follow=-1,target=-1;
        double bias=0;
        Vec after;
        int switchAt=999,tailTarget=-1;
        double cost=0;
    };
    static constexpr int MAXH=24;
    // All candidate plans share the same short-horizon follow-up policy.
    // This gives a walk that sets up the next attack its proper value.
    void followUp(Game& g,Action& a,const std::array<Player,MAXP>& seen,int age) const {
        const int me=info().seat;
        const Player& p=g.p[me];
        const Config& c=g.cf;
        bool canMelee=p.st==S_FREE ||
            (p.st==S_DASH&&p.timer>c.dash_post&&p.timer<=c.dash_t+c.dash_post&&c.dash_slash);
        if(!canMelee)return;
        int target=-1;double best=1e30;Vec aimAt;
        Vec here=pos(p);
        for(int k=0;k<g.n;k++){
            if(k==me||!seen[k].alive||g.p[k].unknown)continue;
            Vec q=pos(seen[k])+vel(seen[k])*double(age+c.slash_pre-1);
            Vec delta=q-here;
            double d=delta.len();
            if(d<best&&!wall_between(g.LM(),p.x,p.y,i64(q.x),i64(q.y))){
                best=d;target=k;aimAt=delta;
            }
        }
        if(target<0)return;
        double reach=double(g.d[me].st==D_HAND?c.slash_reach:c.kick_reach);
        if(best<reach-80){
            a.act=A_MELEE;aim(a,aimAt);return;
        }
        if(p.st!=S_FREE||g.d[me].st!=D_HAND||best<1450||best>5100)return;
        const Player& q=seen[target];
        Player predicted=q;
        predicted.x+=q.vx*age;predicted.y+=q.vy*age;
        Vec shot=lead(here,predicted,.88)-here;
        if(shot.len()>100&&!wall_between(g.LM(),p.x,p.y,i64(here.x+shot.x),i64(here.y+shot.y))){
            a.act=A_THROW;aim(a,shot);
        }
    }
    double rollout(const Game& base,const Plan& plan,int model,int horizon,bool adaptive=false) {
        Game g=base;g.hist.reset();g.record=false;
        const int me=info().seat;
        std::array<std::array<Player,MAXP>,MAXH+1> seen;
        std::array<std::array<Dart,MAXP>,MAXH+1> seenD;
        for(int k=0;k<g.n;k++){seen[0][k]=g.p[k];seenD[0][k]=g.d[k];}
        double score=-plan.cost,discount=1.0;
        Vec tail;
        int aliveBefore[MAXP]={};
        for(int k=0;k<g.n;k++)aliveBefore[k]=int(g.p[k].alive);
        for(int t=0;t<horizon;t++){
            std::array<Action,MAXP> a{};
            if(t==0)a[me]=plan.first;
            else {
                Vec move=plan.after;
                if(adaptive&&t>=4&&t>=plan.follow+int(info().cfg.slash_pre)+1){
                    if((t-4)%3==0){
                        Vec here=pos(g.p[me]);int dt=std::max(0,t-int(info().cfg.delay));
                        int k=-1;double best=1e30;
                        for(int q=0;q<g.n;q++)if(q!=me&&seen[dt][q].alive&&!g.p[q].unknown){
                            double d=(pos(seen[dt][q])-here).sq();if(d<best){best=d;k=q;}
                        }
                        if(g.d[me].st==D_GROUND){
                            Vec goal{double(g.d[me].x),double(g.d[me].y)};
                            tail=fieldDir(MAXP+1,here,goal);
                        }else if(k>=0){
                            Vec goal=pos(seen[dt][k])+vel(seen[dt][k])*double(info().cfg.delay);
                            Vec u=(goal-here).unit();double d=(goal-here).len();
                            if(d>3200)tail=fieldDir(k,here,goal);
                            else {
                                double sign=dot(plan.after,u.perp())<0?-1:1;
                                tail=(u.perp()*sign+u*std::clamp((d-2700)/1100.0,-1.0,1.0)).unit();
                            }
                        }else tail=fieldDir(MAXP,here,safeGoal);
                    }
                    move=tail;
                }
                else if(t>=plan.switchAt){
                    if((t-plan.switchAt)%3==0){
                        int k=plan.tailTarget;Vec goal=safeGoal;int slot=MAXP;
                        if(k==MAXP+1){goal={double(g.d[me].x),double(g.d[me].y)};slot=MAXP+1;}
                        else if(k>=0&&k<g.n&&g.p[k].alive){goal=pos(g.p[k]);slot=k;}
                        tail=fieldDir(slot,pos(g.p[me]),goal);
                    }
                    move=tail;
                }
                movement(a[me],move);
                if(t==plan.follow&&plan.target>=0){
                    a[me].act=A_MELEE;
                    int dt=std::max(0,t-int(info().cfg.delay));
                    Vec d=seen[dt][plan.target].alive?
                        pos(seen[dt][plan.target])+vel(seen[dt][plan.target])*double(info().cfg.delay+1)-pos(g.p[me]):plan.after;
                    aim(a[me],rotate(d,plan.bias));
                }
                else {
                    int dt=std::max(0,t-int(info().cfg.delay));
                    followUp(g,a[me],seen[dt],t-dt);
                }
            }
            int dt=std::max(0,t-int(info().cfg.delay));
            for(int k=0;k<g.n;k++)if(k!=me)a[k]=opponent(g,k,model,seen[dt],t,&seenD[dt]);
            g.step(a.data());stepsUsed++;
            for(int k=0;k<g.n;k++){seen[t+1][k]=g.p[k];seenD[t+1][k]=g.d[k];}
            for(int k=0;k<g.n;k++)if(aliveBefore[k]&&!g.p[k].alive){
                aliveBefore[k]=0;
                if(k==me)score-=discount*(g.cf.mode==M_DUEL?105:100);
                else if(g.cf.mode==M_DUEL)score+=discount*105;
                else if(g.p[k].killer==me)score+=discount*40;
                else if(g.cf.mode==M_FFA)score+=discount*7;
            }
            if(!g.p[me].alive)break;
            Vec here=pos(g.p[me]);
            double edge=pitClearance(here,g.t+3);
            if(edge<400)score-=discount*.55*(1-edge/400);
            if(g.d[me].st!=D_GONE)
                score-=discount*4.5*kickDanger(g,here);
            // Smooth margins discourage grazing a predicted dart or an armed opponent.
            for(int k=0;k<g.n;k++)if(k!=me&&g.p[k].alive&&!g.p[k].unknown){
                const Player& q=g.p[k];
                if(dart_flying(g.d[k].st)){
                    Vec d{double(g.d[k].x),double(g.d[k].y)};
                    double gap=(here-d).len()-double(g.cf.body_r+g.cf.dart_r);
                    if(gap<850)score-=discount*1.15*std::clamp(1-gap/850,0.0,2.0);
                }
                double gap=(here-pos(q)).len();
                if(q.st==S_FREE&&gap<2500){
                    double pressure=std::clamp((2500-gap)/1300,0.0,1.0);
                    score-=discount*.36*pressure*(g.p[me].st==S_FREE?.7:1.5);
                }
            }
            discount*=.935;
            if(g.over)break;
        }
        if(!g.p[me].alive)return score;
        Vec here=pos(g.p[me]);const Player& self=g.p[me];
        double best=1e9,second=1e9,opportunity=0,routePenalty=0;
        for(int k=0;k<g.n;k++)if(k!=me&&g.p[k].alive&&!g.p[k].unknown){
            double d=(here-pos(g.p[k])).len()/1000;
            if(d<best){second=best;best=d;}else second=std::min(second,d);
            double route=fieldDist(k,here,pos(g.p[k]))/1000;
            routePenalty=std::max(routePenalty,std::max(0.0,d<best+.5?route-d:0.0));
            if(g.p[k].st!=S_FREE&&d<3.8)
                opportunity=std::max(opportunity,(3.8-d)*.65);
        }
        bool armed=g.d[me].st==D_HAND;
        double desired=armed?2.8:3.8;
        if(best<1e8)score+=discount*(-1.55*std::min(9.0,std::abs(best-desired))+opportunity);
        if(g.cf.mode==M_FFA&&second<3.5)
            score-=discount*(3.5-second)*2.0;
        score-=discount*std::min(5.0,routePenalty)*1.4;
        if(armed)score+=discount*3.0;
        else if(g.d[me].st==D_GROUND){
            Vec goal{double(g.d[me].x),double(g.d[me].y)};
            double d=fieldDist(MAXP+1,here,goal)/1000;
            score+=discount*(-6.5-std::min(9.0,d)*.85);
        } else if(g.d[me].st==D_RISE){
            double d=(here-Vec{double(g.d[me].x),double(g.d[me].y)}).len()/1000;
            score+=discount*(-5.5-std::min(4.0,d)*.6);
        } else score-=discount*1.0;
        i64 remain=fallAt(here)-g.t;
        if(remain<55)score-=discount*(55-remain)*.55;
        double urgency=std::clamp((double(g.t)-double(g.cf.col_start-90))/140.0,0.0,1.0);
        score-=discount*urgency*.75*std::min(20.0,fieldDist(MAXP,here,safeGoal)/1000);
        return score;
    }
    std::vector<Plan> plans(const Obs& o,const Game& base){
        const GameInfo& gi=info();const Config& c=gi.cfg;int me=o.seat;
        const Player& p=base.p[me];Vec here=pos(p);
        std::vector<Plan> out;
        auto add=[&](Vec move,int act,Vec dir,int follow=-1,int target=-1,double bias=0,double cost=0){
            Plan z;movement(z.first,move);z.first.act=act;
            if(act!=A_NONE)aim(z.first,dir);
            z.after=move;z.follow=follow;z.target=target;z.bias=bias;z.cost=cost;
            if(p.st==S_RECALL&&move.sq()>0)z.cost+=3.5;
            out.push_back(z);
        };
        // Always include a full set of walking directions and a stop.
        add({},A_NONE,{});
        for(int i=0;i<16;i++)add(dirs[i],A_NONE,{});
        Vec safe=fieldDir(MAXP,here,safeGoal);
        add(safe,A_NONE,{});
        const Dart& md=base.d[me];
        if(md.st==D_GROUND){
            Vec goal{double(md.x),double(md.y)};
            add(fieldDir(MAXP+1,here,goal),A_NONE,{});
        }
        std::vector<int> targets;
        for(int k=0;k<o.n;k++)if(k!=me&&base.p[k].alive&&!base.p[k].unknown)targets.push_back(k);
        std::sort(targets.begin(),targets.end(),[&](int a,int b){
            return (pos(base.p[a])-here).sq()<(pos(base.p[b])-here).sq();
        });
        for(int k:targets)add(fieldDir(k,here,pos(base.p[k])),A_NONE,{});
        bool free=p.st==S_FREE;
        bool dashMove=p.st==S_DASH&&p.timer>c.dash_post&&p.timer<=c.dash_t+c.dash_post;
        int objective=targets.empty()?MAXP:targets[0];
        if(md.st==D_GROUND&&(targets.empty()||(pos(base.p[targets[0]])-here).len()>3500))objective=MAXP+1;
        if(free&&c.mode!=M_DUEL){
            for(int i=0;i<16;i++){
                add(dirs[i],A_NONE,{});
                out.back().switchAt=(i%2)?3:2;
                out.back().tailTarget=objective;
            }
        }
        if(free&&md.st==D_GROUND&&c.recall){
            Vec goal{double(md.x),double(md.y)};
            double direct=(goal-here).len();
            double route=fieldDist(MAXP+1,here,goal);
            double walkSteps=std::max(0.0,route-double(c.pick_r))/double(c.run_v);
            double recallSteps=double(c.recall_pre)+4+direct/double(c.ret_v);
            double enemyDist=targets.empty()?1e9:(pos(base.p[targets[0]])-here).len();
            if(walkSteps>recallSteps+3&&enemyDist>4200)
                add({},A_RECALL,{1,0},-1,-1,0,1.5);
        }
        // Immediate melee, including defensive cuts toward nearby flying darts.
        if(free||dashMove){
            for(int k:targets){
                Vec v=pos(base.p[k])+vel(base.p[k])*double(c.slash_pre-1)-here;
                if(v.len()>double(c.slash_reach)+1000)continue;
                for(double b:{0.0,-.56,.56}){
                    Vec dir=rotate(v,b);
                    for(int m:{0,4,8,12})add(dirs[m],A_MELEE,dir,-1,-1,0,.08);
                }
            }
            if(md.st==D_HAND&&c.block){
                for(int k=0;k<o.n;k++)if(k!=me&&dart_flying(base.d[k].st)){
                    Vec v{double(base.d[k].x)-here.x,double(base.d[k].y)-here.y};
                    if(v.len()<double(c.slash_reach)+double(c.dart_v)*2)
                        for(int m:{0,4,8,12})add(dirs[m],A_MELEE,v,-1,-1,0,.08);
                }
            }
        }
        if(free&&md.st==D_HAND){
            for(int k:targets){
                const Player& q=base.p[k];Vec delta=pos(q)-here,u=delta.unit();
                if(delta.len()>double(c.range)+700)continue;
                Vec perp=u.perp();
                std::array<Vec,4> moves={perp,perp*(-1),u*(-1),u};
                for(Vec move:moves){
                    Vec origin=throwOrigin(p,move);
                    std::array<Vec,NM+3> aims{};
                    Vec center;
                    for(int j=0;j<NM;j++){
                        aims[j]=pathAim(origin,k,j);
                        center=center+aims[j].unit()*weight[k][j];
                    }
                    aims[NM]=center;aims[NM+1]=lead(origin,q,.8)-origin;
                    aims[NM+2]=lead(origin,q,.2)-origin;
                    std::array<double,NM+3> chance{};
                    std::array<int,NM+3> indices{};
                    for(int j=0;j<NM+3;j++){
                        chance[j]=shotChance(origin,aims[j],k);indices[j]=j;
                    }
                    std::sort(indices.begin(),indices.end(),[&](int a,int b){return chance[a]>chance[b];});
                    std::array<Vec,3> chosen{};int n=0;
                    for(int j:indices){
                        Vec v=aims[j].unit();bool similar=false;
                        for(int z=0;z<n;z++)if(dot(v,chosen[z])>.9968)similar=true;
                        if(similar)continue;
                        chosen[n++]=v;
                        add(move,A_THROW,v,-1,-1,0,.18-12*chance[j]);
                        if(n==3)break;
                    }
                }
            }
        }
        if(c.mode==M_DUEL){
        if(free&&p.cd==0){
            for(Vec dir:dirs){
                double risk=legacyDashRisk(base,dir);
                if(risk>=1000)continue;
                add(dir,A_DASH,dir,-1,-1,0,2.4+risk);
                if(targets.empty())continue;
                Vec end=here+dir*double(c.dash_v*c.dash_t*.72);
                int k=targets[0];
                for(int j:targets)
                    if((pos(base.p[j])-end).sq()<(pos(base.p[k])-end).sq())k=j;
                if((pos(base.p[k])-end).len()<3500){
                    for(int offset:{1,3}){
                        int when=int(c.dash_pre)+offset;
                        if(when<int(c.dash_pre+c.dash_t))
                            add(dir,A_DASH,dir,when,k,0,1.15+risk);
                    }
                }
            }
        }
        }else{
        if(free&&p.cd==0){
            for(Vec dir:dirs){
                double risk=dashRisk(base,dir);
                if(risk<1000){
                    add(dir,A_DASH,dir,-1,-1,0,2.4+risk);
                    out.back().switchAt=int(c.dash_pre+c.dash_t+c.dash_post);
                    out.back().tailTarget=objective;
                }
                if(targets.empty())continue;
                for(int offset:{1,3}){
                    int when=int(c.dash_pre)+offset;
                    if(when>=int(c.dash_pre+c.dash_t))continue;
                    double shortRisk=dashRisk(base,dir,when);
                    if(shortRisk>=1000)continue;
                    Vec end=here+dir*(double(c.dash_v)*offset+double(c.dash_v-c.acc)*.75);
                    int k=targets[0];double best=1e30;
                    for(int j:targets){
                        Vec q=pos(base.p[j])+vel(base.p[j])*double(when+c.slash_pre-1);
                        double d=(q-end).sq();if(d<best){best=d;k=j;}
                    }
                    if(best<3500.0*3500.0){
                        add(dir,A_DASH,dir,when,k,0,1.15+shortRisk);
                        out.back().switchAt=when+int(c.slash_pre+4);
                        out.back().tailTarget=objective;
                    }
                }
            }
        }
        }
        return out;
    }
    Action decide(const Obs& o){
        auto begin=Clock::now();cpuStart=thread_cpu_100ns();
        bool duel=info().cfg.mode==M_DUEL;
        deadline=begin+std::chrono::microseconds(duel?7500:5200);stepsUsed=0;
        Frame& f=history[ringIndex(o.t)];f.t=o.t;f.me=o.me();f.dart=o.my_dart();f.action=Action();
        if(!o.me().alive)return f.action;
        i64 seenT=std::max<i64>(0,o.t-info().cfg.delay);
        learnMotion(o,seenT);
        for(int k=0;k<o.n;k++)if(k!=o.seat&&o.p[k].vis&&o.p[k].alive){
            tracks[k]={seenT,o.p[k],o.d[k]};
        }
        Game base0=belief(o,0),base1=belief(o,1),base2=belief(o,2);
        forecast(base0);
        i64 fallen,warn;collapse_state(info().cfg,info().M(),o.t,fallen,warn);
        updateField(MAXP,safeGoal,o.t,fallen);
        if(base0.d[o.seat].st==D_GROUND)
            updateField(MAXP+1,{double(base0.d[o.seat].x),double(base0.d[o.seat].y)},o.t,fallen);
        for(int k=0;k<o.n;k++)if(k!=o.seat&&base0.p[k].alive&&!base0.p[k].unknown)
            updateField(k,pos(base0.p[k]),o.t,fallen);
        std::vector<Plan> ps=plans(o,base0);
        // Spread the initial evaluations over all action types.
        std::vector<int> order;
        for(size_t i=0;i<ps.size();i++)order.push_back(int(i));
        auto priority=[&](int i){
            const Plan& p=ps[size_t(i)];
            if(p.first.act==A_NONE)return 0;
            if(p.first.act==A_MELEE)return 1;
            if(p.first.act==A_THROW)return 2;
            if(p.first.act==A_DASH)return 3;
            return 4;
        };
        std::stable_sort(order.begin(),order.end(),[&](int a,int b){
            int ca=priority(a),cb=priority(b);
            // Four walking candidates per attack / dash candidate.
            int ra=(a*37)%int(ps.size()),rb=(b*37)%int(ps.size());
            return (ca*int(ps.size())/4+ra)<(cb*int(ps.size())/4+rb);
        });
        struct Result{int id;double score;};
        std::vector<Result> results;
        for(int id:order){
            double a=rollout(base0,ps[size_t(id)],0,12);
            double b=rollout(base1,ps[size_t(id)],1,12);
            double c=rollout(base2,ps[size_t(id)],2,12);
            results.push_back({id,.26*a+.38*b+.36*c});
            if(outOfTime()||stepsUsed>=(duel?12000:6500))break;
        }
        std::sort(results.begin(),results.end(),[](const Result&a,const Result&b){return a.score>b.score;});
        int best=results.empty()?0:results[0].id;
        if(!outOfTime()){
            int count=std::min<int>(duel?24:12,int(results.size()));
            std::vector<Result> refined;
            for(int i=0;i<count;i++){
                int id=results[size_t(i)].id;
                double a=rollout(base2,ps[size_t(id)],2,20);
                double b=rollout(base0,ps[size_t(id)],3,20);
                if(duel){
                    double c=rollout(base1,ps[size_t(id)],1,24,true);
                    refined.push_back({id,.44*results[size_t(i)].score+.20*a+.18*b+.18*c});
                }else refined.push_back({id,.62*results[size_t(i)].score+.20*a+.18*b});
                if(outOfTime()||stepsUsed>=(duel?15500:8500))break;
            }
            std::sort(refined.begin(),refined.end(),[](const Result&a,const Result&b){return a.score>b.score;});
            if(!refined.empty())best=refined[0].id;
        }
        f.action=ps[size_t(best)].first;
        return f.action;
    }
};
DART_MAIN(Bot)
