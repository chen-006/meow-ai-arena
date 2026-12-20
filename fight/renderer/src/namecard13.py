# -*- coding: utf-8 -*-
r"""比武大会名号卡（12-16 美化）：每位选手一张 1920×1080 的出场卡（名号、模型名 / 蒙面高手、技能、兵器、出场词，左边立绘），给剪辑单独用；
成片开场里那张小卡是 compose13.name_cards（同一套 jhui13.name_card）。
python src\namecard13.py <输出目录> [程序名,程序名,...]      默认全部正式选手 + 两位蒙面高手 + 正常档
每人两张：<名号>_<模型>.png（带底图，铺满）和 <名号>_<模型>_透明.png（只有立绘和字，底透明，剪辑叠在自己的画面上）。
底图：素材\名号卡\卡面底图.png（Neon 按 生图需求.md 生成），没有就用程序画的占位底；换上正式底图后原样重跑即可。
单独的卡不写技能（好几位按赛制换技能：Kimi、Neon 单挑锁链、多人换别的），成片里的小卡写这一局实际用的技能。
FIGHT_UNMASK=1 时 GPT 三档出揭面后的版本（模型名写 GPT-6.3 满血档等）。"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from PIL import Image, ImageDraw

import jianghu13 as J
import jhui13 as JH
import compose13 as C
import voxchars

def card(prog, out):
    key, name, pf = J.resolve(prog)
    fd = dict(key=key, name=name, model=pf["name"] if not (pf.get("masked") and not J.unmasked(prog)) else name,
              title=pf["title"], weapon=pf["weapon"], intro=pf["intro"], masked=J.is_masked(prog),
              color=voxchars.color(key), skill_name="")
    if J.unmasked(prog) and pf.get("masked"):
        fd["model"] = pf["real_name"]
    W, H = 1920, 1080
    col = JH.rgb(fd["color"])
    bg = JH.card_bg(W, H, col, seed=sum(map(ord, fd["title"])) % 97)
    lay = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    ap = C.art_path(key)
    pw = 0
    if ap and key.startswith("mask_"):                     # 蒙面高手的占位立绘是体素全身图：整张缩到画面高度放左边
        art = Image.open(ap).convert("RGBA")
        art = art.resize((int(art.size[0] * 1000 / art.size[1]), 1000), Image.LANCZOS)
        pw = art.size[0] - 120
        C.paste(lay, art, -40, H - art.size[1] + 20)
    elif ap:
        art = C.portrait(key, 980)
        pw = art.size[0]
        C.paste(lay, art, 40, H - art.size[1] + 40)
    x0 = max(pw + 40, 760)
    txt = JH.name_card(fd, 0.82, compact=False, bare=True, width=W - x0 - 70)
    C.paste(lay, txt, x0, (H - txt.size[1]) / 2)
    d = ImageDraw.Draw(lay)
    d.rectangle((0, 0, 14, H), fill=col + (255,))
    full = bg.copy()
    full.alpha_composite(lay)
    stem = "%s_%s" % (fd["title"], fd["model"]) if fd["model"] != fd["title"] else fd["title"]
    full.convert("RGB").save(os.path.join(out, stem + ".png"))
    lay.save(os.path.join(out, stem + "_透明.png"))
    return stem


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    progs = sys.argv[2].split(",") if len(sys.argv) > 2 else list(J.PROFILES)
    done = [card(p, out) for p in progs]
    # 总览：全部缩小拼一张
    ims = [Image.open(os.path.join(out, s + ".png")).resize((480, 270)) for s in done]
    cols = 4
    cv = Image.new("RGB", (cols * 484 + 4, ((len(ims) + cols - 1) // cols) * 274 + 4), (16, 14, 18))
    for k, im in enumerate(ims):
        cv.paste(im, (4 + (k % cols) * 484, 4 + (k // cols) * 274))
    cv.save(os.path.join(out, "名号卡总览.jpg"), quality=88)
    print("名号卡 %d 张 → %s" % (len(done), out))


if __name__ == "__main__":
    main()
