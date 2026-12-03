#pragma once

#include "json.hpp"
#include <array>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <string_view>
#include <unordered_map>

namespace vault {
using std::string_view;
constexpr int Side = 256;
constexpr int Area = Side * Side;
constexpr int Origin = Area / 2 + Side / 2;
constexpr std::array<int, 8> Delta{1, Side, -1, -Side, Side+1, Side-1, -Side-1, 1-Side};
constexpr std::array<string_view, 4> Direction{"RIGHT", "DOWN", "LEFT", "UP"};
enum Action { Right, Down, Left, Up, Rest, Eat, Bomb, Stairs, Unprepare, ThrowRight, ThrowDown, ThrowLeft, ThrowUp };
constexpr std::array<string_view, 13> ActionName{
    "MOVE_RIGHT","MOVE_DOWN","MOVE_LEFT","MOVE_UP","WAIT","USE_FOOD","USE_BOMB",
    "USE_STAIRS","PREPARE_THROW","THROW_RIGHT","THROW_DOWN","THROW_LEFT","THROW_UP"
};

inline int px(int p) { return p % Side; }
inline int py(int p) { return p / Side; }
inline int dx(int a, int b) { return px(b)-px(a); }
inline int dy(int a, int b) { return py(b)-py(a); }
inline int manhattan(int a, int b) { return std::abs(dx(a,b))+std::abs(dy(a,b)); }
inline int square(int a, int b) { return std::max(std::abs(dx(a,b)),std::abs(dy(a,b))); }
inline int norm2(int a, int b) { int x=dx(a,b), y=dy(a,b); return x*x+y*y; }
inline bool interior(int p) {
    return p >= Side && p < Area-Side && px(p) > 0 && px(p) < Side-1;
}
inline int location(int x, int y) {
    constexpr int limit=Side/2-6;
    if (x < -limit || x > limit || y < -limit || y > limit) return -1;
    return Origin + y*Side+x;
}
inline int location(const Json& j, int n) { return location(j.num(n,"x"),j.num(n,"y")); }
inline int pairLocation(const Json& j, int n) {
    const int child = j.first(n);
    return child < 0 ? -1 : location(j[child].number(),j[j.next(child)].number());
}
inline int heading(string_view name) {
    for (int i=0; i<4; ++i) if (name == Direction[i]) return i;
    return -1;
}
inline int movement(int a, int b) {
    for (int d=0; d<8; ++d) if (a+Delta[d] == b) return d;
    return -1;
}
inline int opposite(int d) { return d >= 0 ? (d < 4 ? ((d+2)%4) : 4+((d-4+2)%4)) : -1; }

enum Weapon { Fists, Dagger, Titanium, Pike, Longsword, Cleaver, Lance, Cat, Whip, Flail };
enum Trap { NoTrap, Fall, Spike, Bounce, BombTrap, Rune };
enum LootKind { None, Money, Tool, Armor, Food, Light, Supply, Blade };
enum Kind { Unknown, Slime, BlueSlime, OrangeSlime, Skeleton, GoldSkeleton, BlackSkeleton,
            Bat, RedBat, Zombie, Monkey, WhiteMonkey, Ghost, Wraith, Mimic, RedMimic,
            DireBat, BrownBat, Minotaur, DarkMino, Dragon, RedDragon, Shopkeeper, Pulse, Silhouette };
enum Phase { Idle, Fire, Charge, Stun, Other, Forming, Imminent };

struct EnemyInfo {
    string_view name;
    int hp, damage, period, order, gold;
};
constexpr std::array<EnemyInfo, 25> Info{{
    {"",2,3,1,5,3}, {"Slime",1,0,99,0,1}, {"Slime2",2,2,2,20,2}, {"Slime3",1,1,1,15,2},
    {"Skeleton",1,1,2,14,2}, {"Skeleton2",2,3,2,32,3}, {"Skeleton3",3,4,2,39,4},
    {"Bat",1,1,2,14,2}, {"Bat2",1,2,1,16,3}, {"Zombie",1,2,2,19,1},
    {"Monkey",1,0,1,3,1}, {"Monkey2",2,0,1,6,3}, {"Ghost",1,2,1,16,2}, {"Wraith",1,1,1,13,2},
    {"Trapchest",1,2,1,18,0}, {"Trapchest2",1,3,1,31,0},
    {"BatMiniboss",2,3,2,82,10}, {"BatMiniboss2",3,4,2,86,15},
    {"Minotaur",3,4,1,90,10}, {"Minotaur2",5,5,1,93,15},
    {"Dragon",4,4,2,85,10}, {"Dragon2",6,6,2,100,20}, {"Shopkeeper",9,0,99,0,0},
    {"VariantA",1,0,99,22,3}, {"",1,2,1,5,1},
}};
inline Kind identify(string_view name) {
    for (int i=1; i<static_cast<int>(Info.size())-1; ++i) if (name == Info[i].name) return static_cast<Kind>(i);
    return Unknown;
}
inline uint32_t identityOf(string_view s) {
    uint32_t h=2166136261u;
    for (unsigned char c:s) h=(h^c)*16777619u;
    return h;
}
inline bool bat(Kind k) { return k==Bat || k==RedBat || k==DireBat || k==BrownBat; }
inline bool skeleton(Kind k) { return k==Skeleton || k==GoldSkeleton || k==BlackSkeleton; }
inline bool minotaur(Kind k) { return k==Minotaur || k==DarkMino; }
inline bool dragon(Kind k) { return k==Dragon || k==RedDragon; }
inline bool guardian(Kind k) { return k>=DireBat && k<=RedDragon; }
inline bool flying(Kind k) { return bat(k) || k==Ghost || k==Wraith; }
inline bool walkable(char c) {
    return c=='.' || c=='/' || c=='-' || c=='~' || c=='w' || c=='i' || c=='f' || c=='<' || c=='>';
}
inline int hardness(char c) {
    switch (c) {
        case 'd': return 1;
        case 's': return 2;
        case 'c': return 3;
        case 'g': case 'G': return 4;
        default: return 99;
    }
}
inline bool openable(char c, int shovel) { return c=='+' || c=='=' || hardness(c)<=shovel; }
inline bool water(char c) { return c=='~' || c=='w'; }
inline Weapon weaponOf(string_view s) {
    if (s=="SHORT_BLADE" || s=="WeaponDagger") return Dagger;
    if (s=="HEAVY_BLADE" || s=="WeaponTitaniumDagger") return Titanium;
    if (s=="PIKE" || s=="WeaponSpear") return Pike;
    if (s=="LONGSWORD" || s=="WeaponLongsword") return Longsword;
    if (s=="CLEAVER" || s=="WeaponBroadsword") return Cleaver;
    if (s=="LANCE" || s=="WeaponRapier") return Lance;
    if (s=="CAT" || s=="WeaponCat") return Cat;
    if (s=="WHIP" || s=="WeaponWhip") return Whip;
    if (s=="FLAIL" || s=="WeaponFlail") return Flail;
    return Fists;
}
inline int foodOf(string_view s) {
    if (s=="Food1" || s=="FoodApple") return 2;
    if (s=="Food2" || s=="FoodCheese") return 4;
    if (s=="Food3" || s=="FoodDrumstick") return 6;
    if (s=="Food4" || s=="FoodHam") return 8;
    return 0;
}
inline int armorOf(string_view s) {
    if (s=="ArmorLeather") return 1;
    if (s=="ArmorChainmail") return 2;
    if (s=="ArmorPlatemail") return 3;
    return 0;
}
inline int toolOf(string_view s) {
    if (s=="ShovelCrystal") return 3;
    if (s=="ShovelTitanium") return 2;
    if (s=="ShovelBasic" || s=="Shovel") return 1;
    return 0;
}
inline int torchOf(string_view s) {
    if (s=="Torch3") return 3;
    if (s=="Torch2") return 2;
    if (s=="Torch1") return 1;
    return 0;
}

struct Loot {
    LootKind kind=None;
    int value=0;
};
inline Loot lootOf(const Json& j, int n) {
    auto kind=j.str(n,"kind");
    auto item=j.str(n,"native_type");
    if (item.empty()) item=j.str(n,"item");
    if (kind=="COINS") return {Money,j.num(n,"amount",4)};
    if (kind=="BOMB") return {Supply,j.num(n,"amount",1)};
    if (kind=="WEAPON") {
        Weapon w=weaponOf(j.str(n,"weapon"));
        if (w==Fists) w=weaponOf(item);
        if (w!=Fists) return {Blade,w};
    }
    if (int v=foodOf(item)) return {Food,v};
    if (int v=armorOf(item)) return {Armor,v};
    if (int v=toolOf(item)) return {Tool,v};
    if (int v=torchOf(item)) return {Light,v};
    return {};
}

struct Cell {
    char tile='?';
    Trap trap=NoTrap;
    signed char trapDir=-1;
    unsigned char chest=0;
    unsigned char signal=0, mapKind=0;
    int mapTurn=-1000;
    unsigned char visit=0;
    bool seen=false, neutral=false, shrine=false;
    int mark=-1000, lastVisit=-1000, avoidUntil=-1, chestSeen=-1, lootSeen=-1, stockSeen=-1;
    Loot loot{};
    Loot stock{};
    int coins=0;
    int price=-1;
    bool buyable=false;
};

struct Player {
    int pos=Origin, hp=6, maxhp=6, armor=0, food=0, coins=0, bombs=0, tool=1, torch=0, multiplier=1;
    Weapon weapon=Dagger;
    int power=1;
    bool wet=false, safe=false, grabbed=false, prepared=false;
};

struct Enemy {
    int pos=-1, prev=-1, hp=1, maxhp=1, power=1, period=1;
    int track=0;
    uint32_t identity=0;
    int dir=-1, cool=0, age=0, lastMove=-1, readyOn=-1, still=0;
    int reach=1, fireReadyAt=-1, chargeStep=1;
    bool diagonal=false, field=false, spellcaster=false, hasHealth=false;
    bool charger=false, breather=false, wanders=false;
    float ready=1;
    Kind kind=Unknown;
    Phase phase=Idle;
    bool primed=false, gone=false, frozen=false, phased=false, headless=false, shield=false, grab=false, wet=false;
};

inline bool heavyEnemy(const Enemy& e) {
    return guardian(e.kind) || (e.kind==Unknown && (e.charger || e.breather || e.maxhp>=4));
}

struct Fuse { int pos, turn; };
struct Trail { int pos, turn; uint32_t identity; };
struct Momentum { int pos, dir, turn, track; Kind kind; };
struct UnknownForm {
    int power=3, reach=1, health=2, markEvidence=0, chargeStep=1;
    int toward=0, away=0, quick=0, slow=0;
    bool diagonal=false, orthogonal=false, field=false, damageKnown=false, healthKnown=false;
    bool charger=false, breather=false;
};

struct View {
    std::vector<Cell> board = std::vector<Cell>(Area);
    std::vector<int> known, signalCells, neutrals;
    std::vector<Enemy> enemies;
    std::vector<Fuse> bombs;
    std::vector<Trail> trails;
    std::vector<Momentum> momentum;
    std::unordered_map<uint32_t,UnknownForm> unfamiliar;
    Player p;
    int turn=-1, depth=0, beat=0, limit=0, discovered=0;
    int before=Origin, lastAction=Rest, lastPoint=-1;
    int spike=-1, trapdoor=-1, lastGoal=-1, serial=0;
    int hurtAt=-99, hurt=0, idle=0, struggle=0, progressAt=0, stagnation=0;
    bool freshFloor=false;
    std::array<int, 16> recent{};
    bool descending=false;
    bool penalty=false;
    bool openedPenalty=false;

    void reset() {
        for (int pos:known) board[pos]=Cell{};
        known.clear();
        signalCells.clear();
        neutrals.clear();
        enemies.clear();
        bombs.clear();
        trails.clear();
        momentum.clear();
        idle=struggle=stagnation=0;
        recent.fill(-1);
        lastPoint=lastGoal=-1;
        spike=trapdoor=-1;
        lastAction=Rest;
        hurtAt=-99;
        penalty=openedPenalty=false;
    }

    Cell& remember(int pos) {
        Cell& c=board[pos];
        if (!c.seen) {
            c.seen=true;
            known.push_back(pos);
        }
        return c;
    }

    void read(const Json& j) {
        int nextDepth=j.num(0,"depth",1);
        freshFloor=depth!=nextDepth || turn<0;
        if (freshFloor) {
            reset();
            depth=nextDepth;
        }
        turn=j.num(0,"turn_id");
        beat=j.num(0,"beat");
        limit=j.num(0,"max_beats",160);
        descending=j.flag(0,"descending");
        int player=j.find(0,"player");
        before=p.pos;
        p.pos=location(j,player);
        if (freshFloor) before=p.pos;
        if (p.pos<0) p.pos=Origin;
        p.hp=j.num(player,"hp",6);
        p.maxhp=j.num(player,"max_hp",6);
        p.coins=j.num(player,"coins");
        p.bombs=j.num(player,"bombs");
        p.multiplier=j.num(player,"multiplier",1);
        p.weapon=weaponOf(j.str(player,"weapon"));
        p.power=p.weapon==Titanium ? 2 : p.weapon==Fists ? 0 : 1;
        if (j.str(player,"weapon_item").find("Obsidian")!=string_view::npos) p.power=p.multiplier;
        p.food=foodOf(j.str(player,"food"));
        p.armor=armorOf(j.str(player,"armor"));
        p.tool=std::max(1,toolOf(j.str(player,"shovel")));
        p.torch=torchOf(j.str(player,"torch"));
        p.wet=j.flag(player,"in_water");
        p.safe=j.flag(player,"invulnerable");
        p.grabbed=j.flag(player,"grabbed");
        p.prepared=j.flag(player,"throw_prepared");

        auto each=[&](string_view name, auto fn) {
            for (int n=j.first(j.find(0,name)); n>=0; n=j.next(n)) fn(n);
        };
        discovered=0;
        for (int pos:signalCells) board[pos].signal=0;
        signalCells.clear();
        for (int pos:neutrals) board[pos].neutral=false;
        neutrals.clear();
        each("tiles",[&](int n) {
            int pos=location(j,n);
            auto tile=j.str(n,"tile");
            if (pos<0 || tile.empty()) return;
            Cell& c=remember(pos);
            if (c.tile=='?' && tile[0]!='?') ++discovered;
            c.tile=tile[0];
        });
        each("visible",[&](int n) {
            int pos=pairLocation(j,n);
            if (pos<0) return;
            Cell& c=remember(pos);
            c.mark=turn;
            if (manhattan(p.pos,pos)<=5) {
                c.chest=0;
                c.trap=NoTrap;
                c.stock={};
                c.price=-1;
                c.buyable=false;
                c.loot={};
                c.coins=0;
            }
        });
        Cell& here=remember(p.pos);
        if (here.tile=='?') here.tile='.';
        const bool firstVisit=here.visit==0;
        if (p.pos!=before || here.visit==0) here.visit=std::min(200,here.visit+1);
        here.lastVisit=turn;
        for (size_t i=recent.size()-1; i>0; --i) recent[i]=recent[i-1];
        recent[0]=p.pos;

        each("minimap",[&](int n) {
            int pos=location(j,n);
            if (pos<0 || j.str(n,"visibility")!="visible") return;
            auto kind=j.str(n,"kind");
            Cell& c=remember(pos);
            c.mapTurn=turn;
            c.mapKind=kind=="ENEMY" ? 1 : kind=="ITEM" ? 2 : kind=="CHEST" ? 3 : 0;
        });
        each("ground_items",[&](int n) {
            int pos=location(j,n);
            if (pos<0) return;
            Cell& c=remember(pos);
            if (c.lootSeen!=turn) { c.coins=0; c.loot={}; c.lootSeen=turn; }
            Loot item=lootOf(j,n);
            if (item.kind==Money) c.coins+=item.value;
            else if (item.kind!=None) c.loot=item;
        });
        each("shop_stock",[&](int n) {
            int pos=location(j,n);
            if (pos<0) return;
            Cell& c=remember(pos);
            c.stock=lootOf(j,j.find(n,"drop"));
            c.stockSeen=turn;
            c.price=j.num(n,"price",-1);
            c.buyable=j.str(n,"currency")=="gold";
        });
        each("chests",[&](int n) {
            int pos=location(j,n);
            if (pos<0) return;
            Cell& c=remember(pos);
            c.chestSeen=turn;
            c.chest=j.str(n,"container_kind")=="crate" ? 2 : (j.flag(n,"locked") ? 3 : 1);
        });
        each("traps",[&](int n) {
            int pos=location(j,n);
            if (pos<0) return;
            Cell& c=remember(pos);
            auto t=j.str(n,"type");
            if (t=="TRAPDOOR") c.trap=Fall;
            else if (t=="SPIKE") c.trap=Spike;
            else if (t=="BOMB_TRAP") c.trap=BombTrap;
            else if (t=="TRAVEL_RUNE") c.trap=Rune;
            else if (t.starts_with("BOUNCE")) {
                c.trap=Bounce;
                c.trapDir=heading(j.str(n,"direction"));
                if (c.trapDir<0 && t.starts_with("BOUNCE_")) c.trapDir=heading(t.substr(7));
            }
        });
        each("signals",[&](int n) {
            int pos=location(j,n);
            if (pos<0) return;
            Cell& c=remember(pos);
            if (!c.signal) signalCells.push_back(pos);
            c.signal=std::max<int>(c.signal,j.str(n,"stage")=="IMMINENT" ? 2 : 1);
        });
        each("objects",[&](int n) {
            int pos=location(j,n);
            if (pos<0) return;
            auto name=j.str(n,"type");
            if (name.starts_with("Shrine") || name.starts_with("TransactionTile")) remember(pos).shrine=true;
        });
        std::vector<Fuse> active;
        std::vector<bool> matched(bombs.size());
        each("active_bombs",[&](int n) {
            int pos=location(j,n);
            if (pos<0) return;
            for (size_t i=0;i<bombs.size();++i) {
                const Fuse& b=bombs[i];
                if (!matched[i] && b.pos==pos && b.turn>=turn) {
                    matched[i]=true;
                    active.push_back(b);
                    return;
                }
            }
            active.push_back({pos,turn+2});
        });
        for (size_t i=0;i<bombs.size();++i) {
            const Fuse& b=bombs[i];
            if (!matched[i] && b.turn>=turn && board[b.pos].mark!=turn)
                active.push_back(b);
        }
        bombs.swap(active);
        int hitSource=-1;
        uint32_t hitIdentity=0;
        hurt=0;
        bool pushed=false, blocked=false, progressed=p.pos!=before || discovered>0;
        bool useful=freshFloor || discovered>0 || firstVisit;
        int hitDestination=p.pos;
        std::vector<int> deaths, fireTells;
        each("last_events",[&](int n) {
            auto type=j.str(n,"kind");
            int pos=location(j,n);
            if (type=="DAMAGE") {
                hurt=j.num(n,"amount");
                hurtAt=turn;
                hitSource=pairLocation(j,j.find(n,"source_cell"));
                hitDestination=pos>=0 ? pos : p.pos;
                hitIdentity=identityOf(j.str(n,"source_type"));
            } else if (type=="DEATH" && pos>=0) {
                deaths.push_back(pos);
                progressed=useful=true;
            } else if (type=="DRAGON_FIRE_TELL" && pos>=0) {
                fireTells.push_back(pos);
            } else if (type=="STAIRS_UNLOCKED" && pos>=0) {
                remember(pos).tile='>';
                progressed=useful=true;
            } else if (type=="TRAP_ARMED") {
                auto name=j.str(n,"type");
                if (name=="SPIKE") spike=turn+2;
                if (name=="TRAPDOOR") trapdoor=turn+2;
            } else if (type=="TRAP_TRIGGER") {
                auto name=j.str(n,"type");
                if (name=="SPIKE") spike=-1;
                if (name=="TRAPDOOR") trapdoor=-1;
                if (name.starts_with("BOUNCE") && pos>=0 &&
                    j.str(n,"outcome")=="MOVED" && p.pos==before) remember(pos).avoidUntil=turn+16;
            } else if (type=="SHOP_RETURN" || type=="CRATE_BLOCKED" || type=="MISS_BEAT") {
                blocked=true;
            } else if (type=="ARENA_PENALTY_CLEARED") {
                openedPenalty=true;
            } else if (type=="FORCED_MOVE") {
                pushed=true;
            } else if (type=="CHEST_OPENED" || type=="CRATE_BROKEN") {
                if (pos>=0) remember(pos).chest=0;
                progressed=useful=true;
            } else if (type=="WALL_DUG" || type=="TERRAIN_BLASTED") {
                if (pos>=0 && j.str(n,"tile")==".") remember(pos).tile='.';
                progressed=useful=true;
            } else if (type=="DOOR_OPENED" || type=="PICKUP" || type=="FOOD_USED") {
                progressed=true;
                useful|=type!="DOOR_OPENED";
            } else if (type=="ENEMY_BEHEADED") {
                useful=true;
            } else if (type=="SHOP_PURCHASE" && pos>=0) {
                remember(pos).price=-1;
            }
        });
        if (lastPoint>=0 && (blocked || pushed) && before==p.pos && lastAction<4) {
            remember(lastPoint).avoidUntil=turn+(blocked ? 9 : 3);
        }
        idle=progressed || freshFloor ? 0 : idle+1;
        if (spike<turn) spike=-1;
        if (trapdoor<turn) trapdoor=-1;

        std::vector<Enemy> current;
        each("enemies",[&](int n) {
            int pos=location(j,n);
            if (pos<0) return;
            auto name=j.str(n,"type");
            Kind kind=identify(name);
            if (kind==Shopkeeper || name.starts_with("Transmogrifier")) {
                remember(pos).neutral=true;
                neutrals.push_back(pos);
                return;
            }
            Enemy e;
            const EnemyInfo& info=Info[kind];
            e.pos=pos;
            e.kind=kind;
            e.identity=identityOf(name);
            e.hasHealth=j.find(n,"hp")>=0;
            e.hp=j.num(n,"hp",info.hp);
            e.maxhp=j.num(n,"max_hp",std::max(info.hp,e.hp));
            e.power=info.damage;
            e.period=info.period;
            e.primed=j.flag(n,"primed");
            e.gone=j.flag(n,"falling");
            e.frozen=j.flag(n,"frozen");
            e.phased=j.flag(n,"translucent");
            e.headless=j.flag(n,"headless");
            e.shield=j.flag(n,"shield");
            e.grab=j.flag(n,"grabbing");
            e.dir=heading(j.str(n,"facing"));
            auto cue=j.str(n,"telegraph");
            e.phase=cue=="FIRE" ? Fire : cue=="CHARGE" ? Charge :
                    cue=="STUNNED" ? Stun : cue=="FORMING" ? Forming :
                    cue=="IMMINENT" ? Imminent : cue.empty() ? Idle : Other;
            current.push_back(e);
        });
        for (int pos:fireTells) {
            if (p.pos==pos || dy(pos,p.pos)!=0 || square(pos,p.pos)>9 ||
                std::any_of(current.begin(),current.end(),[&](const Enemy& e){return e.pos==pos;})) continue;
            Enemy e;
            e.kind=RedDragon;
            e.identity=identityOf("Dragon2");
            e.pos=pos;
            e.hp=e.maxhp=6;
            e.power=6;
            e.period=2;
            e.dir=dx(pos,p.pos)>0 ? Right : Left;
            e.phase=Fire;
            current.push_back(e);
        }
        each("silhouettes",[&](int n) {
            int pos=location(j,n);
            if (pos<0 || board[pos].chest || board[pos].neutral || !walkable(board[pos].tile)) return;
            if (std::any_of(current.begin(),current.end(),[&](const Enemy& e){return e.pos==pos;})) return;
            Enemy e;
            e.pos=pos;
            e.kind=Silhouette;
            e.power=2;
            e.identity=0;
            current.push_back(e);
        });
        std::erase_if(momentum,[&](const Momentum& m) {
            return m.turn+21<turn || std::find(deaths.begin(),deaths.end(),m.pos)!=deaths.end();
        });
        matchEnemies(current,hitSource,hitDestination,hitIdentity);
        for (const Enemy& e:current) if (e.headless && e.dir>=0) {
            auto same=std::find_if(momentum.begin(),momentum.end(),[&](const Momentum& m){return m.track==e.track;});
            Momentum m{e.pos,e.dir,turn,e.track,e.kind};
            if (same==momentum.end()) momentum.push_back(m);
            else *same=m;
        }
        for (const Enemy& prior:enemies) {
            if ((!heavyEnemy(prior) && !(prior.kind==Unknown && prior.wanders)) || prior.gone || prior.pos<0) continue;
            bool present=std::any_of(current.begin(),current.end(),[&](const Enemy& e){return e.track==prior.track;});
            bool died=std::any_of(deaths.begin(),deaths.end(),[&](int q){return square(prior.pos,q)<=1;});
            if (!present && !died) trails.push_back({prior.pos,turn,prior.identity});
        }
        std::erase_if(trails,[&](const Trail& t) {
            return t.turn+21<turn || manhattan(p.pos,t.pos)<=2 ||
                   std::any_of(current.begin(),current.end(),[&](const Enemy& e) {
                       return e.identity==t.identity && square(e.pos,t.pos)<=4;
                   });
        });
        if (freshFloor) {
            int solids=0;
            for (int d=0;d<4;++d) if (hardness(board[Origin+3*Delta[d]].tile)==2) ++solids;
            penalty=solids>=3 && depth>1;
        }
        bool activeGuard=false, damagedGuard=false;
        for (const Enemy& e:current) {
            if (e.gone || manhattan(e.pos,p.pos)>8) continue;
            const bool guard=heavyEnemy(e);
            if (guard) activeGuard=true;
            for (const Enemy& prev:enemies) if (prev.track==e.track && prev.hp>e.hp) {
                useful=true;
                if (guard) damagedGuard=true;
                break;
            }
        }
        struggle=activeGuard && !damagedGuard && deaths.empty() ? struggle+1 : 0;
        if (useful) progressAt=turn;
        stagnation=std::max(0,turn-progressAt-9);
        enemies.swap(current);
    }

    void matchEnemies(std::vector<Enemy>& next, int hitSource, int hitDestination, uint32_t hitIdentity) {
        // Match nearby observations before updating behavior inferred for this type.
        struct Match { int i,j,cost; };
        std::vector<Match> matches;
        for (int i=0; i<static_cast<int>(next.size()); ++i) {
            for (int j=0; j<static_cast<int>(enemies.size()); ++j) {
                const Enemy& a=next[i];
                const Enemy& b=enemies[j];
                if (a.identity!=b.identity || manhattan(a.pos,b.pos)>3) continue;
                int cost=6*manhattan(a.pos,b.pos)+std::abs(a.hp-b.hp);
                if (a.pos==b.pos && a.hp==b.hp) cost-=2;
                matches.push_back({i,j,cost});
            }
        }
        std::sort(matches.begin(),matches.end(),[](const Match& a,const Match& b){return a.cost<b.cost;});
        std::vector<int> match(next.size(),-1);
        std::vector<bool> used(enemies.size());
        for (const Match& m:matches) if (match[m.i]<0 && !used[m.j]) {
            match[m.i]=m.j;
            used[m.j]=true;
        }
        for (size_t i=0; i<next.size(); ++i) {
            Enemy& e=next[i];
            const Enemy* old = match[i]>=0 ? &enemies[match[i]] : nullptr;
            e.track=old ? old->track : ++serial;
            e.age=old ? old->age+1 : 0;
            e.prev=old ? old->prev : e.pos;
            int m=old ? movement(old->pos,e.pos) : -1;
            bool moved=old && (old->pos!=e.pos);
            bool hitPlayer=e.pos==hitSource && e.identity==hitIdentity;
            bool wasHit=old && old->hp>e.hp && (!e.phased);
            bool acted=hitPlayer || (moved && !(lastAction<4 && p.weapon==Flail && wasHit));
            e.still=moved || !old ? 0 : old->still+1;
            if (e.kind==Unknown) {
                UnknownForm& form=unfamiliar[e.identity];
                if (hitPlayer && hitDestination>=0) {
                    int damage=hurt+p.armor;
                    form.power=form.damageKnown ? std::max(form.power,damage) : damage;
                    form.damageKnown=true;
                    form.reach=std::min(5,std::max(form.reach,square(e.pos,hitDestination)));
                    if (dx(e.pos,hitDestination)!=0 && dy(e.pos,hitDestination)!=0) form.diagonal=true;
                    else form.orthogonal=true;
                }
                form.charger|=e.phase==Charge;
                form.breather|=e.phase==Fire;
                if (e.hasHealth) { form.health=e.maxhp; form.healthKnown=true; }
                if (!e.hasHealth) {
                    int estimate=form.healthKnown ? form.health : form.breather ? 6 : form.charger ? 4 : form.health;
                    e.hp=e.maxhp=estimate;
                }
                if (acted && moved && m>=0 && m<4 && board[e.pos].trap==NoTrap && !e.headless) {
                    int delta=manhattan(e.pos,p.pos)-manhattan(old->pos,p.pos);
                    if (delta>0) form.away=std::min(24,form.away+1);
                    if (delta<0) form.toward=std::min(24,form.toward+1);
                    if (old->lastMove==turn-1) form.quick=std::min(24,form.quick+1);
                    else if (old->lastMove==turn-2) form.slow=std::min(24,form.slow+1);
                }
                e.breather=form.breather;
                e.charger=form.charger;
                e.wanders=!e.breather && !e.charger && form.away>=2 && 3*form.away>form.toward && !e.headless;
                if (e.breather || (form.slow>=2 && form.slow>2*form.quick && !e.charger))
                    e.period=2;
                if (moved && old->phase==Charge && e.phase==Charge && old->dir>=0 &&
                    old->dir<4 && old->pos+2*Delta[old->dir]==e.pos &&
                    board[old->pos+Delta[old->dir]].trap!=Bounce) {
                    form.chargeStep=2;
                }
                e.chargeStep=form.chargeStep;
                int marked=0;
                for (int q:signalCells) if (square(q,e.pos)<=2) ++marked;
                if (marked>=2 && e.still>=1) form.field=true;
                if (signalCells.size()==1 && (e.phase==Forming || e.phase==Imminent) &&
                    (signalCells.front()==p.pos || signalCells.front()==before) && e.still>=1 &&
                    square(signalCells.front(),e.pos)<=4) {
                    form.markEvidence=std::min(5,form.markEvidence+1);
                }
                e.power=form.damageKnown ? form.power : e.breather ? 6 :
                        e.charger ? 5 : e.wanders ? 3 : form.power;
                e.reach=form.reach;
                e.diagonal=form.diagonal;
                e.spellcaster=form.markEvidence>=1 && !form.damageKnown && e.still>=1 &&
                    !e.charger && !e.breather;
                if (e.spellcaster) e.wanders=false;
                if (!e.charger && !e.breather && !e.spellcaster) {
                    if (!form.healthKnown && e.lastMove>=0 && !e.wanders)
                        e.hp=e.maxhp=std::max(3,e.hp);
                    if (!form.damageKnown && !e.wanders) {
                        if (form.healthKnown && form.health>=4) e.power=6;
                        else if (e.lastMove>=0) e.power=6;
                        else if (e.age<2) e.power=4;
                    }
                }
                e.field=(form.field && !form.orthogonal) || e.spellcaster;
            }
            e.lastMove=moved ? turn : old ? old->lastMove : -1;
            e.readyOn=old ? old->readyOn : -1;
            if (old && old->phase==Fire) {
                acted=true;
                e.fireReadyAt=turn+2;
            } else if (old) e.fireReadyAt=old->fireReadyAt;
            if (acted) e.readyOn=turn+e.period-1;
            if (old && moved) e.prev=old->pos;
            if (e.dir<0 && old) e.dir=old->dir;
            if (e.kind==Zombie) {
                if (m>=0) e.dir=m;
                else if (old && old->primed && old->dir>=0 && hitSource!=e.pos &&
                         !walkable(board[e.pos+Delta[old->dir]].tile)) e.dir=opposite(e.dir);
            } else if (e.kind==BlueSlime && m>=0) {
                e.dir=opposite(m);
            } else if (e.kind==OrangeSlime && m>=0 && m<4) {
                e.dir=(m+1)%4;
            } else if (e.headless) {
                if (wasHit && lastAction<4) e.dir=lastAction;
                else if (m>=0) e.dir=m;
                if (e.dir<0) {
                    const Momentum* best=nullptr;
                    int bestCost=100;
                    for (const Momentum& known:momentum) {
                        if (known.kind!=e.kind || known.dir<0 || known.dir>=8) continue;
                        int p=known.pos;
                        for (int i=0;i<=std::min(7,turn-known.turn);++i,p+=Delta[known.dir]) {
                            if (p==e.pos && 2*i+(turn-known.turn)<bestCost) {
                                bestCost=2*i+(turn-known.turn);
                                best=&known;
                            }
                        }
                    }
                    if (best) { e.dir=best->dir; e.track=best->track; }
                }
            } else if (e.phase==Idle && m>=0) {
                e.dir=m;
            }

            if (e.gone || e.frozen || e.phase==Stun || e.kind==Slime) {
                e.ready=0;
                e.cool=1;
            } else if (e.phase==Fire || e.primed || e.headless || e.period==1) {
                e.ready=1;
            } else if (e.kind==BlueSlime || e.kind==Zombie) {
                e.ready=0.08f;
                e.cool=1;
            } else if (turn<e.readyOn) {
                e.ready=0.02f;
                e.cool=1;
            } else if (skeleton(e.kind)) {
                e.ready=e.age>0 ? 0.18f : 0.65f;
                e.cool=e.ready<0.5f;
            } else {
                e.ready=0.84f;
                if (old && !acted && e.age>1 && old->cool==1) e.ready=0.99f;
            }
            if (e.kind==Silhouette) e.ready=0.4f;
            if (e.kind==Unknown && !hitPlayer && !e.primed && e.still>=2) {
                e.ready=e.field ? 0.15f : 0.58f;
            }
            if (moved && !flying(e.kind) && !minotaur(e.kind) && e.kind!=RedDragon &&
                !e.breather && !e.charger && water(board[e.pos].tile)) e.wet=true;
        }
    }
};
}

