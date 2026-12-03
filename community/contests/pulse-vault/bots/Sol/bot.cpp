#include "tactics.hpp"
#include <iostream>
#include <string>

namespace vault {
bool safeAtBlast(const View& v, int pos) {
    for (const Fuse& b:v.bombs) {
        if (b.turn<=v.turn && square(b.pos,pos)<=1) return false;
    }
    return true;
}

int confinementAction(const View& v,const Navigation& nav) {
    if (nav.reached.size()>2 || nav.goal.type==ExitGoal) return -1;
    const int p=v.p.pos;
    int breakers=0;
    for (int d:Delta) {
        int t=p+d;
        const Cell& c=v.board[t];
        if (c.trap!=NoTrap || (hardness(c.tile)>v.p.tool && hardness(c.tile)<=4) ||
            c.chest>=2 || c.tile=='k') ++breakers;
    }
    if (!breakers) return -1;
    if (!v.bombs.empty()) {
        if (!safeAtBlast(v,p) && v.p.food) return Eat;
        return Rest;
    }
    if (v.p.bombs<=0) return -1;
    int damage=std::max(1,4-v.p.armor);
    if (v.p.hp>damage || v.p.food>0) return Bomb;
    return -1;
}

int decide(View& v, Navigation& nav) {
    const Player& p=v.p;
    if (v.descending) return Rest;
    if (v.board[p.pos].tile=='>') return Stairs;
    if (p.prepared) return Unprepare;
    Goal goal=nav.select(v);
    bool danger=!v.bombs.empty() || v.spike>=0 || v.trapdoor>=0 || p.grabbed;
    for (int pos:v.signalCells) if (manhattan(p.pos,pos)<=4) danger=true;
    for (const Enemy& e:v.enemies) {
        if (e.gone || e.kind==Slime) continue;
        if (e.kind==Pulse && manhattan(e.pos,p.pos)>4) continue;
        const int distance=manhattan(e.pos,p.pos);
        int radius=heavyEnemy(e) ? 8 : 4;
        if (!minotaur(e.kind) && !dragon(e.kind) && !e.charger && !e.breather && nav.cost[e.pos]>8) radius=2;
        if (e.kind==Silhouette) radius=2;
        if (e.kind==Unknown && e.lastMove<0 && !e.primed && e.phase==Idle)
            radius=e.field && e.still>=2 ? 2 : 3;
        if (e.phase==Fire || distance<=radius) danger=true;
    }
    if (p.grabbed && std::none_of(v.enemies.begin(),v.enemies.end(),[](const Enemy& e){return e.grab;}))
        return Right;
    if (!danger || nav.reached.size()<6) {
        int escape=confinementAction(v,nav);
        if (escape>=0 && (!danger || goal.type==FallGoal || !v.bombs.empty())) return escape;
    }
    if (!danger) {
        bool foodAhead=goal.type==LootGoal && goal.pos>=0 &&
            (v.board[goal.pos].loot.kind==Food || v.board[goal.pos].stock.kind==Food);
        if (p.food && p.hp<p.maxhp &&
            (p.hp<=2 || (p.maxhp-p.hp>=std::min(4,p.food) && p.hp<=3) ||
             (foodAhead && p.maxhp-p.hp>=2) ||
             (goal.type==ExitGoal && v.depth<3 && p.hp<=3))) return Eat;
        return goal.first;
    }
    nav.goalDistances(v);
    Tactics tactics(v,nav);
    return tactics.choose();
}
}

int main() {
    using namespace vault;
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    View view;
    Navigation nav;
    Json json;
    std::string line;
    while (std::getline(std::cin,line)) {
        json.parse(line);
        if (json.str(0,"type")!="turn") continue;
        view.read(json);
        int choice=decide(view,nav);
        view.lastAction=choice;
        view.lastPoint=choice<4 ? view.p.pos+Delta[choice] : -1;
        std::cout << "{\"turn_id\":" << view.turn << ",\"action\":\"" << ActionName[choice] << "\"}\n" << std::flush;
    }
}

