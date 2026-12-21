// fight.hpp —— 格斗对决 规则引擎（唯一权威实现）+ 场地文件 + 输入输出协议 + 回放 + 选手工具函数 + 选手主循环
//
// C++17，只依赖标准库，单个头文件。裁判 arena.exe 和选手程序都 #include 它：
//   选手写一个带 decide(const Obs&) 的结构体、声明所带技能 SKILL，文件末尾写 FIGHT_MAIN(结构体名)。
//   选手可以直接用 fight::Game 在自己的程序里推演（Game(info(), obs) 从当前观察建一份），结算用的是裁判同一份代码，但观察里缺少最后命中者等历史，推演结果不保证与裁判逐位一致
//   （观察里的对手是 DELAY 步以前的样子，推演时要不要把他往前推、怎么推，自己决定）。
//
// 坐标：侧视。x 向右，y 向上，地面 y = 0；长度 1000 = 1 米。角色位置 (x, y) 是脚底中点。
// 时间：每秒 30 步。速度：每步多少毫米。全部 64 位整数，没有浮点，对局内没有随机（种子只决定出生点的小抖动，以及同一步同优先级的台词先轮到谁）。
//
// 每步结算顺序（Game::step，详见 RULES.md 第 9 节）：
//   1 收动作（替身、开始新动作、转身、跳、落下平台）→ 2 各人本帧的动作脚本（技能、大招、冲刺……）
//   → 3 移动（走、重力、落到平台、墙）→ 4 互相推开 → 5 场上物件（气功波、光束、锁链、地雷、地裂）移动和判定
//   → 6 近身攻击和投技判定 → 7 所有命中一起结算 → 8 计时、状态到点转换、能量和防御值恢复、判胜负
//
// 注意：本文件刻意不用 min / max / near / far / small 等会和 <windows.h> 宏冲突的名字。

#pragma once

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <array>
#include <vector>

namespace fight {

using i64 = long long;
using u64 = unsigned long long;

constexpr i64 TICKS = 30;  // 每秒步数
constexpr int MAXOBJ = 48;
constexpr int MAXP = 6;    // 单局人数上限

inline i64 imin(i64 a, i64 b) { return a < b ? a : b; }
inline i64 imax(i64 a, i64 b) { return a > b ? a : b; }
inline i64 iclamp(i64 v, i64 lo, i64 hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline i64 iabs(i64 v) { return v < 0 ? -v : v; }
inline i64 isign(i64 v) { return (v > 0) - (v < 0); }
// 四舍五入的除法（恰好一半时远离零），b > 0
inline i64 rdiv(i64 a, i64 b) { return a >= 0 ? (a + b / 2) / b : -((-a + b / 2) / b); }

// ------------------------------------------------------------------ 枚举

// 角色状态 st
enum St {
    S_IDLE = 0,    // 自由：地上站 / 走，或空中跳 / 落
    S_GUARD,       // 防御（按住）
    S_L1, S_L2, S_L3,   // 地面轻攻击第 1/2/3 段
    S_HEAVY,       // 地面重攻击
    S_UPPER,       // 地面 上+重：挑飞
    S_AIRL,        // 空中轻攻击
    S_AIRH,        // 空中重攻击
    S_SLAM,        // 空中 下+重：下砸
    S_LAND,        // 空中攻击落地硬直
    S_THROW,       // 投技（出手 / 投空）
    S_THROWING,    // 投中，正在摔人
    S_THROWN,      // 被摔
    S_DASH,        // 冲刺
    S_HIT,         // 地面受击硬直
    S_AIRHIT,      // 空中受击（被打飞 / 浮空）
    S_DOWN,        // 倒地
    S_GETUP,       // 起身
    S_GSTUN,       // 防住后的硬直
    S_BREAK,       // 被破防
    S_SKILL,       // 技能（普通版）
    S_SUPER,       // 大招
    S_LOCKED,      // 被大招锁住
    S_PULLED,      // 被锁链拉过来
    S_COUNTER,     // 架势反击成功，正在反击
    S_BURST,       // 替身（瞬移脱身）
    S_KO,          // 被打倒（局终）
    S_JUMPSQ,      // 起跳下蹲（地上，还没离地）
    NST
};
inline const char* ST_NAME[NST] = {"idle", "guard", "l1", "l2", "l3", "heavy", "upper", "airl", "airh", "slam",
                                   "land", "throw", "throwing", "thrown", "dash", "hit", "airhit", "down", "getup",
                                   "gstun", "break", "skill", "super", "locked", "pulled", "counter", "burst", "ko", "jumpsq"};

// 动作 ACT
enum Act { A_NONE = 0, A_LIGHT, A_HEAVY, A_GUARD, A_THROW, A_DASH, A_SKILL, A_SUPER, A_BURST, NACT };

// 技能
enum Skill { K_BLINK = 0, K_WAVE, K_COUNTER, K_RUSH, K_CHAIN, K_MINE, NSKILL };
inline const char* SKILL_NAME[NSKILL] = {"blink", "wave", "counter", "rush", "chain", "mine"};
inline const char* SKILL_CN[NSKILL] = {"瞬身", "气功波", "架势反击", "突进斩", "锁链", "地雷"};

// 招式（MOVE 表的行号）
enum Mv {
    M_L1 = 0, M_L2, M_L3, M_HEAVY, M_UPPER, M_AIRL, M_AIRH, M_SLAM, M_THROW,
    M_BLINK, M_WAVE, M_COUNTER, M_RUSH, M_CHAIN, M_MINE,          // 技能普通版 = M_BLINK + 技能号
    M_XBLINK, M_XWAVE, M_XCOUNTER, M_XRUSH, M_XCHAIN, M_XMINE,    // 大招 = M_XBLINK + 技能号
    NMOVE
};
inline const char* MV_NAME[NMOVE] = {"L1", "L2", "L3", "HEAVY", "UPPER", "AIRL", "AIRH", "SLAM", "THROW",
                                     "BLINK", "WAVE", "COUNTER", "RUSH", "CHAIN", "MINE",
                                     "XBLINK", "XWAVE", "XCOUNTER", "XRUSH", "XCHAIN", "XMINE"};

// 场上物件
enum ObjKind { O_NONE = 0, O_WAVE, O_BEAM, O_MINE, O_CHAIN, O_ERUPT, O_BOOM };
inline const char* OBJ_NAME[7] = {"none", "wave", "beam", "mine", "chain", "erupt", "boom"};

// ------------------------------------------------------------------ 招式数据

// 一招的数据。时间都是步数：起手 s 步，判定 a 步（第 s+1 .. s+a 帧），收招 r 步；整招 s+a+r 步。
struct MoveData {
    i64 s = 0, a = 0, r = 0;     // 起手、判定、收招（投空 / 打空时）
    i64 rh = 0, rb = 0;          // 打中 / 被挡后的收招（只有突进斩、锁链等会提前停下的招用；0 = 同 r）
    i64 dmg = 0, gd = 0;         // 伤害、削防御值
    i64 hs = 0, ahs = 0, bs = 0; // 对手地面硬直、空中硬直、防住后的硬直
    i64 kbx = 0, kby = 0;        // 击退水平速度（朝攻击方向）、击飞竖直速度（>0 打到空中）
    i64 x0 = 0, x1 = 0;          // 判定框：身前 x0..x1（从身体中线算，朝向为正）
    i64 y0 = 0, y1 = 0;          // 判定框：脚底以上 y0..y1
    i64 kd = 0;                  // 1 = 打中必倒地（落地前一直浮空）
    i64 cd = 0;                  // 技能冷却（步，从按下算）
    i64 v = 0;                   // 速度（突进、锁链、飞行道具、下砸）
    i64 rng = 0;                 // 距离 / 范围（含义见各招）
    i64 n = 0, gap = 0;          // 多段：共几段、每段隔几步
};
constexpr int MV_FIELDS = 22;

inline void default_moves(MoveData* M) {
    // s a r rh rb dmg gd hs ahs bs kbx kby x0 x1 y0 y1 kd cd v rng n gap
    auto set = [&](int k, std::initializer_list<i64> L) {
        i64 v[MV_FIELDS] = {};
        int i = 0;
        for (i64 x : L) v[i++] = x;
        MoveData& m = M[k];
        m.s = v[0]; m.a = v[1]; m.r = v[2]; m.rh = v[3]; m.rb = v[4]; m.dmg = v[5]; m.gd = v[6];
        m.hs = v[7]; m.ahs = v[8]; m.bs = v[9]; m.kbx = v[10]; m.kby = v[11]; m.x0 = v[12]; m.x1 = v[13];
        m.y0 = v[14]; m.y1 = v[15]; m.kd = v[16]; m.cd = v[17]; m.v = v[18]; m.rng = v[19]; m.n = v[20]; m.gap = v[21];
    };
    //          s   a   r  rh  rb  dmg   gd  hs ahs  bs  kbx  kby    x0    x1    y0    y1 kd  cd    v    rng  n gap
    set(M_L1,  {  4,   2,  10,   0,   0,  50, 120,  14,  16,   6,  60,   0, 200, 950, 500, 1600,   0,   0,   0,   0,   0,   0});
    set(M_L2,  {  4,   2,  11,   0,   0,  50, 120,  15,  16,   6,  60,   0, 200, 1000, 500, 1600,   0,   0,   0,   0,   0,   0});
    set(M_L3,  {  6,   3,  14,   0,   0,  80, 200,  20,  30,  10, 300, 300, 200, 1100, 300, 1600,   1,   0,   0,   0,   0,   0});
    set(M_HEAVY,{ 10,   3,  18,   0,   0, 130, 350,  22,  30,  12, 350, 250, 200, 1300, 400, 1700,   1,   0,   0,   0,   0,   0});
    set(M_UPPER,{  6,   4,  20,   0,   0,  90, 200,  20,  40,  14,  60, 620, 100, 1100, 600, 2900,   1,   0,   0,   0,   0,   0});
    set(M_AIRL, {  3,   4,   6,   0,   0,  50, 120,  14,  16,  10,  80, 120, 100, 900, -300, 1400,   0,   0,   0,   0,   0,   0});
    set(M_AIRH, {  7,   3,  12,   0,   0, 100, 250,  18,  24,  14, 250, 150, 100, 1100, -300, 1500,   0,   0,   0,   0,   0,   0});
    set(M_SLAM, {  5,  99,  12,   0,   0, 110, 300,  20,  30,  16, 200, 250, -200, 800, -700, 800,   1,   0, 700,   0,   0,   0});
    // 投技：dmg 伤害；rng = 投中后摔人动画步数；v = 摔出去的距离；x1 = 投的距离（两人中线之差）
    set(M_THROW,{  4,   1,  18,   0,   0, 150,   0,   0,   0,   0, 250, 300,   0, 1100,   0,   0,   1,   0, 1500,  24,   0,   0});
    // 瞬身：起手（消失）s 步，第 s+1 帧出现在目标背后 rng 处，收招 r 步；目标离得比 x1 远（水平 + 竖直距离）就落空、原地现身
    set(M_BLINK,{  5,   1,   6,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0, 7000,   0,   0,   0,  80,   0, 900,   0,   0});
    // 气功波：第 s+1 帧发出，速度 v，判定半边长 rng（方块），离身前 x0、离脚底 y0 高处发出
    set(M_WAVE, {  7,   1,  12,   0,   0, 110, 250,  18,  20,  12, 120, 100, 600,   0, 1000,   0,   0,  40, 480, 300,   0,   0});
    // 架势反击：架势 a 步；被近身攻击打中 → 反击（dmg）；被气功波打中 → 反弹；rh = 反击动画步数
    set(M_COUNTER,{  2,  30,  14,  16,   0, 180,   0,   0,   0,   0, 300, 450,   0,   0,   0,   0,   1,  40,   0,   0,   0,   0});
    // 突进斩：最多冲 a 步、每步 v；判定框身前 x0..x1；打中收招 rh，被挡收招 rb
    set(M_RUSH, {  8,  10,  14,  10,  18, 140, 300,  22,  30,  16, 350, 350,   0, 900, 300, 1700,   1,  45, 650,   0,   0,   0});
    // 锁链：链头每步 v，最远 rng；拉到身前后对手硬直 hs，自己收招 rh；投空收招 r
    set(M_CHAIN,{  6,  12,  14,   2,   0,  60,   0,  18,  12,   0,   0,   0, 600,   0, 1100,   0,   0,  45, 900, 9000,   0,   0});
    // 地雷：第 s+1 帧放下，v 步后生效，rng = 触发半宽；最多 n 个
    set(M_MINE, {  6,   1,   8,   0,   0, 140,   0,  20,  40,   0, 100, 550,   0,   0,   0,   0,   1,  40,  30, 500,   2,   0});
    // 大招：起手 s 步无敌；n 段、每段隔 gap 步、每段 dmg
    set(M_XBLINK,{ 10,  24,  12,   0,   0,  55,   0,   0,   0,   0, 200, 450,   0,   0,   0,   0,   1,   0,   0, 7000,   5,   4});
    set(M_XWAVE,{ 10,  18,  16,   0,   0,  60,   0,   6,  10,   0,  40, 100, 500,   0, 200, 1700,   1,   0,   0,   0,   6,   3});
    set(M_XCOUNTER,{  2,  40,  16,  20,   0, 380,   0,   0,   0,   0, 300, 500,   0,   0,   0,   0,   1,   0,   0,   0,   0,   0});
    set(M_XRUSH,{  8,  12,  14,   0,   0,  75,   0,   0,   0,   0, 250, 450,   0, 900,   0, 1800,   1,   0, 900, 1200,   5,   5});
    set(M_XCHAIN,{  8,  14,  16,   0,   0,  75,   0,   0,   0,   0, 250, 450, 600,   0, 1100,   0,   1,   0, 1000, 12000,   5,   5});
    // 地裂：脚下这层往前一路炸开，第 k 段在身前 x0 + k*rng 处，判定半宽 x1、高 y1
    set(M_XMINE,{ 10,  18,  16,   0,   0,  80,   0,   0,  30,   0, 100, 600, 1500, 700,   0, 2200,   1,   0,   0, 1500,   6,   3});
}

// ------------------------------------------------------------------ 参数

#define FIGHT_CFG(X)                                                                            \
    X(mode, MODE, 0)            /* 0 = 一对一，1 = 个人战，2 = 组队 */                                   \
    X(steps, STEPS, 1800)       /* 一小局最多多少步（60 秒）*/                                   \
    X(delay, DELAY, 6)          /* 反应延迟：对手和对手的物件是几步以前的样子 */                 \
    X(hp, HP, 1000)             /* 血量 */                                                     \
    X(half_w, HALF_W, 350)      /* 身体半宽 */                                                 \
    X(body_h, BODY_H, 1800)     /* 身高 */                                                     \
    X(walk_v, WALK_V, 200)      /* 往面朝方向走的速度 */                                       \
    X(back_v, BACK_V, 150)      /* 倒退走的速度 */                                             \
    X(air_v, AIR_V, 190)        /* 空中水平最高速度 */                                         \
    X(air_acc, AIR_ACC, 40)     /* 空中每步水平速度最多改变多少 */                             \
    X(grav, GRAV, 30)           /* 重力：每步竖直速度减多少 */                                 \
    X(fall_max, FALL_MAX, 600)  /* 最大下落速度 */                                             \
    X(jump_v, JUMP_V, 440)      /* 起跳速度 */                                                 \
    X(jump2_v, JUMP2_V, 380)    /* 二段跳速度 */                                               \
    X(jump2_gap, JUMP2_GAP, 4)  /* 起跳后至少几步才能二段跳 */                              \
    X(jump_pre, JUMP_PRE, 3)    /* 起跳下蹲几步（还在地上，能被打、被投） */                  \
    X(jump_land, JUMP_LAND, 3)  /* 跳起来落地的硬直 */                                         \
    X(drop_t, DROP_T, 8)        /* 落下平台后几步内不会落回这块平台 */                         \
    X(friction, FRICTION, 30)   /* 地面上被击退时每步减速 */                                   \
    X(land_t, LAND_T, 4)        /* 空中轻 / 重攻击没打完就落地的硬直 */                        \
    X(dash_v, DASH_V, 420)      /* 冲刺速度 */                                                 \
    X(dash_t, DASH_T, 8)        /* 冲刺步数 */                                                 \
    X(dash_inv, DASH_INV, 4)    /* 冲刺开头几步无敌（含穿身） */                               \
    X(dash_cd, DASH_CD, 36)     /* 冲刺冷却（从按下算） */                                     \
    X(guard_max, GUARD_MAX, 1000) /* 防御值上限 */                                             \
    X(guard_regen, GUARD_REGEN, 6) /* 不在防御时每步恢复防御值 */                              \
    X(chip, CHIP, 15)           /* 防住时掉血 = 伤害的百分之几 */                              \
    X(break_t, BREAK_T, 50)     /* 破防硬直 */                                                 \
    X(en_bar, EN_BAR, 1000)     /* 一格能量 */                                                 \
    X(en_max, EN_MAX, 3000)     /* 能量上限（3 格） */                                         \
    X(en_tick, EN_TICK, 6)      /* 每步自然增长 */                                             \
    X(en_hit, EN_HIT, 100)      /* 打中人：涨伤害的百分之几 */                                 \
    X(en_hurt, EN_HURT, 60)     /* 挨打：涨伤害的百分之几 */                                   \
    X(en_block, EN_BLOCK, 40)   /* 防住一下：防的人涨这么多，打的人涨一半 */                   \
    X(combo_max, COMBO_MAX, 6)  /* 一套连招第几下起强制倒地 */                                 \
    X(scale_step, SCALE_STEP, 15) /* 连招每多一下伤害少百分之几 */                             \
    X(scale_min, SCALE_MIN, 40) /* 连招伤害最低百分比 */                                       \
    X(super_min, SUPER_MIN, 60) /* 大招伤害最低百分比 */                                       \
    X(down_t, DOWN_T, 20)       /* 倒地步数（无敌） */                                         \
    X(getup_t, GETUP_T, 8)      /* 起身步数（无敌） */                                         \
    X(tprot_t, TPROT_T, 10)     /* 起身后几步不能被投 */                                       \
    X(juggle_g, JUGGLE_G, 40)   /* 被打飞时的重力 */                                           \
    X(burst_dist, BURST_DIST, 2500) /* 替身瞬移距离 */                                         \
    X(burst_t, BURST_T, 6)      /* 替身动作步数 */                                             \
    X(burst_inv, BURST_INV, 14) /* 替身后无敌步数（含动作） */                                 \
    X(spawn_jit, SPAWN_JIT, 500) /* 出生点水平抖动最大值 */                                   \
    X(shrink_t, SHRINK_T, 600)  /* 第几步起左右墙开始往中间收（0 = 不收） */                     \
    X(shrink_end, SHRINK_END, 1350) /* 第几步收到最窄（之后不再动） */                           \
    X(shrink_min, SHRINK_MIN, 3000) /* 收到最窄时场地剩多宽 */

struct Config {
#define FIGHT_X_DECL(f, K, d) i64 f = d;
    FIGHT_CFG(FIGHT_X_DECL)
#undef FIGHT_X_DECL
    i64 players=0, boss=-1, boss_pct=100, give_pct=0, ff=-1;
    std::array<int,MAXP> teams{{-1,-1,-1,-1,-1,-1}};
    MoveData mv[NMOVE];
    Config() { default_moves(mv); }
    const MoveData& m(int k) const { return mv[k]; }
};

inline int nplayers(const Config& c) {
    return c.players ? (int)c.players : c.mode==1 ? 4 : 2;
}
inline int team(const Config& c,int i) {
    if (c.mode!=2) return i;
    return c.teams[0]<0 ? int(i!=c.boss) : c.teams[i];
}
inline i64 max_hp(const Config& c,int i) {
    return c.mode==2 && i==c.boss ? imax(1,rdiv(c.hp*c.boss_pct,100)) : c.hp;
}
inline i64 initial_hp(const Config& c,int i) {
    return c.mode==2 && i==c.boss ? imax(1,rdiv(max_hp(c,i)*(100-c.give_pct),100)) : c.hp;
}
inline bool legacy_layout(const Config& c) {
    return c.mode==0 || (c.mode==1 && nplayers(c)==4);
}
// 第 t 步时左墙的位置（右墙 = 场地宽 − 它）。SHRINK_T 之前是 0；之后匀速收，第 SHRINK_END 步收到 (W − SHRINK_MIN) / 2 后不再动
inline i64 shrink_lo(const Config& c, i64 W, i64 t) {
    if (c.shrink_t <= 0 || t <= c.shrink_t || c.shrink_end <= c.shrink_t) return 0;
    const i64 fin = imax(0, (W - c.shrink_min) / 2);
    const i64 k = imin(t, c.shrink_end) - c.shrink_t, tot = c.shrink_end - c.shrink_t;
    return fin * k / tot;
}
inline const char* MODE_NAME[3] = {"duel", "ffa", "team"};

inline i64* mv_field(MoveData& m, int i) {
    i64* f[MV_FIELDS] = {&m.s, &m.a, &m.r, &m.rh, &m.rb, &m.dmg, &m.gd, &m.hs, &m.ahs, &m.bs, &m.kbx,
                         &m.kby, &m.x0, &m.x1, &m.y0, &m.y1, &m.kd, &m.cd, &m.v, &m.rng, &m.n, &m.gap};
    return f[i];
}
inline const char* MV_FIELD_NAME[MV_FIELDS] = {"s", "a", "r", "rh", "rb", "dmg", "gd", "hs", "ahs", "bs", "kbx",
                                               "kby", "x0", "x1", "y0", "y1", "kd", "cd", "v", "rng", "n", "gap"};

inline std::string cfg_line(const Config& c) {
    std::string s = "CFG";
#define FIGHT_X_OUT(f, K, d) s += " " #K "=" + std::to_string(c.f);
    FIGHT_CFG(FIGHT_X_OUT)
#undef FIGHT_X_OUT
    s+=" API=2 N="+std::to_string(nplayers(c))+" BOSS="+std::to_string(c.boss)+
       " BOSS_PCT="+std::to_string(c.boss_pct)+" GIVE_PCT="+std::to_string(c.give_pct)+
       " FF="+std::to_string(int(c.mode==2));
    // 队伍列表单独写 ROLE，CFG 保留原来的纯整数格式。
    return s;
}
inline std::string move_lines(const Config& c) {
    std::string s;
    for (int k = 0; k < NMOVE; ++k) {
        MoveData m = c.mv[k];
        s += "MOVE " + std::to_string(k) + " " + MV_NAME[k];
        for (int i = 0; i < MV_FIELDS; ++i) s += " " + std::to_string(*mv_field(m, i));
        s += "\n";
    }
    return s;
}
// KEY=VAL：KEY 是 CFG 里的名字，或者 招式名.字段（例如 L1.dmg=50、XWAVE.n=5）
inline bool cfg_set(Config& c, const std::string& key, i64 v) {
#define FIGHT_X_SET(f, K, d) \
    if (key == #K) { c.f = v; return true; }
    FIGHT_CFG(FIGHT_X_SET)
#undef FIGHT_X_SET
    if(key=="N" && v>=2 && v<=MAXP){c.players=v;return true;}
    if(key=="BOSS"){c.boss=v;return true;}
    if(key=="BOSS_PCT"){c.boss_pct=v;return true;}
    if(key=="GIVE_PCT"){c.give_pct=v;return true;}
    if(key=="FF" && (v==0||v==1)){c.ff=v;return true;}
    const size_t dot = key.find('.');
    if (dot == std::string::npos) return false;
    const std::string mn = key.substr(0, dot), fn = key.substr(dot + 1);
    for (int k = 0; k < NMOVE; ++k)
        if (mn == MV_NAME[k])
            for (int i = 0; i < MV_FIELDS; ++i)
                if (fn == MV_FIELD_NAME[i]) { *mv_field(c.mv[k], i) = v; return true; }
    return false;
}
inline bool cfg_set_kv(Config& c, const std::string& kv) {
    const size_t eq = kv.find('=');
    if (eq == std::string::npos) return false;
    if(kv.substr(0,eq)=="TEAMS"){
        std::array<int,MAXP> ids; ids.fill(-1);
        int n=0;
        for(size_t k=eq+1;;k+=2){
            if(k>=kv.size() || n==MAXP || kv[k]<'0' || kv[k]>='0'+MAXP) return false;
            ids[n++]=kv[k]-'0';
            if(k+1==kv.size()) break;
            if(kv[k+1]!=',') return false;
        }
        c.teams=ids;
        return true;
    }
    char* e = nullptr;
    const std::string vs = kv.substr(eq + 1);
    const i64 v = std::strtoll(vs.c_str(), &e, 10);
    if (vs.empty() || *e) return false;
    return cfg_set(c, kv.substr(0, eq), v);
}
inline std::string cfg_problem(const Config& c) {
    if (c.mode < 0 || c.mode > 2) return "MODE 只能是 0、1、2";
    if(c.players && (c.players<2||c.players>MAXP)) return "N 必须在 2..6";
    const int n=nplayers(c);
    if(c.mode==0 && n!=2) return "MODE=0 要求 N=2";
    if(c.ff!=-1 && c.ff!=int(c.mode==2)) return "FF 与 MODE 不符（组队固定开友伤）";
    if(c.mode!=2 && (c.boss!=-1 || c.teams[0]!=-1)) return "BOSS / TEAMS 仅适用于 MODE=2";
    if(c.boss < -1 || c.boss>=n) return "BOSS 座号越界";
    if(c.boss_pct<100 || c.boss_pct>2000 || c.give_pct<0 || c.give_pct>80) return "BOSS_PCT=100..2000，GIVE_PCT=0..80";
    if(c.boss==-1 && (c.boss_pct!=100 || c.give_pct)) return "没有 Boss，不能指定加血或让血";
    if(c.mode==2){
        if(c.hp>1000000) return "组队 HP 上限 1000000";
        if(c.teams[0]<0 && c.boss<0) return "组队须指定 TEAMS 或单人 BOSS";
        int count[MAXP]={}, sides=0;
        for(int i=0;i<MAXP;i++){
            if(c.teams[0]>=0 && (i<n)!=(c.teams[i]>=0)) return "TEAMS 个数须与 N 一致";
            if(i>=n) continue;
            int id=team(c,i);
            if(id<0 || id>=n) return "TEAMS 队号越界";
            if(!count[id]++) ++sides;
        }
        if(sides<2) return "TEAMS 至少两队";
        if(c.boss>=0 && count[team(c,(int)c.boss)]!=1) return "BOSS 必须单独成队";
    }
    if (c.steps < 30 || c.steps > 100000) return "STEPS 要在 30..100000";
    if (c.delay < 0 || c.delay > 60) return "DELAY 要在 0..60";
    if (c.hp < 1) return "HP 至少 1";
    if (c.half_w < 100 || c.half_w > 1000 || c.body_h < 500 || c.body_h > 4000) return "身体尺寸不合理";
    if (c.en_bar < 1 || c.en_max < 3 * c.en_bar) return "EN_MAX 至少 3 × EN_BAR";
    if (c.grav < 1 || c.juggle_g < 1) return "重力至少 1";
    if (c.combo_max < 1) return "COMBO_MAX 至少 1";
    for (int k = 0; k < NMOVE; ++k) {
        const MoveData& m = c.mv[k];
        if (m.s < 1 || m.a < 0 || m.r < 0 || m.rh < 0 || m.rb < 0) return std::string("招式 ") + MV_NAME[k] + " 的帧数不合理";
    }
    return "";
}

// ------------------------------------------------------------------ 场地

// 裁判在知道本局程序数之后调用，批量任务不能沿用上一局的座位。
inline std::string prepare_match(Config& c,int n) {
    if(n<2 || n>MAXP || (c.players && c.players!=n))
        return "N="+std::to_string(c.players)+" 与实际程序数 "+std::to_string(n)+" 不符，须为 2..6";
    c.players=n;
    if(c.ff==-1) c.ff=int(c.mode==2);
    return cfg_problem(c);
}
struct Plat {
    i64 x0 = 0, x1 = 0, y = 0;  // 平台上表面：x0..x1，高 y（单向：从下面能穿上来，站在上面按 下 落下去）
};
struct Map {
    std::string name = "open", title = "空场", theme = "none";
    i64 w = 24000, h = 12000;  // 场地宽、高（毫米）
    std::vector<Plat> plats;
    i64 sx[MAXP] = {6000, 18000, 3000, 21000}, sy[MAXP] = {0, 0, 0, 0};  // 出生点（脚底）
    int nsp = 2;                                 // 出生点个数（2..6）
    std::vector<std::string> grid;               // 原始格子图（只用于回放 / 显示）
    i64 cell = 500;
};

inline Map default_map() {
    Map M;
    M.plats = {{3000, 8000, 3000}, {16000, 21000, 3000}, {9500, 14500, 5800}};
    return M;
}

// 场地文件：
//   // 注释行
//   NAME dojo        TITLE 道场        THEME dojo        CELL 500（格子毫米数）
//   GRID <列数 W> <行数 H>
//   然后 H 行，每行 W 个字符：. 空  = 平台（平台上表面 = 这一格的上边）  1..6 = 0..5 号出生点（落在正下方第一层平台或地面上）
//   出生点编号从 1 连续排列，至少与本局人数一样多。
//   第 1 行在最上面；最下面一行的下边就是地面（y = 0）。左右两边是墙。
inline std::string parse_map(const std::string& text, Map& M) {
    M = Map();
    M.plats.clear();
    std::istringstream is(text);
    std::string line;
    i64 W = -1, H = -1;
    std::vector<std::string> rows;
    bool in_grid = false;
    while (std::getline(is, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (in_grid) {
            if ((i64)rows.size() < H) {
                rows.push_back(line);
                continue;
            }
        }
        if (line.empty() || line.rfind("//", 0) == 0) continue;
        std::istringstream ls(line);
        std::string k;
        ls >> k;
        if (k == "NAME") ls >> M.name;
        else if (k == "TITLE") ls >> M.title;
        else if (k == "THEME") ls >> M.theme;
        else if (k == "CELL") ls >> M.cell;
        else if (k == "GRID") {
            ls >> W >> H;
            in_grid = true;
        } else return "看不懂的行：" + line;
    }
    if (W < 8 || H < 6 || W > 400 || H > 200) return "GRID 尺寸不合理";
    if ((i64)rows.size() != H) return "GRID 行数不够";
    if (M.cell < 100 || M.cell > 2000) return "CELL 不合理";
    M.w = W * M.cell;
    M.h = H * M.cell;
    M.grid = rows;
    int found[MAXP] = {0, 0, 0, 0};
    for (i64 r = 0; r < H; ++r) {
        const std::string& s = rows[r];
        if ((i64)s.size() != W) return "第 " + std::to_string(r + 1) + " 行长度不是 " + std::to_string(W);
        for (i64 c = 0; c < W; ++c) {
            const char ch = s[c];
            if (ch == '=') {
                if (c == 0 || s[c - 1] != '=') {
                    i64 e = c;
                    while (e + 1 < W && s[e + 1] == '=') ++e;
                    M.plats.push_back({c * M.cell, (e + 1) * M.cell, (H - r) * M.cell});
                }
            } else if (ch >= '1' && ch <= '6') {
                const int k = ch - '1';
                if (found[k]++) return std::string("出生点 ") + ch + " 重复";
                M.sx[k] = c * M.cell + M.cell / 2;
                M.sy[k] = 0;
                for (i64 r2 = r + 1; r2 < H; ++r2)
                    if (rows[r2][c] == '=') {
                        M.sy[k] = (H - r2) * M.cell;
                        break;
                    }
            } else if (ch != '.') return std::string("不认识的格子字符 '") + ch + "'";
        }
    }
    if (!found[0] || !found[1]) return "缺出生点 1 或 2";
    M.nsp = 2;
    for(int k=2;k<MAXP;k++) if(found[k]) {
        if(!found[k-1]) return "出生点编号必须连续";
        M.nsp=k+1;
    }
    return "";
}

// ------------------------------------------------------------------ 角色、物件、动作

struct Player {
    i64 x = 0, y = 0, vx = 0, vy = 0;  // 脚底位置、速度（y 向上）
    i64 face = 1;                      // 朝向：1 向右，-1 向左
    i64 st = S_IDLE, f = 1, len = 0;   // 状态、这一步要执行的是第几帧（1 起）、这个状态共几帧（0 = 不定长）
    i64 hp = 0, en = 0, gd = 0;        // 血、能量、防御值
    i64 dcd = 0, scd = 0;              // 冲刺冷却、技能冷却（还剩几步）
    i64 inv = 0;                       // 额外无敌还剩几步（替身、强制倒地）
    i64 plat = -1;                     // 站在哪：-1 地面，k = 第 k 块平台，-2 在空中
    i64 combo = 0;                     // 这一套连招已经挨了几下
    i64 jumps = 0;                     // 这次离地后用过二段跳没有
    i64 sub = 0;                       // 技能 / 大招的阶段：0 起手 1 生效 2 收招 3 锁住对手 / 拉人中
    i64 hit = 0;                       // 当前这一招：0 还没碰到人，1 打中，2 被挡（连段、取消用）
    i64 tprot = 0;                     // 不能被投还剩几步
    i64 jt = 0;                        // 离地多少步了（地上为 0）
    i64 dropk = -3, dropt = 0;         // 刚从哪块平台落下、还要忽略它几步
    i64 kd = 0;                        // 浮空中：1 = 落地必倒地
    i64 aux = 0, aux2 = 0;             // 招式内部计数（大招第几段、投 / 冲刺方向等）
    i64 skill = 0;                     // 所带技能
    i64 lk = -1;                       // 谁抓着我（被摔 / 被锁链拉 / 被大招锁住时是对方座位号，否则 -1）
    i64 tg = -1;                       // 我这一招（技能 / 大招）的目标座位号，没有 = -1
};
constexpr int P_FIELDS = 29;
inline void player_fields(const Player& P, i64* v) {
    const i64 a[P_FIELDS] = {P.x, P.y, P.vx, P.vy, P.face, P.st, P.f, P.len, P.hp, P.en, P.gd, P.dcd, P.scd, P.inv,
                             P.plat, P.combo, P.jumps, P.sub, P.hit, P.tprot, P.jt, P.dropk, P.dropt, P.kd, P.aux,
                             P.aux2, P.skill, P.lk, P.tg};
    for (int i = 0; i < P_FIELDS; ++i) v[i] = a[i];
}
inline void set_player_fields(Player& P, const i64* v) {
    i64* a[P_FIELDS] = {&P.x, &P.y, &P.vx, &P.vy, &P.face, &P.st, &P.f, &P.len, &P.hp, &P.en, &P.gd, &P.dcd, &P.scd,
                        &P.inv, &P.plat, &P.combo, &P.jumps, &P.sub, &P.hit, &P.tprot, &P.jt, &P.dropk, &P.dropt,
                        &P.kd, &P.aux, &P.aux2, &P.skill, &P.lk, &P.tg};
    for (int i = 0; i < P_FIELDS; ++i) *a[i] = v[i];
}

struct Obj {
    i64 kind = O_NONE, owner = 0;
    i64 x = 0, y = 0, vx = 0, vy = 0;
    i64 age = 0, arg = 0;
};
constexpr int O_FIELDS = 8;

struct Message {
    int intent=0, side=0, target=-1;
    bool valid(const Config& c,int sender) const {
        return c.mode==2 && intent>=0 && intent<=4 && side>=-1 && side<=1 &&
               (intent!=0 || (side==0 && target==-1)) && (intent!=3 || side!=0) &&
               (target==-1 || (target>=0 && target<nplayers(c) && team(c,target)!=team(c,sender)));
    }
};
struct Action {
    i64 mx = 0, my = 0, act = 0, face = 0;  // 左右（-1/0/1）、上下（1 上 / 跳，-1 下）、动作、朝向（-1/0/1，0 = 不变）
    bool ok = true;
    Message msg{};
    std::string say, last_words, victory; // 本步普通句、预存的遗言和胜利句
};

struct Event {
    i64 t = 0;
    std::string kind;
    i64 a = 0, b = 0, c = 0, d = 0, e = 0, g = 0;
};

struct Stats {
    i64 dmg = 0, hits = 0, blocked = 0, blocks = 0, throws = 0, skills = 0, supers = 0, super_hits = 0, bursts = 0;
    i64 breaks = 0, counters = 0, downs = 0, plat_steps = 0, air_steps = 0, guard_steps = 0, dashes = 0, jumps = 0;
    i64 max_combo = 0;
    i64 full_steps = 0;  // 能量满 3 格的步数
    i64 kills = 0;       // 打倒了几个人（四人混战：最后一个打中他的人记一次）
    i64 mv_hit[NMOVE] = {}, mv_blk[NMOVE] = {};  // 各招打中 / 被防住的次数
};

// 状态分类
inline bool is_attack(i64 st) {
    return st == S_L1 || st == S_L2 || st == S_L3 || st == S_HEAVY || st == S_UPPER || st == S_AIRL || st == S_AIRH ||
           st == S_SLAM;
}
inline int attack_move(i64 st) {
    switch (st) {
        case S_L1: return M_L1;
        case S_L2: return M_L2;
        case S_L3: return M_L3;
        case S_HEAVY: return M_HEAVY;
        case S_UPPER: return M_UPPER;
        case S_AIRL: return M_AIRL;
        case S_AIRH: return M_AIRH;
        case S_SLAM: return M_SLAM;
        default: return -1;
    }
}
// 正在出招（投技打不到）：攻击、投技、技能、大招
inline bool busy_attacking(const Player& P) {
    return is_attack(P.st) || P.st == S_THROW || P.st == S_THROWING || P.st == S_SKILL || P.st == S_SUPER ||
           P.st == S_COUNTER;
}
inline bool hurt_state(i64 st) { return st == S_HIT || st == S_AIRHIT || st == S_PULLED || st == S_LOCKED || st == S_THROWN; }

// ------------------------------------------------------------------ 游戏

struct Snap {
    Player p[MAXP];
    Obj o[MAXOBJ];
    int no = 0;
};

struct GameInfo;

struct Game {
    Config cf;
    std::shared_ptr<const Map> map;
    i64 t = 0;
    int n = 2;                // 人数 2..6
    Player p[MAXP];
    Obj o[MAXOBJ];
    int no = 0;
    bool over = false;
    int winner_team = -1;    // 仅组队使用，平局为 -1
    int winner = -1;          // 胜者座位号；-1 平局 / 没有唯一胜者（结束时）
    int reason = 0;           // 1 KO（打倒对手 / 只剩一人）2 时间到 3 同时倒下（没人剩下）
    int lasthit[MAXP] = {-1, -1, -1, -1, -1, -1};  // 最后一个打中他的人
    i64 dead_t[MAXP] = {-1, -1, -1, -1, -1, -1};   // 第几步被打倒（-1 = 没倒）
    int killer[MAXP] = {-1, -1, -1, -1, -1, -1};
    bool record = false;      // 记事件（写回放时）
    std::vector<Event> events;
    bool keep_hist = false;   // 留历史（裁判要给选手延迟的观察）
    std::vector<Snap> hist;
    Stats sts[MAXP];
    Action last_act[MAXP];

    Game() {}
    // sk = 每人所带技能（n 个）。地图至少要有 n 个出生点
    Game(const Config& c, std::shared_ptr<const Map> m, const int* sk, i64 seed, bool rec = false)
        : cf(c), map(std::move(m)), record(rec), keep_hist(true) {
        const Map& M = *map;
        n = nplayers(cf);
        cf.players=n; cf.ff=int(cf.mode==2);
        // 出生点抖动：一对一两人镜像（0 号 +j，1 号 −j）；四人混战 0/1、2/3 两两镜像（图左右对称时公平）
        u64 h = (u64)seed * 0x9E3779B97F4A7C15ULL + 0x1234567ULL;
        h ^= h >> 31;
        h *= 0xBF58476D1CE4E5B9ULL;
        h ^= h >> 29;
        const i64 j = cf.spawn_jit > 0 ? (i64)(h % (u64)(2 * cf.spawn_jit + 1)) - cf.spawn_jit : 0;
        for (int i = 0; i < n; ++i) {
            Player& P = p[i];
            // 六点图的奇数参赛局按种子交替使用最后一对中的左右出生点。
            int sp=(M.nsp>n && n%2==1 && i==n-1 && seed%2==0)?i+1:i;
            P.x = M.sx[sp] + (sp % 2 == 0 ? j : -j);
            P.y = M.sy[sp];
            P.plat = -1;
            if (P.y > 0) {
                for (size_t k = 0; k < M.plats.size(); ++k)
                    if (M.plats[k].y == P.y && M.sx[sp] >= M.plats[k].x0 && M.sx[sp] <= M.plats[k].x1) {
                        P.plat = (i64)k;
                        P.x = iclamp(P.x, M.plats[k].x0 + cf.half_w, M.plats[k].x1 - cf.half_w);
                    }
                if (P.plat < 0) P.y = 0;
            }
            P.x = iclamp(P.x, cf.half_w, M.w - cf.half_w);
            P.hp = initial_hp(cf,i);
            P.gd = cf.guard_max;
            P.en = 0;
            P.skill = iclamp(sk[i], 0, NSKILL - 1);
        }
        if (n == 2) {
            for (int i = 0; i < 2; ++i) p[i].face = p[i].x <= p[1 - i].x ? 1 : -1;
            if (p[0].x == p[1].x) p[1].face = -1;
        } else
            for (int i = 0; i < n; ++i) p[i].face = p[i].x * 2 <= M.w ? 1 : -1;  // 面朝场地中间
    }
    Game(const Config& c, std::shared_ptr<const Map> m, int skill0, int skill1, i64 seed, bool rec = false)
        : Game(c, std::move(m), std::array<int, MAXP>{skill0, skill1, 0, 0}.data(), seed, rec) {}

    bool alive(int j) const { return j >= 0 && j < n && p[j].st != S_KO && p[j].hp > 0; }
    // 收缩的墙：第 SHRINK_T 步起左右墙匀速往中间收，到第 STEPS 步时场地只剩 SHRINK_MIN 宽（居中）
    i64 wall_lo() const { return shrink_lo(cf, M().w, t); }
    i64 wall_hi() const { return M().w - wall_lo(); }
    i64 xmin() const { return wall_lo() + cf.half_w; }  // 脚底中点能到的最左
    i64 xmax() const { return wall_hi() - cf.half_w; }
    // 离 i 最近的活着的对手（水平距离 + 竖直距离；一样近取座位号小的）；没有 = -1
    int nearest(int i) const {
        int b = -1;
        i64 bd = 0;
        for (int j = 0; j < n; ++j)
            if (j != i && alive(j) && team(cf,i)!=team(cf,j)) {
                const i64 d = iabs(p[j].x - p[i].x) + iabs(p[j].y - p[i].y);
                if (b < 0 || d < bd) b = j, bd = d;
            }
        return b;
    }
    // j 现在能被 i 的攻击打到吗（活着、不是自己、不无敌）
    bool vict(int i, int j) const { return j != i && alive(j) && (cf.ff || team(cf,i)!=team(cf,j)) && !invul(p[j]); }

    const Map& M() const { return *map; }
    const MoveData& mv(int k) const { return cf.mv[k]; }

    void ev(const char* kind, i64 a = 0, i64 b = 0, i64 c = 0, i64 d = 0, i64 e = 0, i64 g = 0) {
        if (record) events.push_back({t, kind, a, b, c, d, e, g});
    }

    // ---------------------------------------------------------- 查询

    bool ground(const Player& P) const { return P.plat >= -1; }
    // 是否无敌（打不到、投不到、不踩雷）
    bool invul(const Player& P) const {
        if (P.inv > 0) return true;
        switch (P.st) {
            case S_DOWN: case S_GETUP: case S_THROWN: case S_THROWING: case S_COUNTER: case S_BURST: case S_KO:
            case S_LOCKED:
                return true;
            case S_DASH: return P.f <= cf.dash_inv;
            case S_SUPER: return P.f <= mv(M_XBLINK + P.skill).s || P.sub == 3;
            case S_SKILL: return P.skill == K_BLINK && P.f <= mv(M_BLINK).s;
            default: return false;
        }
    }
    // 不参与互相推开
    bool ghost(const Player& P) const {
        if (P.st == S_DASH && P.f <= cf.dash_inv) return true;
        if (P.st == S_SKILL && P.skill == K_BLINK && P.f <= mv(M_BLINK).s) return true;
        if (P.st == S_SUPER && (P.skill == K_BLINK || P.skill == K_RUSH) && P.sub >= 1) return true;
        return P.st == S_BURST || P.st == S_THROWN || P.st == S_THROWING || P.st == S_LOCKED || P.st == S_PULLED ||
               P.st == S_KO || P.st == S_DOWN;
    }
    // 架势：0 没有，1 普通架势（接近身攻击、反弹气功波），2 大招架势（另外接投技、锁链）
    int stance(const Player& P) const {
        if (P.skill != K_COUNTER) return 0;
        if (P.st == S_SKILL) {
            const MoveData& m = mv(M_COUNTER);
            if (P.f > m.s && P.f <= m.s + m.a) return 1;
        }
        if (P.st == S_SUPER) {
            const MoveData& m = mv(M_XCOUNTER);
            if (P.f > m.s && P.f <= m.s + m.a) return 2;
        }
        return 0;
    }
    bool guarding(const Player& P) const { return (P.st == S_GUARD || P.st == S_GSTUN) && ground(P); }
    i64 surface_y(i64 x, i64 y) const {  // 点 (x, y) 正下方（含脚下）最高的落脚面
        i64 best = 0;
        for (const Plat& q : M().plats)
            if (x >= q.x0 && x <= q.x1 && q.y <= y && q.y > best) best = q.y;
        return best;
    }

    // ---------------------------------------------------------- 状态

    // now = true：这一步就执行第 1 帧（收动作时）；false：下一步执行第 1 帧（结算命中时）
    void enter(Player& P, i64 st, i64 len, bool now) {
        P.st = st;
        P.f = now ? 1 : 0;
        P.len = len;
        P.sub = 0;
        P.hit = 0;
        P.aux = 0;
        P.aux2 = 0;
        P.lk = -1;
        P.tg = -1;
    }

    void add_obj(const Obj& x) {
        if (no < MAXOBJ) o[no++] = x;
    }
    void del_obj(int k) {
        for (int i = k; i + 1 < no; ++i) o[i] = o[i + 1];
        --no;
    }

    // ---------------------------------------------------------- 1 收动作

    bool can_cancel(const Player& P) const {
        const int m = attack_move(P.st);
        return m >= 0 && P.hit && P.f > mv(m).s;
    }
    bool skill_air_ok(int sk, bool super) const {
        if (super) return sk == K_BLINK || sk == K_CHAIN;
        return sk == K_BLINK || sk == K_WAVE || sk == K_CHAIN || sk == K_MINE;
    }

    void do_burst(int i) {
        Player& P = p[i];
        const int qi = alive(lasthit[i]) ? lasthit[i] : nearest(i);
        const Player& Q = p[qi < 0 ? i : qi];
        const i64 ox = P.x, oy = P.y;
        i64 dir = isign(P.x - Q.x);
        if (dir == 0) dir = -P.face;
        const i64 lo = xmin(), hi = xmax();
        i64 nx = P.x + dir * cf.burst_dist;
        if (nx < lo || nx > hi) {
            const i64 cl = iclamp(nx, lo, hi);
            if (iabs(cl - P.x) < cf.burst_dist / 2) nx = iclamp(Q.x - dir * cf.burst_dist, lo, hi);  // 背后是墙：闪到对手另一边
            else nx = cl;
        }
        P.en -= cf.en_bar;
        P.x = nx;
        P.vx = 0;
        P.vy = 0;
        P.combo = 0;
        P.kd = 0;
        P.inv = cf.burst_inv;
        // 落脚：原来在地上 / 平台上就落到新位置下面的落脚面；在空中就留在空中
        if (ground(P)) {
            const i64 sy = surface_y(P.x, P.y);
            P.y = sy;
            P.plat = -1;
            if (sy > 0)
                for (size_t k = 0; k < M().plats.size(); ++k)
                    if (M().plats[k].y == sy && P.x >= M().plats[k].x0 && P.x <= M().plats[k].x1) P.plat = (i64)k;
        }
        P.face = P.x <= Q.x ? 1 : -1;
        enter(P, S_BURST, cf.burst_t, true);
        ++sts[i].bursts;
        ev("BURST", i, ox, oy, P.x, P.y);
    }

    void start_jump(Player& P, int i, bool second) {
        P.vy = second ? cf.jump2_v : cf.jump_v;
        if (second) P.jumps = 1;
        else {
            P.jumps = 0;
            P.jt = 0;
        }
        P.plat = -2;
        ++sts[i].jumps;
        ev(second ? "JUMP2" : "JUMP", i, P.x, P.y);
    }

    void input(int i, Action a) {
        Player& P = p[i];
        if (P.st == S_KO || !a.ok) a = Action();
        const i64 mx = isign(a.mx), my = isign(a.my), fc = isign(a.face);
        i64 act = a.act;
        if (act < 0 || act >= NACT) act = 0;
        if (P.st == S_IDLE) P.aux = mx;
        // 替身
        if (act == A_BURST) {
            if ((P.st == S_HIT || P.st == S_AIRHIT || P.st == S_PULLED) && !P.kd && P.en >= cf.en_bar && P.combo >= 1 &&
                P.hp > 0)
                do_burst(i);
            return;
        }
        // 松开防御
        if (P.st == S_GUARD && act != A_GUARD) {
            enter(P, S_IDLE, 0, true);
            P.aux = mx;
        }
        const bool idle = P.st == S_IDLE, gr = ground(P);
        if ((P.st == S_IDLE || P.st == S_GUARD) && fc) P.face = fc;
        const bool canc = can_cancel(P);
        auto start = [&](i64 st, int m) {
            enter(P, st, mv(m).s + mv(m).a + mv(m).r, true);
            if (gr) P.vx = 0;
        };
        switch (act) {
            case A_GUARD:
                if (gr && (idle || P.st == S_GUARD) && P.st != S_GUARD) {
                    enter(P, S_GUARD, 0, true);
                    P.vx = 0;
                }
                break;
            case A_LIGHT:
                if (idle) {
                    if (gr) start(S_L1, M_L1);
                    else start(S_AIRL, M_AIRL);
                } else if (canc && P.st == S_L1) start(S_L2, M_L2);
                else if (canc && P.st == S_L2) start(S_L3, M_L3);
                break;
            case A_HEAVY:
                if (idle || (canc && (P.st == S_L1 || P.st == S_L2)) || (canc && P.st == S_AIRL)) {
                    if (gr) {
                        if (my > 0) start(S_UPPER, M_UPPER);
                        else start(S_HEAVY, M_HEAVY);
                    } else {
                        if (my < 0) start(S_SLAM, M_SLAM), P.len = 0;
                        else start(S_AIRH, M_AIRH);
                    }
                }
                break;
            case A_THROW:
                if ((idle || P.st == S_GUARD) && gr) {
                    start(S_THROW, M_THROW);
                    P.aux = mx ? mx : P.face;  // 投的方向
                }
                break;
            case A_DASH:
                if ((idle || P.st == S_GUARD) && gr && P.dcd == 0) {
                    enter(P, S_DASH, cf.dash_t, true);
                    P.aux = mx ? mx : P.face;
                    P.dcd = cf.dash_cd;
                    ++sts[i].dashes;
                    ev("DASH", i, P.aux);
                }
                break;
            case A_SKILL:
                if ((idle || P.st == S_GUARD || canc) && P.en >= cf.en_bar && P.scd == 0 && (gr || skill_air_ok((int)P.skill, false))) {
                    const MoveData& m = mv(M_BLINK + P.skill);
                    enter(P, S_SKILL, m.s + m.a + m.r, true);
                    if (gr) P.vx = 0;
                    P.en -= cf.en_bar;
                    P.scd = m.cd;
                    P.tg = nearest(i);
                    ++sts[i].skills;
                    ev("SKILL", i, P.skill);
                }
                break;
            case A_SUPER:
                if ((idle || P.st == S_GUARD || canc) && P.en >= 3 * cf.en_bar && (gr || skill_air_ok((int)P.skill, true))) {
                    const MoveData& m = mv(M_XBLINK + P.skill);
                    enter(P, S_SUPER, m.s + m.a + m.r, true);
                    P.vx = 0;
                    if (!gr) P.vy = 0;
                    P.en -= 3 * cf.en_bar;
                    P.tg = nearest(i);
                    ++sts[i].supers;
                    ev("SUPER", i, P.skill);
                }
                break;
            default: break;
        }
        // 跳 / 落下平台（只在没有出招时）
        if (act == A_NONE || act == A_GUARD) {
            if (P.st == S_IDLE && my > 0) {
                if (gr) {
                    enter(P, S_JUMPSQ, cf.jump_pre, true);
                    P.aux = mx;
                    P.vx = 0;
                } else if (!P.jumps && P.jt >= cf.jump2_gap) start_jump(P, i, true);
            } else if (P.st == S_IDLE && my < 0 && P.plat >= 0) {
                P.dropk = P.plat;
                P.dropt = cf.drop_t;
                P.plat = -2;
                P.vy = 0;
                P.y -= 1;
                ev("DROP", i, P.x, P.y);
            } else if (P.st == S_UPPER && P.hit == 1 && P.f > mv(M_UPPER).s + mv(M_UPPER).a && my > 0) {
                enter(P, S_IDLE, 0, true);  // 挑飞打中后可以跳起来追打
                start_jump(P, i, false);
            }
        }
    }

    // ---------------------------------------------------------- 2 本帧脚本

    i64 opp_side_x(const Player& Q, i64 dist, i64 side) const {  // 对手 side 一侧 dist 处（出界就换另一侧）
        i64 nx = Q.x + side * dist;
        if (nx < xmin() || nx > xmax()) nx = Q.x - side * dist;
        return iclamp(nx, xmin(), xmax());
    }
    void place_on(Player& P, i64 x, i64 y, i64 plat) {
        P.x = x;
        P.y = y;
        P.plat = plat;
        P.vx = 0;
        P.vy = 0;
    }

    struct Hit {
        int att, vic, m;
        i64 dmg, src;  // src = 攻击来源的 x（判正面用）
        int kind;      // 0 近身 1 飞行道具 2 地雷 / 地裂 3 大招一段 4 大招最后一段 5 锁链 6 光束一段 7 光束最后一段
        int obj;
    };
    std::vector<Hit> hits;

    void script(int i) {
        Player& P = p[i];
        if (P.st == S_KO) return;
        int qi = (P.st == S_PULLED) ? (int)P.lk : (alive((int)P.tg) ? (int)P.tg : nearest(i));
        if (P.st == S_THROWING) {
            qi = -1;
            for (int j = 0; j < n; ++j)
                if (p[j].st == S_THROWN && p[j].lk == i) qi = j;
        }
        if (qi < 0 || qi >= n) qi = i;  // 没有对手（不会发生在进行中的局里）：脚本里的对手当成自己，下面都有状态判断
        if ((P.st == S_SKILL || P.st == S_SUPER) && P.tg < 0 && qi != i) P.tg = qi;
        Player& Q = p[qi];
        if (P.st == S_JUMPSQ && P.f == P.len) {  // 下蹲最后一帧：离地
            const i64 dir = P.aux;
            enter(P, S_IDLE, 0, true);
            P.aux = dir;
            start_jump(P, i, false);
            P.vx = dir * cf.air_v;
            return;
        }
        if (qi == i && (P.st == S_SKILL || P.st == S_SUPER)) return;
        if (P.st == S_SKILL) script_skill(i, P, Q);
        else if (P.st == S_SUPER) script_super(i, P, Q);
        else if (P.st == S_THROWING) {
            // 摔人：被摔的人前半段被抓在身前，后半段飞到落点
            const MoveData& m = mv(M_THROW);
            const i64 half = m.rng / 2;
            if (Q.st == S_THROWN) {
                const i64 fx = iclamp(P.x + P.aux * m.v, xmin(), xmax());
                if (P.f <= half) {
                    Q.x = iclamp(P.x + P.aux * 500, xmin(), xmax());
                    Q.y = P.y + 300;
                } else {
                    const i64 k = P.f - half, nk = m.rng - half;
                    const i64 sx = iclamp(P.x + P.aux * 500, xmin(), xmax());
                    Q.x = sx + rdiv((fx - sx) * k, nk);
                    Q.y = P.y + 300 + rdiv(4 * 1200 * k * (nk - k), nk * nk);  // 抛物线，最高 1.5 米
                }
                Q.vx = Q.vy = 0;
                Q.plat = -2;
            }
        } else if (P.st == S_PULLED) {
            // 被锁链拉：每步最多 v，到了 aux 指定的位置
            const MoveData& m = mv(M_CHAIN);
            if (P.sub == 0 && qi != i) {
                const i64 tx = iclamp(Q.x + Q.face * 1000, xmin(), xmax()), ty = Q.y;
                const i64 dx = tx - P.x, dy = ty - P.y;
                const i64 sp = m.v + 100;
                P.x += iclamp(dx, -sp, sp);
                P.y += iclamp(dy, -sp, sp);
                P.vx = P.vy = 0;
                if (P.x == tx && P.y == ty) {
                    P.sub = 1;
                    P.plat = Q.plat;
                    P.face = -Q.face;
                    P.len = P.f + m.hs;
                    if (Q.st == S_SKILL && Q.skill == K_CHAIN) Q.len = Q.f + m.rh;
                    if (Q.st == S_SUPER && Q.skill == K_CHAIN) {
                        Q.sub = 3;
                        Q.aux2 = Q.f;
                    }
                } else P.plat = -2;
            }
        }
    }

    void script_skill(int i, Player& P, Player& Q) {
        const int sk = (int)P.skill;
        const MoveData& m = mv(M_BLINK + sk);
        if (P.sub <= 1) P.sub = P.f <= m.s ? 0 : (P.f <= m.s + m.a ? 1 : 2);
        switch (sk) {
            case K_BLINK:
                if (P.f <= m.s) {
                    P.vx = P.vy = 0;
                } else if (P.f == m.s + 1) {
                    if (m.x1 > 0 && iabs(Q.x - P.x) + iabs(Q.y - P.y) > m.x1) {  // 太远：瞬身落空，原地现身
                        ev("BLINK", i, P.x, P.y, P.x, P.y);
                        break;
                    }
                    const i64 nx = opp_side_x(Q, m.rng, -Q.face);
                    const i64 ox = P.x, oy = P.y;
                    place_on(P, nx, Q.y, ground(Q) ? Q.plat : -2);
                    if (ground(Q) && Q.plat >= 0) {
                        const Plat& q = M().plats[Q.plat];
                        if (P.x < q.x0 || P.x > q.x1) P.plat = -2;
                    }
                    if (P.plat == -2) P.jumps = 1;
                    P.face = P.x <= Q.x ? 1 : -1;
                    ev("BLINK", i, ox, oy, P.x, P.y);
                }
                break;
            case K_WAVE:
                if (P.f == m.s + 1) {
                    Obj w;
                    w.kind = O_WAVE;
                    w.owner = i;
                    w.x = iclamp(P.x + P.face * m.x0, wall_lo(), wall_hi());
                    w.y = P.y + m.y0;
                    w.vx = P.face * m.v;
                    add_obj(w);
                    ev("WAVE", i, w.x, w.y, w.vx);
                }
                break;
            case K_COUNTER: break;
            case K_RUSH:
                if (P.f > m.s && P.f <= m.s + m.a && P.hit == 0) P.vx = P.face * m.v;
                else P.vx = 0;
                break;
            case K_CHAIN:
                if (P.f == m.s + 1) {
                    Obj c;
                    c.kind = O_CHAIN;
                    c.owner = i;
                    c.x = iclamp(P.x + P.face * m.x0, wall_lo(), wall_hi());
                    c.y = P.y + m.y0;
                    c.vx = P.face * m.v;
                    c.arg = 0;
                    add_obj(c);
                    ev("CHAIN", i, c.x, c.y);
                }
                if (P.sub == 3 && Q.st != S_PULLED) {  // 被拉的人脱身了（替身）：直接收招
                    P.sub = 2;
                    if (P.len == 0) P.len = P.f + m.r;
                }
                break;
            case K_MINE:
                if (P.f == m.s + 1) {
                    // 已有 n 个就去掉最早的
                    int cnt = 0, first = -1;
                    for (int k = 0; k < no; ++k)
                        if (o[k].kind == O_MINE && o[k].owner == i) {
                            if (first < 0) first = k;
                            ++cnt;
                        }
                    if (cnt >= m.n && first >= 0) del_obj(first);
                    Obj w;
                    w.kind = O_MINE;
                    w.owner = i;
                    w.x = iclamp(P.x + P.face * 400, wall_lo() + 200, wall_hi() - 200);
                    w.y = ground(P) ? P.y : P.y;
                    w.vy = ground(P) ? 0 : -1;  // 空中放的雷往下掉
                    if (ground(P)) {  // 身前 0.4 米可能已经出了平台：落到下面
                        const i64 sy = surface_y(w.x, w.y);
                        if (sy != w.y) w.vy = -1;
                    }
                    add_obj(w);
                    ev("MINE", i, w.x, w.y);
                }
                break;
        }
    }

    void script_super(int i, Player& P, Player& Q) {
        const int sk = (int)P.skill;
        const int mk = M_XBLINK + sk;
        const MoveData& m = mv(mk);
        if (P.sub <= 1) P.sub = P.f <= m.s ? 0 : (P.f <= m.s + m.a ? 1 : 2);
        if (P.f <= m.s) {
            P.vx = 0;
            if (!ground(P)) P.vy = 0;
            return;
        }
        const bool can_lock = Q.hp > 0 && !invul(Q);
        switch (sk) {
            case K_BLINK:
                if (P.f == m.s + 1) {
                    if (can_lock && iabs(Q.x - P.x) <= m.rng) {
                        if (stance(Q)) {  // 架势接住第一刀
                            hits.push_back({i, (int)P.tg, mk, m.dmg, P.x, 3, -1});
                            P.sub = 2;
                            break;
                        }
                        enter(Q, S_LOCKED, 0, true);
                        Q.lk = i;
                        Q.vx = Q.vy = 0;
                        P.sub = 3;
                        P.aux = 0;
                        P.aux2 = P.f;
                    } else P.sub = 2;
                }
                if (P.sub == 3) {
                    P.vx = P.vy = 0;
                    if ((P.f - P.aux2) % m.gap == 0 && P.aux < m.n) {
                        const i64 side = (P.aux % 2 == 0) ? -Q.face : Q.face;
                        const i64 nx = opp_side_x(Q, 900, side);
                        P.x = nx;
                        P.y = Q.y;
                        P.plat = -2;
                        P.face = P.x <= Q.x ? 1 : -1;
                        ++P.aux;
                        hits.push_back({i, (int)P.tg, mk, m.dmg, P.x, P.aux >= m.n ? 4 : 3, -1});
                        ev("STRIKE", i, P.x, P.y, P.aux);
                        if (P.aux >= m.n) {
                            P.sub = 2;
                            P.len = P.f + m.r;
                        }
                    }
                }
                break;
            case K_WAVE:
                if (P.f == m.s + 1) {
                    Obj b;
                    b.kind = O_BEAM;
                    b.owner = i;
                    b.x = P.x + P.face * m.x0;
                    b.y = P.y + (m.y0 + m.y1) / 2;
                    b.arg = P.face > 0 ? wall_hi() : wall_lo();
                    b.vx = P.face;
                    add_obj(b);
                    ev("BEAM", i, b.x, b.y, b.arg);
                }
                break;
            case K_COUNTER: break;
            case K_RUSH:
                if (P.sub == 1) {
                    P.vx = P.face * m.v;
                    // 冲撞判定
                    if (can_lock && box_hit(P, Q, m.x0, m.x1, m.y0, m.y1)) {
                        if (stance(Q)) {
                            hits.push_back({i, (int)P.tg, mk, m.dmg, P.x, 3, -1});
                            P.sub = 2;
                            P.vx = 0;
                            break;
                        }
                        enter(Q, S_LOCKED, 0, true);
                        Q.lk = i;
                        Q.vx = Q.vy = 0;
                        P.sub = 3;
                        P.aux = 1;
                        P.aux2 = P.f;
                        P.vx = 0;
                        hits.push_back({i, (int)P.tg, mk, m.dmg, P.x, 3, -1});
                        ev("STRIKE", i, P.x, P.y, 1);
                    }
                } else if (P.sub == 3) {
                    P.vx = P.vy = 0;
                    if ((P.f - P.aux2) % m.gap == 0 && P.aux < m.n) {
                        const i64 nx = opp_side_x(Q, m.rng, P.x <= Q.x ? 1 : -1);  // 穿过去到另一边
                        P.x = nx;
                        P.face = P.x <= Q.x ? 1 : -1;
                        ++P.aux;
                        hits.push_back({i, (int)P.tg, mk, m.dmg, P.x, P.aux >= m.n ? 4 : 3, -1});
                        ev("STRIKE", i, P.x, P.y, P.aux);
                        if (P.aux >= m.n) {
                            P.sub = 2;
                            P.len = P.f + m.r;
                        }
                    }
                } else P.vx = 0;
                break;
            case K_CHAIN:
                if (P.f == m.s + 1) {
                    Obj c;
                    c.kind = O_CHAIN;
                    c.owner = i;
                    c.x = iclamp(P.x + P.face * m.x0, wall_lo(), wall_hi());
                    c.y = P.y + m.y0;
                    c.vx = P.face * m.v;
                    c.arg = 0;
                    c.vy = 1;  // 大招链
                    add_obj(c);
                    ev("CHAIN", i, c.x, c.y);
                }
                if (P.sub == 3) {
                    if ((P.f - P.aux2) % m.gap == 0 && P.aux < m.n) {
                        ++P.aux;
                        hits.push_back({i, (int)P.tg, mk, m.dmg, P.x, P.aux >= m.n ? 4 : 3, -1});
                        ev("STRIKE", i, P.x, P.y, P.aux);
                        if (P.aux >= m.n) {
                            P.sub = 2;
                            P.len = P.f + m.r;
                        }
                    }
                }
                break;
            case K_MINE:
                if (P.f == m.s + 1) {
                    // 先引爆自己所有地雷
                    for (int k = 0; k < no; ++k)
                        if (o[k].kind == O_MINE && o[k].owner == i) {
                            o[k].kind = O_BOOM;
                            o[k].age = 0;
                            o[k].arg = 1;  // 大招引爆：不必等生效
                        }
                }
                {
                    const i64 k = P.f - (m.s + 1);
                    if (k >= 0 && k % m.gap == 0 && k / m.gap < m.n) {
                        Obj e;
                        e.kind = O_ERUPT;
                        e.owner = i;
                        e.x = P.x + P.face * (m.x0 + (k / m.gap) * m.rng);
                        e.y = surface_y(P.x, P.y);
                        e.arg = k / m.gap;
                        if (e.x >= wall_lo() && e.x <= wall_hi()) add_obj(e);
                    }
                }
                break;
        }
    }

    // ---------------------------------------------------------- 3 移动

    void land(int i, Player& P, i64 k) {
        const bool was_air = P.plat == -2;
        P.plat = k;
        P.vy = 0;
        P.jumps = 0;
        P.jt = 0;
        if (!was_air) return;
        switch (P.st) {
            case S_AIRL: case S_AIRH: enter(P, S_LAND, cf.land_t, false); P.vx = 0; break;
            case S_SLAM: enter(P, S_LAND, mv(M_SLAM).r, false); P.vx = 0; ev("SLAMLAND", i, P.x, P.y); break;
            case S_AIRHIT:
                if (P.kd || P.f <= P.len) {
                    enter(P, S_DOWN, cf.down_t, false);
                    P.vx = 0;
                    P.kd = 0;
                    P.inv = 0;
                    ++sts[i].downs;
                    ev("DOWN", i, P.x, P.y);
                } else enter(P, S_IDLE, 0, false);
                break;
            case S_IDLE:
                if (cf.jump_land > 0) {
                    enter(P, S_LAND, cf.jump_land, false);
                    P.vx = 0;
                }
                ev("LAND", i, P.x, P.y);
                break;
            default: break;
        }
    }

    void physics(int i) {
        Player& P = p[i];
        const Map& Mp = M();
        if (P.st == S_LOCKED || (P.st == S_PULLED && P.sub == 0) || P.st == S_THROWN) return;
        // 被大招锁住时不动；被拉 / 被摔由脚本定位置
        const bool gr = ground(P);
        bool gravity = !gr;
        switch (P.st) {
            case S_IDLE:
                if (gr) {
                    const i64 mx = P.aux;
                    P.vx = mx == 0 ? 0 : mx * (mx == P.face ? cf.walk_v : cf.back_v);
                } else {
                    const i64 want = P.aux * cf.air_v;
                    P.vx += iclamp(want - P.vx, -cf.air_acc, cf.air_acc);
                }
                break;
            case S_DASH: P.vx = P.aux * cf.dash_v; break;
            case S_SLAM:
                if (P.f > mv(M_SLAM).s) {
                    P.vy = -mv(M_SLAM).v;
                    P.vx = P.face * 100;
                    gravity = false;
                } else {
                    P.vx = 0;
                    P.vy = 0;
                    gravity = false;
                }
                break;
            case S_SKILL:
                if (P.skill == K_BLINK && P.f <= mv(M_BLINK).s) gravity = false;
                if (P.skill == K_RUSH) break;  // 脚本给速度
                if (gr) P.vx = 0;
                break;
            case S_SUPER:
                if (P.f <= mv(M_XBLINK + P.skill).s || P.sub == 3) gravity = false;
                if (P.skill == K_BLINK && P.sub >= 1 && P.sub != 2) gravity = false;
                if (P.skill == K_RUSH && P.sub == 1) break;
                if (gr) P.vx = 0;
                break;
            case S_HIT: case S_GSTUN: case S_BREAK: case S_DOWN: case S_GETUP: case S_LAND: case S_GUARD:
            case S_THROW: case S_THROWING: case S_COUNTER: case S_BURST: case S_KO: case S_JUMPSQ:
            case S_L1: case S_L2: case S_L3: case S_HEAVY: case S_UPPER:
                if (gr) P.vx = isign(P.vx) * imax(0, iabs(P.vx) - cf.friction);
                if (P.st == S_BURST) gravity = false;
                break;
            default: break;
        }
        if (gravity) {
            const i64 g = (P.st == S_AIRHIT) ? cf.juggle_g : cf.grav;
            P.vy = imax(P.vy - g, -cf.fall_max);
        }
        const i64 py = P.y;
        P.x += P.vx;
        if (!gr || P.vy != 0) P.y += P.vy;
        // 墙、天花板
        if (P.x < xmin()) P.x = xmin(), P.vx = imax(P.vx, 0);
        if (P.x > xmax()) P.x = xmax(), P.vx = imin(P.vx, 0);
        if (P.y > Mp.h - cf.body_h) P.y = Mp.h - cf.body_h, P.vy = imin(P.vy, 0);
        // 走出平台边缘
        if (P.plat >= 0) {
            const Plat& q = Mp.plats[(size_t)P.plat];
            if (P.x < q.x0 || P.x > q.x1) {
                P.plat = -2;
                P.vy = 0;
                P.jumps = 0;
                P.jt = 0;
            }
        }
        if (P.plat == -2) {
            if (P.dropt > 0) --P.dropt;
            if (P.vy <= 0) {
                i64 best = -1, by = -1;
                if (P.y <= 0) best = -1, by = 0;
                for (size_t k = 0; k < Mp.plats.size(); ++k) {
                    const Plat& q = Mp.plats[k];
                    if ((i64)k == P.dropk && P.dropt > 0) continue;
                    if (P.x >= q.x0 && P.x <= q.x1 && py >= q.y && P.y <= q.y && q.y > by) {
                        best = (i64)k;
                        by = q.y;
                    }
                }
                if (by >= 0) {
                    P.y = by;
                    land(i, P, best);
                }
            }
        }
        if (P.plat == -2) ++P.jt;
    }

    void push_pair(Player& A, Player& B) {
        if (ghost(A) || ghost(B)) return;
        if (iabs(A.y - B.y) >= cf.body_h) return;
        const i64 dx = B.x - A.x;
        const i64 need = 2 * cf.half_w;
        if (iabs(dx) >= need) return;
        i64 dir = isign(dx);
        if (dir == 0) dir = A.face == 1 ? -1 : 1;  // 重合：座位号小的往自己背后让
        const i64 over = need - iabs(dx);
        const i64 ha = over / 2, hb = over - ha;
        A.x -= dir * ha;
        B.x += dir * hb;
        const i64 lo = xmin(), hi = xmax();
        if (A.x < lo || A.x > hi) {  // 被挤到墙上：贴墙的不动，另一个让开
            A.x = iclamp(A.x, lo, hi);
            B.x = A.x + dir * need;
        }
        if (B.x < lo || B.x > hi) {
            B.x = iclamp(B.x, lo, hi);
            A.x = B.x - dir * need;
        }
        A.x = iclamp(A.x, lo, hi);
        B.x = iclamp(B.x, lo, hi);
    }
    void push_apart() {  // 两两推开（按座位号顺序）
        for (int a = 0; a < n; ++a)
            for (int b = a + 1; b < n; ++b) push_pair(p[a], p[b]);
    }

    // ---------------------------------------------------------- 判定

    // 攻击方 P 身前判定框（x0..x1 朝向为正，y0..y1 从脚底算）和 Q 的身体相交？
    bool box_hit(const Player& P, const Player& Q, i64 x0, i64 x1, i64 y0, i64 y1) const {
        i64 ax0 = P.x + P.face * x0, ax1 = P.x + P.face * x1;
        if (ax0 > ax1) std::swap(ax0, ax1);
        const i64 ay0 = P.y + y0, ay1 = P.y + y1;
        const i64 bx0 = Q.x - cf.half_w, bx1 = Q.x + cf.half_w, by0 = Q.y, by1 = Q.y + cf.body_h;
        return ax0 <= bx1 && bx0 <= ax1 && ay0 <= by1 && by0 <= ay1;
    }
    bool rect_hit(const Player& Q, i64 x0, i64 x1, i64 y0, i64 y1) const {
        if (x0 > x1) std::swap(x0, x1);
        return x0 <= Q.x + cf.half_w && Q.x - cf.half_w <= x1 && y0 <= Q.y + cf.body_h && Q.y <= y1;
    }

    void objects() {
        for (int k = 0; k < no; ++k) {
            Obj& w = o[k];
            const int i = (int)w.owner;
            Player& A = p[i];
            ++w.age;
            switch (w.kind) {
                case O_WAVE: {
                    const MoveData& m = mv(M_WAVE);
                    w.x += w.vx;
                    if (w.x < wall_lo() || w.x > wall_hi()) {
                        ev("WAVEEND", i, w.x, w.y);
                        del_obj(k--);
                        continue;
                    }
                    // 两个不同主人的气功波相撞：一起消失
                    bool gone = false;
                    for (int j = 0; j < no; ++j)
                        if (j != k && o[j].kind == O_WAVE && o[j].owner != w.owner && (cf.ff || team(cf,(int)o[j].owner)!=team(cf,i)) && iabs(o[j].x - w.x) <= 2 * m.rng &&
                            iabs(o[j].y - w.y) <= 2 * m.rng) {
                            ev("CLASH", w.x, w.y, o[j].x, o[j].y);
                            const int a = imin(j, k), b = imax(j, k);
                            del_obj(b);
                            del_obj(a);
                            k = a - 1;
                            gone = true;
                            break;
                        }
                    if (gone) continue;
                    // 打中：碰到的人里离发出方向最近的那个
                    int vj = -1;
                    i64 vd = 0;
                    for (int j = 0; j < n; ++j)
                        if (vict(i, j) && rect_hit(p[j], w.x - m.rng, w.x + m.rng, w.y - m.rng, w.y + m.rng)) {
                            const i64 d = iabs(p[j].x - (w.x - w.vx));
                            if (vj < 0 || d < vd) vj = j, vd = d;
                        }
                    if (vj >= 0) {
                        Player& Q = p[vj];
                        if (stance(Q)) {  // 反弹
                            w.owner = vj;
                            w.vx = -w.vx;
                            w.age = 0;
                            ++sts[vj].counters;
                            ev("REFLECT", vj, w.x, w.y);
                            enter(Q, S_COUNTER, mv(M_COUNTER).rh / 2, false);
                            continue;
                        }
                        hits.push_back({i, vj, M_WAVE, m.dmg, w.x - w.vx, 1, -1});
                        del_obj(k--);
                        continue;
                    }
                    break;
                }
                case O_BEAM: {
                    const MoveData& m = mv(M_XWAVE);
                    if (A.st != S_SUPER || A.skill != K_WAVE || A.sub != 1) {
                        ev("BEAMEND", i);
                        del_obj(k--);
                        continue;
                    }
                    w.x = A.x + A.face * m.x0;
                    w.y = A.y + (m.y0 + m.y1) / 2;
                    const i64 tick = A.f - (m.s + 1);
                    if (tick % m.gap == 0 && tick / m.gap < m.n)
                        for (int j = 0; j < n; ++j)
                            if (vict(i, j) && rect_hit(p[j], w.x, w.arg, A.y + m.y0, A.y + m.y1))
                                hits.push_back({i, j, M_XWAVE, m.dmg, A.x, tick / m.gap + 1 >= m.n ? 7 : 6, -1});
                    break;
                }
                case O_CHAIN: {
                    const bool sup = w.vy == 1;
                    const MoveData& m = mv(sup ? M_XCHAIN : M_CHAIN);
                    const bool on = sup ? (A.st == S_SUPER && A.skill == K_CHAIN) : (A.st == S_SKILL && A.skill == K_CHAIN);
                    if (!on) {
                        del_obj(k--);
                        continue;
                    }
                    if (w.arg == 0) {  // 伸出去：碰到的人里离施放者最近的那个
                        w.x += w.vx;
                        w.y = A.y + m.y0;
                        const i64 out = iabs(w.x - A.x);
                        int vj = -1;
                        i64 vd = 0;
                        for (int j = 0; j < n; ++j)
                            if (vict(i, j) && rect_hit(p[j], w.x - 300, w.x + 300, w.y - 600, w.y + 600)) {
                                const i64 d = iabs(p[j].x - A.x);
                                if (vj < 0 || d < vd) vj = j, vd = d;
                            }
                        if (vj >= 0) {
                            Player& Q = p[vj];
                            if (stance(Q) == 2) {
                                hits.push_back({i, vj, sup ? M_XCHAIN : M_CHAIN, 0, A.x, 5, -1});
                                del_obj(k--);
                                continue;
                            }
                            w.arg = 1;
                            A.tg = vj;
                            if (sup) {
                                enter(Q, S_LOCKED, 0, false);
                                Q.lk = i;
                                Q.vx = Q.vy = 0;
                                A.sub = 3;
                                A.aux = 0;
                                A.aux2 = A.f;
                                A.len = 0;
                            } else {
                                hits.push_back({i, vj, M_CHAIN, m.dmg, A.x, 5, -1});
                                A.sub = 3;
                                A.len = 0;
                            }
                            ev("CATCH", i, vj, Q.x, Q.y);
                        } else if (out >= m.rng || w.x <= wall_lo() || w.x >= wall_hi() || A.f >= m.s + m.a) {
                            ev("CHAINEND", i, w.x, w.y);
                            del_obj(k--);
                            continue;
                        }
                    } else {  // 拉人中：链头跟着被拉的人
                        if (A.tg < 0 || A.tg >= n) {
                            del_obj(k--);
                            continue;
                        }
                        Player& Q = p[A.tg];
                        w.x = Q.x;
                        w.y = Q.y + 1100;
                        if (sup) {
                            // 大招：一路拉到身前
                            const i64 tx = iclamp(A.x + A.face * 1000, xmin(), xmax()), ty = A.y;
                            if (A.sub == 3 && A.aux == 0 && (Q.x != tx || Q.y != ty)) {
                                Q.x += iclamp(tx - Q.x, -m.v, m.v);
                                Q.y += iclamp(ty - Q.y, -m.v, m.v);
                                Q.plat = -2;
                                if (Q.x == tx && Q.y == ty) {
                                    Q.plat = A.plat;
                                    A.aux2 = A.f;  // 到了：从下一段开始打
                                } else A.aux2 = A.f + 2;
                            }
                            if (A.sub != 3) {
                                del_obj(k--);
                                continue;
                            }
                        } else if (Q.st != S_PULLED || Q.sub == 1) {
                            del_obj(k--);
                            continue;
                        }
                    }
                    break;
                }
                case O_MINE: {
                    const MoveData& m = mv(M_MINE);
                    if (w.vy != 0) {  // 下落中
                        w.vy = imax(w.vy - cf.grav, -cf.fall_max);
                        const i64 ny = w.y + w.vy;
                        const i64 sy = surface_y(w.x, w.y);
                        if (ny <= sy) {
                            w.y = sy;
                            w.vy = 0;
                        } else w.y = ny;
                    }
                    w.arg = (w.age >= m.v && w.vy == 0) ? 1 : 0;
                    if (w.age > 600) {
                        del_obj(k--);
                        continue;
                    }
                    if (!w.arg) break;
                    bool boom = false;
                    for (int j = 0; j < n; ++j)
                        if (vict(i, j) && iabs(p[j].x - w.x) <= m.rng && p[j].y >= w.y - 100 && p[j].y <= w.y + 500) boom = true;
                    if (boom) {  // 有人踩到：炸到范围里所有人
                        for (int j = 0; j < n; ++j)
                            if (vict(i, j) && iabs(p[j].x - w.x) <= m.rng && p[j].y >= w.y - 100 && p[j].y <= w.y + 500)
                                hits.push_back({i, j, M_MINE, m.dmg, w.x, 2, -1});
                        ev("BOOM", i, w.x, w.y);
                        w.kind = O_BOOM;
                        w.age = 0;
                        w.arg = 0;
                        continue;
                    }
                    break;
                }
                case O_BOOM: {
                    // 爆炸残影（显示用 8 步）；大招引爆的在第 1 步判定
                    if (w.age == 1 && w.arg == 1) {
                        const MoveData& m = mv(M_MINE);
                        for (int j = 0; j < n; ++j)
                            if (vict(i, j) && iabs(p[j].x - w.x) <= m.rng + 700 && p[j].y >= w.y - 300 && p[j].y <= w.y + 1500)
                                hits.push_back({i, j, M_MINE, m.dmg, w.x, 2, -1});
                        ev("BOOM", i, w.x, w.y);
                    }
                    if (w.age >= 8) {
                        del_obj(k--);
                        continue;
                    }
                    break;
                }
                case O_ERUPT: {
                    const MoveData& m = mv(M_XMINE);
                    if (w.age == 1)
                        for (int j = 0; j < n; ++j)
                            if (vict(i, j) && iabs(p[j].x - w.x) <= m.x1 && p[j].y >= w.y - 200 && p[j].y <= w.y + m.y1)
                                hits.push_back({i, j, M_XMINE, m.dmg, w.x, 2, -1});
                    if (w.age == 1) ev("ERUPT", i, w.x, w.y, w.arg);
                    if (w.age >= 8) {
                        del_obj(k--);
                        continue;
                    }
                    break;
                }
                default: break;
            }
        }
    }

    void melee(int i) {
        Player& P = p[i];
        if (!alive(i)) return;
        const int mk = attack_move(P.st);
        if (mk >= 0) {
            const MoveData& m = mv(mk);
            const bool active = P.st == S_SLAM ? P.f > m.s : (P.f > m.s && P.f <= m.s + m.a);
            if (!active || P.hit != 0) return;
            for (int j = 0; j < n; ++j) {  // 一招可以同时打中几个人
                const Player& Q = p[j];
                // 挑飞（UPPER）出招到判定结束前不吃空中攻击（对空）
                const bool aa = Q.st == S_UPPER && Q.f <= mv(M_UPPER).s + mv(M_UPPER).a && P.plat == -2;
                if (vict(i, j) && !aa && box_hit(P, Q, m.x0, m.x1, m.y0, m.y1)) hits.push_back({i, j, mk, m.dmg, P.x, 0, -1});
            }
        } else if (P.st == S_SKILL && P.skill == K_RUSH) {
            const MoveData& m = mv(M_RUSH);
            if (P.f > m.s && P.f <= m.s + m.a && P.hit == 0)
                for (int j = 0; j < n; ++j)
                    if (vict(i, j) && box_hit(P, p[j], m.x0, m.x1, m.y0, m.y1)) hits.push_back({i, j, M_RUSH, m.dmg, P.x, 0, -1});
        } else if (P.st == S_THROW) {
            const MoveData& m = mv(M_THROW);
            if (P.f == m.s + 1) {
                // 投得到：贴身、都在同一高度的落脚面上、对方没在出招 / 挨打 / 无敌（架势反击的架势可以投）；几个人都够得着投最近的
                int vj = -1;
                i64 vd = 0;
                for (int j = 0; j < n; ++j) {
                    const Player& Q = p[j];
                    const bool reach = iabs(Q.x - P.x) <= m.x1 && iabs(Q.y - P.y) <= 300 && ground(P) && ground(Q);
                    const bool tstate = Q.st == S_IDLE || Q.st == S_GUARD || Q.st == S_LAND || Q.st == S_BREAK ||
                                        Q.st == S_DASH || Q.st == S_JUMPSQ || stance(Q) != 0;
                    if (vict(i, j) && reach && tstate && Q.tprot == 0 && (vj < 0 || iabs(Q.x - P.x) < vd)) vj = j, vd = iabs(Q.x - P.x);
                }
                if (vj >= 0) hits.push_back({i, vj, M_THROW, m.dmg, P.x, 8, -1});
                else ev("WHIFF", i, M_THROW);
            }
        }
    }

    // ---------------------------------------------------------- 结算

    void counter_strike(int c, int a, bool sup) {
        // c 的架势接住了 a 的攻击：c 反击 a
        Player& C = p[c];
        Player& A = p[a];
        const int mk = sup ? M_XCOUNTER : M_COUNTER;
        const MoveData& m = mv(mk);
        ++sts[c].counters;
        ev("COUNTER", c, a, mk);
        enter(C, S_COUNTER, m.rh, false);
        C.vx = 0;
        // 反击：瞬到对手面前
        C.face = C.x <= A.x ? 1 : -1;
        if (iabs(A.x - C.x) > 1500 && ground(A)) {
            C.x = iclamp(A.x - C.face * 900, xmin(), xmax());
            C.y = A.y;
            C.plat = A.plat;
        }
        if (A.st == S_SUPER) A.sub = 2;
        apply(c, a, mk, m.dmg, C.x, sup ? 4 : 9, true);
    }

    // kind: 0 近身 1 飞行道具 2 地雷 / 地裂 3 大招一段 4 大招最后一段 5 锁链 6 光束一段 7 光束最后一段 8 投 9 反击
    void apply(int i, int j, int mk, i64 base, i64 src, int kind, bool forced = false) {
        Player& A = p[i];
        Player& V = p[j];
        const MoveData& m = mv(mk);
        if (V.hp <= 0 || (!cf.ff && team(cf,i)==team(cf,j))) return;
        const bool sup = (kind == 3 || kind == 4 || kind == 6 || kind == 7 || mk == M_XMINE || mk == M_XCOUNTER);
        // 架势
        if (!forced) {
            const int stn = stance(V);
            if (stn && (kind == 0 || kind == 3 || kind == 4 || (stn == 2 && (kind == 5 || kind == 8)))) {
                if (A.st == S_SUPER && A.sub == 3) {
                    A.sub = 2;
                    A.len = A.f + mv(M_XBLINK + A.skill).r;
                }
                counter_strike(j, i, stn == 2);
                return;
            }
        }
        // 投
        if (kind == 8) {
            if (base == 0) return;
            const i64 dir = A.aux;
            enter(A, S_THROWING, m.rng, false);
            A.aux = dir;
            enter(V, S_THROWN, m.rng, false);
            V.lk = i;
            lasthit[j] = i;
            V.combo = 0;
            V.hp = imax(0, V.hp - base);
            A.en = imin(cf.en_max, A.en + base * cf.en_hit / 100);
            V.en = imin(cf.en_max, V.en + base * cf.en_hurt / 100);
            sts[i].dmg += base;
            ++sts[i].throws;
            ++sts[i].mv_hit[M_THROW];
            ev("THROW", i, j, base, V.x, V.y + 1000);
            return;
        }
        // 防御
        const bool blockable = kind == 0 || kind == 1;
        const i64 side = isign(src - V.x);
        const bool front = side == 0 || side == V.face;
        if (blockable && guarding(V) && front) {
            const i64 chip = base * cf.chip / 100;
            V.hp = imax(0, V.hp - chip);
            if (chip > 0) lasthit[j] = i;
            V.gd -= m.gd;
            A.en = imin(cf.en_max, A.en + cf.en_block / 2);
            V.en = imin(cf.en_max, V.en + cf.en_block);
            if (kind == 0) A.hit = 2;
            ++sts[i].mv_blk[mk];
            ++sts[i].blocked;
            ++sts[j].blocks;
            sts[i].dmg += chip;
            const i64 dir = isign(V.x - src) ? isign(V.x - src) : -V.face;
            if (V.gd <= 0) {
                V.gd = 0;
                enter(V, S_BREAK, cf.break_t, false);
                V.vx = dir * 100;
                ++sts[i].breaks;
                ev("BREAK", j, V.x, V.y);
            } else {
                enter(V, S_GSTUN, m.bs, false);
                V.vx = dir * (m.kbx / 2 + 40);
            }
            if (kind == 0 && A.st == S_SKILL && A.skill == K_RUSH) {
                A.hit = 2;
                A.len = A.f + m.rb;
                A.vx = 0;
            }
            ev("BLOCK", i, j, mk, chip, (A.x + V.x) / 2, V.y + 1100);
            return;
        }
        // 命中
        ++V.combo;
        i64 sc = 100 - cf.scale_step * (V.combo - 1);
        sc = imax(sc, sup ? cf.super_min : cf.scale_min);
        if (sc > 100) sc = 100;
        const i64 dmg = rdiv(base * sc, 100);
        V.hp = imax(0, V.hp - dmg);
        lasthit[j] = i;
        if (!sup) A.en = imin(cf.en_max, A.en + dmg * cf.en_hit / 100);
        V.en = imin(cf.en_max, V.en + dmg * cf.en_hurt / 100);
        sts[i].dmg += dmg;
        ++sts[i].hits;
        ++sts[i].mv_hit[mk];
        if (sup) ++sts[i].super_hits;
        if (V.combo > sts[i].max_combo) sts[i].max_combo = V.combo;
        if (kind == 0) A.hit = 1;
        if (A.st == S_SKILL && A.skill == K_RUSH && kind == 0) {
            A.hit = 1;
            A.len = A.f + m.rh;
            A.vx = 0;
        }
        const i64 dir = isign(V.x - src) ? isign(V.x - src) : (A.face);
        ev("HIT", i, j, mk, dmg, (A.x + V.x) / 2, V.y + 1100);
        if (kind == 3 || kind == 6) {  // 大招中间几段：锁住 / 原地硬直
            if (V.st != S_LOCKED) {
                if (ground(V)) enter(V, S_HIT, m.hs ? m.hs : 8, false);
                else {
                    enter(V, S_AIRHIT, m.ahs ? m.ahs : 10, false);
                    V.vy = imax(V.vy, 80);
                }
                V.vx = 0;
            }
            return;
        }
        if (kind == 5) {  // 锁链：拉过来
            enter(V, S_PULLED, 0, false);
            V.lk = i;
            V.vx = V.vy = 0;
            V.plat = -2;
            return;
        }
        // 击退 / 击飞
        const bool forced_kd = V.combo >= cf.combo_max && kind != 3 && kind != 6;
        const bool launch = m.kby > 0 && (m.kd || !ground(V) || m.kby >= 400);
        if (forced_kd || kind == 4 || kind == 7 || (m.kd && launch) || !ground(V) || mk == M_UPPER || mk == M_MINE ||
            mk == M_XMINE) {
            enter(V, S_AIRHIT, m.ahs, false);
            V.vx = dir * m.kbx;
            V.vy = imax(m.kby, ground(V) ? 200 : 120);
            if (!ground(V) && m.kby == 0) V.vy = 120;
            V.plat = -2;
            V.kd = (m.kd || forced_kd || kind == 4 || kind == 7) ? 1 : 0;
            if (forced_kd) {
                V.kd = 1;
                V.inv = 90;  // 强制倒地：落地前打不到
                V.vy = imax(V.vy, 300);
                ev("FORCEDOWN", j);
            }
            if (mk == M_UPPER) V.kd = 1;
        } else {
            enter(V, S_HIT, m.hs, false);
            V.vx = dir * m.kbx;
        }
    }

    void resolve() {
        // 投技先于其他：同一步里被投的人如果也被打中，按打中算（投技打不到正在出招的人，这里只处理互投）
        for (size_t k = 0; k < hits.size(); ++k) {
            const Hit& h = hits[k];
            apply(h.att, h.vic, h.m, h.dmg, h.src, h.kind);
        }
        hits.clear();
    }

    // ---------------------------------------------------------- 4 计时

    void tick(int i) {
        Player& P = p[i];
        if (P.st == S_KO) return;
        ++P.f;
        if (P.len > 0 && P.f > P.len) {
            switch (P.st) {
                case S_DOWN: enter(P, S_GETUP, cf.getup_t, false); P.f = 1; break;
                case S_GETUP: enter(P, S_IDLE, 0, false); P.f = 1; P.tprot = cf.tprot_t; break;
                case S_BREAK: enter(P, S_IDLE, 0, false); P.f = 1; P.gd = cf.guard_max; break;
                case S_THROWN:
                    enter(P, S_DOWN, cf.down_t, false);
                    P.f = 1;
                    {
                        const i64 sy = surface_y(P.x, P.y + 1);
                        P.y = sy;
                        P.plat = -1;
                        for (size_t k = 0; k < M().plats.size(); ++k)
                            if (M().plats[k].y == sy && sy > 0 && P.x >= M().plats[k].x0 && P.x <= M().plats[k].x1) P.plat = (i64)k;
                    }
                    ++sts[i].downs;
                    ev("DOWN", i, P.x, P.y);
                    break;
                case S_AIRHIT:
                    if (P.kd) {
                        P.len = 0;  // 落地前一直浮空
                    } else {
                        enter(P, S_IDLE, 0, false);
                        P.f = 1;
                    }
                    break;
                default: enter(P, S_IDLE, 0, false); P.f = 1; break;
            }
        }
        // 被锁的人：攻击方不再锁住（被反击、大招结束）就放开
        const int h = (int)P.lk;
        const bool held_super = h >= 0 && h < n && p[h].st == S_SUPER && p[h].sub == 3 && p[h].tg == i;
        const bool held_chain = h >= 0 && h < n && p[h].st == S_SKILL && p[h].skill == K_CHAIN;
        if (P.st == S_LOCKED && !held_super) {
            enter(P, S_AIRHIT, 20, false);
            P.f = 1;
            P.kd = 1;
            P.plat = -2;
            P.vy = 200;
        }
        if (P.st == S_PULLED && P.sub == 0 && !held_chain) {
            enter(P, S_IDLE, 0, false);
            P.f = 1;
            P.plat = -2;
        }
        if (!hurt_state(P.st)) P.combo = 0;
        if (P.dcd > 0) --P.dcd;
        if (P.scd > 0) --P.scd;
        if (P.inv > 0 && !(P.kd && P.st == S_AIRHIT)) --P.inv;
        if (P.tprot > 0) --P.tprot;
        if (P.st != S_GUARD && P.st != S_GSTUN && P.st != S_BREAK) P.gd = imin(cf.guard_max, P.gd + cf.guard_regen);
        P.en = imin(cf.en_max, P.en + cf.en_tick);
        if (P.plat >= 0) ++sts[i].plat_steps;
        if (P.plat == -2) ++sts[i].air_steps;
        if (P.st == S_GUARD) ++sts[i].guard_steps;
        if (P.en >= 3 * cf.en_bar) ++sts[i].full_steps;
    }

    // ---------------------------------------------------------- 一步

    void snap_push() {
        if (!keep_hist) return;
        Snap s;
        for (int i = 0; i < n; ++i) s.p[i] = p[i];
        s.no = no;
        for (int k = 0; k < no; ++k) s.o[k] = o[k];
        hist.push_back(s);
        const size_t keep = (size_t)cf.delay + 2;
        if (hist.size() > keep * 4) hist.erase(hist.begin(), hist.end() - (long)keep);
    }
    const Snap& snap_at(i64 tt) const {  // 第 tt 步开始时的状态（需要 keep_hist）
        const i64 last = t;  // hist.back() 是第 t 步开始时
        i64 back = last - tt;
        if (back < 0) back = 0;
        if (back >= (i64)hist.size()) back = (i64)hist.size() - 1;
        return hist[hist.size() - 1 - (size_t)back];
    }

    void step(const Action* a) {
        if (over) return;
        if(keep_hist) for(int i=0;i<n;i++){
            last_act[i]=alive(i) && a[i].ok ? a[i] : Action();
            if(!last_act[i].msg.valid(cf,i)) last_act[i].msg={};
        }
        for (int i = 0; i < n; ++i) input(i, a[i]);
        for (int i = 0; i < n; ++i) script(i);
        for (int i = 0; i < n; ++i) physics(i);
        push_apart();
        for (int i = 0; i < n; ++i) p[i].x = iclamp(p[i].x, xmin(), xmax());  // 墙收进来：人被推着走
        for (int k = 0; k < no; ++k)
            if (o[k].kind == O_MINE && (o[k].x < wall_lo() || o[k].x > wall_hi())) del_obj(k--);
        objects();
        for (int i = 0; i < n; ++i) melee(i);
        resolve();
        for (int i = 0; i < n; ++i) tick(i);
        ++t;
        // 这一步被打倒的人（同一步可能几个）
        for (int i = 0; i < n; ++i)
            if (p[i].hp <= 0 && p[i].st != S_KO) {
                enter(p[i], S_KO, 0, true);
                dead_t[i] = t;
                killer[i] = (lasthit[i] >= 0 && lasthit[i] != i) ? lasthit[i] : -1;
                if (killer[i] >= 0) ++sts[killer[i]].kills;
                ev("KO", i, p[i].x, p[i].y, killer[i]);
                for (int k = 0; k < no; ++k)  // 倒下的人的地雷、飞行道具一起消失
                    if (o[k].owner == i && (o[k].kind == O_MINE || o[k].kind == O_WAVE)) del_obj(k--);
            }
        if(cf.mode==2){
            i64 hp[MAXP]={};
            int live=0;
            for(int i=0;i<n;i++) if(alive(i)){
                auto& total=hp[team(cf,i)];
                if(!total) ++live;
                total+=p[i].hp;
            }
            if(live<=1 || t>=cf.steps){
                over=true;
                reason=live>1 ? 2 : live ? 1 : 3;
                winner_team=winner=-1;
                i64 best=0;
                for(int k=0;k<n;k++) {
                    if(hp[k]>best){best=hp[k];winner_team=k;}
                    else if(hp[k]==best) winner_team=-1;
                }
                // 旧 winner 始终是唯一胜者座号，多个获胜者只填胜队。
                for(int i=0;i<n;i++) if(alive(i) && team(cf,i)==winner_team){
                    if(winner!=-1){winner=-1;break;}
                    winner=i;
                }
                if(reason==2) ev("TIME",winner);
            }
            snap_push();
            return;
        }
        int nal = 0, last = -1;
        for (int i = 0; i < n; ++i)
            if (alive(i)) ++nal, last = i;
        if (nal <= 1) {
            over = true;
            winner = nal == 1 ? last : -1;
            reason = nal == 1 ? 1 : 3;
        } else if (t >= cf.steps) {
            over = true;
            reason = 2;
            // 时间到：活着的人里血最多的赢，并列 = 没有唯一胜者（-1）
            i64 best = -1;
            int cntb = 0;
            winner = -1;
            for (int i = 0; i < n; ++i)
                if (alive(i)) {
                    if (p[i].hp > best) best = p[i].hp, winner = i, cntb = 1;
                    else if (p[i].hp == best) ++cntb;
                }
            if (cntb > 1) winner = -1;
            ev("TIME", winner);
        }
        snap_push();
    }

    // 名次（1 起）：没倒的比倒下的好；没倒的按剩余血量，倒下的按倒下得晚；一样的并列（取好的名次）
    void ranks(int* rk) const {
        auto key = [&](int i) -> i64 { return alive(i) ? (i64)4000000000LL + p[i].hp : dead_t[i]; };
        for (int i = 0; i < n; ++i) {
            rk[i] = 1;
            for (int j = 0; j < n; ++j)
                if (key(j) > key(i)) ++rk[i];
        }
    }

    // 局面摘要（确定性检查用：同样的输入，摘要逐位相同）
    std::string digest() const {
        u64 h = 1469598103934665603ULL;
        auto mix = [&](i64 v) {
            h ^= (u64)v;
            h *= 1099511628211ULL;
        };
        mix(t);
        for (int i = 0; i < n; ++i) {
            i64 v[P_FIELDS];
            player_fields(p[i], v);
            for (int k = 0; k < P_FIELDS; ++k) mix(v[k]);
        }
        for (int k = 0; k < no; ++k) {
            mix(o[k].kind), mix(o[k].owner), mix(o[k].x), mix(o[k].y), mix(o[k].vx), mix(o[k].vy), mix(o[k].age), mix(o[k].arg);
        }
        char buf[24];
        std::snprintf(buf, sizeof buf, "%016llx", (unsigned long long)h);
        return buf;
    }

    // 开局（裁判用）：存第 0 步开始时的状态
    void begin() {
        hist.clear();
        snap_push();
    }

    inline Game(const GameInfo& gi, const struct Obs& ob);
};

// ------------------------------------------------------------------ 观察、协议

struct GameInfo {
    int api=1;
    std::string name[MAXP]; // 只用于展示
    Config cf;
    std::shared_ptr<const Map> map;
    int seat = 0;
    int n = 2;                       // 人数 2..6（= nplayers(cf)）
    int skill[MAXP] = {0, 0, 0, 0};  // 每人所带技能
    i64 step_ms = 10, first_ms = 1000;
    const Map& M() const { return *map; }
    int me() const { return seat; }
    bool ffa() const { return cf.mode==1; }
    int boss() const {return cf.mode==2 ? (int)cf.boss : -1;}
    int team_of(int i) const {return team(cf,i);}
    i64 initial_hp(int i) const {return fight::initial_hp(cf,i);}
    i64 max_hp(int i) const {return fight::max_hp(cf,i);}
};

struct Obs {
    bool grouped=false;
    int side[MAXP]={0,1,2,3,4,5};
    Message inbox[MAXP]{};
    bool ally(int i) const {return side[i]==side[seat];}
    i64 t = 0;
    int seat = 0;
    int n = 2;
    Player p[MAXP];         // 自己和队友是当前状态，敌人延迟 DELAY 步
    std::vector<Obj> objs;  // 按物件归属使用己方当前、敌方延迟状态
    const Player& me() const { return p[seat]; }
    bool alive(int j) const { return j >= 0 && j < n && p[j].st != S_KO && p[j].hp > 0; }
    // 离我最近的活着的对手（看到的位置；水平 + 竖直距离；一样近取座位号小的）；没有 = -1。一对一就是对手
    int nearest() const {
        int b = -1;
        i64 bd = 0;
        for (int j = 0; j < n; ++j)
            if (!ally(j) && alive(j)) {
                const i64 d = iabs(p[j].x - me().x) + iabs(p[j].y - me().y);
                if (b < 0 || d < bd) b = j, bd = d;
            }
        return b;
    }
    // 一对一：对手；四人混战：最近的活着的对手（都倒了就是自己）
    const Player& opp() const {
        if (n == 2) return p[1 - seat];
        const int j = nearest();
        return p[j < 0 ? seat : j];
    }
};

inline Obs observe(const Game& g, int seat) {
    Obs ob;
    ob.t = g.t;
    ob.seat = seat;
    ob.n = g.n;
    const i64 tt = imax(0, g.t - g.cf.delay);
    const Snap& s = g.snap_at(tt);
    ob.grouped=g.cf.mode==2;
    for(int j=0;j<g.n;j++) ob.side[j]=team(g.cf,j);
    for(int j=0;j<g.n;j++){
        ob.p[j]=ob.ally(j) ? g.p[j] : s.p[j];
        if(j!=seat && ob.ally(j) && g.alive(j) && g.alive(seat)) ob.inbox[j]=g.last_act[j].msg;
    }
    for (int k = 0; k < g.no; ++k)
        if (ob.ally((int)g.o[k].owner)) ob.objs.push_back(g.o[k]);
    for (int k = 0; k < s.no; ++k)
        if (!ob.ally((int)s.o[k].owner)) ob.objs.push_back(s.o[k]);
    return ob;
}

inline Game::Game(const GameInfo& gi, const Obs& ob) : cf(gi.cf), map(gi.map) {
    t = ob.t;
    n = ob.n;
    for (int j = 0; j < n; ++j) p[j] = ob.p[j];
    no = 0;
    for (const Obj& w : ob.objs) add_obj(w);
    keep_hist = false;
}

// 对文本字段严格检查 UTF-8、码点数、分隔符和不可见控制字符。
inline bool display_text(const std::string& s, int limit=20) {
    if(s.empty()) return false;
    for(size_t i=0;i<s.size();){
        unsigned v=(unsigned char)s[i++];
        int len=v<128?1:v>=194 && v<=223?2:v>=224 && v<=239?3:v>=240 && v<=244?4:0;
        if(!len || --limit<0) return false;
        if(len>1) v &= 127u>>len;
        for(int j=1;j<len;j++){
            if(i==s.size() || ((unsigned char)s[i]&192)!=128) return false;
            v=(v<<6)|(s[i++]&63);
        }
        if((len==3 && v<2048)||(len==4 && v<65536)||v>0x10ffff||(v>=0xd800&&v<=0xdfff)||
           v<32 || (v>=127&&v<=159) || v=='|' || v==0x61c || v==0x200e || v==0x200f ||
           (v>=0x2028&&v<=0x202e)||(v>=0x2066&&v<=0x2069)) return false;
    }
    return true;
}
inline std::string strip_space(const std::string& s) {
    auto a=s.find_first_not_of(' ');
    return a==std::string::npos ? "" : s.substr(a,s.find_last_not_of(' ')-a+1);
}
inline std::string display_name(int i,const std::string& name){
    auto s=strip_space(name);
    return display_text(s,64) ? s : "P"+std::to_string(i);
}
inline std::string role_line(const Config& c,int i) {
    return "ROLE "+std::to_string(i)+" "+std::to_string(team(c,i))+" "+
           std::to_string(max_hp(c,i))+" "+std::to_string(initial_hp(c,i))+"\n";
}
inline std::string protocol_header(const Game& g, int seat, i64 step_ms, i64 first_ms,
                                   const std::string* names=nullptr) {
    std::string s = (legacy_layout(g.cf) ? "FIGHT 1\n" : "FIGHT 2\n") + cfg_line(g.cf) + "\n" + move_lines(g.cf);
    s += "SEAT " + std::to_string(seat) + " " + std::to_string(g.n) + " " + std::to_string(step_ms) + " " +
         std::to_string(first_ms) + "\n";
    const Map& M = g.M();
    s += "MAPNAME " + M.name + "\n";
    s += "FIELD " + std::to_string(M.w) + " " + std::to_string(M.h) + "\n";
    s += "PLATS " + std::to_string(M.plats.size()) + "\n";
    for (const Plat& q : M.plats) s += std::to_string(q.x0) + " " + std::to_string(q.x1) + " " + std::to_string(q.y) + "\n";
    s += "SPAWN";
    for (int j = 0; j < g.n; ++j) s += " " + std::to_string(g.p[j].x) + " " + std::to_string(g.p[j].y);
    s += "\n";
    for(int i=0;i<g.n;i++){
        s+=role_line(g.cf,i);
        s+="NAME "+std::to_string(i)+" "+display_name(i,names?names[i]:"")+"\n";
    }
    s += "END\n";
    return s;
}
inline std::string protocol_skills(const int* sk, int n) {
    std::string s = "SKILLS";
    for (int j = 0; j < n; ++j) s += " " + std::to_string(sk[j]);
    return s + "\n";
}

inline std::string player_line(const Player& P) {
    i64 v[P_FIELDS];
    player_fields(P, v);
    std::string s;
    for (int i = 0; i < P_FIELDS; ++i) {
        if (i) s += ' ';
        s += std::to_string(v[i]);
    }
    return s;
}
inline std::string obj_line(const Obj& w) {
    return std::to_string(w.kind) + " " + std::to_string(w.owner) + " " + std::to_string(w.x) + " " + std::to_string(w.y) +
           " " + std::to_string(w.vx) + " " + std::to_string(w.vy) + " " + std::to_string(w.age) + " " + std::to_string(w.arg);
}
inline std::string protocol_step(const Obs& ob) {
    std::string s = std::to_string(ob.t) + "\n";
    for (int i = 0; i < ob.n; ++i) s += player_line(ob.p[i]) + "\n";
    s += std::to_string(ob.objs.size()) + "\n";
    for (const Obj& w : ob.objs) s += obj_line(w) + "\n";
    if(ob.grouped) {
        s+="CALLS";
        for(int i=0;i<ob.n;i++){
            auto m=ob.inbox[i];
            s+=" "+std::to_string(m.intent)+" "+std::to_string(m.side)+" "+std::to_string(m.target);
        }
        s+="\n";
    }
    return s;
}

// MX MY ACT FACE
inline Action parse_base_action(const std::string& line) {
    Action a;
    a.ok = false;
    if (line.size() > 200) return a;
    i64 v[4];
    int n = 0;
    size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t' || line[i] == '\r')) ++i;
        if (i >= line.size()) break;
        if (n >= 4) return a;
        size_t j = i;
        bool neg = false;
        if (line[j] == '-' || line[j] == '+') neg = line[j++] == '-';
        size_t d0 = j;
        i64 x = 0;
        while (j < line.size() && line[j] >= '0' && line[j] <= '9') {
            if (j - d0 >= 12) return a;
            x = x * 10 + (line[j] - '0');
            ++j;
        }
        if (j == d0 || (j < line.size() && line[j] != ' ' && line[j] != '\t' && line[j] != '\r')) return a;
        v[n++] = neg ? -x : x;
        i = j;
    }
    if (n != 4) return a;
    if (v[0] < -1 || v[0] > 1 || v[1] < -1 || v[1] > 1 || v[2] < 0 || v[2] >= NACT || v[3] < -1 || v[3] > 1) return a;
    a.mx = v[0];
    a.my = v[1];
    a.act = v[2];
    a.face = v[3];
    a.ok = true;
    return a;
}
// 后缀独立校验。结构损坏时仍保留合法的四整数动作。
inline Action parse_action(std::string line) {
    if(!line.empty() && line.back()=='\r') line.pop_back();
    if(line.size()>200) {Action a; a.ok=false;return a;}
    size_t p=line.find('|');
    Action base=parse_base_action(line.substr(0,p));
    if(!base.ok || p==std::string::npos) return base;
    Action a=base;
    int prev=-1;
    while(p!=std::string::npos){
        auto q=line.find('|',p+1);
        auto f=line.substr(p+1,q-p-1);
        if(f.size()<2 || f[1]!=' ') return base;
        auto tag=std::string("MDWS").find(f[0]);
        if(tag==std::string::npos || (int)tag<=prev) return base;
        prev=(int)tag;
        auto value=strip_space(f.substr(2));
        if(tag==0){
            Message m;
            std::istringstream input(value);
            std::string extra;
            if((input>>m.intent>>m.side>>m.target) && !(input>>extra)) a.msg=m;
        } else if(display_text(value)){
            (tag==1 ? a.last_words : tag==2 ? a.victory : a.say)=value;
        }
        p=q;
    }
    return a;
}
inline std::string action_line(const Action& a,const GameInfo& gi){
    std::string s=std::to_string(a.mx)+" "+std::to_string(a.my)+" "+std::to_string(a.act)+" "+std::to_string(a.face);
    if(gi.api<2) return s;
    const Message& m=a.msg;
    if(m.intent && m.valid(gi.cf,gi.seat))
        s+=" |M "+std::to_string(m.intent)+" "+std::to_string(m.side)+" "+std::to_string(m.target);
    auto add=[&](const char* tag,const std::string& msg){
        auto v=strip_space(msg);
        if(display_text(v) && s.size()+4+v.size()<=200) s+=std::string(" |")+tag+" "+v;
    };
    add("D",a.last_words);add("W",a.victory);add("S",a.say);
    return s;
}

// 选手开局的回复：SKILL k（k = 0..5）。不合法返回 -1
inline int parse_skill(const std::string& line) {
    std::istringstream is(line);
    std::string k;
    long long v = -1;
    std::string rest;
    if (!(is >> k >> v) || k != "SKILL" || (is >> rest)) return -1;
    return (v >= 0 && v < NSKILL) ? (int)v : -1;
}

inline bool read_info(std::istream& is, GameInfo& gi) {
    std::string line;
    gi=GameInfo{};
    int roles=0, names=0;
    bool ended=false;
    i64 cap[MAXP]={}, start[MAXP]={};
    auto M = std::make_shared<Map>();
    M->plats.clear();
    if (!std::getline(is, line)) return false;
    while (std::getline(is, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::istringstream ls(line);
        std::string k;
        ls >> k;
        if (k == "END") {ended=true;break;}
        if (k == "CFG") {
            std::string kv;
            while (ls >> kv) {
                if(kv=="API=2") gi.api=2;
                else cfg_set_kv(gi.cf, kv);
            }
        } else if (k == "MOVE") {
            int id;
            std::string nm;
            ls >> id >> nm;
            if (id >= 0 && id < NMOVE)
                for (int i = 0; i < MV_FIELDS; ++i) ls >> *mv_field(gi.cf.mv[id], i);
        } else if (k == "SEAT") {
            ls >> gi.seat >> gi.n >> gi.step_ms >> gi.first_ms;
            if (gi.n < 2 || gi.n > MAXP) return false;
        } else if(k=="ROLE"){
            int i,id;
            if(!(ls>>i>>id) || i!=roles || i>=gi.n || id<0 || id>=gi.n || !(ls>>cap[i]>>start[i])) return false;
            if(gi.cf.mode==2) gi.cf.teams[i]=id;
            else if(i!=id) return false;
            ++roles;
        } else if(k=="NAME"){
            int i;
            if(!(ls>>i) || i!=names || i>=gi.n) return false;
            std::getline(ls,gi.name[i]); gi.name[i]=strip_space(gi.name[i]);
            if(!display_text(gi.name[i],64)) return false;
            ++names;
        } else if (k == "MAPNAME") ls >> M->name;
        else if (k == "FIELD") ls >> M->w >> M->h;
        else if (k == "PLATS") {
            int n = 0;
            ls >> n;
            for (int i = 0; i < n; ++i) {
                Plat q;
                if (!(is >> q.x0 >> q.x1 >> q.y)) return false;
                M->plats.push_back(q);
            }
            if(n>0) std::getline(is, line);
        } else if (k == "SPAWN") {
            for (int j = 0; j < gi.n; ++j) ls >> M->sx[j] >> M->sy[j];
            M->nsp = gi.n;
        }
    }
    if(!ended || gi.seat<0 || gi.seat>=gi.n) return false;
    if(gi.api==2){
        if(roles!=gi.n || names!=gi.n || gi.cf.players!=gi.n || !prepare_match(gi.cf,gi.n).empty()) return false;
        for(int i=0;i<gi.n;i++) if(cap[i]!=gi.max_hp(i) || start[i]!=gi.initial_hp(i)) return false;
    } else {
        gi.cf.players=gi.n; gi.cf.ff=0;
        for(int i=0;i<gi.n;i++) gi.name[i]=display_name(i,"");
    }
    gi.map = M;
    return true;
}
inline bool read_skills(std::istream& is, GameInfo& gi) {
    std::string k;
    if (!(is >> k) || k != "SKILLS") return false;
    for (int j = 0; j < gi.n; ++j)
        if (!(is >> gi.skill[j])) return false;
    return true;
}
inline bool read_obs(std::istream& is, const GameInfo& gi, Obs& ob) {
    ob.seat = gi.seat;
    ob.n = gi.n;
    ob.grouped=gi.cf.mode==2;
    for(int i=0;i<gi.n;i++) {ob.side[i]=gi.team_of(i);ob.inbox[i]={};}
    if (!(is >> ob.t)) return false;
    for (int i = 0; i < gi.n; ++i) {
        i64 v[P_FIELDS];
        for (int k = 0; k < P_FIELDS; ++k)
            if (!(is >> v[k])) return false;
        set_player_fields(ob.p[i], v);
    }
    int n = 0;
    if (!(is >> n)) return false;
    ob.objs.assign((size_t)imax(0, n), Obj());
    for (auto& w : ob.objs)
        if (!(is >> w.kind >> w.owner >> w.x >> w.y >> w.vx >> w.vy >> w.age >> w.arg)) return false;
    if(ob.grouped){
        std::string k;
        if(!(is>>k) || k!="CALLS") return false;
        for(int i=0;i<ob.n;i++){
            auto& m=ob.inbox[i];
            if(!(is>>m.intent>>m.side>>m.target) || !m.valid(gi.cf,i)) return false;
        }
    }
    return true;
}

// ------------------------------------------------------------------ 回放

inline std::string replay_header(const Game& g, const std::string* names, i64 seed,
                                 const std::string& limits="",const std::string* labels=nullptr) {
    const Map& M = g.M();
    std::string s = "FIGHT-REPLAY 2\nENGINE fight-v2\n" + cfg_line(g.cf) + "\n" + move_lines(g.cf);
    s += "MODE " + std::to_string(g.cf.mode) + " " + MODE_NAME[g.cf.mode] + "\n";
    s += "SEED " + std::to_string(seed) + "\n";
    s += "MAPNAME " + M.name + "\nTITLE " + M.title + "\nTHEME " + M.theme + "\n";
    s += "FIELD " + std::to_string(M.w) + " " + std::to_string(M.h) + "\n";
    s += "PLATS " + std::to_string(M.plats.size()) + "\n";
    for (size_t k = 0; k < M.plats.size(); ++k)
        s += "PLAT " + std::to_string(k) + " " + std::to_string(M.plats[k].x0) + " " + std::to_string(M.plats[k].x1) + " " +
             std::to_string(M.plats[k].y) + "\n";
    s += "PLAYERS " + std::to_string(g.n) + "\n";
    for (int i = 0; i < g.n; ++i)
        s += "PLAYER " + std::to_string(i) + " " + names[i] + " " + std::to_string(g.p[i].skill) + " " +
             SKILL_NAME[g.p[i].skill] + "\n";
    s+=limits;
    for(int i=0;i<g.n;i++){
        s+="X_"+role_line(g.cf,i);
        s+="X_NAME "+std::to_string(i)+" "+display_name(i,labels?labels[i]:names[i])+"\n";
    }
    return s;
}
inline std::string replay_state(const Game& g) {
    std::string s = "S " + std::to_string(g.t);
    for (int i = 0; i < g.n; ++i) s += " | " + player_line(g.p[i]) + " " + std::to_string(g.invul(g.p[i]) ? 1 : 0);
    s += " | " + std::to_string(g.no);
    for (int k = 0; k < g.no; ++k) s += " | " + obj_line(g.o[k]);
    return s + "\n";
}
inline std::string replay_actions(i64 t, const Action* a, int n) {
    std::string s = "A " + std::to_string(t);
    for (int i = 0; i < n; ++i) {
        const Action b = a[i].ok ? a[i] : Action();
        s += " | " + std::to_string(b.mx) + " " + std::to_string(b.my) + " " + std::to_string(b.act) + " " + std::to_string(b.face);
    }
    return s + "\n";
}
// 从真实事件产生展示记录。与战斗推演、程序输入、digest 完全分离。
// 每局独立一个实例；record=true 的 Game 每次 step 后调用一次。
struct ReplayExtras {
    size_t event=0;
    i64 last_global=-90;
    int shown[MAXP]={};
    i64 last[MAXP]={};
    std::string death[MAXP], victory[MAXP];
    static std::string bubble(i64 t,int seat,const char* trigger,const std::string& text){
        return "X_SAY "+std::to_string(t)+" "+std::to_string(seat)+" "+trigger+" 60 "+text+"\n";
    }
    std::string step(const Game& g,u64 seed){
        const i64 t=g.t-1;
        std::string out;
        int priority[MAXP]={};
        for(int i=0;i<g.n;i++){
            const auto& a=g.last_act[i];
            if(g.dead_t[i]>=0 && g.dead_t[i]<g.t) continue;
            if(display_text(a.last_words)) death[i]=a.last_words;
            if(display_text(a.victory)) victory[i]=a.victory;
            if(t==0) priority[i]=1;
            if(!g.over && g.alive(i) && a.msg.intent && a.msg.valid(g.cf,i)){
                for(int j=0;j<g.n;j++) if(j!=i && g.alive(j) && team(g.cf,i)==team(g.cf,j)){
                    out+="X_CALL "+std::to_string(t)+" "+std::to_string(i)+" "+std::to_string(a.msg.intent)+
                         " "+std::to_string(a.msg.side)+" "+std::to_string(a.msg.target)+"\n";
                    break;
                }
            }
        }
        for(;event<g.events.size();event++){
            const auto& e=g.events[event];
            if(e.kind=="SUPER") priority[e.a]=(int)imax(priority[e.a],3);
            if(e.kind=="COUNTER" && team(g.cf,(int)e.a)!=team(g.cf,(int)e.b))
                priority[e.a]=(int)imax(priority[e.a],2);
            if(e.kind=="KO"){
                if(!death[e.a].empty()) priority[e.a]=5;
                if(e.d>=0 && team(g.cf,(int)e.a)!=team(g.cf,(int)e.d))
                    priority[e.d]=(int)imax(priority[e.d],4);
            }
        }
        if(t-last_global<90) return out;
        int chosen=-1, best=0;
        for(int k=0;k<g.n;k++){
            int i=(int)((seed%g.n+t+k)%g.n);
            if(shown[i]>=3 || (shown[i] && t-last[i]<300) || priority[i]<=best) continue;
            if(priority[i]!=5 && !display_text(g.last_act[i].say)) continue;
            chosen=i;best=priority[i];
        }
        if(chosen>=0){
            static const char* triggers[]={"","OPEN","COUNTER","SUPER","KO","LAST"};
            out+=bubble(t,chosen,triggers[best],best==5?death[chosen]:g.last_act[chosen].say);
            last_global=last[chosen]=t; ++shown[chosen];
        }
        return out;
    }
    std::string finish(const Game& g) const {
        std::string out;
        if(!g.over) return out;
        for(int i=0;i<g.n;i++) if(g.alive(i) && !victory[i].empty() &&
              (g.cf.mode==2 ? team(g.cf,i)==g.winner_team : i==g.winner))
            out+=bubble(g.t,i,"WIN",victory[i]);
        return out;
    }
};

inline std::string replay_event(const Event& e) {
    return "E " + std::to_string(e.t) + " " + e.kind + " " + std::to_string(e.a) + " " + std::to_string(e.b) + " " +
           std::to_string(e.c) + " " + std::to_string(e.d) + " " + std::to_string(e.e) + " " + std::to_string(e.g) + "\n";
}
inline const char* REASON_NAME[4] = {"none", "ko", "time", "double_ko"};
inline std::string replay_end(const Game& g) {
    std::string s = "END " + std::to_string(g.t) + " " + std::to_string(g.winner) + " " + REASON_NAME[g.reason] + "\n";
    int rk[MAXP];
    g.ranks(rk);
    for (int i = 0; i < g.n; ++i) {
        const Stats& q = g.sts[i];
        s += "RESULT " + std::to_string(i) + " rank=" + std::to_string(rk[i]) + " hp=" + std::to_string(g.p[i].hp) +
             " ko_t=" + std::to_string(g.dead_t[i]) + " killer=" + std::to_string(g.killer[i]) + " kills=" +
             std::to_string(q.kills) + " dmg=" + std::to_string(q.dmg) +
             " hits=" + std::to_string(q.hits) + " blocked=" + std::to_string(q.blocked) + " throws=" +
             std::to_string(q.throws) + " skills=" + std::to_string(q.skills) + " supers=" + std::to_string(q.supers) +
             " bursts=" + std::to_string(q.bursts) + " breaks=" + std::to_string(q.breaks) + " max_combo=" +
             std::to_string(q.max_combo) + "\n";
    }
    if(g.cf.mode==2) s+="X_WIN "+std::to_string(g.winner_team)+"\n";
    return s;
}

// ------------------------------------------------------------------ 选手工具函数

// 这一招还要几步才结束（0 = 不定长 / 自由）
inline i64 frames_left(const Player& P) { return P.len > 0 ? P.len - P.f + 1 : 0; }
// 现在能不能自由行动（能出新招）
inline bool can_act(const Player& P) { return P.st == S_IDLE || P.st == S_GUARD; }
// 两人中线水平距离
inline i64 gap_x(const Player& a, const Player& b) { return iabs(a.x - b.x); }

// ------------------------------------------------------------------ 选手主循环

template <class Bot>
auto call_init(Bot& b, const GameInfo& gi, int) -> decltype(b.init(gi), void()) { b.init(gi); }
template <class Bot>
void call_init(Bot&, const GameInfo&, long) {}
template <class Bot>
auto pick_skill(Bot& b, const GameInfo& gi, int) -> decltype(b.choose_skill(gi), int()) { return b.choose_skill(gi); }
template <class Bot>
int pick_skill(Bot&, const GameInfo&, long) { return Bot::SKILL; }

inline const GameInfo*& current_info() {
    static thread_local const GameInfo* p = nullptr;
    return p;
}
// 本局固定信息（参数、招式表、场地、座位、双方技能）。decide() 里随时可以调。
inline const GameInfo& info() { return *current_info(); }

template <class Bot>
int run_bot() {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    static GameInfo gi;
    if (!read_info(std::cin, gi)) return 0;
    current_info() = &gi;
    static Bot bot;
    const int sk = pick_skill(bot, gi, 0);
    std::cout << "SKILL " << sk << '\n' << std::flush;
    if (!read_skills(std::cin, gi)) return 0;
    call_init(bot, gi, 0);
    Obs o;
    while (read_obs(std::cin, gi, o)) {
        const Action a = bot.decide(o);
        std::cout << action_line(a,gi) << '\n' << std::flush;
    }
    return 0;
}

}  // namespace fight

#ifndef FIGHT_NO_MAIN
#define FIGHT_MAIN(BotType) \
    int main() { return fight::run_bot<BotType>(); }
#else
#define FIGHT_MAIN(BotType)
#endif
