#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <iostream>
#include <limits>
#include <map>
#include <queue>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>
#include <nlohmann/json.hpp>
using namespace std;
using nlohmann::json;

// A padded row makes orthogonal offsets identical on both arenas.
constexpr int W=32,N=512;
constexpr int delta[5]={-W,1,W,-1,0};
const string acts[]={"UP","RIGHT","DOWN","LEFT","WAIT","THROW_UP","THROW_RIGHT","THROW_DOWN","THROW_LEFT","USE_ITEM","USE_ITEM_2","USE_BOMB"};
int pos(const json& a){return a.at("y").get<int>()*W+a.at("x").get<int>();}
int dist(int a,int b){return abs(a%W-b%W)+abs(a/W-b/W);}
int direction(int a,int b){
    if(a%W==b%W && a!=b)return a>b?0:2;
    if(a/W==b/W && a!=b)return a>b?3:1;
    return 4;
}
struct Enemy{
    int id,p,hp;
    string kind,tg;
    bool inv,stun;
    json data;
};
struct Player{
    int p,hp,maxhp,inv,ice,rev;
    string weapon;
    json items,slots;
};
struct Board{
    const json &t,&enc;
    int turn,phase;
    string stage;
    vector<string> rows;
    vector<Player> pl;
    vector<Enemy> enemies;
    array<int,N> occ;
    array<char,N> tile;
    Board(const json& t):t(t),enc(t.at("encounter")),turn(t.at("turn_id")),phase(t.at("phase")),stage(t.at("stage")),rows(t.at("map")){
        occ.fill(-1);tile.fill('#');
        for(int y=0;y<(int)rows.size();y++)
            for(int x=0;x<(int)rows[y].size();x++)
                tile[y*W+x]=rows[y][x];
        for(auto& e:t.at("players"))
            pl.push_back({pos(e),e["hp"],e["max_hp"],e["invulnerable_beats"],e["frozen_beats"],e["inverted_beats"],e["weapon"],e["items"],e["consumables"]});
        for(auto& e:t.at("enemies")){
            occ[pos(e)]=enemies.size();
            enemies.push_back({e["id"],pos(e),e["hp"],e["kind"],e.value("telegraph",string()),e.value("invulnerable",false),e.value("stunned",false),e.value("telegraph_data",json::object())});
        }
    }
};

// Shortest simultaneous input sequences on the current duet floor plan.
struct Pairs{
    vector<string> rows;
    array<int,N> ix;
    vector<int> cells;
    vector<array<int,4>> next;
    vector<vector<int>> pred,revPred;
    vector<unsigned char> cycleDis;
    vector<int> dis;
    array<int,3> key{-1,-1,-1};
    int count=0;
    int code(int a,int b)const{return ix[a]*count+ix[b];}
    void prepare(const Board& b){
        if(rows==b.rows)return;
        rows=b.rows;ix.fill(-1);cells.clear();
        for(int p=0;p<N;p++)if(b.tile[p]=='.'){ix[p]=cells.size();cells.push_back(p);}
        count=cells.size();next.resize(count*count);pred.assign(count*count,{});revPred.assign(count*count,{});cycleDis.clear();key[0]=-1;
        for(int a:cells)for(int z:cells)if(a!=z){
            int from=code(a,z);
            for(int d=0;d<4;d++){
                int na=a+delta[d],nz=z+delta[d];
                if(ix[na]<0)na=a;
                if(ix[nz]<0)nz=z;
                if(na==nz){na=a;nz=z;}
                int to=code(na,nz);next[from][d]=to;
                if(to!=from)pred[to].push_back(from);
                na=a+delta[d];nz=z-delta[d];
                if(ix[na]<0)na=a;
                if(ix[nz]<0)nz=z;
                if(na==nz||(na==z&&nz==a)){na=a;nz=z;}
                to=code(na,nz);if(to!=from)revPred[to].push_back(from);
            }
        }
    }
    void target(int type,int goal,int goal2){
        array<int,3> k{type,goal,goal2};if(key==k)return;key=k;cycleDis.clear();
        dis.assign(count*count,999);vector<int> queue;
        for(int a:cells)for(int b:cells)if(a!=b){
            bool match=type==0?((a==goal&&b==goal2)||(a==goal2&&b==goal)):
                type==1?(a/W<10&&b/W<10):type==2?a==goal:dist(a,goal)==1;
            if(match){int s=code(a,b);dis[s]=0;queue.push_back(s);}
        }
        for(size_t i=0;i<queue.size();i++){
            int s=queue[i];for(int n:pred[s])if(dis[n]>dis[s]+1){dis[n]=dis[s]+1;queue.push_back(n);}
        }
    }
    // Reverse BFS includes the partner inversion phase as part of each vertex.
    void periodic(){
        if(!cycleDis.empty())return;
        const int states=count*count;
        cycleDis.assign(16*states,255);
        vector<int> queue;queue.reserve(16*states);
        for(int s=0;s<states;s++)if(dis[s]==0){
            for(int a=0;a<16;a++){int k=states*a+s;cycleDis[k]=0;queue.push_back(k);}
        }
        for(size_t i=0;i<queue.size();i++){
            int k=queue[i],s=k%states,phase=(k/states+15)%16,offset=phase*states;
            int newDistance=cycleDis[k]+1;
            auto push=[&](int n){
                if(cycleDis[offset+n]==255){cycleDis[offset+n]=newDistance;queue.push_back(offset+n);}
            };
            push(s);
            auto& links=phase<6?revPred:pred;
            for(int n:links[s])push(n);
        }
    }

} pairsGraph;

enum Kind {SKELETON,MAGE,SHIELD,KNIGHT,HOUND,MONKEY,SPECTER,MINOTAUR,OGRE,DRAGON,BAT,OTHER};
enum Weapon {BASIC,BLADE,LUTE,FISTS,SPEAR,LONGSWORD,BROADSWORD,RAPIER,CAT,WHIP,FLAIL};
int weapon(const string& s){
    static const vector<string> names{"basic","blade","lute","fists","spear","longsword","broadsword","rapier","cat","whip","flail"};
    auto it=find(names.begin(),names.end(),s);
    if(it!=names.end())return it-names.begin();
    return s.find("lute")!=string::npos?LUTE:BASIC;
}
int kind(const string& s){
    if(s.find("KNIGHT")!=string::npos)return KNIGHT;
    if(s.find("MAGE")!=string::npos)return MAGE;
    if(s.find("ARMORED")!=string::npos)return SHIELD;
    if(s.find("SKELETON")!=string::npos)return SKELETON;
    if(s.find("MONKEY")!=string::npos)return MONKEY;
    if(s=="RIFT_SPECTER")return SPECTER;
    if(s.find("MINOTAUR")!=string::npos)return MINOTAUR;
    if(s=="OGRE")return OGRE;
    if(s.find("DRAGON")!=string::npos)return DRAGON;
    if(s=="HELLHOUND")return HOUND;
    if(s.find("BAT")!=string::npos)return BAT;
    return OTHER;
}
int vecDir(const json& j){
    int u=j.value("dx",j.value("x",0))+j.value("dy",j.value("y",0))*W;
    for(int d=0;d<4;d++)if(u==delta[d])return d;
    return 4;
}
int period(int k){
    return k==OGRE?4:(k==MINOTAUR||k==KNIGHT||k==MONKEY)?1:2;
}
constexpr int M=96,H=20;
struct Mob{
    short p=0;
    signed char hp=0,k=0,next=0,dir=4,head=4,charge=4,skill=4,face=4,grab=-1,ice=0,cd=0;
};
struct Hero{int p=0,hp=0,inv=0,ice=0,rev=0,wp=BASIC;};
struct State{
    Mob m[M];Hero h[2];
    int rings=0,broken=0,boss=0,bossDir=4,bossWait=0,bossHP=0,stun=0,gate=0;
    int mallet=-1,walk=0,phase=1,ringTarget=0;
    int ground=0,food=0,bombs=0,bombP=0,bombT=-1,condT=0;
    short prev[2]{},levelTurn=0,fireP[2]{-1,-1},castP[2]{-1,-1};
    signed char castD=4,skillType=0;float risk=0;
    bool hit=false;
};
struct Track{
    int p=0,dir=4,next=0,stunTo=0,skillAt=-100;
};
// Recover cooldowns from the public observation history for this game.
struct Memory{
    map<int,Track> track;
    array<int,N> fireEnd{};
    string stage;
    int marker=-1,progressAt=0,waveTurn=-999;
    array<float,N> visited{};
    int reverseAt=-999,lockAt=-999,condNext=0,condCast=0,oldBoss=0,finale=0,lastSkill=0;
    void update(const Board& b){
        if(b.stage!=stage){track.clear();fireEnd.fill(0);marker=-1;progressAt=b.turn;waveTurn=-999;visited.fill(0);stage=b.stage;reverseAt=-999;lockAt=-999;condNext=condCast=oldBoss=finale=lastSkill=0;}
        int progress=b.phase*100;
        if(b.stage=="ringer"){
            progress+=b.enc.value("armor_damage",0)*10;
            for(auto& bell:b.enc["bells"])progress+=bell.value("rung",false)||bell.value("broken",false);
            if(b.enc.contains("wake_gate"))progress+=b.enc["wake_gate"].value("kills",0)+30;
        }else{
            progress+=b.enc.value("completed",0)*10+b.enemies[0].hp;
            if(b.pl[0].weapon=="golden_lute")progress+=40;
        }
        if(progress!=marker){
            marker=progress;progressAt=b.turn;visited.fill(0);
        }
        for(auto& x:visited)x*=.97f;
        visited[b.pl[0].p]+=1;
        if(b.stage=="duet"){
            const auto& boss=b.enemies.front();
            for(auto& ev:b.t["events"])if(ev["type"]=="ENTRY_SEALED"){
                reverseAt=b.turn+3;waveTurn=b.turn+5;
            }
            if(b.phase==1 && waveTurn>0)for(auto& e:b.enemies)if(e.id>1&&!track.count(e.id)&&dist(e.p,6*W+9)==1)waveTurn=b.turn-1;
            if(b.phase==2){
                if(oldBoss!=boss.p)condNext=b.turn+1;
                for(auto& e:b.t["events"]){
                    string ty=e["type"];
                    if(ty=="CONDUCTOR_TELEPORT"){condNext=b.turn+1;condCast=b.turn+6;}
                    if(ty=="DUET_FINALE"){condNext=b.turn+1;condCast=b.turn+6;finale=b.turn;reverseAt=b.turn+5;}
                    if(e.value("source",string())=="CONDUCTOR_MELEE")condNext=b.turn+1;
                }
                if(!boss.tg.empty()){
                    lastSkill=boss.tg=="SUMMON"?1:boss.tg=="DISSONANCE"?2:3;
                    condNext=boss.data.value("partner_resolves_on",boss.data.value("resolves_on",b.turn))+1;
                    condCast=condNext+6;
                }
                while(condNext<b.turn)condNext+=2;
            }
            oldBoss=boss.p;
            if(boss.tg=="REVERSE")reverseAt=boss.data.value("resolves_on",b.turn);
            if(boss.tg=="CROSS_FIRE")lockAt=boss.data.value("resolves_on",b.turn);
        }
        for(auto& e:b.t["effects"])if(e["kind"]=="FIRE"){
            int p=pos(e);if(fireEnd[p]<b.turn)fireEnd[p]=b.turn+(b.phase==2?6:4);
        }
    }
} memory;
struct Arena{
    const Board& b;
    bool alternate=false;
    int np,nm=0,existing=0,armor[2]{},startWp=0,heal=0,cast=99;
    int order[M]{},priority[M]{},newMobs[4]{},bellKind[4]{};
    int id[M]{},attack[M]{},bornHp[M]{};
    bool solid[N]{};
    int bell[N]{},allBells=0,targBell=0,bellPos[4]{};
    int gong=0,inward=4,wend=-1,wrTarget=0;
    int duetType=0,goal=0,goal2=0;
    int fire[H][N]{},haz[H][N]{};
    int disT[2]{-1,-1},disP[2]{};
    int cycle=-1,lock=-99,ignite=-99,fireTarget=-1;
    int reverse=-999,windT=-1,windD=4,iceT=-1,iceOrigin=0,blastT=-1,blastP=0; bool blue[M]{},redDragon[M]{},redBat[M]{};
    State init;
    Arena(const Board& b):b(b),np(b.pl.size()){
        memory.update(b);
        for(int p=0;p<N;p++)solid[p]=b.tile[p]!='.';
        for(int i=0;i<np;i++){
            auto& p=b.pl[i];init.h[i]={p.p,p.hp,p.inv,p.ice,p.rev,weapon(p.weapon)};
            for(auto& it:p.items)armor[i]=max(armor[i],it=="armor"?1:it=="chainmail"?2:it=="platemail"?3:it=="heavyplate"?4:0);
        }
        startWp=init.h[0].wp;
        init.bombs=b.t["players"][0].value("bombs",0);
        if(!b.t["active_bombs"].empty()){
            auto& bomb=b.t["active_bombs"][0];init.bombT=bomb.value("resolves_on",0)-b.turn;init.bombP=pos(bomb);
        }
        if(b.pl[0].slots.size() && b.pl[0].slots[0].is_object()){
            string s=b.pl[0].slots[0].value("id",string());
            init.food=heal=s=="apple"?2:s=="cheese"?4:s=="chicken"?6:s=="ham"?8:0;
        }
        for(auto& g:b.t["ground_items"])if(g["kind"]=="WEAPON"){init.ground=pos(g);startWp=weapon(g["weapon"]);}
        const auto& boss=b.enemies[0];init.boss=boss.p;init.bossHP=boss.hp;
        for(size_t i=1;i<b.enemies.size();i++){
            const auto& e=b.enemies[i];
            if((e.inv&&e.kind!="RIFT_SPECTER")||e.kind=="BELL"||e.kind=="COFFIN"||nm+1>=M)continue;
            auto& j=b.t["enemies"][i];int a=++nm;
            auto& m=init.m[a];m.p=e.p;m.hp=e.hp;m.k=kind(e.kind);id[a]=e.id;bornHp[a]=e.hp;blue[a]=e.kind=="BLUE_DRAGON";redDragon[a]=e.kind=="RED_DRAGON";redBat[a]=e.kind=="RED_BAT";
            attack[a]=m.k==DRAGON?6:m.k==MINOTAUR?5:m.k==OGRE?4:e.kind.starts_with("BLACK")?4:e.kind.starts_with("YELLOW")?3:2;
            if(m.k==KNIGHT)attack[a]+=2;
            if((m.k==MAGE && !e.kind.starts_with("WHITE"))||(m.k==SHIELD&&e.kind.starts_with("BLACK")))attack[a]++;
            if(m.k==HOUND)attack[a]=3;
            if(e.kind=="GIANT_BAT")attack[a]=3;
            if(e.kind=="BAT")attack[a]=1;
            if(m.k==SPECTER)attack[a]=4;
            if(e.kind=="GREEN_DRAGON")attack[a]=4;
            if(e.kind=="RED_DRAGON")attack[a]=5;
            if(e.kind=="LIGHT_MINOTAUR")attack[a]=4;
            m.ice=j.value("frozen_beats",0);
            auto& tr=memory.track[e.id];int n=b.turn;
            if(!tr.p)tr.next=n+(np==1&&m.k==DRAGON);
            else if(tr.p!=m.p){
                tr.dir=direction(tr.p,m.p);tr.next=n-1+period(m.k);
            }
            for(auto& ev:b.t["events"])if(ev.value("enemy",-1)==e.id){
                string s=ev["type"];
                if(s=="PLAYER_DAMAGED"||s=="DAMAGE_BLOCKED"||s.starts_with("MAGE_WIND"))tr.next=n-1+period(m.k);
                if(s=="ENEMY_STUNNED")tr.stunTo=n+2;
                if(s=="ENEMY_SHIELD_BLOCKED")tr.next=n;
                if(s=="ENEMY_DISMOUNTED")tr.next=n+1;
                if(s=="SKILL"){tr.next=n+1;tr.skillAt=n-1;}
            }
            if(tr.next<n){
                if(m.k==MAGE||m.k==SKELETON)tr.next=n;
                else tr.next+=((n-tr.next+period(m.k)-1)/period(m.k))*period(m.k);
            }
            tr.p=m.p;m.cd=max(0,tr.skillAt+6-n);m.dir=tr.dir;m.next=max(tr.next,e.stun?max(n+1,tr.stunTo):n)-n;
            if(j.contains("headless_dir"))m.head=vecDir(j["headless_dir"]);
            if(j.contains("charge_dir"))m.charge=vecDir(j["charge_dir"]);
            if(j.contains("facing"))m.face=vecDir(j["facing"]);
            if(j.contains("grabbing"))m.grab=j["grabbing"]=="lead"?0:1;
            if(e.data.contains("direction")&&e.data.contains("resolves_on")){
                m.skill=vecDir(e.data["direction"]); m.next=max(0,e.data.value("resolves_on",n)-n);
            }
        }
        existing=nm;
        init.phase=b.phase;
        if(np==2)setupDuet();else setupRinger();
        for(int i=1;i<=nm;i++){
            order[i]=i;int k=init.m[i].k;
            if(i>existing){
                for(int j=0;j<4;j++)if(newMobs[j] && i>=newMobs[j]&&i<newMobs[j]+5)k=i==newMobs[j]?bellKind[j]:SKELETON;
            }
            priority[i]=k==DRAGON?100:(k==OGRE||k==MINOTAUR)?90:k==KNIGHT?80:k==SHIELD||k==MAGE?65+attack[i]:k==SPECTER?64:k==SKELETON?50+attack[i]:k==HOUND?45:10;
        }
        stable_sort(order+1,order+nm+1,[&](int i,int j){return priority[i]>priority[j];});
    }
    void cross(int p,int from,int duration){
        for(int d=0;d<5;d++){
            int v=p+delta[d];if(v<0||v>=N||solid[v])continue;
            for(int n=max(0,from);n<min(H,from+duration);n++)fire[n][v]=2;
        }
    }
    void setupDuet(){
        auto& enc=b.enc;auto& g=pairsGraph;g.prepare(b);init.condT=max(0,memory.condNext-b.turn);cast=memory.condCast-b.turn;
        if(!enc["entrance"]["done"].get<bool>()){
            auto& ts=enc["entrance"]["tiles"];goal=pos(ts[0]);goal2=pos(ts[1]);
        }else if(init.h[0].p/W>=10||init.h[1].p/W>=10){duetType=1;}
        else if(!enc["buttons"].empty()){
            auto& ts=enc["buttons"].back()["tiles"];goal=pos(ts[0]);goal2=pos(ts[1]);
        }else if(init.h[0].wp!=LUTE){duetType=2;goal=pos(enc["lute"]);}
        else {duetType=3;goal=init.boss;}
        if(duetType!=3)g.target(duetType,goal,goal2);
        if(b.phase==1 && duetType==0 && enc["entrance"]["done"].get<bool>() && memory.reverseAt>0){
            cycle=(b.turn-memory.reverseAt-1+1600)%16;
            g.periodic();
        }
        for(auto& e:b.t["effects"])if(e["kind"]=="FIRE"){
            int p=pos(e);
            for(int n=0;n<H&&b.turn+n<=memory.fireEnd[p];n++)fire[n][p]=max(fire[n][p],e.value("players_only",false)?1:2);
        }
        auto& boss=b.enemies[0];reverse=memory.reverseAt-b.turn;
        if(memory.reverseAt>0){
            if(reverse<0)reverse+=16*((-reverse+15)/16);
            int offset=b.phase==1?7:6;
            lock=(reverse+offset)%16;ignite=lock+2;
            if(b.phase==1&&boss.tg=="CROSS_FIRE")fireTarget=boss.data.value("player",string())=="partner";
        }
        if(boss.tg=="CROSS_FIRE_LOCKED" && boss.data.contains("target"))
            cross(pos(boss.data["target"]),boss.data.value("resolves_on",b.turn)-b.turn,6);
        if(enc.contains("field_warning")){
            auto& w=enc["field_warning"];int dt=w.value("resolves_on",b.turn)-b.turn;
            if(w.value("kind",string())=="REVERSE")reverse=dt;
            if(w.contains("centers"))for(auto& p:w["centers"])cross(pos(p),dt,8);
        }
        auto area=[&](int center,int dt,int radius,int power){
            if(dt<0||dt>=H)return;
            for(int p=0;p<N;p++)if(max(abs(center%W-p%W),abs(center/W-p/W))<=radius)haz[dt][p]=power;
        };
        if(boss.tg=="DISSONANCE"){
            auto& w=boss.data;
            windT=w.value("lead_resolves_on",0)-b.turn;windD=vecDir(w["wind_dir"]);
            disP[0]=pos(w["lead_center"]);disT[0]=windT;
            disP[1]=pos(w["partner_center"]);disT[1]=w.value("partner_resolves_on",0)-b.turn;
        }
        if(boss.tg=="PURPLE_BLAST"){blastP=boss.p;blastT=boss.data.value("resolves_on",0)-b.turn;}
        if(boss.tg=="ICE"){iceT=boss.data.value("resolves_on",0)-b.turn;iceOrigin=boss.p;}
        if(enc.contains("stage_bomb")){
            auto& bomb=enc["stage_bomb"];int t=bomb.value("resolves_on",b.turn)-b.turn;
            if(t>=0&&t<H)for(int p=0;p<N;p++)if(dist(p,pos(bomb["pos"]))<=2)haz[t][p]=4;
        }
    }
    void setupRinger(){
        auto& enc=b.enc;
        if(enc.contains("bells")){
            int i=0;for(auto& v:enc["bells"]){
                int p=pos(v);bell[p]=1<<i;bellKind[i]=kind(v.value("kind",string()));bellPos[i++]=p;allBells|=bell[p];
                if(b.phase==1&&!v.value("rung",false)&&!v.value("broken",false)&&nm+5<M){
                    newMobs[i-1]=nm+1;
                    for(int j=0;j<5;j++){int k=j?SKELETON:bellKind[i-1];++nm;attack[nm]=k==MINOTAUR?5:k==DRAGON?6:4;blue[nm]=k==DRAGON;}
                }
                if(v.value("rung",false)||v.value("broken",false))init.rings|=bell[p];
            }
            targBell=enc.value("target_bell",1);
            if(targBell>0&&targBell<=4)wrTarget=bellPos[targBell-1];
        }
        if(enc.contains("gong") && enc["gong"].contains("x")){
            gong=pos(enc["gong"]);inward=gong/W==0?2:gong%W==0?1:gong%W==int(b.rows[0].size())-1?3:0;
        }
        auto& boss=b.enemies[0];
        init.ringTarget=max(0,targBell-1);
        if(boss.tg=="MALLET_RAISED" && boss.data.contains("target")){
            int q=pos(boss.data["target"]);
            for(int i=0;i<4;i++)if(bellPos[i]==q)init.mallet=i;
        }
        auto& tr=memory.track[1];
        if(tr.p && tr.p!=boss.p)tr.next=b.turn+1;
        for(auto& ev:b.t["events"])if(ev["type"]=="RINGER_CHARGE" && boss.tg!="RINGER_CHARGING")tr.next=b.turn;
        tr.p=boss.p;init.walk=max(0,tr.next-b.turn);
        if(boss.tg=="RINGER_STUNNED")init.stun=boss.data.value("through_turn",b.turn)-b.turn+1;
        if(boss.data.contains("direction"))init.bossDir=vecDir(boss.data["direction"]);
        if(enc.contains("wake_gate"))init.gate=enc["wake_gate"].value("required",0)-enc["wake_gate"].value("kills",0);
    }

    using Occ=array<signed char,N>;
    void damage(State& s,int i,int amount)const{
        auto& h=s.h[i];if(h.inv>0)return;
        h.hp-=max(1,amount-armor[i]);h.inv=2;h.ice=0;
    }
    bool pass(int p,const State& s,const Occ& occ)const{
        return p>=0&&p<N&&(!solid[p]||(np==1&&(s.phase==2||((bell[p]&s.broken)!=0))&&b.tile[p]=='B'))&&!occ[p]&&p!=s.boss;
    }
    int who(int p,const State& s)const{return p==s.h[0].p?0:np==2&&p==s.h[1].p?1:-1;}
    void shift(Mob& m,int p,int index,Occ& occ)const{
        occ[m.p]=0;occ[p]=index;m.p=p;
    }
    void hitMob(State& s,Occ& occ,int ix,int d,int power,bool physical=true)const{
        auto& m=s.m[ix];
        if(m.k==SPECTER&&solid[m.p] && !(np==1&&bell[m.p]&&(s.phase==2||(s.broken&bell[m.p]))))return;
        if(physical && (m.k==KNIGHT || (m.k==SHIELD&&m.face==((d+2)%4)))){
            m.next=s.levelTurn+(m.k==KNIGHT?2:1);m.k=SHIELD;m.face=d;
            int to=m.p+delta[d];if(pass(to,s,occ)&&who(to,s)<0)shift(m,to,ix,occ);
            return;
        }
        m.hp-=power;if(power>0)m.ice=0;
        if(m.hp<=0){occ[m.p]=0;if(m.k==DRAGON||m.k==MINOTAUR||m.k==OGRE||m.k==SPECTER)s.gate=max(0,s.gate-1);}
        else if(m.hp==1&&(m.k==SKELETON||m.k==SHIELD)&&m.head==4){m.head=d;m.k=SKELETON;}
    }
    void ring(State& s,Occ& occ,int j,int count)const{
        int bit=1<<j;if(s.rings&bit)return;
        s.rings|=bit;int start=newMobs[j],p=bellPos[j];
        if(!start)return;
        for(int v=0;v<=count;v++){
            int ix=start+v;
            static constexpr int mini[]={W,-1,1,-W,-2*W,-W-1,-W+1};
            static constexpr int wave[]={-W,-1,1,W,-2*W,-W-1,-W+1,-2,2,W-1,W+1,2*W};
            const int* begin=v?wave:mini;int len=v?12:7;
            for(int z=0;z<len;z++){
                int n=p+begin[z];if(!pass(n,s,occ)||who(n,s)>=0)continue;
                auto& m=s.m[ix];m.k=v?SKELETON:bellKind[j];m.hp=v?3:m.k==MINOTAUR||m.k==OGRE?5:m.k==SPECTER?4:6;
                m.p=n;m.next=s.levelTurn+1+(m.k==DRAGON);occ[n]=ix;break;
            }
        }
    }
    bool strike(State& s,Occ& occ,int i,int from,int p,int d,int power)const{
        if(p<0||p>=N)return false;
        if(occ[p]){hitMob(s,occ,occ[p],d,power);return true;}
        if(p==s.boss){
            if(np==1 && s.stun>0 && power>0){s.hit=true;s.bossHP-=power;}
            return true;
        }
        if(np==1 && s.phase==1 && bell[p] && !(s.broken&bell[p])){
            if(dist(from,p)==1){for(int j=0;j<4;j++)if(bellPos[j]==p)ring(s,occ,j,2);}
            return true;
        }
        return b.tile[p]=='C';
    }
    int moveHero(State& s,Occ& occ,int i,int d)const{
        auto& h=s.h[i];int p=h.p;
        if(h.ice||d==4)return p;
        if(h.rev)d=(d+2)%4;
        if(occ[p] && s.m[occ[p]].grab==i){hitMob(s,occ,occ[p],d,h.wp==BLADE?2:1);return p;}
        int dp=delta[d],f=p+dp,side=delta[(d+1)%4],wp=h.wp;
        int power=wp==BLADE?2:wp==FISTS?0:1;
        bool can=pass(f,s,occ),hit=false;
        if(wp!=LUTE){
            hit=strike(s,occ,i,p,f,d,power);
            if(wp==SPEAR||wp==LONGSWORD||wp==RAPIER){
                if((can&&!hit)||(can&&wp==LONGSWORD)){
                    bool second=strike(s,occ,i,p,f+dp,d,power*(wp==RAPIER?2:1));
                    if(wp==RAPIER&&second && who(f,s)<0)return f;
                    hit|=second;
                }
            }else if(wp==WHIP||wp==CAT||wp==BROADSWORD||wp==FLAIL){
                for(int off:{-1,1,-2,2}){
                    if(abs(off)==2&&wp!=WHIP)break;
                    if(hit&&(wp==WHIP||wp==CAT))break;
                    hit|=strike(s,occ,i,p,f+off*side,d,power);
                }
                if(wp==FLAIL||wp==CAT)for(int sign:{-1,1})
                    if(!hit||wp==FLAIL)hit|=strike(s,occ,i,p,p+sign*side,d,power);
                if(wp==CAT&&hit&&can)return f;
            }
            if(hit)return p;
        }
        return can?f:p;
    }
    void moveMob(State& s,Occ& occ,int i,int t)const{
        auto& m=s.m[i];if(m.hp<=0||m.grab>=0)return;
        int p=m.p;
        int target=np==2&&dist(p,s.h[1].p)<dist(p,s.h[0].p);
        if(alternate && np==2 && abs(dist(p,s.h[0].p)-dist(p,s.h[1].p))<=1)
            target=squareDist(p,s.h[1].p)<squareDist(p,s.h[0].p);
        int q=s.h[target].p;
        if(m.ice>0){m.ice--;return;}
        if(m.head!=4){
            int n=p+delta[m.head];int j=who(n,s);
            if(j>=0)damage(s,j,attack[i]);
            else if(pass(n,s,occ))shift(m,n,i,occ);
            return;
        }
        if(m.k==BAT){
            if(redBat[i] || t>=m.next){
                m.next=t+(redBat[i]?1:2);
                for(int j=0;j<np;j++)if(!s.h[j].inv&&dist(m.p,s.h[j].p)==1)
                    s.risk+=0.24*max(1,attack[i]-armor[j]);
                int dir=alternate?(i+3*t+1)%4:(m.dir==4?(i+t)%4:m.dir);
                for(int k=0;k<4;k++){int d=(dir+k)%4,n=p+delta[d];
                    if(pass(n,s,occ)&&who(n,s)<0){shift(m,n,i,occ);m.dir=d;break;}}
            }
            return;
        }
        if(t<m.next)return;
        m.next=t+period(m.k);
        int dx=q%W-p%W,dy=q/W-p/W,xd=dx>0?1:3,yd=dy>0?2:0;
        int aligned=direction(p,q),len=dist(p,q);
        if(m.skill!=4){
            int range=m.k==DRAGON&&!blue[i]?20:3;
            auto inRange=[&](int loc){
                int vx=loc%W-p%W,vy=loc/W-p/W;
                int along=m.skill==0?-vy:m.skill==1?vx:m.skill==2?vy:-vx;
                int lateral=m.skill%2?abs(vy):abs(vx);
                return along>=1 && along<=range && lateral<=(blue[i]?along-1:0);
            };
            for(int j=0;j<np;j++)if(inRange(s.h[j].p)){
                if(blue[i])s.h[j].ice=5;else damage(s,j,5);
            }
            for(int j=1;j<=nm;j++)if(j!=i&&s.m[j].hp>0&&inRange(s.m[j].p)){
                if(blue[i])s.m[j].ice=4;else hitMob(s,occ,j,m.skill,5,false);
            }
            m.cd=t+6;
            m.skill=4;m.next=t+2;return;
        }
        if(m.k==OGRE && aligned<4 && len<=3){m.skill=aligned;m.next=t+1;return;}
        if(m.k==MINOTAUR && (m.charge!=4||aligned!=4)){
            if(m.charge==4)m.charge=aligned;
            int n=p+delta[m.charge],j=who(n,s);
            if(j>=0||!pass(n,s,occ)){if(j>=0)damage(s,j,attack[i]);m.charge=4;m.next=t+3;}
            else shift(m,n,i,occ);
            return;
        }
        if(m.k==MAGE && len==2 && aligned<4){
            int n=q-delta[aligned];
            if(armor[target]<4&&pass(n,s,occ)&&who(n,s)<0)s.h[target].p=n;
            else m.next=t+1;
            return;
        }
        auto step=[&](int n,int d){
            int j=who(n,s);
            if(j>=0){
                if(m.k==MONKEY){shift(m,n,i,occ);m.grab=j;m.hp=bornHp[i]==2?6:4;}
                else damage(s,j,attack[i]);
                m.face=d;return true;
            }
            bool ghostStep=m.k==SPECTER && n>0 && n<N && n%W>0 && n/W>0 && n%W<int(b.rows[0].size())-1 && n/W<int(b.rows.size())-1 && !occ[n] && n!=s.boss;
            if(!ghostStep&&!pass(n,s,occ))return false;
            shift(m,n,i,occ);m.dir=d;m.face=d;return true;
        };
        if((m.k==SPECTER||m.k==HOUND)&&dx&&dy)
            if(step(p+delta[xd]+delta[yd],4))return;
        int old=s.prev[target],ox=old%W-p%W,oy=old/W-p/W;
        int ds[]={direction(p,old),m.dir,abs(ox)>=abs(oy)?xd:yd,xd,yd};
        if(alternate){
            ds[0]=direction(p,old);
            ds[2]=abs(dx)>abs(dy)?xd:yd;
            if(m.k==HOUND||m.k==SPECTER)swap(ds[1],ds[2]);
        }
        bool stepped=false;
        for(int d:ds)if(d!=4 && dist(p+delta[d],q)<len && step(p+delta[d],d)){stepped=true;break;}
        if(!stepped && (m.k==MAGE||m.k==SKELETON))m.next=t+1;
        if(m.k==DRAGON&&(blue[i]||redDragon[i])&&t+1>=m.cd){
            int dir=direction(m.p,q),distance=dist(m.p,q);
            if(m.p/W==q/W && distance>0 && (!blue[i] || distance<=3)){m.skill=dir;m.next=t+1;}
        }
    }
    int chase8(const State& s,const Occ& occ,int p,int q)const{
        static constexpr int ds[]={-W,1,W,-1,-W-1,-W+1,W-1,W+1};
        auto cheb=[q](int n){return max(abs(q%W-n%W),abs(q/W-n/W));};
        int len=cheb(p);
        if(len>4){
            for(int v:ds){
                int n=p+v;if(pass(n,s,occ)&&who(n,s)<0&&cheb(n)<len)return n;
            }
        }
        int queue[N],first[N],h=0,end=1;bool seen[N]{};queue[0]=p;seen[p]=true;
        while(h<end){
            int v=queue[h++];
            for(int d:ds){
                int n=v+d;if(n==q)return v==p?p:first[v];
                if(!pass(n,s,occ)||seen[n]||who(n,s)>=0)continue;
                seen[n]=true;first[n]=v==p?n:first[v];queue[end++]=n;
            }
        }
        return p;
    }
    void warden(State& s,Occ& occ,int old,int t)const{
        if(s.bossHP<=0)return;
        if(s.bossWait>0){s.bossWait--;return;}
        if(s.stun>0){s.stun--;return;}
        auto& h=s.h[0];int q=h.p,p=s.boss;
        auto visible=[&](int q){
            int d=direction(p,q);if(d==4||dist(q,p)>6)return 4;
            for(int n=p+delta[d];n!=q;n+=delta[d])if(solid[n]||occ[n])return 4;
            return d;
        };
        int align=visible(q);if(align==4)align=visible(old);
        int d=s.bossDir;
        if(s.phase==1){
            if(s.mallet>=0){
                ring(s,occ,s.mallet,4);s.mallet=-1;return;
            }
            if(d==4&&align<4)d=align;
            if(d<4){
                int n=p+delta[d];
                if(n==q){damage(s,0,8);int to=q+delta[d];if(pass(to,s,occ))h.p=to;s.bossDir=4;}
                else if(n>=0&&n<N&&bell[n]&&!(bell[n]&s.broken)){s.rings|=bell[n];s.broken|=bell[n];s.bossDir=4;}
                else if(pass(n,s,occ)){s.boss=n;s.bossDir=d;}
                else {if(n>=0&&n<N&&occ[n])hitMob(s,occ,occ[n],d,8,false);s.bossDir=4;}
            }else if(t>=s.walk && s.rings!=allBells){
                s.walk=t+2;
                int i=s.ringTarget%4;while(s.rings&(1<<i))i=(i+1)%4;
                s.ringTarget=i;int target=bellPos[i]-W;
                if(p!=target)s.boss=chase8(s,occ,p,target);
                if(s.boss==target)s.mallet=i;
            }
            return;
        }
        if(d<4){
            s.bossDir=4;
            for(int n=p+delta[d];n>=0&&n<N;n+=delta[d]){
                if(n==gong && gong && !s.hit){s.boss=n;s.stun=4;break;}
                if(n==q){damage(s,0,8);break;}
                if(occ[n]){hitMob(s,occ,occ[n],d,8,false);break;}
                if(solid[n])break;
                s.boss=n;
            }
            return;
        }

        if(align<4){s.bossDir=align;return;}
        if(max(abs(p%W-q%W),abs(p/W-q/W))<=1){damage(s,0,4);return;}
        s.boss=chase8(s,occ,p,q);
    }
    static int squareDist(int a,int b){
        int x=a%W-b%W,y=a/W-b/W;return x*x+y*y;
    }
    bool iceRange(int p,int q)const{
        int x=abs(p%W-q%W),y=abs(p/W-q/W);
        return max(x,y)<=5 && 2*min(x,y)<=max(x,y);
    }
    void conductor(State& s,Occ& occ,int t)const{
        if(s.hit||b.phase!=2)return;
        if(t==cast){
            int close=min(squareDist(s.boss,s.h[0].p),squareDist(s.boss,s.h[1].p));
            if(close<=8)s.skillType=3;
            else s.skillType=memory.lastSkill==1?2:memory.lastSkill==2?1:4;
            s.castP[0]=s.h[0].p;s.castP[1]=s.h[1].p;
            int dx=s.h[1].p%W-s.boss%W,dy=s.h[1].p/W-s.boss/W;
            s.castD=abs(dx)>=abs(dy)?(dx>=0?1:3):(dy>=0?2:0);
            s.condT=cast+(s.skillType==2||s.skillType==4?4:3);
            return;
        }
        if(t<s.condT)return;
        s.condT=t+2;int p=s.boss;
        int j=squareDist(p,s.h[1].p)<squareDist(p,s.h[0].p);
        int q=s.h[j].p,len=squareDist(p,q);
        if(len<=2){damage(s,j,3);return;}
        int best=-9999,move=p;
        for(int dx=1;dx>=-1;dx--)for(int dy=1;dy>=-1;dy--){
            int n=p+dx+dy*W;
            if(!pass(n,s,occ)||who(n,s)>=0)continue;
            int v=squareDist(n,q)*(len>16?-1:1);
            if(v>best){best=v;move=n;}
        }
        s.boss=move;
    }
    // Player actions, scheduled effects, bosses and normal enemies share one beat.
    void advance(State& s,int action,int t)const{
        s.levelTurn=t;for(int i=0;i<np;i++)s.prev[i]=s.h[i].p;
        Occ occ{};for(int i=1;i<=nm;i++)if(s.m[i].hp>0)occ[s.m[i].p]=i;
        int a=s.h[0].p,z=s.h[1].p,na=a,nz=z;
        if(action<=4){
            na=moveHero(s,occ,0,action);
            if(np==2)nz=moveHero(s,occ,1,action);
            if(np==2 && (na==nz||(na==z&&nz==a))){na=a;nz=z;}
            if(np==2 && duetType==2 && nz==goal && z!=goal)nz=z;
        }else if(action==11){
            if(s.bombs>0&&s.bombT<0){s.bombs--;s.bombP=a;s.bombT=t+3;}
        }else if(action==9){
            if(s.food && !s.h[0].ice){s.h[0].hp=min(b.pl[0].maxhp,s.h[0].hp+s.food);s.food=0;}
        }else if(action>=5&&action<=8&&s.h[0].wp!=FISTS&&!s.h[0].ice){
            int d=action-5,p=a,power=s.h[0].wp==BLADE?2:1;
            while(true){
                int n=p+delta[d];
                if(n<0||n>=N)break;
                if(solid[n]){
                    if(n==s.boss && s.stun>0){s.hit=true;s.bossHP-=power;}
                    break;
                }
                p=n;
                if(occ[p]){hitMob(s,occ,occ[p],d,power);if(s.h[0].wp==SPEAR)break;}
                if(p==s.boss && s.stun>0){s.hit=true;s.bossHP-=power;}
            }
            s.h[0].wp=FISTS;s.ground=p;
        }
        s.h[0].p=na;s.h[1].p=nz;
        if(a!=na && na==s.ground){s.h[0].wp=startWp;s.ground=0;}
        if(np==2 && s.h[0].wp==LUTE && a!=na){
            if(!s.hit && (dist(na,s.boss)==1||dist(a,s.boss)==1)){s.hit=true;s.bossHP--;}
            for(int i=1;i<=nm;i++)if(s.m[i].hp>0&&(dist(a,s.m[i].p)==1||dist(na,s.m[i].p)==1))hitMob(s,occ,i,direction(dist(a,s.m[i].p)==1?a:na,s.m[i].p),1);
        }
        if(s.bombT==t){
            for(int i=0;i<np;i++)if(squareDist(s.h[i].p,s.bombP)<=2)damage(s,i,4);
            for(int i=1;i<=nm;i++)if(s.m[i].hp>0&&squareDist(s.m[i].p,s.bombP)<=2)hitMob(s,occ,i,2,4,false);
            s.bombT=-1;
        }
        if(s.bossHP<=0)return;
        int hBefore[2]={s.h[0].hp,s.h[1].hp};
        float possible[2]{};
        for(int i=1;i<=nm;i++){
            const auto& m=s.m[i];
            if(m.hp<=0||m.ice||m.grab>=0||m.next>t||m.head<4||m.skill<4||m.k==BAT||m.k==OGRE)continue;
            for(int j=0;j<np;j++)if(!s.h[j].inv){
                int p=s.h[j].p,dd=dist(m.p,p),md=max(abs(m.p%W-p%W),abs(m.p/W-p/W));
                if(dd!=1&&((m.k!=HOUND&&m.k!=SPECTER)||md!=1))continue;
                if(m.k==MINOTAUR && m.charge<4 && m.p+delta[m.charge]!=p)continue;
                float w=1;
                if(np==2 && dist(m.p,s.h[1-j].p)<dd)w=0.15f;
                else if(np==2 && dist(m.p,s.h[1-j].p)==dd)w=0.65f;
                float harm=m.k==MONKEY?1.5f:float(max(1,attack[i]-armor[j]));
                possible[j]=max(possible[j],w*harm);
            }
        }
        if(np==2&&t==lock){
            for(int j=0;j<2;j++)if(b.phase==2||fireTarget<0||j==fireTarget)s.fireP[j]=s.h[j].p;
        }
        auto dynamicFire=[&](int p){
            if(t<ignite||t>=ignite+(b.phase==2?8:6))return 0;
            int c=0;for(int j=0;j<2;j++)if(s.fireP[j]>=0&&dist(s.fireP[j],p)<=1)c++;
            if(!c)return 0;
            return (fireTarget>=0||c==2||b.phase==2)?2:1;
        };
        if(np==1){
            if(s.hit && s.stun>0){s.stun=0;s.bossWait=1;s.gate=2;s.bossDir=4;}
            warden(s,occ,a,t);
        }
        if(np==2 && b.phase==2){
            conductor(s,occ,t);
            if(!s.hit){
                for(int i=0;i<2;i++){
                    bool known=t==disT[i];
                    bool projected=s.castP[i]>=0 && (s.skillType==2||s.skillType==4) && t==cast+2+i;
                    if(known||projected){
                        int p=s.h[i].p,q=known?disP[i]:s.castP[i];
                        bool inside=max(abs(p%W-q%W),abs(p/W-q/W))<=1;
                        if(inside==(i==0)){
                            if(known||s.skillType==2)damage(s,i,4);
                            else if(!s.h[i].inv)s.risk+=0.5*max(1,4-armor[i]);
                        }
                    }
                    if(t==iceT && iceRange(s.h[i].p,iceOrigin))s.h[i].ice=5;
                    if(s.skillType==3 && t==cast+2 && iceRange(s.h[i].p,s.boss)){
                        s.h[i].ice=max(2,s.h[i].ice);
                        if(!s.h[i].inv && squareDist(s.h[i].p,s.boss)<=5)s.risk+=1.2;
                    }
                    if(t==blastT && max(abs(s.h[i].p%W-blastP%W),abs(s.h[i].p/W-blastP/W))<=2)damage(s,i,6);
                }
                if(t==iceT||t==blastT){
                    for(int j=1;j<=nm;j++)if(s.m[j].hp>0){
                        int p=s.m[j].p;
                        if(t==iceT && iceRange(p,iceOrigin))s.m[j].ice=5;
                        if(t==blastT && max(abs(p%W-blastP%W),abs(p/W-blastP/W))<=2)hitMob(s,occ,j,0,6,false);
                    }
                }
                bool futureWind=(s.skillType==2 || (alternate&&s.skillType==4)) && t==cast+2;
                if((t==windT||futureWind) && armor[1]<4){
                    for(int step=0;step<2;step++){
                        int n=s.h[1].p+delta[futureWind?s.castD:windD];
                        if(!pass(n,s,occ)||who(n,s)>=0)break;
                        s.h[1].p=n;
                    }
                }
            }
        }
        for(int k=1;k<=nm;k++)moveMob(s,occ,order[k],t);
        if(np==1&&s.phase==1&&s.rings==allBells){s.phase=2;s.bossDir=4;}
        for(int i=0;i<np;i++){
            auto& h=s.h[i];
            if(np==2 && b.phase==1 && memory.waveTurn>0){
                int since=b.turn+t-memory.waveTurn;
                int near=dist(h.p,6*W+9);
                if(since>=0 && since%8<=1 && near<=2 && !h.inv)
                    s.risk+=(3-near)*.27f;
            }
            int dyn=dynamicFire(h.p);
            if(fire[t][h.p]||dyn==2)damage(s,i,1);
            else if(dyn==1&&!h.inv)s.risk+=0.5;
            if(haz[t][h.p])damage(s,i,haz[t][h.p]);
            h.inv=max(0,h.inv-1);h.ice=max(0,h.ice-1);h.rev=max(0,h.rev-1);
        }
        if(np==2 && t==reverse)s.h[1].rev=6;
        for(int i=0;i<np;i++)s.risk+=0.38*max(0.f,possible[i]-(hBefore[i]-s.h[i].hp));
        if(np==2)for(int i=1;i<=nm;i++)
            if(s.m[i].hp>0&&(fire[t][s.m[i].p]==2||dynamicFire(s.m[i].p)==2))hitMob(s,occ,i,action<4?action:0,1,false);

    }
};

struct Node{
    State s;
    double val=0,path=0,score=0;
    int first=4;
    bool done=false;
    unsigned long long key=0;
};
struct Planner{
    Arena g;
    const Board& b;
    int depth,width;
    double stalled;
    bool finalPair,relay;
    vector<int> ranking;
    vector<unsigned char> space;
    static constexpr int SH=4096;
    array<unsigned long long,SH> keys{};array<int,SH> seen{};
    int gen=0;
    Planner(const Board& b):g(b),b(b),depth(b.stage=="ringer"?16:14),width(b.stage=="ringer"?108:78),
        stalled(min(2.,max(0,b.turn-memory.progressAt-23)/24.)),finalPair(g.np==2&&g.duetType==0&&b.enc["completed"]==3),relay(b.t.value("level",string())=="relay"),space(g.np==2?pairsGraph.count*pairsGraph.count:N*N,0){}
    int obj(const State& s)const{
        if(g.np==2){
            if(s.hit)return -6;
            if(g.duetType==3)return dist(s.h[0].p,s.boss)-1;
            if(g.duetType==2&&b.phase==1)return dist(s.h[0].p,g.goal);
            int ix=pairsGraph.code(s.h[0].p,s.h[1].p);
            if(g.cycle>=0){
                int turn=(g.cycle+s.levelTurn)%16;
                return min(80,int(pairsGraph.cycleDis[turn*pairsGraph.count*pairsGraph.count+ix]));
            }
            return min(80,pairsGraph.dis[ix]);
        }
        int a=s.h[0].p;
        if(b.phase==1){
            int best=30,num=0;
            for(int i=0;i<4;i++)if(!(s.rings&(1<<i))){
                num++;
                best=min(best,dist(a,g.bellPos[i])+(g.wrTarget==g.bellPos[i]?9:0));
            }
            if(!num)return 0;
            if(num==1 && g.wrTarget && !(s.rings&g.bell[g.wrTarget])){
                int waiting=dist(s.boss,g.wrTarget);
                if(waiting<=2 && !stalled)return 10+min(5,dist(a,g.wrTarget)/2);
                return 10+dist(a,g.wrTarget);
            }
            return num*10+best/2;
        }
        if(s.bossHP<=0)return -30;
        if(s.h[0].wp==FISTS&&s.ground && !(s.stun>0&&s.bossHP<=2))return 16+2*dist(a,s.ground);
        if(s.stun>0)return -10+dist(a,s.boss);
        if(s.gate>0){
            int best=30;
            for(int i=1;i<=g.nm;i++)if(s.m[i].hp>0 && (s.m[i].k==MINOTAUR||s.m[i].k==SPECTER||s.m[i].k==OGRE||s.m[i].k==DRAGON))
                best=min(best,dist(a,s.m[i].p)+int(s.m[i].hp));
            return 9*s.gate+best;
        }
        if(g.gong&&!s.hit){
            bool vertical=g.inward%2==0;
            int lateral=vertical?abs(s.boss%W-g.gong%W):abs(s.boss/W-g.gong/W);
            int aLat=vertical?abs(a%W-g.gong%W):abs(a/W-g.gong/W);
            int length=dist(s.boss,g.gong)-lateral;
            int front=dist(a,g.gong)-aLat;
            return min(14,dist(a,g.gong))+2*lateral + (front>=length?2:0) - (s.bossDir==((g.inward+2)%4)&&!lateral?4:0);
        }
        return 0;
    }
    bool goalReached(const State& s)const{
        if(g.np==2)return g.duetType==3?s.bossHP<=0:obj(s)==0;
        return s.bossHP<=0;
    }
    double value(const State& s)const{
        for(int j=0;j<g.np;j++)if(s.h[j].hp<=0)return -1400;
        if(s.bossHP<=0){
            if(relay && g.np==1)return 240+13*(s.h[0].hp+s.food)+s.bombs*6-min(18,int(s.levelTurn))*2;
            return 240+max(0,9-int(s.levelTurn))*12;
        }
        int objective=obj(s);
        double v=-objective*(1.+.9*stalled)-12.*s.risk;
        if(stalled)v-=stalled*min(9.f,memory.visited[s.h[0].p]);
        if(g.np==1 && b.phase==1 && s.rings==g.allBells)v+=8;
        if(g.np==1 && s.phase==2){
            int p=s.h[0].p;
            int wall=min({p%W,p/W,int(b.rows[0].size())-1-p%W,int(b.rows.size())-1-p/W});
            if(wall==0)v-=11.;
            if(wall==1 && !s.stun)v-=1.8;
        }
        if(g.np==2){
            if(g.duetType==2)v-=objective*(b.phase==2?2.1:0.35);
            if(objective==0 && g.duetType!=3)v+=g.duetType==2?40.:8.;
        }
        if(g.np==1 && s.hit && s.bossHP>0)v+=s.gate<=0?0:9*s.gate;
        for(int i=0;i<g.np;i++){
            auto& h=s.h[i];int life=h.hp-g.init.h[i].hp;
            if(i==0)life+=s.food-g.init.food;
            v+=life*(g.np==1?16.:15.);
            if(h.hp<=0)v-=450;
            v+=min(0,h.hp-4)*4-h.ice*1.3;
            if(h.hp<4)v-=1.7*(4-h.hp)*(4-h.hp);
            if(i==0 && s.food && h.hp<=4)v-=(5-h.hp)*(5-h.hp)*2.5;
        }
        if(s.food!=g.init.food)v+=1.5;
        v-=max(0,g.init.bombs-s.bombs)*(g.np==1?5.:3.);
        if(s.hit)v+=g.np==1?56:33;
        if(s.ground && s.bossHP>0)v-=5+1.5*dist(s.h[0].p,s.ground);
        if(g.np==1 && s.stun==0 && s.phase==2 && s.bossHP>0){
            int p=s.h[0].p,sep=dist(p,s.boss);
            if(sep<=3 && !s.h[0].inv)v-=(4-sep)*2.1;
        }
        if(finalPair)v-=dist(s.h[0].p,3*W+9)*1.45;
        int blocked[2]={0,0};
        for(int j=0;j<g.np;j++){
            int p=s.h[j].p;
            for(int d=0;d<4;d++){
                int v=p+delta[d];if(v<0||v>=N||g.solid[v]||s.boss==v||(g.np==2&&s.h[1-j].p==v))blocked[j]|=1<<d;
            }
        }
        for(int i=1;i<=g.nm;i++){
            auto& m=s.m[i];
            int n=m.hp>0?min(dist(s.h[0].p,m.p),g.np==2?dist(s.h[1].p,m.p):999):9;
            double importance=g.np==1?2.0:0.82;
            if(m.k==DRAGON||m.k==SPECTER||m.k==MINOTAUR)importance*=1.4;
            if(g.init.m[i].head!=4)importance=0.08;
            if(i>g.existing && m.hp>0 && m.head==4)v-=0.65*(m.hp+1);
            if(i<=g.existing)v+=importance*(g.bornHp[i]-max(0,int(m.hp)));
            if(i<=g.existing && g.init.m[i].head==4 && (m.head!=4 || m.hp<=0))v+=g.np==1?4.0:0.9;
            if(m.hp<=0)continue;
            if(n==1)for(int j=0;j<g.np;j++)if(dist(s.h[j].p,m.p)==1)blocked[j]|=1<<direction(s.h[j].p,m.p);
            if(m.grab>=0)v-=2.5*m.hp+5.;
            if(m.k==MONKEY && m.grab<0 && n<=3)v-=(4-n)*1.8;
            if(m.head!=4)continue;
            if(n<4)v-=(4-n)*(m.k==MINOTAUR?0.9:0.52);
        }
        static constexpr int exitCount[]={4,3,3,2,3,2,2,1,3,2,2,1,2,1,1,0};
        for(int j=0;j<g.np;j++){
            int exits=exitCount[blocked[j]&15];
            double weight=g.np==1?2.8:1.3;
            if(g.np==1 && s.bossDir<4 && s.phase==2 && !s.h[j].inv &&
               direction(s.boss,s.h[j].p)==s.bossDir){
                int d=s.bossDir;
                int exits=((blocked[j]&(1<<((d+1)%4)))==0)+((blocked[j]&(1<<((d+3)%4)))==0);
                if(exits<2)v-=(2-exits)*(2-exits)*3.4;
            }
            v-=weight*(exits==0?5:exits==1?2:exits==2?0.55:0.);
        }
        return v;
    }
    unsigned long long hash(const State& s)const{
        unsigned long long k=s.h[0].p+512*s.h[1].p+262144LL*(s.rings+16*s.hit)+7919LL*(s.h[0].hp+37*s.h[1].hp);
        for(int i=1;i<=g.nm;i++)
            k=(k^(s.m[i].p+512ULL*(s.m[i].hp+4)+8192ULL*s.m[i].head+65536ULL*s.m[i].next+1048576ULL*s.m[i].skill+8388608ULL*s.m[i].face+67108864ULL*s.m[i].charge))*1099511628211ULL;
        return k^(s.h[1].inv*399899ULL)^(s.h[0].ice*14321ULL)^(s.h[1].ice*257399ULL)^(s.bombT*56999ULL)^(s.boss*1234567ULL)^(s.bossDir*793821ULL)^(s.stun*1297441ULL)^(s.ground*777771ULL)^(s.bombP*217391ULL)^(s.food*994979ULL)^(s.h[0].inv*16661ULL);
    }
    bool canThrow(const State& s,int d,int t)const{
        if(s.h[0].wp==FISTS||s.h[0].ice)return false;
        int a=s.h[0].p;
        if(s.stun>0 && direction(a,s.boss)==d)return true;
        if(t>3 || s.h[0].wp!=BLADE || s.stun>0)return false;
        int p=a,range=0,targets=0;
        for(int n=p+delta[d];n>=0&&n<N&&!g.solid[n];n+=delta[d]){
            p=n;range++;
            if(range>6)return false;
            for(int i=1;i<=g.nm;i++)if(s.m[i].p==p && s.m[i].hp>0 && s.m[i].head==4)targets++;
        }
        return targets>0 && (range<=3 || targets>=2);
    }
    using Scores=array<double,12>;
    // Keep distinct positions in the beam and retain a continuation for each root action.
    Scores search(){
        vector<Node> beam(1),next;beam[0].s=g.init;beam[0].val=value(g.init);next.reserve(width*8);beam.reserve(width);ranking.reserve(width*8);
        vector<int> actions{0,1,2,3,4};
        if(g.init.food)actions.push_back(9);
        if(g.init.bombs&&g.init.bombT<0)actions.push_back(11);
        if(g.np==1 && (g.startWp==BASIC||g.startWp==BLADE||g.startWp==SPEAR))
            for(int d=0;d<4;d++)actions.push_back(5+d);
        for(int t=0;t<depth;t++){
            next.clear();
            for(auto& parent:beam){
                if(parent.done){next.push_back(parent);continue;}
                for(int d:actions){
                    auto& st=parent.s;
                    if(d>=5&&d<=8&&!canThrow(st,d-5,t))continue;
                    if(d==9 && (!st.food || st.h[0].hp>=b.pl[0].maxhp || st.h[0].ice))continue;
                    if(d==11 && (t>1||st.bombs==0||st.bombT>=0))continue;
                    next.emplace_back();Node& n=next.back();n.s=parent.s;g.advance(n.s,d,t);
                    n.s.levelTurn=t+1;n.first=t?parent.first:d;n.val=value(n.s);
                    n.path=parent.path+(n.val-parent.val)*(1.-.038*t);
                    n.done=goalReached(n.s)||n.s.h[0].hp<=0||(g.np==2&&n.s.h[1].hp<=0);
                    if(n.done)n.path+=3.-t*.2;
                    n.score=n.path;n.key=hash(n.s);

                }
            }
            ranking.resize(next.size());for(int i=0;i<(int)next.size();i++)ranking[i]=i;
            sort(ranking.begin(),ranking.end(),[&](int i,int j){return next[i].score>next[j].score || (next[i].score==next[j].score&&i<j);});
            beam.clear();gen++;
            vector<int> touched;
            for(int i:ranking){
                const Node& n=next[i];int p=n.s.h[0].p,z=n.s.h[1].p;
                int cell=g.np==2?pairsGraph.code(p,z):p*N+n.s.boss;
                if(space[cell]>=4)continue;
                unsigned bucket=unsigned((n.key^(n.key>>32))&(SH-1));
                while(seen[bucket]==gen && keys[bucket]!=n.key)bucket=(bucket+1)&(SH-1);
                if(seen[bucket]==gen)continue;
                seen[bucket]=gen;keys[bucket]=n.key;
                if(space[cell]++==0)touched.push_back(cell);
                beam.push_back(n);if((int)beam.size()>=width)break;
            }
            for(int c:touched)space[c]=0;
            array<int,12> byAction{};
            for(const auto& n:beam)byAction[n.first]++;
            for(int i:ranking){
                const auto& n=next[i];
                if(byAction[n.first]>=2)continue;
                byAction[n.first]++;
                beam.push_back(n);
            }
        }
        Scores scores;scores.fill(-1e6);
        for(auto& n:beam)scores[n.first]=max(scores[n.first],n.score);
        return scores;
    }
    int run(){
        Scores mainScores=search();
        int best=int(max_element(mainScores.begin(),mainScores.end())-mainScores.begin());
        if(g.existing<2 && b.phase==1)return best;
        // Recheck the first input against different plausible monster tie breaks.
        g.alternate=true;
        width=max(32,width/2);depth=min(depth,11);
        stable_sort(g.order+1,g.order+g.nm+1,[&](int i,int j){
            return g.priority[i]!=g.priority[j]?g.priority[i]>g.priority[j]:i>j;
        });
        Scores backup=search();
        double top=*max_element(backup.begin(),backup.end()),high=-1e8;
        for(int i=0;i<12;i++){
            double score=mainScores[i]-.40*min(75.,top-backup[i]);
            if(score>high){high=score;best=i;}
        }
        return best;
    }
};

int decide(const json& j){
    Board b(j);
    return Planner(b).run();
}
int main(){
    ios::sync_with_stdio(false);cin.tie(nullptr);string line;
    while(getline(cin,line)){
        try{
            auto j=json::parse(line);if(j.value("type",string())!="turn")break;
            int a=decide(j);cout<<"{\"turn_id\":"<<j["turn_id"]<<",\"action\":\""<<acts[a]<<"\"}\n"<<flush;
        }catch(const exception& e){cerr<<e.what()<<'\n';return 1;}
    }
    return 0;
}
