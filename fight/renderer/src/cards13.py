# -*- coding: utf-8 -*-
r"""视频配套画面（12-01 第六轮）：入场卡、对阵卡（一对一 / 四人）、阵营对比（旗舰 vs 小号）、积分榜、名次揭晓。
风格：第 12 集全片视觉规范的藏青底 + 细网格、思源黑体 + Barlow 数字；角色用正式形象 v2 立绘；信息卡用渲染器信息栏同款奶白圆角底板。
每个函数返回 1920×1080 的 PIL 图；都是纯函数，带 t（0..1）参数的可以逐帧出动画（入场滑入、榜单逐行揭晓）。
python src\cards13.py samples [输出目录]        出全部样张（默认 样片\第六轮\配套画面\）
python src\cards13.py vs <回放> <输出.png>       按回放出对阵卡（纯享版每局前用）"""
import math
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import compose13 as C13
import voxchars

W, H = 1920, 1080
FONT_ZH = os.environ.get("FIGHT_FONT") or r"C:\Windows\Fonts\NotoSansSC-VF.ttf"
FONT_NUM = os.path.join(HERE, "fonts", "BarlowCondensed-Bold.ttf")   # 可选：自己放一份 Barlow Condensed Bold（SIL OFL）
if not os.path.isfile(FONT_NUM):
    FONT_NUM = FONT_ZH
NAVY0, NAVY1 = (11, 18, 32), (22, 33, 58)
WHITE, AMBER, GRAY, SLATE = (242, 245, 250), (255, 226, 130), (139, 151, 173), (58, 74, 106)
PANEL, INK, SUB = (255, 252, 246), (46, 40, 36), (128, 118, 108)
SKZ = dict(blink="瞬身", wave="气功波", counter="架势反击", rush="突进斩", chain="锁链", mine="地雷")
# 阵营（按主会话 12-01 的暂定名单；开赛前改这里）
SMALL = ["sonnet", "haiku", "terra", "luna", "gemini_s"]
FLAG = ["deepseek", "kimi", "glm", "qwen", "mimo", "doubao"]
_F = {}


def zh(size, w="Black"):
    k = ("zh", int(size), w)
    if k not in _F:
        f = ImageFont.truetype(FONT_ZH, max(6, int(size)))
        try:
            f.set_variation_by_name(w)
        except Exception:
            pass
        _F[k] = f
    return _F[k]


def num(size):
    k = ("num", int(size))
    if k not in _F:
        _F[k] = ImageFont.truetype(FONT_NUM, int(size))
    return _F[k]


def col(key):
    return C13.rgb(voxchars.color(key))


def name(key):
    return voxchars.label(key)


def mix(a, b, w):
    return tuple(int(a[i] * (1 - w) + b[i] * w) for i in range(3))


def bg(tint=None, grid=60):
    """藏青竖渐变 + 细网格；tint = (左色, 右色) 时左右各压一层淡淡的主色。"""
    y = np.linspace(0, 1, H)[:, None, None]
    arr = np.array(NAVY0)[None, None, :] * (1 - y) + np.array(NAVY1)[None, None, :] * y
    arr = np.repeat(arr, W, axis=1)
    if tint:
        x = np.linspace(0, 1, W)[None, :, None]
        for c, side in ((tint[0], 0), (tint[1], 1)):
            if c is None:
                continue
            k = np.clip(1 - np.abs(x - side) / 0.62, 0, 1) ** 1.6 * 0.32
            arr = arr * (1 - k) + np.array(c)[None, None, :] * k
    im = Image.fromarray(arr.astype(np.uint8)).convert("RGBA")
    d = ImageDraw.Draw(im)
    for gx in range(0, W, grid):
        d.line([(gx, 0), (gx, H)], fill=SLATE + (60,), width=1)
    for gy in range(0, H, grid):
        d.line([(0, gy), (W, gy)], fill=SLATE + (60,), width=1)
    return im


def full_art(key, h):
    """透明全身立绘按不透明区域裁好、缩放到高 h。"""
    p = C13.art_path(key)
    if not p:
        return None
    im = Image.open(p).convert("RGBA")
    a = np.array(im)[:, :, 3]
    ys, xs = np.where(a > 30)
    im = im.crop((xs.min(), ys.min(), xs.max() + 1, ys.max() + 1))
    sc = h / im.size[1]
    return im.resize((max(1, int(im.size[0] * sc)), int(h)), Image.LANCZOS)


def glow_of(img, c, blur=24, k=1.3):
    al = img.split()[3]
    g = Image.new("L", (img.size[0] + 2 * blur * 2, img.size[1] + 2 * blur * 2), 0)
    g.paste(al, (blur * 2, blur * 2))
    g = g.filter(ImageFilter.GaussianBlur(blur))
    out = Image.new("RGBA", g.size, c + (0,))
    out.putalpha(g.point(lambda v: min(255, int(v * k))))
    return out, blur * 2


def put(cv, im, x, y):
    cv.alpha_composite(im, (int(x), int(y))) if 0 <= x and 0 <= y and x + im.size[0] <= cv.size[0] and y + im.size[1] <= cv.size[1] \
        else C13.paste(cv, im, x, y)


def pill(d, x, y, text, fill, fg, size=30, anchor="l"):
    f = zh(size, "Black")
    tw = d.textlength(text, font=f)
    pw, ph = tw + size * 1.1, size * 1.55
    x0 = x if anchor == "l" else (x - pw if anchor == "r" else x - pw / 2)
    d.rounded_rectangle((x0, y, x0 + pw, y + ph), int(ph / 2), fill=fill)
    d.text((x0 + pw / 2, y + ph / 2), text, font=f, fill=fg, anchor="mm")
    return pw


def ease(t):
    t = max(0.0, min(1.0, t))
    return 1 - (1 - t) ** 3


# ------------------------------------------------------------------ 入场卡
def entry_card(key, skill="", camp="", line="", t=1.0):
    """一个人的入场卡：右边大立绘（主色光晕）、左边名字 + 阵营胶囊 + 技能 + 一句话。t：0→1 立绘从右滑入、字从左淡入。"""
    c = col(key)
    cv = bg((c, None))
    lay = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(lay)
    # 斜色带
    e = ease(t * 1.4)
    x_off = (1 - e) * 600
    d.polygon([(1020 + x_off, 0), (1920, 0), (1920, H), (760 + x_off, H)], fill=mix(c, NAVY0, 0.35) + (235,))
    d.polygon([(1000 + x_off, 0), (1020 + x_off, 0), (760 + x_off, H), (740 + x_off, H)], fill=mix(c, WHITE, 0.4) + (255,))
    cv.alpha_composite(lay)
    art = full_art(key, 1000)
    if art:
        g, pad = glow_of(art, mix(c, (255, 240, 200), 0.35))
        ax = 1440 - art.size[0] / 2 + (1 - ease(t * 1.2)) * 500
        C13.paste(cv, g, ax - pad, 70 - pad)
        C13.paste(cv, art, ax, 70)
    a = ease((t - 0.2) * 2)
    tl = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(tl)
    if camp:
        pill(d, 120, 250, camp, AMBER, (40, 30, 10), 34)
    d.text((112, 330), name(key), font=zh(150), fill=WHITE)
    d.rectangle((120, 520, 120 + 520, 528), fill=c)
    if skill:
        d.text((120, 560), "技能", font=zh(40, "Bold"), fill=GRAY)
        d.text((230, 548), SKZ.get(skill, skill), font=zh(64), fill=mix(c, WHITE, 0.45))
    if line:
        d.text((120, 680), line, font=zh(44, "Bold"), fill=WHITE)
    cv.alpha_composite(C13.Composer.fade(tl, a) if hasattr(C13.Composer, "fade") else tl)
    return cv.convert("RGB")


# ------------------------------------------------------------------ 对阵卡
def vs_card(keys, skills=None, map_title="", label="", t=1.0):
    """对阵卡：两人 = 左右对冲的斜切色块 + 立绘 + 中间大 VS；四人 = 四列立绘。t：0→1 两边从外面冲进来。"""
    skills = skills or [""] * len(keys)
    if len(keys) == 2:
        a, b = keys
        ca, cb = col(a), col(b)
        cv = bg((ca, cb))
        e = ease(t * 1.5)
        lay = Image.new("RGBA", (W, H), (0, 0, 0, 0))
        d = ImageDraw.Draw(lay)
        dx = (1 - e) * 900
        d.polygon([(0 - dx, 0), (1010 - dx, 0), (900 - dx, H), (0 - dx, H)], fill=mix(ca, NAVY0, 0.3) + (225,))
        d.polygon([(1030 + dx, 0), (W + dx, 0), (W + dx, H), (920 + dx, H)], fill=mix(cb, NAVY0, 0.3) + (225,))
        d.polygon([(1010 - dx, 0), (1030 + dx, 0), (920 + dx, H), (900 - dx, H)], fill=WHITE + (255,))
        cv.alpha_composite(lay)
        for k, (key, side) in enumerate(((a, -1), (b, 1))):
            art = full_art(key, 900)
            if art is None:
                continue
            if side > 0:
                art = art.transpose(Image.FLIP_LEFT_RIGHT) if key in ("doubao",) and False else art
            cx = 470 if side < 0 else 1450
            ax = cx - art.size[0] / 2 + side * (1 - e) * 700
            g, pad = glow_of(art, mix(col(key), (255, 240, 200), 0.3), blur=20, k=1.1)
            C13.paste(cv, g, ax - pad, 150 - pad)
            C13.paste(cv, art, ax, 150)
        tl = Image.new("RGBA", (W, H), (0, 0, 0, 0))
        d = ImageDraw.Draw(tl)
        al = ease((t - 0.3) * 2.5)
        for key, sk, x, anc in ((a, skills[0], 80, "l"), (b, skills[1], W - 80, "r")):
            c = col(key)
            d.rounded_rectangle((x - (0 if anc == "l" else 620), 860, x + (620 if anc == "l" else 0), 1040), 28, fill=PANEL + (240,))
            xx = x + 36 if anc == "l" else x - 36
            d.text((xx, 900), name(key), font=zh(72), fill=INK, anchor="lm" if anc == "l" else "rm")
            if sk:
                d.text((xx, 990), SKZ.get(sk, sk), font=zh(40, "Bold"), fill=mix(c, INK, 0.35), anchor="lm" if anc == "l" else "rm")
            d.rectangle((x - (0 if anc == "l" else 620), 1030, x + (620 if anc == "l" else 0), 1040), fill=c)
        sc = 1.0 + 1.5 * (1 - ease((t - 0.25) * 3)) ** 2
        f = num(int(230 * sc))
        d.text((W / 2 + 8, H / 2 + 8), "VS", font=f, fill=(20, 14, 10, 200), anchor="mm")
        d.text((W / 2, H / 2), "VS", font=f, fill=AMBER, anchor="mm", stroke_width=8, stroke_fill=(120, 60, 20))
        if map_title or label:
            pill(d, W / 2, 40, " · ".join(x for x in (label, map_title) if x), PANEL, INK, 34, anchor="c")
        cv.alpha_composite(Image.fromarray((np.array(tl).astype(float) * np.array([1, 1, 1, al])).astype(np.uint8)))
        return cv.convert("RGB")
    # 四人
    cv = bg()
    n = len(keys)
    cw = W / n
    for k, key in enumerate(keys):
        c = col(key)
        e = ease(t * 1.6 - k * 0.12)
        lay = Image.new("RGBA", (W, H), (0, 0, 0, 0))
        d = ImageDraw.Draw(lay)
        x0 = k * cw
        dy = (1 - e) * H
        d.polygon([(x0 + 40, 0 + dy), (x0 + cw + 40, 0 + dy), (x0 + cw - 40, H + dy), (x0 - 40, H + dy)], fill=mix(c, NAVY0, 0.35) + (200,))
        d.line([(x0 + cw + 40, dy), (x0 + cw - 40, H + dy)], fill=WHITE + (255,), width=10)
        cv.alpha_composite(lay)
        art = full_art(key, 760)
        if art:
            C13.paste(cv, art, x0 + cw / 2 - art.size[0] / 2, 150 + dy)
        d = ImageDraw.Draw(cv)
        d.rounded_rectangle((x0 + 30, 900 + dy, x0 + cw - 30, 1040 + dy), 24, fill=PANEL + (240,))
        d.text((x0 + cw / 2, 945 + dy), name(key), font=zh(56), fill=INK, anchor="mm")
        if skills[k]:
            d.text((x0 + cw / 2, 1005 + dy), SKZ.get(skills[k], skills[k]), font=zh(34, "Bold"), fill=mix(c, INK, 0.35), anchor="mm")
    d = ImageDraw.Draw(cv)
    pill(d, W / 2, 40, " · ".join(x for x in (label or "四人混战", map_title) if x), PANEL, INK, 34, anchor="c")
    return cv.convert("RGB")


# ------------------------------------------------------------------ 阵营对比
def camp_card(small=None, flag=None, stats=None, title="旗舰 vs 小号", t=1.0):
    """左"小号"、右"旗舰"两列头像卡；stats = {key: "副标题"}（例如"单挑 7 胜 3 负"），没有就写技能/空。t：逐个弹入。"""
    small, flag = small or SMALL, flag or FLAG
    cv = bg(((27, 79, 216), (224, 98, 42)))
    d = ImageDraw.Draw(cv)
    d.text((W / 2, 92), title, font=zh(84), fill=WHITE, anchor="mm")
    d.text((W / 2 - 460, 200), "旗舰", font=zh(60), fill=(170, 200, 255), anchor="mm")
    d.text((W / 2 + 460, 200), "小号", font=zh(60), fill=(255, 200, 170), anchor="mm")
    d.text((W / 2, 200), "VS", font=num(110), fill=AMBER, anchor="mm")
    rh = 128
    for side, L in ((-1, flag), (1, small)):
        for j, key in enumerate(L):
            e = ease(t * 2.0 - j * 0.15)
            c = col(key)
            cx = W / 2 + side * 460
            y = 270 + j * (rh + 6)
            x0, x1 = cx - 400, cx + 400
            off = side * (1 - e) * 600
            lay = Image.new("RGBA", (W, H), (0, 0, 0, 0))
            dl = ImageDraw.Draw(lay)
            dl.rounded_rectangle((x0 + off, y, x1 + off, y + rh), 26, fill=PANEL + (int(240 * e),))
            dl.rectangle((x0 + off + (0 if side < 0 else 790), y + 14, x0 + off + (10 if side < 0 else 800), y + rh - 14), fill=c + (int(255 * e),))
            cv.alpha_composite(lay)
            av = C13.avatar(key, 104)
            C13.paste(cv, av, x0 + 26 + off, y + 12)
            d = ImageDraw.Draw(cv)
            d.text((x0 + 150 + off, y + 44), name(key), font=zh(50), fill=INK, anchor="lm")
            sub = (stats or {}).get(key, "")
            if sub:
                d.text((x0 + 150 + off, y + 96), sub, font=zh(30, "Bold"), fill=SUB, anchor="lm")
    return cv.convert("RGB")


# ------------------------------------------------------------------ 积分榜
def board_card(rows, title="积分榜", sub="", reveal=None, highlight=None):
    """rows = [dict(key, score, w, l, extra)]（按名次排好）。reveal：只显示后 reveal 行（从最后一名往上揭晓）；highlight：高亮的 key。"""
    cv = bg()
    d = ImageDraw.Draw(cv)
    d.text((120, 80), title, font=zh(80), fill=WHITE)
    if sub:
        d.text((126, 190), sub, font=zh(32, "Medium"), fill=GRAY)
    n = len(rows)
    top, bot = 250, 1040
    rh = min(120, (bot - top) / max(1, n))
    smax = max([r["score"] for r in rows] + [1])
    shown = n if reveal is None else int(math.ceil(reveal))
    for j, r in enumerate(rows):
        if j < n - shown:
            continue
        frac = 1.0 if reveal is None or j > n - shown else (reveal - math.floor(reveal) or 1.0)
        e = ease(frac * 1.5)
        y = top + j * rh
        key = r["key"]
        c = col(key)
        hl = highlight == key or (highlight is None and j == 0 and (reveal is None or shown == n))
        lay = Image.new("RGBA", (W, H), (0, 0, 0, 0))
        dl = ImageDraw.Draw(lay)
        off = (1 - e) * 300
        dl.rounded_rectangle((110 + off, y + 6, 1810 + off, y + rh - 6), int(rh / 3), fill=(PANEL if hl else (30, 42, 68)) + (int(245 * e),))
        cv.alpha_composite(lay)
        d = ImageDraw.Draw(cv)
        tc, sc = (INK, SUB) if hl else (WHITE, GRAY)
        d.text((190 + off, y + rh / 2), "%d" % (j + 1), font=num(int(rh * 0.62)), fill=(200, 140, 30) if j < 3 else sc, anchor="mm")
        av = C13.avatar(key, int(rh - 24))
        C13.paste(cv, av, 260 + off, y + 12)
        d.text((260 + rh + off, y + rh / 2), name(key), font=zh(max(34, int(rh * 0.46))), fill=tc, anchor="lm")
        bx0, bx1 = 760 + off, 1420 + off
        d.rounded_rectangle((bx0, y + rh / 2 - 14, bx1, y + rh / 2 + 14), 14, fill=(52, 64, 92) if not hl else (230, 222, 210))
        d.rounded_rectangle((bx0, y + rh / 2 - 14, bx0 + (bx1 - bx0) * max(0.02, r["score"] / smax) * e, y + rh / 2 + 14), 14, fill=c)
        d.text((1460 + off, y + rh / 2), "%g" % r["score"], font=num(int(rh * 0.6)), fill=tc, anchor="lm")
        if r.get("extra"):
            d.text((1640 + off, y + rh / 2), r["extra"], font=zh(max(26, int(rh * 0.34)), "Bold"), fill=sc, anchor="lm")
    return cv.convert("RGB")


# ------------------------------------------------------------------ 名次揭晓（领奖台）
def podium_card(top3, title="最终名次", sub="", t=1.0):
    """top3 = [第一, 第二, 第三] 的 key。领奖台从下往上长出来，立绘落下（第三 → 第二 → 第一）。"""
    cv = bg()
    d = ImageDraw.Draw(cv)
    d.text((W / 2, 90), title, font=zh(84), fill=WHITE, anchor="mm")
    if sub:
        d.text((W / 2, 170), sub, font=zh(34, "Medium"), fill=GRAY, anchor="mm")
    slots = [(1, W / 2, 330), (2, W / 2 - 540, 240), (3, W / 2 + 540, 190)]
    order = {3: 0, 2: 1, 1: 2}
    for rank, cx, ph in slots:
        key = top3[rank - 1]
        c = col(key)
        e = ease(t * 2.4 - order[rank] * 0.45)
        if e <= 0:
            continue
        hh = ph * e
        lay = Image.new("RGBA", (W, H), (0, 0, 0, 0))
        dl = ImageDraw.Draw(lay)
        dl.rectangle((cx - 230, H - hh, cx + 230, H), fill=mix(c, NAVY0, 0.25) + (255,))
        dl.rectangle((cx - 230, H - hh, cx + 230, H - hh + 14), fill=mix(c, WHITE, 0.45) + (255,))
        cv.alpha_composite(lay)
        d = ImageDraw.Draw(cv)
        d.text((cx, H - hh + 66), "%d" % rank, font=num(110), fill=AMBER if rank == 1 else WHITE, anchor="mm")
        if hh > 120:
            d.text((cx, H - hh + 132), name(key), font=zh(44), fill=WHITE, anchor="mm")
        art = full_art(key, 560 if rank == 1 else 470)
        if art:
            fall = (1 - ease(t * 2.4 - order[rank] * 0.45 - 0.2)) * 300
            g, pad = glow_of(art, mix(c, (255, 240, 200), 0.3), blur=18, k=1.0)
            ay = H - ph - art.size[1] + 10 - fall
            C13.paste(cv, g, cx - art.size[0] / 2 - pad, ay - pad)
            C13.paste(cv, art, cx - art.size[0] / 2, ay)
        d = ImageDraw.Draw(cv)
    return cv.convert("RGB")


# ------------------------------------------------------------------ 按回放出对阵卡
def vs_from_replay(replay, roster="", label=""):
    os.environ["FIGHT_REPLAY"] = os.path.abspath(replay)
    os.environ["FIGHT_ROSTER"] = roster
    import source
    m = source.load()
    keys = [f["key"] for f in m.fighters]
    skills = [f.get("skill", "") for f in m.fighters]
    return vs_card(keys, skills, m.stage.get("title", ""), label)


def samples(out):
    os.makedirs(out, exist_ok=True)
    files = []

    def save(im, nm):
        p = os.path.join(out, nm + ".png")
        im.save(p)
        files.append((p, nm))
    save(entry_card("sonnet", "rush", "小号 · Claude 家", "出拳最快的那一个？"), "01_入场卡_Sonnet")
    save(entry_card("doubao", "counter", "旗舰 · 字节", ""), "02_入场卡_豆包")
    save(vs_card(["terra", "deepseek"], ["wave", "blink"], "竹林", "第 3 局"), "03_对阵卡_一对一")
    save(vs_card(["haiku", "kimi", "luna", "glm"], ["mine", "chain", "rush", "wave"], "港口", "四人混战"), "04_对阵卡_四人")
    save(camp_card(stats={k: "暂定名单" for k in SMALL + FLAG}), "05_阵营对比")
    keys = SMALL + FLAG
    rng = np.random.RandomState(7)
    rows = [dict(key=k, score=float(s), extra="%d 胜 %d 负" % (w, 10 - w)) for k, s, w in
            sorted(zip(keys, rng.randint(4, 30, len(keys)), rng.randint(1, 10, len(keys))), key=lambda q: -q[1])]
    save(board_card(rows, "积分榜（样张 · 数字是假的）", "单挑每胜 3 分 · 四人局按名次 3/2/1/0 + 击倒 1 分"), "06_积分榜")
    save(board_card(rows, "积分榜 · 揭晓中（样张）", "从最后一名往上揭晓", reveal=6.5), "07_积分榜_揭晓中")
    save(podium_card([rows[0]["key"], rows[1]["key"], rows[2]["key"]], "最终名次（样张）", "数字和名次是假的"), "08_名次揭晓")
    # 动画帧抽样：入场卡和对阵卡在 t = 0.2 / 0.5 / 1
    for tt in (0.25, 0.5):
        save(vs_card(["terra", "deepseek"], ["wave", "blink"], "竹林", "第 3 局", t=tt), "09_对阵卡动画_t%.2f" % tt)
    from sheet import main as _sheet_main  # noqa: F401  (保证 sheet.py 在)
    cvs = Image.new("RGB", (960 * 3 + 20, 540 * 4 + 30), (20, 20, 24))
    ft = zh(26, "Bold")
    for j, (p, nm) in enumerate(files[:12]):
        im = Image.open(p).convert("RGB").resize((960, 540), Image.LANCZOS)
        x, y = (j % 3) * 970, (j // 3) * 550
        cvs.paste(im, (x, y))
        ImageDraw.Draw(cvs).rectangle((x, y, x + 20 + 26 * len(nm) * 0.75, y + 40), fill=(0, 0, 0))
        ImageDraw.Draw(cvs).text((x + 10, y + 5), nm, font=ft, fill=WHITE)
    cvs.save(os.path.join(out, "配套画面_样张总览.jpg"), quality=88)
    return files


if __name__ == "__main__":
    a = sys.argv[1:]
    if a and a[0] == "vs":
        vs_from_replay(a[1], a[3] if len(a) > 3 else "", a[4] if len(a) > 4 else "").save(a[2])
    else:
        samples(os.path.abspath(a[1]) if len(a) > 1 else os.path.join(ROOT, "样片", "第六轮", "配套画面"))
