#pragma once

#include "view.hpp"
#include <queue>
#include <utility>

namespace vault {
constexpr float Far=1e8f;

struct HitList {
    std::array<int,5> cells{};
    int count=0;
    bool multi=false;
};

inline HitList targets(int pos, int d, Weapon weapon, bool reachOpen) {
    const int step=Delta[d], side=Delta[(d+3)%4];
    HitList h;
    h.cells[h.count++]=pos+step;
    h.multi=weapon==Longsword || weapon==Cleaver || weapon==Flail;
    if ((weapon==Pike || weapon==Longsword || weapon==Lance) && reachOpen)
        h.cells[h.count++]=pos+2*step;
    if (weapon==Cleaver || weapon==Whip || weapon==Cat) {
        h.cells[h.count++]=pos+step+side;
        h.cells[h.count++]=pos+step-side;
    }
    if (weapon==Whip) {
        h.cells[h.count++]=pos+step+2*side;
        h.cells[h.count++]=pos+step-2*side;
    }
    if (weapon==Cat) {
        h.cells[h.count++]=pos+side;
        h.cells[h.count++]=pos-side;
    }
    if (weapon==Flail) {
        h.cells={pos+step+side,pos+side,pos+step-side,pos-side,pos+step};
        h.count=5;
    }
    return h;
}



inline float weaponValue(Weapon weapon) {
    constexpr float values[]{0,1.0f,5.9f,4.2f,4.8f,4.5f,6.2f,4.1f,5.8f,7.2f};
    return values[weapon];
}
inline float lootValue(const Player& p, const Loot& loot, int depth) {
    switch (loot.kind) {
        case Blade: {
            float diff=weaponValue(static_cast<Weapon>(loot.value))-weaponValue(p.weapon);
            if (p.weapon==Fists && loot.value!=Fists) return 15;
            return diff>0 ? 3.4f+1.38f*diff : diff*2.2f;
        }
        case Armor: return loot.value>p.armor ? 11.3f+1.5f*(loot.value-p.armor) : (loot.value-p.armor)*7.5f;
        case Food: {
            int missing=p.maxhp-p.hp;
            return loot.value>p.food ? (p.food ? 4.7f : 7.0f)+0.8f*std::min(loot.value,missing) :
                   p.food==loot.value ? 0 : -2.1f;
        }
        case Tool: return loot.value>p.tool ? 6.8f : (loot.value-p.tool)*3.1f;
        case Light: return loot.value>p.torch ? (depth<3 ? 7.3f : 5.8f) : (loot.value-p.torch)*2.1f;
        case Supply: return p.bombs<4 ? 4.8f+0.9f*loot.value : 2.4f;
        default: return 0;
    }
}
inline float purchaseValue(const View& v, const Cell& c) {
    if (c.price<0 || !c.buyable || c.price>v.p.coins) return -20;
    float value=lootValue(v.p,c.stock,v.depth);
    if (value<=0) return -20;
    if (c.stock.kind==Supply && v.p.bombs>0) return -20;
    if (c.stock.kind==Food && v.p.food) return -20;
    return value - 0.018f*c.price;
}

enum GoalType { Roam, LootGoal, ChestGoal, ExitGoal, EnemyGoal, BreachGoal, FallGoal };
struct Goal {
    int pos=-1;
    int first=Rest;
    GoalType type=Roam;
    float weight=-Far;
    int enemy=-1;
};

struct Navigation {
    std::vector<float> cost = std::vector<float>(Area, Far);
    std::vector<float> back = std::vector<float>(Area, Far);
    std::vector<float> enemyCost = std::vector<float>(Area);
    std::vector<int> root = std::vector<int>(Area, Rest);
    std::vector<int> reached, enemyCells;
    int stairs=-1, locked=-1;
    Goal goal;
    bool hurry=false;
    bool exitSoon=false;


    float stepCost(const View& v,int from,int to,bool allowFall=false) const {
        if (!interior(to)) return Far;
        const Cell& c=v.board[to];
        if (c.neutral || c.shrine || c.trap==Spike || c.trap==Rune ||
            (c.trap==Fall && !allowFall) || c.tile=='#' || c.chest==3) return Far;
        if (c.price>=0 && purchaseValue(v,c)<3.0f) return Far;
        if (c.chest==2) {
            int next=to+(to-from);
            if (!interior(next) || !walkable(v.board[next].tile) || v.board[next].chest ||
                v.board[next].neutral || (v.board[next].price>=0)) return Far;
        }
        float extra=0;
        if (c.tile=='?') extra=2.4f;
        else if (walkable(c.tile)) extra=water(c.tile) ? 1.25f : 0;
        else if (openable(c.tile,v.p.tool)) extra=(hardness(c.tile)<99 ? 1.32f : 1.05f);
        else return Far;
        if (c.signal) extra+=c.signal==2 ? 4.6f : 1.9f;
        if (c.trap==Bounce) extra+=1.25f;
        if (c.trap==BombTrap) extra+=1.6f;
        if (c.chest) extra+=c.chest==2 ? 1.5f : 1.0f;
        if (c.avoidUntil>=v.turn) extra+=3.8f;
        extra+=0.055f*std::min<int>(c.visit,12);
        if (v.stagnation>4 && c.lastVisit>=v.turn-9) extra+=std::min(0.7f,0.055f*v.stagnation);
        float item=lootValue(v.p,c.loot,v.depth);
        extra+=item<0 ? std::min(9.0f,-item*0.47f) : 0;
        return 1.0f+extra+enemyCost[to];
    }
    int landing(const View& v,int to) const {
        const Cell& c=v.board[to];
        if (c.trap!=Bounce || c.trapDir<0 || !walkable(c.tile) || c.chest) return to;
        int land=to+Delta[c.trapDir];
        if (!interior(land)) return to;
        const Cell& dst=v.board[land];
        if (walkable(dst.tile) && !dst.chest && !dst.neutral && enemyCost[land]<1) return land;
        return to;
    }
    float frontier(const View& v,int pos) const {
        const Cell& c=v.board[pos];
        int unknown=0, unknownRays=0, doors=0, openNeighbours=0, connector=0, bedrock=0;
        for (int d:Delta) {
            int next=pos+d;
            if (!interior(next)) continue;
            char tile=v.board[next].tile;
            bool orthogonal=(std::abs(d)==1 || std::abs(d)==Side);
            if (tile=='?' && v.board[next].avoidUntil<v.turn) {
                unknown+=orthogonal ? 3 : 1;
                if (orthogonal && interior(next+d) && v.board[next+d].tile=='?') ++unknownRays;
            }
            if (orthogonal) {
                if ((tile=='+' || tile=='=') && v.board[next].visit==0) ++doors;
                if (walkable(tile) && v.board[next].visit==0) ++openNeighbours;
                if (tile=='#') ++bedrock;
                if (interior(next+d) && walkable(v.board[next+d].tile) && v.board[next+d].visit==0)
                    ++connector;
            }
        }
        if (c.tile=='?') {
            if (c.avoidUntil>=v.turn) return 0;
            return 2.65f+0.16f*unknown+0.28f*unknownRays+0.34f*connector-0.35f*bedrock;
        }
        float base=(c.tile=='+' || c.tile=='=') && c.visit==0 ? 6.0f : 0;
        if (unknown) base+=1.65f+0.21f*unknown+0.48f*unknownRays;
        base+=0.56f*doors+0.38f*openNeighbours;
        if (walkable(c.tile) || c.tile=='+' || c.tile=='=') {
            float gain=0.0f;
            for (int d=0;d<4;++d) {
                bool open=true;
                for (int distance=1;distance<=3;++distance) {
                    int q=pos+distance*Delta[d];
                    if (!interior(q)) break;
                    char tile=v.board[q].tile;
                    if (tile=='?') {
                        if (distance>=2) gain+=open ? 0.33f : 0.12f;
                        open=false;
                    } else if (!walkable(tile)) {
                        break;
                    }
                    if (distance>=2 && walkable(tile)) {
                        for (int side : {Delta[(d+1)%4],Delta[(d+3)%4]})
                            if (v.board[q+side].tile=='?') gain+=0.17f;
                    }
                }
            }
            base+=gain;
        }
        if (!c.visit && base<1.5f && walkable(c.tile)) base=1.5f;
        if (hardness(c.tile)<99) {
            base*=0.43f;
            base+=0.43f*connector+0.27f*openNeighbours-0.20f*bedrock;
        } else if (c.tile=='/' || c.tile=='-') {
            base+=c.visit==0 ? 0.55f : 0.0f;
        }
        return std::max(0.0f,base-1.12f*std::min<int>(c.visit,5));
    }
    bool boxedByPads(const View& v,int p) const {
        int bounced=0;
        for (int d=0;d<4;++d) {
            int q=p+Delta[d];
            if (v.board[q].trap==Bounce && landing(v,q)==p) {
                ++bounced;
                continue;
            }
            if (stepCost(v,p,q)<Far) return false;
        }
        return bounced>=2;
    }

    void route(const View& v) {
        for (int q:reached) {
            cost[q]=Far;
            root[q]=Rest;
        }
        reached.clear();
        for (int q:enemyCells) enemyCost[q]=0;
        enemyCells.clear();
        for (const Enemy& e:v.enemies) {
            if (e.gone || e.phased || e.grab) continue;
            enemyCost[e.pos]=e.kind==Silhouette ? 0.95f : 0.95f+0.60f*e.hp;
            enemyCells.push_back(e.pos);
        }
        using Entry=std::pair<float,int>;
        std::priority_queue<Entry,std::vector<Entry>,std::greater<Entry>> queue;
        int start=v.p.pos;
        cost[start]=0;
        reached.push_back(start);
        queue.push({0,start});
        while (!queue.empty()) {
            auto [d,p]=queue.top();
            queue.pop();
            if (d>cost[p]) continue;
            if (p!=start && (v.board[p].tile=='?' || v.board[p].tile=='>')) continue;
            for (int k=0;k<4;++k) {
                int to=p+Delta[k];
                float w=stepCost(v,p,to);
                if (w>=Far) continue;
                int land=landing(v,to);
                if (land==p) continue;
                if (land!=to) {
                    if (stepCost(v,p,land)>=Far) continue;
                    if (boxedByPads(v,land)) w+=10.0f;
                }
                if (d+w<cost[land]) {
                    if (cost[land]>=Far) reached.push_back(land);
                    cost[land]=d+w;
                    root[land]=p==start ? k : root[p];
                    queue.push({d+w,land});
                }
            }
        }
    }

    bool stationary(const View& v,const Enemy& e) const {
        if (e.kind==Pulse) return true;
        if (e.kind==Unknown && (e.spellcaster || (e.field && e.still>=3))) return true;
        return e.headless && e.still>=2 &&
               (e.dir<0 || !walkable(v.board[e.pos+Delta[e.dir]].tile));
    }

    // Route to an attack position around a stationary enemy.
    std::pair<int,int> attackStance(const View& v,const Enemy& e) const {
        int stance=-1, direction=Rest;
        float shortest=Far;
        if (v.p.weapon==Fists) return {stance,direction};
        for (int y=-2;y<=2;++y) {
            for (int x=-2;x<=2;++x) {
                int from=e.pos+x+y*Side;
                if (!interior(from) || from==e.pos || cost[from]>=Far) continue;
                const Cell& c=v.board[from];
                if (!walkable(c.tile) || c.tile=='>' ||
                    (from!=v.p.pos && (c.chest || c.trap==Fall || c.trap==Spike))) continue;
                if (e.headless && e.dir>=0 && from==e.pos+Delta[e.dir]) continue;
                for (int d=0;d<4;++d) {
                    int near=from+Delta[d];
                    HitList reach=targets(from,d,v.p.weapon,walkable(v.board[near].tile));
                    if (v.p.weapon==Lance && reach.count==2 && near!=e.pos &&
                        (v.board[near].chest || enemyCost[near]>=1.0f)) reach.count=1;
                    auto end=reach.cells.begin()+reach.count;
                    if (std::find(reach.cells.begin(),end,e.pos)==end) continue;
                    float dist=cost[from]+0.20f*manhattan(from,e.pos);
                    if (dist<shortest) { shortest=dist; stance=from; direction=d; }
                }
            }
        }
        return {stance,direction};
    }

    Goal select(View& v) {
        route(v);
        int start=v.p.pos;
        stairs=locked=-1;
        for (int pos:v.known) {
            char t=v.board[pos].tile;
            if (t=='>') stairs=pos;
            if (t=='<') locked=pos;
        }
        int remaining=std::max(0,v.limit-v.beat);
        hurry=remaining<38;
        bool needExplore=stairs<0 && (remaining<65 || v.depth==3);
        float survivalPriority=remaining<65 ? 1.24f : 1.0f;
        exitSoon=stairs>=0 && cost[stairs]<Far;
        goal={};
        if (stairs==start) return goal={start,Stairs,ExitGoal,100};
        float bestFrontier=0;
        bool weak=weaponValue(v.p.weapon)<=1.1f;
        auto add=[&](int pos,float value,GoalType type,int first=Rest,float offset=0.0f) {
            if (cost[pos]>=Far) return;
            float score=value/(4.0f+cost[pos]+offset);
            if (pos==v.lastGoal) score+=v.stagnation<6 ? 0.083f : 0.026f;
            if (score>goal.weight && value>0) goal={pos,first==Rest ? root[pos] : first,type,score};
        };
        for (int pos:reached) {
            if (pos==start || cost[pos]>=Far) continue;
            const Cell& c=v.board[pos];
            float explore=frontier(v,pos);
            if (locked>=0 && !exitSoon && square(pos,locked)<=6 && c.visit==0)
                explore*=1.35f;
            bestFrontier=std::max(bestFrontier,explore/(4.0f+cost[pos]));
            if (!exitSoon) {
                if (c.mapKind && c.mapTurn==v.turn && c.mark!=v.turn && c.lastVisit<v.turn-8 &&
                    walkable(c.tile)) {
                    if (c.mapKind==2) explore+=v.depth<3 ? 1.58f : 0.58f;
                    if (c.mapKind==3) explore+=weak ? 2.4f : 1.22f;
                    if (c.mapKind==1) explore+=v.depth==3 ? 1.80f : 0.63f;
                }
                if (v.stagnation>4) {
                    if (c.lastVisit>=v.turn-14) explore*=0.72f;
                    if (!c.visit && square(pos,start)>=3) explore*=1.22f;
                }
                add(pos,explore*survivalPriority,Roam,Rest,needExplore ? 1.0f : 0.0f);
            } else if (v.depth<3 && weak && remaining>42 && cost[pos]<=8)
                add(pos,0.79f*explore,Roam);
            float item=lootValue(v.p,c.loot,v.depth);
            float coins=c.coins ? 2.1f+0.57f*std::sqrt(static_cast<float>(c.coins)) : 0;
            if (!exitSoon && needExplore) coins*=(remaining<65 ? 0.44f : 0.69f);
            if (exitSoon && cost[stairs]+cost[pos]>remaining-7) coins=0;
            if (v.depth==3 && exitSoon && c.coins && c.loot.kind==None) coins*=1.18f;
            if (c.loot.kind==Food && v.p.food>0 && v.p.maxhp-v.p.hp>=2) item+=1.5f;
            if (c.price>=0) {
                if (v.depth==3 && exitSoon) continue;
                item=purchaseValue(v,c);
                if (hurry && exitSoon) item*=0.62f;
            }
            if (item>=0 && (item>0 || coins>0)) add(pos,item+coins,LootGoal);
            if (c.chest==1 && (!exitSoon || (!hurry && v.depth<3))) {
                float value=weak ? 8.4f : 5.3f;
                if (!v.p.armor) value+=0.8f;
                if (!v.p.food && v.p.hp<5) value+=1.2f;
                if (c.avoidUntil>=v.turn) value*=0.55f;
                if (v.depth==3 && !weak && v.p.armor>0) value*=hurry ? 0.31f : 0.66f;
                add(pos,value,ChestGoal);
            }
        }
        for (const Enemy& e:v.enemies) {
            if (e.gone || e.phased || e.grab || e.pos==start || e.kind==Silhouette) continue;
            bool guard=heavyEnemy(e) || (e.kind==Unknown && locked>=0) ||
                (v.penalty && !v.openedPenalty && manhattan(Origin,e.pos)<=5);
            if (exitSoon) continue;
            float value=guard ? 9.2f+(v.depth==3 ? 3.8f : 0.0f) : 2.45f+0.47f*Info[e.kind].gold;
            if (e.kind==BlueSlime) value*=0.8f;
            if (e.kind==Pulse || e.spellcaster) value+=2.9f;
            if (!guard && needExplore && manhattan(e.pos,start)>2) value*=hurry ? 0.53f : 0.81f;
            if (v.p.weapon==Fists) value*=0.18f;
            if (stationary(v,e)) {
                auto [stance,direction]=attackStance(v,e);
                if (stance>=0) {
                    const float score=value/(4.2f+cost[stance]);
                    if (score>goal.weight) {
                        goal={stance,stance==start ? direction : root[stance],EnemyGoal,score,e.pos};
                    }
                    continue;
                }
            }
            if (cost[e.pos]<Far) add(e.pos,value,EnemyGoal,Rest,guard ? -0.5f : 0.5f);
        }
        if (!exitSoon) {
            for (const Trail& trail:v.trails) {
                int best=-1;
                float least=Far;
                for (int pos:reached) {
                    if (!walkable(v.board[pos].tile) || v.board[pos].lastVisit>=trail.turn ||
                        manhattan(pos,trail.pos)>4)
                        continue;
                    float distance=cost[pos]+2.9f*manhattan(pos,trail.pos);
                    if (distance<least) {
                        best=pos;
                        least=distance;
                    }
                }
                if (best>=0 && best!=start)
                    add(best,9.3f-0.22f*(v.turn-trail.turn),EnemyGoal);
            }
        }
        if (exitSoon) {
            float d=cost[stairs];
            float desirability=(v.depth==3 ? 1.9f : 1.82f)+(hurry ? 1.8f : 0.0f);
            if (v.depth<3 && weak && !v.p.armor && v.p.hp>=4 && remaining>60) desirability-=0.37f;
            if (v.p.hp<=2) desirability+=0.35f;
            float score=desirability-0.016f*std::min(d,47.0f);
            if (d>remaining-8) score+=4;
            if (goal.type==LootGoal && goal.pos>=0 && v.board[goal.pos].coins && d<=3.5f &&
                cost[goal.pos]<=2.8f && remaining>10 && v.board[goal.pos].loot.kind==None)
                score-=0.60f;
            if (score>goal.weight) goal={stairs,root[stairs],ExitGoal,score};
            if (goal.type==ExitGoal && v.stagnation<10 && remaining>cost[stairs]+16 && v.p.hp>=3)
                considerCoinDetour(v,remaining);
        }
        if (!exitSoon && v.p.bombs && v.bombs.empty() &&
            (goal.pos<0 || bestFrontier<0.53f || (stairs>=0 && hurry))) {
            chooseBreach(v);
        }
        if (!exitSoon && v.depth<3 && hurry && remaining<=15 &&
            (goal.pos<0 || goal.type==Roam || (stairs>=0 && cost[stairs]>=Far))) {
            for (int p:reached) {
                for (int d=0;d<4;++d) {
                    int t=p+Delta[d];
                    if (v.board[t].trap!=Fall || cost[p]+2>=remaining || !walkable(v.board[t].tile)) continue;
                    float score=1.85f/(1.0f+0.13f*cost[p]);
                    if (score>goal.weight) goal={t,p==start ? d : root[p],FallGoal,score};
                }
            }
        }
        if (goal.pos<0) {
            for (int q:reached) {
                if (q==start || !walkable(v.board[q].tile) || v.board[q].tile=='>') continue;
                float value=1.0f/(1.0f+0.22f*cost[q]+0.18f*std::max(0,20-(v.turn-v.board[q].lastVisit)));
                if (value>goal.weight) goal={q,root[q],Roam,value};
            }
        }
        v.lastGoal=goal.pos;
        return goal;
    }

    void considerCoinDetour(const View& v,int remaining) {
        int start=v.p.pos;
        float direct=cost[stairs];
        goalDistances(v);
        float value=0.0f;
        int best=-1;
        for (int pos:reached) {
            const Cell& c=v.board[pos];
            if (pos==start || pos==stairs || c.coins<8 || cost[pos]>20 ||
                cost[pos]+back[pos]>remaining-13 || c.price>=0 ||
                lootValue(v.p,c.loot,v.depth)<0 || c.lastVisit>=v.turn-2 ||
                c.trap==Bounce || c.trap==BombTrap) continue;
            int threats=0;
            for (const Enemy& e:v.enemies) {
                if (!e.gone && e.kind!=Slime && manhattan(e.pos,pos)<=3) ++threats;
            }
            float extra=std::max(0.0f,cost[pos]+back[pos]-direct);
            if (extra>(v.depth==3 ? 12.0f : 6.0f)) continue;
            float bid=c.coins*(v.depth==3 ? 0.16f : 0.13f)-0.57f*extra-
                      0.22f*cost[pos]-2.3f*threats;
            if (bid>value+0.01f) { value=bid; best=pos; }
        }
        if (best>=0) goal={best,root[best],LootGoal,1.75f};
    }

    void chooseBreach(const View& v) {
        int start=v.p.pos;
        for (int p:reached) {
            if (!walkable(v.board[p].tile) || v.board[p].trap!=NoTrap || cost[p]>17 ||
                v.board[p].chest || v.board[p].price>=0) continue;
            int exits=0, escape=0;
            for (int d=0;d<4;++d) {
                int q=p+Delta[d], farther=q+Delta[d];
                if (stepCost(v,p,q)>2.9f || !walkable(v.board[q].tile)) continue;
                ++exits;
                if (stepCost(v,q,farther)<2.9f && walkable(v.board[farther].tile)) ++escape;
            }
            if (!exits || !escape) continue;
            float value=0;
            for (int d=0;d<8;++d) {
                int wall=p+Delta[d];
                int h=hardness(v.board[wall].tile);
                const Cell& cell=v.board[wall];
                if (cell.chest==2 || cell.chest==3)
                    value+=v.p.weapon==Dagger ? 2.1f : 1.2f;
                int far=wall+Delta[d];
                if (!interior(far)) continue;
                char terrain=v.board[far].tile;
                if ((cell.trap==Fall || cell.trap==Spike || cell.trap==Rune) &&
                    walkable(terrain) && cost[far]>cost[p]+9) value+=5.7f;
                if (h<=v.p.tool || h>4) continue;
                if (terrain=='?') value+=h==4 ? 3.6f : 1.55f;
                else if (walkable(terrain) && cost[far]>cost[p]+8) value+=4.7f;
                else if (hardness(terrain)<=4 && v.board[wall].tile==v.board[far].tile) value+=0.20f;
            }
            if (stairs>=0 && cost[stairs]>=Far && square(p,stairs)<=2) value+=3.0f;
            if (value>3.2f) addBreach(p,goal,value,cost[p],root[p],p==start);
        }
    }

    static void addBreach(int pos,Goal& goal,float value,float distance,int first,bool atTarget) {
        float score=std::min(value,8.0f)*0.53f/(5.0f+distance);
        if (score>goal.weight) goal={pos,atTarget ? Bomb : first,BreachGoal,score};
    }

    void goalDistances(const View& v) {
        std::fill(back.begin(),back.end(),Far);
        if (goal.pos<0) return;
        using Entry=std::pair<float,int>;
        std::priority_queue<Entry,std::vector<Entry>,std::greater<Entry>> pending;
        int target=goal.pos;
        back[target]=0;
        pending.push({0,target});
        while (!pending.empty()) {
            auto [dist,q]=pending.top();
            pending.pop();
            if (dist>back[q] || dist>cost[target]+10.0f) continue;
            for (int d=0;d<4;++d) {
                int p=q-Delta[d];
                if (!interior(p) || (cost[p]>=Far && p!=v.p.pos)) continue;
                if (v.board[p].tile=='?' && p!=v.p.pos) continue;
                float w=stepCost(v,p,q,goal.type==FallGoal);
                if (w>=Far) continue;
                if (landing(v,q)!=q) continue;
                if (dist+w<back[p]) {
                    back[p]=dist+w;
                    pending.push({dist+w,p});
                }
            }
        }
    }

    float toGoal(int start,int pos) const {
        if (goal.pos<0) return 0;
        if (back[pos]<Far) return back[pos];
        if (back[start]<Far) return back[start]+0.9f*static_cast<float>(manhattan(start,pos));
        return static_cast<float>(manhattan(pos,goal.pos)) + 0.15f*static_cast<float>(square(pos,goal.pos));
    }
};
}

