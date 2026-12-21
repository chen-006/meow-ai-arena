# -*- coding: utf-8 -*-
r"""从 fight.hpp 导出招式数据表 招式数据.json（判定和动画对齐的唯一来源；渲染器、网页版都读它）。

  python 导出招式数据.py            重新导出（fight.hpp 改了参数或逻辑就重跑）
  python 导出招式数据.py --check    只检查现有 招式数据.json 是否和引擎一致（不一致退出码 1）

做法（两路互相印证，保证和引擎同步）：
  1. 数值：编译一个只 #include "fight.hpp" 的小程序，打印默认 Config 的 CFG 行和 MOVE 行（引擎自己的 cfg_line / move_lines），
     这里按招式号读进来——参数表一改，重跑就变。
  2. 实测：同一个小程序用 fight::Game 真跑几十个小场景（每招打中 / 被挡 / 打空），记下"第几帧扣血"、
     "每一帧是否无敌"、双方哪一步能再动（算有利帧）、物件在第几帧出现。导出时逐项核对：
     实测的第一判定帧必须等于 s+1，否则报错（说明引擎的判定逻辑改了、本脚本的规则描述要跟着改）。
  判定框的几何规则（哪个字段是框、什么时候生效）是对照 fight.hpp 写在下面 RULES 里的，每条注明出处函数。

只读引擎，不改任何引擎文件；编译产物放在 引擎\build\_moves_export\（build.py 的编译缓存目录；按 fight.hpp + 小程序源码的哈希缓存）。
"""
import hashlib
import json
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
HPP = os.path.join(HERE, "..", "workspace", "fight.hpp")     # 开源版：引擎头文件在选手包里
OUT = os.path.join(HERE, "招式数据.json")

PROBE_CPP = r'''
#include "fight.hpp"
#include <cstdio>
using namespace fight;

static Config CF;
static std::shared_ptr<Map> MP;

// 一个小场景：0 号在 (8000, y0) 面朝右，直接进入状态 st 的第 1 帧；1 号在 0 号前方 dist 处（站在地上）。
// v1 = 1 号的行为：0 站着不动，1 按住防御，2 不在场（放到 30 米外，等于打空）
static void probe(const char* name, int st, int mk, int skill, i64 y0, i64 dist, int v1, int steps = 120) {
    Game g(CF, MP, std::array<int, 4>{skill, 0, 0, 0}.data(), 1, true);
    Player& A = g.p[0];
    Player& B = g.p[1];
    A.x = 8000; A.y = y0; A.face = 1; A.plat = y0 > 0 ? -2 : -1; A.vx = A.vy = 0;
    A.en = 3000; A.skill = skill;
    B.x = v1 == 2 ? 23000 : 8000 + dist; B.y = 0; B.plat = -1; B.face = -1; B.vx = B.vy = 0;
    if (B.x > g.M().w - 400) B.x = g.M().w - 400;
    g.enter(A, st, 0, true);
    if (mk >= 0) { const MoveData& m = CF.mv[mk]; A.len = m.s + m.a + m.r; }
    if (st == S_SLAM) A.len = 0;
    if (st == S_THROW) A.aux = 1;
    if (st == S_SKILL || st == S_SUPER) A.tg = 1;
    if (v1 == 1) g.enter(B, S_GUARD, 0, true);
    std::string invf, evs;
    int contact_f = -1, contact_t = -1; const char* ck = "NONE";
    int free0 = -1, free1 = -1;
    size_t ne = 0;
    for (int t = 0; t < steps && !g.over; ++t) {
        // 这一步执行的是第几帧：开始时 A.f（第 0 步就是第 1 帧）
        const i64 fa = A.f, sta = A.st;
        const bool inv = g.invul(A);
        if (sta == st && inv) invf += (invf.empty() ? "" : ",") + std::to_string(fa);
        if (t > 0 && free0 < 0 && (A.st == S_IDLE || A.st == S_GUARD)) free0 = t;
        if (contact_t >= 0 && t > contact_t && free1 < 0 && (B.st == S_IDLE || B.st == S_GUARD)) free1 = t;
        Action a[4];
        if (v1 == 1) { a[1].act = A_GUARD; }
        g.step(a);
        for (; ne < g.events.size(); ++ne) {
            const Event& e = g.events[ne];
            if (e.kind == "LAND" || e.kind == "JUMP" || e.kind == "DASH") continue;
            const bool mine = (e.kind == "HIT" || e.kind == "BLOCK" || e.kind == "THROW") ? e.a == 0 : true;
            if (!mine) continue;
            evs += (evs.empty() ? "" : ",") + e.kind + "@" + std::to_string(sta == st ? fa : -1) + ":t" + std::to_string(t);
            if (contact_f < 0 && (e.kind == "HIT" || e.kind == "BLOCK" || e.kind == "THROW" || e.kind == "CATCH" || e.kind == "STRIKE")) {
                contact_f = (int)(sta == st ? fa : -1); contact_t = t; ck = e.kind == "STRIKE" ? "HIT" : (e.kind == "CATCH" ? "HIT" : e.kind.c_str());
                if (e.kind == "HIT") ck = "HIT"; else if (e.kind == "BLOCK") ck = "BLOCK"; else if (e.kind == "THROW") ck = "THROW";
            }
        }
        if (free0 >= 0 && (contact_t < 0 || free1 >= 0) && t > 40) break;
    }
    std::printf("PROBE %s %d %d %s %d %d inv=%s ev=%s\n", name, v1, contact_f, ck, free0, free1, invf.empty() ? "-" : invf.c_str(),
                evs.empty() ? "-" : evs.c_str());
}

int main() {
    MP = std::make_shared<Map>(default_map());
    MP->w = 32000; MP->h = 16000; MP->plats.clear();
    std::printf("%s\n", cfg_line(CF).c_str());
    std::printf("%s", move_lines(CF).c_str());
    struct G { const char* n; int st, mk; i64 y0, d; };
    const G melee[] = {{"L1", S_L1, M_L1, 0, 900}, {"L2", S_L2, M_L2, 0, 900}, {"L3", S_L3, M_L3, 0, 900},
                       {"HEAVY", S_HEAVY, M_HEAVY, 0, 900}, {"UPPER", S_UPPER, M_UPPER, 0, 900},
                       {"AIRL", S_AIRL, M_AIRL, 1200, 900}, {"AIRH", S_AIRH, M_AIRH, 1200, 900}, {"SLAM", S_SLAM, M_SLAM, 1600, 600},
                       {"THROW", S_THROW, M_THROW, 0, 800}};
    for (const G& x : melee)
        for (int v = 0; v < 3; ++v) {
            if (x.st == S_THROW && v == 1) { probe(x.n, x.st, x.mk, 0, x.y0, x.d, 1); continue; }
            probe(x.n, x.st, x.mk, 0, x.y0, x.d, v);
        }
    const char* SK[6] = {"BLINK", "WAVE", "COUNTER", "RUSH", "CHAIN", "MINE"};
    const char* XK[6] = {"XBLINK", "XWAVE", "XCOUNTER", "XRUSH", "XCHAIN", "XMINE"};
    for (int k = 0; k < 6; ++k)
        for (int v = 0; v < 3; ++v) {
            probe(SK[k], S_SKILL, M_BLINK + k, k, 0, 3000, v);
            probe(XK[k], S_SUPER, M_XBLINK + k, k, 0, 3000, v);
        }
    // 状态：冲刺、起跳下蹲、替身后的无敌（直接进入状态看每帧无敌）
    probe("DASH", S_DASH, -1, 0, 0, 3000, 2);
    return 0;
}
'''


def find_gxx():
    for c in (os.environ.get("CXX"), shutil.which("g++"), shutil.which("clang++")):
        if c:
            return c
    for c in (r"C:\w64devkit\bin\g++.exe",):
        if os.path.exists(c):
            return c
    raise SystemExit("找不到 g++（设 CXX 环境变量）")


def run_probe():
    src = open(HPP, "rb").read()
    h = hashlib.sha1(src + PROBE_CPP.encode("utf-8")).hexdigest()[:16]
    d = os.path.join(HERE, "build", "_moves_export")      # build\ 是 build.py 的编译缓存目录（系统临时目录里的 exe 会被拦）
    os.makedirs(d, exist_ok=True)
    exe = os.path.join(d, "probe_%s.exe" % h)
    if not os.path.exists(exe):
        shutil.copy(HPP, os.path.join(d, "fight.hpp"))
        cpp = os.path.join(d, "probe.cpp")
        with open(cpp, "w", encoding="utf-8") as fh:
            fh.write(PROBE_CPP)
        r = subprocess.run([find_gxx(), "-std=c++17", "-O1", "-static", cpp, "-o", exe], cwd=d, capture_output=True, text=True)
        if r.returncode != 0:
            raise SystemExit("编译失败：\n" + r.stderr[-3000:])
    out = subprocess.run([exe], capture_output=True, text=True, encoding="utf-8", errors="replace").stdout
    return out, hashlib.sha1(src).hexdigest()


MV_FIELDS = "s a r rh rb dmg gd hs ahs bs kbx kby x0 x1 y0 y1 kd cd v rng n gap".split()
ST_OF = {"L1": 2, "L2": 3, "L3": 4, "HEAVY": 5, "UPPER": 6, "AIRL": 7, "AIRH": 8, "SLAM": 9, "THROW": 11}
ST_NAME = ["idle", "guard", "l1", "l2", "l3", "heavy", "upper", "airl", "airh", "slam", "land", "throw", "throwing", "thrown",
           "dash", "hit", "airhit", "down", "getup", "gstun", "break", "skill", "super", "locked", "pulled", "counter", "burst",
           "ko", "jumpsq"]
CN = {"L1": "轻 1", "L2": "轻 2", "L3": "轻 3", "HEAVY": "重攻击", "UPPER": "挑飞", "AIRL": "空中轻", "AIRH": "空中重",
      "SLAM": "下砸", "THROW": "投", "BLINK": "瞬身", "WAVE": "气功波", "COUNTER": "架势反击", "RUSH": "突进斩", "CHAIN": "锁链",
      "MINE": "地雷", "XBLINK": "瞬身·大招", "XWAVE": "气功波·大招", "XCOUNTER": "架势反击·大招", "XRUSH": "突进斩·大招",
      "XCHAIN": "锁链·大招", "XMINE": "地雷·大招"}


def parse(out):
    cfg, mv, probes = {}, {}, {}
    for line in out.splitlines():
        p = line.split()
        if not p:
            continue
        if p[0] == "CFG":
            cfg = {k: int(v) for k, v in (q.split("=") for q in p[1:])}
        elif p[0] == "MOVE":
            mv[p[2]] = dict(id=int(p[1]), **{k: int(v) for k, v in zip(MV_FIELDS, p[3:])})
        elif p[0] == "PROBE":
            name, v1, cf, ck, f0, f1 = p[1], int(p[2]), int(p[3]), p[4], int(p[5]), int(p[6])
            inv = [] if p[7] == "inv=-" else [int(x) for x in p[7][4:].split(",")]
            ev = [] if p[8] == "ev=-" else p[8][3:].split(",")
            probes.setdefault(name, {})[("hit", "block", "whiff")[v1]] = dict(
                contact_f=cf, contact=ck, free_self=f0, free_other=f1, invul_f=inv, events=ev)
    return cfg, mv, probes


def rng(a, b):
    return [a, b] if b >= a else []


def box(x0, x1, y0, y1, frames, **kw):
    d = dict(x0=x0, x1=x1, y0=y0, y1=y1, frames=frames)
    d.update(kw)
    return d


def build(cfg, mv, probes, sha):
    HW, BH = cfg["HALF_W"], cfg["BODY_H"]
    moves = {}
    errs = []

    def base(name, kind, st):
        m = mv[name]
        s, a, r = m["s"], m["a"], m["r"]
        d = dict(id=m["id"], name=name, cn=CN[name], kind=kind, state=st, state_name=ST_NAME[st] if st >= 0 else None,
                 startup=s, active=a, recovery=r, total=s + a + r,
                 recovery_on_hit=m["rh"] or r, recovery_on_block=m["rb"] or r,
                 active_frames=rng(s + 1, s + a), recovery_frames=rng(s + a + 1, s + a + r),
                 damage=m["dmg"], chip=m["dmg"] * cfg["CHIP"] // 100, guard_damage=m["gd"],
                 hitstun=m["hs"], air_hitstun=m["ahs"], blockstun=m["bs"],
                 knockback=dict(x=m["kbx"], y=m["kby"]), knockdown=bool(m["kd"]), cooldown=m["cd"],
                 raw={k: m[k] for k in MV_FIELDS})
        return d

    # ---------------- 地面 / 空中近身攻击（Game::melee：状态号对上、第 s+1..s+a 帧、这一招还没碰到人 hit==0，框 = 身前 x0..x1、脚底以上 y0..y1）
    for name in ("L1", "L2", "L3", "HEAVY", "UPPER", "AIRL", "AIRH", "SLAM"):
        m = mv[name]
        d = base(name, "melee", ST_OF[name])
        if name == "SLAM":
            # 下砸：第 s 帧以后一直生效直到落地（a = 99 只是占位）；落地进入 land 硬直 r 帧
            d["active_frames"] = [m["s"] + 1, None]
            d["recovery_frames"] = []
            d["total"] = None
            d["landing_recovery"] = m["r"]
            d["fall_speed"] = m["v"]
            d["hitboxes"] = [box(m["x0"], m["x1"], m["y0"], m["y1"], [m["s"] + 1, None], until="落地")]
        else:
            d["hitboxes"] = [box(m["x0"], m["x1"], m["y0"], m["y1"], d["active_frames"])]
        d["blockable"] = True
        d["air"] = name in ("AIRL", "AIRH", "SLAM")
        if d["air"] and name != "SLAM":
            d["landing_recovery"] = cfg["LAND_T"]
        d["cancel_into"] = {"L1": ["L2", "HEAVY", "UPPER", "SKILL", "SUPER"], "L2": ["L3", "HEAVY", "UPPER", "SKILL", "SUPER"],
                            "L3": ["SKILL", "SUPER"], "HEAVY": ["SKILL", "SUPER"], "UPPER": ["SKILL", "SUPER", "JUMP"],
                            "AIRL": ["AIRH", "SLAM", "SKILL", "SUPER"], "AIRH": ["SKILL", "SUPER"], "SLAM": []}[name]
        if name == "UPPER":
            d["anti_air_frames"] = [1, m["s"] + m["a"]]   # 这段时间空中攻击打不到他（melee 里的 aa）
        moves[name] = d
    # ---------------- 投（Game::melee S_THROW：第 s+1 帧，两人中线水平距离 ≤ x1、脚底高差 ≤ 300、都在落脚面上；前后都抓得到）
    m = mv["THROW"]
    d = base("THROW", "throw", 11)
    d["active_frames"] = [m["s"] + 1, m["s"] + 1]
    d["hitboxes"] = [box(-m["x1"], m["x1"], -300, 300, [m["s"] + 1, m["s"] + 1], ref="center_distance",
                         note="不是和身体框相交：两人脚底中点水平距离 ≤ x1 且高差 ≤ 300；身前身后都算")]
    d["blockable"] = False
    d["throw_anim"] = m["rng"]
    d["throw_distance"] = m["v"]
    d["throw_states"] = dict(thrower="throwing", victim="thrown", len=m["rng"],
                             note="被摔的人前一半帧在身前 0.5 米、离地 0.3 米；后一半沿抛物线飞到 v 处（最高 1.2 米）")
    moves["THROW"] = d
    # ---------------- 技能（script_skill / objects）
    s = mv["BLINK"]
    d = base("BLINK", "skill", 21)
    d.update(vanish_frames=[1, s["s"]], appear_frame=s["s"] + 1, behind_distance=s["rng"], max_range=s["x1"], hitboxes=[],
             note="起手 s 帧消失（无敌、不碰撞），第 s+1 帧出现在目标背后 rng 处（背后是墙就在他面前）；超出 x1（水平+竖直）就原地现身")
    moves["BLINK"] = d
    s = mv["WAVE"]
    d = base("WAVE", "projectile", 21)
    d.update(spawn_frame=s["s"] + 1, hitboxes=[], projectile="wave",
             spawn=dict(x=s["x0"], y=s["y0"]), speed=s["v"], half=s["rng"], blockable=True)
    moves["WAVE"] = d
    s = mv["COUNTER"]
    d = base("COUNTER", "stance", 21)
    d.update(stance_frames=rng(s["s"] + 1, s["s"] + s["a"]), counter_anim=s["rh"], hitboxes=[], catches="近身攻击、大招的刀；气功波弹回",
             note="架势中被近身攻击打中 → 这一下无效、对方吃 dmg 并倒地，自己进入 counter 状态 rh 帧（无敌）")
    moves["COUNTER"] = d
    s = mv["RUSH"]
    d = base("RUSH", "melee", 21)
    d.update(dash_frames=rng(s["s"] + 1, s["s"] + s["a"]), dash_speed=s["v"], blockable=True,
             hitboxes=[box(s["x0"], s["x1"], s["y0"], s["y1"], rng(s["s"] + 1, s["s"] + s["a"]), until="碰到人（hit≠0）为止")])
    moves["RUSH"] = d
    s = mv["CHAIN"]
    d = base("CHAIN", "projectile", 21)
    d.update(spawn_frame=s["s"] + 1, projectile="chain", spawn=dict(x=s["x0"], y=s["y0"]), speed=s["v"], max_range=s["rng"],
             hitboxes=[], pull_recovery=s["rh"], victim_hitstun_after_pull=s["hs"], blockable=False)
    moves["CHAIN"] = d
    s = mv["MINE"]
    d = base("MINE", "projectile", 21)
    d.update(spawn_frame=s["s"] + 1, projectile="mine", spawn=dict(x=400, y=0), arm_steps=s["v"], max_mines=s["n"],
             hitboxes=[], blockable=False)
    moves["MINE"] = d
    # ---------------- 大招（script_super；起手 s 帧全身无敌）
    s = mv["XBLINK"]
    d = base("XBLINK", "super", 22)
    d.update(lock_frame=s["s"] + 1, lock_range_x=s["rng"], strikes=s["n"], strike_gap=s["gap"], strike_side_distance=900,
             hitboxes=[box(-s["rng"], s["rng"], -100000, 100000, [s["s"] + 1, s["s"] + 1], ref="center_distance",
                           note="第 s+1 帧目标水平距离 ≤ rng、不无敌就锁住（不看高度）；之后每 gap 帧闪到他一侧砍一刀，共 n 刀")])
    moves["XBLINK"] = d
    s = mv["XWAVE"]
    d = base("XWAVE", "super", 22)
    d.update(beam_frames=rng(s["s"] + 1, s["s"] + s["a"]), tick_gap=s["gap"], ticks=s["n"], projectile="beam",
             hitboxes=[box(s["x0"], None, s["y0"], s["y1"], rng(s["s"] + 1, s["s"] + s["a"]), x1_to="wall",
                           ticks="第 s+1 帧起每 gap 帧判定一次，共 n 次")])
    moves["XWAVE"] = d
    s = mv["XCOUNTER"]
    d = base("XCOUNTER", "stance", 22)
    d.update(stance_frames=rng(s["s"] + 1, s["s"] + s["a"]), counter_anim=s["rh"], hitboxes=[],
             catches="近身攻击、大招的刀、投技、锁链；气功波弹回")
    moves["XCOUNTER"] = d
    s = mv["XRUSH"]
    d = base("XRUSH", "super", 22)
    d.update(dash_frames=rng(s["s"] + 1, s["s"] + s["a"]), dash_speed=s["v"], strikes=s["n"], strike_gap=s["gap"],
             pass_distance=s["rng"],
             hitboxes=[box(s["x0"], s["x1"], s["y0"], s["y1"], rng(s["s"] + 1, s["s"] + s["a"]), until="撞到目标就锁住")])
    moves["XRUSH"] = d
    s = mv["XCHAIN"]
    d = base("XCHAIN", "super", 22)
    d.update(spawn_frame=s["s"] + 1, projectile="chain", spawn=dict(x=s["x0"], y=s["y0"]), speed=s["v"], max_range=s["rng"],
             strikes=s["n"], strike_gap=s["gap"], hitboxes=[])
    moves["XCHAIN"] = d
    s = mv["XMINE"]
    d = base("XMINE", "super", 22)
    d.update(erupt_first_frame=s["s"] + 1, erupt_count=s["n"], erupt_gap=s["gap"], erupt_step=s["rng"], erupt_x0=s["x0"],
             projectile="erupt", hitboxes=[], note="第 s+1 帧引爆自己所有地雷（boom 物件），然后每 gap 帧往前一段地裂")
    moves["XMINE"] = d

    # ---------------- 实测核对
    for name, d in moves.items():
        pr = probes.get(name, {})
        d["probe"] = pr
        af = d.get("active_frames") or []
        h = pr.get("hit", {})
        if name == "RUSH":       # 实测对手站在 3 米外：冲过去以后才碰到，只要求落在冲刺帧里
            if not (af[0] <= h.get("contact_f", -1) <= af[1]):
                errs.append("RUSH：实测第 %s 帧扣血，不在冲刺帧 %s 里" % (h.get("contact_f"), af))
        elif d["kind"] == "melee" and name != "SLAM":
            if h.get("contact_f") != af[0]:
                errs.append("%s：实测第 %s 帧扣血，规则算的是第 %s 帧" % (name, h.get("contact_f"), af[0]))
        if name == "THROW" and h.get("contact_f") != af[0]:
            errs.append("THROW：实测第 %s 帧投中，规则算的是第 %s 帧" % (h.get("contact_f"), af[0]))
        if d["kind"] in ("melee", "throw") and h.get("free_self", -1) > 0 and h.get("free_other", -1) > 0:
            d["frame_adv_hit"] = h["free_other"] - h["free_self"]
        b = pr.get("block", {})
        if b.get("contact") == "BLOCK" and b.get("free_self", -1) > 0 and b.get("free_other", -1) > 0:
            d["frame_adv_block"] = b["free_other"] - b["free_self"]
        wf = pr.get("whiff", {})
        d["invul_frames"] = wf.get("invul_f", [])
        if d["kind"] == "super" or name in ("XCOUNTER",):
            exp = list(range(1, mv[name]["s"] + 1))
            if [f for f in d["invul_frames"] if f <= mv[name]["s"]] != exp:
                errs.append("%s：起手无敌帧实测 %s" % (name, d["invul_frames"]))

    states = {
        "idle": dict(st=0, note="自由：地上站 / 走（aux = 左右输入），空中跳 / 落"),
        "guard": dict(st=1, note="按住防御；只挡正面"),
        "jumpsq": dict(st=28, len=cfg["JUMP_PRE"], note="起跳下蹲，第 len 帧最后离地"),
        "land": dict(st=10, len_jump=cfg["JUMP_LAND"], len_air_attack=cfg["LAND_T"], len_slam=mv["SLAM"]["r"]),
        "dash": dict(st=14, len=cfg["DASH_T"], invul_frames=list(range(1, cfg["DASH_INV"] + 1)), speed=cfg["DASH_V"],
                     cooldown=cfg["DASH_CD"], note="前 DASH_INV 帧无敌且不和人碰撞"),
        "hit": dict(st=15, len="招式的 hs（被打的那招）", note="地面受击硬直；轻招 14～15，重招 20～22"),
        "airhit": dict(st=16, len="招式的 ahs；kd=1 时落地前一直浮空", gravity=cfg["JUGGLE_G"]),
        "down": dict(st=17, len=cfg["DOWN_T"], invul="全程"),
        "getup": dict(st=18, len=cfg["GETUP_T"], invul="全程", throw_protect_after=cfg["TPROT_T"]),
        "gstun": dict(st=19, len="招式的 bs", note="防住后的硬直（仍算在防）"),
        "break": dict(st=20, len=cfg["BREAK_T"], note="破防：能被投、被打"),
        "throwing": dict(st=12, len=mv["THROW"]["rng"], invul="全程"),
        "thrown": dict(st=13, len=mv["THROW"]["rng"], invul="全程", then="down"),
        "counter": dict(st=25, len="COUNTER.rh / XCOUNTER.rh（反弹气功波时是 rh/2）", invul="全程"),
        "burst": dict(st=26, len=cfg["BURST_T"], invul_steps=cfg["BURST_INV"], distance=cfg["BURST_DIST"]),
        "locked": dict(st=23, invul="全程（锁住期间只吃锁他的人的大招）"),
        "pulled": dict(st=24, note="被锁链拉：sub 0 拉的途中、1 已拉到再硬直 CHAIN.hs"),
        "ko": dict(st=27),
    }
    objects = {
        "wave": dict(kind=1, box="中心 ± WAVE.rng 的方块", half=mv["WAVE"]["rng"], speed=mv["WAVE"]["v"],
                     spawn="施放者身前 WAVE.x0、脚底以上 WAVE.y0", ref="Game::objects O_WAVE"),
        "beam": dict(kind=2, box="x 从光束起点（施放者身前 XWAVE.x0）到墙；y = 施放者脚底 + XWAVE.y0 .. + XWAVE.y1",
                     y0=mv["XWAVE"]["y0"], y1=mv["XWAVE"]["y1"], ref="Game::objects O_BEAM"),
        "mine": dict(kind=3, trigger=dict(half_x=mv["MINE"]["rng"], y0=-100, y1=500, ref_point="被炸者脚底"),
                     arm_steps=mv["MINE"]["v"], life_steps=600, note="生效后（arg=1）有对手脚底进入 |dx| ≤ half_x、y ∈ 地雷高度 + [y0, y1] 就爆炸，炸到范围内所有对手",
                     ref="Game::objects O_MINE"),
        "boom": dict(kind=6, big_boom=dict(half_x=mv["MINE"]["rng"] + 700, y0=-300, y1=1500, ref_point="被炸者脚底", frame="age == 1"),
                     note="普通引爆的判定在 mine 那一步；大招引爆（arg=1）在 age == 1 判定", ref="Game::objects O_BOOM"),
        "chain": dict(kind=4, head_box=dict(half_x=300, y0=-600, y1=600, ref="链头中心"), speed=mv["CHAIN"]["v"],
                      max_range=mv["CHAIN"]["rng"], super_speed=mv["XCHAIN"]["v"], super_range=mv["XCHAIN"]["rng"],
                      note="链头和身体框相交；抓碰到的人里离施放者最近的", ref="Game::objects O_CHAIN"),
        "erupt": dict(kind=5, box=dict(half_x=mv["XMINE"]["x1"], y0=-200, y1=mv["XMINE"]["y1"], ref_point="被炸者脚底"),
                      frame="age == 1", ref="Game::objects O_ERUPT"),
    }
    doc = dict(
        format="A13 招式数据 v1", generated_by="引擎\\导出招式数据.py", engine="fight-v2", fight_hpp_sha1=sha,
        units=dict(length="毫米（1000 = 1 米）", time="步（每秒 30 步）", frame="招式内第几帧 f，从 1 起，和回放 S 行第 7 项 f 一致：第 t 步的 S 行里 f = 这一步要执行的帧",
                   x="判定框 x 从身体中线量、朝向为正（身前）；y 从脚底量、向上为正"),
        body=dict(half_w=HW, body_h=BH, hurtbox=dict(x0=-HW, x1=HW, y0=0, y1=BH),
                  note="受击框永远是这个竖直方块，不随动作变（蹲、躺、浮空都一样）；无敌看回放第 30 项 invul"),
        timing=dict(
            note="第 t 步的 S 行 f = s+1 时，这一步的近身判定生效 → 同一步写 HIT / BLOCK 事件（E t），被打的人第 t+1 步的 S 行进入 hit / airhit。"
                 "从站立按下的招：按下那一步执行第 1 帧，但那一步的 S 行还是 idle（S 行是步开始时的状态），下一步 S 行 f = 2。",
            render="画面第 t 帧画 S(t)：攻击方 f = s+1 那一帧摆出招最远的定格；顿帧冻结在这一帧；被打的人从 S(t+1) 开始摆受击。"),
        cfg=cfg, moves=moves, states=states, objects=objects,
        cancel_rule="一招打中或被挡（hit ≠ 0）且 f > s 以后可以取消（Game::can_cancel）",
        errors=errs)
    return doc, errs


def main():
    out, sha = run_probe()
    cfg, mv, probes = parse(out)
    doc, errs = build(cfg, mv, probes, sha)
    if "--check" in sys.argv:
        try:
            old = json.load(open(OUT, encoding="utf-8"))
        except Exception:
            print("没有 招式数据.json")
            sys.exit(1)
        same = json.dumps(old, sort_keys=True) == json.dumps(doc, sort_keys=True)
        print("一致" if same else "不一致：请重跑 python 导出招式数据.py")
        sys.exit(0 if same and not errs else 1)
    with open(OUT, "w", encoding="utf-8") as fh:
        json.dump(doc, fh, ensure_ascii=False, indent=1)
    print("写好 %s：%d 招、%d 种状态、%d 种物件" % (OUT, len(doc["moves"]), len(doc["states"]), len(doc["objects"])))
    for e in errs:
        print("!! " + e)
    if errs:
        sys.exit(2)


if __name__ == "__main__":
    main()
