#pragma once

#include "navigation.hpp"
#include <chrono>
#include <unordered_set>

namespace vault {
constexpr int MaxUnits=12, MaxEdits=16;
struct Unit {
    int pos=0, prev=0, start=0;
    Kind kind=Unknown;
    Phase phase=Idle;
    signed char hp=1, power=1, period=1, due=0, dir=-1, fireReady=2;
    unsigned char chance=100, reach=1, chargeStep=1;
    bool stationary=false, diagonal=false, field=false, spellcaster=false;
    bool charger=false, breather=false, wanders=false;
    bool phased=false, headless=false, wet=false, grab=false;
};
struct Edit { int at=0; char terrain='?'; };
struct Blast { int pos=0; int when=0; };

struct State {
    std::array<Unit,MaxUnits> units{};
    std::array<Edit,MaxEdits> edits{};
    std::array<Blast,5> blasts{};
    std::array<int,8> collected{};
    int pos=Origin, hp=6, armor=0, food=0, bombs=0, safe=0;
    int timer=0, unitsN=0, editsN=0, blastsN=0, collectedN=0;
    int first=-1;
    bool wet=false, grab=false;
    int spike=-1, fall=-1;
    int power=1;
    Weapon weapon=Dagger;
    bool done=false, reachedUnknown=false, hasBombed=false;
    float points=0, risk=0, value=0, tempo=1, early=0;
};

struct Tactics {
    const View& v;
    const Navigation& nav;
    float hpValue;
    bool bombAllowed;
    bool pulseCast=false, inferredCast=false;
    bool knownPulseOnly=false;
    bool allowExit;

    static constexpr std::array<float,8> Discount{1.0f,0.88f,0.77f,0.68f,0.60f,0.53f,0.47f,0.41f};

    Tactics(const View& view,const Navigation& navigation)
        : v(view),nav(navigation),hpValue(9.6f+(v.p.hp<=3 ? 3.0f : 0.0f)-
                (v.p.hp>=5 && v.stagnation>=14 ? 1.4f : 0.0f)),
          bombAllowed(v.p.bombs>0 && std::none_of(v.bombs.begin(),v.bombs.end(),
                       [&](const Fuse& b){return square(b.pos,v.p.pos)<=2;})),
          allowExit(nav.goal.type==ExitGoal || nav.hurry || v.p.hp<=2) {
        bool unidentified=false;
        for (const Enemy& e:v.enemies) {
            if (e.gone || (e.phase!=Forming && e.phase!=Imminent)) continue;
            if (e.kind==Pulse) pulseCast=true;
            else {
                inferredCast|=e.spellcaster;
                unidentified=true;
            }
        }
        knownPulseOnly=pulseCast && !unidentified && v.signalCells.size()==1 &&
                       v.p.hp+v.p.armor>2;
        if (unidentified) pulseCast=false;
    }

    State start() const {
        State s;
        s.pos=v.p.pos;
        s.hp=v.p.hp;
        s.armor=v.p.armor;
        s.food=v.p.food;
        s.bombs=v.p.bombs;
        s.safe=v.p.safe ? ((v.hurtAt==v.turn || v.freshFloor) ? 2 : 1) : 0;
        s.wet=v.p.wet;
        s.grab=v.p.grabbed;
        s.power=v.p.power;
        s.weapon=v.p.weapon;
        s.spike=v.spike<0 ? -1 : v.spike-v.turn;
        s.fall=v.trapdoor<0 ? -1 : v.trapdoor-v.turn;
        std::vector<const Enemy*> seen;
        for (const Enemy& e:v.enemies) {
            if (!e.gone && (manhattan(s.pos,e.pos)<=8 ||
                (e.phase==Fire && dy(e.pos,s.pos)==0 && square(e.pos,s.pos)<=9))) seen.push_back(&e);
        }
        std::sort(seen.begin(),seen.end(),[&](const Enemy* a,const Enemy* b){
            return manhattan(a->pos,s.pos)<manhattan(b->pos,s.pos);
        });
        if (seen.size()>MaxUnits) seen.resize(MaxUnits);
        auto priority=[](const Enemy& e) {
            if (e.breather) return 100;
            if (e.charger) return 91;
            if (e.wanders && e.maxhp>=3) return 85;
            return Info[e.kind].order;
        };
        std::sort(seen.begin(),seen.end(),[&](const Enemy* a,const Enemy* b){
            int pa=priority(*a),pb=priority(*b);
            return pa>pb || (pa==pb && norm2(a->pos,s.pos)<norm2(b->pos,s.pos));
        });
        for (const Enemy* e:seen) {
            Unit u;
            u.pos=u.start=e->pos;
            u.prev=e->prev;
            u.kind=e->kind;
            u.phase=e->phase;
            u.hp=std::clamp(e->hp,1,100);
            u.power=std::clamp(e->power,0,25);
            u.period=e->headless ? 1 : e->period;
            u.due=e->cool;
            u.dir=e->dir;
            u.chance=std::clamp(static_cast<int>(100*e->ready),0,100);
            u.phased=e->phased;
            u.headless=e->headless;
            u.wet=e->wet;
            u.grab=e->grab;
            u.stationary=e->breather ? e->lastMove<0 && e->still>=3 :
                         e->still>=2 || (e->kind==Unknown && e->lastMove<0);
            u.diagonal=e->diagonal;
            u.field=e->field;
            u.spellcaster=e->spellcaster;
            u.reach=e->reach;
            u.chargeStep=e->chargeStep;
            u.charger=e->charger;
            u.breather=e->breather;
            u.wanders=e->wanders;
            if (u.kind==RedDragon || u.breather) {
                u.fireReady=static_cast<signed char>(e->fireReadyAt>=0 ?
                     std::clamp(e->fireReadyAt-v.turn,0,5) : e->age>=4 ? 0 : 2);
            }
            if (e->phase==Stun) u.due=1;
            if (e->frozen) u.due=2;
            s.units[s.unitsN++]=u;
        }
        for (const Fuse& b:v.bombs) {
            if (s.blastsN>=4 || square(b.pos,s.pos)>8) continue;
            s.blasts[s.blastsN++]={b.pos,b.turn-v.turn};
        }
        return s;
    }

    int unitAt(const State& s,int pos) const {
        for (int i=0;i<s.unitsN;++i) if (s.units[i].hp>0 && s.units[i].pos==pos) return i;
        return -1;
    }
    char terrain(const State& s,int pos) const {
        if (!interior(pos)) return '#';
        for (int i=s.editsN-1;i>=0;--i) if (s.edits[i].at==pos) return s.edits[i].terrain;
        return v.board[pos].tile;
    }
    bool modified(const State& s,int pos) const {
        for (int i=s.editsN-1;i>=0;--i) if (s.edits[i].at==pos) return true;
        return false;
    }
    bool solidProp(const State& s,int pos) const {
        const Cell& c=v.board[pos];
        return c.neutral || c.shrine || (c.chest && !modified(s,pos));
    }
    void alter(State& s,int pos,char tile='.') const {
        for (int i=0;i<s.editsN;++i) if (s.edits[i].at==pos) {
            s.edits[i].terrain=tile;
            return;
        }
        if (s.editsN<MaxEdits) s.edits[s.editsN++]={pos,tile};
    }
    bool reachable(const State& s,int pos) const {
        return walkable(terrain(s,pos)) && unitAt(s,pos)<0 && !solidProp(s,pos);
    }
    bool canShop(int pos) const {
        const Cell& c=v.board[pos];
        return c.price<0 || purchaseValue(v,c)>=3;
    }
    void hurt(State& s,int raw,float chance,bool certain=false) const {
        if (s.done || s.hp<=0 || s.safe || raw<=0 || chance<=0.f) return;
        int amount=std::max(1,raw-s.armor);
        float lethal=amount>=s.hp ? (s.timer==0 ? 96.0f : 55.0f) : 0.0f;
        float penalty=(amount*hpValue+lethal)*chance;
        if (s.timer>0 && s.timer<4) penalty*=0.88f;
        if (s.timer>=4) penalty*=0.74f;
        if (s.timer==0) s.early+=penalty;
        s.risk+=penalty*(s.timer==0 ? 1.0f : s.tempo);
        if (certain || chance>=0.79f) {
            s.hp-=amount;
            s.safe=2;
        }
    }
    void hit(State& s,int id,int amount,int d,bool knock,bool grant) const {
        Unit& u=s.units[id];
        if (u.hp<=0 || u.phased) return;
        int applied=std::min<int>(u.hp,amount);
        u.hp-=applied;
        if (grant) {
            float value=(guardian(u.kind) || u.charger || u.breather || u.hp>=4) ?
                2.95f+0.075f*std::min(20,v.struggle) : 2.25f;
            if (u.kind==Silhouette) value=0.65f;
            if (u.kind==Unknown) value+=0.25f;
            if (u.kind==Pulse || u.spellcaster) value+=1.70f;
            s.points+=s.tempo*(value*applied+(u.hp==0 ? 2.15f+0.085f*Info[u.kind].gold : 0.0f));
        }
        if (u.hp==0) {
            if (u.grab) s.grab=false;
            return;
        }
        if (d>=0 && (knock || u.kind==WhiteMonkey)) {
            int to=u.pos+Delta[d];
            if (to!=s.pos && reachable(s,to)) {
                u.prev=u.pos;
                u.pos=to;
            }
            u.due=static_cast<signed char>(s.timer+(knock ? 2 : 1));
        }
        if ((u.kind==GoldSkeleton || u.kind==BlackSkeleton) && u.hp==1) {
            u.headless=true;
            u.period=1;
            if (d>=0) u.dir=d;
            if (!knock) u.due=static_cast<signed char>(s.timer);
        }
    }
    bool attack(State& s,int d,int dest) const {
        if (s.weapon==Fists) return false;
        int original=s.pos;
        HitList list=targets(s.pos,d,s.weapon,walkable(terrain(s,dest)));
        bool any=false;
        for (int i=0;i<list.count;++i) {
            int id=unitAt(s,list.cells[i]);
            if (id<0) continue;
            Unit& u=s.units[id];
            if (u.phased || u.pos==s.pos) continue;
            if (s.timer>0 && u.kind==Silhouette && manhattan(v.p.pos,u.pos)>2) continue;
            bool lunge=s.weapon==Lance && i==1 && reachable(s,dest) && canShop(dest);
            if (s.weapon==Lance && i==1 && !lunge) break;
            if ((lunge || (s.weapon==Cat && u.pos!=dest && reachable(s,dest))) && canShop(dest)) {
                s.pos=dest;
                s.wet=water(terrain(s,dest));
            }
            hit(s,id,s.power*(lunge ? 2 : 1),d,s.weapon==Flail,true);
            any=true;
            if (!list.multi) break;
        }
        if (s.pos!=original) checkEntry(s,original);
        return any;
    }
    bool wasCollected(const State& s,int pos) const {
        for (int i=0;i<s.collectedN;++i) if (s.collected[i]==pos) return true;
        return false;
    }
    void take(State& s) const {
        if (wasCollected(s,s.pos)) return;
        const Cell& cell=v.board[s.pos];
        if (cell.loot.kind==None && cell.coins==0 && cell.price<0) return;
        if (s.collectedN<8) s.collected[s.collectedN++]=s.pos;
        if (cell.coins>0) s.points+=s.tempo*std::min(3.0f,0.09f*cell.coins+0.52f);
        Loot item=cell.price>=0 ? cell.stock : cell.loot;
        float value=lootValue(v.p,item,v.depth);
        if (cell.price>=0) value=purchaseValue(v,cell);
        if (value>0) s.points+=s.tempo*0.47f*value;
        else s.points+=s.tempo*0.95f*value;
        switch (item.kind) {
            case Blade: s.weapon=static_cast<Weapon>(item.value); s.power=(s.weapon==Titanium ? 2 : 1); break;
            case Armor: s.armor=item.value; break;
            case Food: s.food=item.value; break;
            case Supply: s.bombs+=item.value; break;
            default: break;
        }
    }
    void checkEntry(State& s,int original) const {
        char t=terrain(s,s.pos);
        if (t=='>') {
            s.done=true;
            s.points+=(allowExit ? 19.0f : 5.0f)*s.tempo;
        }
        if (original==s.pos) return;
        for (int i=0;i<s.unitsN;++i) {
            Unit& u=s.units[i];
            if (u.kind==Ghost) {
                int before=norm2(u.pos,original), after=norm2(u.pos,s.pos);
                if (before!=after) u.phased=after>0 && after<before;
            }
        }
    }
    bool playerAction(State& s,int a) const {
        const int from=s.pos;
        if (a<4) {
            if (s.grab) {
                for (int i=0;i<s.unitsN;++i) if (s.units[i].grab && s.units[i].hp>0) {
                    hit(s,i,std::max(s.power,1),a,false,true);
                    return true;
                }
                s.grab=false;
                return true;
            }
            if (s.wet) {
                s.wet=false;
                if (terrain(s,from)=='~') alter(s,from);
                s.points+=0.32f*s.tempo;
                return true;
            }
            int dest=from+Delta[a];
            if (attack(s,a,dest)) return true;
            if (unitAt(s,dest)>=0 || !canShop(dest)) return false;
            const Cell& c=v.board[dest];
            if (c.neutral || c.shrine || c.chest==3) return false;
            if (c.chest && !modified(s,dest)) {
                if (c.chest==2 && !reachable(s,dest+Delta[a])) return false;
                alter(s,dest,terrain(s,dest));
                s.points+=s.tempo*(nav.goal.pos==dest ? 1.4f : 0.55f);
                return true;
            }
            char target=terrain(s,dest);
            if (openable(target,v.p.tool)) {
                alter(s,dest,target=='=' ? '-' : target=='+' ? '/' : '.');
                s.points+=s.tempo*(a==nav.goal.first && s.timer==0 ? 1.47f : 0.55f);
                return true;
            }
            if (target=='?') {
                if (s.timer>1 || c.avoidUntil>=v.turn) return false;
                s.reachedUnknown=true;
                s.points+=s.tempo*((s.timer==0 && a==nav.goal.first) ? 1.7f : 0.2f);
            } else if (!walkable(target)) return false;
            if ((c.trap==Fall && nav.goal.type!=FallGoal) || c.trap==Spike || c.trap==Rune) {
                if (!modified(s,dest)) return false;
            }
            s.pos=dest;
            s.wet=water(target);
            checkEntry(s,from);
            if (s.timer==0) {
                s.points-=0.10f*std::min<int>(c.visit,9);
                if (c.avoidUntil>=v.turn) s.points-=1.5f;
            }
            return true;
        }
        if (a==Rest) {
            s.points-=s.tempo*(0.31f+(s.timer==0 ?
                0.58f*std::min(6,std::max(0,v.idle-1))+(v.p.multiplier>=2 ? 0.2f : 0.0f)+
                0.10f*std::min(20,v.stagnation) : 0));
            return true;
        }
        if (a==Eat) {
            if (s.food<=0 || s.grab) return false;
            int restored=std::min(s.food,v.p.maxhp-s.hp);
            float bonus=(v.p.hp<=2 ? 2.5f : 1.75f)*restored;
            float value=s.hp==v.p.maxhp && v.p.hp>3 ? 5.7f : 3.8f;
            s.points+=s.tempo*(bonus-value);
            s.hp+=restored;
            s.safe=std::max(1,s.safe);
            s.food=0;
            return true;
        }
        if (a==Bomb) {
            if (!bombAllowed || s.bombs==0 || s.blastsN>=5 || s.hasBombed || s.grab || s.timer>1) return false;
            if (s.timer!=0 && nav.goal.type!=BreachGoal) return false;
            s.blasts[s.blastsN++]={s.pos,s.timer+3};
            s.hasBombed=true;
            --s.bombs;
            s.points-=s.tempo*(nav.goal.first==Bomb ? 0.6f : 6.4f);
            return true;
        }
        return false;
    }

    void explode(State& s,int pos) const {
        for (int i=0;i<s.unitsN;++i) {
            if (square(s.units[i].pos,pos)<=1 && s.units[i].hp>0 && !s.units[i].phased) {
                hit(s,i,4,-1,false,true);
            }
        }
        for (int d=-1;d<8;++d) {
            int q=d<0 ? pos : pos+Delta[d];
            char tile=terrain(s,q);
            if (openable(tile,4) || water(tile) || tile=='i' || v.board[q].chest)
                alter(s,q,tile=='i' ? '~' : walkable(tile) && !water(tile) ? tile : '.');
            if (v.board[q].trap!=NoTrap && walkable(tile)) alter(s,q,tile);
        }
        if (square(s.pos,pos)<=1) hurt(s,4,1.0f,true);
    }
    void contact(State& s,Unit& u,float chance) const {
        if (u.kind==Monkey || u.kind==WhiteMonkey) {
            if (!s.grab) {
                s.grab=true;
                u.grab=true;
                u.hp*=u.kind==Monkey ? 4 : 3;
                u.pos=s.pos;
                float exposure=0;
                for (int i=0;i<s.unitsN;++i) {
                    const Unit& other=s.units[i];
                    if (&other==&u || other.hp<=0 || other.power<=0 || other.phased ||
                        other.grab || other.kind==Pulse) continue;
                    const int distance=manhattan(other.pos,s.pos);
                    if (distance<=3) exposure+=(4-distance)*std::max<int>(1,other.power-s.armor);
                }
                const float threat=std::min(34.0f,exposure*(u.kind==Monkey ? 1.5f : 2.1f));
                s.points-=s.tempo*((u.kind==Monkey ? 5.6f : 9.0f)+threat);
            }
        } else {
            hurt(s,u.power,chance);
        }
    }
    bool moveUnit(State& s,Unit& u,int d,int dig,float chance) const {
        const int there=u.pos+Delta[d];
        if (there==s.pos) {
            contact(s,u,chance);
            u.dir=d;
            return true;
        }
        if (reachable(s,there)) {
            u.prev=u.pos;
            u.pos=there;
            u.dir=d;
            if (!flying(u.kind) && !minotaur(u.kind) && u.kind!=RedDragon && !u.breather && !u.charger)
                u.wet=water(terrain(s,there));
            const Cell& cell=v.board[there];
            if (!flying(u.kind) && !dragon(u.kind) && !u.breather && !modified(s,there)) {
                if (cell.trap==Spike) {
                    u.hp=std::max(0,u.hp-4);
                    if (!u.hp) s.points+=s.tempo*3.8f;
                } else if (cell.trap==Bounce && cell.trapDir>=0) {
                    int land=there+Delta[cell.trapDir];
                    if (land==s.pos) contact(s,u,chance);
                    else if (reachable(s,land)) u.pos=land;
                }
            }
            return true;
        }
        const char tile=terrain(s,there);
        if (hardness(tile)<=dig || (minotaur(u.kind) && tile=='+')) {
            alter(s,there);
            u.dir=d;
            return true;
        }
        return false;
    }
    int toward(int from,int to) const {
        const int x=dx(from,to),y=dy(from,to);
        if (!x && y) return y>0 ? Down : Up;
        if (!y && x) return x>0 ? Right : Left;
        return -1;
    }
    bool clearLine(const State& s,int from,int to,int d,bool checkEnd=false) const {
        for (int q=from+Delta[d];q!=to;q+=Delta[d])
            if (!walkable(terrain(s,q)) || (checkEnd && unitAt(s,q)>=0)) return false;
        return !checkEnd || walkable(terrain(s,to));
    }
    bool seek(State& s,Unit& u,int original,int strength,float chance) const {
        const int x=dx(u.pos,s.pos),y=dy(u.pos,s.pos);
        int horizontal=x ? (x>0 ? Right : Left) : -1;
        int vertical=y ? (y>0 ? Down : Up) : -1;
        bool vseek=vertical>=0 && (horizontal<0 || std::abs(y)>std::abs(x));
        if (horizontal>=0 && vertical>=0) {
            int hp=u.pos+Delta[horizontal],vp=u.pos+Delta[vertical];
            bool ho=hp==s.pos || reachable(s,hp),ve=vp==s.pos || reachable(s,vp);
            if (ho!=ve) vseek=ve;
            else if (ho) {
                if (dy(u.pos,original)==0) vseek=false;
                else if (dx(u.pos,original)==0) vseek=true;
                else if (u.dir>=0 && u.dir<4) {
                    vseek=u.dir==Up || u.dir==Down;
                    int a=vseek ? py(u.prev) : px(u.prev);
                    int b=vseek ? py(s.pos) : px(s.pos);
                    int c=vseek ? py(original) : px(original);
                    if (a==b || a==c) vseek=std::abs(x)+(vseek ? 1 : 0)<=std::abs(y);
                }
            }
        }
        int first=vseek ? vertical : horizontal;
        int second=vseek ? horizontal : vertical;
        return (first>=0 && moveUnit(s,u,first,strength,chance)) ||
               (second>=0 && moveUnit(s,u,second,strength,chance));
    }
    void fire(State& s,Unit& u,float chance) const {
        if (u.dir<0 || u.dir>=4) return;
        for (int i=1;i<=9;++i) {
            int q=u.pos+i*Delta[u.dir];
            if (!interior(q)) break;
            char tile=terrain(s,q);
            if (!walkable(tile) && tile!='?') break;
            if (q==s.pos) hurt(s,5,chance,true);
            int victim=unitAt(s,q);
            if (victim>=0) hit(s,victim,5,u.dir,false,true);
        }
        u.phase=Idle;
        u.fireReady=static_cast<signed char>(s.timer+3);
    }
    void actUnits(State& s,int original) const {
        for (int i=0;i<s.unitsN;++i) {
            Unit& u=s.units[i];
            if (u.hp<=0 || u.grab || u.kind==Slime || u.kind==Pulse || u.phased) continue;
            if (u.due>s.timer) {
                if ((u.kind==RedDragon || u.breather) && u.phase==Idle) armFire(s,u);
                continue;
            }
            if (u.wet) {
                u.wet=false;
                if (terrain(s,u.pos)=='~') alter(s,u.pos);
                if (u.kind==Zombie) u.dir=opposite(u.dir);
                u.due=static_cast<signed char>(s.timer+u.period);
                continue;
            }
            float chance=s.timer==0 ? 0.01f*u.chance : 1.0f;
            u.due=static_cast<signed char>(s.timer+u.period);
            if (u.kind==Silhouette) {
                if (s.timer==0 && manhattan(s.pos,u.pos)==1) hurt(s,u.power,0.19f);
                continue;
            }
            if (u.phase==Fire) {
                fire(s,u,chance);
            } else if (minotaur(u.kind) || u.charger) {
                if (u.phase==Stun) u.phase=Idle;
                if (u.phase!=Charge) {
                    int d=toward(u.pos,s.pos);
                    int far=manhattan(u.pos,s.pos);
                    if (d>=0 && far<=6 && clearLine(s,u.pos,s.pos,d)) {
                        u.phase=Charge;
                        u.dir=d;
                    } else {
                        d=toward(u.pos,original);
                        if (d>=0 && original!=s.pos && manhattan(u.pos,original)<=6 &&
                            clearLine(s,u.pos,original,d,true)) {
                            u.phase=Charge;
                            u.dir=d;
                        }
                    }
                }
                if (u.phase==Charge && u.dir>=0) {
                    const int dir=u.dir;
                    for (int hop=0;hop<u.chargeStep;++hop) {
                        const int before=u.pos;
                        moveUnit(s,u,dir,u.charger ? 1 : 3,chance);
                        if (before==u.pos) {
                            u.phase=Stun;
                            u.due=static_cast<signed char>(s.timer+3);
                            break;
                        }
                    }
                } else seek(s,u,original,u.charger ? 0 : 2,chance);
            } else if (bat(u.kind) || u.wanders) {
                int moves=0, preferred=-1, best=999, attack=-1;
                for (int d=0;d<4;++d) {
                    int q=u.pos+Delta[d];
                    if (q==s.pos) { ++moves; attack=d; continue; }
                    if (!reachable(s,q)) continue;
                    ++moves;
                    int distance=4*manhattan(q,s.pos)+((d+i+s.timer)%4);
                    if (distance<best) { best=distance; preferred=d; }
                }
                if (attack>=0 && moves>0) contact(s,u,chance/moves);
                if (attack<0 || (s.timer>0 && preferred>=0)) {
                    if (preferred>=0) moveUnit(s,u,preferred,0,1);
                }
            } else if (u.headless || u.kind==Zombie || u.kind==BlueSlime || u.kind==OrangeSlime) {
                int d=u.dir;
                if (d<0) {
                    if (u.headless && u.stationary) continue;
                    d=movement(u.pos,s.pos);
                    if (d>=0 && d<4) {
                        float ratio=u.headless ? 0.28f : u.kind==BlueSlime && (d==Right || d==Left) ? 0.04f : 0.43f;
                        contact(s,u,chance*ratio);
                    }
                    d=u.kind==BlueSlime ? Down : u.kind==OrangeSlime ? Right : -1;
                    if (d<0 || u.pos+Delta[d]==s.pos) continue;
                }
                int before=u.pos;
                bool moved=moveUnit(s,u,d,0,chance);
                if (u.kind==Zombie && !moved) u.dir=opposite(d);
                if (before!=u.pos && u.kind==BlueSlime) u.dir=opposite(d);
                if (before!=u.pos && u.kind==OrangeSlime) u.dir=(d+1)%4;
            } else if (u.breather) {
                if (!u.stationary || manhattan(s.pos,u.pos)==1) seek(s,u,original,2,chance);
                armFire(s,u);
            } else if (u.kind==Unknown) {
                if (u.spellcaster) {
                    if (s.hp<=std::max<int>(1,u.power-s.armor) &&
                        manhattan(u.pos,s.pos)==1) contact(s,u,chance*0.16f);
                    continue;
                }
                if (u.phase==Other && u.dir>=0 && u.dir<4) {
                    for (int offset=1;offset<=std::max<int>(2,u.reach);++offset) {
                        int q=u.pos+offset*Delta[u.dir];
                        if (!walkable(terrain(s,q)) && terrain(s,q)!='?') break;
                        if (q==s.pos) contact(s,u,chance*0.76f);
                    }
                }
                bool inRange=square(u.pos,s.pos)<=u.reach;
                bool onAxis=dx(u.pos,s.pos)==0 || dy(u.pos,s.pos)==0;
                if (inRange) {
                    float confidence=onAxis ? 0.68f : u.diagonal ? 0.87f : 0.47f;
                    if (u.stationary && u.field) confidence*=0.20f;
                    if (u.stationary && !onAxis && !u.diagonal) confidence*=0.62f;
                    contact(s,u,chance*confidence);
                } else if (!u.stationary || (u.hp>=4 && !u.field)) {
                    seek(s,u,original,u.hp>=4 ? 1 : 0,chance*0.72f);
                }
            } else {
                int power=dragon(u.kind) ? 4 : 0;
                seek(s,u,original,power,chance);
                if (u.kind==RedDragon) armFire(s,u);
            }
        }
    }
    void armFire(State& s,Unit& u) const {
        if (s.timer<u.fireReady || s.pos==u.pos || dy(u.pos,s.pos)!=0 || square(u.pos,s.pos)>9) return;
        int d=dx(u.pos,s.pos)>0 ? Right : Left;
        if (!clearLine(s,u.pos,s.pos,d)) return;
        u.phase=Fire;
        u.dir=d;
        u.due=static_cast<signed char>(s.timer+1);
    }

    bool step(State& s,int a) const {
        if (s.done || s.hp<=0 || s.reachedUnknown) return false;
        s.tempo=Discount[std::min(7,s.timer)];
        int original=s.pos;
        if (s.timer==0) s.first=a;
        if (s.spike>=0 && (a<4 || s.timer>=s.spike)) {
            hurt(s,4,1.0f,true);
            s.spike=-1;
        }
        if (s.fall>=0 && (a<4 || s.timer>=s.fall)) {
            s.done=true;
            s.points+=nav.goal.type==FallGoal ? 5.5f : -42.0f;
            return true;
        }
        s.safe=std::max(0,s.safe-1);
        if (!playerAction(s,a)) return false;
        if (s.done) return true;
        for (int b=0;b<s.blastsN;++b) if (s.blasts[b].when==s.timer) explode(s,s.blasts[b].pos);
        if (s.hp<=0) return true;
        if (s.hp>0) actUnits(s,original);
        if (s.hp<=0) return true;

        int tile=s.pos;
        if (tile!=original && !modified(s,tile)) {
            const Cell& c=v.board[tile];
            if (c.trap==Bounce && c.trapDir>=0) {
                int dest=tile+Delta[c.trapDir];
                if (reachable(s,dest) && canShop(dest)) {
                    s.pos=dest;
                    s.wet=water(terrain(s,dest));
                    checkEntry(s,tile);
                }
            } else if (c.trap==BombTrap && s.blastsN<5) {
                bool planted=false;
                for(int i=0;i<s.blastsN;++i) if (s.blasts[i].pos==tile) planted=true;
                if (!planted) s.blasts[s.blastsN++]={tile,s.timer+3};
            } else if (c.trap==Fall) s.fall=s.timer+3;
        }
        // A bounce can change the square occupied when the signal resolves.
        if ((s.timer==0 && v.board[s.pos].signal==2) || (s.timer==1 && v.board[s.pos].signal==1)) {
            bool liveCaster=false;
            for (int i=0;i<s.unitsN;++i) {
                const Unit& u=s.units[i];
                if (u.kind==Pulse && u.hp>0 && (u.phase==Forming || u.phase==Imminent)) liveCaster=true;
            }
            if (!knownPulseOnly || liveCaster) {
                int damage=pulseCast ? 2 : inferredCast ? 3 : 4;
                hurt(s,damage,1.0f,true);
            }
        }
        take(s);
        if (s.pos!=original) {
            float progress=nav.toGoal(v.p.pos,original)-nav.toGoal(v.p.pos,s.pos);
            s.points+=std::clamp(progress,-2.4f,2.4f)*0.65f*s.tempo;
        }
        if (s.timer==0) {
            if (a==nav.goal.first) s.points+=0.64f+(v.idle>=4 ? 0.4f : 0.0f);
            if (s.pos==v.recent[1] && s.pos!=original) s.points-=0.68f;
            if (s.pos==v.recent[3] && s.pos!=original) s.points-=0.36f;
            if (s.pos==v.recent[5] && s.pos!=original) s.points-=0.23f;
            if (v.stagnation>4 && s.pos!=original &&
                std::find(v.recent.begin()+3,v.recent.end(),s.pos)!=v.recent.end())
                s.points-=std::min(1.5f,0.07f*v.stagnation);
            if (v.struggle>6 && s.pos!=original)
                s.points-=0.09f*std::min<int>(10,v.board[s.pos].visit);
            if (s.pos!=original && nav.goal.type==LootGoal && s.pos==nav.goal.pos)
                s.points+=0.7f;
        }
        if (s.pos==original && a<4 && s.timer==0 && v.board[tile+Delta[a]].trap==Bounce &&
            !modified(s,tile+Delta[a])) s.points-=0.28f;
        ++s.timer;
        return true;
    }

    float score(State& s) const {
        float baseline=nav.toGoal(v.p.pos,v.p.pos);
        float progress=baseline-nav.toGoal(v.p.pos,s.pos);
        if (nav.goal.type==EnemyGoal && nav.goal.pos>=0 && nav.goal.pos!=s.pos) {
            const int target=nav.goal.enemy>=0 ? nav.goal.enemy : nav.goal.pos;
            for (int i=0;i<s.unitsN;++i) if (s.units[i].start==target && s.units[i].hp==0)
                progress=std::max(2.3f,progress);
        }
        progress=std::clamp(progress,-7.0f,7.0f);
        float proximity=0;
        for(int i=0;i<s.unitsN;++i) {
            const Unit& u=s.units[i];
            if (u.hp<=0 || u.grab || u.phased || u.kind==Slime || u.kind==Silhouette || u.kind==Pulse) continue;
            if (u.due<=s.timer && manhattan(u.pos,s.pos)==1 && u.hp>s.power && u.power>0)
                proximity+=0.70f+(u.power>=s.hp ? 0.85f : 0.0f);
        }
        float blastPressure=0;
        for (int i=0;i<s.blastsN;++i) {
            const Blast& b=s.blasts[i];
            if (b.when<s.timer || b.when>s.timer+2) continue;
            if (square(b.pos,s.pos)<=1) blastPressure+=b.when==s.timer ? 7.5f : 2.1f;
        }
        float progressWeight=1.22f + std::min(0.55f,0.028f*v.stagnation);
        if (nav.goal.type==ExitGoal && v.limit-v.beat<=baseline+12) progressWeight+=1.83f;
        return s.points+progressWeight*progress-s.risk-0.15f*s.early-proximity-blastPressure-
               (s.hp<=0 ? 140.0f : 0.0f);
    }

    uint64_t hash(const State& s) const {
        uint64_t h=14695981039346656037ull;
        auto mix=[&](int n){ h=(h^static_cast<uint32_t>(n))*1099511628211ull; };
        mix(s.pos); mix(s.hp); mix(s.safe); mix(s.wet); mix(s.grab); mix(s.food); mix(s.armor); mix(s.first);
        mix(s.weapon); mix(s.bombs); mix(s.fall); mix(s.done);
        for (int i=0;i<s.unitsN;++i) {
            const Unit& u=s.units[i];
            mix(u.hp);
            if (u.hp>0) { mix(u.pos); mix(u.due+16*u.dir+256*u.phase+4096*u.phased); }
        }
        for (int i=0;i<s.editsN;++i) mix(256*s.edits[i].at+s.edits[i].terrain);
        for (int i=0;i<s.blastsN;++i) mix(16*s.blasts[i].pos+s.blasts[i].when);
        return h;
    }

    bool hasBlastTarget(const State& opening) const {
        int threat=0;
        for (int i=0;i<opening.unitsN;++i) {
            const Unit& u=opening.units[i];
            if (u.kind==Unknown || u.kind==Silhouette || manhattan(u.pos,opening.pos)>4) continue;
            if (guardian(u.kind) || u.hp>=3) return true;
            if (u.power>=2 || u.kind==WhiteMonkey) ++threat;
        }
        return threat>=2;
    }

    int choose() const {
        // Bound both the number of candidate plans and the search time per beat.
        constexpr int Width=34;
        int depthLimit=(v.struggle>7 || (!v.bombs.empty())) ? 6 : 5;
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(10);
        const State opening=start();
        std::vector<State> beam, next;
        beam.reserve(Width);
        next.reserve(Width*7);
        beam.push_back(opening);
        std::unordered_set<uint64_t> unique;
        unique.reserve(Width*7);
        std::array<float,7> bestValue;
        bestValue.fill(-Far);
        std::array<float,7> backup=bestValue;
        std::array<bool,7> survives{};
        for (int depth=0;depth<depthLimit && !beam.empty();++depth) {
            if (depth>1 && std::chrono::steady_clock::now()>deadline) break;
            next.clear();
            for (const State& node:beam) {
                for (int action=0;action<=Bomb;++action) {
                    if (action==Bomb && (depth>0 || !bombAllowed ||
                        (nav.goal.first!=Bomb && !hasBlastTarget(opening)))) continue;
                    State trial=node;
                    if (!step(trial,action)) continue;
                    trial.value=score(trial);
                    if (depth==0) {
                        backup[trial.first]=trial.value;
                        survives[trial.first]=trial.hp>0;
                    }
                    if (depth+1==depthLimit || trial.done || trial.hp<=0 || trial.reachedUnknown) {
                        float scaled=trial.value;
                        if (trial.reachedUnknown && !trial.done && trial.hp>0) scaled+=0.45f;
                        bestValue[trial.first]=std::max(bestValue[trial.first],scaled);
                    } else {
                        next.push_back(trial);
                    }
                }
            }
            std::sort(next.begin(),next.end(),[](const State& a,const State& b){ return a.value>b.value; });
            unique.clear();
            beam.clear();
            std::array<int,7> sameFirst{};
            for (State& s:next) {
                if (static_cast<int>(beam.size())>=Width) break;
                if (sameFirst[s.first]>=10 || !unique.insert(hash(s)).second) continue;
                ++sameFirst[s.first];
                beam.push_back(std::move(s));
            }
        }
        const auto& scores=*std::max_element(bestValue.begin(),bestValue.end())<=-Far ? backup : bestValue;
        int best=Rest;
        float strength=-Far;
        const bool hasSurvivor=std::any_of(survives.begin(),survives.end(),[](bool s){return s;});
        for (int a=0;a<=Bomb;++a) {
            if ((hasSurvivor && !survives[a]) || scores[a]<=strength) continue;
            best=a;
            strength=scores[a];
        }
        if (strength<=-Far && hasSurvivor) {
            for (int a=0;a<=Bomb;++a) if (survives[a] && backup[a]>strength) {
                best=a;
                strength=backup[a];
            }
        }
        return best;
    }
};
}

