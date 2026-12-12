#include <nlohmann/json.hpp>
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <exception>
#include <initializer_list>
#include <string>
using namespace std;
using nlohmann::json;

// Each observation resets the search root. We retain short-term enemy timers
// and visit counts, then play just the first action of the best surviving path.
// Both fights use the same monster model and start with the standard gear.
namespace bot {
using Clock=chrono::steady_clock;
Clock::time_point started;
int elapsed(){return int(chrono::duration_cast<chrono::microseconds>(Clock::now()-started).count());}
// A padded grid makes a direction an integer offset. Its stride is larger
// than twice the playable width so each relative displacement is unique.
constexpr int W=40,N=800,U=-W,R=1,D=W,L=-1;
constexpr int dirs[5]={U,R,D,L,0};
constexpr const char* action[]={"UP","RIGHT","DOWN","LEFT","WAIT","THROW_UP","THROW_RIGHT","THROW_DOWN","THROW_LEFT","USE_ITEM","USE_ITEM_2"};
constexpr int pos(int x,int y){return (2+y)*W+x+4;}
constexpr int X(int p){return p%W-4;}
constexpr int Y(int p){return p/W-2;}
int loc(const json& j){return pos(j.at("x").get<int>(),j.at("y").get<int>());}
int direction(const json& j){return j.value("dx",j.value("x",0))+W*j.value("dy",j.value("y",0));}
int sign(int x){return (x>0)-(x<0);}
struct Delta {
    int8_t x,y,h,v,man,king,line,dom;
};
Delta table[2*N+1];
inline const Delta& rel(int from,int to){return table[N+to-from];}
inline int sq(int p,int q){const auto& z=rel(p,q);return z.x*z.x+z.y*z.y;}
inline int dist(int p,int q){return rel(p,q).man;}
inline int king(int p,int q){return rel(p,q).king;}
inline int line(int p,int q){return rel(p,q).line;}
void init(){
    for(int x=-19;x<=19;x++)for(int y=-18;y<=18;y++){
        auto &z=table[N+y*W+x];
        z.x=x; z.y=y; z.h=sign(x);z.v=W*sign(y);
        z.man=abs(x)+abs(y);z.king=max(abs(x),abs(y));
        z.line=(!x||!y)?z.h+z.v:0;
        z.dom=abs(x)>=abs(y)?z.h:z.v;
    }
}
char tile[N];
int turn,limit;
int armor[2],maxhp[2],power[2],food[2];
struct Player {
    int p=0,hp=0,im=0,ice=0,inv=0,grab=0;
    void hurt(int n,int who){
        if(im<=0 && hp>0){
            hp-=max(1,n-armor[who]);
            im=2;ice=0;
        }
    }
    void tick(){if(im)im--; if(ice)ice--; if(inv)inv--;}
};
Player readPlayer(const json& a,int i){
    armor[i]=0;
    maxhp[i]=a["max_hp"];
    power[i]=a["weapon"]=="blade"?2:a["weapon"]=="fists"?0:1;
    for(auto& j:a["items"]){
        if(j=="armor")armor[i]=1;
        if(j=="chainmail")armor[i]=2;
        if(j=="platemail")armor[i]=3;
        if(j=="heavyplate")armor[i]=4;
    }
    if(i==0)for(int l=0;l<2;l++){
        auto& j=a["consumables"][l];
        string id=j.is_object()?j.value("id",""):"";
        food[l]=id=="apple"?2:id=="cheese"?4:id=="chicken"?6:id=="ham"?8:0;
    }
    return {loc(a),a["hp"].get<int>(),a.value("invulnerable_beats",0),a.value("frozen_beats",0),a.value("inverted_beats",0),a.value("grabbed_by",0)};
}
enum Kind : int8_t {SK,ARM,KN,MAGE,MINO,DRAGON,SPECTER,OGRE,MONKEY,DOG,GREEN,RED,OTHER};
Kind kind(const string& k){
    if(k=="HEAVY_MINOTAUR"||k=="LIGHT_MINOTAUR")return MINO;
    if(k=="RED_DRAGON")return RED;
    if(k=="GREEN_DRAGON")return GREEN;
    if(k=="BLUE_DRAGON")return DRAGON;
    if(k=="RIFT_SPECTER")return SPECTER;
    if(k=="OGRE")return OGRE;
    if(k.find("MONKEY")!=string::npos)return MONKEY;
    if(k=="HELLHOUND")return DOG;
    if(k.find("MAGE")!=string::npos)return MAGE;
    if(k.find("KNIGHT")!=string::npos)return KN;
    if(k.find("ARMORED")!=string::npos)return ARM;
    if(k.find("SKELETON")!=string::npos)return SK;
    return OTHER;
}
bool mini(int k){return k>=MINO && k<=OGRE;}
constexpr int MAXE=44;
struct Mob {
    short p,id;
    Kind k;
    int8_t hp,mx,f,cd,ice,skill,special,head;
    int damage()const{
        switch(k){
            case SK:return mx==1?1:mx+1;
            case KN:return 2*mx;
            case ARM:return mx*2-1;
            case MAGE:return mx==1?2:mx+2;
            case DOG:return 3;
            case RED:case DRAGON:return 6;
            case GREEN:return 4;
            case MINO:case OGRE:return 5;
            case SPECTER:return 4;
            default:return 2;
        }
    }
    int priority()const{
        if(head)return 1;
        switch(k){
            case MINO:return 10;
            case DRAGON:case GREEN:case RED:return 9;
            case OGRE:return 8;
            case KN:return 7;
            case MAGE:case ARM:return mx==3?6:mx==2?5:4;
            case SPECTER:return 5;
            case SK:return 4;
            default:return 3;
        }
    }
};
struct Board {
    Player a[2];
    int b,bhp,t,n,items;
    Mob mobs[MAXE];
    int index(int id)const{
        for(int i=0;i<n;i++)if(mobs[i].id==id)return i;
        return -1;
    }
    int nearest(int p)const{
        return a[1].p && sq(a[1].p,p)<sq(a[0].p,p);
    }
    // prev is the forecast for this beat. old is the last real observation.
    // Trust visible positions and telegraphs, infer unreported cooldowns from movement.
    void read(const json& j,const Board& prev,const Board& old,bool duet){
        t=turn;
        a[0]=readPlayer(j["players"][0],0);
        if(duet)a[1]=readPlayer(j["players"][1],1);
        items=(food[0]>0)+2*(food[1]>0);
        n=0;
        for(const auto& v:j["enemies"]){
            int id=v["id"],p=loc(v);
            if(id==1||v["kind"]=="CONDUCTOR"){b=p;bhp=v["hp"];continue;}
            string name=v["kind"];
            if(name=="BELL"||name=="COFFIN"||(duet && name!="RIFT_SPECTER" && v.value("invulnerable",false)))continue;
            if(v.contains("grabbing")){
                a[v["grabbing"]=="partner"].grab=v["hp"];
                continue;
            }
            if(n>=MAXE)break;
            Mob& e=mobs[n++];
            e={};e.p=p;e.id=id;e.k=kind(name);e.hp=v["hp"].get<int>();e.mx=v["max_hp"].get<int>();
            int i=prev.index(id);
            if(i>=0){
                const Mob& o=prev.mobs[i];
                e.cd=o.cd;e.special=o.special;e.f=o.f;
                if(e.k==MINO&&!v.value("stunned",false))e.cd=0;
                if(e.k==MINO&&v.value("stunned",false)&&!e.cd)e.cd=2;
            }else{
                e.cd=e.k==DRAGON;
                e.special=e.k==DRAGON?3:e.k==RED?4:name=="RED_BAT"?110:0;
                e.f=rel(p,a[nearest(p)].p).dom;
            }
            int oi=old.index(id);
            if(oi>=0 && i>=0){
                const auto& u=old.mobs[oi];
                if(u.p!=p && u.k==e.k){
                    e.f=p-u.p;
                    if(e.k==SK||e.k==SPECTER||e.k==MAGE||e.k==DRAGON)e.cd=1;
                    if(e.k==DOG||e.k==RED||e.k==GREEN)e.cd=1;
                    if(e.k==ARM && prev.mobs[i].p!=p)e.cd=1;
                    if(e.k==OGRE)e.cd=3;
                }else if(prev.mobs[i].p!=p && u.k==e.k && !u.ice && !u.cd && u.k!=MINO){
                    e.f=u.f;e.cd=0;
                }
                if(u.k==DRAGON && u.skill)e.special=3;
                if(u.k==KN && e.k==ARM)e.cd=1;
                if(u.k==OGRE && u.skill)e.cd=2;
            }
            if(v.contains("facing"))e.f=direction(v["facing"]);
            if(v.contains("headless_dir")){e.head=direction(v["headless_dir"]);e.cd=0;}
            if(v.contains("charge_dir"))e.skill=direction(v["charge_dir"]);
            if(v.contains("telegraph_data")&&v["telegraph_data"].contains("direction"))e.skill=direction(v["telegraph_data"]["direction"]);
            e.ice=v.value("frozen_beats",0);
        }
    }
};
// A scratch occupancy grid is rebuilt when a search node is expanded.
int8_t occ[N];
struct Arena {
    int prior[2];
    int retry[MAXE],nr;
    void setup(const Board& s){
        memset(occ,0,sizeof occ);
        for(int i=0;i<s.n;i++)if(s.mobs[i].hp>0)occ[s.mobs[i].p]=i+1;
        if(s.b)occ[s.b]=-1;
    }
    void move(Mob& e,int p){
        occ[p]=occ[e.p];occ[e.p]=0;e.p=p;
    }
    void moveBoss(Board& s,int p){
        occ[s.b]=0;occ[p]=-1;s.b=p;
    }
    template<class State> bool clear(const State& s,int from,int to,int d)const{
        for(int i=from+d;i!=to;i+=d)if(!s.floor(i)||occ[i])return false;
        return true;
    }
    template<class State> int charge(const State& s,int p,int target){
        const auto& z=rel(p,target);
        return z.line&&z.man<=6&&clear(s,p,target,z.line)?z.line:0;
    }
    template<class State> bool empty(const State& s,int p){
        return s.floor(p)&&!occ[p]&&s.a[0].p!=p&&s.a[1].p!=p;
    }
    template<class State> void hit(State& s,Mob& e,int dmg,int d){
        if(e.hp<=0||!dmg)return;
        if(e.k==SPECTER&&!s.floor(e.p) && tile[e.p]!='G')return;
        if(e.k==KN || (e.k==ARM && e.f==-d)){
            if(e.k==KN){e.k=ARM;e.cd=2;}
            else {if(dmg>=e.mx)e.k=SK;e.cd=1;}
            if(d&&empty(s,e.p+d)){move(e,e.p+d);e.f=d;}
            return;
        }
        e.hp-=dmg;
        e.ice=0;
        if(e.hp<=0){
            occ[e.p]=0;
            s.killed(e);
        }else if(e.k==MONKEY&&d){
            if(empty(s,e.p+d))move(e,e.p+d);
            e.cd=1;
        }else if(e.hp==1 && (e.k==SK||e.k==ARM)&&d){
            e.k=SK;e.head=d;e.cd=0;
        }
    }
    // A lute step sweeps two sets of neighbors. Even a forced step can hit.
    template<class State> void music(State& s,int from,int to){
        if(!s.armed||from==to)return;
        for(int i=0;i<s.n;i++){
            Mob& e=s.mobs[i];
            if(e.hp<=0)continue;
            if(dist(e.p,from)==1)hit(s,e,1,e.p-from);
            else if(dist(e.p,to)==1)hit(s,e,1,e.p-to);
        }
        if(s.a[1].grab && (dist(s.a[1].p,from)==1||dist(s.a[1].p,to)==1))s.a[1].grab--;
        if(!s.got && (dist(s.b,to)==1||dist(s.b,from)==1)){
            s.got=s.t;s.bhp--;occ[s.b]=0;s.b=0;
        }
    }
    // An enemy blocked by another may follow when the tile becomes free.
    template<class State> void retryLater(State& s,Mob& e,int d){
        if(d && occ[e.p+d] && nr<MAXE)retry[nr++]=int(&e-s.mobs)*100+d+50;
    }
    template<class State> void walk(State& s,Mob& e,int p){
        const auto& z=rel(e.p,p);
        int d=z.dom;
        int before=prior[p==s.a[1].p];
        int oldD=before?line(e.p,before):0;
        if(oldD&&(oldD==z.h||oldD==z.v))d=oldD;
        else if(e.f && (e.f==z.h || e.f==z.v))d=e.f;
        else if(e.f==-d&&abs(z.x)==abs(z.y))d=z.h+z.v-d;
        int second=z.h+z.v-d;
        if(d&&empty(s,e.p+d)){move(e,e.p+d);e.f=d;}
        else if(second&&empty(s,e.p+second)){move(e,e.p+second);e.f=second;}
        else if(occ[e.p+d]||tile[e.p+d]=='B'||tile[e.p+d]=='C'||(second && occ[e.p+second])){
            e.cd=0;retryLater(s,e,occ[e.p+d]?d:second);
        }
    }
    template<class State> void ogre(State& s,Mob& e,Player& a){
        if(e.skill){
            int p=e.p,last=0;
            for(int i=1;i<=3;i++){
                p+=e.skill;
                if(tile[p]=='#'||tile[p]=='O')break;
                s.smash(p);
                if(p==s.a[0].p)s.a[0].hurt(5,0);
                if(p==s.a[1].p)s.a[1].hurt(5,1);
                if(occ[p]>0&&occ[p]!=last){
                    last=occ[p];
                    hit(s,s.mobs[last-1],5,e.skill);
                }
            }
            e.skill=0;e.cd=2;return;
        }
        int d=line(e.p,a.p);
        if(e.cd<=1&&d && dist(e.p,a.p)<=3){e.skill=d;e.cd=0;return;}
        if(e.cd){e.cd--;return;}
        e.cd=3;walk(s,e,a.p);
    }
    template<class State> void dragon(State& s,Mob& e,Player& a){
        if(e.skill){
            for(int i=1;i<=3;i++)for(int j=1-i;j<i;j++){
                int p=e.p+i*e.skill+j*W;
                if(p==a.p)a.ice=5;
                if(occ[p]>0){
                    Mob& u=s.mobs[occ[p]-1];
                    u.ice=5;
                }
            }
            e.f=e.skill;e.special=3;e.skill=0;e.cd=1;return;
        }
        auto z=rel(e.p,a.p);
        if(e.cd)e.cd--;
        else {
            e.cd=1;
            if(z.man==1){e.f=z.line;a.hurt(6,0);return;}
            else walk(s,e,a.p);
        }
        z=rel(e.p,a.p);
        if(!e.special && !a.ice && abs(z.x)<=3 && abs(z.x)>abs(z.y))e.skill=z.h;
    }
    template<class State> void minotaur(State& s,Mob& e,Player& a,int before){
        if(!e.skill)e.skill=charge(s,e.p,a.p);
        if(!e.skill&&a.p!=before&&!occ[before])e.skill=charge(s,e.p,before);
        if(!e.skill){walk(s,e,a.p);return;}
        int p=e.p+e.skill;
        if(empty(s,p)){move(e,p);e.f=e.skill;return;}
        for(int h=0;h<2;h++)if(p==s.a[h].p)s.a[h].hurt(e.mx==3?4:5,h);
        e.skill=0;e.cd=2;
    }
    template<class State> void advance(State& s,Mob& e,int before){
        if(e.hp<=0)return;
        if(e.ice){e.ice--;if(e.cd>0)e.cd--;return;}
        if(e.special>0)e.special--;
        if(e.k==DRAGON){dragon(s,e,s.a[0]);return;}
        if(e.k==RED){
            if(e.skill){
                int p=e.p+e.skill,last=0;
                for(;s.floor(p);p+=e.skill){
                    for(int h=0;h<2;h++)if(s.a[h].p==p)s.a[h].hurt(5,h);
                    if(occ[p]>0&&occ[p]!=last){
                        last=occ[p];
                        hit(s,s.mobs[last-1],5,e.skill);
                    }
                }
                e.special=4;e.skill=0;e.cd=1;return;
            }
            int h=s.nearest(e.p);
            int p=s.a[h].p;
            if(e.cd)e.cd--;
            else{
                e.cd=1;
                if(dist(e.p,p)==1){s.a[h].hurt(6,h);return;}
                walk(s,e,p);
            }
            if(!e.special){
                for(int i:{h,1-h})if(s.a[i].p&&Y(e.p)==Y(s.a[i].p)){e.skill=sign(s.a[i].p-e.p);break;}
            }
            return;
        }
        if(e.cd>0 && e.k!=OGRE){e.cd--;return;}
        int h=s.nearest(e.p);
        Player& a=s.a[h];
        auto z=rel(e.p,a.p);
        switch(e.k){
            case OGRE:ogre(s,e,a);return;
            case MINO:minotaur(s,e,a,h?prior[h]:before);return;
            case DOG:{
                e.cd=1;
                if(z.king==1)a.hurt(3,h);
                else if(empty(s,e.p+z.h+z.v))move(e,e.p+z.h+z.v);
                else walk(s,e,a.p);
                return;
            }
            case SPECTER:{
                e.cd=1;
                if(king(s.a[0].p,e.p)==1)s.a[0].hurt(4,0);
                else if(z.king==1)a.hurt(4,h);
                else {
                    int p=e.p+z.h+z.v;
                    if(!occ[p]&&tile[p]!='#')move(e,p);
                    else {
                        int d=z.dom;
                        if(z.h && z.v){
                            if(!occ[e.p+d])move(e,e.p+d);
                            else if(!occ[e.p+z.h+z.v-d])move(e,e.p+z.h+z.v-d);
                            else {e.cd=0;retryLater(s,e,z.h+z.v);}
                        }else {e.cd=0;retryLater(s,e,d);}
                    }
                }
                return;
            }
            default:break;
        }
        if(e.k==OTHER){e.cd=e.special?0:1;return;}
        if constexpr(requires{ s.armed; }){
            if(e.k==MAGE){
                for(int j=0;j<2;j++){
                    auto& hero=s.a[j];
                    int p=hero.p,d=line(e.p,p);
                    if(!d||dist(e.p,p)!=2||!empty(s,e.p+d)||hero.grab)continue;
                    hero.p=e.p+d;
                    e.f=d;e.cd=1;
                    if(j==0)music(s,p,hero.p);
                    return;
                }
            }
        }
        if(e.head){
            int p=e.p+e.head;
            if(p==s.a[0].p)s.a[0].hurt(e.damage(),0);
            else if(s.a[1].p && p==s.a[1].p)s.a[1].hurt(e.damage(),1);
            else if(empty(s,p))move(e,p);
            else retryLater(s,e,e.head);
            return;
        }
        e.cd=(e.k==SK||e.k==MAGE||e.k==ARM||e.k==DOG||e.k==GREEN);
        if(z.man==1){
            e.f=z.line;
            if(e.k==MONKEY){a.grab=e.mx==2?e.hp*3:4;occ[e.p]=0;e.hp=0;}
            else a.hurt(e.damage(),h);
        }else if(e.k==MAGE&&z.line&&z.man==2&&empty(s,e.p+z.line)&&!a.grab){
            e.f=z.line;a.p=e.p+z.line;
        }else walk(s,e,a.p);
    }
    template<class State> void monsters(State& s,int n,int before){
        // Strong enemies act first. Within a group the closer ones move first.
        int order[MAXE],m=0;nr=0;
        for(int i=0;i<n;i++){
            Mob& e=s.mobs[i];
            if(e.hp<=0)continue;
            if(e.cd>0 && !e.ice && e.k!=DRAGON && e.k!=RED && e.k!=OGRE && e.k!=SK && e.k!=MAGE && e.k!=ARM){e.cd--;continue;}
            const auto& z=rel(e.p,s.a[s.nearest(e.p)].p);
            int initiative=e.priority();
            if(e.k==DRAGON)initiative=12;
            else if(e.skill&&(e.k==OGRE||e.k==RED))initiative=11;
            int key=((12-initiative)*512+z.x*z.x+z.y*z.y)*64+i;
            int l=m++;
            while(l>0 && order[l-1]>key){order[l]=order[l-1];l--;}
            order[l]=key;
        }
        for(int i=0;i<m;i++)advance(s,s.mobs[order[i]&63],before);
        for(int i=0;i<nr;i++){
            Mob& e=s.mobs[retry[i]/100];
            int d=retry[i]%100-50;
            if(e.hp<=0||e.ice||!empty(s,e.p+d))continue;
            move(e,e.p+d);e.f=d;
            e.cd=(e.head||e.k==MINO||e.k==KN||e.k==MONKEY)?0:e.k==OGRE?3:1;
        }
    }
};

namespace ringer {
int bell[4],bellAt[N],outdir;
// Three 19-cell rows per word, with one spacer bit at the end of each row.
// Expand all eight directions at once for the Warden's shortest-path search.
struct Mask {
    uint64_t rows[5]{};
    void add(int p){rows[Y(p)/3]|=1ULL<<(X(p)+Y(p)%3*20);}
    void sub(int p){rows[Y(p)/3]&=~(1ULL<<(X(p)+Y(p)%3*20));}
    bool has(int p)const{return (rows[Y(p)/3]>>(X(p)+Y(p)%3*20))&1;}
    bool spread(const Mask& open){
        uint64_t tmp[7]={};
        for(int i=0;i<5;i++)tmp[i+1]=rows[i]|(rows[i]>>1)|(rows[i]<<1);
        uint64_t changed=0;
        for(int i=0;i<5;i++){
            auto v=tmp[i+1];
            uint64_t r=(v|(v>>20)|(v<<20)|(tmp[i]>>40)|(tmp[i+2]<<40))&open.rows[i];
            changed|=rows[i]^r;
            rows[i]=r;
        }
        return changed;
    }
};
Mask legal[16];
Kind species[4];
int bossHp(Kind k){return k==DRAGON?6:k==SPECTER?4:5;}
int outward(int p){return Y(p)==0?U:Y(p)==14?D:X(p)==0?L:R;}
struct State : Board {
    int done,broken,target,pause,raise,ch,stun,gong,gate;
    int newHits,saved;
    bool floor(int p)const{
        return tile[p]=='.'||(tile[p]=='G'&&gong==0)||(tile[p]=='B'&&(done==15||(broken&bellAt[p])));
    }
    void smash(int p);
    void killed(Mob& e){
        if(mini(e.k)&&gate>0){gate--;if(gate==0)gong=-1;}
    }
    void readTurn(const json& j,const State& prev,const State& old){
        read(j,prev,old,false);
        for(const auto& u:j["events"]){
            if(u.contains("enemy")&&(u["type"]=="MAGE_WIND"||u["type"]=="PLAYER_DAMAGED"||u["type"]=="DAMAGE_BLOCKED")){
                int v=index(u["enemy"].get<int>());
                if(v>=0){
                    auto& e=mobs[v];
                    if(!e.head&&(e.k==MAGE||e.k==ARM||e.k==SK||e.k==SPECTER))e.cd=1;
                }
            }
        }
        const auto& en=j["encounter"];
        const auto& boss=j["enemies"][0];
        memset(bellAt,0,sizeof bellAt);
        for(int i=0;i<4;i++){
            const auto& v=en["bells"][i];
            bell[i]=loc(v);bellAt[bell[i]]=1<<i;
            species[i]=kind(v.value("kind",""));
            if(v["rung"]||v["broken"])done|=1<<i;
            if(v["broken"])broken|=1<<i;
        }
        Mask open;
        for(int y=0;y<=14;y++)for(int x=0;x<=18;x++){
            int p=pos(x,y);
            if(tile[p]=='.'||tile[p]=='G')open.add(p);
        }
        for(int i=0;i<16;i++){
            legal[i]=open;
            for(int k=0;k<4;k++)if(i>>k&1)legal[i].add(bell[k]);
        }
        target=en.value("target_bell",1)-1;
        if(en.contains("gong"))gong=loc(en["gong"]);
        if(en.contains("wake_gate"))gate=2-en["wake_gate"].value("kills",0);
        outdir=gong?outward(gong):0;
        string tel=boss.value("telegraph","");
        if(tel=="MALLET_RAISED")raise=1;
        if(tel=="RINGER_CHARGING"||tel=="RINGER_CHARGE")ch=direction(boss["telegraph_data"]["direction"]);
        if(tel=="RINGER_STUNNED")stun=boss["telegraph_data"].value("through_turn",turn)-turn+1;
        if(turn>1&&done!=15)pause=(b!=old.b||old.ch)&&!old.raise;
    }
};
struct Model : Arena {
    void spawn(State& s,Kind k,int p){
        if(s.n>=MAXE)return;
        int i=s.n++;
        Mob& e=s.mobs[i];
        e={};e.p=p;e.k=k;e.id=i+200;e.hp=e.mx=k==SK?3:bossHp(k);
        e.cd=k==DRAGON;e.special=k==DRAGON?3:0;
        e.f=rel(p,s.a[0].p).dom;
        occ[p]=i+1;
    }
    void ring(State& s,int i,int wave){
        int p=bell[i];
        int bit=1<<i;
        bool first=!(s.done&bit);
        if(wave==0)s.broken|=bit;
        if(!first)return;
        s.done|=bit;
        // Bait the Warden into breaking a fresh bell to skip a whole wave.
        if(!wave)s.saved++;
        if(wave){
            for(int d:{D,L,R,U,D+D,D+L,D+R,L+L,R+R,U+U,U+L,U+R})
                if(empty(s,p+d)){spawn(s,species[i],p+d);break;}
            for(int d:{U,L,R,D,U+U,U+L,U+R,L+L,R+R,L+D,R+D,D+D}){
                if(empty(s,p+d)){spawn(s,SK,p+d);if(!--wave)break;}
            }
        }
        if(s.done==15){s.gong=-1;s.raise=0;s.ch=0;return;}
        if(s.target==i){
            s.raise=0;
            constexpr int next[4]={1,3,0,2};
            do{s.target=next[s.target];}while(s.done&(1<<s.target));
        }
    }
    void struck(State& s,int damage){
        s.bhp-=damage;
        s.newHits++;
        s.gong=0;s.stun=0;s.gate=2;
    }
    // The first phase advances one square per beat. A telegraphed charge
    // in the second phase crosses the lane in a single beat.
    void chargeMove(State& s,bool full){
        int d=s.ch;
        s.ch=0;
        do{
            int p=s.b+d;
            if(p==s.gong && !occ[p]){
                moveBoss(s,p);s.stun=4;return;
            }
            int damage=full?8:4;
            if(p==s.a[0].p){s.a[0].hurt(damage,0);return;}
            if(occ[p]>0){hit(s,s.mobs[occ[p]-1],damage,d);return;}
            if(!s.floor(p)){
                if(bellAt[p])ring(s,countr_zero((unsigned)bellAt[p]),0);
                return;
            }
            moveBoss(s,p);
            if(!full){s.ch=d;return;}
        }while(true);
    }
    void pursue(State& s,int goal){
        if(occ[goal]||(s.a[0].p==goal&&s.done!=15))return;
        auto z=rel(s.b,goal);
        // If a shortest route with straight steps first is open, it wins all ties.
        int d=abs(z.x)==abs(z.y)?z.h+z.v:z.dom;
        int p=s.b;
        while(p!=goal){
            auto v=rel(p,goal);
            p+=abs(v.x)==abs(v.y)?v.h+v.v:v.dom;
            if(p==goal){moveBoss(s,s.b+d);return;}
            if(occ[p]||p==s.a[0].p||(!s.floor(p)&&p!=s.gong))break;
        }
        Mask open=legal[s.done==15?15:s.broken];
        for(int i=0;i<s.n;i++)if(s.mobs[i].hp>0)open.sub(s.mobs[i].p);
        if(s.done!=15)open.sub(s.a[0].p);
        if(!open.has(goal))return;
        Mask v;v.add(goal);
        for(int n=1;n<=32;n++){
            Mask prev=v;
            if(!v.spread(open))return;
            if(!v.has(s.b))continue;
            for(int u:{D,L,R,U,D+L,D+R,U+L,U+R}){
                int q=s.b+u;
                if(tile[q]!='#'&&prev.has(q)){moveBoss(s,q);return;}
            }
            return;
        }
    }
    void bossAct(State& s,int before){
        int p=s.a[0].p;
        if(s.stun>0){s.stun--;return;}
        if(s.raise){s.raise=0;ring(s,s.target,4);s.pause=0;return;}
        bool full=s.done==15;
        if(s.ch){chargeMove(s,full);s.pause=1;return;}
        int d=charge(s,s.b,p);
        if(!d&&p!=before)d=charge(s,s.b,before);
        if(d){
            s.ch=d;
            if(!full){chargeMove(s,false);s.pause=1;}
            return;
        }
        if(full){
            if(king(s.b,p)==1){s.a[0].hurt(4,0);return;}
            pursue(s,p);
        }else if(s.pause)s.pause=0;
        else{
            int goal=bell[s.target]+U;
            if(goal!=s.b)pursue(s,goal);
            s.pause=1;
            if(goal==s.b)s.raise=1;
        }
    }
    bool step(State& s,int a){
        setup(s);
        prior[0]=s.a[0].p;
        Player& me=s.a[0];
        int from=me.p;
        int n=s.n;
        bool wake=false;
        if(!me.ice){
            if(a<4){
                int d=dirs[a],p=from+d;
                if(p==s.b){
                    if(s.stun){
                        struck(s,power[0]);wake=true;
                        if(s.bhp<=0)return true;
                    }else {
                        if(!s.ch && empty(s,p+d))moveBoss(s,p+d);
                        else return false;
                    }
                }else if(occ[p]>0){
                    hit(s,s.mobs[occ[p]-1],power[0],d);
                }else if(s.floor(p)){
                    me.p=p;
                }else if(bellAt[p]&&!(s.done&bellAt[p])){
                    ring(s,countr_zero((unsigned)bellAt[p]),2);
                }else return false;
            }else if(a>=9){
                int i=a-9;
                if(!(s.items&(1<<i))||me.hp==maxhp[0])return false;
                me.hp=min(maxhp[0],me.hp+food[i]);
                s.items^=1<<i;
            }else if(a>4){
                int d=dirs[a-5];
                if(s.stun&&s.bhp<=power[0]&&d==line(me.p,s.b)){
                    struck(s,power[0]);return true;
                }
                return false;
            }
        }else if(a!=4)return false;
        if(!wake)bossAct(s,from);
        if(me.hp<=0)return true;
        monsters(s,n,from);
        me.tick();
        s.t++;
        return true;
    }
};

void State::smash(int p){
    if(bellAt[p] && done!=15 && !(broken&bellAt[p]))Model{}.ring(*this,countr_zero((unsigned)bellAt[p]),2);
}
struct Node {
    State s;
    double cost;
    int first;
};
struct Rank {
    double value;
    int idx;
    bool operator<(const Rank& rhs)const{
        return value>rhs.value || (value==rhs.value && idx<rhs.idx);
    }
};
constexpr int MAXW=350;
Node buf[2][MAXW*7+5];
Rank ranks[MAXW*7+5];
int slot[65536],stamp[65536],epoch;
int last[N],vis[N],when[N][N];
int since=1,idle=0;
int threats=0;
State old{},pred{};
Model model;
uint32_t scatter(uint32_t x){
    x^=x>>16;x*=0x7feb352dU;x^=x>>15;return x;
}
double mobValue(const Mob& e){
    if(e.hp<=0||e.head)return 0;
    switch(e.k){
        case SK:return 7;
        case ARM:return 10;
        case KN:return 17;
        case MAGE:return 13;
        case SPECTER:return 13;
        case MINO:return 14;
        case DRAGON:return 21;
        case OGRE:return 7;
        default:return 4;
    }
}
double startFight;
double eval(State& s,const State& root,int depth,uint32_t& key,double& risk){
    const Player& a=s.a[0];
    int p=a.p;
    int nc=popcount((unsigned)s.done);
    int prog=s.newHits*4+nc+(root.gate-s.gate)*(s.newHits==0);
    key=((p*401u+s.b)*83+s.ch+43)*11+prog*2+(s.stun>0);
    double fight=startFight,space=0;
    int close=0,nearGate=20,nearThreat=18,minihp=7,adj=0,pack=0;
    uint32_t mobKey=0;
    for(int i=0;i<s.n;i++){
        auto& u=s.mobs[i];
        if(u.hp<=0||u.head)continue;
        int d=dist(p,u.p);
        if(i<root.n){
            fight-=mobValue(u)+1.8*u.hp;
            nearThreat=min(nearThreat,d);
        }else fight-=u.hp*1.15+mobValue(u)*.20;
        if(s.gate>0&&mini(u.k)){
            nearGate=min(nearGate,d+(u.k==MINO?1:0));
            minihp=min(minihp,int(u.hp));
            fight-=u.hp*1.1;
        }
        if(d<=5){
            mobKey=mobKey*31u+u.p*3u+u.hp+u.cd;
            if(!u.ice){
                space+=(6-d)*.7;
                if(d<=4)pack++;
                if(d<=2)close++;
                if(d==1||(u.k==SPECTER&&king(p,u.p)==1)){
                    adj++;
                    if(!a.im&&!u.cd&&u.k!=OGRE)space+=2;
                }
            }
        }
    }
    key=key*3+(scatter(mobKey)%2);
    double obj=0;
    if(s.done!=15){
        int nearest=40;
        for(int i=0;i<4;i++)if(!(s.done&(1<<i))){
            int d=dist(p,bell[i]);
            if(i==s.target)d+=5;
            nearest=min(nearest,d);
        }
        obj=nc*21-1.25*nearest-.7*min(nearThreat,10);
        if(s.ch){
            for(int i=0;i<4;i++)if(!(s.done>>i&1)&&line(s.b,bell[i])==s.ch){
                int m=dist(s.b,bell[i]),val=40;
                for(int j=1;j<m;j++)if(occ[s.b+s.ch*j]||!s.floor(s.b+s.ch*j))val=0;
                obj+=val;
            }
        }
    }else if(s.gong<0){
        obj=root.gate>0?170:83;
        obj-=1.15*dist(p,pos(9,s.newHits||root.gate?7:3));
    }else if(s.gong>0){
        int g=s.gong,od=outdir;
        const auto& v=rel(p,g);
        const auto& w=rel(s.b,g);
        int off=abs(od)==W?abs(w.x):abs(w.y);
        int side=abs(od)==W?abs(v.x):abs(v.y);
        obj=80-2.25*v.man-2.1*off-.75*side-.12*dist(p,s.b);
        if(s.ch==od&&!off)obj+=27;
        if(s.stun){
            obj=157-v.man*5;
            if(v.man>s.stun)obj-=60;
        }
    }else if(s.gate>0){
        obj=50+(2-s.gate)*55-1.6*nearGate-1.6*minihp;
    }else obj=70;
    if(s.newHits)obj=220+38*(2-s.gate);
    double wear=0;
    for(int i=0;i<2;i++)if((root.items&~s.items)&(1<<i))wear+=food[i];
    double danger=(root.a[0].hp-a.hp+wear)*210;
    int open=0;
    for(int d:{L,R,U,D})if(s.floor(p+d)&&!occ[p+d])open++;
    risk=.12*space+1.35*max(0,close-1)+max(0,adj-1)*4;
    risk+=max(0,pack-4)*1.2;
    if(open==0)risk+=8+2*close;
    if(open==1)risk+=1.35*close+1;
    if(open<3 && pack>=3)risk+=.6*(3-open)*pack;
    if(s.done==15 && !s.stun && !s.ch && king(s.b,p)<=2)risk+=max(0,3-open)*1.2;
    if(s.ch && s.done==15 && s.ch==line(s.b,p)){
        int u=abs(s.ch)==1?W:1,esc=0;
        for(int q:{p-u,p+u})if(s.floor(q)&&!occ[q])esc++;
        if(esc<=1)risk+=esc?8+pack:76;
    }
    // A dodge can fail if an enemy reaches its destination one beat earlier
    // than predicted. Prefer escape squares outside plausible enemy reach.
    if(s.ch&&s.done==15&&!a.im&&line(s.b,p)==s.ch){
        int u=abs(s.ch)==1?W:1,esc=0,fragile=0;
        for(int q:{p-u,p+u}){
            if(!s.floor(q)||occ[q])continue;
            esc++;
            if(depth<=3){
                for(int i=0;i<root.n;i++){
                    auto& e=root.mobs[i];
                    if(e.cd>=depth||e.head)continue;
                    if(dist(e.p,q)<=min(depth,2)||(e.k==SPECTER&&king(e.p,q)<=min(depth,2))){fragile++;break;}
                }
            }
        }
        if(depth<=3&&!esc){
            int stable=0;
            for(int q=s.b+s.ch;q!=p;q+=s.ch)if(occ[q]>0){
                int i=occ[q]-1;
                if(i<root.n&&root.mobs[i].p==q)stable++;
            }
            if(!stable)risk+=240;
        }
        if(esc&&esc==fragile)risk+=esc==1?(depth==1?188:68):20;
        else if(esc==1)risk+=6;
    }
    if(a.ice)risk+=37;
    if(s.done==15 && !s.stun){
        int edge=min({X(p),18-X(p),Y(p),14-Y(p)});
        if(edge==0 && (close||pack>=2)){
            risk+=10+5*close+6*max(0,2-open);
            if(s.gate && open<=1)risk+=24;
        }
        if(edge<=2 && pack>=4){
            risk+=(3-edge)*(2+max(0,2-open)*3);
            if(adj>=2)risk+=6;
        }
        if(pack>=5 && open<2)risk+=12;
    }
    if(p==s.b+U||p==s.b+D||p==s.b+L||p==s.b+R)risk+=.5;
    if(Y(p)==0||Y(p)==14||X(p)==0||X(p)==18)risk+=15+min(5,pack)*2;
    int coffin=min(abs(X(p)-1),abs(X(p)-17))+min(abs(Y(p)-1),abs(Y(p)-13));
    if((s.t-1)%8==0 && coffin<=3)risk+=8*(4-coffin);
    if(open<=1&&coffin<=2)risk+=15;
    if(pack>=3&&coffin<=4)risk+=(5-coffin)*2.8;
    if(pack>=4&&open<=2)risk+=3.5;
    int ago=turn-when[p][s.b];
    double repeat=(last[p]?max(0,9-(turn-last[p]))*.35:0)+min(12,vis[p])*.9;
    if(when[p][s.b] && ago<20)repeat+=(20-ago)*.8;
    double stage=1;
    if(root.done!=15){
        if(turn>=70)stage=2.0;
        if(turn>=95)stage=3.5;
    }else if(turn-since>26)stage=1.6;
    if(limit-turn<root.bhp*29)stage=max(stage,2.0);
    if(limit-turn<root.bhp*22)stage=max(stage,3.0);
    if(threats>=8&&turn-since<18&&root.done==15&&root.gong>0&&limit-turn>root.bhp*29)stage=.56;
    if(depth<=2 && !a.im && !a.ice){
        for(int i=0;i<root.n;i++){
            const Mob& e=root.mobs[i];
            if(e.k!=DRAGON||e.special>depth||e.ice||e.skill||s.mobs[i].hp<=0)continue;
            auto z=rel(e.p,p);
            if(abs(z.y)<=abs(z.x)+1 && abs(z.x)<=4 && king(e.p,p)<=4){
                risk+=5+(s.done==15&&s.ch?72:0);
                if(open<=2)risk+=12;
            }
        }
    }
    if(s.done!=15 && s.ch&&s.b+s.ch==p && open<=1)risk+=25;
    if(s.done==15&&open<=1&&close>0)risk+=6;
    if(s.done==15&&!s.stun&&king(s.b,p)<=2&&open<2)risk+=9;
    if(s.done==15&&s.gate&&s.ch&&king(s.b,p)<=2&&pack>1)risk+=4;
    if(s.newHits&&root.bhp>power[0]&&s.bhp>0){
        if(open<=1)risk+=22;
        if(Y(p)==0||Y(p)==14||X(p)==0||X(p)==18)risk+=13;
        if(pack>=3)risk+=7+min(6,pack)*2;
    }
    double adjust=0;
    if(root.done!=15){
        int left=turn-since;
        double bonus=turn<68?94:turn<86?64:25;
        adjust+=bonus*s.saved;
        if(left>=26 || turn>=76)stage=max(stage,1.8);
        if(left>=39 || turn>=97)stage=max(stage,3.3);
        if(left>=48 || turn>=105)stage=max(stage,5.2);
        int edge=min(min(X(p)-1,17-X(p)),min(Y(p)-1,13-Y(p)));
        if(pack>=2 && edge<=1)risk+=.5*(2-edge)*min(pack,5);
        if(threats>=6 && (X(p)<=2||X(p)>=16)&&(Y(p)<=2||Y(p)>=12))risk+=9;
        if(left>=25)repeat+=min(vis[p],25)*2;
        if(popcount((unsigned)root.done)>=2 && root.target>=0 && root.target<4 && p==bell[root.target]+U)risk+=12;
        if(coffin<=3&&threats>=4)risk+=5*(4-coffin);
    }
    double score=stage*obj+adjust+fight*(root.done==15?(threats>=6?1.9:1.25):2.05)-danger-space*.49-repeat-10*a.ice;
    return score;
}
int choose(const State& root){
    const int p=root.a[0].p;
    if(root.a[0].ice)return 4;
    // Reserve the throw for the finishing blow. The next room restores
    // the dagger at the entry square if the lead arrives empty-handed.
    if(root.stun&&root.bhp<=power[0]&&line(p,root.b)){
        for(int d=0;d<4;d++)if(dirs[d]==line(p,root.b))return dist(p,root.b)==1?d:d+5;
    }
    if(turn==1 || root.done!=old.done || root.gate!=old.gate || root.bhp!=old.bhp){
        memset(last,0,sizeof last);memset(vis,0,sizeof vis);memset(when,0,sizeof when);since=turn;
    }
    if(root.a[0].p==old.a[0].p && root.b==old.b && root.done==old.done)idle++;else idle=0;
    vis[p]++;last[p]=when[p][root.b]=turn;
    startFight=0;threats=0;
    for(int i=0;i<root.n;i++){
        const auto& u=root.mobs[i];
        if(u.hp>0&&!u.head){startFight+=mobValue(u)+1.8*u.hp;threats++;}
    }
    int depthLimit=root.done==15?12:15;
    int width=root.done==15?178:207;
    if(turn-since>=23){depthLimit+=3;width*=2;}
    if(root.a[0].hp<=4)width+=50;
    if(root.done==15&&threats>=5&&root.gate){width+=50;depthLimit+=2;}
    if(root.done==15&&!root.stun&&threats>=9){width+=100;depthLimit+=2;}
    if(threats>=8){depthLimit+=2;width=min(MAXW,width+86);}
    width=min(width,MAXW);
    if(root.stun)depthLimit=min(depthLimit,root.stun+6);
    depthLimit=min(depthLimit,limit-turn+1);
    int best=4,count=1;
    double bestWin=-1e20;
    int winStep=999;
    ranks[0]={0,0};
    buf[0][0]={root,0,4};
    int cur[MAXW];cur[0]=0;
    for(int d=1;d<=depthLimit;d++){
        int size=0;
        ++epoch;
        Node *src=buf[(d-1)&1],*dst=buf[d&1];
        for(int k=0;k<count;k++){
            auto& parent=src[cur[k]];
            auto& s=parent.s;
            int from=s.a[0].ice?4:0;
            int end=s.items?11:5;
            if(s.stun&&!s.a[0].ice&&s.bhp<=power[0]&&line(s.a[0].p,s.b)&&(limit-turn<16||s.a[0].hp>=root.a[0].hp)){
                double v=parent.cost-d*10;
                if(v>bestWin){bestWin=v;winStep=d;best=parent.first;}
                continue;
            }
            int safe=0,wrote[7],nw=0;
            for(int a=from;a<end;a++){
                if(a==5)a=9;
                State t=s;
                if(!model.step(t,a))continue;
                int first=d==1?a:parent.first;
                if(t.a[0].hp<=0)continue;
                if(t.a[0].hp==s.a[0].hp&&!t.a[0].ice)safe++;
                if(t.bhp<=0){
                    if(limit-turn>=16&&t.a[0].hp<root.a[0].hp)continue;
                    double v=parent.cost-d*10;
                    if(v>bestWin){bestWin=v;winStep=d;best=first;}
                    continue;
                }
                uint32_t key;
                double risk;
                double value=eval(t,root,d,key,risk);
                double path=parent.cost+value*.14-risk*(d<4?1.6:.55);
                if(d==1&&a==4&&idle>=2&&turn-since>8)path-=min(2550,120*(idle-1));
                if(d==1&&turn-since>40&&root.done!=15&&vis[t.a[0].p]>6)path-=min(1550,vis[t.a[0].p]*24);
                double total=value+path;
                int h=scatter(key)&65535;
                int l;
                if(stamp[h]!=epoch){stamp[h]=epoch;l=slot[h]=size++;}
                else {l=slot[h];if(ranks[l].value>=total)continue;}
                dst[l]={t,path,first};
                ranks[l]={total,l};
                wrote[nw++]=l;
            }
            if(d>=2&&d<=6&&safe<=2&&s.done==15){
                double loss=(safe==0?23:safe==1?12:4)*(d<5?1:.5);
                for(int v=0;v<nw;v++){
                    int l=wrote[v];bool duplicate=false;
                    for(int j=v+1;j<nw;j++)if(wrote[j]==l)duplicate=true;
                    if(!duplicate){dst[l].cost-=loss;ranks[l].value-=loss;}
                }
            }
        }
        if(!size || winStep<999)break;
        count=min(width,size);
        if(count<size)nth_element(ranks,ranks+count,ranks+size);
        int z=0;
        for(int k=0;k<count;k++){
            cur[k]=ranks[k].idx;
            if(ranks[k]<ranks[z])z=k;
        }
        best=dst[cur[z]].first;
        if(elapsed()>47000)break;
    }
    return best;
}
int play(const json& j){
    State s{};
    s.readTurn(j,pred,old);
    int move=choose(s);
    old=s;pred=s;
    model.step(pred,move);
    return move;
}
}
namespace duet {
int start,completed,phase,goal[2],lute;
int finale,bAt,nextCast,summon;
int blast[N],frost[N],reverseAt;
int dAt,dAt2,dc,dc2,wind,iceAt,blastAt,blastCenter;

int bomb,bombAt,crossWho;
int openAt[N];
Mob release[6];
int incoming;
int burn[N],seenFire[N],scorch[N],seenScorch[N];
int cycle(int t){return (t-start+1)&15;}

// Reverse BFS over (lead square, partner square, beat modulo 16). Both
// assignments of heroes to buttons are valid. Use the empty-room distance
// to guide the tactical search through combat and time-dependent hazards.
struct Route {
    static constexpr int cells=166,Q=cells*cells;
    int id[N],point[cells],size=0,aa,bb;
    struct In {int idx[2],n;};
    In pred[cells][4];
    unsigned char cost[Q*16];
    int q[Q*16];
    int lookup(int x,int y,int t)const{
        return cost[cycle(t)*Q+id[x]*cells+id[y]];
    }
    void build(){
        if(aa==goal[0]&&bb==goal[1])return;
        aa=goal[0];bb=goal[1];
        memset(id,0,sizeof id);size=0;
        memset(pred,0,sizeof pred);
        for(int y=1;y<=9;y++)for(int x=1;x<=17;x++){
            int p=pos(x,y);
            if(tile[p]=='.'){id[p]=++size;point[size]=p;}
        }
        for(int i=1;i<=size;i++)for(int j=0;j<4;j++){
            int v=id[point[i]+dirs[j]];
            auto& m=pred[v?v:i][j];
            m.idx[m.n++]=i;
        }
        int n=0;
        memset(cost,255,sizeof cost);
        int a=id[aa],b=id[bb];
        if(!a||!b||a==b)return;
        for(int i=0;i<16;i++){
            cost[q[n++]=i*Q+a*cells+b]=0;
            cost[q[n++]=i*Q+b*cells+a]=0;
        }
        for(int i=0;i<n;i++){
            int v=q[i],x=(v%Q)/cells,y=v%cells;
            int h=(v/Q+15)&15,off=h*Q;
            bool inv=((h-12)&15)<6;
            int c=cost[v]+1;
            if(c>=60)break;
            int w=off+x*cells+y;
            if(cost[w]==255){cost[w]=c;q[n++]=w;}
            for(int j=0;j<4;j++){
                auto& u=pred[x][j];
                auto& z=pred[y][inv?j^2:j];
                for(int k=0;k<u.n;k++)for(int l=0;l<z.n;l++){
                    int f=u.idx[k],g=z.idx[l];
                    if(f==g||(f==y&&g==x))continue;
                    int v2=off+f*cells+g;
                    if(cost[v2]==255){cost[v2]=c;q[n++]=v2;}
                }
            }
        }
    }
} route;

struct State:Board {
    int got,fire,fire2,ignite,armed,armed2;
    int mark,mark2,uncertain;
    bool floor(int p)const{return tile[p]=='.'||(tile[p]=='S' && openAt[p] && t>openAt[p]);}
    void killed(Mob&){}
    void smash(int){}
    bool onFire(int p,bool player=true)const{
        if((player?burn[p]:scorch[p])>=t)return true;
        if(phase==2&&fire&&t>=ignite&&t<ignite+8&&(dist(p,fire)<=1||dist(p,fire2)<=1))return true;
        if(fire && t>=ignite && t<ignite+6 && dist(p,fire)<=1)return true;
        return false;
    }
    void readTurn(const json& j,const State& prev,const State& old){
        read(j,prev,old,true);
        for(int i=0;i<n;i++)if(mobs[i].k==KN)mobs[i].cd=0;
        for(auto& u:j["events"]){
            if(u.contains("enemy")&&u["type"]=="ENEMY_SHIELD_BLOCKED"){
                int v=index(u["enemy"].get<int>());
                if(v>=0&&mobs[v].k==ARM)mobs[v].cd=0;
            }
            if(u.contains("enemy")&&(u["type"]=="MAGE_WIND"||u["type"]=="PLAYER_DAMAGED"||u["type"]=="DAMAGE_BLOCKED")){
                int v=index(u["enemy"].get<int>());
                if(v>=0){
                    Mob& e=mobs[v];
                    if(!e.head&&(e.k==MAGE||e.k==ARM||e.k==SK||e.k==SPECTER||e.k==DOG))e.cd=1;
                }
            }
        }
        auto& en=j["encounter"];
        phase=j["phase"];completed=en["completed"];
        lute=en["lute"].contains("x")?loc(en["lute"]):pos(9,3);
        armed=j["players"][0]["weapon"]=="golden_lute";
        if(phase==2&&(!finale||old.bhp!=bhp)){
            if(!finale)finale=turn;
            bAt=turn+1;nextCast=turn+6;
        }
        goal[0]=goal[1]=0;
        if(en["buttons"].size()){
            auto& g=en["buttons"][0]["tiles"];
            goal[0]=loc(g[0]);goal[1]=loc(g[1]);
            route.build();
        }
        bomb=0;incoming=0;
        memset(openAt,0,sizeof openAt);
        if(en.contains("stage_bomb")){
            const auto& fuse=en["stage_bomb"];
            bomb=loc(fuse["pos"]);bombAt=fuse["resolves_on"];
            if(completed<=3){
                for(int y=completed==3?5:2;y<=5;y++)for(int x=X(bomb)-1;x<=X(bomb)+1;x++){
                    openAt[pos(x,y)]=bombAt;
                }
                for(auto& e:j["enemies"]){
                    if(incoming>=6||!openAt[loc(e)]||!e.value("invulnerable",false))continue;
                    Mob& v=release[incoming++];v={};v.p=loc(e);v.id=e.at("id").get<int>();
                    v.k=kind(e["kind"]);v.mx=v.hp=e.at("hp").get<int>();
                }
            }
        }
        const auto& boss=j["enemies"][0];
        auto te=boss.value("telegraph","");
        crossWho=-1;
        if(te=="CROSS_FIRE_LOCKED"||te=="CROSS_FIRE"){
            const auto& z=boss["telegraph_data"];
            crossWho=z.value("player","")=="partner";
            if(te=="CROSS_FIRE_LOCKED"){fire=loc(z["target"]);ignite=z["resolves_on"];}
        }
        summon=0;reverseAt=0;dAt=0;dAt2=0;iceAt=0;blastAt=0;
        memset(blast,0,sizeof blast);memset(frost,0,sizeof frost);
        if(phase==2){
            if(en.contains("field_warning")){
                const auto& f=en["field_warning"];int t0=f.value("resolves_on",turn);
                if(f["kind"]=="CROSS_FIRE"&&f.contains("centers")){
                    fire=loc(f["centers"][0]);fire2=loc(f["centers"][1]);ignite=t0;
                }
                if(f["kind"]=="REVERSE")reverseAt=t0;
                if(f["kind"]=="ICE"&&f.contains("cells"))for(auto& u:f["cells"])frost[loc(u)]=t0;
            }
            if(boss.contains("telegraph_data")){
                const auto& g=boss["telegraph_data"];
                int t0=g.value("resolves_on",turn);
                if(g.contains("cells"))for(auto& u:g["cells"])blast[loc(u)]=t0;
                if(te=="DISSONANCE"){
                    dAt=g["lead_resolves_on"];dAt2=g["partner_resolves_on"];
                    dc=loc(g["lead_center"]);dc2=loc(g["partner_center"]);wind=direction(g["wind_dir"]);
                }
                if(te=="ICE")iceAt=t0;
                if(te=="SUMMON")summon=t0;
                if(te=="PURPLE_BLAST"){
                    blastAt=t0;
                    // The shield can be pushed after the blast was locked.
                    blastCenter=g.contains("from")?loc(g["from"]):b;
                }
                bAt=max(t0,dAt2)+1;nextCast=bAt+6;
            }
        }
        for(auto& e:j["effects"])if(e["kind"]=="FIRE"){
            int p=loc(e);
            if(e.value("players_only",false)){
                if(seenFire[p]!=turn-1||old.bhp!=bhp||king(old.b,b)>1)burn[p]=turn+6;
                seenFire[p]=turn;
            }else{
                if(seenScorch[p]!=turn-1)scorch[p]=turn+(phase==1?4:6);
                seenScorch[p]=turn;
            }
        }
        for(int i=0;i<N;i++){
            if(seenFire[i]!=turn)burn[i]=0;
            if(seenScorch[i]!=turn)scorch[i]=0;
            burn[i]=max(burn[i],scorch[i]);
        }
    }
};
struct Model:Arena {
    void conductor(State& s){
        if(s.t<bAt || s.t>=nextCast || (s.t-bAt)%2)return;
        int h=s.nearest(s.b);
        auto& a=s.a[h];
        if(king(s.b,a.p)==1){
            a.hurt(3,h);
            return;
        }
        bool away=sq(s.b,a.p)<=16;
        int best=s.b,score=-1000;
        for(int d:{R,L,D,U,D+R,D+L,U+R,U+L}){
            int p=s.b+d;
            if(!empty(s,p))continue;
            int v=sq(p,a.p)*(away?1:-1);
            if(v>score){score=v;best=p;}
        }
        moveBoss(s,best);
    }
    bool step(State& s,int act){
        setup(s);
        int np[2];int d=dirs[act];

        for(int i=0;i<2;i++)prior[i]=np[i]=s.a[i].p;
        for(int i=0;i<2;i++){
            auto& a=s.a[i];
            if(!d||a.ice)continue;
            if(a.grab){a.grab=max(0,a.grab-power[i]);continue;}
            int u=a.inv?-d:d;
            int p=a.p+u;
            if(occ[p]>0){
                Mob& e=s.mobs[occ[p]-1];
                if(!s.armed||i==1)hit(s,e,power[i],u);
            }else if(!occ[p]&&s.floor(p)){
                np[i]=p;
            }
        }
        if(np[0]==np[1]||(np[0]==prior[1]&&np[1]==prior[0])){
            np[0]=prior[0];np[1]=prior[1];
        }
        if(phase==2&&!s.armed&&np[1]==lute)np[1]=prior[1];
        s.a[0].p=np[0];s.a[1].p=np[1];
        if(!s.got && goal[0] && ((np[0]==goal[0]&&np[1]==goal[1])||(np[0]==goal[1]&&np[1]==goal[0])))s.got=s.t;
        if(phase==2){
            music(s,prior[0],np[0]);
            if(s.bhp<=0){s.t++;return true;}
            if(np[0]==lute&&!s.armed){s.armed=true;s.armed2=s.t;}
        }
        if(phase==1 && cycle(s.t)==2){
            s.fire=np[crossWho==1?1:0];s.ignite=s.t+2;
        }
        if(phase==2 && (s.t-finale)%16==12){
            s.fire=prior[0];s.fire2=prior[1];s.ignite=s.t+1;
        }
        if(phase==2 && !s.got){
            conductor(s);
            auto& a=s.a[0];auto& b=s.a[1];
            // Before the cast is public, leave room to run two squares
            // from a possible lead mark and to compensate for partner wind.
            if(s.t==nextCast&&min(king(a.p,s.b),king(b.p,s.b))>2){
                s.mark=a.p;s.mark2=b.p;
            }
            if(s.t==dAt){
                if(king(a.p,dc)<=1)a.hurt(4,0);
                for(int i=0;i<2&&!b.grab;i++){
                    if(!empty(s,b.p+wind))break;
                    b.p+=wind;
                }
            }
            if(s.t==dAt2&&king(b.p,dc2)>1)b.hurt(4,1);
            if(s.mark){
                if(s.t==nextCast+2){
                    if(king(a.p,s.mark)<=1&&!a.im)s.uncertain+=a.hp<=4?910:350;
                    int u=rel(s.b,s.mark2).dom;
                    for(int i=0;i<2&&!b.grab&&empty(s,b.p+u);i++)b.p+=u;
                }
                if(s.t==nextCast+3 && !b.im && king(b.p,s.mark2)>1)s.uncertain+=b.hp<=4?860:280;
            }
            for(int i=0;i<2;i++){
                auto& pl=s.a[i];
                if(s.t==blastAt&&king(pl.p,blastCenter)<=2)pl.hurt(6,i);
                if(s.t==iceAt){
                    auto z=rel(pl.p,s.b);
                    if(z.king<=5 && abs(z.x)!=abs(z.y))pl.ice=5;
                }
            }
        }
        monsters(s,s.n,prior[0]);
        for(int i=0;i<2;i++){
            Player& a=s.a[i];
            if(bomb&&s.t==bombAt&&king(a.p,bomb)<=1)a.hurt(5,i);
            if(s.onFire(a.p))a.hurt(1,i);
            if(blast[a.p]==s.t)a.hurt(5,i);
            if(frost[a.p]==s.t)a.ice=5;
            if(i==1&&((phase==1&&cycle(s.t)==11)||(phase==2&&(s.t-finale)%16==5)||reverseAt==s.t))a.inv=7;
            a.tick();
        }
        for(int i=0;i<s.n;i++){
            auto& e=s.mobs[i];
            if(e.hp>0 && s.onFire(e.p,false)){
                bool mount=e.k==KN;
                hit(s,e,1,0);
                if(mount)e.cd=1;
                if(e.hp==1 && !e.head && (e.k==SK || e.k==ARM) && e.mx>=2){
                    e.head=-e.f;e.k=SK;e.cd=0;
                }
            }
        }
        if(incoming&&s.t==bombAt){
            for(int i=0;i<incoming&&s.n<MAXE;i++){
                auto& e=s.mobs[s.n++];e=release[i];
                e.f=rel(e.p,s.a[s.nearest(e.p)].p).dom;
            }
        }
        s.t++;
        return s.a[0].hp>0&&s.a[1].hp>0;
    }
};
State old,pred;
Model model;
using ringer::Rank;
struct Node {State s;double path;int first;};
constexpr int MAXW=360;
Node buf[2][MAXW*5+1];
Rank rankList[MAXW*5+1];
int stamp[65536],slot[65536],epoch=0;
int goalSince,vis[N][N],lastPair[N][N],done=-1;
int mobscore(const Mob& e){
    if(e.hp<=0||e.head)return 0;
    if(e.k==MONKEY)return 12+e.hp*10;
    if(e.k==DOG)return 39;
    if(e.k==MINO||e.k==GREEN||e.k==RED||e.k==SPECTER)return 40+e.hp*6;
    if(e.k==KN)return 28+e.hp*7;
    if(e.k==ARM)return 16+e.hp*7;
    if(e.k==MAGE)return 22+e.hp*6;
    return 12+e.hp*5;
}
int hazard(const State& s,int p){
    int v=0;
    if(bomb&&s.t<=bombAt&&king(p,bomb)<=1)v+=8;
    if(s.ignite>s.t&&s.fire&&dist(p,s.fire)<=1)v+=5;
    if(s.onFire(p))v+=5;
    if(phase==1 && (cycle(s.t)==5||cycle(s.t)==13) && dist(p,pos(9,6))<=2)v+=3;
    return v;
}
int agent(int p,int q){return min(dist(p,goal[0])+dist(q,goal[1]),dist(p,goal[1])+dist(q,goal[0]));}
double eval(const State& s,const State& root,int d,double& path,uint32_t& key){
    int p=s.a[0].p,q=s.a[1].p;
    key=p*N+q;
    double damage=0,risk=0;
    for(int i=0;i<2;i++){
        auto& a=s.a[i];
        damage+=(root.a[i].hp-a.hp)*(phase==1?(i==0?285:225):(i==0?315:255)+max(0,6-a.hp)*32);
        risk+=a.grab*(i==0?10:7)+10*a.ice;
        if(d<=2)risk+=(root.a[i].hp-a.hp)*(d==1?87:30);
        risk+=hazard(s,a.p)*.6;
    }
    double value=-damage;
    int enemy=0,active=0,crowd[2]={},flank[2]={};
    uint32_t hash=0;
    for(int i=0;i<s.n;i++){
        auto& e=s.mobs[i];
        if(e.hp<=0||e.head)continue;
        enemy+=mobscore(e);
        active+=e.k!=OTHER;
        int r=min(dist(e.p,p),dist(e.p,q));
        if(phase==2 && e.k==SPECTER && !e.ice){
            for(int j=0;j<2;j++){
                int x=king(e.p,s.a[j].p);
                if(x<=3&&(j||!s.armed)){
                    risk+=(4-x)*3;
                    if(x==1)risk+=e.cd?6:18;
                    flank[j]++;
                }
            }
        }
        if(phase==2&&!s.armed&&e.k==RED&&e.skill==0&&e.special<=2){
            for(int j=0;j<2;j++)if(Y(e.p)==Y(s.a[j].p))risk+=6;
        }
        if(r<4){
            hash=hash*31+e.p+e.hp*11;
            risk+=(4-r)*.92;
            if(e.k!=OTHER){
                for(int j=0;j<2;j++)if(dist(e.p,s.a[j].p)<=3)crowd[j]++;
            }
            if(e.k==OTHER&&r==1){
                if(d==1&&!root.mobs[i].cd){
                    if(!root.a[0].im&&dist(e.p,p)==1)risk+=root.a[0].hp<=3?1550:510;
                    if(!root.a[1].im&&dist(e.p,q)==1)risk+=root.a[1].hp<=3?1300:450;
                }else risk+=10;
            }
            if((e.k==DOG||e.k==SPECTER)&&min(king(e.p,p),king(e.p,q))==1)risk+=e.cd?4:13;
            if(e.k==MAGE&&!e.cd&&r<=2)risk+=4;
            if(e.k==OTHER&&r==2)risk+=7;
        }
    }
    for(int i=0;i<2;i++){
        int m=s.a[i].p,open=0;
        for(int j:{R,L,U,D})if(s.floor(m+j)&&!occ[m+j]&&s.a[1-i].p!=m+j)open++;
        if(open<=1)risk+=(2-open)*(3.2*min(crowd[i],4)+1.2);
        if(phase==2 && s.got==s.t-1 && s.bhp>0){
            risk+=max(0,3-open)*(i?14:28);
            if(open<=1)risk+=i?35:56;
            if(crowd[i]>=2)risk+=(crowd[i]-1)*18;
        }
        if(phase==2 && open<=2 && (s.t==nextCast||s.t==nextCast+1))risk+=(3-open)*5;
        if(flank[i]&&open<=2)risk+=(3-open)*6;
        if(phase==2&&!s.armed){
            if(crowd[i]>=2 && open<3)risk+=2.5*(3-open);
            if(open<2)risk+=(2-open)*7.0;
            if(crowd[i]>=3)risk+=min(crowd[i]-2,5)*3.2;
        }
        if(open==2&&crowd[i]>2)risk+=2.5;
        if(crowd[i]>=3)risk+=(crowd[i]-2)*1.8;
        if(phase==1&&(cycle(s.t)==6||cycle(s.t)==14)){
            int x=dist(m,pos(9,6));
            if(completed>=1){
                if(x<=2)risk+=(3-x)*(completed>=2?29:16)*(i==0?1.1:1.0);
                if(x<=3)risk+=s.a[i].grab*23;
                if(x==3&&completed>=2)risk+=6;
            }else risk+=max(0,3-x)*4;
        }
    }
    if(phase==2){
        if(!s.got && s.t==nextCast+1 && !s.armed && !s.mark)risk+=45;
        if(!s.got&&summon&&s.t==summon+1){
            risk+=max(0,5-dist(q,s.b))*39;
            risk+=max(0,5-dist(p,s.b))*(s.armed?18:58);
            if(dist(p,s.b)<=2)risk+=75+crowd[0]*25;
            if(dist(q,s.b)<=2)risk+=66+crowd[1]*22;
        }
        if(dist(p,q)>4)risk+=(s.armed?1.1:.40)*(dist(p,q)-4);
        if(!s.armed&&dist(p,q)<=2&&crowd[0]+crowd[1]>=3)risk+=7;
        if(s.got==s.t-1&&s.bhp>0){
            risk+=max(0,active-1)*(s.bhp<=3?60:43);
            risk+=10*max(0,dist(p,q)-5);
        }
    }
    if(phase==2)hash=31*hash+5*s.b+s.mark+s.fire*11;
    key=(key*3+(ringer::scatter(hash)%3))*2+!!s.got;
    double obj=0;
    if(phase==2){
        if(s.got)obj=87-9*(s.got-turn);
        else if(!s.armed)obj=-118-18*dist(p,lute);
        else obj=-9*dist(p,s.b);
        if(s.armed2)obj+=37-3*(s.armed2-turn);
        if(s.bhp==0)obj+=470;
    }
    else if(s.got)obj=52-9*(s.got-turn);
    else if(goal[0]){
        int u=agent(p,q);
        int m=route.lookup(p,q,s.t);
        if(m>=60)m=20+u;
        obj=-9.4*m-u*.75;
    }else if(bomb){
        obj=-dist(p,pos(9,6))-.7*dist(q,pos(9,6));
    }else obj=-9*dist(p,lute);
    if(phase==2 && limit-turn<45*s.bhp)obj*=1.4;
    if(phase==1&&turn-goalSince>=35)obj*=1.5;
    if(phase==1&&completed<3&&!bomb&&s.got&&s.t==s.got+1){
        if(completed>=1&&turn-goalSince<29&&limit-turn>240){
            risk+=max(0,active-1)*40;
            if(active>0)risk+=completed==2?32:15;
            if(((start+4-s.got)&7)<=3)risk+=completed==2?32:14;
        }
    }
    // Clear pressure before the last switch. During the countdown, get
    // the lead close to the lute for the first beat after the collapse.
    if(phase==1&&completed>=3){
        int late=turn-goalSince;
        if(late<70)enemy=enemy*2;
        if(!bomb && s.got==s.t-1 && late<70 && limit-turn>184){
            int gap=((start+4-s.got)&7);
            double caution=late<42?1:(70-late)/28.0;
            risk+=caution*(min(3,active)*140+((gap<=3)?122:0));
            risk+=caution*(s.a[0].grab+s.a[1].grab)*30;
        }
        obj-=dist(p,lute)*(bomb||s.got?11:1.75);
        if(bomb&&s.t<=bombAt+1)risk+=1.8*dist(p,lute);
        if(bomb&&s.t==bombAt+1){
            int favor=dist(p,lute);
            if(favor==2&&Y(p)<=3)obj+=35;
            obj-=13*favor;
            if(favor==2&&Y(p)>3)obj-=12;
            risk+=min(7,dist(q,p))*2;
            if(favor>3)risk+=max(0,3-Y(p))*4;
            if(favor>3&&X(p)>=7&&X(p)<=11)risk+=5;
            risk+=16*(s.a[0].grab+s.a[1].grab);
        }
    }
    value+=obj-enemy-s.uncertain-9*(s.a[0].grab+s.a[1].grab)-15*(s.a[0].ice+s.a[1].ice);
    if(!s.got)value-=min(vis[p][q],9)*2+max(0,7-turn+lastPair[p][q]);
    path+=value*.10-risk*(d<=3?1.4:.5);
    return value+path;
}
int choose(const State& root){
    if(completed!=done){
        done=completed;goalSince=turn;
        memset(vis,0,sizeof vis);memset(lastPair,0,sizeof lastPair);
    }
    int p=root.a[0].p,q=root.a[1].p;
    vis[p][q]++;lastPair[p][q]=turn;
    int depth=bomb?5:10;
    int width=bomb?50:89;
    if(turn-goalSince>30||root.n>=5){width=164;depth=13;}
    if(phase==2){width=222;depth=11;}
    else if(completed>=1&&root.a[0].hp<=5){width=205;depth=13;}
    if(phase==2&&root.n>=10){width=307;depth=12;}
    if(phase==2&&!root.armed){width=356;depth=14;}
    if(bomb&&completed<=3){depth=11;width=156;}
    if(bomb&&completed==4){depth=bombAt-turn+4;width=98;}
    int best=4,count=1;
    buf[0][0]={root,0,4};
    int cur[MAXW];cur[0]=0;
    for(int d=1;d<=depth;d++){
        ++epoch;
        int size=0;
        auto src=buf[(d-1)&1],dst=buf[d&1];
        for(int i=0;i<count;i++){
            const auto& parent=src[cur[i]];
            int safe=0,wrote[5],nw=0;
            for(int a=0;a<5;a++){
                State s=parent.s;
                if(!model.step(s,a))continue;
                if(s.bhp<=0&&d==1)return a;
                if(s.a[0].hp>=parent.s.a[0].hp&&s.a[1].hp>=parent.s.a[1].hp)++safe;
                double path=parent.path;
                uint32_t key;
                double val=eval(s,root,d,path,key);
                int h=ringer::scatter(key)&65535;
                int l;
                if(stamp[h]!=epoch){stamp[h]=epoch;l=slot[h]=size++;}
                else {l=slot[h];if(rankList[l].value>=val)continue;}
                rankList[l]={val,l};
                dst[l]={s,path,(d==1?a:parent.first)};
                wrote[nw++]=l;
            }
            if(d>=2&&d<=6&&safe<=2){
                double loss=(phase==2?1:.5)*(safe==0?24:safe==1?15:5)*(d<=4?1:.6);
                for(int k=0;k<nw;k++){
                    int l=wrote[k];bool newer=false;
                    for(int j=k+1;j<nw;j++)if(l==wrote[j])newer=true;
                    if(!newer){dst[l].path-=loss;rankList[l].value-=loss;}
                }
            }
        }
        if(!size)break;
        count=min(size,width);
        if(size>count)nth_element(rankList,rankList+count,rankList+size);
        int top=0;
        for(int i=0;i<count;i++){
            cur[i]=rankList[i].idx;
            if(rankList[i]<rankList[top])top=i;
        }
        Node& w=dst[cur[top]];
        best=w.first;
        if(!w.s.bhp||(w.s.got&&w.s.t>=w.s.got+3)||elapsed()>50000)break;
    }
    return best;
}
int play(const json& j){
    if(!start)start=turn;
    int beat=turn-start+1;
    // Leave and recross the spawn square, then enter the hall together.
    if(beat<=7){
        constexpr int entry[]={2,1,0,1,0,0,0};
        return entry[beat-1];
    }
    State s{};
    s.readTurn(j,pred,old);
    int move=choose(s);
    pred=old=s;model.step(pred,move);
    return move;
}
}

int decide(const json& j){
    started=Clock::now();
    turn=j.at("turn_id");limit=j.at("max_beats");
    memset(tile,'#',sizeof tile);
    int y=0;
    for(auto& r:j["map"]){
        auto& str=r.get_ref<const string&>();
        int x=0;
        for(char c:str)tile[pos(x++,y)]=c;
        y++;
    }
    if(j["stage"]=="ringer")return ringer::play(j);
    return duet::play(j);
}
}
int main(){
    ios::sync_with_stdio(false);
    cin.tie(nullptr);
    bot::init();
    string line;
    while(getline(cin,line)){
        int turn=1,a=4;
        try{
            auto j=json::parse(line);
            turn=j.at("turn_id");
            a=bot::decide(j);
        }catch(const exception& e){cerr<<e.what()<<'\n';}
        cout<<"{\"turn_id\":"<<turn<<",\"action\":\""<<bot::action[a]<<"\"}\n"<<flush;
    }
    return 0;
}


