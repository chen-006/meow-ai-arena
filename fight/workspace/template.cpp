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
    static const int SKILL = K_WAVE;
    // 也可以写 int choose_skill(const GameInfo& gi)，按形式、场地、自己是不是 Boss 选技能（这时 SKILL 不再使用）

    // init 可以不写；开局调用一次（第 0 步的 CPU 预算更宽）。这时已经知道：
    //   gi.cf.mode（0 一对一 / 1 个人混战 / 2 组队）、gi.n（2～6 人）、gi.me()（你的座位）、gi.skill[i]（每人的技能）、
    //   gi.team_of(i)（队号）、gi.boss()（Boss 的座位，没有是 -1）、gi.max_hp(i) / gi.initial_hp(i)（体力上限 / 开局体力）、
    //   gi.name[i]（显示名，只用来写台词）
    void init(const GameInfo& gi) { (void)gi; }

    Action decide(const Obs& o) {
        const Config& cf = info().cf;
        const Player& me = o.me();
        Action a;                    // 默认：什么都不按
        const int k = o.nearest();   // 最近的活着的敌人的座位号；敌人都倒了是 -1
        if (k < 0) return a;
        const Player& op = o.p[k];   // 他 6 步以前的样子（队友 o.p[j] 是现在的样子，o.ally(j) 判断是不是自己人）
        const i64 dir = op.x >= me.x ? 1 : -1;
        a.face = dir;                // 面朝敌人（只在站着 / 防御时能转身）
        const i64 dx = iabs(op.x - me.x), dy = op.y - me.y;
        const bool on_ground = me.plat >= -1;
        if (me.st != S_IDLE) return a;  // 在出招、挨打等状态里按什么都没用（连招取消除外，这里不管）

        if (dy > 1500 && on_ground) {  // 敌人在上面一层：跳
            a.my = 1;
            a.mx = dir;
        } else if (dy < -1500 && me.plat >= 0) {  // 敌人在下面：从平台落下
            a.my = -1;
        } else if (dx > 1000) {
            a.mx = dir;
            // 同一高度、离得远、能量够：放气功波
            if (iabs(dy) < 600 && dx > 3000 && me.en >= cf.en_bar && me.scd == 0) a.act = A_SKILL, a.mx = 0;
        } else if (on_ground && iabs(dy) < 500 && o.t % 10 == 0) {
            a.act = A_LIGHT;  // 贴身了：隔一会儿打一拳
        }

        // —— 组队时可以给队友发消息，队友下一步在 o.inbox[你的座位] 里读到（详见 README 第 6 节）：
        //    意图 1 进攻 / 2 撤退 / 3 绕后 / 4 掩护；站位侧 -1 左 / 0 不指定 / 1 右（绕后必须写左右）；目标 = 敌人座位号或 -1
        // if (o.grouped) a.msg = Message{1, 0, k};
        // —— 台词（可以不写；每句最多 20 个字，会显示在回放画面里）：遗言、胜利句提交一次就一直有效，
        //    普通句只在这一步正好开场 / 放出大招 / 反击成功 / 打倒敌人时才可能显示
        // if (o.t == 0) { a.say = "请多指教"; a.last_words = "我还会回来的"; a.victory = "承让了"; }
        return a;
    }
};

FIGHT_MAIN(Bot)
