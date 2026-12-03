enum Kind {Green,Blue,Orange,Skel,Bat,BatFast,BatBoss,Zomb,Monk,Ghost,Wraith,Mimic,Mino,Drake,Red,Marker,Other};
static Kind kind(const string& s){
    if(s=="Slime")return Green;
    if(s=="Slime2")return Blue;
    if(s=="Slime3")return Orange;
    if(s.starts_with("Skeleton"))return Skel;
    if(s=="Bat")return Bat;
    if(s=="Bat2")return BatFast;
    if(s.starts_with("BatMiniboss"))return BatBoss;
    if(s=="Zombie")return Zomb;
    if(s.starts_with("Monkey"))return Monk;
    if(s=="Ghost")return Ghost;
    if(s=="Wraith")return Wraith;
    if(s.starts_with("Trapchest"))return Mimic;
    if(s.starts_with("Minotaur"))return Mino;
    if(s=="Dragon")return Drake;
    if(s=="Dragon2")return Red;
    if(s=="VariantA")return Marker;
    return Other;
}
static bool isGuard(Kind k){return k==Mino||k==Drake||k==Red||k==BatBoss;}
static bool slow(Kind k){return k==Skel||k==Blue||k==Bat||k==BatBoss||k==Zomb||k==Drake||k==Red;}
static int toward(int a,int b){for(int k=0;k<4;k++)if(a+step[k]==b)return k;return -1;}
struct Profile {uint64_t strikes=0;Kind form=Other;int hp=2,damage=3,range=1,moves=0,periods[5]{};bool diagonal=false,diagonalMove=false,priming=false,warning=false,melee=false,measuredHp=false;};
map<string,Profile> profiles;
void learnDamage(Node j){
    for(auto ev:j["last_events"]){
        if(ev["kind"].value()!="DAMAGE")continue;
        auto source=ev["source_cell"];string t(ev["source_type"].value());
        if(source.id<0||t.empty()||kind(t)!=Other)continue;
        int dx=abs(Node{source.id+1}.number()-ev["x"].number()),dy=abs(Node{source.id+2}.number()-ev["y"].number());
        auto& g=profiles[t];if(max(dx,dy)<8)g.strikes|=1ULL<<(max(dx,dy)*8+min(dx,dy));g.damage=max(1,ev["amount"].number(2)+arm);g.melee=true;
        if(dx&&dy)g.diagonal=true;
        if(!dx||!dy)g.range=max(g.range,min(4,dx+dy));
    }
}
void learnAppearance(Node n,const string& t,int& health,int& strength){
    auto& g=profiles[t];auto tell=n["telegraph"].value();if(tell=="FORMING"||tell=="IMMINENT")g.warning=true;
    if(tell=="FIRE" && g.form!=Red){g.form=Red;g.damage=max(g.damage,6);g.hp=max(g.hp,6);}
    if((tell=="CHARGE"||tell=="STUNNED")&&g.form!=Mino){g.form=Mino;g.damage=max(g.damage,5);g.hp=max(g.hp,5);}
    if(n["headless"].yes())g.form=Skel;
    if(n["translucent"].yes()){g.form=Ghost;g.hp=1;}
    if(n["primed"].yes())g.priming=true;
    if(n["max_hp"].id>=0)g.measuredHp=true;g.hp=n["max_hp"].number(g.hp);health=g.hp;strength=g.damage;
}
struct Motion {int p,face,ready,stuns,verified,idle,lastMotion,lastPrime,lastFire;string type,tell;};
vector<Motion> memory;
struct LostEnemy {int p,seen,strength,reach;bool diagonal,marker;};
vector<LostEnemy> lost;
int lastDepth=0,lastAction=4;
int tacticGoal=0, navMove=4, weaponKind=0, weaponDamage=1;
int initialFood=0,landing[4]{};
struct Ray {int source,dk;};vector<Ray> rays;vector<pair<int,int>> visibleBombs;
static constexpr int cap=9;
struct Actor {
    int p=0,hp=0,power=0,face=-1,delay=0,firecd=0;
    Kind kind=Other;
    bool head=false,phase=false,charge=false,fire=false,stun=false,strong=false,uncertain=false,stationary=false,diagonal=false,diagonalMove=false,shield=false,warningOnly=false,meleeObserved=false;
    uint64_t strikes=0;int reach=1,period=1;
};
struct Fight {
    array<Actor,cap> e{};
    int size=0,p=0,hp=6,immune=0,food=0,bombs=0,bpos=0,fuse=0,age=0;
    int futureMark[2]{},first=-1,edits[8]{},nedit=0,grabber=-1;
    float score=0;
    bool water=false,armed=true;int dropped=0;
};
static inline float route[N];
bool changed(const Fight& s,int p) const {for(int i=0;i<s.nedit;i++)if(s.edits[i]==p)return true;return false;}
bool openCell(const Fight& s,int p) const {return changed(s,p)||(walk(cell[p].tile)&&cell[p].chest.empty()&&cell[p].block<=beat);}
int occupant(const Fight& s,int p,bool solid=false) const {
    for(int i=0;i<s.size;i++)if(s.e[i].hp>0 && s.e[i].p==p && (solid||!s.e[i].phase))return i;
    return -1;
}
bool vacant(const Fight& s,int p) const {return openCell(s,p)&&occupant(s,p,true)<0;}
void change(Fight& s,int p){if(s.nedit<8&&!changed(s,p))s.edits[s.nedit++]=p;}
int axisDir(int a,int b){
    if(a==b)return -1;
    if(a/W==b/W)return a<b?0:2;
    if(a%W==b%W)return a<b?1:3;
    return -1;
}
void routeTo(int target){
    fill(route,route+N,1e5f);route[target]=0;
    using P=pair<float,int>;priority_queue<P,vector<P>,greater<P>> pq;pq.push({0,target});
    while(!pq.empty()){
        auto [d,i]=pq.top();pq.pop();if(d>route[i])continue;
        for(int link=incoming[i];link>=0;link=arcs[link].next){auto& arc=arcs[link];int n=arc.from;
            if(d+arc.cost<route[n]){route[n]=d+arc.cost;pq.push({d+arc.cost,n});}}
    }
}
Fight initial(Node j){
    Fight s;s.p=me;s.armed=weapon!="FISTS";if(!s.armed)s.dropped=recover;else recover=0;s.hp=hp;s.water=water;s.food=initialFood;s.bombs=bombs;
    if(lastDepth!=depth){memory.clear();lost.clear();lastDepth=depth;}
    rays.clear();visibleBombs.clear();bool exploded=false;
    for(auto ev:j["last_events"]){auto k=ev["kind"].value();if(k=="EXPLOSION")exploded=true;
        if(k=="DRAGON_FIRE_TELL"){int d=dir(ev["direction"].value());if(d>=0)rays.push_back({at(ev),d});}}
    for(auto e:j["last_events"]){
        auto k=e["kind"].value();if(k=="DAMAGE")s.immune=1;
        if((k=="MISS_BEAT"||k=="CRATE_BLOCKED"||k=="SHOP_RETURN") && previous==me&&lastAction<4)cell[me+step[lastAction]].block=max(cell[me+step[lastAction]].block,beat+5);
        if(k=="BOMB_PLACED")cell[at(e)].bomb=beat+2;
        if(k=="EXPLOSION")cell[at(e)].bomb=0;
    }
    if(beat==1&&inv)s.immune=1;
    for(auto b:j["active_bombs"]){int i=at(b);if(cell[i].bomb<beat)cell[i].bomb=beat+2;
        visibleBombs.push_back({i,cell[i].bomb-beat+1});
        if(!s.bpos||cheb(me,i)<cheb(me,s.bpos)){s.bpos=i;s.fuse=clamp(cell[i].bomb-beat+1,1,3);}}
    if(!exploded&&lastAction<4){for(auto ev:j["last_events"]){if(ev["kind"].value()!="DEATH")continue;
        int dead=at(ev);if(dead!=previous+step[lastAction])continue;
        for(const auto& m:memory)if(m.p==dead&&kind(m.type)==Other){auto& g=profiles[m.type];if(!g.measuredHp)g.hp=min(g.hp,weaponDamage);}
    }}
    sort(enemies.begin(),enemies.end(),[&](const Enemy& a,const Enemy& b){return man(a.p,me)<man(b.p,me);});
    vector<Motion> next;vector<bool> used(memory.size(),false);
    for(auto& e:enemies){
        Kind k=kind(e.type);bool unfamiliar=k==Other;Profile* profile=unfamiliar?&profiles[e.type]:nullptr;if(profile)k=profile->form;
        if(e.tell=="FIRE"&&e.face>=0)rays.push_back({e.p,e.face});int nearest=-1,distance=3;
        for(int i=0;i<(int)memory.size();i++)if(!used[i]&&memory[i].type==e.type){
            int d=man(e.p,memory[i].p);if(d<distance){nearest=i;distance=d;}}
        int face=e.face,ready=beat,stuns=0,verified=-100,idle=0,lastMotion=-100,lastPrime=-100,lastFire=-100;
        if(nearest>=0){used[nearest]=true;auto& m=memory[nearest];if(face<0)face=m.face;
            ready=m.ready;verified=m.verified;idle=(m.p==e.p?m.idle+1:0);lastMotion=m.lastMotion;lastPrime=m.lastPrime;lastFire=m.lastFire;if(m.tell=="FIRE")lastFire=beat-1;
            if(profile && e.prime){int cycle=beat-lastPrime;if(cycle>=2&&cycle<=4)profile->periods[cycle]+=3;}
            if(m.p!=e.p){if(profile){int interval=beat-lastMotion;if(interval>=1&&interval<=4)++profile->periods[interval];
                if(m.p/W!=e.p/W&&m.p%W!=e.p%W)profile->diagonalMove=true;++profile->moves;}lastMotion=beat;}
            int moved=toward(m.p,e.p);
            if(moved>=0){verified=beat;
                if(e.face<0)face=k==Blue?(moved+2)%4:k==Orange?(moved+1)%4:moved;
                ready=beat+(slow(k)&&!e.head);
            }else if(slow(k)&&ready<beat)ready+=2;
            if(e.tell=="STUNNED")stuns=m.tell=="STUNNED"?1:2;
            if(m.tell=="FIRE"&&e.tell!="FIRE"){ready=beat+1;verified=beat;}
        }
        if(k==Skel&&!e.head)ready=beat+!e.prime;
        if(k==Blue||k==Zomb)ready=beat+!e.prime;
        if(k==Mino&&e.tell=="STUNNED")ready=beat+(stuns?stuns:2);
        for(auto ev:j["last_events"]){auto evKind=ev["kind"].value();
            if(evKind=="DAMAGE"&&ev["source_type"].value()==e.type&&slow(k)){ready=beat+1;verified=beat;}
            if((k==Red||k==Drake)&&evKind=="TERRAIN_BLASTED"&&cheb(at(ev),e.p)<=1&&!exploded){ready=beat+1;verified=beat;}
        }
        int period=1;if(k==Other&&profile){
            int best=1;for(int i=2;i<=4;i++)if(profile->periods[i]>profile->periods[best]+1)best=i;
            if(profile->periods[best]>=3)period=best;
            if(lastMotion>-50 && period>1)ready=beat+(period-(beat-lastMotion+1)%period)%period;
            if(profile->priming)ready=beat+!e.prime;
        }
        if(e.prime)lastPrime=beat;
        next.push_back({e.p,face,ready,stuns,verified,idle,lastMotion,lastPrime,lastFire,e.type,e.tell});
        if(s.size>=cap||man(e.p,me)>9)continue;
        auto& a=s.e[s.size++];a.p=e.p;a.hp=e.hp;a.power=e.damage;a.face=face;a.kind=k;
        a.uncertain=(k==Drake||k==Red||k==BatBoss) && (beat-verified>3);
        a.shield=e.shield;a.period=period;
        if(k==Other&&profile){a.warningOnly=profile->warning&&!profile->melee&&profile->moves==0;a.meleeObserved=profile->melee;
            a.stationary=a.warningOnly||(idle>=5&&man(e.p,me)<=5);a.diagonal=profile->diagonal;a.diagonalMove=profile->diagonalMove;a.reach=profile->range;}
        a.firecd=profiles.empty()?0:max(0,lastFire+3-beat);if(profile)a.strikes=profile->strikes;
        a.strong=e.type=="Monkey2";if(grab&&e.p==me&&k==Monk)s.grabber=s.size-1;
        a.head=e.head;a.phase=e.phase;a.charge=e.tell=="CHARGE";a.fire=e.tell=="FIRE";a.stun=e.tell=="STUNNED";
        a.delay=e.frozen?2:max(0,ready-beat);
    }
    stable_sort(s.e.begin(),s.e.begin()+s.size,[](const Actor& a,const Actor& b){
        auto priority=[](const Actor& e){return e.kind==Red?100:isGuard(e.kind)?50+e.power*2+(e.kind==Drake):e.kind==Other?15+e.power:2*e.power;};
        return priority(a)>priority(b);});
    if(grab)for(int i=0;i<s.size;i++)if(s.e[i].p==me&&s.e[i].kind==Monk)s.grabber=i;
    lost.erase(remove_if(lost.begin(),lost.end(),[&](const LostEnemy& v){
        if(beat-v.seen>(v.marker?5:2))return true;
        for(auto& e:enemies)if(e.p==v.p)return true;
        for(auto ev:j["last_events"])if(ev["kind"].value()=="DEATH"&&at(ev)==v.p)return true;return false;
    }),lost.end());
    if(!profiles.empty())for(int i=0;i<(int)memory.size()&&lost.size()<8;i++)if(!used[i]){
        const auto& m=memory[i];int dist=man(me,m.p);bool marker=kind(m.type)==Marker;
        if(dist>(marker?8:5)||kind(m.type)==Green)continue;
        bool dead=false;for(auto ev:j["last_events"])if(ev["kind"].value()=="DEATH"&&at(ev)==m.p)dead=true;
        if(dead)continue;auto it=profiles.find(m.type);int strength=power(m.type),reach=1;bool diagonal=false;
        if(it!=profiles.end()){const auto& pr=it->second;if(pr.warning&&!pr.melee&&!pr.moves)continue;strength=pr.damage;reach=pr.range;diagonal=pr.diagonal;}
        lost.push_back({m.p,beat,strength,reach,diagonal,marker});
    }
    memory=std::move(next);return s;
}
void hurt(Fight& s,int raw,float& gain,float weight=1.f){
    if(raw<=0||s.immune>0)return;
    int damage=max(1,raw-arm);s.hp-=damage;s.immune=2;
    gain-=weight*(damage*18.f+(s.hp<=2?7:0)+(s.hp<=0?340:0));
}
void hit(Fight& s,int ix,int dmg,int k,float& gain,bool push=false){
    auto& e=s.e[ix];if(e.hp<=0||e.phase)return;
    if(e.shield&&k>=0&&(e.face<0||e.face==(k+2)%4)){e.shield=false;gain+=1;return;}
    int dealt=min(e.hp,dmg);e.hp-=dmg;
    gain+=dealt*(isGuard(e.kind)?9.f:4.2f)+(e.hp<=0?(isGuard(e.kind)?22:5):0);
    if(e.hp<=0)return;
    if(push){int n=e.p+step[k];if(vacant(s,n)&&n!=s.p)e.p=n;e.delay=1;}
    if(e.kind==Skel&&e.hp==1&&k>=0){e.head=true;e.face=k;e.delay=0;}
    if(e.kind==Monk&&e.strong&&k>=0){int n=e.p+step[k];if(vacant(s,n)&&n!=s.p)e.p=n;e.delay=1;}
}
bool swing(Fight& s,int k,float& gain){
    if(weaponKind==8||!s.armed)return false;
    int f=step[k],l=step[(k+3)%4],front=s.p+f, list[6]={front};int count=1;
    bool distant=openCell(s,front);
    if(weaponKind==1||weaponKind==2||weaponKind==3){if(distant)list[count++]=front+f;}
    else if(weaponKind>=4&&weaponKind<=6){
        list[count++]=front+l;list[count++]=front-l;
        if(weaponKind==5){list[count++]=s.p+l;list[count++]=s.p-l;}
        if(weaponKind==6){list[count++]=front+l+l;list[count++]=front-l-l;}
    }else if(weaponKind==7){list[0]=front+l;list[1]=s.p+l;list[2]=front-l;list[3]=s.p-l;list[4]=front;count=5;}
    bool struck=false;
    for(int n=0;n<count;n++){
        int ix=occupant(s,list[n]);if(ix<0)continue;
        int damage=weaponDamage;
        if(weaponKind==3&&n==1){if(!vacant(s,front))continue;s.p=front;damage*=2;}
        hit(s,ix,damage,k,gain,weaponKind==7);struck=true;
        if(weaponKind==5&&n&&vacant(s,front))s.p=front;
        if(weaponKind!=2&&weaponKind!=4&&weaponKind!=7)break;
    }
    return struck;
}
void detonate(Fight& s,float& gain){
    int p=s.bpos;s.bpos=0;
    for(int i=0;i<s.size;i++)if(s.e[i].hp>0&&cheb(s.e[i].p,p)<=1)hit(s,i,4,-1,gain);
    if(cheb(s.p,p)<=1)hurt(s,4,gain);
    for(int v=-1;v<=1;v++)for(int u=-1;u<=1;u++){int q=p+W*v+u;
        if(cell[q].tile&&cell[q].tile!='#'&&(!walk(cell[q].tile)||!cell[q].chest.empty()||!cell[q].trap.empty()))change(s,q);}
}
void redTell(const Fight& s,Actor& e){
    if(e.firecd>0){--e.firecd;return;}
    int d=axisDir(e.p,s.p);if((d!=0&&d!=2)||man(e.p,s.p)>9)return;
    for(int n=e.p+step[d];n!=s.p;n+=step[d])if(!walk(cell[n].tile)&&!changed(s,n))return;
    e.fire=true;e.face=d;e.delay=0;
}
void beasts(Fight& s,int old,int age,float& gain){
    for(int i=0;i<s.size;i++){
        auto& e=s.e[i];if(e.hp<=0||s.grabber==i)continue;
        Kind k=e.kind;
        if(k==Ghost && old!=s.p){
            int da=man(e.p,old),db=man(e.p,s.p);if(da!=db)e.phase=db<da;}
        if(k==Green||k==Marker||e.phase||e.warningOnly)continue;
        if(e.fire){
            int d=axisDir(e.p,s.p);if(d==e.face&&d>=0&&man(e.p,s.p)<=9){
                bool clear=true;for(int p=e.p+step[d];p!=s.p;p+=step[d])if(cell[p].tile&&!walk(cell[p].tile)&&!changed(s,p)){clear=false;break;}
                if(clear)hurt(s,5,gain);
            }
            if(!profiles.empty()&&e.face>=0){int n=e.p;for(int k=0;k<9;k++){n+=step[e.face];if(!walk(cell[n].tile)&&!changed(s,n))break;
                int victim=occupant(s,n);if(victim>=0){float benefit=0;hit(s,victim,5,-1,benefit);gain+=benefit*.55f;}}}
            e.fire=false;e.firecd=profiles.empty()?3:2;e.delay=1;continue;
        }
        if(e.delay>0){
            if(age==0&&(e.uncertain || (old!=s.p && (k==Drake||k==Red)))&&man(e.p,s.p)==1&&s.immune==0){int raw=max(1,e.power-arm);gain-=raw*(s.hp<=raw?33.f:6.f);}
            --e.delay;if(k==Red&&!profiles.empty())redTell(s,e);continue;}
        e.stun=false;
        int d=axisDir(e.p,s.p),dist=man(e.p,s.p);
        if(k==Other){
            bool diagonal=cheb(e.p,s.p)==1&&dist==2;
            int far=cheb(e.p,s.p),shortest=dist-far;
            if(far<8&&(e.strikes&(1ULL<<(far*8+shortest)))){hurt(s,e.power,gain);e.delay=e.period-1;continue;}
            if((e.diagonal&&diagonal)||(d>=0&&dist<=e.reach&&e.reach>1)){hurt(s,e.power,gain);e.delay=e.period-1;continue;}
            if(age==0&&diagonal&&!e.diagonal&&s.immune==0)gain-=s.hp<=max(1,e.power-arm)?18.f:(e.stationary?6.f:4.f);
            if(age==0&&dist==2&&d>=0&&e.reach==1&&!e.warningOnly&&!s.immune)
                gain-=s.hp<=max(1,e.power-arm)?13.f:3.f;
            if(e.stationary){if(dist==1){
                if(e.meleeObserved)hurt(s,e.power,gain);else if(age==0&&!s.immune)gain-=s.hp<=max(1,e.power-arm)?12.f:3.f;}
                continue;}
            if(e.diagonalMove&&diagonal){hurt(s,e.power,gain);e.delay=e.period-1;continue;}
            if(e.diagonalMove&&d<0){int n=e.p+(s.p%W>e.p%W?1:-1)+(s.p/W>e.p/W?W:-W);if(vacant(s,n)){e.p=n;e.delay=e.period-1;continue;}}
        }
        if(k==Mino&&!e.charge){
            int charge=d>=0&&dist<=6?d:axisDir(e.p,old);int dst=d>=0&&dist<=6?s.p:old;
            if(charge>=0 && man(e.p,dst)<=6){
                for(int p=e.p+step[charge];p!=dst;p+=step[charge])if(!openCell(s,p)||occupant(s,p,true)>=0){charge=-1;break;}
                if(charge>=0){e.charge=true;e.face=charge;}
            }
        }
        int x=s.p%W-e.p%W,y=s.p/W-e.p/W;
        int dx=x>0?0:x<0?2:-1,dy=y>0?1:y<0?3:-1;
        int moves[4]={-1,-1,-1,-1},nmove=0;
        bool pattern=k==Blue||k==Orange||k==Zomb||e.head||e.charge;
        if(pattern){
            if(e.face<0){if(k==Blue)e.face=dy>=0?dy:1;else e.face=d>=0?d:(dx>=0?dx:1);}
            moves[nmove++]=e.face;
        }else{
            bool vert=old%W==e.p%W||(old/W!=e.p/W&&abs(y)>abs(x));
            if(vert){if(dy>=0)moves[nmove++]=dy;if(dx>=0)moves[nmove++]=dx;}
            else{if(dx>=0)moves[nmove++]=dx;if(dy>=0)moves[nmove++]=dy;}
            if(k==Bat||k==BatFast||k==BatBoss)for(int j=0;j<4&&nmove<4;j++)if(j!=dx&&j!=dy)moves[nmove++]=j;
        }
        bool moved=false;
        for(int j=0;j<nmove;j++){
            int m=moves[j];if(m<0)continue;int n=e.p+step[m];
            if(n==s.p){
                if(k==Monk){if(s.grabber<0){s.grabber=i;e.p=s.p;e.hp=min(e.strong?6:4,e.hp*(e.strong?3:4));int allies=0;for(int h=0;h<s.size;h++)if(h!=i&&s.e[h].hp>0&&s.e[h].power>0&&man(s.e[h].p,s.p)<=4)++allies;
                        gain-=8+min(allies,3)*(e.strong?20.f:11.f);}}
                else hurt(s,e.power,gain,(k==Bat||k==BatFast||k==BatBoss)?.72f:1.f);
                if(e.charge){e.charge=false;e.delay=2;e.stun=true;}
                break;
            }
            if(vacant(s,n)){
                e.p=n;moved=true;
                if(k==Blue)e.face=(m+2)%4;else if(k==Orange)e.face=(m+1)%4;else e.face=m;
                if(cell[n].trap=="TRAPDOOR"&&k!=Drake&&k!=Red&&k!=Bat&&k!=BatFast&&k!=BatBoss&&k!=Ghost&&k!=Wraith){
                    e.hp=0;gain+=isGuard(k)?26:5;}
                break;
            }
            if(e.charge&&cell[n].tile!='#'&&!walk(cell[n].tile)&&cell[n].tile){change(s,n);break;}
        }
        if(e.charge&&!moved&&e.delay==0){e.charge=false;e.delay=2;e.stun=true;}
        if(k==Zomb&&!moved&&e.face>=0)e.face=(e.face+2)%4;
        if(slow(k)&&!e.head)e.delay=max(e.delay,1);if(k==Other)e.delay=max(e.delay,e.period-1);
        if(k==Red){if(!profiles.empty())redTell(s,e);
            else if(e.firecd>0)--e.firecd;
            else if(e.p/W==s.p/W&&man(e.p,s.p)<=9){e.fire=true;e.face=axisDir(e.p,s.p);e.delay=0;}}
    }
}

