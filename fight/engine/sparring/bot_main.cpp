// 陪练可执行文件的入口：编译时用 -DLV=档位 -DSTYLE=风格 -DSK=技能 选定（见 编译陪练.py）
#include "ai.hpp"
#ifndef LV
#define LV 1
#endif
#ifndef STYLE
#define STYLE 0
#endif
#ifndef SK
#define SK 1
#endif
struct Bot {
    ai::AI a{ai::Params{LV, STYLE, SK}};
    static const int SKILL = SK;
    void init(const fight::GameInfo& g) { a.init(g); }
    fight::Action decide(const fight::Obs& o) { return a.decide(o); }
};
FIGHT_MAIN(Bot)
