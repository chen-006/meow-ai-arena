void prepareThrows(const Fight& s){
    fill(landing,landing+4,0);
    if(!(weapon=="SHORT_BLADE"||weapon=="HEAVY_BLADE"||weapon=="PIKE"))return;
    for(int k=0;k<4;k++){
        int last=me,count=0;bool finish=false,unknown=false;
        for(int n=1;n<=15;n++){
            int p=me+step[k]*n;
            if(!cell[p].tile){unknown=true;break;}
            if(!walk(cell[p].tile)||cell[p].chest=="chest")break;
            last=p;int ix=occupant(s,p);if(ix<0)continue;
            const auto& e=s.e[ix];if(e.hp<=weaponDamage){++count;if(isGuard(e.kind)||e.kind==Other)finish=true;}
            if(weaponKind==1)break;
        }
        if(last==me||unknown||cell[last].trap=="TRAPDOOR")continue;
        if(!finish||man(me,last)>(weaponKind==1?7:6))continue;
        bool safe=true;for(int ix=0;ix<s.size;ix++){auto& e=s.e[ix];
            bool hitLine=axisDir(me,e.p)==k&&man(me,e.p)<=man(me,last)&&!e.phase;
            if(hitLine&&e.hp<=weaponDamage)continue;
            if(min(man(me,e.p),man(last,e.p))<=4 && e.kind!=Green && e.kind!=Blue)safe=false;}
        if(safe)landing[k]=last;
    }
}
bool inRay(int p,const Ray& ray){
    if(axisDir(ray.source,p)!=ray.dk||man(p,ray.source)>9)return false;
    for(int n=ray.source+step[ray.dk];n!=p;n+=step[ray.dk])
        if(cell[n].tile&&!walk(cell[n].tile))return false;
    return true;
}
bool simulate(Fight& s,int act,int age,float& gain){
    int old=s.p;bool planted=false,swung=false;
    if(s.grabber>=0&&act>=4)return false;
    if(act<4){
        int n=s.p+step[act];auto& c=cell[n];
        if(s.grabber>=0){auto& e=s.e[s.grabber];e.hp-=weaponDamage;if(e.hp<=0)s.grabber=-1;gain+=1.5f;}
        else if(s.water){s.water=false;gain+=.35f;}
        else if(swing(s,act,gain)){swung=true;}
        else if(vacant(s,n))s.p=n;
        else if(c.tile && !walk(c.tile) && cost(n)<9e4 && !changed(s,n)){change(s,n);gain+=.15f;}
        else if(!c.chest.empty()&&c.chest!="crate"&&!changed(s,n)){change(s,n);gain+=2.6f;}
        else return false;
     }else if(act>=8){
        int k=act-8;if(age>0||!s.armed||!landing[k]||s.grabber>=0)return false;
        s.armed=false;s.dropped=landing[k];gain-=6.f+man(s.p,s.dropped)*1.4f;
        for(int n=1;n<=man(s.p,s.dropped);n++){
            int ix=occupant(s,s.p+step[k]*n);if(ix>=0)hit(s,ix,weaponDamage,k,gain);
        }
    }else if(act==5){
        if(!s.food || (s.hp>=full && age>0))return false;
        int healed=min(full-s.hp,s.food);s.hp+=healed;s.food=0;s.immune=max(s.immune,1);
        gain+=healed*12.f-13.f;
    }else if(act==6){
        if(!s.bombs||s.bpos||age>2)return false;
        bool valuable=false;int cluster=0;
        for(int i=0;i<s.size;i++)if(s.e[i].hp>0&&man(s.e[i].p,s.p)<=6){
            if(isGuard(s.e[i].kind)||s.e[i].kind==Other)valuable=true;
            if(man(s.e[i].p,s.p)<=3)++cluster;
        }
        if(!valuable && cluster<3)return false;
        s.bpos=s.p;s.fuse=3;s.bombs--;planted=true;gain-=s.bombs?7.f:depth<3&&hp>=4&&cluster<=1?21.f:depth==3?5.f:10.f;
    }else gain-=1.3f+min(10,max(0,heat[me]-2))*(age==0?4.0f:.25f);
    int q=s.p;auto& c=cell[q];
    int trackedBomb=s.bpos;
    if(s.bpos&&!planted&&--s.fuse<=0)detonate(s,gain);
    for(auto [p,time]:visibleBombs)if(p!=trackedBomb&&time==age+1&&cheb(s.p,p)<=1)hurt(s,4,gain);
    if(s.bpos && s.hp<=max(1,4-arm) && s.fuse<=2 && cheb(s.p,s.bpos)<=1)gain-=s.fuse==1?12.f:3.f;
    if(!age && s.hp>0){for(auto& ray:rays){if(!inRay(s.p,ray))continue;
        bool killed=false;for(int k=0;k<s.size;k++)if(s.e[k].p==ray.source && s.e[k].hp<=0)killed=true;
        if(!killed){hurt(s,5,gain);break;}}}
    if(s.hp>0)beasts(s,old,age,gain);
    if(age<3 && s.hp>0 && !s.food && !s.immune){
        bool lineThreat=false;for(int i=0;i<s.size;i++){auto& e=s.e[i];
            if(e.hp>0&&e.kind==Red&&e.p/W==s.p/W&&man(e.p,s.p)<=9){lineThreat=true;break;}}
        if(lineThreat){bool escape=false;for(int k:{1,3}){int n=s.p+step[k];
            if(!vacant(s,n)||s.water||s.grabber>=0||cell[n].trap=="TRAPDOOR"||cell[n].shadow==beat)continue;
            Fight trial=s;float extra=0;if(!swing(trial,k,extra)||trial.p/W!=s.p/W){escape=true;break;}}
            if(!escape)gain-=s.hp<=max(1,5-arm)?29.f:10.f;
        }
    }
    if(s.hp>0&&s.p!=old){
        if(!changed(s,q)){
            if(c.trap=="TRAPDOOR")gain-=depth==3?480:170;
            if(c.trap=="SPIKE")hurt(s,4,gain);
            if(c.trap=="BOMB_TRAP"&&!s.bpos){s.bpos=q;s.fuse=3;}
            if(c.trap.starts_with("BOUNCE")){
                if(c.bounce>=0 && vacant(s,q+step[c.bounce]))s.p=q+step[c.bounce];
                else if(c.bounce<0)gain-=4;
            }
        }
        if(s.p!=q&&cell[s.p].trap=="TRAPDOOR")gain-=depth==3?480:170;
        s.water=cell[s.p].tile=='~'||cell[s.p].tile=='w';
        if(s.water)gain-=.65f;
        if(!s.armed&&s.p==s.dropped){s.armed=true;s.dropped=0;gain+=8;}
        if(cell[s.p].tile=='f')gain-=4;
        if(weaponValue(cell[s.p].ground)&&weaponValue(cell[s.p].ground)<weaponValue(weapon))gain-=17;
        if(!cell[s.p].shop.empty()&&cell[s.p].price<=coins&&value(cell[s.p].shop)<=0)gain-=8;
    }
    int now=beat+age;
    auto& turf=cell[s.p];
    if(turf.hitBeat[now&1]==now)hurt(s,4,gain);
    else if(turf.repeats>=1 && turf.markPeriod>0 && now-turf.formed<=min(16,turf.markPeriod*2+1) && now>turf.formed+1 && (now-turf.formed-1)%turf.markPeriod==0 && !s.immune)
        gain-=s.hp<=max(1,3-arm)?34.f:11.f;
    if(s.futureMark[age&1]==s.p)hurt(s,2,gain);
    int mark=0,pressure=0,strongest=0;
    for(int i=0;i<s.size;i++){auto& e=s.e[i];if(e.hp<=0||e.phase)continue;
        if(e.kind==Marker){int cycle=cell[e.p].markCycle;if(cycle>0&&(now+1-cycle)%4==0&&cheb(e.p,s.p)<=6)mark=s.p;}
        else if(e.power>0 && !e.warningOnly && man(e.p,s.p)<=3 && (e.hp>weaponDamage || s.hp<=max(1,e.power-arm))){
            ++pressure;strongest=max(strongest,e.power);}
    }
    for(auto& v:lost){
        if(v.marker){int cycle=cell[v.p].markCycle;if(cycle>0&&(now+1-cycle)%4==0&&cheb(v.p,s.p)<=6)mark=s.p;}
        else if(age==0&&!s.immune){int gap=man(v.p,s.p);bool exposed=gap<=1||(axisDir(v.p,s.p)>=0&&gap<=v.reach)||(v.diagonal&&cheb(v.p,s.p)==1);
            if(exposed)gain-=(s.hp<=max(1,v.strength-arm)?17.f:5.f)/(1+beat-v.seen);}
    }
    s.futureMark[age&1]=mark;
    if(age<3 && pressure && !s.immune && !s.food){int exits=0;
        for(int d:step){int n=s.p+d;if(vacant(s,n)&&cell[n].trap!="TRAPDOOR"&&cell[n].trap!="SPIKE"&&cell[n].hitBeat[(now+1)&1]!=now+1)++exits;}
        if(s.water||s.grabber>=0)exits=0;
        float factor=s.hp<=max(1,strongest-arm)?1.f:.48f;
        gain-=factor*(max(0,2-exits)*(4.f+min(pressure,3)*2.1f)+max(0,pressure-1)*1.8f);
    }
    if(age==0 && cell[s.p].signal==1)gain-=.8f;
    if(s.immune>0)--s.immune;
    float before=route[old],after=route[s.p];
    if(before<1e4f && after<1e4f)gain+=clamp(before-after,-3.8f,3.8f)*2.35f;
    else gain+=(man(old,tacticGoal)-man(s.p,tacticGoal))*1.35f;
    if(age==0&&act==navMove)gain+=searching?6.f:2.1f;
    if(searching&&age<3&&s.p!=old && before<1e4f&&after<1e4f)gain+=clamp(before-after,-3.f,3.f)*1.5f;
    if(old!=s.p){gain-=min(5,cell[s.p].visits)*.13f;
        if(s.p==tacticGoal)gain+=2;
        if(cell[s.p].tile=='>')gain+=65;}
    if(age==0&&old!=s.p&&cell[s.p].shadow==beat){gain-=3;
        if(!s.immune&&(cell[old].signal==2||!rays.empty()))gain-=s.hp<=4?18:8;}
    if(age==0&&act<4&&!swung&&cell[old].returnCount[act]&&beat-cell[old].returnBeat[act]<=9)gain-=10+12*cell[old].returnCount[act];
    if(age==0 && old!=s.p)gain-=min(14,max(0,heat[s.p]-1))*2.5f;
    if(age==0 && old==s.p && act<4 && gain<1.5f)gain-=min(12,max(0,heat[s.p]-2))*2;
    ++s.age;return true;
}
uint64_t fingerprint(const Fight& s){
    uint64_t a=uint64_t(s.p)*11939+9321*s.armed+s.hp+9*(s.immune+4*s.water)+17*(s.food+23*s.bombs)+37*(s.bpos+71*s.fuse);
    for(int i=0;i<s.size;i++){const auto& e=s.e[i];
        a=a*1000003u+uint64_t(e.hp>0?e.p+N*(e.hp*16+e.delay+(e.charge?4:0)+(e.phase?8:0)):0);}
    a=a*23419+s.futureMark[0]+31*s.futureMark[1];
    for(int i=0;i<s.nedit;i++)a=a*54059+s.edits[i];
    return a;
}
int combat(Fight base){
    vector<Fight> layer{base},buf;buf.reserve(260);
    constexpr int maxWidth=42;
    bool tricky=false;for(int i=0;i<base.size;i++)if(base.e[i].kind==Red||base.e[i].kind==Other||base.e[i].kind==Mino||base.e[i].kind==Marker){tricky=true;break;}
    tricky=tricky&&!profiles.empty();int width=tricky?maxWidth:27,horizon=tricky?7:6;
    constexpr float disc[]={1,.86f,.74f,.64f,.55f,.47f,.40f};
    for(int age=0;age<horizon;age++){
        buf.clear();
        for(const auto& p:layer){
            if(p.hp<=0||cell[p.p].tile=='>'){buf.push_back(p);continue;}
            for(int a=0;a<=(age==0?11:6);a++){if(a==7)continue;Fight s=p;float gain=0;if(!simulate(s,a,age,gain))continue;
                if(!age)s.first=a;s.score+=gain*disc[age];
                buf.push_back(s);}
        }
        if(buf.empty())break;
        if(!age&&!profiles.empty()&&any_of(buf.begin(),buf.end(),[](const Fight& s){return s.hp>0;}))
            buf.erase(remove_if(buf.begin(),buf.end(),[](const Fight& s){return s.hp<=0;}),buf.end());
        sort(buf.begin(),buf.end(),[](const Fight& a,const Fight& b){return a.score>b.score;});
        layer.clear();array<uint64_t,maxWidth> seen{};int n=0;
        for(auto& s:buf){uint64_t key=fingerprint(s);
            if(find(seen.begin(),seen.begin()+n,key)!=seen.begin()+n)continue;
            seen[n++]=key;layer.push_back(s);if(n==width)break;}
    }
    return layer.empty()||layer.front().first<0?navMove:layer.front().first;
}
int decide(Node j){
    weaponKind=weapon=="PIKE"?1:weapon=="LONGSWORD"?2:weapon=="LANCE"?3:weapon=="CLEAVER"?4:
        weapon=="CAT"?5:weapon=="WHIP"?6:weapon=="FLAIL"?7:weapon=="FISTS"?8:0;
    weaponDamage=weapon=="HEAVY_BLADE"?2:1;
    initialFood=food=="Food1"?2:food=="Food2"?4:food=="Food3"?6:food=="Food4"?8:0;
    auto base=initial(j);prepareThrows(base);
    if(grab)return lastAction=0;
    auto [go,t]=navigate();tacticGoal=t;navMove=go;
    if(go==4&&t==me&&!water){
        bool trapped=false;for(int d:step){auto& c=cell[me+d];trapped|=!c.trap.empty()||c.tile=='s'||c.tile=='c'||c.tile=='g'||c.tile=='G';}
        if(trapped&&base.bpos==me&&base.fuse==1&&initialFood)return lastAction=5;
        if(trapped&&bombs&&!base.bpos&&(hp>max(1,4-arm)||initialFood))return lastAction=6;
    }

    int near=99;
    for(int i=0;i<base.size;i++)near=min(near,man(me,base.e[i].p)-(isGuard(base.e[i].kind)?2:0));
    bool danger=(!lost.empty()||!rays.empty()||near<=4||base.bpos||cell[me].signal||!j["signals"].value().empty()||j["signals"].begin()!=j["signals"].end());
    if(!danger){
        if(initialFood&&(full-hp>=initialFood||hp<=2))return lastAction=5;
        if(water)return lastAction=go<4?go:0;
        if(go==4&&bombs>0){for(int k:step)if(cell[me+k].trap=="TRAPDOOR")return lastAction=6;}
        return lastAction=go;
    }
    routeTo(t);
    int result=combat(base);if(result>=8)recover=landing[result-8];return lastAction=result;
}

