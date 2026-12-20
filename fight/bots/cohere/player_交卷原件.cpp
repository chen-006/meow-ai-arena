// template.cpp —— 最简单的合法程序（很弱）。从它改起：copy template.cpp player.cpp
// 做的事：带气功波；走向最近的敌人（不同高度就跳上去 / 落下来），贴身了隔一会儿按一下轻攻击，远远对齐了就放气功波。
// 所有形式都能用：一对一、2～6 人个人混战、组队、Boss 战。o.nearest() 只找活着的敌人，不会把队友当目标；
// 但组队开友伤，打出去的拳和波照样会打到挡在中间的队友——这个模板完全不管。
// 不防御、不预判、不连招、不和队友配合、不说台词。观察里的敌人是 6 步（0.2 秒）以前的样子，这里直接当成现在用，是最笨的做法。
//
// 编译：python build.py player.cpp      检查：python match.py check player.cpp
// 规则见 RULES.md；可用的结构和工具函数见 fight.hpp。

#include "fight.hpp"
using namespace fight;

struct Bot {
    // 必须写：带哪个技能（K_BLINK 瞬身 / K_WAVE 气功波 / K_COUNTER 架势反击 / K_RUSH 突进斩 / K_CHAIN 锁链 / K_MINE 地雷）
    static const int SKILL = K_COUNTER;
    
    void init(const GameInfo& gi) { (void)gi; }
    
    Action decide(const Obs& o) {
        const Config& cf = info().cf;
        const Player& me = o.me();
        Action a;
        const int k = o.nearest();
        if (k < 0) return a;
        const Player& op = o.p[k];
        const i64 dir = op.x >= me.x ? 1 : -1;
        a.face = dir;
        const i64 dx = iabs(op.x - me.x), dy = op.y - me.y;
        const bool on_ground = me.plat >= -1;
        if (me.st != S_IDLE) return a;
        
        // Improved targeting with basic prediction
        Player pred = op;
        pred.x += pred.vx * 6; pred.y += pred.vy * 6;
        
        if (dy > 1500 && on_ground) { a.my = 1; a.mx = dir; }
        else if (dy < -1500 && me.plat >= 0) { a.my = -1; }
        else if (dx > 1000) { a.mx = dir; if (iabs(dy) < 600 && pred.x - me.x > 3000 && me.en >= cf.en_bar && me.scd == 0) a.act = A_SKILL, a.mx = 0; }
        else if (on_ground && iabs(dy) < 500 && o.t % 10 == 0) { a.act = A_LIGHT; }
        
        // Combo system based on previous hits
        if (me.hit == 1) {
            if (combo_counter < 3) a.act = A_LIGHT;
            else if (combo_counter < 5) a.act = A_HEAVY;
            else a.act = A_THROW;
            a.mx = isign(pred.x - me.x); a.face = a.mx;
            combo_counter++;
        } else {
            combo_counter = 0;
        }
        
        // Energy management for ultimate
        if (me.en >= 3 * cf.en_bar && combo_counter >= 3) {
            a.act = A_SUPER; a.mx = isign(pred.x - me.x);
            a.face = a.mx; a.victory = "必胜!"; combo_counter = 0;
        }
        
        if (info().cf.mode == 2 && msg_timer == 0) {
            a.msg = Message{1, 0, k}; msg_timer = 30;
        }
        
        return a;
    }
    
    struct State { i64 x, y; } pred_pos[6];
    int last_enemy, combo_counter, guard_timer, msg_timer;
    i64 energy_target, last_pred_tick;
    
    bool busy_attacking(const Player& P) const {
        return is_attack(P.st) || P.st == S_THROW || P.st == S_THROWING || 
               P.st == S_SKILL || P.st == S_SUPER || P.st == S_COUNTER;
    }
    
    bool invul(const Player& P) const {
        if (P.inv > 0) return true;
        switch (P.st) {
            case S_DOWN: case S_GETUP: case S_THROWN: case S_THROWING: 
            case S_COUNTER: case S_BURST: case S_KO: case S_LOCKED:
                return true;
            case S_DASH: return P.f <= info().cf.dash_inv;
            case S_SUPER: return P.f <= cf.en_bar;
            case S_SKILL: return SKILL == K_BLINK && P.f <= cf.en_bar;
            default: return false;
        }
    }
};

FIGHT_MAIN(Bot)