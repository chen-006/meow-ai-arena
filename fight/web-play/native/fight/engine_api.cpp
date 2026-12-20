// 第 15 期（格斗对决）裁判的网页外壳：比赛引擎 fight.hpp 原样（fight_core.hpp），这里只负责开局、收动作、走一步、把局面交给画面。
// 每一步的顺序照选手包 arena.cpp：observe → 各家回一行 → parse_action → Game::step。
#define FIGHT_NO_MAIN
#include "fight_core.hpp"
#include <emscripten/emscripten.h>
#include <memory>
#include <sstream>
using namespace fight;
namespace {
std::unique_ptr<Game> G;
std::shared_ptr<Map> MP;
std::string out, names[MAXP];
Action acts[MAXP];
ReplayExtras extras;
size_t ev_seen = 0;
i64 seed_ = 0;
// 局面给画面用：int32 表。头 16 个：t n no over winner winner_team reason wall_lo wall_hi W H mode boss …；
// 每人 32 个：player_fields 29 个 + invul + hp 上限 + 队号；每个物件 8 个。
int32_t st[16 + MAXP * 32 + MAXOBJ * O_FIELDS];
void fill() {
    const Game& g = *G;
    const i64 h[13] = {g.t, g.n, g.no, g.over, g.winner, g.winner_team, g.reason, g.wall_lo(), g.wall_hi(), g.M().w, g.M().h, g.cf.mode, g.cf.mode == 2 ? g.cf.boss : -1};
    for (int i = 0; i < 13; ++i) st[i] = (int32_t)h[i];
    for (int i = 0; i < g.n; ++i) {
        i64 v[P_FIELDS];
        player_fields(g.p[i], v);
        int32_t* q = st + 16 + i * 32;
        for (int k = 0; k < P_FIELDS; ++k) q[k] = (int32_t)v[k];
        q[29] = g.invul(g.p[i]);
        q[30] = (int32_t)max_hp(g.cf, i);
        q[31] = team(g.cf, i);
    }
    for (int k = 0; k < g.no; ++k) {
        const Obj& w = g.o[k];
        int32_t* q = st + 16 + MAXP * 32 + k * O_FIELDS;
        q[0] = w.kind, q[1] = w.owner, q[2] = w.x, q[3] = w.y, q[4] = w.vx, q[5] = w.vy, q[6] = w.age, q[7] = w.arg;
    }
}
}  // namespace
extern "C" {
// cfg：空格分开的 KEY=VALUE（MODE / N / TEAMS / BOSS / BOSS_PCT …，和 match.py 传给 arena 的写法相同）；names：一行一个。返回空串 = 成功
EMSCRIPTEN_KEEPALIVE const char* fe_new(const char* cfg, const char* map, const char* nm, double seed) {
    Config c;
    std::istringstream cs{std::string(cfg)};
    std::string kv;
    while (cs >> kv)
        if (!cfg_set_kv(c, kv)) { out = "参数不认识：" + kv; return out.c_str(); }
    out = prepare_match(c, nplayers(c));
    if (!out.empty()) return out.c_str();
    MP = std::make_shared<Map>();
    out = parse_map(map, *MP);
    if (!out.empty()) return out.c_str();
    seed_ = (i64)seed;
    const int sk[MAXP] = {};
    G = std::make_unique<Game>(c, MP, sk, seed_, true);
    G->begin();
    std::istringstream ns{std::string(nm)};
    for (auto& s : names) { s.clear(); std::getline(ns, s); }
    for (auto& a : acts) a = Action();
    extras = ReplayExtras();
    ev_seen = 0;
    fill();
    return "";
}
EMSCRIPTEN_KEEPALIVE const char* fe_header(int seat, double step_ms, double first_ms) {
    out = protocol_header(*G, seat, (i64)step_ms, (i64)first_ms, names);
    return out.c_str();
}
// 所有人报完技能：写进局面，返回 SKILLS 那一行
EMSCRIPTEN_KEEPALIVE const char* fe_skills(int a, int b, int c, int d, int e, int f) {
    int s[MAXP] = {a, b, c, d, e, f};
    for (int i = 0; i < G->n; ++i) {
        if (s[i] < 0 || s[i] >= NSKILL) s[i] = 0;
        G->p[i].skill = s[i];
    }
    G->begin();
    fill();
    out = protocol_skills(s, G->n);
    return out.c_str();
}
EMSCRIPTEN_KEEPALIVE const char* fe_obs(int seat) { out = protocol_step(observe(*G, seat)); return out.c_str(); }
EMSCRIPTEN_KEEPALIVE int fe_act(int seat, const char* line) { acts[seat] = parse_action(line); return acts[seat].ok; }
EMSCRIPTEN_KEEPALIVE void fe_step() {
    G->step(acts);
    for (auto& a : acts) a = Action();
    fill();
}
EMSCRIPTEN_KEEPALIVE int32_t* fe_state() { return st; }
EMSCRIPTEN_KEEPALIVE int fe_state_len() { return sizeof st / sizeof *st; }
// 上次调用之后新发生的事件 + 台词（和回放文件里的 E / X_SAY / X_CALL 行同样的写法）。每步之后调一次
EMSCRIPTEN_KEEPALIVE const char* fe_events() {
    out.clear();
    for (; ev_seen < G->events.size(); ++ev_seen) out += replay_event(G->events[ev_seen]);
    if (G->t > 0) out += extras.step(*G, (u64)seed_);
    if (G->over) out += extras.finish(*G);
    return out.c_str();
}
EMSCRIPTEN_KEEPALIVE const char* fe_replay_header() { out = replay_header(*G, names, seed_); return out.c_str(); }
EMSCRIPTEN_KEEPALIVE const char* fe_replay_state() { out = replay_state(*G); return out.c_str(); }
EMSCRIPTEN_KEEPALIVE const char* fe_end() { out = replay_end(*G); return out.c_str(); }
EMSCRIPTEN_KEEPALIVE const char* fe_digest() { out = G->digest(); return out.c_str(); }
}
