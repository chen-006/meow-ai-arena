#include "wire.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <map>
#include <queue>
#include <string>
#include <vector>
using namespace std;
using wire::Node;

constexpr int W=144, N=W*W, origin=W*(W/2)+W/2;
constexpr int step[4]={1,W,-1,-W};
const string actions[]={"MOVE_RIGHT","MOVE_DOWN","MOVE_LEFT","MOVE_UP","WAIT","USE_FOOD","USE_BOMB","USE_STAIRS","THROW_RIGHT","THROW_DOWN","THROW_LEFT","THROW_UP"};
int viewX=0,viewY=0;
int place(int x,int y){x-=viewX;y-=viewY;return abs(x)<W/2-5 && abs(y)<W/2-5?origin+x+W*y:0;}
int at(Node j){return place(j["x"].number(),j["y"].number());}
int man(int a,int b){return abs(a%W-b%W)+abs(a/W-b/W);}
int cheb(int a,int b){return max(abs(a%W-b%W),abs(a/W-b/W));}
int dir(string_view s){return s=="RIGHT"?0:s=="DOWN"?1:s=="LEFT"?2:s=="UP"?3:-1;}
bool walk(char c){return c && string_view("./-~wif<>").find(c)!=string_view::npos;}
struct Cell {
    char tile=0;
    int visits=0,seen=0,last=0,signal=0,block=0,bomb=0,shadow=-1;
    int hitBeat[2]{-100,-100},markCycle=-100,formed=-100,markPeriod=0,repeats=0;
    int bounce=-1,returnBeat[4]{},returnCount[4]{},ignoreGoalUntil=0; bool goldWall=false, inspectedItem=false, inspectedChest=false;
    string trap,ground,shop,chest,mini;
    int amount=0,price=0;
};
struct Enemy {int p,hp,damage,face;string type,tell;bool prime,head,phase,frozen,shield;};
int maxhp(string_view t){
    if(t=="VariantA")return 1;
    if(t=="Dragon2")return 6;
    if(t=="Minotaur2")return 5;
    if(t=="Dragon")return 4;
    if(t=="Skeleton3"||t=="Minotaur"||t=="BatMiniboss2")return 3;
    if(t=="Slime2"||t=="Skeleton2"||t=="Monkey2"||t=="BatMiniboss")return 2;
    if(t=="Slime"||t=="Slime3"||t=="Zombie"||t=="Bat"||t=="Bat2"||t=="Skeleton"||t=="Monkey"||t=="Ghost"||t=="Wraith"||t.starts_with("Trapchest"))return 1;
    return 3;
}
int power(string_view t){
    if(t=="VariantA")return 0;
    if(t=="Dragon2")return 6;
    if(t=="Minotaur2")return 5;
    if(t=="Minotaur"||t=="Dragon"||t=="Skeleton3"||t=="BatMiniboss2")return 4;
    if(t=="BatMiniboss"||t=="Skeleton2"||t=="Trapchest2")return 3;
    if(t=="Bat"||t=="Wraith"||t=="Skeleton"||t=="Slime3")return 1;
    if(t=="Slime"||t.starts_with("Monkey"))return 0;
    return 2;
}
bool boss(const string& t){return t.starts_with("Minotaur")||t.starts_with("Dragon")||t.starts_with("BatMiniboss");}
string item(Node n){for(auto key:{"weapon","native_type","item","kind"}){auto v=n[key].value();if(!v.empty()&&v!="null")return string(v);}return {};}
int weaponValue(string_view s){
    if(s=="FLAIL"||s=="WeaponFlail")return 96;
    if(s=="LANCE"||s=="WeaponRapier")return 85;
    if(s=="HEAVY_BLADE"||s=="WeaponTitaniumDagger")return 82;
    if(s=="LONGSWORD"||s=="WeaponLongsword")return 76;
    if(s=="PIKE"||s=="WeaponSpear")return 73;
    if(s=="CAT"||s=="WeaponCat"||s=="CLEAVER"||s=="WeaponBroadsword"||s=="WHIP"||s=="WeaponWhip")return 66;
    if(s=="SHORT_BLADE"||s=="WeaponDagger")return 25;
    return 0;
}
struct Bot {
    array<Cell,N> cell;
    vector<int> known;
    vector<Enemy> enemies;
    int trail[24]{},heat[N]{},trailIndex=0,committed=0,recover=0,unlock=0,guardDeaths=0;
    vector<int> priorGuards; string torch;
    int depth=0,beat=0,limit=0,turn=0,me=origin,previous=origin,hp=6,full=6,coins=0,arm=0,bombs=0,dig=1;
    string weapon,food; bool routePads=false,searching=false;int retryPads=0;
    int mapProgress=0,fightProgress=0,searchGoal=0,searchSince=0,searchUntil=0,bestApproach=999,lastApproach=0;
    bool water=false,inv=false,grab=false;
    static inline float ds[N]; static inline int first[N];
    struct Arc {int from,next;float cost;};
    static inline int incoming[N],arcCount=0;static inline Arc arcs[4*N];
    void read(Node j){
        int z=j["depth"].number(1);Node runner=j["player"];int px=runner["x"].number(),py=runner["y"].number();
        if(z!=depth||abs(px-viewX)>48||abs(py-viewY)>48){viewX=px;viewY=py;lastDepth=0;for(int i:known)cell[i]=Cell{};known.clear();fill(heat,heat+N,0);fill(trail,trail+24,0);trailIndex=0;committed=0;recover=0;unlock=0;guardDeaths=0;retryPads=0;mapProgress=fightProgress=searchGoal=searchSince=searchUntil=lastApproach=0;bestApproach=999;priorGuards.clear();previous=origin;depth=z;}
        beat=j["beat"].number();limit=j["max_beats"].number(300);turn=j["turn_id"].number();Node p=j["player"];
        me=at(p);torch=string(p["torch"].value());if(trail[trailIndex])--heat[trail[trailIndex]];trail[trailIndex]=me;trailIndex=(trailIndex+1)%24;++heat[me];hp=p["hp"].number(6);full=p["max_hp"].number(6);coins=p["coins"].number();bombs=p["bombs"].number();
        weapon=string(p["weapon"].value()); food=string(p["food"].value());
        arm=p["armor"].value()=="ArmorChainmail"?2:p["armor"].value()=="ArmorLeather"?1:0;
        dig=p["shovel"].value()=="ShovelTitanium"?2:p["shovel"].value()=="ShovelCrystal"?3:1;
        water=p["in_water"].yes();inv=p["invulnerable"].yes();grab=p["grabbed"].yes();
        for(auto t:j["tiles"]){int i=at(t);auto v=t["tile"].value();if(!i||v.empty())continue;if(!cell[i].tile){known.push_back(i);if(walk(v.front())||v.front()=='+'||v.front()=='=')mapProgress=beat;}cell[i].tile=v.front();cell[i].goldWall=v.front()=='d'&&t["appearance"].value().find("Gold")!=string_view::npos;}
        for(auto v:j["visible"]){int i=place(Node{v.id+1}.number(),Node{v.id+2}.number());if(!i)continue;auto& c=cell[i];c.signal=0;c.seen=beat;}
        for(auto n:j["minimap"]){auto& c=cell[at(n)];c.mini=string(n["kind"].value());
            if(c.seen==beat && c.mini!="ENEMY" && c.mini!="TRAP" && c.mini!="NPC"){
                if(c.mini!="ITEM"&&c.mini!="CHEST"){c.ground.clear();c.shop.clear();}
                if(c.mini!="CHEST")c.chest.clear();
            }}
        for(auto ev:j["last_events"]){auto& c=cell[at(ev)];auto k=ev["kind"].value();
            if(k=="PICKUP"){c.ground.clear();c.inspectedItem=true;}
            if(k=="SHOP_PURCHASE")c.shop.clear();
            if(k=="CHEST_OPENED"||k=="CRATE_BROKEN"||k=="DEATH")c.chest.clear();}
        for(auto n:j["ground_items"])cell[at(n)].ground.clear();
        for(auto n:j["ground_items"]){auto& c=cell[at(n)];string id=item(n);c.inspectedItem=true;if(c.ground.empty()||id!="COINS"){c.ground=id;c.amount=n["amount"].number(2);}}
        for(auto n:j["chests"]){auto& c=cell[at(n)];c.inspectedChest=true;c.chest=n["container_kind"].value()=="crate"?"crate":"chest";}
        for(auto n:j["shop_stock"]){auto& c=cell[at(n)];c.inspectedItem=true;c.shop=item(n["drop"]);c.price=n["currency"].value()=="gold"?n["price"].number(9999):9999;}
        for(int i:known){cell[i].trap.clear();cell[i].bounce=-1;cell[i].signal=0;}
        for(auto n:j["traps"]){auto& c=cell[at(n)];c.trap=string(n["type"].value());c.bounce=dir(n["direction"].value());if(c.bounce<0&&c.trap.starts_with("BOUNCE_"))c.bounce=dir(string_view(c.trap).substr(7));}
        for(auto n:j["silhouettes"]){int p=at(n);if(p)cell[p].shadow=beat;}
        for(auto n:j["signals"]){int where=at(n);auto& c=cell[where];int imminent=n["stage"].value()=="IMMINENT";int when=beat+!imminent;
            c.hitBeat[when&1]=when;c.signal=max(c.signal,1+imminent);
            if(!imminent&&where!=me){int dt=beat-c.formed;if(dt>=2&&dt<=10){c.repeats=dt==c.markPeriod?min(c.repeats+1,5):1;c.markPeriod=dt;}else if(dt>10)c.repeats=0;c.formed=beat;}}
        enemies.clear();
        learnDamage(j);
        for(auto n:j["enemies"]){string t(n["type"].value());int i=at(n);if(!i||n["falling"].yes())continue;
            if(n["translucent"].yes())cell[i].block=beat+1;
            if(t=="Shopkeeper"){cell[i].block=beat+80;continue;}
            if(t=="VariantA"){auto stage=n["telegraph"].value();if(stage=="FORMING"||stage=="IMMINENT")cell[i].markCycle=beat-(stage=="IMMINENT");}
            int strength=power(t),health=maxhp(t);if(kind(t)==Other)learnAppearance(n,t,health,strength);
            enemies.push_back({i,n["hp"].number(health),strength,dir(n["facing"].value()),t,string(n["telegraph"].value()),n["primed"].yes(),n["headless"].yes(),n["translucent"].yes(),n["frozen"].yes(),n["shield"].yes()});}
        for(auto ev:j["last_events"]){int p=at(ev);auto k=ev["kind"].value();if(k=="STAIRS_UNLOCKED")unlock=p;
            if(k=="DEATH"||k=="CHEST_OPENED"||k=="SHOP_PURCHASE")fightProgress=beat;
            if(k=="TRAP_TRIGGER"&&ev["type"].value().starts_with("BOUNCE")&&me==previous&&lastAction<4){
                retryPads=beat+15;auto& old=cell[previous];old.returnCount[lastAction]=beat-old.returnBeat[lastAction]<=10?min(6,old.returnCount[lastAction]+1):1;old.returnBeat[lastAction]=beat;
            }
            if(k=="DEATH"&&find(priorGuards.begin(),priorGuards.end(),p)!=priorGuards.end())++guardDeaths;}
        priorGuards.clear();for(auto& e:enemies)if(boss(e.type)||(kind(e.type)==Other&&isGuard(profiles[e.type].form)))priorGuards.push_back(e.p);
        cell[me].visits++;cell[me].last=beat;
        routePads=beat>limit*.46f||heat[me]>=7||retryPads>=beat;
        if(beat-mapProgress>=29 && beat-fightProgress>=13 && heat[me]>=4)searchUntil=beat+12;
        searching=beat<=searchUntil && beat-mapProgress>=24 && beat-fightProgress>=10;
        if(!searching)searchGoal=0;
        if(committed){int current=man(me,committed);if(current<bestApproach){bestApproach=current;lastApproach=beat;}
            if(searching && beat-lastApproach>=15 && current>0 && cell[committed].tile!='>'){
                cell[committed].ignoreGoalUntil=beat+30;searchGoal=0;committed=0;
            }}
    }
    float value(const string& id){
        int w=weaponValue(id);if(w)return max(0,w-weaponValue(weapon))*.72f;
        if(id=="ArmorChainmail")return arm<2?(arm==0?86:52):0;
        if(id=="ArmorLeather")return arm==0?68:0;
        if(id.starts_with("Food")||id=="FOOD")return (food.empty()||food=="null")?24+(full-hp)*4:0;
        if(id.starts_with("Bomb")||id=="BOMB")return bombs==0?39:21;
        if(id.starts_with("Torch"))return torch.empty()||torch=="null"?22:0;
        if(id.find("Shovel")!=string::npos)return dig==1?18:0;
        return 0;
    }
    float cost(int i) {
        auto& c=cell[i];char t=c.tile;
        if(!t||c.block>beat)return 1e5;
        float v=1;
        if(!walk(t)){if(t=='d'||t=='+'||t=='='||(t=='s'&&dig>=2)||(t=='c'&&dig>=3))v=(t=='d'?3.4:2.2);else return 1e5;}
        if(t=='~'||t=='w')v+=1.4;
        if(t=='f')v+=6;
        if(!c.chest.empty())v+=c.chest=="crate"?16:1.1;
        if(c.trap=="TRAPDOOR")return 1e5;
        if(c.trap=="SPIKE"||c.trap=="CONFUSE"||c.trap=="TELEPORT")v+=19;
        else if(c.trap.starts_with("BOUNCE"))v+=routePads&&c.bounce>=0&&c.trap!="BOUNCE_ROTATING"?8.f:12.f;
        else if(!c.trap.empty())v+=3;
        if(!c.shop.empty() && (c.price>coins||value(c.shop)<1))v+=15;
        if(weaponValue(c.ground)&&weaponValue(c.ground)<weaponValue(weapon))v+=18;
        return v+min(9,heat[i])*.72f;
    }
    float frontierScore(int i,float distance,int unknown){
        auto& c=cell[i];int fresh=0;
        if(!c.visits && (walk(c.tile)||c.tile=='d'||c.tile=='+'||c.tile=='=')){
            for(int y=-3;y<=3;y++)for(int x=-3;x<=3;x++)if(abs(x)+abs(y)<=4&&!cell[i+x+y*W].tile)++fresh;
        }
        float score=-90;
        if(!c.visits&&fresh){
            if(c.tile=='+'||c.tile=='=')score=52;
            else if(walk(c.tile))score=unknown?46.f:28.f;
            else if(unknown)score=19;
            score+=min(26,fresh)*.55f;
        }else if(c.visits==0&&walk(c.tile))score=-3;
        if(c.tile=='<' && !c.visits)score=max(score,50.f);
        if(c.mini=="ENEMY"&&!c.visits&&depth==3)score=max(score,17.f);
        if(c.mini=="CHEST"&&!c.inspectedChest)score=max(score,22.f);
        if(c.tile=='>'||i==unlock)score=250;
        if(c.ignoreGoalUntil>=beat)score-=160;
        if(!c.trap.empty())score-=10;
        if(i==searchGoal&&i!=me&&!c.visits&&beat-searchSince<25)score+=11;
        return score-distance*.88f-min(35,c.visits*6)-2*min(12,heat[i]);
    }
    pair<int,int> navigate(){
        fill(ds,ds+N,1e6f);fill(incoming,incoming+N,-1);arcCount=0;ds[me]=0;first[me]=4;
        using P=pair<float,int>;priority_queue<P,vector<P>,greater<P>> q;q.push({0,me});
        float best=-1e7,exploreBest=-1e7;int target=me,explore=me;
        while(!q.empty()){
            auto [d,i]=q.top();q.pop();if(d>ds[i])continue;auto& c=cell[i];
            float goal=-120-min(50,c.visits*3)-max(0,30-(beat-c.last));int unknown=0;for(int k:step)unknown+=!cell[i+k].tile;
            if(unknown && walk(c.tile))goal=20+unknown*.7f;
            if(unknown && c.tile=='d')goal=12;
            bool late=beat>limit*.58f;
            if(late&&unknown&&(walk(c.tile)||c.tile=='d')&&!c.visits){int openSpace=0;
                for(int y=-3;y<=3;y++)for(int x=-3;x<=3;x++)if(abs(x)+abs(y)<=4&&!cell[i+x+y*W].tile)++openSpace;
                goal+=(walk(c.tile)?6.f:-4.f)+openSpace*.38f;
            }
            if((c.tile=='+'||c.tile=='=')&&unknown)goal=24;
            if(c.mini=="ENEMY"&&depth==3&&c.last==0)goal=max(goal,20.f);
            if(c.visits && unknown)goal-=14+min(c.visits*6,42);
            if(c.mini=="CHEST"&&!c.inspectedChest&&!c.visits)goal=max(goal,25.f);
            if(c.mini=="ITEM" && !c.inspectedItem && !c.visits)goal=max(goal,31.f);
            if(c.goldWall)goal=max(goal,depth<3?57.f:40.f);
            if(c.tile=='<')goal=max(goal,guardDeaths>=(depth==3?2:1)&&!c.visits?78.f:c.visits==0?42.f:-5.f);
            if(i==unlock)goal=220;
            if(c.chest=="chest")goal=max(goal,weaponValue(weapon)<=30?83.f:45.f);
            if(!c.ground.empty()){
                float v=c.ground=="COINS"?min(26.f,9.f+sqrt(float(c.amount))*2):value(c.ground);
                if(v>0)goal=max(goal,c.ground=="COINS"?v+5:v*1.6f);
            }
            if(!c.shop.empty()&&c.price<=coins){float v=value(c.shop);if(v>0)goal=max(goal,v*1.55f);}
            for(auto& e:enemies)if(e.p==i){if(boss(e.type))goal=max(goal,71.f);
                else if(e.type=="VariantA"&&man(i,me)<=5)goal=max(goal,29.f);
                else if(kind(e.type)==Other)goal=max(goal,isGuard(profiles[e.type].form)?71.f:depth==3?32.f:24.f);}
            if(weapon=="FISTS"&&((i==recover&&recover!=me)||weaponValue(c.ground)>0))goal=max(goal,145.f);
            if(c.tile=='>')goal=depth==3||beat>limit-50?220.f:71.f;
            goal-=d*1.22f+(c.tile=='>'?0:min(45,c.visits*4)+min(14,heat[i])*2.6f);
            if(i==committed)goal+=4.f;
            if(c.ignoreGoalUntil>=beat&&c.tile!='>')goal-=95;
            if(searching&&i!=me){float s=frontierScore(i,d,unknown);if(s>exploreBest){exploreBest=s;explore=i;}}
            if(i!=me && goal>best){best=goal;target=i;}
            for(int k=0;k<4;k++){
                int n=i+step[k];float edge=cost(n);if(edge>9e4)continue;
                const auto& plate=cell[n];
                if(routePads&&plate.bounce>=0&&plate.trap.starts_with("BOUNCE")&&plate.trap!="BOUNCE_ROTATING"){
                    int landing=n+step[plate.bounce];auto& land=cell[landing];
                    if(walk(land.tile)&&land.chest.empty()&&land.block<=beat){
                        if(landing==i)continue;float landingCost=cost(landing);if(landingCost>9e4)continue;
                        edge+=max(0.f,landingCost-1);n=landing;
                    }
                }
                arcs[arcCount]={i,incoming[n],edge};incoming[n]=arcCount++;
                float nd=d+edge;
                if(nd<ds[n]){ds[n]=nd;first[n]=i==me?k:first[i];q.push({nd,n});}
            }
        }
        if(searching && cell[target].tile!='>' && weapon!="FISTS" && target!=unlock && explore!=me){
            bool priorityFight=false;for(auto& e:enemies)if(e.p==target && isGuard(kind(e.type)) && (e.hp<maxhp(e.type)||man(e.p,me)<=3))priorityFight=true;
            bool healing=hp<=3 && (cell[target].ground.starts_with("Food")||cell[target].shop.starts_with("Food")) && ds[target]<8;
            bool loot=(!cell[target].shop.empty()&&value(cell[target].shop)>22)||(!cell[target].chest.empty()&&cell[target].chest!="crate");
            if(!priorityFight&&!healing&&!(loot&&ds[target]<9)){target=explore;if(searchGoal!=target){searchGoal=target;searchSince=beat;}}
        }
        if(cell[target].tile=='>' && hp>=3 && limit-beat>ds[target]+16 && weapon!="FISTS"){
            int stairs=target;float top=0;
            for(int i:known){auto& c=cell[i];if(c.ground!="COINS"||i==me||c.visits>4||ds[i]>(c.amount>=15?12:8)||!c.trap.empty())continue;
                float extra=max(0.f,ds[i]+man(i,stairs)-ds[stairs]);
                if(extra>min(8.f,1.6f+c.amount*.24f))continue;
                bool safe=true;for(auto& e:enemies)if(e.damage>0&&min(man(e.p,i),man(e.p,me))<=5)safe=false;
                float v=min(60,c.amount)-extra*1.8f-ds[i]*.28f;if(safe&&v>top){top=v;target=i;}
            }}
        if(committed!=target){bestApproach=man(me,target);lastApproach=beat;}
        committed=target;return {first[target],target};
    }
    #include "tactics.hpp"
    #include "search.hpp"
    int choose(Node j){
        read(j);if(j["descending"].yes())return 4;
        if(cell[me].tile=='>')return 7;
        return decide(j);
    }
};
int main(){ios::sync_with_stdio(false);cin.tie(nullptr);static Bot bot;string line;
    while(getline(cin,line)){Node j=wire::parse(line);if(j["type"].value()!="turn")continue;int turn=j["turn_id"].number();int a=bot.choose(j);
        cout<<"{\"turn_id\":"<<turn<<",\"action\":\""<<actions[a]<<"\"}\n"<<flush;bot.previous=bot.me;}
}
