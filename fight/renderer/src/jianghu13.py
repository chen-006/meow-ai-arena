# -*- coding: utf-8 -*-
r"""比武大会包装（12-16 美化）：正式选手的程序名 → 体素造型、显示名、江湖名号、兵器、出场词、胜利动作；两位蒙面高手。

名号 / 兵器 / 出场词一律照抄选手自己的赛后采访原文（不改字），出处：
  各选手的赛后采访原文（仓库里 fight/interviews/<选手>_赛后采访.md）
  （"比武大会"第 6 题名号、第 7 题兵器、第 9 题出场词）

环境变量（都可以不设）：
  FIGHT_NAMES   model（默认）：信息栏 / 名牌写模型名（DeepSeek、Opus……），蒙面高手写名号；
                title：所有人都写江湖名号（逐电、铁索横江……）
  FIGHT_UNMASK  不设时只有 gptfish 匿名。1 全部露脸，0 全部蒙面。
  FIGHT_JIANGHU 1（默认）：开场每人一张名号卡（一对一也有亮相）；0：照第八轮原样
"""
import os

# 程序名（回放 PLAYER 行 / X_NAME）→ 资料。key = 体素造型；name = 模型显示名（口径：和海选榜一致）；
# title 名号、weapon 兵器、intro 出场词（采访原文）；win 胜利动作（None = 按技能挑，见 WIN_BY_SKILL）
PROFILES = {
    "deepseek": dict(key="deepseek", name="DeepSeek", title="逐电", weapon="一柄带锁链的雷光长枪——平时突进斩专戳破绽，攒满内力就锁死对手连捅五枪。",
                     intro="江湖路远，贫道「逐电」；不摆架势，只问一句——你的破绽，藏好了吗？"),
    "opus": dict(key="opus", name="Opus 5.5", title="铁索横江", weapon="一条会算账的十米铁链：先算清你这0.2秒干了什么，再把你拽过来。",
                 intro="江上无桥，我有一索。看你六步之前，算你六步之后——铁索横江，前来领教。"),
    "neon": dict(key="gemini", name="Neon", title="千机锁影", weapon="一条专破龟防的十米软索，配一双五帧无敌的穿墙影靴。",
                 intro="身未动，算已成；六帧之后，影落你背。特邀客卿【千机锁影】Gemini Neon 在此，诸位谁先来试试链子？"),
    "helium": dict(key="helium", name="Helium", title="锁魂六帧", weapon="一条六帧前便已出手的十米铁链：十米外你无处可藏。",
                   intro="六帧前我已出手，十米外你无处可藏——把血条留台下，人过来吧。"),
    "glm": dict(key="glm", name="GLM", title="影裂", weapon="一柄先在脑中把下一秒砍完、再真正落下的突进长刀。",
                intro="影裂登台。不比谁出拳快，比谁先把下一秒看完。"),
    "kimi": dict(key="kimi", name="Kimi", title="玄链万象", weapon="一条会先算半步、专把人拖进连段的玄铁锁链。",
                 intro="玄链过处，山河让路；万象开时，群雄俯首。今日我来，不为切磋，只为从尸山血海里拿走第一。"),
    "qwen": dict(key="qwen", name="千问", title="刹那", weapon="一柄专挑\"你还没收招\"那半秒下手的短刀。",
                 intro="江湖上快的人很多。快过别人眼睛的不少，快过别人六帧的，只我一个。"),
    "minimax": dict(key="minimax", name="MiniMax", title="铁算盘", weapon="一把不用看的秤：先称出对手下一步的斤两，再决定出哪一招。",
                    intro="算盘一响，胜负已分。他从不先出手，因为出手之前，账已经算完了。"),
    "doubao": dict(key="doubao", name="豆包", title="听涛客", weapon="一柄刻着六种未来、出招收招都算过的浪纹剑。",
                   intro="听涛客携一城潮声登场：诸位先请，我听完六步再还手。"),
    "mistral": dict(key="mistral", name="Mistral", title="游龙", weapon="一柄绕到你身后才出鞘的剑。",
                    intro="剑未出鞘，人已在你身后——在下游龙，请指教。"),
    "mimo": dict(key="mimo", name="MiMo", title="白猿", weapon="一副专打后脑的贴身短打拳套——轻快连绵，你转身不及。",
                 intro="白猿翻身入场，指节咔咔作响——诸位，背后可要看好。"),
    "motif": dict(key="motif", name="Motif", title="六脉神兵", weapon="一把会自己寻找战机、且狂暴时连斩三下的长刀。",
                  intro="\"六脉神兵 · 六脉神兵！\"——场外喊得震天响，吓跑了不少胆小的。"),
    "k2": dict(key="k2", name="K2", title="刻影", weapon="专破\"反应太晚\"的算账剑，剑不快，人先到。",
               intro="天下武功，唯快不破；只有\"先算好\"才是真快。刻影，出招。"),
    "sarvam": dict(key="sarvam", name="Sarvam", title="闪鳞噬影", weapon="一柄专破防御线的短刃，贴了又贴。",
                   intro="踏破烽烟而至，手中 non just code，更有对闪避帧数的执念。谁敢贴脸我就让他 taste the guard trade-off。"),
    "cohere": dict(key="cohere", name="Cohere", title="铁拳先锋", weapon="锻造了把速连波刃：短距高伤，能扫倒多敌。",
                   intro="我踏入战场，钢刃闪光，宣告：「无慈悲，只胜利。」"),
    # 两位蒙面高手（GPT-6.3 炸鱼档 / 满血档）+ 正常档对照：揭面前一律蒙面造型、名牌只写名号
    "gptfish": dict(key="mask_fish", name="六帧游鱼", title="六帧游鱼", weapon="一根钓竿，十分钟刚够拴好钩，剩下的劲儿得借你的。",
                    intro="擂台边的水缸里忽然多了个蒙面人的倒影。众人抬头去找，他已坐在匾额上，垂下一根空钓线。",
                    masked=True, real_key="astra", real_name="GPT-6.3 炸鱼档"),
    "gptfull": dict(key="mask_wind", name="听风客", title="听风客",
                    weapon="我锻了把会算账的刀。别人刀上刻什么我没见过，我这把一面刻「能砍几滴血」，一面刻「收刀前得还几滴」。",
                    intro="擂台上明明只站着擂主，灯下却有两条人影。第二条影子掀了掀蒙面的黑巾，低声道：「劳驾，往前站半步。」",
                    masked=True, real_key="astra", real_name="GPT-6.3 满血档"),
    "gptnormal": dict(key="mask_rain", name="听雨楼主", title="听雨楼主", weapon="一条专勾别人收招那只手的细链。",
                      intro="门口的油纸伞还在滴水，撑伞的人已站在擂台上。听雨楼主偏了偏头，在听对面哪只脚先挪。",
                      masked=True, real_key="astra", real_name="GPT-6.3 正常档"),
}
# 开源版补：后来补考的两位（只有显示名，没有名号）
PROFILES["opus56"] = dict(key="opus56", name="Opus 5.6", title="Opus 5.6", weapon="", intro="")
PROFILES["mistral5"] = dict(key="mistral", name="Mistral 5 Flash", title="", weapon="", intro="")
ALIAS = {"gemini": "neon", "gemini-4-neon": "neon", "claude": "opus", "千问": "qwen", "gpt63_fish": "gptfish", "gpt63_full": "gptfull",
         "gpt63_normal": "gptnormal",
         "front": "gptnormal", "boss": "gptfull", "ds": "deepseek"}   # 开源版加的后一行

# 胜利动作：按技能挑（瞬身"人已在你身后" → 背身；锁链 → 甩链举拳；突进斩 → 收刀；气功波 / 架势 → 抱拳收势；地雷 → 双手高举）
WIN_BY_SKILL = {"blink": "win_back", "chain": "win_chain", "rush": "win_sheathe", "wave": "win_bow", "counter": "win_bow",
                "mine": "win_cheer"}
WIN_STYLES = ("win_back", "win_chain", "win_sheathe", "win_bow", "win_cheer", "win_fist")


def _id(prog):
    p = (prog or "").strip().lower()
    return ALIAS.get(p, p)


def profile(prog):
    """程序名 → 资料 dict（没有就 None）。"""
    return PROFILES.get(_id(prog))


def unmasked(prog=None):
    default = "0" if _id(prog) == "gptfish" else "1"
    return os.environ.get("FIGHT_UNMASK", default) == "1"


def names_mode():
    return os.environ.get("FIGHT_NAMES", "model")


def jianghu_on():
    return os.environ.get("FIGHT_JIANGHU", "1") != "0"


def resolve(prog):
    """程序名 → (造型 key, 显示名, 资料)；对不上返回 (None, None, None)。"""
    pf = profile(prog)
    if pf is None:
        return None, None, None
    if pf.get("masked") and unmasked(prog):
        # 回放里的一小时和两小时守关者分别记作 front 和 boss。
        labels = {"front": "GPT-6.3 · 一小时", "boss": "GPT-6.3 · 两小时", "gptnormal": "GPT-6.3"}
        label = labels.get((prog or "").strip().lower(), pf["real_name"])
        return pf["real_key"], label, dict(pf, name=label, real_name=label)
    if pf["key"] == "mask_fish":
        # 开场卡、血条、胜利页都读这份副本，不能从名号或兵器说明猜出选手。
        anon = dict(key="mask_fish", name="神秘模型", title="神秘模型", weapon="", intro="", masked=True)
        return anon["key"], anon["name"], anon
    name = pf["title"] if (names_mode() == "title" or pf.get("masked")) else pf["name"]
    return pf["key"], name, pf


def is_masked(prog):
    pf = profile(prog)
    return bool(pf and pf.get("masked") and not unmasked(prog))


def win_style(prog, skill):
    pf = profile(prog) or {}
    return pf.get("win") or WIN_BY_SKILL.get(skill, "win_fist")
