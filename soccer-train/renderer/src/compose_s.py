# -*- coding: utf-8 -*-
"""合成（PIL）：在 Blender 出的 3D 画面上叠转播包装。
python compose_s.py job.json 帧目录 输出目录 [a:b]

  比分条     顶部居中：两队队色块 + 头像 + 队名，中间大比分，下面一条比赛进度（第 N 步 / 1200）
  名牌       每个人头顶一枚队伍色小牌（名字；同队两人同一个造型时加 ①②）
  左上标签   job.tag（如"训练 30 分钟""纯享版"），回放时换成红点"回放"
  进球       金色"进球！"弹出 + 进球人的头像卡；乌龙球写"乌龙球"
  转场       回放前后一道斜着扫过去的队伍色擦屏
  终场       "终场"横幅 + 比分 + 胜方
信息栏位置按 1920 × 1080 设计，按帧的实际尺寸等比缩放。"""
import math
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import sframe
import sjob
import stl

_REPO_ROOT = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
FONT_CANDIDATES = [
    os.environ.get("SOCCER_FONT", ""),
    r"C:\Windows\Fonts\NotoSansSC-VF.ttf",
    r"C:\Windows\Fonts\msyhbd.ttc",
    r"C:\Windows\Fonts\msyh.ttc",
    r"C:\Windows\Fonts\simhei.ttf",
    "/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc",
    "/usr/share/fonts/truetype/noto/NotoSansSC-Bold.ttf",
]
FONT_VF = next((p for p in FONT_CANDIDATES if p and os.path.isfile(p)), "")
AVATAR_DIR = os.environ.get("SOCCER_AVATARS") or os.path.join(_REPO_ROOT, "boomerang", "renderer", "assets", "avatars")
AV_FILES = {"opus": "Claude_大_Opus.png", "deepseek": "DeepSeek.png", "glm": "GLM.png", "kimi": "Kimi.png", "qwen": "Qwen_千问.png",
            "mimo": "小米MiMo.png", "grok": "Grok.png", "doubao": "豆包.png", "gemini_s": "Gemini_小.png", "gemini": "Gemini.png",
            "fable": "Fable.png", "astra": "GPT_大_Astra.png", "sol": "GPT_小_Sol.png",
            "sonnet": "Sonnet.png", "haiku": "Haiku.png", "terra": "Terra.png", "luna": "Luna.png"}
AV_CROP = {"opus": (0.03, 0.04, 0.84), "deepseek": (0.0, 0.06, 0.82), "luna": (0.0, 0.22, 0.84)}
NAVY = (16, 22, 40)
GOLD = (255, 206, 72)
_F = {}


def font(size, weight="Bold"):
    k = (int(size), weight)
    if k not in _F:
        if FONT_VF:
            f = ImageFont.truetype(FONT_VF, max(6, int(size)))
            try:
                f.set_variation_by_name(weight)
            except Exception:
                pass
        else:
            f = ImageFont.load_default()
        _F[k] = f
    return _F[k]


def rgb(h):
    h = h.lstrip("#")
    return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))


def mixc(a, b, w):
    return tuple(int(a[i] * (1 - w) + b[i] * w) for i in range(3))


# ---------------------------------------------------------------------- 头像
_AV = {}


def bot_icon(size):
    s = size * 3
    im = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((0, 0, s - 1, s - 1), int(s * 0.22), fill=(206, 214, 226, 255))
    d.rounded_rectangle((s * 0.16, s * 0.2, s * 0.84, s * 0.78), int(s * 0.12), fill=(238, 241, 245, 255))
    d.rounded_rectangle((s * 0.24, s * 0.34, s * 0.76, s * 0.62), int(s * 0.06), fill=(28, 34, 48, 255))
    for cx in (0.38, 0.62):
        d.rounded_rectangle((s * (cx - 0.06), s * 0.4, s * (cx + 0.06), s * 0.53), int(s * 0.02), fill=(79, 240, 255, 255))
    d.rectangle((s * 0.47, s * 0.06, s * 0.53, s * 0.2), fill=(91, 101, 117, 255))
    d.ellipse((s * 0.43, s * 0.0, s * 0.57, s * 0.12), fill=(79, 240, 255, 255))
    return im.resize((size, size), Image.LANCZOS)


def avatar(key, size):
    k = (key, size)
    if k in _AV:
        return _AV[k]
    fn = os.path.join(AVATAR_DIR, AV_FILES.get(key, "-"))
    if key == "bot" or not os.path.isfile(fn):
        _AV[k] = bot_icon(size)
        return _AV[k]
    dx, dy, sc = AV_CROP.get(key, (0.0, 0.05, 0.84))
    im = Image.open(fn).convert("RGBA")
    a = np.array(im)[:, :, 3]
    ys, xs = np.where(a > 40)
    top, bot = ys.min(), ys.max()
    hh = bot - top
    band = ys < top + 0.16 * hh
    cx = xs[band].mean() + dx * 0.24 * hh
    cy = top + 0.1 * hh + dy * 0.24 * hh
    s = 0.24 * hh * sc
    crop = im.crop((int(cx - s / 2), int(cy - s / 2), int(cx + s / 2), int(cy + s / 2))).resize((size * 3, size * 3), Image.LANCZOS)
    bg = Image.new("RGBA", crop.size, (250, 246, 238, 255))
    bg.alpha_composite(crop)
    mask = Image.new("L", bg.size, 0)
    ImageDraw.Draw(mask).rounded_rectangle((0, 0, bg.size[0] - 1, bg.size[1] - 1), int(bg.size[0] * 0.22), fill=255)
    out = Image.new("RGBA", bg.size, (0, 0, 0, 0))
    out.paste(bg, (0, 0), mask)
    _AV[k] = out.resize((size, size), Image.LANCZOS)
    return _AV[k]


# ---------------------------------------------------------------------- 投影（和 Blender 相机一致：传感器宽 36、横向适配）
def project(cam, P, W, H):
    C = np.array(cam["loc"], float)
    T = np.array(cam["tgt"], float)
    f = T - C
    f /= np.linalg.norm(f)
    r = np.cross(f, [0, 0, 1.0])
    r /= np.linalg.norm(r)
    u = np.cross(r, f)
    d = np.array(P, float) - C
    z = d @ f
    if z < 0.1:
        return None
    k = cam["lens"] / (stl.SENSOR / 2.0)
    x = (d @ r) / z * k
    y = (d @ u) / z * k
    return (W / 2 * (1 + x), H / 2 - y * W / 2, z)


_HT = {}


def char_height(key):
    if key not in _HT:
        import voxchars
        import voxkit
        M = voxchars.build(key)
        zs = [q[2] for q in M.parts["head"].vox]
        _HT[key] = (max(zs) + 1) * voxkit.U * 1.4 * float(getattr(M, "scale", 1.0))
    return _HT[key] * _KC[0]


_KC = [1.0]           # 第三轮：人物比例（Composer 建好时间表后设）


# ---------------------------------------------------------------------- 画字（带描边 / 阴影）
def text_outline(d, xy, txt, ft, fill, stroke=(30, 20, 10), sw=4, anchor="mm"):
    d.text(xy, txt, font=ft, fill=fill, anchor=anchor, stroke_width=sw, stroke_fill=stroke)


def pill(d, box, fill, r=None):
    x0, y0, x1, y1 = box
    d.rounded_rectangle(box, int(r if r is not None else (y1 - y0) / 2), fill=fill)


class Composer:
    def __init__(self, job):
        self.job = job
        self.m, self.tl = sjob.build(job)
        _KC[0] = float(self.tl.o.char_k)
        self.tc = [rgb(c) for c in job["team_colors"]]
        m = self.m
        self.dup = [m.keys[0] == m.keys[1], m.keys[2] == m.keys[3]]
        self.probe = {}
        if job.get("debug") and job.get("probe") and os.path.isfile(job["probe"]):
            import json
            self.probe = {r["i"]: r for r in json.load(open(job["probe"], encoding="utf-8"))}

    # ------------------------------------------------------------------ 比分条
    def scoreboard(self, im, f, s):
        m = self.m
        d = ImageDraw.Draw(im)
        W = im.size[0]
        cx = W / 2
        y0 = 22 * s
        h = 76 * s
        cw = 150 * s            # 中间比分块宽
        tw = 400 * s            # 两边队伍块宽
        # 阴影
        sh = Image.new("RGBA", im.size, (0, 0, 0, 0))
        ImageDraw.Draw(sh).rounded_rectangle((cx - cw / 2 - tw - 6 * s, y0 + 6 * s, cx + cw / 2 + tw + 6 * s, y0 + h + 10 * s),
                                             int(18 * s), fill=(0, 0, 0, 110))
        im.alpha_composite(sh.filter(ImageFilter.GaussianBlur(10 * s)))
        d = ImageDraw.Draw(im)
        for side in (0, 1):
            col = self.tc[side]
            if side == 0:
                box = (cx - cw / 2 - tw, y0, cx - cw / 2, y0 + h)
            else:
                box = (cx + cw / 2, y0, cx + cw / 2 + tw, y0 + h)
            d.rounded_rectangle(box, int(16 * s), fill=mixc(NAVY, col, 0.18) + (236,))
            # 队色条（靠外侧）
            bw = 10 * s
            if side == 0:
                d.rounded_rectangle((box[0], box[1], box[0] + bw * 2, box[3]), int(8 * s), fill=col + (255,))
                d.rectangle((box[0] + bw, box[1], box[0] + bw * 2, box[3]), fill=mixc(NAVY, col, 0.18) + (236,))
            else:
                d.rounded_rectangle((box[2] - bw * 2, box[1], box[2], box[3]), int(8 * s), fill=col + (255,))
                d.rectangle((box[2] - bw * 2, box[1], box[2] - bw, box[3]), fill=mixc(NAVY, col, 0.18) + (236,))
            # 头像（两人同造型只放一个）
            keys = [m.keys[2 * side], m.keys[2 * side + 1]]
            if keys[0] == keys[1]:
                keys = keys[:1]
            av = int(54 * s)
            gap = int(6 * s)
            n = len(keys)
            for k, key in enumerate(keys):
                a = avatar(key, av)
                if side == 0:
                    x = int(box[0] + 22 * s + k * (av + gap))
                else:
                    x = int(box[2] - 22 * s - av - k * (av + gap))
                im.alpha_composite(a, (x, int(y0 + (h - av) / 2)))
            d = ImageDraw.Draw(im)
            # 队名（太长就缩字号）
            name = m.team_names[side]
            fs = 30 * s
            avail = tw - 40 * s - n * (av + gap) - 14 * s
            while fs > 14 * s and d.textlength(name, font=font(fs, "Bold")) > avail:
                fs -= 1
            if side == 0:
                tx = box[0] + 30 * s + n * (av + gap) + 4 * s
                d.text((tx, y0 + h / 2), name, font=font(fs, "Bold"), fill=(245, 247, 252), anchor="lm")
            else:
                tx = box[2] - 30 * s - n * (av + gap) - 4 * s
                d.text((tx, y0 + h / 2), name, font=font(fs, "Bold"), fill=(245, 247, 252), anchor="rm")
        # 中间比分
        sb = (cx - cw / 2 - 4 * s, y0 - 6 * s, cx + cw / 2 + 4 * s, y0 + h + 6 * s)
        d.rounded_rectangle(sb, int(18 * s), fill=(250, 250, 252, 250))
        a, b = f["score"]
        pulse = 0.0
        if f["kind"] == "celeb":
            pulse = max(0.0, 1.0 - f["sec"] / 1.2)
        g = m.goals[f["goal"]]["team"] if f.get("goal") is not None else None
        for side, v in ((0, a), (1, b)):
            col = (24, 28, 40)
            if g == side and pulse > 0:
                col = mixc(col, self.tc[side], pulse)
            x = cx - cw * 0.26 if side == 0 else cx + cw * 0.26
            d.text((x, y0 + h / 2 + 1 * s), str(v), font=font(54 * s * (1 + 0.25 * pulse * (g == side)), "Black"), fill=col, anchor="mm")
        d.text((cx, y0 + h / 2 - 2 * s), ":", font=font(40 * s, "Black"), fill=(120, 124, 140), anchor="mm")
        # 进度条
        py0 = y0 + h + 14 * s
        pw = 260 * s
        t = f["gt"]
        frac = t / max(1, m.n)
        d.rounded_rectangle((cx - pw / 2, py0, cx + pw / 2, py0 + 26 * s), int(13 * s), fill=NAVY + (210,))
        d.rounded_rectangle((cx - pw / 2 + 4 * s, py0 + 4 * s, cx - pw / 2 + 4 * s + (pw - 8 * s) * frac, py0 + 22 * s),
                            int(9 * s), fill=(90, 110, 150, 200))
        d.text((cx, py0 + 13 * s), "第 %d 步 / %d" % (int(t), m.n), font=font(16 * s, "Bold"), fill=(235, 240, 250), anchor="mm")

    # ------------------------------------------------------------------ 名牌
    def nametags(self, im, f, st, s):
        m = self.m
        W, H = im.size
        cam = f["cam"]
        tags = []
        for p, (x, y, h, pose) in enumerate(st["players"]):
            top = char_height(m.keys[p]) + (pose["dz"] + 0.22) * _KC[0]
            pr = project(cam, (x, y, top), W, H)
            if pr is None:
                continue
            name = m.labels[p] + (" " + "①②"[p % 2] if self.dup[p // 2] else "")
            tags.append((pr, name, p))
        if f["kind"] == "celeb":
            return
        d = ImageDraw.Draw(im)
        # 第三轮：机位拉远后两人站得近（双门将、贴身防守）名牌会叠在一起 → 近的不动，远的往上让开（连续推开，不跳）
        items = []
        for (px, py, z), name, p in sorted(tags, key=lambda q: q[0][2]):
            k = max(0.85, min(1.25, 12.0 / z))        # 机位拉远后名牌最小不低于 0.85（1080p 下约 16 像素字）
            fs = 19 * s * k
            ft = font(fs, "Bold")
            tw = d.textlength(name, font=ft)
            pad = 9 * s * k
            hh = fs + 9 * s * k
            box = [px - tw / 2 - pad, py - hh - 8 * s * k, px + tw / 2 + pad, py - 8 * s * k]
            for _ in range(3):
                for it in items:
                    ob = it[4]
                    if box[0] < ob[2] and box[2] > ob[0] and box[1] < ob[3] + 2 * s and box[3] > ob[1] - 2 * s:
                        dy = box[3] - (ob[1] - 3 * s)
                        box[1] -= dy
                        box[3] -= dy
            items.append((px, py, z, name, box, p, k, ft, hh))
        for px, py, z, name, box, p, k, ft, hh in sorted(items, key=lambda q: -q[2]):
            if box[2] < 0 or box[0] > W or box[3] < 0 or box[1] > H:
                continue
            col = self.tc[p // 2]
            lifted = box[3] < py - 8 * s * k - 1
            if lifted:
                d.line([(px, box[3]), (px, py - 2 * s)], fill=col + (220,), width=max(1, int(2 * s)))
            d.rounded_rectangle(tuple(box), int(hh / 2), fill=col + (235,), outline=(255, 255, 255, 200), width=max(1, int(2 * s)))
            d.polygon([(px - 6 * s * k, box[3] - 1), (px + 6 * s * k, box[3] - 1), (px, box[3] + 7 * s * k)], fill=col + (235,))
            d.text((px, (box[1] + box[3]) / 2), name, font=ft, fill=(255, 255, 255), anchor="mm")

    # ------------------------------------------------------------------ 左上标签 / 回放
    def corner(self, im, f, s, i):
        d = ImageDraw.Draw(im)
        x, y = 28 * s, 26 * s
        if f["kind"] == "replay":
            txt = "回放"
            ft = font(30 * s, "Black")
            tw = d.textlength(txt, font=ft)
            box = (x, y, x + tw + 70 * s, y + 52 * s)
            d.rounded_rectangle(box, int(14 * s), fill=(20, 20, 26, 220))
            if (i // 15) % 2 == 0:
                d.ellipse((x + 18 * s, y + 18 * s, x + 34 * s, y + 34 * s), fill=(255, 64, 64, 255))
            d.text((x + 46 * s, y + 26 * s), txt, font=ft, fill=(255, 255, 255), anchor="lm")
            d.text((box[2] + 12 * s, y + 26 * s), "慢动作 × %.1f" % self.tl.o.replay_speed, font=font(20 * s, "Bold"),
                   fill=(255, 255, 255), anchor="lm", stroke_width=int(3 * s), stroke_fill=(0, 0, 0))
            return
        tag = self.job.get("tag")
        if tag:
            ft = font(24 * s, "Bold")
            tw = d.textlength(tag, font=ft)
            d.rounded_rectangle((x, y, x + tw + 36 * s, y + 46 * s), int(12 * s), fill=NAVY + (215,))
            d.text((x + 18 * s, y + 23 * s), tag, font=ft, fill=(240, 244, 252), anchor="lm")

    def caption(self, im, s):
        cap = self.job.get("caption")
        if not cap:
            return
        d = ImageDraw.Draw(im)
        W, H = im.size
        ft = font(30 * s, "Bold")
        tw = d.textlength(cap, font=ft)
        box = (W / 2 - tw / 2 - 30 * s, H - 96 * s, W / 2 + tw / 2 + 30 * s, H - 44 * s)
        d.rounded_rectangle(box, int(14 * s), fill=NAVY + (215,))
        d.text((W / 2, (box[1] + box[3]) / 2), cap, font=ft, fill=(245, 247, 252), anchor="mm")

    # ------------------------------------------------------------------ 进球
    def goal_banner(self, im, f, s):
        m = self.m
        W, H = im.size
        g = m.goals[f["goal"]]
        sec = f["sec"]
        sc = self.tl.scorer(f["goal"])
        own = not (g["last"] is not None and g["last"] >= 0 and g["last"] // 2 == g["team"])
        col = self.tc[g["team"]]
        # 1) 大字"进球！"：0～0.25 秒弹出（放大回弹），1.9 秒后淡出
        a = 1.0 if sec < 0.95 else max(0.0, 1 - (sec - 0.95) / 0.25)     # 切近景之后就收掉，不挡脸
        if a > 0:
            u = min(1.0, sec / 0.25)
            k = 1.0 + 0.35 * (1 - u) + 0.08 * math.sin(min(1.0, sec / 0.6) * math.pi) * (sec > 0.25)
            txt = "乌龙球！" if own else "进球！"
            fs = int(150 * s * k)
            lay = Image.new("RGBA", im.size, (0, 0, 0, 0))
            d = ImageDraw.Draw(lay)
            cy = H * 0.40
            d.text((W / 2 + 6 * s, cy + 8 * s), txt, font=font(fs, "Black"), fill=(0, 0, 0, 120), anchor="mm")
            d.text((W / 2, cy), txt, font=font(fs, "Black"), fill=GOLD, anchor="mm", stroke_width=int(9 * s * k),
                   stroke_fill=(70, 34, 8))
            if a < 1:
                al = lay.split()[3].point(lambda v: int(v * a))
                lay.putalpha(al)
            im.alpha_composite(lay)
        # 2) 进球人卡片：0.5 秒起从下面滑上来
        if sec > 0.85:
            u = min(1.0, (sec - 0.85) / 0.3)
            e = 1 - (1 - u) ** 3
            out = 1.0 if sec < 2.3 else max(0.0, 1 - (sec - 2.3) / 0.3)
            d = ImageDraw.Draw(im)
            cw, ch = 560 * s, 104 * s
            x0 = W / 2 - cw / 2
            y0 = H - 40 * s - ch + (1 - e) * 160 * s + (1 - out) * 160 * s
            lay = Image.new("RGBA", im.size, (0, 0, 0, 0))
            dl = ImageDraw.Draw(lay)
            dl.rounded_rectangle((x0, y0, x0 + cw, y0 + ch), int(22 * s), fill=NAVY + (235,))
            dl.rounded_rectangle((x0, y0, x0 + 16 * s, y0 + ch), int(8 * s), fill=col + (255,))
            av = int(78 * s)
            key = m.keys[sc]
            lay.alpha_composite(avatar(key, av), (int(x0 + 32 * s), int(y0 + (ch - av) / 2)))
            name = m.labels[sc] + (" " + "①②"[sc % 2] if self.dup[sc // 2] else "")
            line1 = ("%s 碰进了自家球门" % m.labels[g["last"]]) if own and g["last"] is not None and g["last"] >= 0 else ("%s 进球" % name)
            dl.text((x0 + 130 * s, y0 + 36 * s), line1, font=font(34 * s, "Black"), fill=(255, 255, 255), anchor="lm")
            dl.text((x0 + 130 * s, y0 + 74 * s), "%s  %d : %d" % (m.team_names[g["team"]], g["sA"], g["sB"]),
                    font=font(22 * s, "Bold"), fill=mixc((255, 255, 255), col, 0.35), anchor="lm")
            if out < 1:
                lay.putalpha(lay.split()[3].point(lambda v: int(v * out)))
            im.alpha_composite(lay)

    def final_banner(self, im, f, s):
        m = self.m
        W, H = im.size
        a, b = m.final
        u = min(1.0, f["sec"] / 0.3)
        lay = Image.new("RGBA", im.size, (0, 0, 0, 0))
        d = ImageDraw.Draw(lay)
        cy = H * 0.5
        d.rectangle((0, cy - 80 * s, W, cy + 80 * s), fill=NAVY + (int(200 * u),))
        d.text((W / 2, cy - 30 * s), "终场", font=font(44 * s, "Black"), fill=(255, 255, 255, int(255 * u)), anchor="mm")
        if a != b:
            w = 0 if a > b else 1
            txt = "%s  %d : %d  %s" % (m.team_names[0], a, b, m.team_names[1])
        else:
            txt = "%s  %d : %d  %s（平局）" % (m.team_names[0], a, b, m.team_names[1])
        d.text((W / 2, cy + 30 * s), txt, font=font(36 * s, "Bold"), fill=GOLD + (int(255 * u),), anchor="mm")
        im.alpha_composite(lay)

    # ------------------------------------------------------------------ 转场：斜着扫过去的队伍色擦屏
    def wipe(self, im, f, s):
        w = f["wipe"]
        W, H = im.size
        g = self.m.goals[f["goal"]] if f.get("goal") is not None else None
        col = self.tc[g["team"]] if g else (80, 90, 120)
        # w：-1 → 0 盖上（从左往右），0 → 1 揭开（继续往右走）
        pos = (w + 1) / 2                          # 0..1
        slant = H * 0.45
        span = W + slant
        lead = -slant + pos * 2 * span * 0.62
        lay = Image.new("RGBA", im.size, (0, 0, 0, 0))
        d = ImageDraw.Draw(lay)
        band = W * 1.0
        for (off, c, wd) in ((0, (255, 255, 255), 0.06), (0.06, col, 1.0), (1.06, (255, 255, 255), 0.05)):
            x1 = lead - off * band
            x0 = x1 - wd * band
            d.polygon([(x0, H), (x1, H), (x1 + slant, 0), (x0 + slant, 0)], fill=c + (255,))
        if abs(w) < 0.6:
            d.text((W / 2, H / 2), "回放" if f.get("wipe_tag") == "in" else "回到比赛", font=font(90 * s, "Black"),
                   fill=(255, 255, 255, 255), anchor="mm", stroke_width=int(5 * s), stroke_fill=mixc(col, (0, 0, 0), 0.5))
        im.alpha_composite(lay)


    # ------------------------------------------------------------------ 判定叠加自查（job["debug"] = true）
    def debug_overlay(self, im, f, st, s, i):
        """画引擎判定：身体圆 RP、踢球够得着的圈 KICK_REACH（冷却为 0 时绿色实线，冷却中灰色虚线 + 剩几步）、球的圆 RB；
        两只脚的触球点（青点；IK 贴球的那几帧换成品红圈）；本步附近的 kick / touch / bump / nokick 事件文字。"""
        import bisect as _bs
        m = self.m
        if f["kind"] not in ("live", "replay", "kickoff"):
            return
        W, H = im.size
        cam = f["cam"]
        S_ = 1 / 700.0
        ov = Image.new("RGBA", im.size, (0, 0, 0, 0))
        d = ImageDraw.Draw(ov)
        gt = f["gt"]
        t0 = int(math.floor(gt))

        def circle(cx, cy, r, z, col, wd, dash=False, n=64):
            pts = []
            for k in range(n + 1):
                a = 2 * math.pi * k / n
                pr = project(cam, (cx + r * math.cos(a), cy + r * math.sin(a), z), W, H)
                pts.append(None if pr is None else (pr[0], pr[1]))
            for k in range(n):
                if pts[k] is None or pts[k + 1] is None or (dash and k % 4 >= 2):
                    continue
                d.line([pts[k], pts[k + 1]], fill=col, width=wd)

        def label(P3, txt, col, size=20):
            pr = project(cam, P3, W, H)
            if pr is None:
                return
            ft = font(size * s, "Bold")
            d.text((pr[0], pr[1]), txt, font=ft, fill=col, anchor="mm", stroke_width=max(1, int(3 * s)), stroke_fill=(0, 0, 0, 255))

        bx, by = st["ball"]
        circle(bx, by, m.RB * S_, 0.02, (255, 255, 255, 255), max(2, int(3 * s)))
        pr = project(cam, (bx, by, m.RB * S_), W, H)
        if pr:
            d.line([(pr[0] - 6 * s, pr[1]), (pr[0] + 6 * s, pr[1])], fill=(255, 255, 255, 255), width=max(1, int(2 * s)))
            d.line([(pr[0], pr[1] - 6 * s), (pr[0], pr[1] + 6 * s)], fill=(255, 255, 255, 255), width=max(1, int(2 * s)))
        reach = m.cfg.get("KICK_REACH", 500) * S_
        for p, (x, y, h, pose) in enumerate(st["players"]):
            col = self.tc[p // 2]
            x, y = pose.get("phys", (x, y))          # 判定圆画在判定位置（画面上的身体前冲时会离开圆心）
            circle(x, y, m.RP * S_, 0.02, (255, 255, 255, 255), max(4, int(6 * s)))
            circle(x, y, m.RP * S_, 0.02, col + (255,), max(2, int(4 * s)))
            cd = m.cd[min(t0, m.n)][p]
            if cd == 0:
                circle(x, y, reach, 0.02, (60, 255, 110, 255), max(3, int(4 * s)))
            else:
                circle(x, y, reach, 0.02, (235, 235, 235, 255), max(3, int(4 * s)), dash=True)
                label((x, y + reach, 0.05), "冷却%d" % cd, (200, 200, 200, 255), 16)
        # 脚的触球点
        row = self.probe.get(i) if getattr(self, "probe", None) else None
        if row:
            for p in range(4):
                for leg, P3 in row["pl"][p]["toe"].items():
                    pr = project(cam, P3, W, H)
                    if pr is None:
                        continue
                    er = row["pl"][p]["err"].get(leg)
                    r = 5 * s
                    if er and er[1]:
                        d.ellipse((pr[0] - 2 * r, pr[1] - 2 * r, pr[0] + 2 * r, pr[1] + 2 * r), outline=(255, 60, 220, 255), width=max(2, int(3 * s)))
                    d.ellipse((pr[0] - r, pr[1] - r, pr[0] + r, pr[1] + r), fill=(60, 240, 255, 255))
        # 事件
        lines = []
        for k in m.kicks:
            u = gt - k["t"]
            if -0.6 <= u <= 1.2:
                px, py = m.pos[k["t"]][k["p"]]
                b0 = m.ball[k["t"]]
                dd = math.hypot(b0[0] - px, b0[1] - py) / S_
                label((b0[0], b0[1], 0.55), "踢 %s %.0f %s" % (m.labels[k["p"]] + "①②"[k["p"] % 2], k["power"] * 800, k["kind"]),
                      (255, 230, 60, 255), 22)
                lines.append("第 %d 步 踢球：%s%s 距离 %.0f ≤ 500，力度 %.0f（%s）" % (k["t"], m.labels[k["p"]], "①②"[k["p"] % 2], dd, k["power"] * 800, k["kind"]))
        for e in m.touches:
            u = gt - (e["t"] + 1)
            if -0.8 <= u <= 0.8:
                q = e["p"]
                label((m.pos[e["t"] + 1][q][0], m.pos[e["t"] + 1][q][1], 1.0), "撞球" if e["bounce"] else "贴球", (255, 150, 60, 255), 18)
                lines.append("第 %d 步 球撞身体：%s%s%s" % (e["t"], m.labels[q], "①②"[q % 2], "（反弹）" if e["bounce"] else "（只推开）"))
        for e in m.bumps:
            u = gt - (e["t"] + 1)
            if -0.6 <= u <= 0.8:
                a_, b_ = m.pos[min(m.n, e["t"] + 1)][e["a"]], m.pos[min(m.n, e["t"] + 1)][e["b"]]
                label(((a_[0] + b_[0]) / 2, (a_[1] + b_[1]) / 2, 1.3), "相撞", (230, 120, 255, 255), 18)
        for e in m.nokicks:
            if e["t"] == t0:
                q = e["p"]
                if e["why"] == "cooldown":
                    lines.append("第 %d 步 %s%s 想踢但冷却中（还剩 %d）→ 不出脚" % (t0, m.labels[q], "①②"[q % 2], e["val"]))
                elif e["val"] <= 700:
                    lines.append("第 %d 步 %s%s 想踢但够不着（距离 %d > 500）→ 不出脚" % (t0, m.labels[q], "①②"[q % 2], e["val"]))
        im.alpha_composite(ov)
        d = ImageDraw.Draw(im)
        y = H - 40 * s - 30 * s * min(8, len(lines))
        d.rounded_rectangle((16 * s, y - 50 * s, 1000 * s, H - 20 * s), int(12 * s), fill=(0, 0, 0, 170))
        d.text((30 * s, y - 28 * s), "判定叠加  帧 %d  第 %.2f 步  %s" % (i, gt, f["kind"]), font=font(22 * s, "Bold"), fill=(255, 255, 255), anchor="lm")
        for k, ln in enumerate(lines[:8]):
            d.text((30 * s, y + 30 * s * k), ln, font=font(20 * s, "Medium"), fill=(255, 240, 200), anchor="lm")

    # ------------------------------------------------------------------ 一帧
    def frame(self, src, i):
        f = self.tl.frames[i]
        im = Image.open(src).convert("RGBA")
        s = im.size[0] / 1920.0
        st = sframe.frame_state(self.m, self.tl, f)
        if f["kind"] == "replay":
            # 回放：画面边上压一点暗角 + 两条上下黑边
            d = ImageDraw.Draw(im)
            bh = int(36 * s)
            d.rectangle((0, 0, im.size[0], bh), fill=(0, 0, 0, 255))
            d.rectangle((0, im.size[1] - bh, im.size[0], im.size[1]), fill=(0, 0, 0, 255))
        if self.job.get("names_on", True):
            self.nametags(im, f, st, s)
        if self.job.get("hud", True):
            self.scoreboard(im, f, s)
        self.corner(im, f, s, i)
        if f["kind"] == "celeb":
            self.goal_banner(im, f, s)
        if f["kind"] == "final":
            self.final_banner(im, f, s)
        self.caption(im, s)
        if self.job.get("debug"):
            self.debug_overlay(im, f, st, s, i)
        if f.get("wipe") is not None:
            self.wipe(im, f, s)
        return im.convert("RGB")


def main():
    a = sys.argv[1:]
    job = sjob.load(a[0])
    src, out = a[1], a[2]
    C = Composer(job)
    lo, hi = 0, C.tl.n
    if len(a) > 3:
        if ":" in a[3]:
            lo, hi = [int(v) for v in a[3].split(":")]
        else:
            idx = [int(v) for v in a[3].split(",")]
    os.makedirs(out, exist_ok=True)
    frames = range(lo, min(hi, C.tl.n)) if not (len(a) > 3 and ":" not in a[3]) else idx
    done = 0
    for i in frames:
        dst = os.path.join(out, "%05d.jpg" % i)
        if os.path.exists(dst):
            continue
        fn = os.path.join(src, "%05d.jpg" % i)
        if not os.path.exists(fn):
            fn = os.path.join(src, "f%05d.png" % i)
        if not os.path.exists(fn):
            continue
        C.frame(fn, i).save(dst, quality=93)
        done += 1
    print("COMPOSED", done)


if __name__ == "__main__":
    main()
