# -*- coding: utf-8 -*-
r"""比武大会的画面件（12-16 美化，PIL，纯 2D）：名号卡、印章、冲击帧、判定板用的小件。compose13（成片里）和 namecard13（单独出卡）共用。

名号卡底图：素材\名号卡\卡面底图.png（Neon 按 生图需求.md 生成；横版 16:9 或更宽都行，按"铺满再裁"贴）。没有就用程序画的占位底
（深墨色渐变 + 几道淡墨刷痕 + 主色光晕），版式一样，换上正式底图后不用改代码。"""
import math
import os

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

from paths13 import ROOT as RENDER_ROOT
CARD_BG = os.path.join(RENDER_ROOT, "素材", "名号卡", "卡面底图.png")
FONT_XK = r"C:\Windows\Fonts\STXINGKA.TTF"
FONT_SERIF = r"C:\Windows\Fonts\NotoSerifSC-VF.ttf"
if not __import__("os").path.isfile(FONT_XK):      # 没有华文行楷（随 Office 安装）就用宋体
    FONT_XK = FONT_SERIF
FONT_SANS = r"C:\Windows\Fonts\NotoSansSC-VF.ttf"
GOLD = (236, 196, 110)
CREAM = (250, 242, 226)
INKD = (22, 18, 24)
SEAL = (196, 38, 40)
_F = {}


def F(path, size, weight=None):
    k = (path, int(size), weight)
    if k not in _F:
        f = ImageFont.truetype(path, max(6, int(size)))
        if weight:
            try:
                f.set_variation_by_name(weight)
            except Exception:
                pass
        _F[k] = f
    return _F[k]


def rgb(h):
    h = h.lstrip("#")
    return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))


def mixc(a, b, w):
    return tuple(int(a[i] * (1 - w) + b[i] * w) for i in range(3))


def ease_out(u):
    u = max(0.0, min(1.0, u))
    return 1 - (1 - u) ** 3


def ease_back(u):
    c = 1.70158
    u = max(0.0, min(1.0, u))
    return 1 + (c + 1) * (u - 1) ** 3 + c * (u - 1) ** 2


def wrap(d, text, ft, maxw, maxlines=3):
    """按宽度断行（中文逐字，标点不放行首），超过 maxlines 行最后一行截断加"…"。"""
    lines, cur = [], ""
    for ch in text:
        if d.textlength(cur + ch, font=ft) <= maxw or not cur:
            cur += ch
        else:
            if ch in "，。！？、…；：,.!?）」』”" and len(cur) > 1:     # 标点挂在行尾
                cur += ch
                lines.append(cur)
                cur = ""
                continue
            lines.append(cur)
            cur = ch
    if cur:
        lines.append(cur)
    if len(lines) > maxlines:
        lines = lines[:maxlines]
        lines[-1] = lines[-1][:-1] + "…"
    return lines


# ---------------------------------------------------------------------------------------------- 底图
_BG = {}


def card_bg(w, h, col=(120, 140, 180), seed=3):
    """名号卡底：有正式底图就铺满裁切，没有就画占位（深墨渐变 + 淡墨刷痕 + 主色光晕）。"""
    k = (w, h, col, seed)
    if k in _BG:
        return _BG[k].copy()
    if os.path.isfile(CARD_BG):
        im = Image.open(CARD_BG).convert("RGBA")
        sc = max(w / im.size[0], h / im.size[1])
        im = im.resize((max(w, int(im.size[0] * sc + 0.5)), max(h, int(im.size[1] * sc + 0.5))), Image.LANCZOS)
        x0, y0 = (im.size[0] - w) // 2, (im.size[1] - h) // 2
        out = im.crop((x0, y0, x0 + w, y0 + h))
    else:
        rs = np.random.RandomState(seed)
        yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
        g = 0.55 + 0.45 * (xx / max(1, w - 1))                      # 左深右浅一点
        base = np.zeros((h, w, 3), np.float32)
        c0, c1 = np.array([20, 18, 26], np.float32), np.array([44, 38, 46], np.float32)
        base[:] = c0 + (c1 - c0) * g[..., None]
        # 主色光晕（右上）
        d = np.sqrt((xx - 0.82 * w) ** 2 + (yy - 0.2 * h) ** 2) / max(w, h)
        glow = np.clip(1 - d / 0.75, 0, 1) ** 2 * 0.35
        base += glow[..., None] * np.array(col, np.float32)
        img = Image.fromarray(np.clip(base, 0, 255).astype(np.uint8)).convert("RGBA")
        lay = Image.new("RGBA", (w, h), (0, 0, 0, 0))
        dl = ImageDraw.Draw(lay)
        for _ in range(7):                                         # 淡墨刷痕：几道粗细不一的斜长条
            y = rs.uniform(0.1, 0.95) * h
            x0 = rs.uniform(-0.2, 0.5) * w
            L = rs.uniform(0.4, 0.9) * w
            th = rs.uniform(0.02, 0.09) * h
            a = int(rs.uniform(14, 38))
            sl = rs.uniform(-0.08, 0.08) * h
            dl.polygon([(x0, y), (x0 + L, y + sl), (x0 + L * 0.97, y + sl + th), (x0 + 0.04 * L, y + th * 0.7)],
                       fill=(230, 222, 210, a))
        lay = lay.filter(ImageFilter.GaussianBlur(max(1, h // 120)))
        img.alpha_composite(lay)
        # 细噪点（宣纸纹）
        n = (rs.rand(h // 2 + 1, w // 2 + 1) * 18).astype(np.uint8)
        nz = Image.fromarray(n).resize((w, h), Image.BILINEAR)
        arr = np.array(img).astype(np.int16)
        arr[..., :3] += (np.array(nz)[..., None].astype(np.int16) - 9)
        out = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8))
    _BG[k] = out
    return out.copy()


def round_mask(im, r):
    m = Image.new("L", im.size, 0)
    ImageDraw.Draw(m).rounded_rectangle((0, 0, im.size[0] - 1, im.size[1] - 1), r, fill=255)
    out = Image.new("RGBA", im.size, (0, 0, 0, 0))
    out.paste(im, (0, 0), m)
    return out


def seal(text, size, col=SEAL, rot=-6):
    """红色印章（方形、白字行楷），给"胜""判"用。"""
    pad = int(size * 0.18)
    im = Image.new("RGBA", (size + 2 * pad, size + 2 * pad), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((pad, pad, pad + size, pad + size), int(size * 0.12), fill=col + (238,))
    d.rounded_rectangle((pad + size * 0.07, pad + size * 0.07, pad + size * 0.93, pad + size * 0.93), int(size * 0.08),
                        outline=(255, 236, 220, 230), width=max(2, int(size * 0.04)))
    d.text((pad + size / 2, pad + size / 2 + size * 0.02), text, font=F(FONT_XK, size * 0.74), fill=(255, 246, 236), anchor="mm")
    # 印泥不匀：随机抠掉几点
    rs = np.random.RandomState(len(text) * 7 + size)
    arr = np.array(im)
    for _ in range(int(size * 0.6)):
        x, y = rs.randint(pad, pad + size), rs.randint(pad, pad + size)
        r = rs.randint(1, max(2, size // 40))
        arr[max(0, y - r):y + r, max(0, x - r):x + r, 3] = (arr[max(0, y - r):y + r, max(0, x - r):x + r, 3] * 0.35).astype(np.uint8)
    im = Image.fromarray(arr)
    return im.rotate(rot, resample=Image.BICUBIC, expand=True)


def brush_reveal(lay, box, u):
    """把 lay 里 box 这一块按"毛笔从左往右写出来"的进度 u（0..1）露出来（边缘斜着、带一点抖）。"""
    if u >= 1:
        return lay
    x0, y0, x1, y1 = [int(v) for v in box]
    arr = np.array(lay)
    w = max(1, x1 - x0)
    edge = x0 + (w + 0.3 * (y1 - y0)) * u
    ys = np.arange(arr.shape[0])[:, None]
    xs = np.arange(arr.shape[1])[None, :]
    lim = edge - 0.3 * (ys - y0)
    k = np.clip((lim - xs) / max(4.0, 0.05 * w), 0, 1)
    inside = (ys >= y0 - 40) & (ys <= y1 + 40)
    k = np.where(inside, k, 1.0)
    arr[..., 3] = (arr[..., 3] * k).astype(np.uint8)
    return Image.fromarray(arr)


# ---------------------------------------------------------------------------------------------- 名号卡
def name_card(fd, s, compact=True, age=99, team_col=None, bare=False, width=None):
    """一张名号卡（RGBA）。compact=True：成片开场的小卡（模型名 / 蒙面高手、名号、兵器）；False：单独出的大卡（再加出场词）。
    fd：m.fighters 里那条（name / model / title / weapon / intro / masked / color / skill_name）。age：出场第几帧（做动画）。"""
    col = rgb(fd.get("color", "#8899AA"))
    edge = team_col or col
    title = fd.get("title") or fd.get("name", "")
    masked = fd.get("masked")
    sub = "神秘模型" if fd.get("key") == "mask_fish" else "蒙面高手" if masked else (fd.get("model") or fd.get("name", ""))
    W = int(width) if width else int((700 if compact else 1500) * s)
    tsz = (128 if compact else 230) * s
    pad = int((34 if compact else 70) * s)
    tmp = ImageDraw.Draw(Image.new("RGBA", (8, 8)))
    ft_w = F(FONT_SANS, (27 if compact else 40) * s, "Bold")
    wl = wrap(tmp, fd.get("weapon", ""), ft_w, W - 2 * pad - int(8 * s), 3)
    intro_l = []
    ft_i = F(FONT_SERIF, 44 * s, "Bold")
    if not compact and fd.get("intro"):
        intro_l = wrap(tmp, fd["intro"], ft_i, W - 2 * pad - int(60 * s), 4)
    lh_w = (38 if compact else 56) * s
    H = int(pad + 44 * s + tsz * 1.02 + 22 * s + len(wl) * lh_w + (len(intro_l) * 64 * s + 70 * s if intro_l else 0) + pad)
    if bare:                                               # 单独出卡：只要字（底图由调用方铺满整个画面）
        bg = Image.new("RGBA", (W, H), (0, 0, 0, 0))
        d = ImageDraw.Draw(bg)
    else:
        bg = card_bg(W, H, col, seed=sum(map(ord, title)) % 97)
        d = ImageDraw.Draw(bg)
        # 边：主色 / 队伍色一道粗竖条 + 金色细框
        d.rectangle((0, 0, int(10 * s), H), fill=edge + (255,))
        d.rectangle((int(4 * s), int(4 * s), W - int(5 * s), H - int(5 * s)), outline=GOLD + (200,), width=max(1, int(2 * s)))
    x = pad + int(8 * s)
    y = pad
    # 上：模型名 / 蒙面高手 小签 + 技能
    ft_c = F(FONT_SANS, (24 if compact else 36) * s, "Black")
    cw = d.textlength(sub, font=ft_c) + 26 * s
    d.rounded_rectangle((x, y, x + cw, y + 38 * s * (1 if compact else 1.4)), int(19 * s), fill=(col if not masked else (60, 60, 72)) + (255,))
    lum = 0.3 * col[0] + 0.59 * col[1] + 0.11 * col[2]
    d.text((x + cw / 2, y + 19 * s * (1 if compact else 1.4)), sub, font=ft_c,
           fill=(30, 24, 22) if (lum > 170 and not masked) else (255, 255, 255), anchor="mm")
    sk = fd.get("skill_name", "")
    if sk:
        ft_k = F(FONT_SANS, (21 if compact else 32) * s, "Bold")
        d.text((x + cw + 16 * s, y + 19 * s * (1 if compact else 1.4)), "技能 · " + sk, font=ft_k, fill=(214, 204, 190), anchor="lm")
    y += 44 * s * (1 if compact else 1.4)
    # 名号（行楷，大）：毛笔从左往右写出来
    ft_t = F(FONT_XK, tsz)
    lay = Image.new("RGBA", bg.size, (0, 0, 0, 0))
    dl = ImageDraw.Draw(lay)
    tw = dl.textlength(title, font=ft_t)
    if tw > W - 2 * pad:
        ft_t = F(FONT_XK, tsz * (W - 2 * pad) / tw)
        tw = dl.textlength(title, font=ft_t)
    dl.text((x + 4 * s, y + 6 * s), title, font=ft_t, fill=(0, 0, 0, 150))
    dl.text((x, y), title, font=ft_t, fill=CREAM, stroke_width=max(1, int(2 * s)), stroke_fill=(40, 26, 20))
    lay = brush_reveal(lay, (x, y, x + tw, y + tsz * 1.1), (age - 3) / 10.0 if compact else 1.0)
    bg.alpha_composite(lay)
    d = ImageDraw.Draw(bg)
    y += tsz * 1.02 + 8 * s
    d.line((x, y, x + min(W - 2 * pad, tw + 120 * s), y), fill=GOLD + (230,), width=max(1, int(2 * s)))
    y += 14 * s
    for ln in wl:
        d.text((x, y), ln, font=ft_w, fill=(232, 224, 212))
        y += lh_w
    if intro_l:
        y += 26 * s
        d.text((x, y - 10 * s), "「", font=ft_i, fill=GOLD)
        for k, ln in enumerate(intro_l):
            d.text((x + 46 * s, y), ln + ("」" if k == len(intro_l) - 1 else ""), font=ft_i, fill=CREAM)
            y += 64 * s
    return bg if bare else round_mask(bg, int(18 * s))


# ---------------------------------------------------------------------------------------------- 冲击帧
def impact(cv, cx, cy, k, col=(255, 200, 80)):
    """终结一击的冲击帧（k = 0, 1, 2）：0 反相成高反差的墨白 + 主色放射线；1 纯黑白剪影；2 一半混回原画。原地改 cv。"""
    W, H = cv.size
    arr = np.array(cv.convert("RGB")).astype(np.float32)
    g = arr @ np.array([0.299, 0.587, 0.114], np.float32)
    thr = np.percentile(g, 52)
    bw = np.where(g > thr, 1.0, 0.0)[..., None]
    if k == 0:
        out = (1 - bw) * np.array([250, 244, 232], np.float32) + bw * np.array([26, 18, 20], np.float32)
    else:
        out = bw * np.array([250, 244, 232], np.float32) + (1 - bw) * np.array([22, 16, 18], np.float32)
    if k >= 2:
        out = 0.5 * out + 0.5 * arr
    img = Image.fromarray(np.clip(out, 0, 255).astype(np.uint8)).convert("RGBA")
    lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
    d = ImageDraw.Draw(lay)
    rs = np.random.RandomState(11 + k)
    R = math.hypot(W, H)
    for j in range(46):                                    # 放射线：从击中点往外，粗细、长短不一
        a = rs.uniform(0, 2 * math.pi)
        r0 = rs.uniform(0.06, 0.2) * H
        r1 = R
        wdt = rs.uniform(0.004, 0.016) * H
        ca, sa = math.cos(a), math.sin(a)
        pts = [(cx + ca * r0, cy + sa * r0), (cx + ca * r1 - sa * wdt * 4, cy + sa * r1 + ca * wdt * 4),
               (cx + ca * r1 + sa * wdt * 4, cy + sa * r1 - ca * wdt * 4)]
        d.polygon(pts, fill=(col if j % 3 == 0 else (255, 250, 240)) + (int(rs.uniform(120, 220)),))
    # 锯齿星爆
    n = 14
    pts = []
    for j in range(2 * n):
        r = (0.16 if j % 2 == 0 else 0.07) * H * (1.0 + 0.25 * k) * rs.uniform(0.8, 1.2)
        a = j * math.pi / n
        pts.append((cx + math.cos(a) * r, cy + math.sin(a) * r))
    d.polygon(pts, fill=col + (235,))
    d.ellipse((cx - 0.045 * H, cy - 0.045 * H, cx + 0.045 * H, cy + 0.045 * H), fill=(255, 255, 250, 255))
    img.alpha_composite(lay)
    cv.paste(img, (0, 0))


def speed_vignette(cv, cx, cy, a, seed=0):
    """KO 慢放时：四周压暗 + 边上一圈淡淡的放射速度线（a 0..1）。"""
    if a <= 0.01:
        return
    W, H = cv.size
    lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
    d = ImageDraw.Draw(lay)
    rs = np.random.RandomState(seed)
    R = math.hypot(W, H)
    for j in range(64):
        ang = rs.uniform(0, 2 * math.pi)
        r0 = rs.uniform(0.42, 0.6) * R
        wdt = rs.uniform(0.0015, 0.005) * H
        ca, sa = math.cos(ang), math.sin(ang)
        d.polygon([(cx + ca * r0, cy + sa * r0), (cx + ca * R - sa * wdt * 6, cy + sa * R + ca * wdt * 6),
                   (cx + ca * R + sa * wdt * 6, cy + sa * R - ca * wdt * 6)], fill=(255, 250, 240, int(60 * a)))
    yy, xx = np.mgrid[0:H:4, 0:W:4]
    rr = np.sqrt(((xx - cx) / W) ** 2 + ((yy - cy) / H) ** 2)
    v = (np.clip((rr - 0.32) / 0.5, 0, 1) ** 1.5 * 160 * a).astype(np.uint8)
    vig = Image.fromarray(v).resize((W, H), Image.BILINEAR)
    dark = Image.new("RGBA", cv.size, (8, 4, 10, 0))
    dark.putalpha(vig)
    cv.alpha_composite(dark)
    cv.alpha_composite(lay)
