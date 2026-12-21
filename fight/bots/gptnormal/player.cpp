// 听雨楼主  |  武林大会
// 从 decide -> prepare / decide0 读起。
// 1. seed 是统一时间的过去。cur 是某种敌人意图下的此刻。roll 和 trial 不影响真实记录。
// 2. 无须猜的收招窗口和急需躲开的判定优先。交叉火力下交给整场短推演比较。
// 3. 混战单独规划落脚点。队战把友伤、抢位、发信也算在内。
// 这里的距离阈值除了明确的引擎判定外，还含对手在延迟期间移动的经验余量。
#include "fight.hpp"
#include <algorithm>
#include <cmath>
#include <chrono>
#include <utility>
using namespace fight;
using namespace std;
namespace rain {
using P=Player;
using A=Action;
using Clock=chrono::steady_clock;
int dir(i64 d){return d>=0?1:-1;}
bool gr(const P&p){return p.plat>=-1;}
bool freep(const P&p){return p.st==S_IDLE||p.st==S_GUARD;}
bool burstable(const P&p,const Config&c){return (p.st==S_HIT||p.st==S_AIRHIT||p.st==S_PULLED)&&!p.kd&&p.en>=c.en_bar&&p.combo>0;}
int dist(const P&p,const P&q){return iabs(p.x-q.x)+iabs(p.y-q.y);}
int signx(const P&p,const P&q){return dir(q.x-p.x);}
A act(int type,int face=0,int x=0,int y=0){A a;a.act=type;a.face=face;a.mx=x;a.my=y;return a;}
A walk(int x,int y=0){return act(0,x,x,y);}
struct Habit {
    int jump=0,dash=0,jab=0,up=0,hold=0,walk=0,grab=0,burst=0,skill=0,super=0,late=0;
    void add(const P&q){
        if(q.st==S_GUARD) ++hold;
        if(q.st==S_IDLE&&gr(q)) ++walk;
        if(q.f!=2) return;
        switch(q.st){
            case S_JUMPSQ:++jump;break;
            case S_DASH:++dash;break;
            case S_L1:++jab;break;
            case S_UPPER:++up;break;
            case S_THROW:++grab;break;
            case S_BURST:++burst;break;
            case S_SKILL:++skill;break;
            case S_SUPER:++super;break;
        }
    }
};
struct Intent {
    int j=-1, x=0, y=0, mv=0, face=0, when=0;
    double w=1;
    bool used=false;
};
struct Choice {
    A a; double bias=0, sum=0, bad=0, low=1e8;
};
struct Bot {
    int choose_skill(const GameInfo& g) {
        if(g.cf.mode==1&&g.n>=3)return K_BLINK;
        if(g.cf.mode==2){
            if(g.boss()==g.me()&&g.n>2)return K_CHAIN;
            for(int k=0;k<g.n;k++)if(k!=g.me()&&g.team_of(k)==g.team_of(g.me()))return K_BLINK;
        }
        return K_CHAIN;
    }
    const GameInfo* gi=nullptr;
    int id,n,mode,boss,t,delay,foe,nfoe,nmate;
    i64 hp0[MAXP],cap[MAXP];
    Config c;
    bool ally[MAXP],ffa,royal,solo,hunt;
    Habit habits[MAXP];
    int lead,pressure,closeCount;
    static constexpr int R=128;
    Obs hist[R];
    A myact[R];
    int last[MAXP]={-1,-1,-1,-1,-1,-1};
    Game seed,cur,roll,trial;
    Intent plan[MAXP];
    vector<Choice> choices;
    Clock::time_point started;
    int pick=0;
    void init(const GameInfo& g) {
        gi=&g;id=g.me(); n=g.n; c=g.cf; mode=c.mode;boss=g.boss();delay=c.delay;
        ffa=mode==1;royal=id==boss;
        for(int j=0;j<n;j++){
            ally[j]=g.team_of(j)==g.team_of(id);
            hp0[j]=g.initial_hp(j);cap[j]=g.max_hp(j);
        }
        survey();
        choices.reserve(40);
        for(Game*z:{&seed,&cur,&roll,&trial}){
            z->cf=c;z->map=g.map;z->n=n;z->hits.reserve(24);
        }
    }
    // Only the mutable combat state is needed in a search node.
    void reset(Game&g,const Game&s){
        g.t=s.t;g.no=s.no;g.over=false;g.winner=-1;g.winner_team=-1;
        for(int j=0;j<n;j++){
            g.p[j]=s.p[j];g.lasthit[j]=s.lasthit[j];g.killer[j]=-1;
        }
        for(int k=0;k<s.no;k++)g.o[k]=s.o[k];
        g.hits.clear();
    }
    int remain(const P&q)const{
        if(freep(q))return 0;
        if(q.st==S_DOWN)return frames_left(q)+c.getup_t;
        if(q.st==S_THROWN)return frames_left(q)+c.down_t+c.getup_t;
        return q.len?frames_left(q):22;
    }
    // Reconstruct teammate button presses where discernible from the next state.
    A infer(const P&p,const P&q){
        int s=q.st,f=q.face;
        if(s==S_IDLE)return act(0,f,q.aux,q.vy>p.vy&&q.jumps>p.jumps?1:q.dropt>p.dropt?-1:0);
        if(s==S_GUARD)return act(A_GUARD,f);
        if(q.f!=2)return {};
        if(s==S_DASH)return act(A_DASH,f,q.aux);
        if(s==S_JUMPSQ)return act(0,f,q.aux,1);
        if(s==S_THROW)return act(A_THROW,f,q.aux);
        if(s==S_BURST)return act(A_BURST);
        if(s==S_SKILL||s==S_SUPER)return act(s==S_SKILL?A_SKILL:A_SUPER,f);
        if(is_attack(s))return act((s==S_L1||s==S_L2||s==S_L3||s==S_AIRL)?A_LIGHT:A_HEAVY,f,0,s==S_SLAM?-1:s==S_UPPER?1:0);
        return {};
    }
    // 还原观察延迟之前的己方队形和物件。敌人的快照已经是那个时刻。
    void prepare(const Obs&o){
        t=o.t;hist[t%R]=o;
        int b=max(0,t-delay);auto&h=hist[b%R];
        seed.t=b;seed.no=0;
        int hp[MAXP]={};nfoe=nmate=0;closeCount=0;
        const P&m=o.me();int best=10000000;
        foe=-1;
        for(int j=0;j<n;j++){
            seed.p[j]=(ally[j]?h:o).p[j];seed.lasthit[j]=last[j];
            const P&q=o.p[j];
            if(!o.alive(j))continue;
            hp[gi->team_of(j)]+=q.hp;
            if(ally[j]){nmate+=j!=id;continue;}
            if(t>delay){
                habits[j].add(q);
                auto&prev=hist[(t-1)%R].p[j];
                if(q.st==S_BURST&&q.f==2&&prev.st==S_HIT&&prev.f>=4)habits[j].late++;
            }
            ++nfoe;int d=dist(m,q);
            closeCount+=d<4400;
            int val=d+((q.st==S_DOWN||q.st==S_THROWN)?2400:0);
            if(mode!=0){
                val-=int(max<i64>(0,c.hp/3-q.hp))*6;
                if(mode==2)for(int a=0;a<n;a++)if(ally[a]&&a!=id&&o.alive(a)){
                    if(o.inbox[a].target==j&&o.inbox[a].intent==1)val-=700;
                    if((o.p[a].x-m.x)*(q.x-o.p[a].x)>0&&abs(o.p[a].y-m.y)<1500&&d<4200)val+=1150;
                }
                if(mode==2&&j==boss)val-=600;
            }
            if(val<best){best=val;foe=j;}
        }
        for(auto&w:h.objs)if(ally[w.owner])seed.add_obj(w);
        for(auto&w:o.objs)if(!ally[w.owner])seed.add_obj(w);
        int other=0;
        for(int k=0;k<n;k++)if(k!=gi->team_of(id))other=max(other,hp[k]);
        lead=hp[gi->team_of(id)]-other;
        solo=(nfoe==1&&nmate==0);
        hunt=(mode==2&&nmate>0);
        pressure=(lead<0?1:0)+(lead<=0&&t>c.shrink_end?1:0)+(lead<=0&&t>c.steps-160?2:0);
        if(t&&m.hp<hist[(t-1)%R].me().hp)last[id]=m.lk>=0?m.lk:foe;
        if(foe>=0&&m.hit==1)last[foe]=id;
    }
    // A small set of opponent intentions. 'when' is relative to the delayed snapshot.
    Intent intent(const Game&g,int j,int z){
        Intent a;int k=g.nearest(j);a.j=k;
        if(k<0)return a;
        auto&p=g.p[j];auto&q=g.p[k];
        int d=signx(p,q),x=gap_x(p,q),y=q.y-p.y;
        int v=p.st==S_IDLE?int(p.aux):int(isign(p.vx));
        if(p.st==S_JUMPSQ)v=p.aux;
        a.face=d;a.x=v;
        bool ground=gr(p),near=x<2300&&abs(y)<1900;
        auto&h=habits[j];
        // Variants approximate time of commitment, target, and eventual response.
        switch(z%20){
            case 0:a.w=4.2;a.mv=p.st==S_GUARD?A_GUARD:0;break;
            case 1:a.x=d;a.w=1.65;break;
            case 2:a.x=d;a.mv=A_LIGHT;a.when=0;a.w=1.35;break;
            case 3:a.x=d;a.mv=A_HEAVY;a.y=ground?1:0;a.w=ground&&y>500?2:1;break;
            case 4:a.x=-d;a.w=1.35;break;
            case 5:a.x=d;a.mv=A_DASH;a.w=ground&&x>2100?1.5:0.7;break;
            case 6:a.x=0;a.mv=A_GUARD;a.w=p.st==S_GUARD?2.8:0.7;break;
            case 7:a.x=d;a.y=1;a.w=1;break;
            case 8:a.x=d;a.mv=A_SKILL;a.w=1.4;break;
            case 9:a.x=d;a.mv=A_LIGHT;a.when=3;a.w=1;break;
            case 10:a.x=-d;a.mv=A_DASH;a.when=3;a.w=0.75;break;
            case 11:a.x=0;a.mv=A_HEAVY;a.y=ground?0:-1;a.w=0.55;break;
            case 12:a.x=d;a.mv=A_THROW;a.w=0.55;break;
            case 13:a.x=v;a.mv=A_SUPER;a.w=1.3;break;
            case 14:a.x=0;a.w=1.;break;
            case 15:a.x=v;a.mv=A_LIGHT;a.when=6;a.w=1.25;break;
            case 16:a.x=-d;a.y=1;a.w=.6;break;
            case 17:a.x=v;a.mv=A_HEAVY;a.y=ground?1:-1;a.when=4;a.w=.85;break;
            case 18:a.x=d;a.mv=A_SKILL;a.when=4;a.w=.7;break;
            case 19:a.x=d;a.mv=A_DASH;a.when=4;a.w=.8;break;
        }
        if(a.mv==A_LIGHT&&near)a.w*=min(2.4,1.2+.19*h.jab);
        if(a.mv==A_THROW)a.w*=min(3.,.9+.6*h.grab);
        if(ground&&p.st==S_IDLE&&p.f>15&&p.vx==0&&z==0)a.w*=2.1;
        if(p.st==S_GUARD&&p.f>10&&z==0)a.w*=2.4;
        if(a.mv==A_GUARD&&near)a.w*=min(3.,1.+.09*h.hold);
        if(a.mv==A_DASH&&p.dcd>delay)a.w*=.4;
        if(a.mv==A_SKILL&&(p.scd>delay||p.en<c.en_bar-50))a.w*=.22;
        if(a.mv==A_SUPER&&p.en<3*c.en_bar-50)a.w*=.18;
        if(!ground && a.mv==A_DASH){a.mv=0;a.y=!p.jumps?1:0;}
        if(!ground && a.mv==A_GUARD)a.mv=0;
        if(a.mv==A_THROW&&(!ground||!near))a.w*=.25;
        if(a.mv==0&&a.y==1&&p.jumps)a.y=0;
        return a;
    }
    A combo(const Game&g,int j,int k,int z){
        auto&p=g.p[j];auto&q=g.p[k];
        if(!p.hit)return {};
        if(p.st==S_L1)return act(A_LIGHT);
        if(p.st==S_L2)return p.hit==2||z%3==0?act(A_LIGHT):act(A_HEAVY,0,0,z%3==1);
        if(p.st==S_AIRL)return act(A_HEAVY);
        if(p.st==S_UPPER&&p.hit==1&&p.f>c.mv[M_UPPER].s+c.mv[M_UPPER].a&&q.st==S_AIRHIT)return walk(signx(p,q),1);
        return {};
    }
    A opponent(const Game&g,int j,int u,int z,Intent&a){
        auto&p=g.p[j];int k=a.j;
        if(k<0||!g.alive(k))k=g.nearest(j);
        if(k<0||!g.alive(j))return {};
        auto&q=g.p[k];int dx=gap_x(p,q),d=signx(p,q),dy=q.y-p.y;
        if(burstable(p,c)&&z%5!=1&&(p.st!=S_AIRHIT||dy>-1000))return act(A_BURST);
        if(!freep(p)){
            if(g.can_cancel(p))return combo(g,j,k,z);
            return {};
        }
        bool ground=gr(p);
        if(u>=delay+1&&q.st==S_SUPER&&q.f>delay+1&&q.tg==j&&q.sub!=3&&q.skill!=K_COUNTER){
            int left=c.mv[M_XBLINK+q.skill].s+1-q.f;
            if(z%9!=2&&left>=-1&&left<4){
                if(p.en>=3*c.en_bar&&(ground||g.skill_air_ok(p.skill,true)))return act(A_SUPER,d);
                if(p.skill==K_COUNTER&&p.en>=c.en_bar&&!p.scd&&ground&&left>=2)return act(A_SKILL,d);
                if(ground&&!p.dcd)return act(A_DASH,d,d);
                if(p.skill==K_BLINK&&p.en>=c.en_bar&&!p.scd)return act(A_SKILL,d);
            }
        }
        // Once the opponent has seen a special, expect a defensive response.
        if(u>=delay&&q.st==S_SKILL&&q.f>=delay+2&&q.f<17&&!q.hit&&
            (q.skill==K_CHAIN||q.skill==K_RUSH||q.skill==K_WAVE)&&z%5!=0&&abs(dy)<1550&&q.face==-d){
            if(!p.dcd&&ground&&dx<3700)return act(A_DASH,d,d);
            if(ground&&q.skill!=K_CHAIN&&dx<5000)return act(A_GUARD,d);
            if(p.skill==K_BLINK&&p.en>=c.en_bar&&!p.scd&&dx<4300)return act(A_SKILL,d);
        }
        int mx=a.x;
        if(!a.used&&u>=a.when){
            int m=a.mv;
            if(m==A_DASH&&ground&&!p.dcd){a.used=true;return act(m,d,mx);}
            if(m==A_SKILL&&p.en>=c.en_bar&&!p.scd&&(ground||g.skill_air_ok(p.skill,false))&&
                (p.skill!=K_COUNTER||dx<2100)){
                a.used=true;return act(m,d);
            }
            if(m==A_SUPER&&p.en>=3*c.en_bar&&(ground||g.skill_air_ok(p.skill,true))){a.used=true;return act(m,d);}
            if(!m&&a.y&&((ground&&p.st!=S_JUMPSQ)||(!ground&&!p.jumps&&p.jt>=c.jump2_gap))){
                a.used=true;return walk(mx,1);
            }
            if(m==A_LIGHT&&dx<=(ground?1380:2000)&&abs(dy)<(ground?1600:2350)){a.used=true;return act(m,d);}
            if(m==A_HEAVY&&dx<(ground?1630:2050)&&dy<(ground?4200:2100)&&dy>-(ground?1500:5900)){
                a.used=true;return act(m,d,0,ground?a.y:min(a.y,0));
            }
            if(m==A_THROW&&ground&&dx<1190&&abs(dy)<360&&q.tprot<4){a.used=true;return act(m,d,d);}
            if(m==A_GUARD&&ground&&q.st!=S_THROW&&dx<1800&&abs(dy)<2000)return act(m,d);
        }
        if(u>=delay){
            if(ground&&dx<1670&&abs(dy)<2000&&is_attack(q.st)&&q.f>delay&&q.f<=c.mv[attack_move(q.st)].s+c.mv[attack_move(q.st)].a&&!q.hit){
                if(!p.dcd&&z%3==0)return act(A_DASH,d,d);
                return act(A_GUARD,d);
            }
            if(dx<1310&&abs(dy)<1300&&(z%4!=0||busy_attacking(q))){
                if(ground&&q.st==S_GUARD&&dx<=1100&&!q.tprot&&z%3==0)return act(A_THROW,d,d);
                return act(A_LIGHT,d);
            }
            if(ground&&dx<=1510&&dy>1350&&dy<3000&&q.vy<=0&&z%3!=2)return act(A_HEAVY,d,0,1);
            if(dx>1400&&(!a.used||z%2))mx=z%4==0?-d:d;
            if(!gr(p)&&dx<1900&&dy<0&&dy>-2100)return act(A_LIGHT,d);
        }
        return act(0,mx?mx:d,mx);
    }
    int indexFor(int i,int j)const{return !i?0:(j==foe?i:(i*7+j*3)%20);}
    // 每个假设都逐帧核对实时反馈。补回己方真值，避免一帧小误差积累成假命中。
    double reconstruct(const Obs&o,int z){
        reset(cur,seed);
        double prior=1,err=0;
        for(int j=0;j<n;j++)if(j!=id&&cur.alive(j)){
            plan[j]=intent(cur,j,indexFor(z,j));
            if(j==foe)prior=plan[j].w;
        }
        A a[MAXP];
        for(int u=0;cur.t<t;u++){
            int l=cur.t%R,r=(cur.t+1)%R;
            for(int j=0;j<n;j++)if(cur.alive(j)){
                if(ally[j])a[j]=(j==id?myact[l]:infer(hist[l].p[j],hist[r].p[j]));
                else a[j]=opponent(cur,j,u,indexFor(z,j),plan[j]);
            }
            cur.step(a);
            const P&p=cur.p[id];const P&q=hist[r].me();
            if(p.hp!=q.hp||p.hit!=q.hit||p.st!=q.st)err+=5;
            err+=min(2.,(double)dist(p,q)/130);
            if(p.en!=q.en)err+=.6;
            for(int j=0;j<n;j++)if(ally[j])cur.p[j]=hist[r].p[j];
            cur.over=false;
        }
        for(int j=0;j<n;j++)if(ally[j]&&j!=id)plan[j]=intent(cur,j,indexFor(z,j));
        for(int k=cur.no-1;k>=0;k--)if(ally[cur.o[k].owner])cur.del_obj(k);
        for(auto&w:o.objs)if(ally[w.owner])cur.add_obj(w);
        return prior*exp(-min(24.,err));
    }

    // Strategic displacement on the ground. Stay outside a walk-in jab and meet a jump from below.
    int spacing(const Game&g){
        auto&p=g.p[id];auto&q=g.p[foe];int d=signx(p,q),x=gap_x(p,q),dy=q.y-p.y;
        if(ffa&&nfoe>1&&t<c.shrink_end){
            double best=-1e12;int ans=0;
            for(int u:{0,-1,1}){
                int nx=iclamp(p.x+u*2200,g.xmin(),g.xmax());
                double v=min<i64>(4000,min(nx-g.xmin(),g.xmax()-nx))*.15;
                int near=50000;
                for(int i=0;i<n;i++)if(!ally[i]&&g.alive(i)){
                    int r=abs(nx-int(g.p[i].x))+abs(int(p.y-g.p[i].y));
                    near=min(near,r);
                    v+=min(8500,r)*.33;
                }
                v+=min(7500,near);
                if(q.hp<220&&p.en>=c.en_bar*2.85&&abs(nx-q.x)>4500)v-=(abs(nx-q.x)-4500)*2;
                if(v>best)best=v,ans=u;
            }
            return ans;
        }
        if(royal&&nfoe>=2){
            int side=0;int active=0;
            for(int j=0;j<n;j++)if(!ally[j]&&g.alive(j)&&!g.invul(g.p[j])&&dist(p,g.p[j])<6200){
                active++;side+=signx(p,g.p[j]);
            }
            if(active>=2&&side&&x<4500)return -int(isign(side));
        }
        if(hunt&&x<2600&&abs(dy)<2200){
            for(int j=0;j<n;j++)if(j!=id&&ally[j]&&g.alive(j)&&dist(p,g.p[j])<2000&&(g.p[j].x-p.x)*d>0)return -d;
        }
        if(q.st==S_DOWN||q.st==S_GETUP||q.st==S_THROWN){
            if(x>2300)return d;
            return x<1600?-d:0;
        }
        if(q.st==S_AIRHIT&&q.kd&&!q.inv)return x>900?d:0;
        if(q.st==S_SKILL&&q.skill==K_COUNTER&&g.stance(q)==1&&remain(q)>20)return x>850?d:0;
        if(!gr(q)&&dy>-300&&dy<4600&&q.vy<100&&q.st!=S_SUPER)return x>1100?d:0;
        if(!freep(q)&&!g.invul(q)&&remain(q)>=8&&q.st!=S_SKILL&&q.st!=S_SUPER)return x>900?d:0;
        if(q.st==S_GUARD&&q.f>=5&&q.tprot<6)return x>850?d:0;
        int goal=pressure>=2?1050:pressure==1||hunt?1900:lead>0?4900:3200;
        if(royal&&nfoe>1)goal=3300;
        if(p.en>=3*c.en_bar)goal=min(goal,3400);
        if(dy>=2800&&x<2000&&lead>=0)goal=1600;
        return x>goal+150?d:x<goal-180?-d:0;
    }
    void add(A a,double b=0){choices.push_back({a,b});}
    void candidates(const Obs&o){
        choices.clear();
        const P&p=o.me();const P&q=cur.p[foe];
        int x=gap_x(p,q),y=q.y-p.y,d=signx(p,q);
        bool ground=gr(p);
        pick=spacing(cur);
        double k=(ffa&&nfoe>1?6.0:3.5)+pressure*1.4;
        for(int r:{0,d,-d}){
            double v=(r==pick?k:(r==-pick&&pick?-k*.65:0));
            if(!ground)v=r==pick?2:0;
            if(r&&ground&&p.plat>=0){
                auto&b=gi->M().plats[p.plat];
                if((p.x+c.walk_v*r>b.x1||p.x+c.walk_v*r<b.x0)&&y>-1200)v-=12;
            }
            add(act(0,r?r:d,r),v);
        }
        bool many=nfoe>1;
        if(ground){
            for(int r:{d,-d}){
                if(!p.dcd)add(act(A_DASH,d,r),-(q.en>=c.en_max-110?18:9)+(many&&r==pick?4:0));
                if(r==d||many||x<3200)add(act(A_GUARD,r),-1.2);
            }
            if(p.plat>=0&&(y<-1000||many||x<2600))add(act(0,d,pick,-1),y<-1700?7:-12);
            if((y>=2500&&pressure>0)||hunt||x<2700||!solo||cur.no){
                add(walk(d,1),y>2900&&pressure>0?6:-18);
                add(walk(-d,1),-16);
            }
            if(x<3700||many){
                add(act(A_THROW,d,d),-9);
                for(int r:{d,-d}){
                    if(r!=d&&x>2400&&!many)continue;
                    add(act(A_LIGHT,r),-4);
                    add(act(A_HEAVY,r,0,1),-7);
                    if(x<2800||many)add(act(A_HEAVY,r),-12);
                }
            }
        }else{
            if(!p.jumps&&p.jt>=c.jump2_gap)for(int r:{d,-d,0})add(act(0,d,r,1),y>2000&&pressure?3:-5);
            for(int r:{d,-d}){
                add(act(A_LIGHT,r),-3);
                add(act(A_HEAVY,r),-6);
                if(y<1000||many)add(act(A_HEAVY,r,0,-1),-13);
            }
        }
        if(p.en>=c.en_bar&&!p.scd&&(ground||cur.skill_air_ok(p.skill,false))){
            add(act(A_SKILL,d),-4);
            if(p.skill!=K_BLINK&&p.skill!=K_COUNTER&&(many||x<2000))add(act(A_SKILL,-d),-6);
        }
        if(p.en>=3*c.en_bar&&(ground||cur.skill_air_ok(p.skill,true))){
            add(act(A_SUPER,d),-6);
            if(p.skill!=K_BLINK&&p.skill!=K_COUNTER&&(many||x<2000))add(act(A_SUPER,-d),-8);
        }
    }
    A follow(const Game&g,const A&a,int i,int z){
        auto&p=g.p[id];int j=g.nearest(id);
        if(j<0)return {};
        auto&q=g.p[j];
        if(!freep(p)){
            if(g.can_cancel(p))return combo(g,id,j,2);
            if(burstable(p,c)&&p.st!=S_AIRHIT)return act(A_BURST);
            return {};
        }
        int x=gap_x(p,q),y=q.y-p.y,d=signx(p,q);
        if(i<4&&a.act==A_GUARD)return a;
        if(i>=4&&gr(p)&&x<1800&&abs(y)<2300&&((is_attack(q.st)&&!q.hit&&q.f>4)||(q.st==S_SKILL&&q.skill==K_RUSH)))return act(A_GUARD,d);
        if(i>=3&&gr(p)&&x<=1300&&abs(y)<1200&&!g.invul(q)&&
          (q.st==S_THROW||q.st==S_LAND||(is_attack(q.st)&&q.f>c.mv[attack_move(q.st)].s+c.mv[attack_move(q.st)].a))&&remain(q)>=5)
            return act(A_LIGHT,d);
        if(i>=4&&a.act==A_GUARD)return act(A_GUARD,d);
        int m=(a.act==0?a.mx:0);
        if(i>=5&&gr(p)&&x<1250&&y<1600&&y>-1400&&q.st!=S_THROW)return act(A_GUARD,d);
        if(i>=6&&gr(p)&&m==d&&x<1800)m=0;
        return act(0,m?m:d,m);
    }
    // Measure a locked sequence by its remaining damage, irrespective of the search cutoff.
    double locked(const Game&g,const P&p){
        if(p.st!=S_LOCKED||p.lk<0)return 0;
        auto&a=g.p[p.lk];auto&m=c.mv[M_XBLINK+a.skill];
        double v=0;
        for(int k=0;k<m.n-a.aux;k++)v+=m.dmg*max(c.super_min,100-c.scale_step*(p.combo+k))*.01;
        return min<double>(p.hp,v);
    }
    double exposure(const Game&g,int j,int k){
        auto&p=g.p[j];auto&q=g.p[k];
        if(!g.alive(j)||!g.alive(k)||g.invul(p)||p.st==S_GUARD)return 0;
        int x=gap_x(p,q),dy=p.y-q.y;
        if(p.st==S_AIRHIT&&p.kd)return p.inv?0:((x<2750&&dy>1100&&p.vy>=0)?52:6);
        if(p.st==S_PULLED)return burstable(p,c)?45:110;
        if(p.st==S_HIT||p.st==S_AIRHIT){
            if(burstable(p,c))return 35;
            if((q.st==S_L1||q.st==S_L2||q.st==S_HEAVY||q.st==S_AIRL)&&x<1720&&abs(dy)<1650)return q.st==S_L1?100:63;
        }
        int l=remain(p)-remain(q);
        if(p.st==S_GSTUN||p.st==S_JUMPSQ)return 0;
        if(g.stance(p))return g.stance(p)==1&&gr(q)&&l>=10&&abs(dy)<350&&x<2000?72:0;
        if(is_attack(p.st)&&!p.hit&&p.f<=c.mv[attack_move(p.st)].s+c.mv[attack_move(p.st)].a)return 0;
        if(p.st==S_SKILL&&p.skill==K_RUSH&&!p.hit&&p.sub<2)return 0;
        if(p.st==S_SUPER&&p.sub<2)return 0;
        if(freep(p)||l<=0)return 0;
        double s=min(1.,max(0.,(l+1-max(0,x-1270)/205.)/7.));
        if(dy>2500||dy<-1900)s*=.15;
        if(q.st==S_AIRHIT||q.st==S_DOWN)s*=.2;
        return s*92;
    }
    // 叶子估分：已结算和锁定伤害、谁补刀、能量差、硬直差、侧翼风险。
    double value(const Game&g,const Choice&ch,int z){
        auto&p=g.p[id];auto&m=cur.p[id];
        double sc=0;
        double danger=0;int near=50000;
        bool crowd=ffa&&nfoe>1;
        double selfwt=crowd?2.45:royal&&nfoe>1?1.35:lead>0&&solo?1.17:1.05;
        for(int j=0;j<n;j++){
            auto&q=g.p[j];auto&w=cur.p[j];
            if(w.hp<=0)continue;
            double d=w.hp-q.hp, future=locked(g,q);
            if(ally[j]){
                double v=(j==id?selfwt:1.08);
                sc-=v*(d+future);
                if(!g.alive(j))sc-=(j==id?340:130);
                if(j!=id&&g.lasthit[j]==id&&d>0)sc-=d*1.2+(q.hp==0?190:0);
                if(j!=id&&q.hp>0&&abs(q.y-p.y)<1800){
                    int x=gap_x(p,q);
                    sc-=max(0,2350-x)*.008;
                    if(busy_attacking(q)&&!q.hit&&x<1570&&(p.x-q.x)*q.face>0)sc-=11;
                }
            }else{
                bool mine=g.lasthit[j]==id||q.lk==id;
                double f=(crowd?(mine?.73:.025):1.);
                sc+=f*(d+future);
                if(d+future>=w.hp-.5)sc+=crowd?(mine?345:15):220;
                if(!g.alive(j))continue;
                int ds=dist(p,q);
                near=min(near,ds);
                if(ds<6000){
                    danger=max(danger,exposure(g,id,j));
                    sc+=exposure(g,j,id)*(crowd?.34:.72);
                    if(crowd)sc-=max(0,4000-ds)*.004;
                }
            }
        }
        sc-=danger*selfwt;
        if(!g.alive(id))return sc;
        if(g.over&&g.t>=c.steps){
            if(mode==2)sc+=g.winner_team==gi->team_of(id)?390:g.winner_team<0?0:-390;
            else if(solo)sc+=g.winner==id?390:g.winner<0?0:-390;
        }
        int cost=m.en-p.en+c.en_tick*(g.t-cur.t);
        if(cost>500)sc-=(cost>=2500?103:46)*(t>c.steps-70?.28:1.);
        if(ch.a.act==A_SUPER&&p.st==S_SUPER&&p.sub!=3&&p.skill==K_BLINK)sc-=65;
        if(p.st==S_BURST||p.inv)sc+=9;
        if(!gr(p)&&!hurt_state(p.st)&&p.st!=S_SUPER)sc-=gr(m)?9:3;
        if(p.st==S_LAND)sc-=5;
        if(gr(p)&&!p.dcd)sc+=3;
        if(crowd){
            sc+=min(near,7000)*.009;
            if(gr(p)&&p.y==0)sc+=den?3:10;
            if(gr(p)&&den&&p.y==floors[den].y)sc+=9;
            if(gr(m)&&(!den&&m.y==0||den&&m.y==floors[den].y)&&!gr(p)&&!hurt_state(p.st))sc-=21;
            if(!gr(p)&&!hurt_state(p.st)&&!p.inv&&p.st!=S_SUPER)sc-=7;
            if(p.st==S_SUPER&&p.skill==K_BLINK&&p.sub==3&&p.tg>=0&&g.p[p.tg].hp>200){
                sc-=45;
                if(den&&m.y==floors[den].y)sc-=88;
                if(!den&&m.y==0&&g.p[p.tg].y>1300)sc-=45;
            }
        }
        if(p.st==S_THROW)sc-=13;
        if(p.st==S_UPPER&&p.hit==1)sc+=34;
        if(p.st==S_GSTUN&&p.gd<240)sc-=24;
        if(is_attack(p.st)&&!p.hit&&p.f>c.mv[attack_move(p.st)].s+c.mv[attack_move(p.st)].a)sc-=12;
        if(royal&&nfoe>1){
            int left=0,right=0;
            for(int j=0;j<n;j++)if(!ally[j]&&g.alive(j)&&!g.invul(g.p[j])&&dist(p,g.p[j])<4000){
                if(p.x<g.p[j].x)right++;else left++;
            }
            if(left&&right)sc-=30;
            if(left+right>1)sc-=11*(left+right-1);
            sc+=min(near,4500)*.004;
        }
        if(crowd&&near<2700&&gr(p)){
            int l=0,r=0;
            for(int j=0;j<n;j++)if(!ally[j]&&g.alive(j)&&!g.invul(g.p[j])&&dist(p,g.p[j])<3400)
                (p.x<g.p[j].x?r:l)++;
            if(l&&r)sc-=24;
            if(!l||!r)sc+=5;
        }
        if(near<3000&&p.dcd>0)sc-=3;
        if(ch.a.act==A_SKILL&&m.skill==K_CHAIN&&p.st==S_SKILL&&p.sub==3&&p.tg>=0&&g.p[p.tg].st==S_PULLED&&!ally[p.tg])sc+=38;
        return sc;
    }

    // A second safety margin around friendly hitboxes, since a real ally is free to turn.
    double riskToTeam(const Game&g,int face,int mk)const{
        if(!nmate||mk<0)return 0;
        const P&p=g.p[id];const auto&m=c.mv[mk];double risk=0;
        for(int j=0;j<n;j++)if(ally[j]&&j!=id&&g.alive(j)){
            auto&q=g.p[j];if(g.invul(q)&&q.st!=S_SUPER&&remain(q)>m.s+1)continue;
            int t=m.s+1;
            int xx=(q.x-p.x)*face,yy=q.y-p.y;
            int px=xx+(q.vx-(gr(p)?0:p.vx))*face*t,py=yy+q.vy*t;
            if(!gr(q))py-=c.grav*t*(t+1)/2;
            if(!gr(p))py-=p.vy*t-c.grav*t*(t+1)/2;
            int far=mk==M_THROW?m.x1:m.x1+c.half_w;
            int near=mk==M_THROW?-m.x1:m.x0-c.half_w;
            int lo=mk==M_THROW?-300:m.y0-c.body_h,hi=mk==M_THROW?300:m.y1;
            if(mk==M_RUSH)far+=m.a*m.v;
            if(mk==M_CHAIN||mk==M_XCHAIN)near=800,far=m.rng+1100,lo=-1300,hi=1700;
            if(mk==M_WAVE||mk==M_XWAVE)near=150,far=20000,lo=-1350,hi=1500;
            bool now=xx>=near&&xx<=far&&yy>=lo&&yy<=hi;
            bool future=px>=near&&px<=far&&py>=lo&&py<=hi;
            bool edge=freep(q)&&xx>near-500&&xx<far+600&&yy>lo-250&&yy<hi+250;
            double chance=(now&&future?1.0:future?.8:now?.58:edge?.23:0.);
            if(q.st==S_SUPER&&q.sub==3)chance=0;
            if(q.st==S_DOWN&&remain(q)>t)chance=0;
            risk+=chance*(q.hp<=m.dmg?210:mk==M_L1?26:mk==M_UPPER?47:63);
        }
        return risk;
    }
    int moveCode(const A&a,const P&p)const{
        if(a.act==A_LIGHT)return gr(p)?M_L1:M_AIRL;
        if(a.act==A_HEAVY)return gr(p)?(a.my==1?M_UPPER:M_HEAVY):(a.my<0?M_SLAM:M_AIRH);
        if(a.act==A_THROW)return M_THROW;
        if((a.act==A_SKILL||a.act==A_SUPER)&&p.skill!=K_BLINK&&p.skill!=K_COUNTER)
            return (a.act==A_SKILL?M_BLINK:M_XBLINK)+p.skill;
        return -1;
    }
    void refine(const Obs&o){
        auto&p=o.me();auto&q=o.p[foe];auto&v=cur.p[foe];
        int dx=gap_x(p,q),dy=q.y-p.y,d=signx(p,q);
        bool single=solo||!otherDanger(foe,4800);
        bool idle=freep(q),weak=lockedRecovery(cur,v);
        bool superDanger=q.en>=3*c.en_bar-120;
        bool blinkReady=q.skill==K_BLINK&&q.scd<=10&&q.en>=c.en_bar-90;
        bool counterReady=q.skill==K_COUNTER&&q.scd<=10&&q.en>=c.en_bar-90&&gr(q);
        bool duelGround=gr(p)&&gr(q)&&idle&&single;
        int back=d>0?p.x-cur.xmin():cur.xmax()-p.x;
        bool chase=pressure>=2;
        for(auto&ch:choices){
            auto&a=ch.a;auto&b=ch.bias;
            if(nmate){
                b-=riskToTeam(cur,a.face?a.face:p.face,moveCode(a,p));
                if(a.act==A_DASH&&a.mx==d&&dx<2850&&dx>750&&q.en<c.en_max-80&&
                   !activeThreat(v)){
                    for(int j=0;j<n;j++)if(j!=id&&ally[j]&&cur.alive(j)&&gap_x(p,cur.p[j])<1950&&abs(p.y-cur.p[j].y)<1800&&
                        (q.x-cur.p[j].x)*d>0&&p.x+d*c.dash_v*c.dash_t>cur.xmin()&&p.x+d*c.dash_v*c.dash_t<cur.xmax())b+=9;
                }
            }
            if(royal&&nfoe>=2){
                if(a.act==A_NONE&&a.my==1&&gr(p))b-=12;
                if(a.act==A_THROW&&abs(dy)<350&&dx<1200)b+=8;
            }
            if(ffa&&nfoe>1){
                if(a.act==A_SKILL&&p.skill==K_BLINK&&lead>=0)b-=28;
                if(a.act==A_SUPER){
                    int j=cur.nearest(id);
                    if(j>=0){
                        auto&u=cur.p[j];
                        bool evade=gr(u)&&u.dcd<=10||u.en>=c.en_max-100||u.skill==K_BLINK&&u.en>=c.en_bar-80&&u.scd<=10;
                        if(evade&&(freep(u)||u.st==S_DOWN||u.st==S_GETUP||u.st==S_LAND))b-=125;
                        if(p.skill==K_BLINK&&keepDistance(o,j))b-=156;
                    }
                }
                if(a.act==A_HEAVY&&gr(p)&&!a.my)b-=38;
                if(a.act==A_SKILL&&p.skill==K_BLINK&&p.en>c.en_max-130&&p.hp>260)b-=28;
                if(a.act==A_HEAVY&&gr(p)&&a.my&&gr(q)&&dy<=1400&&freep(q))b-=30;
                if(gr(p)&&a.act==A_LIGHT&&dx>1570&&closeCount<=1)b-=12;
                if(gr(p)&&a.act==A_HEAVY&&a.my==1&&dy>=1800&&gr(q)&&dx>=1530)b-=35;
                if(!den&&p.y==0&&gr(p)&&a.act==A_NONE&&a.my==1)b-=32;
                if(a.act==A_NONE&&a.my>0&&p.plat==-1&&!den)b-=42;
                if(den&&gr(p)&&p.y==floors[den].y&&a.act==A_NONE&&a.my)b-=19;
                if(p.plat>=0&&gr(p)&&p.y<=c.mv[M_UPPER].y1&&!den&&a.my<0&&a.act==A_NONE&&dx>1900)b+=23;
                if(a.act==A_HEAVY&&gr(p)&&a.my==1&&gr(q)&&dy>1700&&dy<=2900&&dx<1450)b+=27;
                if(a.act==A_NONE&&p.plat>=0&&a.my<0&&dy<-1450)b-=21;
                if(a.act==A_DASH&&q.skill==K_BLINK&&q.en>=c.en_max-110)b-=23;
                if(a.act==A_LIGHT&&gr(p)&&closeCount>=2&&dx<1450)b+=8;
            }
            if(single&&gr(p)&&gr(v)&&weak&&a.act==A_HEAVY&&(gap_x(p,v)>1450||remain(v)<=10))b-=165;
            if(single&&gr(p)&&gr(v)&&!weak){
                if(a.act==A_HEAVY&&q.st!=S_GETUP&&q.st!=S_DOWN)b-=80;
                if(a.act==A_HEAVY&&(!a.my||v.dcd<=10))b-=30;
                if(a.act==A_LIGHT&&gap_x(p,v)>=1450)b-=30;
                if(a.act==A_THROW&&(v.st!=S_GUARD||v.f<4)&&!cur.stance(v))b-=30;
                if(a.act==A_NONE&&a.my==1&&pressure<=2&&abs(dy)<=1400)b-=23;
            }
            if(a.act==A_DASH){
                if(idle&&gr(q)&&!q.dcd&&single)b-=10;
                if(single&&idle&&superDanger)b-=q.skill==K_BLINK?55:21;
                if(single&&idle&&q.skill==K_CHAIN&&q.en>c.en_bar-80)b-=14;
                if(a.mx==-d&&back<400)b-=10;
            }else if(a.act==A_HEAVY||a.act==A_LIGHT){
                if(duelGround){
                    if(a.act==A_HEAVY)b-=a.my>0?39:62;
                    if(dx>=1600&&!q.vx)b-=24;
                    if(counterReady)b-=12;
                    if(superDanger)b-=15;
                }
                if(single&&idle&&gr(p)&&!gr(q)){
                    if(a.act==A_HEAVY&&!a.my)b-=63;
                    if(!q.jumps&&a.act==A_HEAVY)b-=27;
                    if(q.vy>100&&dy>1200)b-=30;
                    if(a.act==A_LIGHT&&dy>1000)b-=14;
                }
                if(q.st==S_AIRHIT&&q.kd&&v.st==S_DOWN)b-=40;
            }else if(a.act==A_SUPER){
                if(p.skill==K_BLINK||p.skill==K_CHAIN||p.skill==K_RUSH){
                    bool canDodge=(gr(q)&&q.dcd<=16)||superDanger||blinkReady||counterReady;
                    if(single&&canDodge&&(idle||q.st==S_DOWN||q.st==S_GETUP||q.st==S_GSTUN||q.st==S_LAND||q.st==S_BURST))b-=240;
                    if(single&&q.st==S_DASH&&(superDanger||blinkReady||counterReady))b-=240;
                    if(single&&weak&&remain(v)<=c.mv[M_XBLINK+p.skill].s&&canDodge)b-=240;
                    if(single&&!weak&&q.st==S_DASH&&superDanger)b-=95;
                    if(p.skill==K_BLINK&&q.st==S_AIRHIT&&!q.inv&&v.kd&&v.vy>0)b+=11;
                    if(p.skill==K_BLINK&&single&&v.st==S_AIRHIT&&v.kd&&v.vy>=120&&v.inv==0)b+=23;
                    if(p.skill==K_BLINK&&dx>5200&&idle&&single)b-=38;
                }
            }else if(a.act==A_SKILL){
                if(p.skill==K_BLINK&&idle)b-=18;
                if(p.skill==K_CHAIN&&single&&idle&&gr(q)&&q.dcd<=12&&dx>2170)b-=100;
                if(p.skill==K_CHAIN&&solo&&idle&&gr(q)&&!readyToPull(p,q,dx))b-=115;
                if(p.skill==K_CHAIN&&solo&&(idle||q.st==S_DASH)&&q.skill==K_BLINK&&q.en>=c.en_bar-110&&q.scd<=15&&dx>1450)b-=150;
                if(p.skill==K_CHAIN&&solo&&idle&&gr(q)&&dx<1310&&q.vx*signx(p,q)<=0&&q.st!=S_GUARD)b-=76;
                if(p.skill==K_CHAIN&&single&&gr(q)&&q.en>=c.en_bar-125&&cur.xmax()-cur.xmin()<=4600)b-=100;
            }else if(a.act==A_NONE&&a.my==0&&gr(p)){
                if(duelGround&&a.mx==-d&&back>=1000&&dx<3000&&lead>=0)b+=10;
                if(weak&&a.mx==d&&dx>1300)b+=9;
                if(single&&idle&&gr(q)&&a.mx==d&&chase)b+=6;
                if(single&&idle&&a.mx==-d&&back<50)b-=2;
            }
        }
    }
    // 同一轮对所有候选使用同一批敌情。完成整轮才比较，避免靠排列先后占便宜。
    A search(const Obs&o){
        candidates(o);refine(o);
        int ns=n<=2?20:n<=4?14:10;
        int H=13;
        double total=0;
        for(int z=0;z<ns;z++){
            double w=reconstruct(o,z);
            if(w<total*.00055)continue;
            total+=w;
            for(auto&ch:choices){
                reset(roll,cur);Intent a[MAXP];
                for(int j=0;j<n;j++)a[j]=plan[j];
                A b[MAXP];
                for(int i=0;i<H&&!roll.over;i++){
                    for(int j=0;j<n;j++)if(j!=id&&roll.alive(j))b[j]=opponent(roll,j,delay+i,indexFor(z,j),a[j]);
                    b[id]=i==0?ch.a:follow(roll,ch.a,i,z);
                    roll.step(b);
                }
                double v=value(roll,ch,z);
                ch.sum+=w*v;
                ch.bad+=w*min(0.,v);
                if(w>.35)ch.low=min(ch.low,v);
            }
            if(z>=1&&ms()>2.75)break;
        }
        int best=0;double hi=-1e12;
        for(int j=0;j<(int)choices.size();j++){
            auto&ch=choices[j];
            double val=(ch.sum+.14*ch.bad)/max(1.e-100,total)+ch.bias+.037*min(0.,ch.low);
            if(val>hi)hi=val,best=j;
        }
        return choices[best].a;
    }


    // Against a guaranteed launch, find a jump and air-heavy followup by testing the real boxes.
    bool juggle(const Obs&o,A&answer){
        auto&p=o.me();auto&q=o.p[foe];
        if(q.st!=S_AIRHIT||!q.kd||q.inv||dist(p,q)>8800)return false;
        if(nfoe>1&&closeCount>=2)return false;
        if(nmate)for(int j=0;j<n;j++)if(j!=id&&ally[j]&&o.alive(j)&&dist(p,o.p[j])<3200)return false;
        reconstruct(o,0);
        auto&v=cur.p[foe];
        if(v.st!=S_AIRHIT||v.inv||v.vy<-460||!v.kd)return false;
        int d=signx(p,v);
        if(gr(p))return false;
        int dirGoal=dir(v.x+v.vx*9-p.x);
        int best=-10000;A ans;
        for(int mx:{dirGoal,0,-dirGoal}){
            for(int jump:{0,1}){
                if(jump&&(p.jumps||p.jt<c.jump2_gap))continue;
                reset(roll,cur);
                A a[MAXP];
                for(int i=0;i<18;i++){
                    if(i==5&&ms()>2.0)return false;
                    auto&m=roll.p[id];auto&f=roll.p[foe];
                    if(!freep(m)||gr(m)||f.st!=S_AIRHIT||f.inv)break;
                    if(gap_x(m,f)<3900&&abs(m.y-f.y)<5100){
                        
                        reset(trial,roll);
                        int face=dir(f.x+f.vx*8-m.x-m.vx*8);
                        a[id]=act(A_HEAVY,face);
                        for(int k=0;k<10&&!trial.over;k++){
                            trial.step(a);a[id]={};
                            if(trial.p[id].hit==1&&trial.p[foe].hp<f.hp){
                                int sc=120-i*3-k;
                                if(sc>best){best=sc;ans=i==0?act(A_HEAVY,face):walk(mx,jump);}
                                break;
                            }
                            if(trial.p[id].st!=S_AIRH)break;
                        }
                    }
                    if(best>=120-i*3-8)break;
                    a[id]=walk(i<4?mx:int(isign(f.x+f.vx*6-m.x-m.vx*5)),(i==0?jump:!m.jumps&&m.vy<45&&f.y>m.y+1450&&f.vy>-260));
                    roll.step(a);
                }
            }
        }
        if(best>0){answer=ans;return true;}
        return false;
    }

    double ms()const{return chrono::duration<double,milli>(Clock::now()-started).count();}
    int leftToHit(const P&p)const{
        if(!is_attack(p.st))return 100;
        return c.mv[attack_move(p.st)].s+1-p.f;
    }
    // A punish is forced only if no further button or cancel can change the target's motion.
    bool lockedRecovery(const Game&g,const P&q)const{
        if(g.invul(q)||g.can_cancel(q)||!q.len||!gr(q)||q.hit)return false;
        if(is_attack(q.st)){
            auto&m=c.mv[attack_move(q.st)];
            return q.f>m.s+m.a;
        }
        if(q.st==S_SUPER||q.st==S_SKILL){
            if(q.skill==K_COUNTER)return !g.stance(q)&&q.sub>=1;
            if(q.skill==K_BLINK)return q.f>c.mv[q.st==S_SKILL?M_BLINK:M_XBLINK].s+1;
            if(q.sub==2)return true;
            return false;
        }
        return q.st==S_LAND||q.st==S_BREAK||q.st==S_THROW&&q.f>c.mv[M_THROW].s+1||q.st==S_PULLED&&q.sub==1;
    }
    bool activeThreat(const P&q)const{
        if(q.st==S_SUPER&&q.sub<2)return true;
        if(q.st==S_SKILL&&(q.skill==K_CHAIN||q.skill==K_WAVE||q.skill==K_RUSH)&&q.sub<=1)return true;
        if(is_attack(q.st)&&q.f<=c.mv[attack_move(q.st)].s+c.mv[attack_move(q.st)].a&&!q.hit)return true;
        return false;
    }
    bool otherDanger(int j,int range)const{
        for(int k=0;k<n;k++)if(k!=j&&k!=id&&cur.alive(k)&&dist(cur.p[id],cur.p[k])<range&&!cur.invul(cur.p[k]))return true;
        return false;
    }
    bool canSuper(const P&p)const{return p.en>=3*c.en_bar&&(gr(p)||cur.skill_air_ok(p.skill,true));}
    bool canSkill(const P&p)const{return p.en>=c.en_bar&&p.scd==0&&(gr(p)||cur.skill_air_ok(p.skill,false));}
    bool punish(const Obs&o,A &out){
        auto&p=cur.p[id];int j=cur.nearest(id);
        if(j<0)return false;
        auto&q=cur.p[j];auto&old=o.p[j];
        int x=gap_x(p,q),y=q.y-p.y,d=signx(p,q),r=remain(q);
        auto put=[&](A a){out=a;return true;};
        bool alone=solo||!otherDanger(j,4700);
        if(old.st==S_SUPER&&q.st==S_SUPER&&old.tg==id&&q.skill!=K_COUNTER&&q.sub!=3){
            int left=c.mv[M_XBLINK+q.skill].s+1-q.f;
            if(left>=0&&left<=4&&x<5800&&canSuper(p)&&p.skill==K_BLINK)return put(act(A_SUPER,d));
            if(q.skill==K_BLINK&&left>=0&&left<=3&&x<=c.mv[M_XBLINK].rng){
                if(gr(p)&&!p.dcd)return put(act(A_DASH,d,x>1600?d:-d));
                if(canSkill(p)&&p.skill==K_BLINK)return put(act(A_SKILL,d));
                if(canSuper(p)&&p.skill!=K_COUNTER)return put(act(A_SUPER,d));
            }
        }
        if(!alone)return false;
        if(old.st==S_SKILL&&q.st==S_SKILL&&q.skill==K_BLINK&&q.f>=c.mv[M_BLINK].s+2&&r>=5&&
           gr(p)&&gr(q)&&x<=1300&&abs(y)<1200)return put(act(A_LIGHT,d));
        if(gr(p)&&q.st==S_SKILL&&q.skill==K_RUSH&&q.face==-d&&!q.hit&&q.sub<=1&&abs(y)<1350&&old.st==S_SKILL){
            int dt=max<i64>(0,c.mv[M_RUSH].s+1-q.f);
            int travel=(x-c.mv[M_RUSH].x1-c.half_w-1)/c.mv[M_RUSH].v;
            int eta=dt+max(0,travel);
            if(eta<=3&&eta>=0){
                if(canSuper(p)&&p.skill==K_BLINK&&x<5000&&cur.xmax()-cur.xmin()<6600)return put(act(A_SUPER,d));
                if(canSuper(p)&&p.skill==K_CHAIN&&x>=1900&&x<6800)return put(act(A_SUPER,d));
                if(!p.dcd&&x<=3600)return put(act(A_DASH,d,d));
                if(canSkill(p)&&p.skill==K_BLINK)return put(act(A_SKILL,d));
                return put(act(A_GUARD,d));
            }
        }
        if(solo&&p.skill==K_BLINK&&canSuper(p)&&x<=c.mv[M_XBLINK].rng-250&&!cur.invul(q)&&
            r>c.mv[M_XBLINK].s&&!cur.can_cancel(q)&&!cur.stance(q)&&!burstable(q,c)&&!freep(old)&&
            (lockedRecovery(cur,q)||q.st==S_THROW||q.st==S_SKILL&&q.skill!=K_BLINK&&q.skill!=K_COUNTER&&q.skill!=K_RUSH||
              is_attack(q.st)&&gr(q)&&!q.hit||q.st==S_SUPER&&q.sub==2))return put(act(A_SUPER,d));
        if(!gr(p))return false;
        if(solo&&q.st==S_SKILL&&q.skill==K_CHAIN&&q.sub!=3&&q.f<=16&&gr(q)&&q.face==-d&&x>=800&&abs(y)<1200){
            bool incoming=false;
            for(int u=0;u<cur.no;u++){
                auto&w=cur.o[u];if(w.kind==O_CHAIN&&w.owner==j&&!w.arg&&(w.x-p.x)*d>=-480)incoming=true;
            }
            if(incoming&&x<=5350){
                if(canSuper(p)&&(p.skill==K_CHAIN&&x>950||p.skill==K_BLINK))return put(act(A_SUPER,d));
                if(canSkill(p)&&p.skill==K_BLINK)return put(act(A_SKILL,d));
                if(p.dcd==0)return put(act(A_DASH,d,d));
            }
        }
        if(solo&&p.skill==K_CHAIN&&canSuper(p)&&gr(q)&&!freep(old)&&abs(y)<1210&&x>=960&&
           !cur.invul(q)&&!burstable(q,c)&&!cur.can_cancel(q)&&cur.stance(q)!=2&&
           (lockedRecovery(cur,q)||q.st==S_THROW||is_attack(q.st)&&!q.hit||q.st==S_SKILL&&q.skill==K_CHAIN&&q.sub!=3)){
            auto&a=c.mv[M_XCHAIN];int span=c.half_w+300;
            for(int u=0;u<min<i64>(r-a.s,a.a);u++){
                int tip=a.x0+a.v*(u+1);
                if(abs(tip-x)<=span&&tip<a.rng+a.v)return put(act(A_SUPER,d));
            }
        }
        if(q.st==S_SKILL&&q.skill==K_COUNTER&&q.sub==1&&cur.stance(q)&&abs(y)<=300&&gr(q)&&q.tprot<5){
            int l=c.mv[M_COUNTER].s+c.mv[M_COUNTER].a-q.f+1;
            if(l>=5){
                if(x<=c.mv[M_THROW].x1)return put(act(A_THROW,d,d));
                if(x<=c.mv[M_THROW].x1+c.walk_v*(l-5))return put(walk(d));
            }
        }
        if(lockedRecovery(cur,q)&&!freep(old)&&r>=5&&abs(y)<1300){
            bool escape=burstable(q,c);
            if(x<=c.mv[M_UPPER].x1+c.half_w&&r>c.mv[M_UPPER].s&&!escape&&
                (q.en>=c.en_bar-100||x>c.mv[M_L1].x1+c.half_w)&&q.hp>c.mv[M_L1].dmg)
                return put(act(A_HEAVY,d,0,1));
            if(x<=c.mv[M_L1].x1+c.half_w)return put(act(A_LIGHT,d));
            if(x<=c.mv[M_L1].x1+c.half_w+c.walk_v*(r-c.mv[M_L1].s-1))return put(walk(d));
            if(canSkill(p)&&p.skill==K_CHAIN&&r>=c.mv[M_CHAIN].s+1&&x<2090+(r-7)*c.mv[M_CHAIN].v&&
              (q.en<c.en_bar-110||cur.xmax()-cur.xmin()>4500||q.hp<=60))return put(act(A_SKILL,d));
            if(canSkill(p)&&p.skill==K_BLINK&&r>=17&&x+abs(y)<6700)return put(act(A_SKILL,d));
        }
        if((old.st==S_DOWN||old.st==S_GETUP)&&gr(q)&&abs(y)<1200&&p.dcd<18&&q.en<c.en_max-80){
            if(r<=5&&r>=4&&x<=c.mv[M_L1].x1+c.half_w&&(q.en<c.en_bar-100||x>1100||p.en>c.en_bar))return put(act(A_LIGHT,d));
            if(r>5&&x>1250&&x<2800+(r-4)*c.walk_v)return put(walk(d));
            if(r>5&&x>=850&&x<=1250)return put(act(0,d));
        }
        if(solo&&p.skill==K_BLINK&&canSkill(p)&&q.st==S_SKILL&&
            (q.skill==K_CHAIN||q.skill==K_WAVE||q.skill==K_RUSH)&&q.face==-d&&
            q.f<=c.mv[M_BLINK+q.skill].s+4&&x<6000&&abs(y)<1150&&gr(q)&&q.skill!=K_RUSH)
            return put(act(A_SKILL,d));
        return false;
    }
    // A very safe throw-range gap. A retreat at full walking speed outruns most ground starters.
    int backFor=-1,lastJab=-1;
    bool obstacle()const{
        for(int k=0;k<cur.no;k++){
            auto&w=cur.o[k];if(w.owner==id)continue;
            if(w.kind==O_BOOM||w.kind==O_ERUPT)continue;
            if(w.kind==O_MINE&&abs(w.x-cur.p[id].x)>2200)continue;
            return true;
        }
        return false;
    }
    // A parry is useful only if the opponent can't save it with a cancel or burst.
    bool readyToPull(const P&p,const P&q,int x)const{
        if(!solo||q.hp<=c.mv[M_CHAIN].dmg||c.steps-t<=19)return true;
        if(x<935)return false;
        if(q.en<c.en_bar-118)return true;
        if(cur.xmax()-cur.xmin()<3900)return false;
        int d=signx(p,q);
        if((d>0?cur.xmax()-q.x:q.x-cur.xmin())<400&&q.dcd<=7&&q.f>13&&q.st==S_IDLE)return false;
        if(q.skill==K_BLINK&&q.scd<=10&&q.dcd<=7&&q.en>=c.en_bar-65)return false;
        return true;
    }
    bool fullEnergyNear(const P&p)const{return p.en>=c.en_max-(c.delay+2)*c.en_tick;}
    bool control(const Obs&o,A&out){
        if(!solo)return false;
        auto&p=o.me();auto&q=o.p[foe];auto&v=cur.p[foe];
        if(!gr(p)||obstacle()||!gr(v)||abs(p.y-v.y)>1180)return false;
        int x=gap_x(p,q),d=signx(p,q),nx=gap_x(p,v),nd=signx(p,v);
        int back=d>0?p.x-cur.xmin():cur.xmax()-p.x,wall=d>0?cur.xmax()-q.x:q.x-cur.xmin();
        int remainTime=c.steps-t;
        auto send=[&](A a){out=a;return true;};
        if(p.tprot>=c.tprot_t-3&&x<=1550&&gr(q)&&freep(q)&&!q.inv&&q.f>=3&&q.st!=S_GUARD&&
           q.skill!=K_CHAIN&&!fullEnergyNear(q))return send(act(A_GUARD,d));
        if(t>0&&hist[(t-1)%R].me().st==S_GSTUN){
            if(is_attack(v.st)&&!v.hit&&leftToHit(v)<=1&&v.f<=c.mv[attack_move(v.st)].s+c.mv[attack_move(v.st)].a&&v.face==-nd){
                if(canSuper(p)&&p.skill==K_BLINK)return send(act(A_SUPER,nd));
                if(canSuper(p)&&p.skill==K_CHAIN&&nx>=955&&nx<=2110)return send(act(A_SUPER,nd));
                if(!p.dcd&&nx<1400)return send(act(A_DASH,nd,nd));
                return send(act(A_GUARD,nd));
            }
            if(v.hit&&is_attack(v.st)&&remain(v)>=5&&nx<=1290){
                if(v.en<c.en_bar-80||v.scd>8||v.skill!=K_BLINK&&v.skill!=K_COUNTER)return send(act(A_LIGHT,nd));
            }
        }
        if(p.inv&&nx<=1450&&(v.st==S_SKILL&&v.skill==K_CHAIN||is_attack(v.st)||v.st==S_THROW)&&remain(v)>=7&&
           !cur.invul(v)&&!cur.can_cancel(v))return send(act(A_HEAVY,nd,0,1));
        if(q.st==S_DASH&&v.st==S_DASH&&q.f<=3&&p.skill==K_CHAIN&&canSuper(p)&&q.en<c.en_max-110&&
            !(q.skill==K_BLINK&&q.scd<=16&&q.en>=c.en_bar-100)&&q.skill!=K_COUNTER){
            int fx=iclamp(v.x+v.aux*c.dash_v*remain(v),cur.xmin(),cur.xmax());
            int dx=abs(fx-p.x);
            if(dx>=1900&&dx<6200&&abs(p.y-q.y)<950)return send(act(A_SUPER,dir(fx-p.x)));
        }
        if(!freep(q)||p.inv||q.inv||!gr(q))return false;
        if(p.skill==K_CHAIN&&canSuper(p)&&q.dcd>=19&&q.en<c.en_max-120&&
            (q.skill!=K_BLINK&&q.skill!=K_COUNTER||q.en<c.en_bar-100||q.scd>12)&&
            nx>2370&&nx<5300&&nd==d&&!q.jumps&&(q.vx*d>0||q.vx==0&&x>2700))return send(act(A_SUPER,d));
        // Don't telegraph standing guard for eight frames. The opponent is choosing a throw now.
        int blocks=0,run=0;
        for(int k=0;k<min(9,t);k++){
            auto&z=hist[(t-k)%R];
            blocks+=z.me().st==S_GUARD;
            run+=z.p[foe].st==S_GUARD;
        }
        if(x<=1310&&q.st==S_IDLE&&p.tprot<=3&&blocks>=4&&
           (q.vx*d<=0||back<420)&&nx<1350&&d==nd)return send(act(A_LIGHT,d));
        if(x<=1050&&q.st==S_GUARD&&run>=4&&q.tprot<5&&abs(q.y-p.y)<=300&&lead<=40)return send(act(A_THROW,d,d));
        if(q.st==S_IDLE&&x>1720&&x<2400&&wall<=60&&q.dcd==0&&q.f>=9&&p.skill==K_CHAIN&&
           q.en>=c.en_bar-120&&back>=2000&&remainTime>200){
            if(x<2000)return send(walk(-d));
            if(x>2230)return send(walk(d));
            return send(act(0,d));
        }
        // At the bell, a burst cannot return damage after time expires.
        if(lead<=0&&remainTime<=17&&x<3700){
            if(p.skill==K_CHAIN&&canSkill(p)&&x>=910&&x<=2130&&remainTime>=7&&remainTime<=12)return send(act(A_SKILL,d));
            if(x<=1060&&q.st==S_GUARD&&run>=2&&q.tprot<5&&remainTime>=5)return send(act(A_THROW,d,d));
            if(x<=1300&&remainTime>=5&&remainTime<=9)return send(act(A_LIGHT,d));
            if(x>(p.skill==K_CHAIN&&canSkill(p)?1860:1120))return send(walk(d));
        }
        if(lead>0&&remainTime<=15&&x>=1410&&back>=230)return send(walk(-d));
        return false;
    }
    bool footwork(const Obs&o,A&out){
        auto&p=o.me();auto&q=o.p[foe];auto&v=cur.p[foe];
        if(!solo||!gr(p)||!gr(q)||p.inv||q.inv||obstacle()||abs(q.y-p.y)>1100)return false;
        int x=gap_x(p,q),y=q.y-p.y,d=signx(p,q);
        int back=d>0?p.x-cur.xmin():cur.xmax()-p.x;
        int front=d<0?p.x-cur.xmin():cur.xmax()-p.x;
        int wall=d>0?cur.xmax()-q.x:q.x-cur.xmin();
        if(p.plat>=0){
            auto&b=gi->M().plats[p.plat];
            back=min<i64>(back,d>0?p.x-b.x0:b.x1-p.x);
            front=min<i64>(front,d<0?p.x-b.x0:b.x1-p.x);
        }
        int now=(v.x-p.x)*d;
        int remainTime=c.steps-t;
        bool full=q.en>c.en_max-100;
        bool danger=q.skill==K_CHAIN&&q.en>=c.en_bar-60&&q.scd<=delay;
        bool chain=p.skill==K_CHAIN&&canSkill(p);
        auto go=[&](A a){out=a;return true;};
        auto move=[&](int m){
            if(m<0&&back<c.walk_v&&p.plat>=0)m=0;
            if(m>0&&front<c.walk_v&&p.plat>=0)m=0;
            return go(act(0,m?d*m:d,m*d));
        };
        auto hold=[&](){return go(act(A_GUARD,d));};
        if(!freep(q)||!freep(v)){
            // Once a dash can be seen, its direction and landing point are certain.
            if(q.st==S_DASH&&q.f<=3&&gr(v)&&abs(v.y-p.y)<1300){
                int finalx=iclamp(v.x+v.aux*c.dash_v*remain(v),cur.xmin(),cur.xmax());
                int nd=dir(finalx-p.x),nx=abs(int(p.x)-finalx);
                if(canSuper(p)&&p.skill==K_BLINK&&nx<4200&&!full&&
                   !(q.skill==K_BLINK&&q.en>=c.en_bar-100&&q.scd<=16)&&
                   !(q.skill==K_COUNTER&&q.en>=c.en_bar-100&&q.scd<=16))
                    return go(act(A_SUPER,nd));
                if(chain&&nx>=1510&&nx<3700&&cur.xmax()-cur.xmin()>4500&&!(q.en>=c.en_bar-80&&q.skill==K_BLINK&&q.scd<=16)&&!full)return go(act(A_SKILL,nd));
                if(nx<1190&&remain(v)>0&&!(q.skill==K_COUNTER&&q.en>c.en_bar-60))return go(act(A_LIGHT,nd));
                if(nx>1600&&nd==d)return move(nx>3000?1:-1);
            }
            if(q.st==S_BURST&&v.inv&&gr(v)){
                if(x>1650&&back>=480)return move(-1);
                if(x<=2000)return hold();
            }
            if(v.st==S_GETUP||v.st==S_DOWN){
                int r=remain(v),dx=gap_x(p,v);
                if(r<=4&&dx>1300&&dx<1950&&back>660)return move(-1);
                if(r>5){
                    if(dx<=1250)return move(0);
                    if(dx<=1700+r*c.walk_v)return move(1);
                }
            }
            if((is_attack(q.st)||q.st==S_THROW)&&!v.hit&&gr(v)&&!activeThreat(v)&&abs(y)<1000){
                int l=remain(v);
                if(l>=5&&x>1500&&chain&&x<1700+(l-7)*c.mv[M_CHAIN].v&&l>=7)return go(act(A_SKILL,d));
                if(l<=12&&x>1450&&x<3700){
                    if(l>=7&&x>1900)return move(1);
                    return move(back>500&&x<2400?-1:0);
                }
                if(l<5&&x<=1430)return x<1180&&q.en<c.en_bar-120?go(act(A_LIGHT,d)):move(-1);
            }
            return false;
        }
        int conf=min<i64>(q.f,80);
        bool stationary=!q.vx;
        int still=0;
        for(int u=1;u<=min(t,10);u++){
            auto&h=hist[(t-u)%R].p[foe];
            if(h.x!=q.x||!freep(h))break;
            ++still;
        }
        if(lead<=0&&remainTime<=11&&x<3000){
            if(chain&&x>=850&&remainTime>=7)return go(act(A_SKILL,d));
            if(x<=1300&&remainTime>=5)return go(act(A_LIGHT,d));
            return move(1);
        }
        bool jabDanger=x<=c.mv[M_L1].x1+c.half_w+(delay-c.mv[M_L1].s)*c.walk_v;
        bool close=x<=1250;
        bool canGrab=!p.tprot&&x<=1500;
        bool atEdge=back<230;
        bool desperation=(pressure>=3&&lead<0)||(lead<=0&&remainTime<40);
        bool mobile=q.vx*d<0;
        int guardTime=0;
        for(int z=0;z<min(9,t);z++)if(hist[(t-z)%R].me().st==S_GUARD)guardTime++;
        if(x<=1480&&!p.tprot&&conf>=3&&q.st==S_IDLE&&
            (guardTime>=3||still>=3&&back<600||x<1120&&back<500&&q.vx*d<=0)){
            if(now>0&&now<=1290&&x<=1350)return go(act(A_LIGHT,d));
            if(x<=1220&&back<850)return go(act(A_LIGHT,d));
        }
        if(x<=980&&!p.tprot&&guardTime&&q.st==S_GUARD&&q.f<=5&&q.tprot==0&&still>=2)
            return go(act(A_THROW,d,d));
        if(x<=1280&&stationary&&conf>=5&&q.tprot<=3&&q.st==S_GUARD&&lead<50){
            if(x<=1060&&abs(y)<=300)return go(act(A_THROW,d,d));
            return move(1);
        }
        if(p.tprot>=2&&x<1480&&q.st==S_IDLE&&conf>=4&&guardTime<4&&lead>=0)return hold();
        if(q.st==S_GUARD&&conf>=7&&q.tprot<=4&&lead<=0){
            if(x<=1050&&abs(y)<300&&still>4)return go(act(A_THROW,d,d));
            if(x<=2000&&chain&&x>=1180&&readyToPull(p,q,x)&&cur.xmax()-cur.xmin()>4500)return go(act(A_SKILL,d));
            if(x<2750)return move(1);
        }
        // Quick chain: the first tip covers the opponent before its owner becomes observable.
        if(chain&&readyToPull(p,q,x)&&x>=900&&x<=2130&&still>=4&&conf>=6&&(lead<=20||q.en<c.en_bar-80||atEdge)&&
          (p.en<c.en_max-200||lead<0||q.en<c.en_bar-95||conf>55)&&
          (cur.xmax()-cur.xmin()>4500||q.en<c.en_bar-95||remainTime<23)){
            if(x>=1360||q.st==S_GUARD||wall<220||!q.dcd&&full||p.inv)return go(act(A_SKILL,d));
        }
        if(chain&&x>=1620&&x<4650&&cur.xmax()-cur.xmin()>4500&&q.dcd>=16&&conf>=3&&!full&&q.skill!=K_BLINK){
            if(stationary||q.vx*d>0||now>=1980)return go(act(A_SKILL,d));
        }
        if(canSuper(p)&&p.skill==K_BLINK&&q.dcd>=17&&x<=4250&&!full&&
           !(q.skill==K_BLINK&&q.en>=c.en_bar-100&&q.scd<=16)&&
           !(q.skill==K_COUNTER&&q.en>=c.en_bar-100&&q.scd<=16))return go(act(A_SUPER,d));
        if(lead<0&&q.st==S_IDLE&&still>=6&&x<1290&&conf>12){
            if(x<=1075&&q.tprot<=4&&abs(y)<300&&(habits[foe].hold>10||t%4==0))return go(act(A_THROW,d,d));
            return go(act(A_LIGHT,d));
        }
        if(jabDanger){
            // If we have recently walked out, the jab could not have hit in the observation gap.
            auto&prev=hist[max(0,t-3)%R].me();
            if((prev.x-p.x)*d>=540&&back>=350&&x>=1310)return move(-1);
            if(!canGrab&&x<=1510&&back<=500)return hold();
            if(q.st==S_IDLE&&x<1120&&conf>=5&&still>2&&canGrab&&q.tprot<=4){
                if(q.en>=c.en_bar-100&&p.en>=c.en_bar&&p.dcd==0&&q.dcd>5&&t%3==0)return go(act(A_DASH,d,d));
                return go(act(A_LIGHT,d));
            }
            if(!atEdge&&back>=650&&x>1500)return move(-1);
            if(x<1270&&mobile&&q.f>=3&&back<600&&!full&&now>0&&q.tprot<=6&&p.tprot<=2&&p.dcd==0&&
                q.dcd==0&&habits[foe].jab+habits[foe].up>3)return go(act(A_DASH,d,d));
            return false;
        }
        if(x<2000&&now<950&&back<550)return false;
        // Extend, then retract before their delayed picture catches up.
        int desired=(danger?3100:full?2600:2100);
        if(lead>0)desired+=min(2400,1100+lead*6);
        if(lead<0)desired-=450;
        if(chain&&lead<=0&&!mobile)desired=1720;
        if(desperation)desired=1000;
        if(x<=2300&&stationary&&still>=4&&conf>=7&&chain&&lead<=0&&x>=2110)return move(1);
        if(x>=2450&&stationary&&conf>=15&&lead<=0&&chain&&x<4000&&still>=6)return move(1);
        if(x<=2380&&mobile&&back>430)backFor=t+4;
        if(t<backFor&&back>=230&&x<3350)return move(-1);
        if(q.f>=10&&still>=4&&x<=3150&&lead<=0){
            int z=(t+int(gi->M().sx[id]/19))%42;
            if(z<13)desired=desperation?750:1150;
            if(z>=13&&z<21)desired=2900;
        }
        if(q.skill==K_BLINK&&q.en>=c.en_bar-95&&q.scd<=12&&x>=1770&&x<=3100&&q.dcd>0&&q.f>4&&lead>=0&&back>=420)
            return move(-1);
        if(x<2160&&atEdge){
            if(guardTime>=3&&x>1570&&lead<=0&&!danger)return move(1);
            if(still>=7&&lead<=0&&q.st==S_IDLE)return move(1);
            if(danger&&p.dcd==0&&p.en<c.en_bar&&wall>2600)return go(act(A_DASH,d,d));
            return hold();
        }
        if(x<=2600&&mobile&&back<400&&p.dcd==0&&!full&&wall>3300&&t<c.shrink_end-60)
            return go(act(A_DASH,d,d));
        if(lead<=0&&x>3000&&mobile&&now<1850)return move(0);
        int r=mobile?min(x,max(x-800,now)):x;
        return move(r>desired+90?1:r<desired-90?-1:0);
    }
    // Attackers are visible on their eighth animation frame on default settings.
    // Find the frame the projectile/lock meets our current position. Reserve dash for that frame.
    bool emergency(const Obs&o,A&out){
        auto&p=o.me();int target=cur.nearest(id);
        if(p.inv>=4)return false;
        auto go=[&](A a){out=a;return true;};
        for(int j=0;j<n;j++)if(j!=id&&cur.alive(j)){
            auto&v=cur.p[j];int x=gap_x(p,v),y=p.y-v.y,d=signx(p,v);
            if(v.st!=S_SUPER||v.sub>=2||v.skill==K_COUNTER)continue;
            auto&m=c.mv[M_XBLINK+v.skill];int eta=m.s+1-v.f;
            if(v.skill==K_BLINK){
                if(v.tg!=id||eta<0||x>m.rng+300)continue;
                if(eta<p.inv)continue;
                if(eta>3)continue;
                if(canSuper(p)&&p.skill==K_BLINK&&target==j&&x<m.rng-100)return go(act(A_SUPER,d));
                if(canSuper(p)&&p.skill==K_CHAIN&&x>=1000&&x<=7800&&abs(y)<=1200&&gr(v)&&gr(p)&&!ally[j])
                    return go(act(A_SUPER,d));
                if(gr(p)&&!p.dcd){
                    int r=d;
                    if(x<1470&&((d==1&&p.x-cur.xmin()<1100)||(d==-1&&cur.xmax()-p.x<1100)))r=-d;
                    return go(act(A_DASH,d,r));
                }
                if(p.skill==K_BLINK&&canSkill(p))return go(act(A_SKILL,d));
                if(canSuper(p))return go(act(A_SUPER,d));
                continue;
            }
            if(v.face!=-d&&x>300)continue;
            if(v.skill==K_RUSH&&v.tg!=id)continue;
            if(v.skill==K_WAVE&&(y>m.y1+200||y+c.body_h<m.y0-200))continue;
            if(v.skill==K_MINE&&(y>m.y1+200||y<-400))continue;
            if(v.skill==K_RUSH&&abs(y)>1800||v.skill==K_CHAIN&&(y>1710||y<-1310))continue;
            if(v.skill==K_CHAIN){
                if(x<880&&gr(p)&&gr(v))return go(walk(d));
                eta+=max<i64>(0,(x-m.x0-c.half_w-301)/m.v);
            }
            if(v.skill==K_RUSH)eta+=max<i64>(0,(x-m.x1-c.half_w+m.v-1)/m.v);
            if(v.skill==K_MINE)eta+=max<i64>(0,(x-m.x0+m.rng/2)/m.rng)*m.gap;
            if(eta>3||eta<0||eta<p.inv)continue;
            if(canSuper(p)&&p.skill==K_BLINK&&target==j&&x<5800&&!ally[j]&&v.skill!=K_RUSH)return go(act(A_SUPER,d));
            if(canSuper(p)&&p.skill==K_CHAIN&&x>=1000&&x<7600&&abs(y)<=1150&&gr(p)&&gr(v)&&
                v.skill!=K_RUSH&&!ally[j])return go(act(A_SUPER,d));
            if(v.skill==K_WAVE&&canSkill(p)&&p.skill==K_BLINK&&target==j&&x<6500)return go(act(A_SKILL,d));
            if(gr(p)&&!p.dcd)return go(act(A_DASH,d,d));
            if(canSkill(p)&&p.skill==K_BLINK)return go(act(A_SKILL,d));
            if(canSuper(p))return go(act(A_SUPER,d));
        }
        return false;
    }
    // Stable layers in the final corridor and a graph of reachable platforms on the way there.
    struct Shelf { int x0,x1,y,goal,hop; };
    vector<Shelf> floors;
    int den=0;
    // 平台图给出大致方向。路线的实际可行性由 route 中逐帧的物理判定把关。
    void survey(){
        int hi=gi->M().w/2+c.shrink_min/2-c.half_w,lo=gi->M().w-hi;
        floors.push_back({0,int(gi->M().w),0,0,99});
        for(auto&a:gi->M().plats)floors.push_back({int(a.x0),int(a.x1),int(a.y),0,99});
        int vmax=0;
        for(int k=1;k<(int)floors.size();k++){
            auto&a=floors[k];
            int span=min(a.x1,hi)-max(a.x0,lo);
            if(span<100||a.y<=c.mv[M_UPPER].y1)continue;
            int val=a.y+min(span,1800);
            for(auto&r:floors)if(a.y>r.y&&a.y-r.y<=c.mv[M_UPPER].y1&&r.x1>=lo&&r.x0<=hi)val-=2800;
            if(val>vmax)vmax=val,den=k;
        }
        floors[den].hop=0;
        for(int r=1;r<=10;r++)for(auto&b:floors)if(b.hop==r-1)for(auto&a:floors)if(a.hop>r){
            if(b.y-a.y>5290)continue;
            if(max(b.x0-a.x1,a.x0-b.x1)>7200)continue;
            a.hop=r;
        }
    }
    struct Route{
        int t0=-100,steps=0,go=0,run=0,change=0,again=0;
        int tx=0,ty=0;
        A action(int t)const{return walk(t-t0<run?go:0,t==t0?change:t-t0==again?1:0);}
    } path;
    int refugeSide=0;
    // Prefer a separate landing surface; nearby feet above us are a target for Upper.
    bool pinned(i64 x0,i64 x1)const {return min(x1,cur.xmax())-max(x0,cur.xmin())<4500;}
    double quiet(int x,int y,int dt)const{
        int lo=shrink_lo(c,gi->M().w,t+dt+42)+c.half_w,hi=gi->M().w-lo;
        int nx=iclamp(x,lo,hi);double v=-abs(x-nx)*.0017;
        int nearest=30000;double worst=0;
        for(int j=0;j<n;j++)if(!ally[j]&&cur.alive(j)){
            auto&q=cur.p[j];
            int qx=iclamp(q.x+q.vx*min(6,dt),lo,hi);
            int dy=q.y-y,dx=abs(qx-nx);
            double level=abs(dy)<1550?1.:dy<-1550&&dy>=-3050?.94:dy>=1550&&dy<=3000?.35:.07;
            if(!gr(q)&&dy>0&&dy<5000)level=max(level,.52);
            if(q.st==S_DOWN||q.st==S_THROWN)level*=.75;
            double h=level*(max(0,8700-dx)*.0019+max(0,3150-dx)*.0038);
            if(q.skill==K_BLINK&&q.en>=c.en_max-300&&dx<6800)h+=2.6;
            worst=max(worst,h);
            v-=h*.55;
            nearest=min(nearest,dx+abs(dy));
        }
        v-=worst;
        v+=min(nearest,9800)*.00047;
        if(y==0)v+=den?4.0:11.0;
        if(den){
            auto&b=floors[den];int hop=99;
            int gap=max(0,max(x-b.x1,b.x0-x));
            for(auto&a:floors)if(y==a.y&&x>=a.x0&&x<=a.x1)hop=min(hop,a.hop);
            double desire=0;
            if(hop<10)desire=12-min(hop,5)*9+min(y,b.y)*.0007-gap*.00053;
            if(hop==0)desire+=9;
            int cnt=0;for(int k=0;k<n;k++)if(k!=id&&cur.alive(k)&&gr(cur.p[k])&&cur.p[k].y==b.y)cnt++;
            if(cnt&&y!=cur.p[id].y&&pinned(b.x0,b.x1))desire-=cnt*8;
            if(t<260||t>800)desire*=1.15;
            v+=desire;
        }
        if(y>=6000)v+=1.3;
        if(nx<=lo+450||nx>=hi-450)v-=.4;
        if(y>0){
            bool safe=false;
            for(auto&q:gi->M().plats)if(q.y==y&&q.x0<=nx&&q.x1>=nx)safe=true;
            if(!safe)v-=15;
        }
        return v;
    }
    void route(const P&p,bool flashRisk){
        double best=quiet(p.x,p.y,8);
        path={t,9,0,0,0,0,int(p.x),int(p.y)};
        reset(trial,cur);
        auto run=[&](int dx,int hold,int y,int again){
            auto&m=trial.p[id];m=p;trial.t=t;
            Route r={t,0,dx,hold,y,again,0,0};
            bool air=false;int landingDelay=0;
            for(int i=0;i<56;i++){
                auto a=r.action(t+i);
                trial.input(id,a);trial.script(id);trial.physics(id);trial.tick(id);++trial.t;
                if(!gr(m))air=true;
                if(air&&gr(m)){landingDelay=i;break;}
                if(!air&&i>=hold&&i>=4)break;
            }
            if(!gr(m))return;
            r.steps=int(trial.t)-t;r.tx=m.x;r.ty=m.y;
            double val=quiet(m.x,m.y,r.steps);
            val-=.00035*abs(m.x-p.x)+(air?3.0:0.3);
            if(air&&flashRisk)val-=28;
            if(air)val-=.05*landingDelay;
            if(m.y!=p.y&&refugeSide&&t-refugeSide<65)val-=3;
            if(val>best+.1)best=val,path=r;
        };
        for(int d:{-1,1}){
            for(int k:{6,15,24})run(d,k,0,0);
            if(p.plat>=0)for(int k:{5,20})run(d,k,-1,0);
            if(!flashRisk){for(int k:{6,11,16,25,32})run(d,k,1,0);for(int k:{4,8,13,18,23,31,40})run(d,k,1,16);}
        }
        if(p.plat>=0)run(0,3,-1,0);
        if(!flashRisk){run(0,3,1,0);run(0,3,1,16);}
        if(path.ty!=p.y)refugeSide=t;
        path.steps=min(54,path.steps);
    }
    bool getaway(const Obs&o,A&out){
        if(!ffa||nfoe<2)return false;
        auto&p=o.me();bool danger=false,flashRisk=false;
        int same=0,attackers=0;double near=1e9;
        int j=cur.nearest(id);
        if(j<0)return false;
        for(int k=0;k<n;k++)if(!ally[k]&&cur.alive(k)){
            auto&q=cur.p[k];auto&old=o.p[k];int dx=gap_x(p,q),y=q.y-p.y;
            bool nearby=(dx<3000&&abs(y)<1850)||(dx<2100&&y<3000&&y>-3200);
            if(q.skill==K_BLINK&&q.en>=c.en_max-260&&dx<8000)flashRisk=true;
            if(dx<5600&&abs(y)<1600)same++;
            near=min(near,double(dx+abs(y)));
            if(nearby&&q.st!=S_DOWN&&q.st!=S_THROWN&&q.st!=S_LOCKED)attackers++;
            if(nearby||(!gr(q)&&dx<3000&&y<5800&&y>-3800)||
                old.st==S_SUPER&&q.sub!=2||old.st==S_SKILL&&dx<9800&&abs(y)<3000||
                (q.skill==K_CHAIN||q.skill==K_RUSH)&&dx<3950&&abs(y)<1600&&q.en>=c.en_bar-40&&q.scd<9)danger=true;
        }
        danger|=obstacle();
        auto&q=cur.p[j];auto&old=o.p[j];int x=gap_x(p,q),y=q.y-p.y,d=signx(p,q);
        if(p.skill==K_BLINK&&canSuper(p)&&!keepDistance(o,j)&&(!den||p.y!=floors[den].y||q.hp<205||t>c.steps-110)&&x<6300&&q.hp>0&&old.st!=S_BURST&&!q.inv){
            int l=remain(q);
            bool air=!gr(q)&&q.y>2100&&q.vy>-230;
            bool escape=q.en>=3*c.en_bar-105||q.skill==K_BLINK&&q.en>=c.en_bar-100&&q.scd<=10||
                       q.skill==K_COUNTER&&gr(q)&&q.en>=c.en_bar-100&&q.scd<=10;
            bool sure=(l>10&&!cur.invul(q)&&!cur.can_cancel(q)&&!cur.stance(q)&&
                (lockedRecovery(cur,q)||is_attack(q.st)&&gr(q)||q.st==S_THROW||q.st==S_SKILL&&q.skill!=K_RUSH&&q.skill!=K_COUNTER));
            bool seek=q.hp<=204||q.hp>=p.hp-200||t>c.steps-430;
            bool dodge=!escape&&(q.dcd>10||air)&&!cur.invul(q)&&
                         (freep(q)||q.st==S_JUMPSQ||q.st==S_LAND||q.st==S_DASH);
            if((sure||dodge&&x<4250)&&(seek||attackers)&&
               (q.hp<210||attackers<=1||t>c.steps-150)){
                out=act(A_SUPER,d);return true;
            }
        }
        if(!obstacle()&&gr(p)&&p.plat==-1&&q.y>=c.mv[M_UPPER].y1+120&&gr(q)&&q.st!=S_SUPER&&
           !den&&near>3100&&attackers==0)danger=false;
        if(danger){
            if(!gr(p)&&t<path.t0+path.steps&&path.ty>=p.y-500&&!obstacle()&&
               p.vy>-60&&p.y>q.y+2600&&near>2500&&q.st!=S_SUPER)return out=path.action(t),true;
            path.steps=0;return false;
        }
        if(gr(p)&&t>=path.t0+path.steps)route(p,flashRisk);
        if(t<path.t0+path.steps){
            out=path.action(t);return true;
        }
        if(!gr(p)){
            if(x>4000||abs(y)>3500){out=walk(int(isign(path.tx-p.x-p.vx*3)));return true;}
            return false;
        }
        out=act(0,d);
        return true;
    }
    // 尾声只取还来得及结算的伤害。领先时把判定窗盖进最后几帧无敌。
    bool lastBeat(const Obs&o,A&out){
        int rem=c.steps-t;
        if(rem>24||rem<1)return false;
        auto&p=o.me();int k=cur.nearest(id);if(k<0)return false;
        auto&q=cur.p[k];int d=signx(p,q),x=gap_x(p,q),y=q.y-p.y;
        auto send=[&](A a){out=a;return true;};
        if(solo&&p.skill==K_CHAIN&&gr(p)&&gr(q)&&abs(y)<=1180&&lead<=0&&freep(q)&&freep(o.p[k])&&!q.inv&&!obstacle()){
            int xseen=gap_x(p,o.p[k]);int dseen=signx(p,o.p[k]);
            int st=0;
            for(int i=0;i<min(t,7);i++)if(hist[(t-i)%R].p[k].st==S_GUARD)++st;
            if(d==dseen&&xseen<2750&&rem<=19){
                int aim=canSkill(p)?1900:1010;
                if(x>=2150&&rem>7)return send(walk(d));
                if(x<1090&&st>=4&&rem>=5&&rem<=13&&q.tprot<5&&abs(y)<=300)return send(act(A_THROW,d,d));
                if(x<=1260&&rem>=5&&rem<=16&&lead>=-95)return send(act(A_LIGHT,d));
                if(canSkill(p)&&x>=1050&&x<=2130&&rem<=15&&rem>=7&&lead>=-60&&
                    !(o.p[k].vx*d<0&&x<1530))return send(act(A_SKILL,d));
                if(x>aim&&rem>6)return send(walk(d));
                if(x<1230&&rem>=5&&rem<=15)return send(act(A_LIGHT,d));
                if(x>1460&&rem>15&&canSkill(p))return send(act(0,d));
                if(x>1050&&rem>16)return send(walk(d));
            }
        }
        if(rem<=c.dash_inv&&gr(p)&&!p.dcd&&lead>0)return send(act(A_DASH,d,-d));
        if(rem<=c.mv[M_BLINK].s&&p.skill==K_BLINK&&canSkill(p)&&lead>0)return send(act(A_SKILL,d));
        if(p.skill==K_BLINK&&canSuper(p)){
            if(rem<=c.mv[M_XBLINK].s)return send(act(A_SUPER,d));
            if(rem<=c.mv[M_XBLINK].s+5&&!(q.skill==K_COUNTER&&q.en>=c.en_bar-60&&gr(q))){
                if(x<=c.mv[M_XBLINK].rng&&(!cur.invul(q)||remain(q)<=10)&&(lead<=0||ffa||activeThreat(q)))return send(act(A_SUPER,d));
                if(rem<=11)return send(act(A_SUPER,d));
            }
        }
        if(p.skill==K_CHAIN&&abs(y)<1200&&canSkill(p)&&!cur.invul(q)){
            auto&m=c.mv[M_CHAIN];int w=c.half_w+300,lo=m.x0+m.v-w,hi=m.x0+m.v+w;
            if((lead<=0||ffa&&nfoe>=2)&&q.st!=S_SUPER){
                if(rem>=m.s+1&&rem<=m.s+3&&x>=lo&&x<=hi+(rem-m.s-1)*m.v){
                    if(rem>=m.s+2&&x>hi&&x<=hi+c.walk_v*(rem-m.s-1)&&gr(p))return send(walk(d));
                    return send(act(A_SKILL,d));
                }
                if(rem>m.s+1&&rem<=m.s+7&&x>hi&&gr(p)&&!activeThreat(q))return send(walk(d));
                if(rem==m.s+1&&x<lo&&gr(p)&&x<1100&&gr(q)&&!q.tprot&&q.st==S_GUARD)return send(act(A_THROW,d,d));
            }
        }
        if(rem<=8&&canSuper(p)&&(lead>0||!solo&&nfoe>1))return send(act(A_SUPER,d));
        if(rem>=5&&rem<=6&&p.skill==K_CHAIN&&lead<=0&&gr(p)&&x<=1280&&abs(y)<1300)return send(act(A_LIGHT,d));
        return false;
    }
    bool keepDistance(const Obs&o,int j)const{
        if(!ffa||nfoe<=1||j<0||t>c.steps-110)return false;
        auto&p=o.me();auto&q=cur.p[j];
        if(q.hp<=210||p.hp<160||q.st==S_SUPER&&q.tg==id)return false;
        int near=0,other=0,clean=0,leader=0;
        for(int k=0;k<n;k++)if(k!=id&&cur.alive(k)){
            auto&u=cur.p[k];int d=dist(p,u);
            leader=max<int>(leader,u.hp);
            near+=d<3300;
            other+=k!=j&&dist(q,u)<4100;
            clean+=u.hp<260;
        }
        bool refuge=gr(p)&&(den?p.y==floors[den].y:p.y==0);
        if(clean&&p.hp>260&&near<2)return true;
        if(!near&&p.hp>=leader-90)return true;
        if(refuge&&abs(p.y-q.y)>1650&&p.hp>=leader-160)return true;
        if(other>=1&&near<2&&p.hp>=leader-120)return true;
        if(near<2&&p.hp>=leader-60&&q.hp>370&&t<c.steps-430)return true;
        return false;
    }
    bool scrum(const Obs&o,A&out){
        if(!ffa||nfoe<2)return false;
        auto&p=o.me();int j=cur.nearest(id);if(j<0)return false;
        auto&q=cur.p[j];int dx=gap_x(p,q),dy=q.y-p.y,d=signx(p,q);
        auto send=[&](A a){out=a;return true;};
        bool safePlace=gr(p)&&(den?p.y==floors[den].y:p.y==0);
        bool danger=false,blink=false;int local=0;
        int top=0,victim=-1,groundThreat=0;
        for(int k=0;k<n;k++)if(k!=id&&cur.alive(k)){
            auto&r=cur.p[k];int x=gap_x(p,r),y=r.y-p.y;
            top=max<i64>(top,r.hp);
            if(abs(y)<1600&&x<3300&&!cur.invul(r))groundThreat++;
            if(x<3100&&abs(y)<2650&&!cur.invul(r))local++;
            if((r.st==S_SUPER||r.st==S_SKILL)&&r.sub!=2)danger=true;
            if(activeThreat(r)&&abs(y)<2100&&x<2300)danger=true;
            if(r.skill==K_BLINK&&r.en>=c.en_max-90&&x<7200)blink=true;
            if(r.hp<220&&!cur.invul(r)&&x<=6400&&(victim<0||r.hp<cur.p[victim].hp))victim=k;
        }
        if(p.skill==K_BLINK&&canSuper(p)&&!keepDistance(o,j)&&dx<6150&&!q.inv&&(!cur.invul(q)||q.st==S_DASH)&&!cur.stance(q)){
            bool air=!gr(q)&&q.y>1800&&q.vy>=-200;
            bool escape=q.en>=c.en_max-105||q.skill==K_BLINK&&q.en>=c.en_bar-110&&q.scd<=15||
                q.skill==K_COUNTER&&gr(q)&&q.en>=c.en_bar-100&&q.scd<=15;
            bool lock=(q.st==S_SUPER&&q.sub!=3&&q.skill!=K_COUNTER&&q.skill!=K_RUSH&&remain(q)>10||
                q.st==S_AIRHIT&&q.kd&&q.vy>130&&!q.inv||lockedRecovery(cur,q)&&remain(q)>10||
                q.st==S_THROW&&remain(q)>10||q.st==S_SKILL&&q.skill!=K_COUNTER&&q.skill!=K_RUSH&&remain(q)>10);
            bool good=(q.hp<=206||p.hp<top-65||t>c.steps-160||local>1);
            if(q.hp<=206&&dx<=5300&&(lock||!escape&&(air||q.dcd>9||q.st==S_DASH)))return send(act(A_SUPER,d));
            if(lock&&dx<=5500&&(good||!safePlace||local>0))return send(act(A_SUPER,d));
        }
        if(!danger&&gr(p)&&!obstacle()){
            if(!den&&p.y==0&&groundThreat==0){
                int best=0,bx=0;
                for(int k=0;k<n;k++)if(k!=id&&cur.alive(k)){
                    auto&v=cur.p[k];int x=gap_x(p,v),y=v.y-p.y;
                    if(gr(v)&&y>=1800&&y<=c.mv[M_UPPER].y1&&x<=2400&&freep(v)&&!v.inv){
                        int val=3000-x+(v.hp<100?2100:0);
                        if(val>best)best=val,bx=k;
                    }
                }
                if(best){
                    auto&v=cur.p[bx];int r=signx(p,v);
                    if(gap_x(p,v)<=1260&&v.vx==0&&v.f>=9&&v.en<c.en_max-100)return send(act(A_HEAVY,r,0,1));
                    if(gap_x(p,v)>1450&&v.en<c.en_max-120)return send(walk(r));
                }
            }
            if(!den&&p.plat>=0&&p.y<=c.mv[M_UPPER].y1&&t<c.shrink_end-30&&local<2&&!blink){
                bool clear=true;
                for(int k=0;k<n;k++)if(k!=id&&cur.alive(k)&&cur.p[k].y<p.y&&gap_x(p,cur.p[k])<3050)clear=false;
                if(clear)return send(walk(int(isign(p.x-gi->M().w/2)),-1));
            }
            // At the lip of a raised platform, let the other players fight underneath.
            if(safePlace&&den&&p.y==floors[den].y&&!local&&gr(q)&&dy<-2910){
                int lo=max<i64>(cur.xmin(),floors[den].x0),hi=min<i64>(cur.xmax(),floors[den].x1);
                int mx=(p.x<lo+210&&hi-p.x>=500)?1:p.x>hi-210&&p.x-lo>=500?-1:0;
                return send(act(0,d,mx));
            }
            if(safePlace&&p.y==0&&groundThreat==1&&gr(q)&&freep(q)&&abs(dy)<1200&&dx>=1720&&dx<3000&&
                (d>0?p.x-cur.xmin():cur.xmax()-p.x)>1250&&local<=1)return send(walk(-d));
        }
        return false;
    }
    A decide0(const Obs&o){
        const P&p=o.me();if(foe<0||p.hp<=0)return {};
        const P&q=o.p[foe];int dx=gap_x(p,q),dy=q.y-p.y;
        if(!freep(p)){
            if(burstable(p,c)){
                if(solo&&p.st==S_AIRHIT&&!p.kd&&abs(p.vx)>=210&&p.hp>85&&q.en<c.en_max-120&&
                  (dx>2050||p.f<=5||p.y<q.y+1800&&dx>1600))return {};
                if(solo&&p.st==S_AIRHIT&&!p.kd&&p.f>7&&dx>2950&&q.en<c.en_max-120)return {};
                if(solo&&p.st==S_HIT&&p.combo==1&&p.f<=4&&q.skill!=K_WAVE&&p.hp>55)return {};
                if(solo&&p.st==S_HIT&&p.combo==1&&p.f>6&&q.st==S_HIT&&q.f+delay==p.f)return {};
                if(solo&&p.st==S_HIT&&p.combo==1&&q.skill==K_WAVE&&dx>3000&&p.hp>110)return {};
                if(solo&&p.st==S_HIT&&p.combo==1&&q.st==S_HIT&&q.len==p.len&&abs(q.f+delay-p.f)<3)return {};
                if(p.st==S_PULLED||p.st==S_HIT||p.combo>1||p.hp<155||closeCount>=2||p.y>640&&dx<2450)return act(A_BURST);
                return {};
            }
            if(!p.hit)return {};
            if(nmate&&(p.st==S_L1||p.st==S_L2||p.st==S_AIRL)){
                reset(cur,seed);
                for(int j=0;j<n;j++)if(ally[j])cur.p[j]=o.p[j];
                double risk=riskToTeam(cur,p.face,p.st==S_L1?M_L2:p.st==S_L2?M_HEAVY:M_AIRH);
                if(risk>47){
                    if(p.st==S_L2&&riskToTeam(cur,p.face,M_L3)<27)return act(A_LIGHT);
                    return {};
                }
            }
            if(p.st==S_L1||p.st==S_L2){
                bool first=p.st==S_L1;
                if(p.hit==2){
                    if(first)return act(A_LIGHT);
                    if(p.skill==K_CHAIN&&!p.scd&&p.en>=c.en_bar&&dx>=850&&dx<=1600&&
                       (q.en<c.en_bar-120||!solo||cur.xmax()-cur.xmin()>4500))return act(A_SKILL);
                    if(solo&&p.skill==K_CHAIN&&canSuper(p)&&dx>=980&&dx<=1510&&q.dcd>delay+8&&q.en<c.en_max-110&&
                       !(q.skill==K_BLINK&&!q.scd&&q.en>=c.en_bar-100))return act(A_SUPER,p.face);
                    if(solo&&dx>=1230&&q.skill!=K_CHAIN)return {};
                    if(solo&&q.en>=c.en_max-100&&canSuper(p)&&p.skill==K_BLINK){
                        if(p.f<14)return {};
                        return act(A_SUPER,p.face);
                    }
                    return act(A_LIGHT);
                }
                int hitAt=c.mv[first?M_L1:M_L2].s+1;
                if(p.f>hitAt+1&&t>0&&hist[(t-1)%R].me().hit==0)lastJab=t;
                if(p.f==hitAt+1)lastJab=t;
                bool watch=(solo||ffa&&closeCount<2)&&q.en>=c.en_bar-155&&gr(q);
                if(solo&&first&&q.en>=c.en_bar&&gr(q)&&p.f>=c.mv[M_L1].s+delay+4&&
                   (habits[foe].late>=1||habits[foe].burst>=1&&cur.xmax()-cur.xmin()<=3400))return {};
                if((solo||ffa&&closeCount<2)&&t-lastJab>=delay+1&&(q.st==S_BURST||q.inv>0))return {};
                int pause=delay+3+(solo&&first&&q.en>=c.en_bar-30);
                if(watch&&t-lastJab<pause&&p.f<=hitAt+pause)return {};
                if(watch&&p.f>=hitAt+delay+3&&(q.st==S_BURST||q.inv||!hurt_state(q.st)))return {};
                if(first)return act(A_LIGHT);
                if(solo&&gr(q)&&p.y<=gi->M().h-c.body_h-3900)return act(A_HEAVY,0,0,1);
                return act(A_HEAVY);
            }
            if(p.st==S_AIRL){
                if(ffa&&nfoe>=2&&closeCount>=2&&p.hit==2)return {};
                return act(A_HEAVY);
            }
            if(p.st==S_UPPER&&p.hit==1&&p.f>c.mv[M_UPPER].s+c.mv[M_UPPER].a&&closeCount<=1&&(!ffa||nfoe==1||p.y>2500||t>c.steps-160)&&p.y<gi->M().h-c.body_h-2300)return walk(p.face,1);
            return {};
        }
        if(!gr(p)){
            A j;if(juggle(o,j))return j;
        }
        bool far=true;
        for(int j=0;j<n;j++)if(j!=id&&o.alive(j)){
            const P&v=o.p[j];
            if(gap_x(p,v)<5350||(v.st==S_SKILL||v.st==S_SUPER)||p.en>=c.en_max&&gap_x(p,v)<8800){far=false;break;}
        }
        if(far&&o.objs.empty()&&!(ffa&&nfoe>1)){
            reset(cur,seed);cur.p[id]=p;cur.t=t;
            int mx=spacing(cur);
            if(gr(p)&&p.plat>=0&&dy<-1400&&(!solo||lead<=0))return walk(mx,-1);
            if(dy>3000&&pressure>=2&&dx<8500&&(gr(p)||p.vy<50))return walk(mx,1);
            if(gr(p)&&pressure>=2&&dx>8000&&!p.dcd&&mx==signx(p,q))return act(A_DASH,mx,mx);
            return walk(mx);
        }
        reconstruct(o,0);
        A out;
        if(emergency(o,out))return out;
        if(lastBeat(o,out))return out;
        if(scrum(o,out))return out;
        if(getaway(o,out))return out;
        if(punish(o,out)&&riskToTeam(cur,out.face?out.face:p.face,moveCode(out,p))<35&&
           !(out.act==A_SUPER&&keepDistance(o,cur.nearest(id))))return out;
        if(solo&&gr(p)&&gr(q)&&freep(q)&&abs(dy)>1800&&!obstacle()&&p.plat>=0&&dy<0&&
           (t<c.shrink_t/2||lead<=0)&&dx>3800)return walk(signx(p,q),-1);
        if(solo&&gr(p)&&gr(q)&&(q.st==S_THROW||is_attack(q.st))&&freep(cur.p[foe])&&!obstacle()&&dx>1480&&abs(dy)<1200)
            return walk(dx>2600?signx(p,q):-signx(p,q));
        if(control(o,out))return out;
        if(footwork(o,out))return out;
        return search(o);
    }
    A decide(const Obs&o){
        started=Clock::now();
        prepare(o);
        A a=decide0(o);myact[t%R]=a;
        if(mode==2&&foe>=0&&nmate){
            auto&p=o.me();auto&q=o.p[foe];
            int d=signx(p,q),side=-d,intent=1;
            if(a.act==A_DASH&&a.mx==d&&gap_x(p,q)+450<c.dash_t*c.dash_v)intent=3,side=d;
            else if(a.act==A_BURST||hurt_state(p.st)||a.mx==-d&&a.act==0)intent=2;
            else if(a.act==A_GUARD||gap_x(p,q)>5000&&lead>0)intent=4;
            a.msg={intent,side,foe};
        }
        if(t==0){
            if(royal)a.say=hp0[id]<cap[id]?"让几分血，也让几分雨。":"满堂风雨，请一起来。";
            else if(nmate)a.say="你守一岸，我守一岸。";
            else a.say="听雨楼，来领教了。";
            a.last_words="雨声太急，漏听了一拍。";
            a.victory=royal?"这一楼，还是我守。":nmate?"同撑一把伞，走！":"雨停了。下一位。";
        }else if(a.act==A_SUPER)a.say=o.me().skill==K_CHAIN?"一线回潮，千江同归！":"惊雷落处，人已回头。";
        else if(foe>=0&&o.p[foe].hp<250)a.say="这一式，叫收伞。";
        return a;
    }
};
}
FIGHT_MAIN(rain::Bot)
