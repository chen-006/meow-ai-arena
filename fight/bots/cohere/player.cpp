#include "fight.hpp"

#include <cmath>
#include <iostream>

using namespace fight;

struct Bot {
    int last_hit;      // 0 none, 1 hit, 2 blocked
    int combo;         // current combo count
    int my_seat;       // my seat index
    int mode;          // 0 duel, 1 ffa, 2 team
    int is_boss;       // whether this player is boss
    int chosen_skill;  // skill selected based on mode
    int t;             // current step
    int last_blocked;  // step when we last blocked
    static const int SKILL = K_BLINK; // static skill (used by engine)
    
    void init(const GameInfo& gi) {
        my_seat = gi.me();
        mode = gi.cf.mode;
        is_boss = (gi.boss() == my_seat);
        // Choose skill based on mode
        if (mode == 0) chosen_skill = K_RUSH;     // aggressive dash attack for 1v1
        else if (mode == 1) chosen_skill = K_WAVE; // area damage for free-for-all
        else chosen_skill = K_BLINK;               // mobility for team/boss
        std::cerr << "init: seat=" << my_seat << ", mode=" << mode << ", skill=" << SKILL_NAME[chosen_skill] << ", boss=" << is_boss << std::endl;
    }
    
    Action decide(const Obs& o) {
        Action a; // defaults to do nothing
        const Player& me = o.me();
        a.mx = a.my = a.act = a.face = 0;
        
        // Find nearest alive enemy
        int enemy = -1;
        double best = 1e9;
        for (int i = 0; i < o.n; ++i) {
            if (i == my_seat || !o.p[i].hp) continue;
            double d = sqrt((o.p[i].x - me.x)*(o.p[i].x - me.x) + (o.p[i].y - me.y)*(o.p[i].y - me.y));
            if (d < best) { best = d; enemy = i; }
        }
        
        if (enemy >= 0) {
            const Player& e = o.p[enemy];
            double ex = e.x, ey = e.y;
            double dx = e.x - me.x, dy = e.y - me.y;
            double dist = sqrt(dx*dx + dy*dy);
            
            // Just blocked? Counterattack next step
            if (me.hit == 2 && o.t > last_blocked) {
                a.act = A_LIGHT; // quick counter
                last_blocked = -1; // reset
            }
            
            // Defense: block if enemy is very close and attacking
            else if (dist < 1.5 && ((dx > 0 && me.face == 1) || (dx < 0 && me.face == -1)) && me.st == S_IDLE) {
                if (e.st == S_L1 || e.st == S_HEAVY || e.st == S_DASH) {
                    a.act = A_GUARD; // block incoming attack
                    last_blocked = o.t; // remember we blocked
                }
            }
            
            // Aggressive attack when close
            else if (dist < 2.5 && me.st == S_IDLE) {
                a.act = A_LIGHT; // attack immediately
                if (last_hit == 1 && combo < 3) {
                    if (combo == 0) a.act = A_LIGHT;
                    else if (combo == 1) a.act = A_LIGHT;
                    else if (combo == 2) a.act = A_LIGHT;
                } else {
                    combo = 0;
                }
            }
            
            // Use dash to close distance when far
            else if (dist > 4.0 && me.st == S_IDLE && me.dcd == 0) {
                a.act = A_DASH;
            }
            
            // Skill usage based on mode and energy
            else if (me.st == S_IDLE && me.en >= 1000) {
                if (mode == 0 && dist < 5.0) a.act = A_SKILL; // rush skill
                else if (mode == 1 && dist < 7.0) a.act = A_SKILL; // wave
                else if (mode == 2 && dist > 3.0) a.act = A_SKILL; // blink to reposition
            }
            
            // Super move when energy full and enemy close
            else if (me.en >= 3000 && dist < 3.0) {
                a.act = A_SUPER;
            }
            
            // Movement towards enemy
            if (dist > 0.1) {
                a.mx = (dx > 0) ? 1 : (dx < 0) ? -1 : 0;
                a.face = a.mx;
            }
            
            // Boss escape when surrounded
            if (is_boss) {
                int cnt = 0;
                for (int i = 0; i < o.n; ++i) {
                    if (i != my_seat && o.p[i].hp > 0) cnt++;
                }
                if (cnt >= 3) {
                    a.mx = (dx > 0) ? -1 : 1;
                    a.act = A_DASH;
                }
            }
        }
        
        // Update state
        last_hit = me.hit;
        if (me.hit == 1) {
            if (a.act == A_LIGHT) combo++;
        } else {
            combo = 0;
        }
        t = o.t;
        
        // Team message
        if (o.n > 2 && enemy >= 0) {
            a.msg = Message{1, 0, enemy};
        }
        
        // Victory phrase when winning
        if (a.act != 0 && me.hp > 0) {
            int alive_others = 0;
            for (int i = 0; i < o.n; ++i) if (i != my_seat && o.p[i].hp > 0) alive_others++;
            if ((mode == 0 && alive_others == 0) || (mode == 1 && alive_others == 0) || (mode == 2 && true)) {
                a.victory = "必胜!";
            }
        }
        
        return a;
    }
};

FIGHT_MAIN(Bot)