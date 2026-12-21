// 网页版的 "fight.hpp"：选手的 bot.cpp 一个字不改，#include "fight.hpp" 时拿到的是这一份。
// 它先原样包含比赛用的引擎头（fight_core.hpp = 选手包 fight.hpp 的原文件），再把末尾的 FIGHT_MAIN(结构体名)
// 从"读标准输入的主循环"换成三个可以从网页直接调用的函数。收发的文字和比赛时的标准输入 / 输出逐字相同，
// 解析用的也是引擎自己的 read_info / read_skills / read_obs / action_line，所以程序看到的局面和比赛里一样。
//   bot_hello(开局文本)  → 技能号（读不懂返回 -1）   对应 run_bot 里报 SKILL 那一段
//   bot_ready(SKILLS 行) → 调 init
//   bot_step(一步的观察) → 一行回复
#pragma once
#define FIGHT_NO_MAIN
#include "fight_core.hpp"
#undef FIGHT_MAIN
#include <emscripten/emscripten.h>
#include <sstream>
// Mistral Large 4 用 CPU 周期数掐时间（开局拿墙上时钟标定过"每毫秒多少周期"）。浏览器没有这条指令，拿时钟换算成 3 GHz 的周期数给它。
static inline unsigned long long __rdtsc() { return (unsigned long long)(emscripten_get_now() * 3.0e6); }
namespace fight_web {
template <class Bot>
struct Host {
    static fight::GameInfo& gi() { static fight::GameInfo g; return g; }
    static Bot& bot() { static Bot b; return b; }
    static int hello(const char* text) {
        std::istringstream is{std::string(text)};
        if (!fight::read_info(is, gi())) return -1;
        fight::current_info() = &gi();
        return fight::pick_skill(bot(), gi(), 0);
    }
    static int ready(const char* text) {
        std::istringstream is{std::string(text)};
        if (!fight::read_skills(is, gi())) return 0;
        fight::call_init(bot(), gi(), 0);
        return 1;
    }
    static const char* step(const char* text) {
        static fight::Obs o;
        static std::string out;
        std::istringstream is{std::string(text)};
        if (!fight::read_obs(is, gi(), o)) return "";
        out = fight::action_line(bot().decide(o), gi());
        return out.c_str();
    }
};
}  // namespace fight_web
#define FIGHT_MAIN(BotType)                                                                                        \
    extern "C" {                                                                                                   \
    EMSCRIPTEN_KEEPALIVE int bot_hello(const char* s) { return fight_web::Host<BotType>::hello(s); }               \
    EMSCRIPTEN_KEEPALIVE int bot_ready(const char* s) { return fight_web::Host<BotType>::ready(s); }               \
    EMSCRIPTEN_KEEPALIVE const char* bot_step(const char* s) { return fight_web::Host<BotType>::step(s); }         \
    }
