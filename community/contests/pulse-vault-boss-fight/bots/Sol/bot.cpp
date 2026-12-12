#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

using nlohmann::json;

namespace {
// A padded power-of-two row makes unit offsets independent of room width.
constexpr int stride = 32;
constexpr int cells = stride * stride;
constexpr int far = 500;
constexpr int maxEnemies = 48;
constexpr int noPos = 0;
constexpr std::array<int, 5> direction{-stride, 1, stride, -1, 0};
constexpr std::array<const char*, 12> actionName{
    "UP", "RIGHT", "DOWN", "LEFT", "WAIT", "THROW_UP", "THROW_RIGHT", "THROW_DOWN",
    "THROW_LEFT", "USE_ITEM", "USE_ITEM_2", "USE_BOMB"
};
enum Action { Up, Right, Down, Left, Wait, ThrowUp, ThrowRight, ThrowDown, ThrowLeft,
              Item1, Item2, Bomb };
enum Kind {
    Warden, Conductor, Bell, Coffin, Skeleton, Armored, Mage, Knight, Hound,
    Minotaur, Specter, Ogre, Dragon, Monkey, Bat, Other
};
enum Weapon {
    Basic, Blade, Spear, Longsword, Broadsword, Rapier, Cat, Whip, Flail, Fists, Lute
};
enum Item { Empty, Food, Fireball, Fear, Stars };
enum Signal {
    None, Charge, Mallet, Stun, Smash, Breath, CrossLock, CrossAim, Reverse,
    Ice, Purple, Dissonance, Summon, GongCharge
};

struct Parameters {
    float ringerHurt = 7.f, duetHurt = 15.f;
    float ringerProgress = 1.f, duetProgress = 1.f;
    float ringerFight = .8f, duetFight = .8f;
    float ringerCaution = .5f, duetCaution = 1.1f;
    float ringerEscape = .6f, duetEscape = .55f;
    int ringerRoot = 3, duetRoot = 0;
    int ringerWidth = 72, duetWidth = 64;
    int ringerDepth = 7, duetDepth = 5;
    float breaking = 4.f;
    float fireAvoid = .6f;
    bool fireMobs = true;
    bool smartSpecials = true;
    bool northBell = true;
    int retreatCharge = 1;
    float gongRoute = 1.4f;
    float trapCost = 3.f;
    float bellFood = .95f;
    bool chargeLine = true, cardinalWarden = true;
    bool shieldDirection = true;
    float spareHealth = .9f;
    float urgency = .14f;
    bool conductorMotion = false, phasedSpecter = true, ogreCadence = true;
    float targetMotion = .4f;
    float protectPartner = 1.05f;
    float stageProgress = 1.65f;
    float stageFight = .76f;
    float luteProgress = 1.35f;
    float leadChase = 1.f;
    float freezeValue = .68f;
    float pendingHazard = .38f;
    float duelTempo = .25f;
    float shortSafety = 1.4f;
    float fragilePlay = 1.15f;
    float ringCombat = 1.0f;
    float lateRinger = 1.0f;
    float spendFood = 1.0f;
    float bombReward = 2.6f;
    float relayCare = 1.1f;
    bool useDuetBombs = true;
    float throwDebt = 7.0f;
    float landingTrap = 4.5f;
    int maxThrowWalk = 6;
    int duelThrowWalk = 3;
    float chargeEscape = 1.1f;
    float afterFood = .20f;
    bool forecastGrab = true, fastFear = true;
    float preserveWeapon = 1.25f;
};
Parameters params;

void configure(const std::string& level) {
    params = Parameters{};
    if (level == "ringer") {
        params.shortSafety = 0.4f;
        params.ringerHurt = 7.8f;
        params.gongRoute = 1.6f;
    }
    if (level == "duet") {
        params.stageProgress = 2.0f;
        params.duelThrowWalk = 30;
        params.duetHurt = 17.0f;
        params.protectPartner = 1.16f;
    }
    if (level == "relay") {
        params.relayCare = 1.25f;
    }
}

int col(int pos) { return pos & (stride - 1); }
int row(int pos) { return pos / stride; }
int distance(int a, int b) { return std::abs(col(a) - col(b)) + std::abs(row(a) - row(b)); }
int squareDistance(int a, int b) {
    return std::max(std::abs(col(a) - col(b)), std::abs(row(a) - row(b)));
}
int lineDir(int from, int to) {
    if (from == to) return 0;
    if (col(from) == col(to)) return to > from ? stride : -stride;
    if (row(from) == row(to)) return to > from ? 1 : -1;
    return 0;
}
int opp(int d) { return (d + 2) & 3; }
int sign(int n) { return (n > 0) - (n < 0); }
int pos(const json& value) {
    if (value.is_object() && value.contains("x") && value.contains("y")) {
        return (value.at("y").get<int>() + 1) * stride + value.at("x").get<int>() + 1;
    }
    return noPos;
}
int vectorOf(const json& value) {
    return value.is_object() ? value.value("dx", value.value("x", 0)) +
        stride * value.value("dy", value.value("y", 0)) : 0;
}
bool flag(const json& value, const char* key) { return value.value(key, false); }

std::array<int, 5> shape(Weapon w, int d) {
    const int forward = direction[d], side = direction[(d + 1) & 3];
    switch (w) {
        case Spear: case Longsword: case Rapier: return {forward, 2*forward, 0, 0, 0};
        case Broadsword: return {forward, forward-side, forward+side, 0, 0};
        case Whip: return {forward, forward-side, forward+side, forward-2*side, forward+2*side};
        case Cat: return {forward, forward-side, forward+side, -side, side};
        case Flail: return {forward-side, -side, forward+side, side, forward};
        default: return {forward, 0, 0, 0, 0};
    }
}

Kind enemyKind(const std::string& name) {
    if (name == "BELL_WARDEN") return Warden;
    if (name == "CONDUCTOR") return Conductor;
    if (name == "BELL") return Bell;
    if (name == "COFFIN") return Coffin;
    if (name.find("ARMORED_SKELETON") != name.npos) return Armored;
    if (name.find("SKELETON_MAGE") != name.npos) return Mage;
    if (name.find("SKELETON_KNIGHT") != name.npos) return Knight;
    if (name.find("SKELETON") != name.npos) return Skeleton;
    if (name == "HELLHOUND") return Hound;
    if (name.find("MINOTAUR") != name.npos) return Minotaur;
    if (name == "RIFT_SPECTER") return Specter;
    if (name == "OGRE") return Ogre;
    if (name.find("DRAGON") != name.npos) return Dragon;
    if (name.find("MONKEY") != name.npos) return Monkey;
    if (name.find("BAT") != name.npos) return Bat;
    return Other;
}
Weapon weaponKind(const std::string& name) {
    if (name == "blade") return Blade;
    if (name == "spear" || name == "titanium_spear") return Spear;
    if (name == "longsword") return Longsword;
    if (name == "broadsword") return Broadsword;
    if (name == "rapier") return Rapier;
    if (name == "cat") return Cat;
    if (name == "whip") return Whip;
    if (name == "flail") return Flail;
    if (name == "fists") return Fists;
    if (name.find("lute") != name.npos) return Lute;
    return Basic;
}
Signal signalKind(const std::string& name) {
    if (name == "RINGER_CHARGING") return Charge;
    if (name == "RINGER_CHARGE") return GongCharge;
    if (name == "MALLET_RAISED") return Mallet;
    if (name == "RINGER_STUNNED") return Stun;
    if (name == "OGRE_SMASH") return Smash;
    if (name.find("BREATH") != name.npos) return Breath;
    if (name == "CROSS_FIRE_LOCKED") return CrossLock;
    if (name == "CROSS_FIRE") return CrossAim;
    if (name == "REVERSE") return Reverse;
    if (name == "ICE" || name == "ICE_LOCKED") return Ice;
    if (name == "PURPLE_BLAST") return Purple;
    if (name.find("DISSONANCE") != name.npos) return Dissonance;
    if (name == "SUMMON") return Summon;
    return None;
}

struct Player {
    int16_t pos = 0;
    int16_t grabbed = 0;
    int8_t hp = 0, maxHp = 0, armor = 0;
    uint8_t frozen = 0, inverted = 0, invuln = 0, lastMove = Wait;
    Weapon weapon = Basic;
    std::array<Item, 2> items{Empty, Empty};
    std::array<uint8_t, 2> count{}, healing{};
    uint8_t bombs = 0;
};

struct Enemy {
    int16_t pos = 0;
    int8_t hp = 0;
    Kind kind = Other;
    int8_t facing = 0, charge = 0, away = 0, raw = 0;
    uint8_t stun = 0, fear = 0, parity = 0, freeze = 0, ability = 0, drift = 0;
    int8_t abilityDir = 0;
    int16_t ready = 0, skillReady = 0, windup = 0;
    bool immune = false, shield = false;
};

struct State {
    std::array<Player, 2> p;
    std::array<Enemy, maxEnemies> e;
    int16_t ground = 0;
    Weapon groundWeapon = Basic;
    bool leaveGround = false;
    int16_t bombPos = 0, bombTurn = 0;
    int16_t hitFire = 0;
    std::array<int16_t, 2> plannedFire{};
    int16_t plannedFireTurn = 0;
    int16_t step = 0;
    int16_t bossWait = 0;
    int8_t bossCharge = 0;
    uint8_t rung = 0, kills = 0, broken = 0;
    int16_t mallet = 0;
    bool gotButton = false;
    bool gotLute = false;
    bool hitBoss = false;
    float reward = 0;
    float loss = 0;
    float uncertainty = 0;
};

struct EnemyInfo {
    int id = 0, age = 0, raw = 0;
    Signal signal = None;
    int due = 0, through = 0, center = 0, target = 0, radius = 0;
    int movingDir = 0, leadCenter = 0, partnerCenter = 0, leadDue = 0, partnerDue = 0, wind = 0, maxHp = 0;
    int species = 0;
    std::vector<int> marked;
};

struct Memory {
    struct Entity {
        int pos = 0, first = 0, parity = -1, away = 0, stunUntil = 0, fearUntil = 0;
        int lastSkill = 0, lastAdvance = 0, lastFear = 0;
        Kind kind = Other;
    };
    std::array<Entity, 512> history{};
    std::array<int, cells> fireStart{};
    std::array<int, cells> lastLead{};
    std::array<int, cells> lastPartner{};
    int lastStage = 0;
    int lastProgress = 0;
    int lastBossHp = 100;
    int recentSpell = 0;
    int lastGong = 0, sealTurn = 0, finaleTurn = 0, lastCross = 0, lastReverse = 0;
    int pendingCrossTurn = 0, pendingCrossCenter = 0;
    std::array<int, cells> fireOverride{};
};

struct Room {
    std::array<char, cells> map{};
    std::array<bool, cells> staticBlocked{};
    std::array<int, cells> fireEnd{};
    std::array<int, cells> strikeAt{}, strikeDamage{};
    std::array<float, cells> leadHeat{}, partnerHeat{};
    std::array<int, 4> bells{};
    std::array<uint8_t,cells> bellBit{};
    std::array<int, 2> buttons{};
    std::array<EnemyInfo, maxEnemies> info;
    int left = 1, right = 0, top = 1, bottom = 0;
    int gong = 0, gongDir = 0, lute = 0;
    int stageBomb = 0, stageBombTurn = 0, targetBell = -1, fieldReverse = 0;
    int n = 0, boss = -1, turn = 0, phase = 0, maxTurns = 0;
    int nplayers = 1, completed = 0, total = 0;
    int lastProgress = 0, sealTurn = 0, finaleTurn = 0, reverseAt = 0, dynamicCrossAt = 0;
    int crossTurn = 0;
    std::array<int,2> crossCenters{};
    bool ringer = false, duet = false, relay = false, entrance = false, sealed = false;
    bool hasGoalPair = false, gate = false;
    bool pass(int p) const { return p > 0 && p < cells && map[p] == '.'; }
};

int armorFor(const json& items) {
    int armor = 0;
    for (const auto& j : items) {
        const std::string name = j.is_string() ? j.get<std::string>() : j.value("id", "");
        if (name == "armor") armor = 1;
        if (name == "chainmail") armor = 2;
        if (name == "platemail") armor = 3;
        if (name == "heavyplate") armor = 4;
    }
    return armor;
}

int rawDamage(Kind kind, int maxHp) {
    switch (kind) {
        case Dragon: return 6;
        case Minotaur: return maxHp >= 5 ? 5 : 3;
        case Specter: return 4;
        case Ogre: return 5;
        case Hound: return 3;
        case Armored: return maxHp + 2;
        case Mage: return maxHp + 2;
        case Skeleton: return maxHp + 1;
        case Knight: return 2 * maxHp;
        case Warden: return 4;
        case Monkey: return 2;
        default: return 2;
    }
}

int targetPlayer(const json& j) {
    return j.value("player", std::string("lead")) == "partner" ? 1 : 0;
}
int readOffset(const json& j, const char* key) {
    const auto it = j.find(key);
    return it == j.end() ? 0 : vectorOf(*it);
}
int readPos(const json& j, const char* key) {
    const auto it = j.find(key);
    return it == j.end() ? 0 : pos(*it);
}
void addCross(Room& r, int center, int at, int dmg) {
    if (!center) return;
    for (const int off : direction) {
        const int q = center + off;
        if (r.pass(q) && (!r.strikeAt[q] || at < r.strikeAt[q])) {
            r.strikeAt[q] = at;
            r.strikeDamage[q] = dmg;
        }
    }
}
void readRoom(const json& turn, Room& r, State& root, Memory& mem) {
    const auto stage = turn.value("stage", "");
    r.ringer = stage == "ringer";
    r.duet = stage == "duet";
    r.relay = turn.value("level", "") == "relay";
    r.turn = turn.at("turn_id").get<int>();
    r.phase = turn.value("phase", 1);
    r.maxTurns = turn.value("max_beats", 420);
    r.left = 2;
    r.top = 2;
    const int stageId = r.ringer ? 1 : r.duet ? 2 : 3;
    if (stageId != mem.lastStage) {
        mem = Memory{};
        mem.lastStage = stageId;
        mem.lastProgress = r.turn;
    }
    int y = 1;
    for (const auto& line : turn.at("map")) {
        int x = 1;
        for (char ch : line.get_ref<const std::string&>()) r.map[y * stride + x++] = ch;
        r.right = x - 2;
        ++y;
    }
    r.bottom = y - 2;
    const auto& enc = turn.at("encounter");
    if (r.ringer) {
        int i = 0;
        for (const auto& b : enc.at("bells")) {
            if (i == 4) break;
            r.bells[i] = pos(b);
            r.bellBit[r.bells[i]] = 1u << i;
            if (flag(b, "broken")) root.broken |= 1u << i;
            if (flag(b, "rung") || flag(b, "broken")) root.rung |= 1u << i;
            ++i;
        }
        if (enc.contains("target_bell") && enc["target_bell"].is_number_integer()) {
            r.targetBell = enc["target_bell"].get<int>() - 1;
        }
        r.gong = readPos(enc, "gong");
        if (r.gong) {
            if (row(r.gong) == 1) r.gongDir = stride;
            else if (col(r.gong) == 1) r.gongDir = 1;
            else if (row(r.gong) == r.bottom + 1) r.gongDir = -stride;
            else r.gongDir = -1;
        }
        if (enc.contains("wake_gate") && enc["wake_gate"].is_object()) {
            const auto& gate = enc["wake_gate"];
            root.kills = gate.value("kills", 0);
            r.gate = root.kills < gate.value("required", 0) && !r.gong;
        }
        if (r.gong != mem.lastGong) mem.lastProgress = r.turn;
        mem.lastGong = r.gong;
    }
    if (r.duet) {
        const auto& entry = enc.at("entrance");
        r.entrance = flag(entry, "done");
        r.nplayers = 2;
        r.completed = enc.value("completed", 0);
        r.total = enc.value("total", 4);
        if (!r.entrance) {
            for (int i = 0; i < 2; ++i) r.buttons[i] = pos(entry.at("tiles")[i]);
            r.hasGoalPair = true;
        } else {
            for (const auto& b : enc.at("buttons")) {
                if (flag(b, "done")) continue;
                for (int i = 0; i < 2; ++i) r.buttons[i] = pos(b.at("tiles")[i]);
                r.hasGoalPair = true;
                break;
            }
        }
        if (enc.contains("lute") && enc["lute"].is_object() && !flag(enc["lute"], "on_stage")) {
            r.lute = readPos(enc, "lute");
        }
        if (enc.contains("stage_bomb") && enc["stage_bomb"].is_object()) {
            const auto& b = enc["stage_bomb"];
            r.stageBomb = readPos(b, "pos");
            r.stageBombTurn = b.value("resolves_on", 0);
        }
        if (enc.contains("field_warning") && enc["field_warning"].is_object()) {
            const auto& warning = enc["field_warning"];
            const int when = warning.value("resolves_on", 0);
            if (warning.value("kind", "") == "REVERSE") r.fieldReverse = when;
            if (warning.contains("centers")) {
                r.crossTurn = when;
                int count = 0;
                for (const auto& location : warning["centers"]) if (count < 2) {
                    r.crossCenters[count++] = pos(location);
                }
            }
            if (warning.contains("cells")) for (const auto& v : warning["cells"]) {
                const int q = pos(v);
                r.strikeAt[q] = when;
                r.strikeDamage[q] = 1;
            }
        }
    }
    for (const auto& j : turn.at("players")) {
        Player& p = root.p[j.value("id", "") == "partner" ? 1 : 0];
        p.pos = pos(j);
        p.hp = j.at("hp").get<int>();
        p.maxHp = j.at("max_hp").get<int>();
        p.armor = armorFor(j.at("items"));
        p.grabbed = j.value("grabbed_by", 0);
        p.invuln = j.value("invulnerable_beats", 0);
        p.frozen = j.value("frozen_beats", 0);
        p.inverted = j.value("inverted_beats", 0);
        p.weapon = weaponKind(j.value("weapon", ""));
        p.bombs = j.value("bombs", 0);
        if (j.contains("last_move") && j["last_move"].is_string()) {
            for (int d = 0; d < 4; ++d) if (j["last_move"] == actionName[d]) p.lastMove = d;
        }
        if (j.contains("consumables")) for (int i = 0; i < 2; ++i) {
            const auto& v = j["consumables"][i];
            if (v.is_null()) continue;
            const std::string key = v.is_string() ? v.get<std::string>() : v.value("id", "");
            p.count[i] = v.is_object() ? v.value("count", 1) : 1;
            if (key == "scroll_fireball") p.items[i] = Fireball;
            else if (key == "scroll_fear") p.items[i] = Fear;
            else if (key == "throwing_stars") p.items[i] = Stars;
            else {
                p.items[i] = Food;
                p.healing[i] = key == "apple" ? 2 : key == "cheese" ? 4 : key == "ham" ? 8 : 6;
            }
        }
    }
    for (const auto& j : turn.at("ground_items")) {
        if (j.value("kind", "") != "WEAPON") continue;
        root.ground = pos(j);
        root.groundWeapon = weaponKind(j.value("weapon", ""));
        root.leaveGround = flag(j, "requires_exit");
    }
    for (const auto& bomb : turn.at("active_bombs")) {
        root.bombPos = pos(bomb);
        root.bombTurn = bomb.value("resolves_on", 0);
    }
    const auto markFire = [&](int center, int radius, int end) {
        if (!center) return;
        for (int dx = -radius; dx <= radius; ++dx) {
            for (int dy = -radius; dy <= radius; ++dy) {
                if (std::abs(dx) + std::abs(dy) > radius) continue;
                const int q = center + dx + dy * stride;
                if (q > 0 && q < cells) mem.fireOverride[q] = end;
            }
        }
    };
    if (r.duet && mem.pendingCrossTurn == r.turn - 1) {
        markFire(mem.pendingCrossCenter, 1, r.turn + 4);
    }
    for (const auto& event : turn.at("events")) {
        const std::string& type = event.at("type").get_ref<const std::string&>();
        const int id = event.contains("enemy") && event["enemy"].is_number_integer()
            ? event["enemy"].get<int>() : 0;
        if (type == "CONDUCTOR_TELEPORT" && r.duet) {
            markFire(readPos(event, "to"), 2, r.turn + 6);
            mem.recentSpell = r.turn-1;
        }
        if (r.duet && (type == "DISSONANCE_WIND" || type == "ICE_HIT")) mem.recentSpell = r.turn-1;
        if (type == "FIELD_RESOLVED") {
            if (event.contains("centers")) {
                mem.lastCross = r.turn - 1;
                for (const auto& center : event["centers"]) markFire(pos(center), 1, r.turn + 6);
            }
            if (event.value("kind", "") == "REVERSE") mem.lastReverse = r.turn - 1;
        }
        if (type == "ENTRY_SEALED") mem.sealTurn = r.turn;
        if (type == "DUET_FINALE") mem.finaleTurn = r.turn;
        if (type == "BELL_RUNG" || type == "RINGER_GATE_KILL" || type == "BUTTON_PAIR_ACTIVATED" ||
            type == "ENTRY_ACTIVATED" || type == "ENTRY_SEALED" || type == "LUTE_PICKED_UP" ||
            type == "GONG_STRUCK" || type == "STAGE_COLLAPSE") mem.lastProgress = r.turn;
        if (id <= 0 || id >= static_cast<int>(mem.history.size())) continue;
        auto& e = mem.history[id];
        if (type == "ENEMY_BEHEADED") e.away = readOffset(event, "direction");
        if (type == "SKILL") e.lastSkill = r.turn - 1;
        if (type == "ENEMY_FEARED") e.lastFear = r.turn - 1;
        if (type == "ENEMY_STUNNED") e.stunUntil = r.turn + 2;
        if (type == "PLAYER_DAMAGED" || type == "MAGE_WIND" || type == "MAGE_WIND_BLOCKED") {
            e.parity = (r.turn - 1) & 1;
        }
    }
    std::array<bool, cells> fire{};
    for (const auto& eff : turn.at("effects")) {
        if (eff.value("kind", "") != "FIRE") continue;
        const int q = pos(eff);
        fire[q] = true;
        if (!mem.fireStart[q]) mem.fireStart[q] = r.turn;
        r.fireEnd[q] = std::max({r.turn, mem.fireOverride[q], mem.fireStart[q] + (r.phase == 1 ? 4 : 6)});
    }
    for (int q = 0; q < cells; ++q) if (!fire[q]) {
        mem.fireStart[q] = 0;
        mem.fireOverride[q] = 0;
    }
    for (const auto& j : turn.at("enemies")) {
        const int idx = r.n;
        if (idx >= maxEnemies) break;
        Enemy& e = root.e[idx];
        EnemyInfo& info = r.info[idx];
        e.pos = pos(j);
        const std::string kindName = j.value("kind", "");
        e.kind = enemyKind(kindName);
        e.hp = j.value("hp", 1);
        e.immune = flag(j, "invulnerable");
        e.shield = flag(j, "shield");
        e.facing = readOffset(j, "facing");
        e.charge = readOffset(j, "charge_dir");
        e.away = readOffset(j, "headless_dir");
        info.id = j.at("id").get<int>();
        info.maxHp = j.value("max_hp", int(e.hp));
        if (kindName == "BLUE_DRAGON") info.species = 1;
        else if (kindName == "RED_DRAGON") info.species = 2;
        else if (kindName == "RED_BAT") info.species = 3;
        info.raw = rawDamage(e.kind, info.maxHp);
        e.raw = info.raw;
        if (info.id > 0 && info.id < static_cast<int>(mem.history.size())) {
            auto& m = mem.history[info.id];
            if (!m.first || m.kind != e.kind) {
                const int existingAway = m.away;
                m = {};
                m.first = r.turn;
                m.kind = e.kind;
                m.away = existingAway;
            }
            if (e.pos != m.pos && m.pos && e.pos != noPos && e.kind != Warden) {
                bool movedByHit = false;
                for (const auto& v : turn.at("events")) {
                    if (!v.contains("enemy") || !v["enemy"].is_number_integer() ||
                        v["enemy"].get<int>() != info.id) continue;
                    const std::string type = v.value("type", "");
                    if (type == "ENEMY_SHIELD_BLOCKED" || type == "ENEMY_SHIELD_BROKEN" ||
                        type == "ENEMY_DISMOUNTED" || type == "ENEMY_BEHEADED" ||
                        type == "ENEMY_DAMAGED") movedByHit = true;
                }
                if (!movedByHit) {
                    m.parity = (r.turn - 1) & 1;
                    m.lastAdvance = r.turn - 1;
                }
            }
            e.parity = m.parity >= 0 ? m.parity : (m.first + (e.kind == Dragon)) & 1;
            if (flag(j, "headless") && !e.away) e.away = m.away;
            if (flag(j, "stunned")) e.stun = std::clamp(m.stunUntil - r.turn, 1, 2);
            if (flag(j, "frightened") || flag(j, "fleeing")) e.fear = 2;
            if (j.contains("fear_beats")) e.fear = j.value("fear_beats", 0);
            e.freeze = j.value("frozen_beats", 0);
            e.drift = (e.kind == Bat && info.species == 3) ? 1 : 0;
            if (e.kind == Ogre) {
                if (m.lastAdvance) e.ready = m.lastAdvance + 3;
                if (m.lastSkill) e.ready = std::max<int>(e.ready,m.lastSkill+2);
                if (params.ogreCadence) {
                    if (!e.ready) e.ready = m.first;
                    if (e.ready < r.turn) e.ready += ((r.turn-e.ready+2)/3)*3;
                }
            }
            if (e.kind == Conductor && params.conductorMotion) {
                e.ready = std::max(m.lastAdvance+2,mem.recentSpell+1);
            }
            if (e.kind == Dragon && m.lastSkill) e.skillReady = m.lastSkill + 5;
            m.pos = e.pos;
            info.age = r.turn - m.first;
        }
        if (j.contains("telegraph") && j["telegraph"].is_string()) {
            info.signal = signalKind(j["telegraph"].get_ref<const std::string&>());
            if (j.contains("telegraph_data") && j["telegraph_data"].is_object()) {
                const auto& td = j["telegraph_data"];
                info.movingDir = readOffset(td, "direction");
                info.due = td.value("resolves_on", r.turn);
                info.through = td.value("through_turn", info.due);
                info.center = readPos(td, "target");
                if (!info.center) info.center = readPos(td, "center");
                if (!info.center && (info.signal == Purple || info.signal == Ice)) {
                    info.center = readPos(td, "from");
                }
                info.target = targetPlayer(td);
                info.radius = td.value("radius", td.value("range", 0));
                info.leadCenter = readPos(td, "lead_center");
                info.partnerCenter = readPos(td, "partner_center");
                info.leadDue = td.value("lead_resolves_on", 0);
                info.partnerDue = td.value("partner_resolves_on", 0);
                info.wind = readOffset(td, "wind_dir");
                if (info.signal == Smash || info.signal == Breath) {
                    e.ability = info.signal == Smash ? 1 : info.species == 1 ? 2 : 3;
                    e.windup = info.due;
                    e.abilityDir = info.movingDir;
                }
                if (td.contains("cells")) {
                    for (const auto& v : td["cells"]) info.marked.push_back(pos(v));
                }
                if (info.signal == CrossLock) {
                    r.crossTurn = info.due;
                    r.crossCenters[0] = info.center;
                    addCross(r, info.center, info.due, 1);
                    mem.pendingCrossTurn = info.due;
                    mem.pendingCrossCenter = info.center;
                }
            }
        }
        if (e.kind == Warden || e.kind == Conductor) {
            r.boss = idx;
            if (mem.lastBossHp != e.hp) mem.lastProgress = r.turn;
            mem.lastBossHp = e.hp;
        }
        if (e.immune && r.duet && r.phase == 1) r.staticBlocked[e.pos] = true;
        ++r.n;
    }
    if (r.boss >= 0 && r.ringer) {
        const auto& info = r.info[r.boss];
        if (info.signal == Charge || info.signal == GongCharge) root.bossCharge = info.movingDir;
        if (info.signal == Stun) root.bossWait = -std::max(1, info.through - r.turn + 1);
        if (info.signal == Mallet) root.mallet = info.center;
    }
    if (r.duet) r.sealed = r.entrance && root.p[0].pos / stride < 11 && root.p[1].pos / stride < 11;
    r.sealTurn = mem.sealTurn;
    r.finaleTurn = mem.finaleTurn;
    if (r.duet && r.sealTurn) {
        const int firstReverse = r.sealTurn + 3;
        r.reverseAt = firstReverse + 16 * std::max(0, (r.turn - firstReverse + 15) / 16);
    }
    if (r.duet && r.phase == 2) {
        r.reverseAt = r.fieldReverse ? r.fieldReverse : mem.lastReverse ? mem.lastReverse + 16 : 0;
        if (mem.lastCross && r.turn <= mem.lastCross + 14) r.dynamicCrossAt = mem.lastCross + 14;
    }
    r.lastProgress = mem.lastProgress;
    root.step = r.turn;
    for (int q = 0; q < cells; ++q) {
        const int elapsed = r.turn - mem.lastLead[q];
        if (mem.lastLead[q] && elapsed < 12 && mem.lastLead[q] >= r.lastProgress) {
            r.leadHeat[q] = (12 - elapsed) * 0.042f;
        }
        const int elapsedPartner = r.turn - mem.lastPartner[q];
        if (mem.lastPartner[q] && elapsedPartner < 12 && mem.lastPartner[q] >= r.lastProgress) {
            r.partnerHeat[q] = (12 - elapsedPartner) * 0.027f;
        }
    }
}

// Reverse distances on both player positions. The hallway search also tracks
// the phase of the observed reversal cycle.
struct PairDistances {
    std::array<int, cells> index{};
    std::vector<int> tiles;
    std::vector<int16_t> dist;
    std::string key;
    int period = 1, anchor = 0;

    void prepare(const Room& r, const State& s) {
        std::string nextKey;
        nextKey.reserve(cells + 16);
        for (int q = 0; q < cells; ++q) {
            nextKey.push_back(r.staticBlocked[q] ? 'E' : r.pass(q) ? '.' : '#');
        }
        for (const int q : r.buttons) {
            nextKey += std::to_string(q);
            nextKey.push_back('/');
        }
        nextKey.push_back(r.entrance ? '1' : '0');
        nextKey.push_back(r.sealed ? '1' : '0');
        nextKey.push_back('a' + s.p[0].weapon);
        nextKey.push_back('a' + s.p[1].weapon);
        const int nextPeriod = r.sealed && r.phase == 1 && r.sealTurn ? 16 : 1;
        nextKey.push_back(nextPeriod == 1 ? 'S' : 'T');
        if (nextKey == key && anchor == r.sealTurn) return;
        key = std::move(nextKey);
        period = nextPeriod;
        anchor = r.sealTurn;
        index.fill(-1);
        tiles.clear();
        for (int q = 0; q < cells; ++q) if (r.pass(q) && !r.staticBlocked[q]) {
            index[q] = static_cast<int>(tiles.size());
            tiles.push_back(q);
        }
        const int size = static_cast<int>(tiles.size());
        const int nodes = size * size;
        if (!nodes) return;
        dist.assign(nodes * period, far);
        const auto tileIndex = [&](int q) { return q >= 0 && q < cells ? index[q] : -1; };
        std::array<std::vector<std::array<int, 4>>, 2> movement;
        for (int p = 0; p < 2; ++p) {
            movement[p].resize(size);
            for (int a = 0; a < size; ++a) for (int d = 0; d < 4; ++d) {
                const int q = tiles[a];
                const int next = q + direction[d];
                int dest = tileIndex(next);
                if (dest >= 0 && s.p[p].weapon != Lute) {
                    for (const int off : shape(s.p[p].weapon, d)) {
                        if (!off || (off == 2 * direction[d] && !r.pass(next))) continue;
                        if (q + off > 0 && q + off < cells && r.staticBlocked[q + off]) {
                            dest = -1;
                            break;
                        }
                    }
                }
                movement[p][a][d] = dest < 0 ? a : dest;
            }
        }
        struct Edges {
            std::vector<int> head, next, from;
        };
        std::array<Edges, 2> incoming;
        const int polarities = period > 1 ? 2 : 1;
        for (int inv = 0; inv < polarities; ++inv) {
            incoming[inv].head.assign(nodes, -1);
            incoming[inv].next.reserve(nodes * 4);
            incoming[inv].from.reserve(nodes * 4);
        }
        std::vector<int> queue;
        queue.reserve(nodes * period);
        for (int a = 0; a < size; ++a) for (int b = 0; b < size; ++b) {
            if (a == b) continue;
            const int state = a * size + b;
            const int qa = tiles[a], qb = tiles[b];
            const bool done = r.entrance && !r.sealed
                ? row(qa) < 11 && row(qb) < 11
                : (qa == r.buttons[0] && qb == r.buttons[1]) ||
                  (qb == r.buttons[0] && qa == r.buttons[1]);
            if (done) for (int t = 0; t < period; ++t) {
                dist[t * nodes + state] = 0;
                queue.push_back(t * nodes + state);
            }
            for (int inv = 0; inv < polarities; ++inv) {
                auto& edges = incoming[inv];
                for (int d = 0; d < 4; ++d) {
                    int na = movement[0][a][d];
                    int nb = movement[1][b][inv ? opp(d) : d];
                    if (na == b && nb == a) continue;
                    if (na == nb && na != a && nb != b) nb = b;
                    if (na == b && nb == b) na = a;
                    if (nb == a && na == a) nb = b;
                    if (na == nb || (na == a && nb == b)) continue;
                    const int next = na * size + nb;
                    edges.next.push_back(edges.head[next]);
                    edges.head[next] = static_cast<int>(edges.from.size());
                    edges.from.push_back(state);
                }
            }
        }
        for (size_t h = 0; h < queue.size(); ++h) {
            const int id = queue[h], dest = id % nodes;
            const int t = (id / nodes + period - 1) % period;
            const auto& edges = incoming[t >= 4 && t <= 9];
            const int off = t * nodes;
            if (period > 1 && dist[off + dest] == far) {
                dist[off + dest] = dist[id] + 1;
                queue.push_back(off + dest);
            }
            for (int link = edges.head[dest]; link >= 0; link = edges.next[link]) {
                const int from = off + edges.from[link];
                if (dist[from] != far) continue;
                dist[from] = dist[id] + 1;
                queue.push_back(from);
            }
        }
    }

    int get(int a, int b, int time) const {
        const int ia = index[a], ib = index[b];
        if (ia < 0 || ib < 0 || dist.empty()) return far;
        const int n = static_cast<int>(tiles.size());
        const int t = (time - anchor + period) % period;
        return dist[t * n * n + ia * n + ib];
    }
};

// Guides the Warden to a gong using terrain and charge direction. The tactical
// search accounts for moving enemies and obstacles in the charge lane.
struct GongRoutes {
    std::array<int, cells> index{};
    std::vector<int> tiles;
    std::vector<int16_t> dist;
    std::array<char,cells> oldMap{};
    int oldGong = 0;

    void prepare(const Room& r) {
        if (!r.gong || (r.gong == oldGong && r.map == oldMap)) return;
        oldMap = r.map;
        oldGong = r.gong;
        index.fill(-1);
        tiles.clear();
        for (int q = 0; q < cells; ++q) if (r.pass(q) || q == r.gong) {
            index[q] = static_cast<int>(tiles.size());
            tiles.push_back(q);
        }
        const int n = static_cast<int>(tiles.size());
        const int nodes = 5 * n * n;
        dist.assign(nodes,far);
        std::vector<int> head(nodes,-1), next, from;
        from.reserve(4*nodes);
        next.reserve(4*nodes);
        const auto state = [n](int p, int b, int dir) { return (p*n+b)*5+dir; };
        struct Slide { int end, length; bool gong; };
        std::vector<std::array<Slide,4>> slides(n);
        for (int b = 0; b < n; ++b) {
            for (int d = 0; d < 4; ++d) {
                int q = tiles[b], len = 0;
                bool done = false;
                const int step = direction[d];
                while (r.pass(q+step) || q+step == r.gong) {
                    q += step;
                    ++len;
                    if (q == r.gong) {
                        done = true;
                        break;
                    }
                }
                slides[b][d] = {index[q],len,done};
            }
        }
        std::vector<int> queue;
        queue.reserve(nodes);
        for (int lead = 0; lead < n; ++lead) for (int boss = 0; boss < n; ++boss) {
            if (lead == boss || tiles[lead] == r.gong) continue;
            const int p = tiles[lead], b = tiles[boss];
            for (const int step : direction) {
                const int a = r.pass(p+step) && p+step != b ? p+step : p;
                const int na = index[a];
                const int line = lineDir(b,a);
                const int md = distance(b,a);
                for (int d = 0; d <= Wait; ++d) {
                    const int src = state(lead,boss,d);
                    int nb = boss, nd = Wait;
                    if (d < Wait) {
                        const auto& slide = slides[boss][d];
                        if (line == direction[d] && md <= slide.length) continue;
                        nb = slide.end;
                        if (slide.gong) {
                            if (distance(a,r.gong) <= 5 && dist[src] == far) {
                                dist[src] = 1;
                                queue.push_back(src);
                            }
                            continue;
                        }
                    } else if (line && md <= 6 &&
                               (!params.chargeLine || (slides[boss][line == 1 ? Right : line == -1 ? Left :
                               line == stride ? Down : Up].length >= md))) {
                        for (int k = 0; k < 4; ++k) if (direction[k] == line) nd = k;
                    } else if (squareDistance(b,a) == 1) {
                        continue;
                    } else {
                        const int dx = col(a)-col(b), dy = row(a)-row(b);
                        int xx = sign(dx), yy = sign(dy)*stride;
                        const int both = xx + yy;
                        if (std::abs(dx)<std::abs(dy)) std::swap(xx,yy);
                        const int side = std::abs(xx) == 1 ? stride : 1;
                        const std::array<int,5> offsets = params.cardinalWarden
                            ? std::array<int,5>{xx,yy,both,xx-side,xx+side}
                            : std::array<int,5>{both,xx,yy,0,0};
                        for (int off : offsets) {
                            if (off && r.pass(b+off) && b+off != a) {
                                nb = index[b+off];
                                break;
                            }
                        }
                    }
                    const int dest = state(na,nb,nd);
                    if (dest == src) continue;
                    next.push_back(head[dest]);
                    head[dest] = static_cast<int>(from.size());
                    from.push_back(src);
                }
            }
        }
        for (size_t h = 0; h < queue.size(); ++h) {
            const int dest = queue[h];
            for (int e = head[dest]; e >= 0; e = next[e]) {
                const int src = from[e];
                if (dist[src] != far) continue;
                dist[src] = dist[dest] + 1;
                queue.push_back(src);
            }
        }
    }

    int get(int p, int b, int charge) const {
        if (dist.empty() || index[p] < 0 || index[b] < 0) return far;
        int dir = Wait;
        if (charge) for (int d = 0; d < 4; ++d) if (direction[d] == charge) dir = d;
        const int n = static_cast<int>(tiles.size());
        return dist[(index[p]*n+index[b])*5+dir];
    }
};

using Distances = std::array<int16_t, cells>;
Distances distances(const Room& r, const std::vector<int>& targets) {
    Distances out;
    out.fill(far);
    std::array<int, cells> queue{};
    int h = 0, t = 0;
    for (const int q : targets) if (r.pass(q) && out[q] != 0) {
        queue[t++] = q;
        out[q] = 0;
    }
    while (h < t) {
        const int q = queue[h++];
        for (int d = 0; d < 4; ++d) {
            const int u = q + direction[d];
            if (!r.pass(u) || out[u] < far || r.staticBlocked[u]) continue;
            out[u] = out[q] + 1;
            queue[t++] = u;
        }
    }
    return out;
}

struct Planner {
    const Room& r;
    const State& start;
    PairDistances& pairs;
    GongRoutes& gongRoutes;
    std::array<Distances, 4> bellDist;
    Distances goalDist, pickupDist;
    int bossPos = 0;
    int enemiesAtStart = 0;

    Planner(const Room& room, const State& initial, PairDistances& pairDist, GongRoutes& routes)
        : r(room), start(initial), pairs(pairDist), gongRoutes(routes) {
        if (r.boss >= 0) {
            bossPos = start.e[r.boss].pos;
        }
        for (int i = 0; i < r.n; ++i) if (!start.e[i].immune && i != r.boss) ++enemiesAtStart;
        if (r.ringer) {
            for (int i = 0; i < 4; ++i) {
                std::vector<int> adj;
                for (const int step : direction) if (step) adj.push_back(r.bells[i] + step);
                bellDist[i] = distances(r, adj);
            }
            if (r.gong) {
                if (params.gongRoute > 0.f) gongRoutes.prepare(r);
                goalDist = distances(r, {r.gong + r.gongDir, r.gong + 2 * r.gongDir});
            }
        }
        if (start.ground && start.p[0].weapon == Fists) pickupDist = distances(r,{start.ground});
        if (r.duet) {
            if (r.hasGoalPair || !r.sealed) pairs.prepare(r, start);
            if (start.p[0].weapon == Lute && bossPos) {
                std::vector<int> adj;
                for (const int step : direction) if (step) adj.push_back(bossPos + step);
                goalDist = distances(r, adj);
            } else if (r.lute) {
                goalDist = distances(r, {r.lute});
            }
        }
    }

    bool paired(int a, int b) const {
        return (a == r.buttons[0] && b == r.buttons[1]) || (b == r.buttons[0] && a == r.buttons[1]);
    }

    float taskValue(const State& s) const {
        const int a = s.p[0].pos, b = s.p[1].pos;
        if (r.ringer) {
            const auto& boss = s.e[r.boss];
            if (s.hitBoss) {
                if (s.e[r.boss].hp <= 0) return 30;
                const int edgeDistance = std::min({col(a)-r.left, r.right-col(a),
                    row(a)-r.top, r.bottom-row(a)});
                return 22.f + 3.4f * std::min(2, edgeDistance);
            }
            if (s.rung != 15) {
                int best = far;
                for (int i = 0; i < 4; ++i) if (!(s.rung & (1 << i))) {
                    best = std::min(best, static_cast<int>(bellDist[i][a]));
                }
                return -0.85f * best;
            }
            if (!r.gong) {
                if (!r.gate || s.kills >= 2) return -0.2f * distance(a, 9 + stride * 7);
                int best = 28;
                for (int i = 0; i < r.n; ++i) {
                    const auto& e = s.e[i];
                    if (e.hp > 0 && (e.kind == Dragon || e.kind == Ogre ||
                                    e.kind == Minotaur || e.kind == Specter)) {
                        best = std::min(best, distance(a, e.pos));
                    }
                }
                return -0.50f * std::max(0, best - 1);
            }
            if (s.bossWait < 0) {
                const int side = distance(a, boss.pos);
                const bool ranged = s.p[0].weapon == Blade || s.p[0].weapon == Basic ||
                                    s.p[0].weapon == Spear;
                const int aligned = ranged && lineDir(a, boss.pos) ? 1 : 0;
                return 14.f - 3.0f * (aligned ? 1 : side);
            }
            if (params.gongRoute > 0.f) {
                const int route = gongRoutes.get(a,boss.pos,s.bossCharge);
                if (route < far) {
                    const float helpful = 1.f - 0.024f * std::min(13,enemiesAtStart);
                    return 7.f - params.gongRoute * helpful * route - .22f * goalDist[a];
                }
            }
            const int wallOffset = (r.gongDir == stride || r.gongDir == -stride)
                ? std::abs(col(boss.pos) - col(r.gong)) : std::abs(row(boss.pos) - row(r.gong));
            const int playerOffset = (r.gongDir == stride || r.gongDir == -stride)
                ? std::abs(col(a) - col(r.gong)) : std::abs(row(a) - row(r.gong));
            const int depth = distance(boss.pos, r.gong) - wallOffset;
            const int playerDepth = distance(a, r.gong) - playerOffset;
            if (s.bossCharge && wallOffset == 0 && s.bossCharge == -r.gongDir) {
                return 9.f - 0.45f * depth - 1.1f * goalDist[a];
            }
            if (wallOffset == 0 && depth >= 3) {
                const int desired = std::max(1, depth - 4);
                return -1.5f * playerOffset - 0.70f * std::abs(playerDepth - desired);
            }
            return -0.80f * wallOffset - 1.25f * playerOffset -
                0.70f * std::abs(playerDepth - 2);
        }
        if (!r.duet) return 0.f;
        if (!r.sealed || r.hasGoalPair) {
            if (s.gotButton) return 9.f;
            const int d = pairs.get(a, b, s.step);
            if (d < far) return -params.stageProgress * 0.90f * d;
            if (r.entrance && !r.sealed) return -200.f - 1.5f *
                (std::max(row(a) - 10, 0) + std::max(row(b) - 10, 0));
            const int targetDist = std::min(distance(a, r.buttons[0]) + distance(b, r.buttons[1]),
                                            distance(a, r.buttons[1]) + distance(b, r.buttons[0]));
            return -100.f - params.stageProgress * 0.8f * targetDist;
        }
        if (r.lute && start.p[0].weapon != Lute) {
            return s.gotLute ? 14.f : -params.luteProgress * 1.15f * goalDist[a];
        }
        if (start.p[0].weapon == Lute && bossPos) {
            const int d = distance(a, s.e[r.boss].pos);
            return s.hitBoss ? 16.f : -params.leadChase * 1.70f *
                ((1.f-params.targetMotion) * d + params.targetMotion * goalDist[a]);
        }
        return 0.f;
    }

    void hurt(State& s, int who, int raw) const {
        Player& p = s.p[who];
        if (p.invuln || p.hp <= 0) return;
        const int damage = std::max(1, raw - p.armor);
        p.hp -= damage;
        p.frozen = 0;
        p.invuln = 2;
        const float fragility = p.maxHp <= 0 ? 0 : (float)(p.maxHp - p.hp) / p.maxHp;
        const float priority = r.ringer ? params.ringerHurt : params.duetHurt;
        float protection = 1.f;
        if (r.duet && params.spareHealth > 0.f) {
            int reserve = 0;
            for (int slot = 0; slot < 2; ++slot) if (p.items[slot] == Food && p.count[slot]) reserve += p.healing[slot];
            const int usable = std::min(reserve, 6);
            protection += .035f * params.spareHealth * (5 - usable);
            if (who == 1) protection *= params.protectPartner;
        }
        if (r.ringer && r.relay) protection *= params.relayCare;
        s.loss += damage * priority * (1.f + .58f * fragility) * protection;
        if (p.hp <= 3 && p.hp > 0) s.loss += params.fragilePlay * (4 - p.hp);
        if (p.hp <= 2) s.loss += (3 - std::max(0, int(p.hp))) * .35f * priority;
    }

    float combatValue(const State& s, const Enemy& e) const {
        if (e.kind == Warden || e.kind == Conductor) return 0;
        if (r.ringer) {
            const bool large = e.kind == Dragon || e.kind == Ogre ||
                               e.kind == Minotaur || e.kind == Specter;
            if (large) return r.gate && s.kills < 2 ? 2.2f : 1.15f;
            return e.kind == Mage || e.kind == Knight ? 1.35f : 0.98f;
        }
        return r.phase == 1 ? params.stageFight * 1.30f : .75f;
    }

    bool hit(State& s, int index, int src, int impulse, int damage, bool piercing = false,
             bool lute = false) const {
        Enemy& e = s.e[index];
        if (e.hp <= 0) return false;
        if (e.kind == Warden) {
            if (s.bossWait >= 0) return true;
            e.hp -= damage;
            if (damage) {
                s.hitBoss = true;
                s.bossWait = 0;
                s.reward += e.hp <= 0 ? 110.f : 32.f;
            }
            return true;
        }
        if (e.kind == Conductor) {
            if (!lute || s.hitBoss) return true;
            e.hp -= damage;
            s.hitBoss = true;
            s.hitFire = e.pos;
            s.reward += e.hp <= 0 ? 100.f : 21.f;
            return true;
        }
        if (e.immune || damage == 0) return true;
        e.freeze = 0;
        if (e.kind == Knight) {
            e.kind = Armored;
            e.shield = true;
            e.facing = impulse;
            e.raw = rawDamage(Armored, r.info[index].maxHp);
            e.parity = s.step & 1;
            e.stun = 1;
            shiftEnemy(s, index, impulse);
            s.reward += 2.4f;
            return true;
        }
        if (e.shield && !piercing && distance(src, e.pos) == 1 &&
            lineDir(e.pos, src) == e.facing) {
            if (damage >= r.info[index].maxHp) {
                e.kind = Skeleton;
                e.shield = false;
                e.raw = rawDamage(Skeleton, r.info[index].maxHp);
                s.reward += 1.55f;
            }
            const int previous = e.pos;
            shiftEnemy(s, index, impulse);
            if (params.shieldDirection && e.pos != previous) {
                e.facing = impulse;
                e.stun = 1;
            }
            return true;
        }
        const float scale = combatValue(s, e) *
            (r.ringer ? params.ringerFight * (r.phase < 2 ? params.ringCombat : params.lateRinger)
                      : params.duetFight);
        e.hp -= damage;
        s.reward += scale * std::min(damage, damage + static_cast<int>(e.hp));
        if (e.hp <= 0) {
            for (auto& player : s.p) if (player.grabbed == r.info[index].id) player.grabbed = 0;
            s.reward += scale * 2.0f;
            if (r.gate && (e.kind == Dragon || e.kind == Ogre ||
                           e.kind == Minotaur || e.kind == Specter)) {
                ++s.kills;
                s.reward += 8.f;
            }
        } else if ((e.kind == Skeleton || e.kind == Armored) &&
                   e.hp == 1 && r.info[index].maxHp >= 2 && !e.away) {
            e.away = impulse;
            e.shield = false;
            e.kind = Skeleton;
            s.reward += scale * 1.2f;
        }
        return true;
    }

    int enemyAt(const State& s, int q) const {
        for (int i = 0; i < r.n; ++i) if (s.e[i].hp > 0 && s.e[i].pos == q) return i;
        return -1;
    }

    bool pass(const State& s, int q) const {
        return r.pass(q) || (q > 0 && q < cells && (s.broken & r.bellBit[q]));
    }

    bool open(const State& s, int q) const {
        return pass(s, q) && enemyAt(s, q) < 0 && s.p[0].pos != q && s.p[1].pos != q;
    }

    bool ring(State& s, int q) const {
        for (int i = 0; i < 4; ++i) if (r.bells[i] == q) {
            if (!(s.rung & (1u << i))) {
                s.rung |= 1u << i;
                s.reward += 11.0f;
            }
            return true;
        }
        return false;
    }

    void shiftEnemy(State& s, int index, int impulse) const {
        Enemy& e = s.e[index];
        if (e.hp > 0 && e.kind != Warden && e.kind != Conductor &&
            !e.immune && open(s, e.pos + impulse)) {
            e.pos += impulse;
        }
    }

    int attackOrMove(State& s, int who, int d) const {
        Player& p = s.p[who];
        if (d == Wait || p.hp <= 0 || p.frozen) return p.pos;
        const int here = p.pos, step = direction[d], next = here + step;
        if (p.grabbed) {
            for (int i = 0; i < r.n; ++i) if (r.info[i].id == p.grabbed && s.e[i].hp > 0) {
                if (s.e[i].pos == next || s.e[i].pos == here) {
                    const int damage = p.weapon == Blade ? 2 : 1;
                    hit(s, i, here, step, damage);
                    if (s.e[i].hp <= 0) p.grabbed = 0;
                    return here;
                }
            }
            p.grabbed = 0;
            return here;
        }
        if (r.duet && who == 1 && next == r.lute) return here;
        if (r.ringer && r.map[next] == 'B' && !pass(s,next)) {
            ring(s, next);
            return here;
        }
        if (p.weapon == Lute) {
            return r.pass(next) && enemyAt(s, next) < 0 ? next : here;
        }
        const auto offsets = shape(p.weapon, d);
        bool attacked = false;
        for (const int off : offsets) {
            if (!off) continue;
            if (off == 2*step && !pass(s,next)) continue;
            const int i = enemyAt(s, here + off);
            if (i < 0 || s.e[i].kind == Bell || s.e[i].kind == Coffin) continue;
            const Kind k = s.e[i].kind;
            const int base = p.weapon == Blade ? 2 : p.weapon == Fists ? 0 : 1;
            const int damage = p.weapon == Rapier && off == 2*step ? base * 2 : base;
            const int source = here;
            const int oldHp = s.e[i].hp;
            hit(s, i, source, step, damage);
            if (p.weapon == Flail && k != Knight) shiftEnemy(s, i, step);
            attacked = true;
            if (p.weapon == Rapier && off == 2*step && pass(s,next) && enemyAt(s, next) < 0) {
                return next;
            }
            if (p.weapon == Cat && off != step && s.e[i].hp < oldHp &&
                pass(s,next) && enemyAt(s, next) < 0) return next;
            if (p.weapon != Longsword && p.weapon != Flail && p.weapon != Broadsword) break;
        }
        return !attacked && pass(s,next) && enemyAt(s, next) < 0 ? next : here;
    }

    void ray(State& s, int from, int step, int damage, bool throwWeapon, bool spear) const {
        int land = from;
        for (int q = from + step; q > 0 && q < cells; q += step) {
            if (!pass(s,q) && r.map[q] != 'G') break;
            const int target = enemyAt(s, q);
            if (target >= 0) {
                if (throwWeapon || s.e[target].kind != Warden) hit(s, target, from, step, damage, !throwWeapon);
                if (spear) {
                    if (r.map[q] != 'G') land = q;
                    break;
                }
            }
            if (r.map[q] == 'G') break;
            land = q;
        }
        if (throwWeapon && (!spear || land != from)) {
            s.groundWeapon = s.p[0].weapon;
            s.p[0].weapon = Fists;
            s.ground = land;
            s.leaveGround = land == from;
        }
    }

    void useItem(State& s, int idx) const {
        Player& p = s.p[0];
        if (p.frozen || p.grabbed || p.count[idx] == 0) return;
        const Item item = p.items[idx];
        const int pos = p.pos;
        if (item == Food) {
            const int heal = std::min(int(p.healing[idx]), static_cast<int>(p.maxHp - p.hp));
            if (heal <= 0) return;
            p.hp += heal;
            const float desire = (r.ringer && r.relay) ? params.bellFood : 1.f;
            s.reward += params.spendFood * desire * heal * 2.35f - 2.2f;
            if (r.ringer && r.relay && r.phase == 1 && p.hp >= p.maxHp - 1 &&
                s.p[0].count[1-idx] == 0) s.reward -= 2.6f;
        } else if (item == Fireball) {
            ray(s, pos, -1, 8, false, false);
            ray(s, pos, 1, 8, false, false);
            s.reward -= 7.f;
        } else if (item == Fear) {
            for (int i = 0; i < r.n; ++i) if (i != r.boss) s.e[i].fear = 14;
            s.reward -= 8.f;
        } else if (item == Stars && p.lastMove < Wait) {
            ray(s, pos, direction[p.lastMove], 3, false, true);
            s.reward -= 1.0f;
        } else return;
        --p.count[idx];
    }

    void pickup(State& s, int previous) const {
        Player& lead = s.p[0];
        if (lead.pos != previous && r.lute && lead.pos == r.lute) {
            lead.weapon = Lute;
            s.gotLute = true;
        }
        if (s.ground && lead.pos != s.ground) s.leaveGround = false;
        if (s.ground && !s.leaveGround && lead.pos == s.ground && lead.weapon == Fists) {
            lead.weapon = s.groundWeapon;
            s.ground = 0;
        }
    }

    int nearestPlayer(const State& s, int q) const {
        if (r.nplayers == 1 || s.p[1].hp <= 0) return 0;
        return s.p[0].hp <= 0 || distance(q, s.p[1].pos) < distance(q, s.p[0].pos) ? 1 : 0;
    }

    bool chase(State& s, int i, int target, bool retreat = false, bool diagonal = false) const {
        Enemy& e = s.e[i];
        const auto canGo = [&](int q) {
            if (e.kind != Specter || !params.phasedSpecter) return open(s,q);
            return q > 0 && q < cells && r.map[q] && r.map[q] != '#' &&
                enemyAt(s,q) < 0 && s.p[0].pos != q && s.p[1].pos != q;
        };
        const int dx = col(target) - col(e.pos), dy = row(target) - row(e.pos);
        const int mult = retreat ? -1 : 1;
        int xStep = mult * sign(dx), yStep = mult * sign(dy) * stride;
        if (diagonal && xStep && yStep && canGo(e.pos + xStep + yStep)) {
            e.pos += xStep + yStep;
            return true;
        }
        if (std::abs(dy) > std::abs(dx)) std::swap(xStep, yStep);
        for (const int step : {xStep, yStep}) {
            if (step && canGo(e.pos + step)) {
                e.pos += step;
                if (e.kind == Knight || e.kind == Armored) e.facing = step;
                return true;
            }
        }
        if (retreat) {
            for (const int step : direction) if (step && canGo(e.pos + step) &&
                   distance(e.pos + step, target) > distance(e.pos, target)) {
                e.pos += step;
                return true;
            }
        }
        return false;
    }

    void chargeWarden(State& s, int i, bool full) const {
        Enemy& boss = s.e[i];
        const int strideOfCharge = s.bossCharge;
        for (int q = boss.pos + strideOfCharge; q > 0 && q < cells; q += strideOfCharge) {
            if (q == r.gong && r.gong) {
                boss.pos = q;
                s.bossWait = -4;
                s.reward += 6.f;
                break;
            }
            if (q == s.p[0].pos) {
                const int previousHp = s.p[0].hp;
                hurt(s, 0, full ? 8 : 4);
                if (full && s.p[0].hp < previousHp && pass(s,q+strideOfCharge) &&
                    enemyAt(s,q+strideOfCharge) < 0) s.p[0].pos += strideOfCharge;
                break;
            }
            if (r.map[q] == 'B' && !pass(s,q)) {
                const uint8_t before = s.rung;
                ring(s, q);
                if (s.rung != before) s.reward += params.breaking;
                s.broken |= r.bellBit[q];
                const int index = enemyAt(s,q);
                if (index >= 0 && s.e[index].kind == Bell) s.e[index].hp = 0;
                break;
            }
            const int target = enemyAt(s, q);
            if (target >= 0) {
                if (!s.e[target].immune) hit(s, target, boss.pos, strideOfCharge, 4, true);
                break;
            }
            if (!pass(s,q)) break;
            boss.pos = q;
            if (!full) return;
        }
        s.bossCharge = 0;
        if (s.bossWait >= 0 && !full) s.bossWait = 0;
    }

    void moveWarden(State& s, int i) const {
        Enemy& boss = s.e[i];
        if (s.hitBoss || boss.hp <= 0) return;
        if (s.bossWait < 0) {
            ++s.bossWait;
            return;
        }
        if (s.bossCharge) {
            chargeWarden(s, i, r.phase >= 2 || r.info[i].signal == GongCharge);
            return;
        }
        if (s.bossWait > 0) {
            --s.bossWait;
            return;
        }
        if (s.mallet) {
            ring(s, s.mallet);
            s.mallet = 0;
            return;
        }
        const int who = s.p[0].pos;
        const int charge = lineDir(boss.pos, who);
        if (r.phase >= 2) {
            bool visible = charge && distance(boss.pos, who) <= 6;
            if (visible && params.chargeLine) {
                for (int q = boss.pos+charge; q != who; q += charge) {
                    if (!open(s,q)) {
                        visible = false;
                        break;
                    }
                }
            }
            if (visible) {
                s.bossCharge = charge;
            } else if (!charge && squareDistance(boss.pos, who) == 1) {
                hurt(s, 0, 4);
            } else if (!params.cardinalWarden) {
                chase(s, i, who, false, true);
            } else if (!chase(s,i,who)) {
                const int dx = sign(col(who)-col(boss.pos));
                const int dy = sign(row(who)-row(boss.pos))*stride;
                if (dx && dy && open(s,boss.pos+dx+dy)) {
                    boss.pos += dx+dy;
                } else if (charge) {
                    const int side = std::abs(charge) == 1 ? stride : 1;
                    for (const int step : {charge-side,charge+side,-side,side}) {
                        if (open(s,boss.pos+step)) {
                            boss.pos += step;
                            break;
                        }
                    }
                }
            }
            return;
        }
        if (charge && distance(boss.pos,who) >= 2 && distance(boss.pos,who) <= 6) {
            bool visible = true;
            if (params.chargeLine) for (int q = boss.pos+charge; q != who; q += charge) {
                if (!open(s,q)) {
                    visible = false;
                    break;
                }
            }
            if (visible) {
                s.bossCharge = charge;
                chargeWarden(s, i, false);
                return;
            }
        }
        if ((s.step & 1) != 1) return;
        if (s.rung == 15) {
            chase(s, i, who, false, true);
        } else {
            int target = r.targetBell >= 0 && r.targetBell < 4 ? r.targetBell : 0;
            for (int k = 0; k < 4 && (s.rung & (1 << target)); ++k) target = (target + 1) % 4;
            const int bell = r.bells[target];
            if (params.northBell && pass(s,bell-stride)) {
                const int spot = bell - stride;
                if (boss.pos != spot) chase(s,i,spot,false,true);
                if (boss.pos == spot) s.mallet = bell;
            } else if (distance(boss.pos, bell) == 1) {
                ring(s,bell);
            } else {
                chase(s,i,bell,false,true);
            }
        }
    }

    void moveConductor(State& s, int i) const {
        if (!r.sealed || s.e[i].hp <= 0) return;
        const auto& sig = r.info[i];
        if ((sig.signal == Reverse && s.step == sig.due) || s.step == r.fieldReverse ||
            s.step == r.reverseAt) s.p[1].inverted = 7;
        if (sig.signal == CrossAim && s.step == sig.due) {
            s.plannedFire[0] = s.p[sig.target].pos;
            s.plannedFireTurn = s.step + 2;
        } else if (r.phase == 2 && r.dynamicCrossAt && s.step == r.dynamicCrossAt) {
            s.plannedFire = {s.p[0].pos,s.p[1].pos};
            s.plannedFireTurn = s.step + 2;
        }
        if (sig.signal == Dissonance) {
            if (s.step == sig.leadDue) {
                if (sig.leadCenter && squareDistance(s.p[0].pos, sig.leadCenter) <= 1) hurt(s, 0, 4);
                auto& p = s.p[1];
                if (p.armor < 4 && sig.wind) for (int k = 0; k < 2; ++k) {
                    if (open(s, p.pos + sig.wind)) p.pos += sig.wind;
                }
            }
            if (s.step == sig.partnerDue && sig.partnerCenter &&
                squareDistance(s.p[1].pos, sig.partnerCenter) > 1) hurt(s, 1, 4);
        }
        if (s.step == sig.due && sig.signal == Ice) {
            for (int p = 0; p < 2; ++p) {
                if (sig.center && distance(sig.center, s.p[p].pos) <= sig.radius) s.p[p].frozen = 5;
            }
        } else if (s.step == sig.due && sig.signal == Purple) {
            for (int p = 0; p < 2; ++p) {
                const int q = s.p[p].pos;
                if (sig.radius && sig.center && squareDistance(sig.center, q) <= sig.radius) {
                    hurt(s, p, 5);
                }
            }
        } else if (r.phase == 2 && !s.hitBoss) {
            Enemy& boss = s.e[i];
            const int who = nearestPlayer(s, boss.pos);
            const int target = s.p[who].pos;
            if (!params.conductorMotion) {
                if (sig.signal == None) {
                    if (squareDistance(boss.pos,target) == 1) hurt(s,who,3);
                    else if ((s.step & 1) == boss.parity) {
                        chase(s,i,target,distance(boss.pos,target)<=5,true);
                    }
                }
                return;
            }
            if ((sig.signal != None && s.step <= std::max(sig.due,sig.partnerDue)) ||
                s.step < boss.ready) return;
            const int currentRange = distance(boss.pos,target);
            if (currentRange == 1) {
                hurt(s,who,3);
                boss.ready = s.step + 2;
                return;
            }
            const bool away = currentRange <= 4;
            int best = away ? -1 : far, chosen = boss.pos;
            constexpr std::array<int,8> offsets{-stride-1,-stride,-stride+1,-1,1,stride-1,stride,stride+1};
            for (const int d : offsets) if (open(s,boss.pos+d)) {
                const int q = boss.pos+d;
                const int nearest = std::min(distance(q,s.p[0].pos),distance(q,s.p[1].pos));
                if ((away && nearest > best) || (!away && nearest < best)) {
                    chosen = q;
                    best = nearest;
                }
            }
            boss.pos = chosen;
            boss.ready = s.step + 2;
        }
    }

    bool specialCell(const State& s, const Enemy& e, int q, int ability, int aim) const {
        if (!aim || !q) return false;
        const int dx = col(q) - col(e.pos), dy = row(q) - row(e.pos);
        const bool horizontal = aim == 1 || aim == -1;
        const int forward = (horizontal ? dx : dy) * sign(aim);
        const int side = std::abs(horizontal ? dy : dx);
        if (forward <= 0) return false;
        if (ability == 2) return forward <= 3 && side < forward;
        if (side != 0 || (ability == 1 && forward > 3)) return false;
        if (ability == 1) return true;
        for (int u = e.pos + aim; u != q; u += aim) {
            if (!pass(s,u)) return false;
        }
        return pass(s,q);
    }

    void resolveSpecial(State& s, int i) const {
        Enemy& e = s.e[i];
        const auto& info = r.info[i];
        const auto marked = [&](int q) {
            if (s.step == info.due && (info.signal == Smash || info.signal == Breath)) {
                return std::find(info.marked.begin(), info.marked.end(), q) != info.marked.end();
            }
            return specialCell(s,e,q,e.ability,e.abilityDir);
        };
        const int raw = e.ability == 1 ? 5 : 5;
        for (int who = 0; who < r.nplayers; ++who) {
            if (!marked(s.p[who].pos)) continue;
            if (e.ability == 2) {
                s.p[who].frozen = 5;
            } else {
                hurt(s,who,raw);
            }
        }
        for (int j = 0; j < r.n; ++j) {
            auto& other = s.e[j];
            if (i == j || other.hp <= 0 || other.immune || j == r.boss || !marked(other.pos)) continue;
            if (e.ability == 2) other.freeze = 4;
            else {
                const float before = s.reward;
                hit(s,j,e.pos,e.abilityDir,e.ability == 1 ? 4 : 3,true);
                s.reward = before + .6f*(s.reward-before);
            }
        }
        if (r.ringer && e.ability == 1) {
            for (int q : r.bells) if (marked(q)) ring(s,q);
        }
        if (e.ability == 1) e.ready = s.step + 2;
        else e.skillReady = s.step + 5;
        e.ability = 0;
    }

    void moveEnemy(State& s, int i) const {
        Enemy& e = s.e[i];
        if (e.hp <= 0) return;
        if (e.kind == Warden) {
            moveWarden(s, i);
            return;
        }
        if (e.kind == Conductor) {
            moveConductor(s, i);
            return;
        }
        if (e.immune || e.kind == Bell || e.kind == Coffin) return;
        if (e.freeze) {
            --e.freeze;
            return;
        }
        if (e.stun) {
            --e.stun;
            return;
        }
        if (e.away) {
            if (open(s, e.pos + e.away)) e.pos += e.away;
            return;
        }
        const int who = nearestPlayer(s, e.pos);
        const int target = s.p[who].pos;
        const int md = distance(target, e.pos);
        if (e.fear) {
            if (params.fastFear || e.kind == Knight || (s.step & 1) == e.parity) chase(s, i, target, true);
            --e.fear;
            return;
        }
        const auto& info = r.info[i];
        if (params.forecastGrab && e.kind == Monkey) {
            for (const auto& player : s.p) if (player.grabbed == info.id) {
                e.pos = player.pos;
                return;
            }
            if (md == 1 && !s.p[who].grabbed) {
                s.p[who].grabbed = info.id;
                e.pos = s.p[who].pos;
                e.hp = std::max<int>(e.hp,2*info.maxHp+2);
                s.uncertainty += 0.6f;
                return;
            }
        }
        if (e.ability && s.step <= e.windup) {
            if (s.step == e.windup) resolveSpecial(s,i);
            return;
        }
        if (params.smartSpecials && e.kind == Ogre) {
            if (s.step < e.ready) return;
            const int aim = lineDir(e.pos,target);
            if (aim && md <= 3) {
                e.ability = 1;
                e.abilityDir = aim;
                e.windup = s.step + 1;
            } else {
                chase(s,i,target);
                e.ready = s.step + 3;
            }
            return;
        }
        if (params.smartSpecials && e.kind == Dragon && info.species && row(target) == row(e.pos) &&
            md > 0 && md <= 3 && s.step >= e.skillReady) {
            e.ability = info.species + 1;
            e.abilityDir = lineDir(e.pos,target);
            e.windup = s.step + 1;
            if (md != 1 || (s.step & 1) != e.parity) return;
        }
        if (e.kind == Minotaur) {
            if (!e.charge && md <= 6) e.charge = lineDir(e.pos, target);
            if (e.charge) {
                const int q = e.pos + e.charge;
                if (q == s.p[0].pos || (r.nplayers == 2 && q == s.p[1].pos)) {
                    hurt(s, q == s.p[0].pos ? 0 : 1, e.raw);
                } else if (open(s, q)) {
                    e.pos = q;
                    return;
                }
                if (r.ringer && r.map[q] == 'B') ring(s, q);
                e.charge = 0;
                e.stun = 2;
                return;
            }
            chase(s, i, target);
            return;
        }
        if (e.kind != Knight && e.kind != Monkey && !e.drift && (s.step & 1) != e.parity) return;
        const bool diagonal = e.kind == Hound || e.kind == Specter;
        if (md == 1 || (md == 0 && e.kind == Monkey) ||
            (diagonal && squareDistance(e.pos, target) == 1)) {
            if (e.kind == Armored || e.kind == Knight) e.facing = lineDir(e.pos, target);
            hurt(s, who, e.raw);
        } else if (e.kind == Mage && md == 2 && lineDir(e.pos, target)) {
            const int step = lineDir(target, e.pos);
            const int q = target + step;
            if (open(s, q) && s.p[who].armor < 4) s.p[who].pos = q;
        } else {
            chase(s, i, target, false, diagonal);
        }
    }

    // Active fire and announced fire are evaluated at the projected beat.
    bool burning(const State& s, int q) const {
        if (!r.duet) return false;
        const int duration = r.phase == 1 ? 5 : 7;
        if (r.fireEnd[q] >= s.step ||
            (r.strikeAt[q] > 0 && r.strikeAt[q] <= s.step && r.strikeAt[q] + duration >= s.step)) return true;
        if (s.plannedFireTurn && s.plannedFireTurn <= s.step && s.plannedFireTurn + duration >= s.step) {
            for (int center : s.plannedFire) if (center && distance(q, center) <= 1) return true;
        }
        return false;
    }

    void step(State& s, int act) const {
        const std::array<int, 2> old{s.p[0].pos, s.p[1].pos};
        if (act < Wait) {
            std::array<int, 2> next = old;
            for (int p = 0; p < r.nplayers; ++p) {
                const int d = s.p[p].inverted ? opp(act) : act;
                next[p] = attackOrMove(s, p, d);
            }
            if (r.nplayers == 2) {
                if (next[0] == next[1] && next[0] != old[0] && next[1] != old[1]) {
                    next[1] = old[1];
                }
                if (next[0] == old[1] && next[1] == old[0]) next = old;
                if (next[0] == old[1] && next[1] == old[1]) next[0] = old[0];
                if (next[1] == old[0] && next[0] == old[0]) next[1] = old[1];
            }
            for (int p = 0; p < r.nplayers; ++p) {
                s.p[p].pos = next[p];
                if (next[p] != old[p]) s.p[p].lastMove = s.p[p].inverted ? opp(act) : act;
            }
            if (s.p[0].weapon == Lute && next[0] != old[0]) {
                for (int i = 0; i < r.n; ++i) if (s.e[i].hp > 0 &&
                    (distance(old[0], s.e[i].pos) == 1 || distance(next[0], s.e[i].pos) == 1)) {
                    hit(s, i, old[0], next[0] - old[0], 1, true, true);
                }
            }
            pickup(s, old[0]);
        } else if (act >= ThrowUp && act <= ThrowLeft) {
            const Weapon w = s.p[0].weapon;
            if (!s.p[0].frozen && !s.p[0].grabbed && (w == Basic || w == Blade || w == Spear)) {
                ray(s, old[0], direction[act - ThrowUp], w == Blade ? 2 : 1, true, w == Spear);
            }
        } else if (act == Item1 || act == Item2) {
            useItem(s, act - Item1);
        } else if (act == Bomb && s.p[0].bombs && !s.bombPos) {
            --s.p[0].bombs;
            s.bombPos = old[0];
            s.bombTurn = s.step + 3;
            s.reward -= params.bombReward;
        }

        if (r.duet && !s.gotButton) {
            const bool entry = r.entrance && !r.sealed;
            if ((entry && row(s.p[0].pos) < 11 && row(s.p[1].pos) < 11) ||
                (!entry && r.hasGoalPair && paired(s.p[0].pos, s.p[1].pos))) {
                s.gotButton = true;
                s.reward += 12.f;
            }
        }

        if (s.bombPos && s.step >= s.bombTurn) {
            for (int who = 0; who < r.nplayers; ++who) {
                if (squareDistance(s.p[who].pos, s.bombPos) <= 1) hurt(s, who, 4);
            }
            for (int j = 0; j < 4; ++j) if (r.ringer && squareDistance(r.bells[j], s.bombPos) <= 1) {
                ring(s, r.bells[j]);
            }
            for (int i = 0; i < r.n; ++i) if (s.e[i].hp > 0 &&
                squareDistance(s.e[i].pos, s.bombPos) <= 1 && i != r.boss) {
                hit(s, i, s.bombPos, lineDir(s.bombPos, s.e[i].pos), 4, true);
            }
            s.bombPos = 0;
        }
        for (int i = 0; i < r.n; ++i) moveEnemy(s, i);
        if (params.fireMobs && r.duet) {
            for (int i = 0; i < r.n; ++i) {
                auto& e = s.e[i];
                if (i != r.boss && e.hp > 0 && !e.immune && burning(s, e.pos)) {
                    const float before = s.reward;
                    hit(s, i, e.pos, -e.facing, 1, true);
                    s.reward = before + .22f * (s.reward - before);
                }
            }
        }
        for (int who = 0; who < r.nplayers; ++who) {
            Player& p = s.p[who];
            const int q = p.pos;
            if (burning(s, q)) {
                hurt(s, who, 1);
                s.uncertainty += params.fireAvoid;
            }
            if (r.stageBomb && s.step == r.stageBombTurn && squareDistance(q, r.stageBomb) <= 1) {
                hurt(s, who, 5);
            }
            if (s.hitFire && distance(q, s.hitFire) <= 1 && s.e[r.boss].hp > 0) {
                s.uncertainty += 0.15f;
            }
            if (p.invuln) --p.invuln;
            if (p.frozen) --p.frozen;
            if (p.inverted) --p.inverted;
        }
        s.uncertainty += localRisk(s, true);
        if (r.ringer && params.trapCost > 0.f) s.uncertainty += trapRisk(s) * 0.35f;
        if (s.p[0].pos == old[0] && (r.nplayers == 1 || s.p[1].pos == old[1])) {
            s.uncertainty += 0.10f;
        }
        if (s.p[0].pos != old[0]) s.uncertainty += 0.32f * r.leadHeat[s.p[0].pos];
        if (r.duet && s.p[1].pos != old[1]) s.uncertainty += 0.32f * r.partnerHeat[s.p[1].pos];
        ++s.step;
    }

    float localRisk(const State& s, bool path) const {
        float risk = 0.f;
        const float caution = r.ringer ? params.ringerCaution : params.duetCaution;
        const float escape = r.ringer ? params.ringerEscape : params.duetEscape;
        for (int p = 0; p < r.nplayers; ++p) {
            const auto& player = s.p[p];
            if (player.hp <= 0) continue;
            const int here = player.pos;
            int enemiesClose = 0, nearest = far;
            float threat = 0.f;
            for (int i = 0; i < r.n; ++i) {
                const Enemy& e = s.e[i];
                if (e.hp <= 0 || e.immune || e.away || e.fear || e.stun) continue;
                if (i == r.boss && (s.bossWait < 0 || s.hitBoss || (r.duet && r.phase == 1))) continue;
                const bool diag = e.kind == Hound || e.kind == Specter || i == r.boss;
                const int dist = diag ? squareDistance(here,e.pos) : distance(here,e.pos);
                nearest = std::min(nearest,dist);
                if (dist <= 4) ++enemiesClose;
                const float weight = dist == 1 ? 1.f : dist == 2 ? .38f : dist == 3 ? .11f : 0.f;
                const int raw = i == r.boss ? (r.ringer ? 6 : 4) : e.raw;
                threat += weight * (.62f + .19f * std::max(1, raw - player.armor));
            }
            if (r.ringer && r.boss >= 0 && r.phase >= 2 && !s.hitBoss &&
                s.bossWait >= 0 && squareDistance(here,s.e[r.boss].pos) <= 2) {
                threat += .75f;
            }
            if (nearest > 5 && !r.duet) continue;
            int exits = 0;
            for (int d : direction) {
                if (!d || !open(s, here + d) || burning(s, here + d)) continue;
                ++exits;
            }
            const float roomy = exits <= 1 ? 2.2f : exits == 2 ? .55f : 0.f;
            const float fragility = 1.f + .5f * (player.maxHp - player.hp) / player.maxHp;
            const float crowdFactor = std::min(3, enemiesClose) * .5f;
            risk += fragility * ((path ? .22f : .72f) * caution * threat +
                (path ? .19f : .92f) * escape * roomy * crowdFactor);
        }
        return risk;
    }

    float trapRisk(const State& s) const {
        const auto& p = s.p[0];
        if (r.phase < 2 || r.boss < 0 || s.bossWait < 0 || s.hitBoss || p.hp <= 0) return 0.f;
        const int b = s.e[r.boss].pos;
        const int dd = s.bossCharge ? s.bossCharge : lineDir(b,p.pos);
        if (!dd || lineDir(b,p.pos) != dd) return 0.f;
        if (!s.bossCharge && distance(b,p.pos) > 5) return 0.f;
        const int side = std::abs(dd) == 1 ? stride : 1;
        int clear = 0;
        for (const int q : {p.pos-side,p.pos+side}) if (open(s,q)) ++clear;
        if (clear == 2) return 0.f;
        for (int q = b + dd; q != p.pos; q += dd) {
            if (!pass(s,q) || enemyAt(s,q) >= 0) return 0.f;
        }
        return (clear == 0 ? 1.5f : .32f) * params.trapCost;
    }

    float value(const State& s) const {
        const float ratio = r.turn / static_cast<float>(r.maxTurns);
        const float progress = (r.ringer ? params.ringerProgress : params.duetProgress) *
            (1.f + (r.duet ? params.duelTempo : params.urgency) *
             std::clamp((ratio - .55f) * 3.f, 0.f, 1.f));
        float val = s.reward - s.loss - s.uncertainty + progress * taskValue(s) - localRisk(s, false);
        float crowd = 0;
        for (int who = 0; who < r.nplayers; ++who) {
            const Player& p = s.p[who];
            if (p.hp <= 0) val -= 1000.f;
            int near = far, neighbors = 0;
            for (int i = 0; i < r.n; ++i) {
                const auto& e = s.e[i];
                if (e.hp <= 0 || e.immune || e.away || e.fear || i == r.boss) continue;
                const int d = e.kind == Hound || e.kind == Specter
                    ? squareDistance(p.pos, e.pos) : distance(p.pos, e.pos);
                near = std::min(near, d);
                if (d <= 4) crowd += (5 - d) * (r.ringer ? 0.105f : 0.12f);
                if (d <= 1) ++neighbors;
            }
            if (neighbors >= 2) val -= neighbors * 0.45f;
            if (near <= 1 && p.weapon == Fists) val -= 1.8f;
            if (p.frozen && near <= 4) val -= p.frozen * params.freezeValue * (near <= 2 ? 1.f : .42f);
        }
        val -= crowd;
        if (r.duet && params.pendingHazard > 0.f) {
            const int when = r.crossTurn ? r.crossTurn : s.plannedFireTurn;
            if (when && when >= s.step && when - s.step <= 2) {
                for (int who = 0; who < 2; ++who) {
                    const int q = s.p[who].pos;
                    const auto& p = s.p[who];
                    int blocked = 0;
                    for (int off : direction) if (off && !open(s,q+off)) ++blocked;
                    for (int index = 0; index < 2; ++index) {
                        const int center = r.crossTurn ? r.crossCenters[index] : s.plannedFire[index];
                        if (center && distance(q,center) <= 1) {
                            val -= params.pendingHazard * (1.f + .38f*blocked + .25f*p.frozen);
                        }
                    }
                }
            }
        }
        if (r.ringer && params.trapCost > 0.f) val -= trapRisk(s);
        if (r.ringer && r.phase >= 2 && s.bossWait >= 0 && !s.hitBoss) {
            const int d = squareDistance(s.p[0].pos, s.e[r.boss].pos);
            if (d <= 1) val -= 1.9f;
        }
        if (r.ringer) {
            const int a = s.p[0].pos;
            const int wall = std::min({col(a)-r.left,r.right-col(a),row(a)-r.top,r.bottom-row(a)});
            int options = 0;
            for (const int d : direction) if (d && open(s, a + d)) ++options;
            const float danger = std::min(2.2f, crowd * .6f);
            val += std::min(2, wall) * 0.22f * danger;
            if (wall < 0 && (s.bossWait >= 0 || s.hitBoss)) val -= 3.5f + danger;
            if (options < 2) val -= (2 - options) * (0.5f + danger);
        }
        if (s.ground && s.p[0].weapon == Fists && (!s.hitBoss || (r.ringer && s.e[r.boss].hp > 0))) {
            const int a = s.p[0].pos;
            const int d = s.ground == start.ground && start.p[0].weapon == Fists
                ? std::min<int>(pickupDist[a],distance(s.ground,a)+8) : distance(s.ground,a);
            const bool fresh = start.p[0].weapon != Fists;
            const float base = s.hitBoss ? params.throwDebt : 5.4f;
            val -= base + std::max(0,d-1)*params.preserveWeapon;
            if (fresh && r.ringer && !s.hitBoss) {
                const int g = enemyAt(s,s.ground);
                if (g >= 0) {
                    const auto& e = s.e[g];
                    const bool cornered = e.immune || (e.away && !open(s,e.pos+e.away));
                    if (cornered) val -= params.landingTrap;
                }
            }
        }
        if (r.ringer && r.relay && s.hitBoss && s.e[r.boss].hp <= 0) {
            int reserves = 0;
            for (int idx = 0; idx < 2; ++idx) {
                if (s.p[0].items[idx] == Food && s.p[0].count[idx]) reserves += s.p[0].healing[idx];
            }
            val += params.afterFood*(reserves+s.p[0].hp);
        }
        return val;
    }

    uint64_t hash(const State& s) const {
        uint64_t val = s.rung + 17 * s.kills + 1567*s.broken + (s.gotButton ? 113 : 0) +
            (s.hitBoss ? 311 : 0) + 563 * s.ground + 871 * s.bombPos;
        const auto mix = [&](uint64_t x) { val = (val ^ x) * 0x100000001b3ull; };
        for (int p = 0; p < r.nplayers; ++p) {
            const Player& a = s.p[p];
            mix(a.pos + 1024 * (a.hp + 24) + (a.weapon << 17) + (a.inverted << 21) +
                (a.invuln << 25) + (a.count[0] << 26) + (a.count[1] << 29));
            mix(a.frozen + 8 * a.grabbed + 1ull * a.lastMove * 4096 + 32768 * a.bombs);
        }
        for (int i = 0; i < r.n; ++i) {
            const auto& e = s.e[i];
            if (e.hp > 0) {
                mix(e.pos + 1024 * e.hp + 16384 * (e.charge + 32) + 0x400000 * (e.away + 32) +
                    0x20000000ull * i + (uint64_t(e.facing + 32) << 35) +
                    (uint64_t(e.kind) << 42) + (uint64_t(e.stun + 4*e.freeze) << 48) +
                    (uint64_t(e.ability + 4*e.fear) << 54));
            }
        }
        mix(s.bossCharge + 32 + 128 * (s.bossWait + 16) + 4096 * s.plannedFire[0]);
        mix(s.plannedFire[1] + 1024*s.mallet);
        return val;
    }

    bool canAct(const State& s, int action) const {
        if (action <= Wait) return true;
        const Player& p = s.p[0];
        if (p.hp <= 0 || p.frozen || p.grabbed) return false;
        if (action <= ThrowLeft) {
            if (p.weapon != Blade && p.weapon != Basic && p.weapon != Spear) return false;
            if (r.ringer && r.gong && s.bossWait < 0 &&
                lineDir(p.pos, s.e[r.boss].pos) == direction[action - ThrowUp]) return true;
            int count = 0, last = p.pos, target = -1;
            const int d = direction[action - ThrowUp];
            for (int q = p.pos + d; q > 0 && q < cells && pass(s,q); q += d) {
                const int i = enemyAt(s, q);
                last = q;
                if (i >= 0 && !s.e[i].immune) {
                    target = i;
                    ++count;
                }
            }
            const int reach = r.duet ? params.duelThrowWalk : params.maxThrowWalk;
            if (distance(last,p.pos) > reach) return false;
            if (target >= 0 && s.e[target].pos == last && s.e[target].hp > (p.weapon == Blade ? 2 : 1) &&
                !r.pass(last+d) && (s.e[target].kind == Armored || s.e[target].kind == Knight ||
                s.e[target].kind == Skeleton)) return false;
            return count >= 2;
        }
        if (action == Bomb) {
            if (!p.bombs || s.bombPos || (r.duet && (!params.useDuetBombs || r.phase == 1))) return false;
            int count = 0;
            for (int i = 0; i < r.n; ++i) if (!s.e[i].immune && s.e[i].hp > 0 &&
                distance(p.pos, s.e[i].pos) <= 5) ++count;
            for (int i = 0; i < 4; ++i) {
                if (!(s.rung & (1 << i)) && squareDistance(p.pos, r.bells[i]) <= 1) count += 3;
            }
            return count >= (r.duet ? 5 : 4);
        }
        const int idx = action - Item1;
        return p.count[idx] && (p.items[idx] != Food || p.maxHp - p.hp >= p.healing[idx] - 1 ||
                               p.hp <= (r.ringer && start.bossCharge ? 5 : 3));
    }

    // Retain safe follow-up moves when a charge, a crowd, or a field attack
    // is likely to restrict movement on the next beat.
    float considerReplies(const State& before) const {
        if (params.shortSafety <= 0.f || before.hitBoss || (r.duet && !r.sealed)) return 0.f;
        if (before.p[0].hp <= 0 || (r.nplayers == 2 && before.p[1].hp <= 0)) return 0.f;
        int threat = 0;
        for (int i = 0; i < r.n; ++i) {
            const auto& enemy = before.e[i];
            if (enemy.hp <= 0 || enemy.away || enemy.fear || enemy.stun) continue;
            if (enemy.immune && (i != r.boss || r.phase == 1)) continue;
            for (int q = 0; q < r.nplayers; ++q) if (distance(enemy.pos,before.p[q].pos) <= 3) ++threat;
        }
        if (!threat && !before.bossCharge && !r.crossTurn && !r.stageBomb) return 0.f;
        int best = 40, options = 0;
        std::array<int,8> visited{};
        for (int direction = 0; direction <= Wait; ++direction) {
            auto after = before;
            step(after,direction);
            int damage = 0;
            for (int p = 0; p < r.nplayers; ++p) {
                damage += std::max(0, before.p[p].hp-after.p[p].hp);
                if (after.p[p].hp <= 0) damage += 20;
            }
            if (after.hitBoss || after.gotButton) damage = std::max(0, damage-1);
            best = std::min(best,damage);
            if (damage == 0) {
                const int key = after.p[0].pos + after.p[1].pos*cells;
                if (std::find(visited.begin(),visited.begin()+options,key) == visited.begin()+options) {
                    visited[options++] = key;
                }
            }
        }
        const float urgent = before.bossCharge && r.ringer ? params.chargeEscape : 1.f;
        return urgent * params.shortSafety * (std::min(7,best) * .75f +
            .65f * std::max(0, 2-options));
    }

    struct Node {
        State state;
        float score;
        float path;
        uint64_t key;
        int first;
    };

    // Search short action sequences from the current public state and replan
    // after each actual reply from the judge.
    int choose() const {
        int width = r.ringer ? params.ringerWidth : params.duetWidth;
        int depth = r.ringer ? params.ringerDepth : params.duetDepth;
        std::array<bool, 12> rootChoice{};
        int leastDamage = 200;
        std::array<int, 12> rootDamage{};
        std::array<float, 12> rootSafety{};
        rootDamage.fill(200);
        for (int a = 0; a <= Bomb; ++a) if (canAct(start, a)) {
            auto trial = start;
            step(trial, a);
            int hpLoss = 0;
            for (int p = 0; p < r.nplayers; ++p) {
                hpLoss += std::max(0, start.p[p].hp - trial.p[p].hp);
                if (trial.p[p].hp <= 0) hpLoss += 100;
                if (trial.p[p].frozen > start.p[p].frozen) hpLoss += 1;
            }
            if (r.boss >= 0 && trial.e[r.boss].hp <= 0 &&
                trial.p[0].hp > 0 && (r.nplayers == 1 || trial.p[1].hp > 0)) return a;
            rootSafety[a] = considerReplies(trial);
            rootDamage[a] = hpLoss;
            leastDamage = std::min(leastDamage, hpLoss);
        }
        const int tolerance = r.ringer ? (start.bossCharge && params.retreatCharge ? 1 : params.ringerRoot) : params.duetRoot;
        for (int a = 0; a <= Bomb; ++a) rootChoice[a] = rootDamage[a] <= leastDamage + tolerance;
        if (r.duet && !r.sealed) { width = 16; depth = 5; }
        std::vector<Node> beam, candidates;
        beam.reserve(width);
        candidates.reserve(width * 10);
        beam.push_back(Node{start, value(start), 0.f, hash(start), Wait});
        for (int k = 0; k < depth; ++k) {
            candidates.clear();
            for (const Node& parent : beam) {
                if (parent.state.p[0].hp <= 0 || (r.nplayers == 2 && parent.state.p[1].hp <= 0)) continue;
                if (parent.state.hitBoss || parent.state.gotButton || parent.state.gotLute ||
                    (r.ringer && start.rung != 15 && parent.state.rung == 15)) {
                    Node rest = parent;
                    const float estimate = value(rest.state);
                    rest.path += estimate * 0.074f;
                    rest.score = estimate + rest.path;
                    candidates.push_back(std::move(rest));
                    continue;
                }
                for (int a = 0; a <= Bomb; ++a) {
                    if (!canAct(parent.state, a) || (k == 0 && !rootChoice[a])) continue;
                    Node child{parent.state, 0.f, parent.path - (k == 0 ? rootSafety[a] : 0.f),
                               0, k == 0 ? a : parent.first};
                    step(child.state, a);
                    const float estimate = value(child.state);
                    child.path += estimate * 0.074f;
                    child.score = estimate + child.path - (a == Wait ? 0.018f : 0.f);
                    child.key = hash(child.state);
                    candidates.push_back(std::move(child));
                }
            }
            if (candidates.empty()) break;
            std::sort(candidates.begin(), candidates.end(), [](const Node& a, const Node& b) {
                if (a.score != b.score) return a.score > b.score;
                return a.first < b.first;
            });
            beam.clear();
            std::array<uint64_t, 512> visited{};
            for (const Node& child : candidates) {
                size_t idx = child.key & (visited.size() - 1);
                while (visited[idx] && visited[idx] != child.key) idx = (idx + 1) & (visited.size() - 1);
                if (visited[idx]) continue;
                visited[idx] = child.key ? child.key : 1;
                beam.push_back(child);
                if (static_cast<int>(beam.size()) >= width) break;
            }
        }
        return beam.empty() ? Wait : beam.front().first;
    }
};

} // namespace

int main() {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    Memory memory;
    PairDistances pairs;
    GongRoutes routes;
    std::string line;
    while (std::getline(std::cin, line)) {
        try {
            const auto turn = json::parse(line);
            if (turn.value("type", "") != "turn") break;
            configure(turn.value("level", ""));
            Room room;
            State state;
            readRoom(turn, room, state, memory);
            const Planner planner(room, state, pairs, routes);
            const int action = planner.choose();
            memory.lastLead[state.p[0].pos] = room.turn;
            if (room.duet) memory.lastPartner[state.p[1].pos] = room.turn;
            std::cout << "{\"turn_id\":" << room.turn << ",\"action\":\"" << actionName[action]
                      << "\"}\n" << std::flush;
        } catch (const std::exception& error) {
            std::cerr << error.what() << '\n';
            return 1;
        }
    }
}


