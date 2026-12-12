// 回旋镖 V3 | 第 8 集 2v2 足球，两个位置各运行一份
#include "soccer.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
using namespace std;
using namespace soccer;
Config cfg;
PlayerView p[4];
i64 bx,by,vx,vy;
double coast[64], reach[64];
using Path=vector<BallPt>;
// 惯性终点加上任意方向加速所能覆盖的半径，近似下一次触球窗口
double gap(int j,int t,double x,double y){
    auto a=p[j];
    return hypot(x-a.x-coast[t]*a.vx,y-a.y-coast[t]*a.vy)-reach[t]-500;
}
int eta(int j,const Path& path){
    for(int t=p[j].cd;t<=42;t++){
        auto b=path[min(t,int(path.size())-1)];
        if(gap(j,t,b.x,b.y)<=0)return t;
    }
    return 43;
}
// 全角度搜索。包含上下墙反弹、角墙、回传以及自己冷却结束后的二次接球。
// 评估球飞行全过程中的最小拦截余量。守方看见出脚后才可改变下一步的方向。
pair<int,int> shoot(){
    double best=-1e12;
    pair<int,int> kick{};
    Path q; q.reserve(36);
    bool duel=min(gap(2,0,bx,by)+1000*p[2].cd,gap(3,0,bx,by)+1000*p[3].cd)<=0;
    auto test=[&](int u,int v){
        while(u*u+v*v>640000){if(abs(u)>abs(v))u-=u>0?1:-1;else v-=v>0?1:-1;}
        if(duel && u<550)return;
        int goal=predict_ball(cfg,bx,by,u,v,32,q);
        if(goal<0)return;
        double margin=3000,score=-1e8;
        bool bank=false;
        int our=42,their=42;
        for(int t=1;t<=int(q.size());t++){
            auto b=q[t-1]; double x=b.x,y=b.y;
            if(b.vy*v<0)bank=true;
            double opp=1e5,own=1e5;
            for(int j=0;j<4;j++){
                auto &a=p[j];
                double dx=x-a.x-coast[t]*a.vx,dy=y-a.y-coast[t]*a.vy;
                double d=sqrt(dx*dx+dy*dy);
                if(j<2){
                    if(t>=(j==0?6:a.cd))own=min(own,d-reach[t]-465);
                    else if(d+reach[t]<445)return;
                }else{
                    double g=d-reach[t-1]-(t>=a.cd?495:445);
                    opp=min(opp,g);
                }
            }
            margin=min(margin,opp);
            if(own<0 && our==42)our=t;
            if(opp<0 && their==42)their=t;
            if(min(our,their)==t){
                double advantage=clamp(opp-own,-1200.,1200.);
                score=.95*x-.27*abs(y-4000)-60*t+advantage*1.5;
                if(own<0 && opp>0)score+=4200+min(1000.,opp);
                if(x<3000)score-=3500;
                if(bank)score+=350;
                if(!goal)break;
            }
        }
        if(goal==1){
            double value=16300+clamp(margin,-1500.,900.)*7-130*q.size()+(bank?260:0);
            score=max(score,value);
        }
        if(duel)score=.12*score+u*12+(by<4000?-v:v)*2;
        if(score>best){best=score;kick={u,v};}
    };
    for(int speed:{800,530,340,180}){
        for(int a=-360;a<360;a+=(speed==800?1:6)){
            double ang=a*acos(-1)/360;
            test(round(speed*cos(ang)),round(speed*sin(ang)));
        }
    }
    // 第六步恢复踢球，给跑动中的自己送球。
    for(int j=0;j<32;j++){
        double a=j*acos(-1)/16;
        test(round((p[0].x+coast[6]*p[0].vx+980*cos(a)-bx)/5.55),
             round((p[0].y+coast[6]*p[0].vy+980*sin(a)-by)/5.55));
    }
    return kick;
}
// 对方将拿球时，枚举可能打进的球路，优先缩小最危险线路的漏防距离。
void protect(double& dx,double& dy, BallPt b,int delay){
    if(delay>4 || b.x>8200 || p[0].x>4200)return;
    struct Threat {double x,y,w,r;};
    vector<vector<Threat>> paths;
    Path q;
    auto a=p[0];
    for(int i=-88;i<=88;i+=2){
        double rad=i*acos(-1)/180;
        if(predict_ball(cfg,b.x,b.y,-lround(800*cos(rad)),lround(800*sin(rad)),19,q)!=-1)continue;
        vector<Threat> path;
        for(int k=1;k<=int(q.size());k++){
            auto z=q[k-1];int n=delay+k;
            if(z.x < -145)continue;
            path.push_back({double(z.x),double(z.y),coast[n-1],reach[k-1]+440});
        }
        if(path.size())paths.push_back(path);
    }
    if(paths.empty())return;
    double best=-1e10,ax=dx,ay=dy;
    for(int i=-1;i<20;i++){
        double x=i<0?ax:40*cos(i*acos(-1)/10),y=i<0?ay:40*sin(i*acos(-1)/10);
        double u=a.vx+x,v=a.vy+y,X=max(300.,a.x+u),Y=a.y+v;
        if(X<=300)u=0;
        double worst=-2000,sum=0;
        for(auto& path:paths){
            double e=2000;
            for(auto z:path){
                double h=max(300.,X+.9*u*z.w)-z.x,l=Y+.9*v*z.w-z.y;
                e=min(e,sqrt(h*h+l*l)-z.r);
            }
            worst=max(worst,e);sum+=max(-150.,e);
        }
        double score=-worst-.28*sum/paths.size()-.45*hypot(x-ax,y-ay);
        if(score>best){best=score;dx=x;dy=y;}
    }
}

pair<int,int> counter(){
    double best=-1e12;
    pair<int,int> kick{};
    Path q; q.reserve(36);
    bool duel=min(gap(2,0,bx,by)+1000*p[2].cd,gap(3,0,bx,by)+1000*p[3].cd)<=0;
    for(int speed:{800,540,320,175}){
        for(int a=-360;a<360;a+=(speed==800?1:5)){
            double ang=a*acos(-1)/360;
            int u=round(speed*cos(ang)),v=round(speed*sin(ang));
            while(u*u+v*v>640000){if(abs(u)>abs(v))u-=u>0?1:-1;else v-=v>0?1:-1;}
            int goal=predict_ball(cfg,bx,by,u,v,34,q);
            if(goal<0 || (duel && u<550))continue;
            double clearance=3000,score=-1e8;
            bool bank=false;
            for(int t=1;t<=int(q.size());t++){
                auto b=q[t-1]; double x=b.x,y=b.y;
                if(b.vy*v<0)bank=true;
                double opp=1e5,own=1e5;
                for(int j=0;j<4;j++){
                    double g=gap(j,t,x,y);
                    if(t<p[j].cd || (j==0 && t<6))g+=50+reach[t]*.75;
                    if(j<2)own=min(own,g);else opp=min(opp,g);
                }
                clearance=min(clearance,opp);
                double pos=.85*x-.25*abs(y-4000)-40*t;
                if(goal==1 && t==int(q.size()) && clearance>-50){
                    score=40000+min(900.,clearance)*3-200*t-abs(y-4000)*.26+(bank?520:0);
                    break;
                }
                if(opp<=0 || own<=0 || t==int(q.size())){
                    double control=clamp(opp-own,-2000.,2000.);
                    score=pos+1.5*control+(own<=0 && opp>0?4300:0)+(bank?600:0);
                    if(own<=0 && opp>0 && t>=6 && gap(0,t,x,y)<=0)score+=800;
                    if(x<2200)score-=5000;
                    break;
                }
            }
            if(duel)score=.15*score+u*12+(by<4000?-v:v)*2;
            if(score>best){best=score;kick={u,v};}
        }
    }
    return kick;
}

int main(){
    ios::sync_with_stdio(false);cin.tie(nullptr);
    string line;
    for(int i=0;i<6;i++)if(!getline(cin,line))return 0;
    int id,ms,first,t,left,s,r,msg;
    cin>>id>>ms>>first;
    for(int i=1;i<64;i++){
        coast[i]=1+.9*coast[i-1];
        reach[i]=reach[i-1]+39.6*coast[i];
    }
    int pressure=0;
    while(cin>>t>>left>>s>>r>>msg>>bx>>by>>vx>>vy){
        for(auto &a:p)if(!(cin>>a.x>>a.y>>a.vx>>a.vy>>a.cd))return 0;
        // 对方长期放空后场时，前插接应反击，减少不必要的门线防守。
        if(max(p[2].x,p[3].x)<8300)pressure+=6;
        else pressure=max(0,pressure-1);
        pressure=min(pressure,400);
        bool openField=pressure>120;
        Path path;
        auto forecast=[&](){
            int goal=predict_ball(cfg,bx,by,vx,vy,42,path);
            path.insert(path.begin(),{bx,by,vx,vy});return goal;
        };
        int goal=forecast();
        int me=eta(0,path),mate=eta(1,path);
        bool lead=me<mate || (me==mate && id==0);
        int kx=0,ky=0;
        if(me==0 && lead){
            auto k=openField?counter():shoot();kx=k.first;ky=k.second;
            vx=kx;vy=ky;p[0].cd=6;goal=forecast();
            me=eta(0,path);mate=eta(1,path);lead=me<=mate;
        }
        auto a=p[0];
        int foe=min(eta(2,path),eta(3,path));
        if(openField){
            auto b=path[min({me,foe+1,int(path.size())-1})];
            double x=b.x,y=b.y;int n=max(1,me);
            // 失去先手就退到射门线上；无球球员留守，避免二人同时追向边线。
            if((!lead && goal!=-1) || (me>foe+1 && goal!=-1)){
                auto f=path[min(foe,int(path.size())-1)];
                x=lead?max(360.,f.x-1200.):clamp(f.x*.17,340.,1650.);
                y=4000+(f.y-4000)*min(1.,x/max(1.,double(f.x)));
                if(!lead)y=clamp(y,3250.,4750.);
                n=clamp(int(hypot(x-a.x,y-a.y)/350)+2,2,11);
            }else if(goal==-1 && me>=int(path.size())){
                x=350;y=path.back().y;n=max(1,int(path.size())-2);
            }
            double dx=x-a.x-coast[n]*a.vx,dy=y-a.y-coast[n]*a.vy;
            double scale=40/max(40.,hypot(dx,dy));
            cout<<lround(dx*scale)<<' '<<lround(dy*scale)<<' '<<kx<<' '<<ky<<" 0"<<endl;
            continue;
        }
        // 后卫只有能抢先解围才离开门前。
        bool back=a.x<p[1].x || (a.x==p[1].x && id==1);
        if(abs(a.x-p[1].x)>500 && min(a.x,p[1].x)<5000){
            int keeperTime=back?me:mate;
            if(keeperTime+5>foe || bx>4200)lead=!back;
        }
        double dx,dy;
        if(goal<0 || lead){
            int n=1;
            double best=1e10;
            for(int j=1;j<=40;j++){
                if(goal && (j>=int(path.size()) || path[j].x < -145))break;
                auto b=path[min(j,int(path.size())-1)];
                double d=gap(0,j,b.x,b.y)+75;
                if(goal<0 && b.x<300)d+=max(0.,300.-b.x-160);
                if(d<best){best=d;n=j;}
                if(d<=0)break;
            }
            auto b=path[min(n,int(path.size())-1)];
            dx=b.x-a.x-coast[n]*a.vx;dy=b.y-a.y-coast[n]*a.vy;
            double scale=min(40/max(1.,hypot(dx,dy)),39.6/reach[n]);
            dx*=scale;dy*=scale;
        }else{
            auto b=path[min({foe,9,int(path.size())-1})];
            double x=clamp(.36*b.x,320.,1600.);
            double y=4000+(b.y-4000)*x/max(600.,double(b.x));
            y=clamp(y,2600.,5400.);
            dx=.18*(x-a.x)-.55*a.vx;dy=.18*(y-a.y)-.55*a.vy;
            double scale=40/max(40.,hypot(dx,dy));dx*=scale;dy*=scale;
            protect(dx,dy,b,foe);
        }
        cout<<lround(dx)<<' '<<lround(dy)<<' '<<kx<<' '<<ky<<" 0"<<endl;
    }
}
