# -*- coding: utf-8 -*-
"""合成（PIL）：渲染帧 + 格斗信息栏 + 大招切立绘 + 压暗 + 连击数 + K.O. → 成片帧。
python compose13.py <渲染帧目录> <输出目录> [a:b]
信息栏照第 12 集的画风（奶白圆角底板、深色字、Noto Sans SC），排成格斗游戏的样子：
左右两条血条（受伤后先留一段白色"残血"再缩回去）、3 格能量、头像、名字、技能，中间倒计时。"""
import math
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import source
import timeline as TL
import jhui13 as JH

FONT_VF = r"C:\Windows\Fonts\NotoSansSC-VF.ttf"
FONT_VF = __import__("os").environ.get("FIGHT_FONT") or FONT_VF
import paths13 as PATHS
V2 = os.path.join(PATHS.ART, "v2")                      # 开源版：立绘在仓库顶层 art/
AV_FILES = {"opus": "Claude_大_Opus.png", "deepseek": "DeepSeek.png", "glm": "GLM.png", "kimi": "Kimi.png", "qwen": "Qwen_千问.png",
            "mimo": "小米MiMo.png", "grok": "Grok.png", "doubao": "豆包.png", "gemini_s": "Gemini_小.png", "gemini": "Gemini.png",
            "fable": "Fable.png", "astra": "GPT_大_Astra.png", "sol": "GPT_小_Sol.png",
            "sonnet": "Sonnet.png", "haiku": "Haiku.png", "terra": "Terra.png", "luna": "Luna.png", "minimax": "MiniMax.png",
            "motif": "Motif.png", "cohere": "Cohere.png", "k2": "K2.png", "sarvam": "Sarvam.png"}   # 12-15 外模四位
AV_CROP = {"opus": (0.03, 0.04, 0.84), "deepseek": (0.0, 0.06, 0.82), "luna": (0.0, 0.22, 0.84),
           "step": (-0.14, 0.24, 0.84), "mistral": (-0.1, 0.12, 0.84),
           "motif": (-0.05, 0.06, 0.9), "cohere": (-0.02, 0.06, 0.86), "k2": (-0.04, 0.07, 0.88)}   # 12-15 外模四位：头顶发饰把中心往右拉，往回挪一点、放宽一点
ART_FILES = {"opus": "Opus.png", "deepseek": "DeepSeek.png", "glm": "GLM.png", "kimi": "Kimi.png", "qwen": "Qwen.png",
             "mimo": "MiMo.png", "grok": "Grok.png", "gemini": "Gemini.png", "fable": "Fable.png",
             "sonnet": "Sonnet.png", "haiku": "Haiku.png", "terra": "Terra.png", "luna": "Luna.png", "minimax": "MiniMax.png",
             "motif": "Motif.png", "cohere": "Cohere.png", "k2": "K2.png", "sarvam": "Sarvam.png"}
# 11-30 新四位：头像源 / 透明立绘可能晚到。头像没有 → 用透明立绘取头像 → 再没有就画一块主色字母方块；大招切立绘没有文件 → 只有色带
# 12-15 补三位：Step（阶跃）、Mistral 沿用第 7 集旧形象（不在正式形象 v2 里），大招立绘和头像都直接用旧形象透明图（1920×1080 横版大画布）
# 开源版：不在 art/v2 里的角色逐个指到仓库里的图
ART_ABS = {"astra": os.path.join(PATHS.ART, "portraits", "GPT_大_Astra.png"), "sol": os.path.join(PATHS.ART, "portraits", "GPT_小_Sol.png"),
           "gemini_s": os.path.join(V2, "portraits_small", "Gemini_小.png"), "opus": os.path.join(V2, "portraits", "Opus.png"),
           "doubao": os.path.join(PATHS.AVATARS, "豆包.png"), "mistral": os.path.join(PATHS.AVATARS, "Mistral.png"),
           "step": os.path.join(PATHS.AVATARS, "阶跃.png")}
# 立绘上半身 / 头像的中心横坐标（占不透明区域宽度的比例）：头顶一带被马尾、围巾拉偏时用它指定脸的位置
ART_ABS["opus56"] = ART_ABS["opus"]
ART_FILES["helium"] = ART_FILES["gemini"]
ART_CX = {}                                        # 开源版带的是已经裁过的头像图，不用另指脸的位置


RENDER_ROOT = PATHS.ROOT
MASK_DIR = os.path.join(RENDER_ROOT, "素材", "蒙面")
CARD_DIR = os.path.join(RENDER_ROOT, "素材", "名号卡")
FONT_XK = r"C:\Windows\Fonts\STXINGKA.TTF"           # 12-16 美化：名号用华文行楷（毛笔感）
FONT_SERIF = r"C:\Windows\Fonts\NotoSerifSC-VF.ttf"
if not __import__("os").path.isfile(FONT_XK):      # 没有华文行楷（随 Office 安装）就用宋体
    FONT_XK = FONT_SERIF


def mask_file(key, kind):
    """12-16 美化：蒙面高手的立绘 / 头像（kind = 立绘 / 头像）。Neon 画好的正式图 <名号>_<kind>.png 优先，没有就用占位
    <名号>_<kind>_占位.png（maskart13.py 拿蒙面体素渲的）。12-19：支持听雨楼主揭面版 rain_open。"""
    if key == "rain_open":
        for nm in ("听雨楼主_揭面_%s.png" % kind, "听雨楼主_%s.png" % kind, "听雨楼主_%s_占位.png" % kind):
            p = os.path.join(MASK_DIR, nm)
            if os.path.isfile(p):
                return p
        return None
    if not key.startswith("mask_"):
        return None
    import voxchars
    lab = voxchars.label(key)
    for nm in ("%s_%s.png" % (lab, kind), "%s_%s_占位.png" % (lab, kind)):
        p = os.path.join(MASK_DIR, nm)
        if os.path.isfile(p):
            return p
    return None


def art_path(key):
    """大招切立绘用的透明全身立绘。12-01：Astra / Sol / 豆包 / 小 Gemini 没有 立绘_透明（GPT 家和豆包沿用旧版，小 Gemini 只有
    头像源），改用 渲染器头像源 里同一张透明全身图（portrait() 按不透明区域裁上半身，横版大画布也能用）。"""
    if key == "mask_fish":
        return None
    if key.startswith("mask_") or key == "rain_open":
        return mask_file(key, "立绘")
    p = ART_ABS.get(key)
    if p and os.path.isfile(p):
        return p
    p = os.path.join(V2, "portraits", ART_FILES.get(key, "-"))
    if key in ART_FILES and os.path.isfile(p):
        return p
    return None
INK = (46, 40, 36)
SUB = (128, 118, 108)
PANEL = (255, 252, 246, 232)
PANEL_SOLID = (255, 252, 246, 255)     # 12-16 第八轮小修：横幅用不透明底
SUB_DARK = (92, 82, 74)                # 12-16 第八轮小修：横幅副标题（原 SUB 在奶白底上对比只有 4:1）
_F = {}


def font(size, weight="Bold", path=None):
    k = (size, weight, path)
    if k not in _F:
        if path is not None:                           # 12-16 美化：行楷 / 宋体
            f = ImageFont.truetype(path, max(6, int(size)))
            if path == FONT_SERIF:
                try:
                    f.set_variation_by_name(weight)
                except Exception:
                    pass
            _F[k] = f
            return f
        f = ImageFont.truetype(FONT_VF, max(6, int(size)))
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


_AV = {}


def avatar(key, size):
    k = (key, size)
    if k in _AV:
        return _AV[k]
    if key == "opus56":
        with Image.open(os.path.join(PATHS.AVATARS, "opus56.png")) as src:
            _AV[k] = src.convert("RGBA").resize((size, size), Image.LANCZOS)
        return _AV[k]
    if key == "mask_fish":
        tile = Image.new("RGBA", (size, size))
        draw = ImageDraw.Draw(tile)
        draw.rounded_rectangle((0, 0, size - 1, size - 1), int(size * .22), fill=(39, 50, 64))
        draw.text((size * .5, size * .45), "?", font=font(size * .83, "Black"), fill=(255, 249, 223), anchor="mm")
        _AV[k] = tile
        return tile
    mf = mask_file(key, "头像")
    if mf:                                             # 12-16 美化：蒙面高手的头像是方图，直接缩放、切圆角
        im = Image.open(mf).convert("RGBA").resize((size * 3, size * 3), Image.LANCZOS)
        import voxchars                                # 12-18：三位蒙面高手的头像底各用自己的主色调淡（原来同一个灰底，同场两个头像分不清）
        bg = Image.new("RGBA", im.size, mixc(rgb(voxchars.color(key)), (255, 255, 255), 0.5) + (255,))
        bg.alpha_composite(im)
        mask = Image.new("L", bg.size, 0)
        ImageDraw.Draw(mask).rounded_rectangle((0, 0, bg.size[0] - 1, bg.size[1] - 1), int(bg.size[0] * 0.22), fill=255)
        out = Image.new("RGBA", bg.size, (0, 0, 0, 0))
        out.paste(bg, (0, 0), mask)
        _AV[k] = out.resize((size, size), Image.LANCZOS)
        return _AV[k]
    fn = art_path(key)                                 # 开源版：头像直接从同一张立绘上裁
    if not fn:
        import voxchars
        col = rgb(voxchars.color(key))
        im = Image.new("RGBA", (size * 3, size * 3), (0, 0, 0, 0))
        dd = ImageDraw.Draw(im)
        dd.rounded_rectangle((0, 0, size * 3 - 1, size * 3 - 1), int(size * 3 * 0.22), fill=mixc(col, (255, 255, 255), 0.55) + (255,))
        dd.text((size * 1.5, size * 1.5), voxchars.label(key)[:1], font=font(size * 1.7, "Black"), fill=mixc(col, INK, 0.5), anchor="mm")
        _AV[k] = im.resize((size, size), Image.LANCZOS)
        return _AV[k]
    dx, dy, sc = AV_CROP.get(key, (0.0, 0.05, 0.84))
    im = Image.open(fn).convert("RGBA")
    a = np.array(im)[:, :, 3]
    ys, xs = np.where(a > 40)
    top, bot = ys.min(), ys.max()
    hh = bot - top
    band = ys < top + 0.16 * hh
    cx = xs[band].mean() + dx * 0.24 * hh
    if key in ART_CX:
        cx = xs.min() + ART_CX[key] * (xs.max() - xs.min()) + dx * 0.24 * hh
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


_ART = {}


def portrait(key, h):
    """立绘上半身（头到胸），按高度 h 缩放，带一圈主色的柔光。"""
    k = (key, h)
    if k in _ART:
        return _ART[k]
    im = Image.open(art_path(key)).convert("RGBA")
    a = np.array(im)[:, :, 3]
    ys, xs = np.where(a > 40)
    top, bot = ys.min(), ys.max()
    hh = bot - top
    band = ys < top + 0.2 * hh
    cx = xs[band].mean()
    if key in ART_CX:
        cx = xs.min() + ART_CX[key] * (xs.max() - xs.min())
    ch = 0.5 * hh
    cw = ch * 0.95
    crop = im.crop((int(cx - cw / 2), int(top - 0.02 * hh), int(cx + cw / 2), int(top + ch)))
    sc = h / crop.size[1]
    crop = crop.resize((int(crop.size[0] * sc), int(h)), Image.LANCZOS)
    # 下沿渐隐
    al = np.array(crop)[:, :, 3].astype(float)
    fade = np.clip((crop.size[1] - np.arange(crop.size[1])) / (0.25 * crop.size[1]), 0, 1)[:, None]
    al *= fade
    if key in ART_CX:                                  # 旧形象横版大画布：马尾、围巾伸出裁切框，左右两边也渐隐，免得一刀切
        xs_ = np.arange(crop.size[0])
        al *= np.clip(np.minimum(xs_, crop.size[0] - 1 - xs_) / (0.14 * crop.size[0]), 0, 1)[None, :]
    arr = np.array(crop)
    arr[:, :, 3] = al.astype(np.uint8)
    crop = Image.fromarray(arr)
    _ART[k] = crop
    return crop


def paste(cv, layer, x, y):
    x, y = int(x), int(y)
    sx, sy = max(0, -x), max(0, -y)
    ex, ey = min(layer.size[0], cv.size[0] - x), min(layer.size[1], cv.size[1] - y)
    if ex <= sx or ey <= sy:
        return
    cv.alpha_composite(layer.crop((sx, sy, ex, ey)), (x + sx, y + sy))


def shadow_panel(cv, box, r, fill=PANEL, blur=10, alpha=60):
    box = [int(v) for v in box]
    pad = blur * 3
    sh = Image.new("RGBA", (box[2] - box[0] + pad * 2, box[3] - box[1] + pad * 2), (0, 0, 0, 0))
    ImageDraw.Draw(sh).rounded_rectangle((pad, pad + 4, sh.size[0] - pad, sh.size[1] - pad + 4), r, fill=(30, 40, 30, alpha))
    sh = sh.filter(ImageFilter.GaussianBlur(blur))
    paste(cv, sh, box[0] - pad, box[1] - pad)
    p = Image.new("RGBA", (box[2] - box[0], box[3] - box[1]), (0, 0, 0, 0))
    ImageDraw.Draw(p).rounded_rectangle((0, 0, p.size[0] - 1, p.size[1] - 1), r, fill=fill)
    paste(cv, p, box[0], box[1])


def text_outline(d, xy, s, ft, fill, outline, w, anchor="la"):
    d.text(xy, s, font=ft, fill=fill, anchor=anchor, stroke_width=w, stroke_fill=outline)


def slant_poly(x0, y0, w, h, sl, mirror):
    """斜切的长条：靠中间那一头斜着切。"""
    if not mirror:
        return [(x0, y0), (x0 + w, y0), (x0 + w - sl, y0 + h), (x0, y0 + h)]
    return [(x0, y0), (x0 + w, y0), (x0 + w, y0 + h), (x0 + sl, y0 + h)]


def ease_out_back(u):
    """第八轮：气泡弹出（稍微冲过头再回来）。"""
    c = 1.70158
    u = max(0.0, min(1.0, u))
    return 1 + (c + 1) * (u - 1) ** 3 + c * (u - 1) ** 2


class Composer:
    def __init__(self, m, tl):
        self.m, self.tl = m, tl
        n = tl.n
        F = len(m.fighters)
        self.hp = np.zeros((n, F))
        self.en = np.zeros((n, F))
        self.alive = np.ones((n, F), dtype=bool)
        for i in range(n):
            gt = tl.frames[i]["gt"]
            for k in range(F):
                st = m.at(k, gt)
                self.hp[i, k] = st["hp"]
                self.en[i, k] = st["en"]
                self.alive[i, k] = st.get("alive", True)
        self.lag = self.hp.copy()
        hold = np.zeros(F)
        for i in range(1, n):
            for k in range(F):
                if self.hp[i, k] < self.hp[i - 1, k] - 0.5:
                    hold[k] = 14
                if hold[k] > 0:
                    self.lag[i, k] = max(self.hp[i, k], self.lag[i - 1, k])
                    hold[k] -= 1
                else:
                    self.lag[i, k] = max(self.hp[i, k], self.lag[i - 1, k] - m.hpmax(k) * 0.013)
        # 连击：同一个人对同一个人 30 步内连续打中算一串（大招每一刀也算）
        self.combo = []
        last = {}
        for e in sorted([e for e in m.events if e["type"] == "hit"], key=lambda e: e["s"]):
            a = e["att"]
            if a in last and e["s"] - last[a][0] < 30 and last[a][2] == e["vic"]:
                cnt = last[a][1] + 1
            else:
                cnt = 1
            last[a] = (e["s"], cnt, e["vic"])
            if cnt >= 2:
                self.combo.append(dict(f=e["f"], att=a, n=cnt, s=e["s"]))
        self.ko = [e for e in m.events if e["type"] == "ko"]
        self.beam = [e for e in m.events if e["type"] == "beam"]
        self.sup = tl.supers
        self.ko_out = {e["who"]: e for e in self.ko}
        sh = getattr(m, "shrink", (600, 1350))[0]
        self.shrink_f = tl.frame_of(sh) if m.wall and (m.end_step if m.end_step is not None else m.n - 1) >= sh else None
        # 第八轮（12-16）：队伍颜色、误伤、台词
        self.layout = getattr(tl, "layout", "quad" if F > 2 else "duel")
        self.tcol = [rgb(TL.team_hex(m, k)) if TL.team_hex(m, k) else None for k in range(F)]
        self.ff = [e for e in m.events if e["type"] == "hit" and m.same_team(e.get("att"), e.get("vic")) and e.get("f", -1) >= 0]
        self.says = [d for d in getattr(m, "says", []) if d.get("f", -1) >= 0]
        for d in self.says:
            d["f1"] = tl.frame_of(d["s"] + d["dur"])
        # 信息栏下沿（1920 宽时的像素）：一排小卡 112；倒计时挂在下面（队数为奇数、Boss 局）时正中到 160
        self.hud_bottom = 150
        if self.layout == "row":
            G = len(m.team_ids()) if m.team_mode() else F
            self.hud_bottom = 112 if G % 2 == 0 else 160
        elif self.layout == "boss":
            self.hud_bottom = 160
        self.bubble_rects = []
        self.g38 = getattr(tl, "g38_plan", None) is not None
        if self.g38:
            import g38_director
            g38_director.init_composer(self)

    # -------------------------------------------------------------- 投影（和 Blender 镜头一致）
    def project(self, i, P, W, H):
        C, L, lens = self.tl.cam(i)
        C, L, P = np.array(C), np.array(L), np.array(P, dtype=float)
        f = L - C
        f /= np.linalg.norm(f)
        r = np.cross(f, [0, 0, 1.0])
        r /= np.linalg.norm(r)
        u = np.cross(r, f)
        d = P - C
        x, y, z = d @ r, d @ u, d @ f
        k = lens / TL.SENSOR
        return W * (0.5 + x / z * k), H * 0.5 - y / z * k * W

    @staticmethod
    def fade(lay, a):
        if a >= 1:
            return lay
        arr = np.array(lay)
        arr[:, :, 3] = (arr[:, :, 3] * max(0.0, a)).astype(np.uint8)
        return Image.fromarray(arr)

    # -------------------------------------------------------------- 信息栏
    def hud(self, cv, i, s):
        m = self.m
        W, H = cv.size
        d = ImageDraw.Draw(cv)
        gt = self.tl.frames[i]["gt"]
        for k in range(2):
            fd = m.fighters[k]
            col = rgb(fd["color"])
            mirror = k == 1
            px0 = 22 * s if not mirror else W - 22 * s - 860 * s
            pw, ph = 860 * s, 132 * s
            shadow_panel(cv, (px0, 16 * s, px0 + pw, 16 * s + ph), int(22 * s))
            d = ImageDraw.Draw(cv)
            # 主色细边
            d.rounded_rectangle((px0, 16 * s, px0 + pw, 16 * s + ph), int(22 * s), outline=col + (255,), width=max(1, int(3 * s)))
            av = avatar(fd["key"], int(104 * s))
            ax = px0 + 14 * s if not mirror else px0 + pw - 14 * s - av.size[0]
            d.rounded_rectangle((ax - 4 * s, 30 * s - 4 * s, ax + av.size[0] + 4 * s, 30 * s + av.size[1] + 4 * s),
                                int(26 * s), fill=col + (255,))
            paste(cv, av, ax, 30 * s)
            # 名字 + 技能
            bx0 = px0 + 136 * s if not mirror else px0 + 24 * s
            bw = 700 * s
            nm_ft = font(32 * s, "Bold")
            sk_ft = font(25 * s, "Black")          # 第五轮：技能名 19 → 25，手机上看得清
            name = fd["name"]
            if not mirror:
                d.text((bx0, 22 * s), name, font=nm_ft, fill=INK)
                tw = d.textlength(name, font=nm_ft)
                tx = bx0 + tw + 14 * s
            else:
                d.text((bx0 + bw, 22 * s), name, font=nm_ft, fill=INK, anchor="ra")
                tw = d.textlength(name, font=nm_ft)
                tx = bx0 + bw - tw - 14 * s - d.textlength(fd["skill_name"], font=sk_ft) - 26 * s
            sw = d.textlength(fd["skill_name"], font=sk_ft) + 26 * s
            d.rounded_rectangle((tx, 25 * s, tx + sw, 61 * s), int(18 * s), fill=col + (255,))
            lum = 0.3 * col[0] + 0.59 * col[1] + 0.11 * col[2]
            d.text((tx + sw / 2, 43 * s), fd["skill_name"], font=sk_ft, fill=(40, 30, 26) if lum > 170 else (255, 255, 255), anchor="mm")
            # 血条
            by, bh, sl = 68 * s, 30 * s, 16 * s
            d.polygon(slant_poly(bx0, by, bw, bh, sl, mirror), fill=(58, 50, 46, 235))
            hp, lag = self.hp[i, k] / m.hpmax(k), self.lag[i, k] / m.hpmax(k)
            inset = 3 * s

            def bar(frac, fill):
                if frac <= 0.001:
                    return
                w = (bw - 2 * inset) * frac
                if not mirror:      # 左边的人：血条从中间往左缩（右端靠中间）
                    x1 = bx0 + bw - inset
                    poly = slant_poly(x1 - w, by + inset, w, bh - 2 * inset, sl * 0.8, False)
                else:
                    x0 = bx0 + inset
                    poly = slant_poly(x0, by + inset, w, bh - 2 * inset, sl * 0.8, True)
                d.polygon(poly, fill=fill)
            bar(lag, (255, 248, 236, 255))
            low = hp < 0.3
            main = mixc(col, (255, 72, 60), 0.55) if low else col
            bar(hp, main + (255,))
            # 血条上半截一道亮光
            if hp > 0.001:
                w = (bw - 2 * inset) * hp
                x0 = bx0 + bw - inset - w if not mirror else bx0 + inset
                d.rectangle((x0 + (sl if mirror else 0) * 0.3, by + inset, x0 + w - (0 if mirror else sl * 0.6),
                             by + inset + (bh - 2 * inset) * 0.32), fill=mixc(main, (255, 255, 255), 0.45) + (255,))
            hp_txt = "%d" % int(round(self.hp[i, k]))
            hf = font(20 * s, "Bold")
            if not mirror:
                d.text((bx0 + 10 * s, by + bh / 2), hp_txt, font=hf, fill=(255, 255, 255), anchor="lm", stroke_width=max(1, int(2 * s)),
                       stroke_fill=(58, 50, 46))
            else:
                d.text((bx0 + bw - 10 * s, by + bh / 2), hp_txt, font=hf, fill=(255, 255, 255), anchor="rm",
                       stroke_width=max(1, int(2 * s)), stroke_fill=(58, 50, 46))
            # 能量 3 格（靠中间排，和血条同一侧对齐）
            en = self.en[i, k]
            ew, eh, gap = 86 * s, 18 * s, 10 * s
            ey = by + bh + 12 * s
            for j in range(3):
                if not mirror:
                    ex = bx0 + bw - (3 - j) * ew - (2 - j) * gap
                else:
                    ex = bx0 + j * (ew + gap)
                d.rounded_rectangle((ex, ey, ex + ew, ey + eh), int(6 * s), fill=(58, 50, 46, 220))
                fr = max(0.0, min(1.0, en - j)) if not mirror else max(0.0, min(1.0, en - (2 - j)))
                if fr > 0:
                    full = fr >= 0.999
                    c2 = mixc(col, (255, 236, 150), 0.35) if full else mixc(col, (255, 255, 255), 0.35)
                    if not mirror:
                        d.rounded_rectangle((ex + 2 * s + (ew - 4 * s) * (1 - fr), ey + 2 * s, ex + ew - 2 * s, ey + eh - 2 * s),
                                            int(5 * s), fill=c2 + (255,))
                    else:
                        d.rounded_rectangle((ex + 2 * s, ey + 2 * s, ex + 2 * s + (ew - 4 * s) * fr, ey + eh - 2 * s), int(5 * s),
                                            fill=c2 + (255,))
                    if full:
                        d.rounded_rectangle((ex + 2 * s, ey + 2 * s, ex + ew - 2 * s, ey + 2 * s + (eh - 4 * s) * 0.4), int(4 * s),
                                            fill=(255, 255, 255, 150))
            lab = "能量"
            lf = font(16 * s, "Bold")
            if not mirror:
                d.text((bx0 + bw - 3 * ew - 2 * gap - 12 * s, ey + eh / 2), lab, font=lf, fill=SUB, anchor="rm")
            else:
                d.text((bx0 + 3 * ew + 2 * gap + 12 * s, ey + eh / 2), lab, font=lf, fill=SUB, anchor="lm")
        self.clock(cv, gt, s, W / 2, 72 * s, 56 * s)

    # -------------------------------------------------------------- 四人信息栏：顶上四张卡，中间倒计时
    def hud4(self, cv, i, s):
        m = self.m
        W, H = cv.size
        gt = self.tl.frames[i]["gt"]
        cw, ch, gap = 410 * s, 112 * s, 14 * s
        tr = 64 * s
        xs = [W / 2 - tr - gap - 2 * cw - gap, W / 2 - tr - gap - cw, W / 2 + tr + gap, W / 2 + tr + gap + cw + gap]
        y0 = 16 * s
        for k in range(len(m.fighters)):
            fd = m.fighters[k]
            col = rgb(fd["color"])
            x0 = xs[k]
            out = not self.alive[i, k]
            lay = Image.new("RGBA", (int(cw + 80 * s), int(ch + 80 * s)), (0, 0, 0, 0))
            ox, oy = 40 * s, 30 * s
            shadow_panel(lay, (ox, oy, ox + cw, oy + ch), int(20 * s))
            d = ImageDraw.Draw(lay)
            d.rounded_rectangle((ox, oy, ox + cw, oy + ch), int(20 * s), outline=col + (255,), width=max(1, int(3 * s)))
            av = avatar(fd["key"], int(84 * s))
            ax, ay = ox + 12 * s, oy + 14 * s
            d.rounded_rectangle((ax - 3 * s, ay - 3 * s, ax + av.size[0] + 3 * s, ay + av.size[1] + 3 * s), int(22 * s), fill=col + (255,))
            paste(lay, av, ax, ay)
            bx0, bw = ox + 112 * s, cw - 128 * s
            d.text((bx0, oy + 8 * s), fd["name"], font=font(26 * s, "Bold"), fill=INK)
            tw = d.textlength(fd["name"], font=font(26 * s, "Bold"))
            sk_ft = font(21 * s, "Black")          # 第五轮：16 → 21，主色底
            sw = d.textlength(fd["skill_name"], font=sk_ft) + 20 * s
            tx = bx0 + tw + 10 * s
            d.rounded_rectangle((tx, oy + 10 * s, tx + sw, oy + 42 * s), int(16 * s), fill=col + (255,))
            lum = 0.3 * col[0] + 0.59 * col[1] + 0.11 * col[2]
            d.text((tx + sw / 2, oy + 26 * s), fd["skill_name"], font=sk_ft, fill=(40, 30, 26) if lum > 170 else (255, 255, 255), anchor="mm")
            by, bh, sl = oy + 48 * s, 24 * s, 12 * s
            d.polygon(slant_poly(bx0, by, bw, bh, sl, False), fill=(58, 50, 46, 235))
            hp, lag = self.hp[i, k] / m.hpmax(k), self.lag[i, k] / m.hpmax(k)
            ins = 3 * s
            for frac, fill in ((lag, (255, 248, 236, 255)), (hp, (mixc(col, (255, 72, 60), 0.55) if hp < 0.3 else col) + (255,))):
                if frac > 0.001:
                    w = (bw - 2 * ins) * frac
                    d.polygon(slant_poly(bx0 + ins, by + ins, w, bh - 2 * ins, sl * 0.8, False), fill=fill)
            if hp > 0.001:
                w = (bw - 2 * ins) * hp
                d.rectangle((bx0 + ins, by + ins, bx0 + ins + max(0, w - sl), by + ins + (bh - 2 * ins) * 0.32),
                            fill=mixc(col, (255, 255, 255), 0.45) + (255,))
            d.text((bx0 + bw - 8 * s - sl, by + bh / 2), "%d" % int(round(self.hp[i, k])), font=font(17 * s, "Bold"), fill=(255, 255, 255),
                   anchor="rm", stroke_width=max(1, int(2 * s)), stroke_fill=(58, 50, 46))
            en = self.en[i, k]
            ew, eh, eg = (bw - 2 * 8 * s) / 3, 14 * s, 8 * s
            ey = by + bh + 9 * s
            for j in range(3):
                ex = bx0 + j * (ew + eg)
                d.rounded_rectangle((ex, ey, ex + ew, ey + eh), int(5 * s), fill=(58, 50, 46, 220))
                fr = max(0.0, min(1.0, en - j))
                if fr > 0:
                    full = fr >= 0.999
                    c2 = mixc(col, (255, 236, 150), 0.35) if full else mixc(col, (255, 255, 255), 0.35)
                    d.rounded_rectangle((ex + 2 * s, ey + 2 * s, ex + 2 * s + (ew - 4 * s) * fr, ey + eh - 2 * s), int(4 * s), fill=c2 + (255,))
            if out:
                # 出局：整张卡变灰，盖一个名次章
                arr = np.array(lay).astype(float)
                g = arr[:, :, :3].mean(axis=2, keepdims=True)
                arr[:, :, :3] = arr[:, :, :3] * 0.25 + g * 0.75 * 0.85
                lay = Image.fromarray(arr.astype(np.uint8))
                d = ImageDraw.Draw(lay)
                rk = m.rank.get(k, 0)
                age = i - self.ko_out[k]["f"] if k in self.ko_out else 99
                pop = 1.0 + 0.6 * max(0.0, 1 - age / 6.0)
                d.rounded_rectangle((bx0 - 6 * s, by - 5 * s, bx0 + bw + 4 * s, ey + eh + 5 * s), int(10 * s), fill=(44, 36, 34, 230))
                cyb = (by - 5 * s + ey + eh + 5 * s) / 2
                d.text((bx0 + 12 * s, cyb), "出局", font=font(30 * s * pop, "Black"), fill=(255, 96, 70), anchor="lm")
                if rk:
                    d.text((bx0 + bw - 10 * s, cyb), "第 %d 名" % rk, font=font(26 * s, "Black"), fill=(255, 246, 230), anchor="rm")
            paste(cv, lay, x0 - ox, y0 - oy)
        self.clock(cv, gt, s, W / 2, 72 * s, 56 * s)

    def clock(self, cv, gt, s, cx, cy, r, fs=52):
        m = self.m
        sh = Image.new("RGBA", (int(r * 2 + 60 * s), int(r * 2 + 60 * s)), (0, 0, 0, 0))
        ImageDraw.Draw(sh).ellipse((30 * s, 34 * s, 30 * s + 2 * r, 34 * s + 2 * r), fill=(30, 40, 30, 70))
        sh = sh.filter(ImageFilter.GaussianBlur(10 * s))
        paste(cv, sh, cx - r - 30 * s, cy - r - 30 * s)
        d = ImageDraw.Draw(cv)
        d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=PANEL)
        shrinking = self.shrink_f is not None and gt >= getattr(m, "shrink", (600, 0))[0]
        d.ellipse((cx - r + 6 * s, cy - r + 6 * s, cx + r - 6 * s, cy + r - 6 * s), fill=(96, 40, 120, 255) if shrinking else (52, 46, 42, 255))
        g2 = min(gt, m.end_step if m.end_step is not None else gt)
        sec = max(0, int(math.ceil(m.clock0 - g2 / 30.0)))
        d.text((cx, cy + 2 * s), "%d" % sec, font=font(fs * s, "Black"), fill=(255, 250, 240), anchor="mm")

    # -------------------------------------------------------------- 头顶名牌（一眼看出谁是谁）
    def tags(self, cv, i, s):
        m, tl = self.m, self.tl
        fr = tl.frames[i]
        if fr["fz"] == "super" or fr["fz"] == "intro" and 0 <= fr["fk"] < 8:
            return
        W, H = cv.size
        d = ImageDraw.Draw(cv)
        big = len(m.fighters) > 2
        used = []
        for k, fd in enumerate(m.fighters):
            st = m.at(k, fr["gt"])
            if not st["vis"] or not st.get("alive", True) or st["act"] == "hidden":
                continue
            sx, sy = self.project(i, (st["x"], 0.0, st["z"] + 2.05), W, H)
            col = rgb(fd["color"])
            if not (30 * s < sx < W - 30 * s):
                # 在画面外：贴着左右边画一个箭头 + 名字
                left = sx <= 30 * s
                ex = 26 * s if left else W - 26 * s
                ey = max(200 * s, min(H - 60 * s, sy + 60 * s))
                while any(u[0] == left and abs(u[1] - ey) < 34 * s for u in used):
                    ey += 36 * s
                used.append((left, ey))
                pts = [(ex + (-14 if left else 14) * s, ey), (ex + (8 if left else -8) * s, ey - 16 * s),
                       (ex + (8 if left else -8) * s, ey + 16 * s)]
                d.polygon(pts, fill=col + (235,), outline=(255, 255, 255, 255))
                ft = font(20 * s, "Black")
                d.text((ex + (16 if left else -16) * s, ey), fd["name"], font=ft, fill=col, anchor="lm" if left else "rm",
                       stroke_width=int(3 * s), stroke_fill=(255, 255, 255))
                continue
            if not (150 * s < sy < H):
                continue
            ft = font((30 if big else 28) * s, "Black")      # 第五轮：名牌 22/26 → 28/30
            txt = fd["name"]
            tw = d.textlength(txt, font=ft)
            pw, ph = tw + 22 * s, 40 * s if big else 38 * s
            d.rounded_rectangle((sx - pw / 2, sy - ph - 8 * s, sx + pw / 2, sy - 8 * s), int(ph / 2), fill=col + (215,))
            d.polygon([(sx - 7 * s, sy - 9 * s), (sx + 7 * s, sy - 9 * s), (sx, sy - 1 * s)], fill=col + (215,))
            lum = 0.3 * col[0] + 0.59 * col[1] + 0.11 * col[2]
            d.text((sx, sy - 8 * s - ph / 2), txt, font=ft, fill=(40, 30, 26) if lum > 170 else (255, 255, 255), anchor="mm")

    # -------------------------------------------------------------- 连击数（攻击方头顶上方）
    def combos(self, cv, i, s):
        W, H = cv.size
        self._combo_boxes = []                               # 12-16 小修：记下连击数位置，误伤字样躲开
        for c in self.combo:
            age = i - c["f"]
            nxt = [c2 for c2 in self.combo if c2["att"] == c["att"] and c2["f"] > c["f"]]
            if age < 0 or (nxt and i >= nxt[0]["f"]) or age > 40:
                continue
            a = 1.0 if age < 30 else 1 - (age - 30) / 10.0
            pop = 1.0 + 0.4 * max(0.0, 1 - age / 5.0)
            col = rgb(self.m.fighters[c["att"]]["color"])
            st = self.m.at(c["att"], self.tl.frames[i]["gt"])
            sx, sy = self.project(i, (st["x"], 0.0, st["z"] + 2.05), W, H)
            sy -= 46 * s
            if not (0 < sx < W):
                continue
            lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
            dl = ImageDraw.Draw(lay)
            ft = font(46 * s * pop, "Black")
            ft2 = font(22 * s, "Black")
            num = "%d" % c["n"]
            w1 = dl.textlength(num, font=ft)
            w2 = dl.textlength("连击", font=ft2)
            x0 = sx - (w1 + w2 + 6 * s) / 2
            self._combo_boxes.append((x0, sy - 50 * s, w1 + w2 + 6 * s, 56 * s))
            dl.text((x0, sy), num, font=ft, fill=col, anchor="ls", stroke_width=int(5 * s), stroke_fill=(255, 255, 255))
            dl.text((x0 + w1 + 6 * s, sy - 4 * s), "连击", font=ft2, fill=(255, 255, 255), anchor="ls", stroke_width=int(4 * s),
                    stroke_fill=mixc(col, INK, 0.4))
            cv.alpha_composite(self.fade(lay, a))

    # -------------------------------------------------------------- 大招：压暗 + 切立绘（每个大招都有）
    def super_fx(self, cv, i, s):
        tl, m = self.tl, self.m
        W, H = cv.size
        for e in self.sup:
            a0, a1, fb = e["cut0"], e["cut1"], e["fire"]
            if i < a0 or i >= fb + 6:
                continue
            who = e["who"]
            fd = m.fighters[who]
            col = rgb(fd["color"])
            dark = 0.5 * min(1.0, (i - a0 + 1) / 4.0) if i < fb else 0.5 * max(0.0, 1 - (i - fb) / 6.0)
            st = m.at(who, tl.frames[i]["gt"])
            sx, sy = self.project(i, (st["x"], 0.0, st["z"] + 0.9), W, H)
            if dark > 0:
                yy, xx = np.mgrid[0:H, 0:W]
                rr = np.sqrt((xx - sx) ** 2 + (yy - sy) ** 2) / (0.28 * W)
                k = np.clip((rr - 0.6) / 0.8, 0, 1) * dark
                arr = np.array(cv).astype(float)
                tint = np.array([20, 14, 30])
                arr[:, :, :3] = arr[:, :, :3] * (1 - k[..., None]) + tint * k[..., None]
                cv.paste(Image.fromarray(arr.astype(np.uint8)), (0, 0))
            fr = tl.frames[i]
            if fr["fz"] != "super" or fr["sj"] != self.sup.index(e):
                continue
            n, fk = fr["fn"], fr["fk"]
            inn = 1 - (1 - min(1.0, fk / 6.0)) ** 3
            out = max(0.0, (fk - (n - 7)) / 7.0)
            lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
            dl = ImageDraw.Draw(lay)
            left = sx < W / 2
            bh = 300 * s
            cy = H * 0.52
            ang = math.radians(-7 if left else 7)
            L = W * 1.4
            x_off = (-1 if left else 1) * (1 - inn) * W * 1.2 + (1 if left else -1) * out * W * 1.2
            cxb = W / 2 + x_off

            def rot(px, py):
                dx, dy = px - cxb, py - cy
                return cxb + dx * math.cos(ang) - dy * math.sin(ang), cy + dx * math.sin(ang) + dy * math.cos(ang)
            dl.polygon([rot(cxb - L / 2, cy - bh / 2), rot(cxb + L / 2, cy - bh / 2), rot(cxb + L / 2, cy + bh / 2),
                        rot(cxb - L / 2, cy + bh / 2)], fill=mixc(col, (40, 30, 50), 0.15) + (236,))
            dl.polygon([rot(cxb - L / 2, cy + bh * 0.08), rot(cxb + L / 2, cy + bh * 0.08), rot(cxb + L / 2, cy + bh / 2),
                        rot(cxb - L / 2, cy + bh / 2)], fill=mixc(col, (30, 20, 40), 0.45) + (150,))
            for edge in (-1, 1):
                y0 = cy + edge * bh / 2
                dl.line([rot(cxb - L / 2, y0), rot(cxb + L / 2, y0)], fill=mixc(col, (255, 255, 255), 0.35) + (255,), width=int(10 * s))
            rs = np.random.RandomState(3)
            for q in range(26):
                yy0 = cy + rs.uniform(-0.45, 0.45) * bh
                ln = rs.uniform(0.15, 0.4) * W
                spd = rs.uniform(0.04, 0.09) * W
                xx0 = ((rs.uniform(0, W * 1.6) + (spd * fk) * (-1 if left else 1)) % (W * 1.6)) - W * 0.3
                dl.line([rot(xx0, yy0), rot(xx0 + ln, yy0)], fill=mixc(col, (255, 240, 200), 0.5) + (110,),
                        width=max(1, int(rs.uniform(2, 5) * s)))
            if art_path(fd["key"]):
                art = portrait(fd["key"], int(560 * s))
                glow = Image.new("RGBA", (art.size[0] + 80, art.size[1] + 80), (0, 0, 0, 0))
                gl = Image.new("L", glow.size, 0)
                gl.paste(Image.fromarray(np.array(art)[:, :, 3]), (40, 40))
                gl = gl.filter(ImageFilter.GaussianBlur(18 * s))
                gcol = Image.new("RGBA", glow.size, mixc(col, (255, 240, 180), 0.4) + (0,))
                gcol.putalpha(gl.point(lambda v: min(255, int(v * 1.4))))
                drift = (fk / n) * 30 * s
                axp = W * 0.12 + x_off * 0.9 + drift if left else W * 0.88 - art.size[0] + x_off * 0.9 - drift
                ayp = cy + bh / 2 - art.size[1] + 40 * s
                paste(lay, gcol, axp - 40, ayp - 40)
                paste(lay, art, axp, ayp)
            sk = "%s · 大招" % fd["skill_name"]
            tx = W * 0.6 + x_off if left else W * 0.4 + x_off
            anchor = "lm" if left else "rm"
            dl = ImageDraw.Draw(lay)
            dl.text((tx, cy - 54 * s), fd["name"], font=font(44 * s, "Black"), fill=(255, 255, 255), anchor=anchor,
                    stroke_width=int(5 * s), stroke_fill=mixc(col, INK, 0.5))
            dl.text((tx, cy + 26 * s), sk, font=font(78 * s, "Black"), fill=mixc(col, (255, 245, 210), 0.55), anchor=anchor,
                    stroke_width=int(7 * s), stroke_fill=(40, 24, 20))
            # 第八轮：放大招那一步的台词（裁判挑中的 SUPER 句）写在色带里
            q = [d0 for d0 in self.says if d0["who"] == who and d0["trig"] == "SUPER" and abs(d0["s"] - e["s"]) <= 1]
            if q:
                dl.text((tx, cy + 104 * s), "「%s」" % q[0]["text"], font=font(40 * s, "Black"), fill=(255, 255, 255), anchor=anchor,
                        stroke_width=int(5 * s), stroke_fill=mixc(col, INK, 0.55))
            cv.alpha_composite(self.fade(lay, 1.0 - out))
            if fk < 3:
                cv.alpha_composite(Image.new("RGBA", cv.size, (255, 255, 255, int(150 * (1 - fk / 3.0)))))

    # -------------------------------------------------------------- 开场、结界、出局、K.O.、获胜、名次
    def banner(self, cv, s, text, sub, col, a, y, ex=0.0):
        """ex：进场 / 退场的收扁程度 0..1（12-16 小修：进退场改成底板不透明地从中线展开 / 往中线收扁，只有最扁的一两帧变淡；
        不再有一段半透明压在背景上看不清）。"""
        W, H = cv.size
        lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
        dl = ImageDraw.Draw(lay)
        ft = font(40 * s, "Black")
        tw = dl.textlength(text, font=ft)
        sw = dl.textlength(sub, font=font(24 * s, "Bold")) if sub else 0
        bw = max(tw, sw) + 90 * s
        bh = (96 if sub else 72) * s
        x0 = W / 2 - bw / 2
        # 12-16 第八轮小修：底板改成不透明（原来 232/255 透出后面的红墙和名牌），副标题 22 → 24、灰 → 深灰褐（对比够）
        shadow_panel(lay, (x0, y, x0 + bw, y + bh), int(30 * s), fill=PANEL_SOLID, alpha=90)
        dl = ImageDraw.Draw(lay)
        dl.rounded_rectangle((x0, y, x0 + bw, y + bh), int(30 * s), outline=col + (255,), width=int(5 * s))
        dl.text((W / 2, y + (36 if sub else 36) * s), text, font=ft, fill=INK, anchor="mm")
        if sub:
            dl.text((W / 2, y + 72 * s), sub, font=font(24 * s, "Bold"), fill=SUB_DARK, anchor="mm")
        if ex > 0:
            ex = min(1.0, ex)
            pad = int(40 * s)
            bx = (int(x0) - pad, int(y) - pad, int(x0 + bw) + pad, int(y + bh) + pad)
            piece = lay.crop(bx)
            sx_, sy_ = 1.0 - 0.1 * ex, max(0.02, 1.0 - ex)
            piece = piece.resize((max(1, int(piece.size[0] * sx_)), max(1, int(piece.size[1] * sy_))), Image.BILINEAR)
            lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
            paste(lay, piece, (bx[0] + bx[2]) / 2 - piece.size[0] / 2, (bx[1] + bx[3]) / 2 - piece.size[1] / 2)
            a = a * (1.0 if ex < 0.65 else max(0.0, (1.0 - ex) / 0.35))
        cv.alpha_composite(self.fade(lay, a))

    def events_fx(self, cv, i, s):
        m, tl = self.m, self.tl
        W, H = cv.size
        fr = tl.frames[i]
        # 开场
        pre = getattr(tl, "pre", 0)              # 第七轮：四人局前面多了亮相镜头，"开打"只在最后 INTRO 帧出现
        if (fr["fz"] == "intro" and i >= pre) or pre <= i < pre + Timeline_INTRO() + 14:
            age = i - pre
            a = min(1.0, age / 4.0) * (1.0 if age < Timeline_INTRO() + 2 else max(0.0, 1 - (age - Timeline_INTRO() - 2) / 12.0))
            lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
            dl = ImageDraw.Draw(lay)
            sc = 1.0 + 0.5 * max(0.0, 1 - age / 6.0)
            title = m.stage.get("title", "")
            mode = self.mode_text()                      # 第八轮：六人混战 / 组队 2v2 / 三队混战 2v2v2 / Boss 战 · 4 打 1
            dl.text((W / 2, H * 0.42), "开打！", font=font(150 * s * sc, "Black"), fill=(255, 214, 92), anchor="mm",
                    stroke_width=int(10 * s), stroke_fill=(150, 40, 30))
            dl.text((W / 2, H * 0.42 + 120 * s), "%s · %s" % (title, mode) if title else mode, font=font(40 * s, "Black"),
                    fill=(255, 255, 255), anchor="mm", stroke_width=int(5 * s), stroke_fill=(60, 40, 30))
            cv.alpha_composite(self.fade(lay, a))
        # 结界开始收缩（v2 第38局避开底部字幕，挪到总血条下方 y=210*s）
        if self.shrink_f is not None and 0 <= i - self.shrink_f < 75:
            age = i - self.shrink_f
            y_sh = (210 if self.g38 else 178) * s
            self.banner(cv, s, "结界开始收缩", "两侧往中间推，45 秒只剩 3 米", (176, 76, 255), 1.0, y_sh,
                        ex=max(0.0, 1 - age / 6.0, (age - 67) / 8.0))   # 12-16 小修：同上，展开进场、收扁退场
        for e in self.beam:
            age = i - e["f"]
            if 0 <= age < 3:
                cv.alpha_composite(Image.new("RGBA", cv.size, (255, 250, 235, int(95 * (1 - age / 3.0)))))
        final = tl.final_ko
        for e in self.ko:
            age = i - e["f"]
            is_final = final is not None and e is final
            if not is_final:
                # 四人局中途出局：受害者头顶"出局"+ 顶部横幅
                if 0 <= age < 4:
                    cv.alpha_composite(Image.new("RGBA", cv.size, (255, 246, 228, int(60 * (1 - age / 4.0)))))      # 第五轮：110 → 60
                if 0 <= age < 80:
                    fd = m.fighters[e["who"]]
                    rk = m.rank.get(e["who"], 0)
                    a = 1.0
                    ex = max(0.0, 1 - age / 5.0, (age - 72) / 8.0)   # 12-16 小修：原来淡入 5 帧、66 起 14 帧整块变淡（半透明压在红墙上看不清）→ 展开进场、收扁退场，底板一直不透明
                    kl = e.get("killer", -1)
                    sub = ("被 %s 打倒" % m.fighters[kl]["name"]) if kl is not None and kl >= 0 else ""
                    yb = 150 * s if self.layout in ("duel", "quad") else (self.hud_bottom + 34) * s
                    if m.team_mode():               # 第八轮：组队不报个人名次；被队友打倒写明"误伤"；报这一队还剩几人
                        t = m.team_of(e["who"])
                        left_n = sum(1 for q in range(len(m.fighters)) if m.team_of(q) == t and q != e["who"] and
                                     not any(e2["who"] == q and e2["s"] <= e["s"] for e2 in self.ko))
                        if kl is not None and kl >= 0 and m.same_team(kl, e["who"]):
                            sub = "被队友 %s 误伤打倒" % m.fighters[kl]["name"]
                        if self.layout != "boss" or e["who"] != m.boss:
                            sub += ("（%s还剩 %d 人）" % (TL.team_label(m, t), left_n)) if sub else "%s还剩 %d 人" % (TL.team_label(m, t), left_n)
                        self.banner(cv, s, "%s 出局" % fd["name"], sub, self.tcol[e["who"]] or rgb(fd["color"]), a, yb, ex=ex)
                    else:
                        self.banner(cv, s, "%s 出局 · 第 %d 名" % (fd["name"], rk) if rk else "%s 出局" % fd["name"], sub,
                                    rgb(fd["color"]), a, yb, ex=ex)
                continue
            if 0 <= age < 4:            # 第五轮：终结一击的全屏闪 200 → 85、带一点暖色（白色系角色不再整屏糊白）
                cv.alpha_composite(Image.new("RGBA", cv.size, (255, 244, 222, int(85 * (1 - age / 4.0) ** 1.3))))
            if 4 <= age < 74:
                q = age - 4
                sc = 1.0 + 1.2 * max(0.0, 1 - q / 5.0) ** 2
                al = 1.0 if q < 58 else 1 - (q - 58) / 12.0
                lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
                dl = ImageDraw.Draw(lay)
                ft = font(190 * s * sc, "Black")
                dl.text((W / 2 + 6 * s, H * 0.45 + 8 * s), "K.O.", font=ft, fill=(40, 24, 20, 200), anchor="mm")
                dl.text((W / 2, H * 0.45), "K.O.", font=ft, fill=(255, 214, 92), anchor="mm", stroke_width=int(10 * s),
                        stroke_fill=(150, 40, 30))
                cv.alpha_composite(self.fade(lay, al))
        # 12-01：时间到（第38局导演模式由 g38_director 接管半拍停顿，避免与胜利字幕重叠）
        tf = getattr(tl, "time_f", None)
        jdg = getattr(tl, "judge_f", None) is not None and (len(m.fighters) == 2 or m.team_mode())
        tdur = 40 if jdg else 70                             # 12-16 美化：后面接判定板，"时间到！"早点收
        if tf is not None and not self.g38 and 0 <= i - tf < tdur:
            age = i - tf
            sc = 1.0 + 0.8 * max(0.0, 1 - age / 5.0) ** 2
            al = min(1.0, age / 3.0) * (1.0 if age < tdur - 14 else 1 - (age - tdur + 14) / 14.0)
            lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
            dl = ImageDraw.Draw(lay)
            ft = font(150 * s * sc, "Black")
            dl.text((W / 2 + 5 * s, H * 0.45 + 7 * s), "时间到！", font=ft, fill=(40, 24, 20, 200), anchor="mm")
            dl.text((W / 2, H * 0.45), "时间到！", font=ft, fill=(255, 214, 92), anchor="mm", stroke_width=int(9 * s),
                    stroke_fill=(150, 40, 30))
            if len(m.fighters) == 2 or m.team_mode():
                dl.text((W / 2, H * 0.45 + 120 * s), "按各队剩余血量总和判定" if (m.team_mode() and len(m.fighters) > 2) else "按剩余血量判定", font=font(38 * s, "Black"), fill=(255, 255, 255), anchor="mm",
                        stroke_width=int(5 * s), stroke_fill=(60, 40, 30))
            cv.alpha_composite(self.fade(lay, al))
        # 获胜 + 四人局名次
        if tl.win_f is not None and i >= tl.win_f and m.team_mode():          # 第八轮：组队 / Boss 局写胜队
            if not self.victory(cv, i, s):                   # 12-16 美化：只剩一个胜者（Boss 一个人赢）也用名号字幕
                self.win_team(cv, i, s, i - tl.win_f)
        elif tl.win_f is not None and i >= tl.win_f:
            age = i - tl.win_f
            w = m.winner if m.winner is not None and m.winner >= 0 else None
            if self.victory(cv, i, s):                       # 12-16 美化：单人获胜改成名号 + "胜"字印 + 胜利句字幕（不再画旧横幅）
                w = None
                tf = None
            if w is None and tf is not None and len(m.fighters) == 2:
                a = min(1.0, age / 6.0)
                bw, bh = 360 * s, 84 * s
                x0, y0 = W / 2 - bw / 2, H - 150 * s + (1 - a) * 30 * s
                lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
                shadow_panel(lay, (x0, y0, x0 + bw, y0 + bh), int(40 * s))
                dl = ImageDraw.Draw(lay)
                dl.text((W / 2, y0 + bh / 2), "平局", font=font(40 * s, "Black"), fill=INK, anchor="mm")
                cv.alpha_composite(self.fade(lay, a))
            if w is not None:
                fd = m.fighters[w]
                col = rgb(fd["color"])
                a = min(1.0, age / 6.0)
                bw, bh = 520 * s, 84 * s
                tw_ = ImageDraw.Draw(cv).textlength("%s 获胜" % fd["name"], font=font(40 * s, "Black"))
                bw = max(bw, tw_ + 130 * s)                  # 第八轮：显示名长时横幅跟着变宽
                x0, y0 = W / 2 - bw / 2, H - 150 * s + (1 - a) * 30 * s
                lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
                shadow_panel(lay, (x0, y0, x0 + bw, y0 + bh), int(40 * s))
                dl = ImageDraw.Draw(lay)
                dl.rounded_rectangle((x0, y0, x0 + bw, y0 + bh), int(40 * s), outline=col + (255,), width=int(4 * s))
                paste(lay, avatar(fd["key"], int(62 * s)), x0 + 18 * s, y0 + 11 * s)
                dl.text((x0 + 96 * s, y0 + bh / 2), "%s 获胜" % fd["name"], font=font(40 * s, "Black"), fill=INK, anchor="lm")
                cv.alpha_composite(self.fade(lay, a))
            if len(m.fighters) > 2 and m.rank:
                a = min(1.0, max(0.0, (age - 18) / 8.0))
                if a > 0:
                    self.ranking(cv, s, a)

    def ranking(self, cv, s, a):
        m = self.m
        W, H = cv.size
        order = sorted(range(len(m.fighters)), key=lambda k: m.rank.get(k, 9))
        pw, rh = 430 * s, 74 * s
        x0, y0 = W - pw - 40 * s, 170 * s
        lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
        shadow_panel(lay, (x0, y0, x0 + pw, y0 + 60 * s + rh * len(order)), int(24 * s))
        dl = ImageDraw.Draw(lay)
        dl.text((x0 + 24 * s, y0 + 32 * s), "名次", font=font(28 * s, "Black"), fill=INK, anchor="lm")
        for j, k in enumerate(order):
            fd = m.fighters[k]
            col = rgb(fd["color"])
            yy = y0 + 60 * s + j * rh
            dl.text((x0 + 40 * s, yy + rh / 2), "%d" % m.rank.get(k, 0), font=font(40 * s, "Black"),
                    fill=(200, 140, 30) if m.rank.get(k) == 1 else SUB, anchor="mm")
            paste(lay, avatar(fd["key"], int(56 * s)), x0 + 72 * s, yy + 9 * s)
            dl.text((x0 + 142 * s, yy + rh / 2 - 10 * s), fd["name"], font=font(26 * s, "Bold"), fill=INK, anchor="lm")
            kills = 0
            for e in self.ko:
                if e.get("killer") == k:
                    kills += 1
            dl.text((x0 + 142 * s, yy + rh / 2 + 18 * s), "%s · 击倒 %d" % (fd["skill_name"], kills), font=font(17 * s, "Bold"),
                    fill=mixc(col, INK, 0.4), anchor="lm")
        cv.alpha_composite(self.fade(lay, a))

    # ============================================================== 第八轮（12-16）：v2 多人 / 组队 / Boss / 台词
    def tag_col(self, k):
        """名牌、气泡名签的颜色：组队局用队伍色，其余用角色主色。"""
        return self.tcol[k] if self.tcol[k] is not None else rgb(self.m.fighters[k]["color"])

    def head_xy(self, i, k, W, H, extra=0.15):
        st = self.m.at(k, self.tl.frames[i]["gt"])
        hk = TL.BOSS_SCALE if k == getattr(self.m, "boss", -1) else 1.0
        x, y = self.project(i, (st["x"], 0.0, st["z"] + 1.9 * hk + extra), W, H)
        return x, y, st

    # -------------------------------------------------------------- 小卡（5～6 人、组队、Boss 局的挑战者）
    def mini_card(self, cv, x0, y0, cw, ch, k, i, s):
        m = self.m
        fd = m.fighters[k]
        col = rgb(fd["color"])
        tc = self.tcol[k]
        out = not self.alive[i, k]
        lay = Image.new("RGBA", (int(cw + 80 * s), int(ch + 80 * s)), (0, 0, 0, 0))
        ox, oy = 40 * s, 30 * s
        r = int(16 * s)
        shadow_panel(lay, (ox, oy, ox + cw, oy + ch), r)
        if tc is not None:                                   # 队伍色：卡片左边一条色带（裁在圆角里）
            band = Image.new("RGBA", lay.size, (0, 0, 0, 0))
            ImageDraw.Draw(band).rectangle((ox, oy, ox + 12 * s, oy + ch), fill=tc + (255,))
            mk = Image.new("L", lay.size, 0)
            ImageDraw.Draw(mk).rounded_rectangle((ox, oy, ox + cw, oy + ch), r, fill=255)
            band.putalpha(Image.fromarray(np.minimum(np.array(band)[:, :, 3], np.array(mk))))
            lay.alpha_composite(band)
        d = ImageDraw.Draw(lay)
        d.rounded_rectangle((ox, oy, ox + cw, oy + ch), r, outline=(tc or col) + (255,), width=max(1, int((4 if tc else 3) * s)))
        lx = ox + (20 if tc else 12) * s
        av = avatar(fd["key"], int(56 * s))
        ay = oy + (ch - av.size[1]) / 2
        d.rounded_rectangle((lx - 3 * s, ay - 3 * s, lx + av.size[0] + 3 * s, ay + av.size[1] + 3 * s), int(16 * s), fill=col + (255,))
        paste(lay, av, lx, ay)
        bx0 = lx + av.size[0] + 12 * s
        bw = ox + cw - 12 * s - bx0
        sk_ft = font(15 * s, "Black")
        sw = d.textlength(fd["skill_name"], font=sk_ft) + 14 * s
        nm_ft = font((15 if (self.g38 and len(fd["name"]) > 10) else (18 if (self.g38 and len(fd["name"]) > 8) else 21)) * s, "Bold")
        name = fd["name"]
        while d.textlength(name, font=nm_ft) > bw - sw - 8 * s and len(name) > 2:
            name = name[:-1]
        d.text((bx0, oy + 5 * s), name, font=nm_ft, fill=INK)
        tx = ox + cw - 10 * s - sw
        d.rounded_rectangle((tx, oy + 9 * s, tx + sw, oy + 31 * s), int(11 * s), fill=col + (255,))
        lum = 0.3 * col[0] + 0.59 * col[1] + 0.11 * col[2]
        d.text((tx + sw / 2, oy + 20 * s), fd["skill_name"], font=sk_ft, fill=(40, 30, 26) if lum > 170 else (255, 255, 255), anchor="mm")
        by, bh, sl = oy + 37 * s, 19 * s, 10 * s
        d.polygon(slant_poly(bx0, by, bw, bh, sl, False), fill=(58, 50, 46, 235))
        hp, lag = self.hp[i, k] / m.hpmax(k), self.lag[i, k] / m.hpmax(k)
        ins = 3 * s
        for frac, fill in ((lag, (255, 248, 236, 255)), (hp, (mixc(col, (255, 72, 60), 0.55) if hp < 0.3 else col) + (255,))):
            if frac > 0.001:
                w = (bw - 2 * ins) * frac
                d.polygon(slant_poly(bx0 + ins, by + ins, w, bh - 2 * ins, sl * 0.8, False), fill=fill)
        if hp > 0.001:
            w = (bw - 2 * ins) * hp
            d.rectangle((bx0 + ins, by + ins, bx0 + ins + max(0, w - sl), by + ins + (bh - 2 * ins) * 0.32),
                        fill=mixc(col, (255, 255, 255), 0.45) + (255,))
        d.text((bx0 + bw - 6 * s - sl, by + bh / 2), "%d" % int(round(self.hp[i, k])), font=font(15 * s, "Bold"), fill=(255, 255, 255),
               anchor="rm", stroke_width=max(1, int(2 * s)), stroke_fill=(58, 50, 46))
        en = self.en[i, k]
        eg = 6 * s
        ew, eh = (bw - 2 * eg) / 3, 9 * s
        ey = by + bh + 6 * s
        for j in range(3):
            ex = bx0 + j * (ew + eg)
            d.rounded_rectangle((ex, ey, ex + ew, ey + eh), int(4 * s), fill=(58, 50, 46, 220))
            fr = max(0.0, min(1.0, en - j))
            if fr > 0:
                c2 = mixc(col, (255, 236, 150), 0.35) if fr >= 0.999 else mixc(col, (255, 255, 255), 0.35)
                d.rounded_rectangle((ex + 1.5 * s, ey + 1.5 * s, ex + 1.5 * s + (ew - 3 * s) * fr, ey + eh - 1.5 * s), int(3 * s), fill=c2 + (255,))
        if out:
            arr = np.array(lay).astype(float)
            g = arr[:, :, :3].mean(axis=2, keepdims=True)
            arr[:, :, :3] = arr[:, :, :3] * 0.25 + g * 0.75 * 0.85
            lay = Image.fromarray(arr.astype(np.uint8))
            d = ImageDraw.Draw(lay)
            age = i - self.ko_out[k]["f"] if k in self.ko_out else 99
            pop = 1.0 + 0.6 * max(0.0, 1 - age / 6.0)
            d.rounded_rectangle((bx0 - 5 * s, by - 4 * s, bx0 + bw + 3 * s, ey + eh + 4 * s), int(9 * s), fill=(44, 36, 34, 230))
            cyb = (by - 4 * s + ey + eh + 4 * s) / 2
            d.text((bx0 + 10 * s, cyb), "出局", font=font(23 * s * pop, "Black"), fill=(255, 96, 70), anchor="lm")
            rk = m.rank.get(k, 0)
            if rk and not m.team_mode():
                d.text((bx0 + bw - 8 * s, cyb), "第 %d 名" % rk, font=font(20 * s, "Black"), fill=(255, 246, 230), anchor="rm")
        paste(cv, lay, x0 - ox, y0 - oy)

    def _groups(self):
        m = self.m
        n = len(m.fighters)
        if m.team_mode():
            return [[k for k in range(n) if m.team_of(k) == t] for t in m.team_ids()]
        return [[k] for k in range(n)]

    def hud_row(self, cv, i, s):
        """5～6 人混战 / 组队：顶上一排小卡，同队挨着、队与队之间空大一点，队名签挂在每队下沿；倒计时在正中
        （正中是一条缝就放在缝里，正中落在某一队中间就挂在这一排下面）。"""
        m = self.m
        W, H = cv.size
        gt = self.tl.frames[i]["gt"]
        groups = self._groups()
        team = m.team_mode()
        n = len(m.fighters)
        G = len(groups)
        gap, ggap = 10 * s, (28 * s if team else 10 * s)
        inrow = (G % 2 == 0)
        mid_gap = 108 * s if inrow else 0
        n_inner = sum(len(g) - 1 for g in groups)
        tot_gap = n_inner * gap + (G - 1) * ggap + ((mid_gap - ggap) if inrow else 0)
        cw = min(300 * s, (W - 48 * s - tot_gap) / n)
        ch = 82 * s
        total = n * cw + tot_gap
        x = W / 2 - total / 2
        y0 = 12 * s
        slots = []
        for gi, g in enumerate(groups):
            if gi > 0:
                x += mid_gap if (inrow and gi == G // 2) else ggap
            gx0 = x
            for j, k in enumerate(g):
                if j > 0:
                    x += gap
                slots.append((k, x))
                x += cw
            if team:
                slots.append(("label", gx0, x, g))
        for it in slots:
            if it[0] == "label":
                continue
            self.mini_card(cv, it[1], y0, cw, ch, it[0], i, s)
        if team:                                             # 队名签：挂在每队卡片下沿正中
            d = ImageDraw.Draw(cv)
            for it in slots:
                if it[0] != "label":
                    continue
                _, a, b, g = it
                tc = self.tcol[g[0]]
                lab = TL.team_label(m, m.team_of(g[0]))
                alive_n = sum(1 for k in g if self.alive[i, k])
                txt = "%s · %d/%d" % (lab, alive_n, len(g))
                ft = font(19 * s, "Black")                 # 12-16 小修：17 → 19
                tw = d.textlength(txt, font=ft) + 24 * s
                cx = a + 14 * s + tw / 2                     # 挂在这一队第一张卡的左下角（倒计时挂在正中时不会挡住中间那队）
                yy = y0 + ch - 6 * s
                d.rounded_rectangle((cx - tw / 2, yy, cx + tw / 2, yy + 26 * s), int(13 * s), fill=tc + (255,), outline=(255, 255, 255, 255),
                                    width=max(1, int(2 * s)))
                lum = 0.3 * tc[0] + 0.59 * tc[1] + 0.11 * tc[2]
                d.text((cx, yy + 13 * s), txt, font=ft, fill=(40, 30, 26) if lum > 170 else (255, 255, 255), anchor="mm")
        if inrow:
            self.clock(cv, gt, s, W / 2, y0 + ch / 2, 44 * s, fs=44)
        else:
            self.clock(cv, gt, s, W / 2, y0 + ch + 30 * s, 32 * s, fs=34)

    def crown(self, d, cx, cy, sz, fill, outline=None):
        """小王冠：三个尖 + 尖上的小圆珠 + 底座。"""
        w, h = sz, sz * 0.72
        x0, y1 = cx - w / 2, cy + h / 2
        pts = [(x0, y1), (x0, cy - h * 0.1), (x0 + w * 0.25, cy + h * 0.1), (cx, cy - h / 2 + h * 0.08), (x0 + w * 0.75, cy + h * 0.1),
               (x0 + w, cy - h * 0.1), (x0 + w, y1)]
        d.polygon(pts, fill=fill, outline=outline)
        for px, py in ((x0, cy - h * 0.1), (cx, cy - h / 2 + h * 0.08), (x0 + w, cy - h * 0.1)):
            rr = sz * 0.09
            d.ellipse((px - rr, py - rr * 1.7, px + rr, py + rr * 0.3), fill=fill, outline=outline)
        d.rectangle((x0 + w * 0.06, y1 - h * 0.24, x0 + w * 0.94, y1 - h * 0.1), fill=mixc(fill[:3], (120, 40, 30), 0.35) + (255,))

    def hud_boss(self, cv, i, s):
        """Boss 局：顶上一排——挑战者小卡分在两边，正中一块深红金边的 Boss 大血条（每 1000 体力一道刻度 = 一个普通人的血量，
        让出的部分画斜纹），倒计时挂在 Boss 血条下沿正中。"""
        m = self.m
        W, H = cv.size
        gt = self.tl.frames[i]["gt"]
        b = m.boss
        ch_ = [k for k in range(len(m.fighters)) if k != b]
        nl = (len(ch_) + 1) // 2
        left, right = ch_[:nl], ch_[nl:]
        bw_, bh_ = 640 * s, 98 * s
        gap = 10 * s
        cw = min(290 * s, (W - 48 * s - bw_ - 2 * 18 * s - max(0, len(ch_) - 2) * gap) / max(1, len(ch_)))
        ch = 82 * s
        y0 = 12 * s
        bx = W / 2 - bw_ / 2
        for j, k in enumerate(reversed(left)):
            self.mini_card(cv, bx - 18 * s - (j + 1) * cw - j * gap, y0 + 6 * s, cw, ch, k, i, s)
        for j, k in enumerate(right):
            self.mini_card(cv, bx + bw_ + 18 * s + j * (cw + gap), y0 + 6 * s, cw, ch, k, i, s)
        fd = m.fighters[b]
        col = rgb(fd["color"])
        gold, deep = (246, 200, 92), (62, 16, 38)
        lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
        shadow_panel(lay, (bx, y0, bx + bw_, y0 + bh_), int(20 * s), fill=deep + (240,), alpha=90)
        d = ImageDraw.Draw(lay)
        for q in range(int(bh_ * 0.45)):                    # 上半截一层暗红渐亮
            a = int(70 * (1 - q / (bh_ * 0.45)))
            d.line([(bx + 14 * s, y0 + 3 * s + q), (bx + bw_ - 14 * s, y0 + 3 * s + q)], fill=(170, 40, 80, a))
        d.rounded_rectangle((bx, y0, bx + bw_, y0 + bh_), int(20 * s), outline=gold + (255,), width=max(2, int(3 * s)))
        av = avatar(fd["key"], int(70 * s))
        ax, ay = bx + 16 * s, y0 + bh_ - av.size[1] - 10 * s
        d.rounded_rectangle((ax - 4 * s, ay - 4 * s, ax + av.size[0] + 4 * s, ay + av.size[1] + 4 * s), int(18 * s), fill=gold + (255,))
        paste(lay, av, ax, ay)
        d = ImageDraw.Draw(lay)
        self.crown(d, ax + av.size[0] / 2, ay - 4 * s, 34 * s, gold + (255,), outline=(120, 60, 20, 255))
        tx = ax + av.size[0] + 18 * s
        bf = font(17 * s, "Black")
        bwid = d.textlength("BOSS", font=bf) + 18 * s
        d.rounded_rectangle((tx, y0 + 11 * s, tx + bwid, y0 + 35 * s), int(12 * s), fill=gold + (255,))
        d.text((tx + bwid / 2, y0 + 23 * s), "BOSS", font=bf, fill=deep, anchor="mm")
        nf = font(27 * s, "Black")
        d.text((tx + bwid + 10 * s, y0 + 23 * s), fd["name"], font=nf, fill=(255, 246, 236), anchor="lm")
        nw = d.textlength(fd["name"], font=nf)
        sk_ft = font(15 * s, "Black")
        sw = d.textlength(fd["skill_name"], font=sk_ft) + 14 * s
        sx0 = tx + bwid + 10 * s + nw + 10 * s
        d.rounded_rectangle((sx0, y0 + 12 * s, sx0 + sw, y0 + 34 * s), int(11 * s), fill=col + (255,))
        lum = 0.3 * col[0] + 0.59 * col[1] + 0.11 * col[2]
        d.text((sx0 + sw / 2, y0 + 23 * s), fd["skill_name"], font=sk_ft, fill=(40, 30, 26) if lum > 170 else (255, 255, 255), anchor="mm")
        mx = m.hpmax(b)
        hpv = self.hp[i, b]
        mult = m.boss_pct / 100.0
        d.text((bx + bw_ - 18 * s, y0 + 23 * s), "%d / %d" % (int(round(hpv)), mx), font=font(23 * s, "Bold"), fill=(255, 236, 214), anchor="rm")
        x0b, x1b = tx, bx + bw_ - 18 * s
        yb, hb = y0 + 44 * s, 28 * s
        d.rounded_rectangle((x0b, yb, x1b, yb + hb), int(7 * s), fill=(30, 8, 20, 255))
        ins = 3 * s
        L = x1b - x0b - 2 * ins
        st0 = (m.hp_starts[b] if m.hp_starts else mx) / float(mx)
        if st0 < 0.999:                                     # 让出的部分：斜纹 + "让 N%"
            gx = x0b + ins + L * st0
            hat = Image.new("RGBA", lay.size, (0, 0, 0, 0))
            dh = ImageDraw.Draw(hat)
            for q in range(-40, int(L * (1 - st0) / s) + 40, 9):
                xx = gx + q * s
                dh.line([(xx, yb + hb), (xx + hb, yb)], fill=(150, 110, 120, 150), width=max(1, int(3 * s)))
            mk = Image.new("L", lay.size, 0)
            ImageDraw.Draw(mk).rectangle((gx, yb + ins, x1b - ins, yb + hb - ins), fill=255)
            hat.putalpha(Image.fromarray(np.minimum(np.array(hat)[:, :, 3], np.array(mk))))
            lay.alpha_composite(hat)
            d = ImageDraw.Draw(lay)
            if (x1b - gx) > 70 * s:
                d.text(((gx + x1b) / 2, yb + hb / 2), "让 %d%%" % m.give_pct, font=font(16 * s, "Black"), fill=(255, 230, 220), anchor="mm",
                       stroke_width=max(1, int(2 * s)), stroke_fill=(40, 10, 20))
        hp, lag = hpv / mx, self.lag[i, b] / mx
        bar_c = (238, 58, 98)
        if lag > 0.001:
            d.rounded_rectangle((x0b + ins, yb + ins, x0b + ins + L * lag, yb + hb - ins), int(5 * s), fill=(255, 244, 232, 255))
        if hp > 0.001:
            d.rounded_rectangle((x0b + ins, yb + ins, x0b + ins + L * hp, yb + hb - ins), int(5 * s), fill=bar_c + (255,))
            if L * hp > 10 * s:
                d.rectangle((x0b + ins + 4 * s, yb + ins + 1 * s, x0b + ins + L * hp - 4 * s, yb + ins + (hb - 2 * ins) * 0.34),
                            fill=(255, 150, 170, 255))
        base = max(1, m.hp_max)
        j = 1
        while base * j < mx - 1:                             # 每 1000 体力（一个普通人的血量）一道刻度
            xx = x0b + ins + L * base * j / mx
            d.line([(xx, yb + 2 * s), (xx, yb + hb - 2 * s)], fill=(30, 8, 20, 230), width=max(2, int(3 * s)))
            j += 1
        mtxt = ("%.2f" % mult).rstrip("0").rstrip(".")
        d.text((x0b, yb + hb + 12 * s), "体力 ×%s · 每格 = 一个普通人" % mtxt, font=font(16 * s, "Black"), fill=gold, anchor="lm")
        en = self.en[i, b]
        ew, eh, eg = 46 * s, 9 * s, 6 * s
        ex0 = x1b - 3 * ew - 2 * eg
        for q in range(3):
            ex = ex0 + q * (ew + eg)
            ey = yb + hb + 8 * s
            d.rounded_rectangle((ex, ey, ex + ew, ey + eh), int(4 * s), fill=(30, 8, 20, 230))
            fr = max(0.0, min(1.0, en - q))
            if fr > 0:
                c2 = mixc(col, (255, 236, 150), 0.35) if fr >= 0.999 else mixc(col, (255, 255, 255), 0.35)
                d.rounded_rectangle((ex + 1.5 * s, ey + 1.5 * s, ex + 1.5 * s + (ew - 3 * s) * fr, ey + eh - 1.5 * s), int(3 * s), fill=c2 + (255,))
        if not self.alive[i, b]:
            arr = np.array(lay).astype(float)
            g = arr[:, :, :3].mean(axis=2, keepdims=True)
            arr[:, :, :3] = arr[:, :, :3] * 0.3 + g * 0.7 * 0.8
            lay = Image.fromarray(arr.astype(np.uint8))
        cv.alpha_composite(lay)
        self.clock(cv, gt, s, W / 2, y0 + bh_ + 20 * s, 30 * s, fs=32)

    # -------------------------------------------------------------- 名牌（第八轮：组队用队伍色、Boss 带王冠、叠在一起时错开）
    def tags2(self, cv, i, s, skip=()):
        m, tl = self.m, self.tl
        fr = tl.frames[i]
        self._tag_boxes = []                                 # 12-16 小修：记下名牌位置，误伤字样躲开
        if fr["fz"] == "super" or fr["fz"] == "intro" and 0 <= fr["fk"] < 8:
            return
        W, H = cv.size
        d = ImageDraw.Draw(cv)
        big = len(m.fighters) > 2
        used = []
        boxes = []
        for k, fd in enumerate(m.fighters):
            if k in skip:
                continue
            sx, sy, st = self.head_xy(i, k, W, H, extra=0.15)
            if not st["vis"] or not st.get("alive", True) or st["act"] == "hidden":
                continue
            col = self.tag_col(k)
            if not (30 * s < sx < W - 30 * s):
                left = sx <= 30 * s
                ex = 26 * s if left else W - 26 * s
                ey = max((200 if self.layout in ("duel", "quad") else self.hud_bottom + 60) * s, min(H - 60 * s, sy + 60 * s))
                while any(u[0] == left and abs(u[1] - ey) < 34 * s for u in used):
                    ey += 36 * s
                used.append((left, ey))
                pts = [(ex + (-14 if left else 14) * s, ey), (ex + (8 if left else -8) * s, ey - 16 * s), (ex + (8 if left else -8) * s, ey + 16 * s)]
                d.polygon(pts, fill=col + (235,), outline=(255, 255, 255, 255))
                d.text((ex + (16 if left else -16) * s, ey), fd["name"], font=font(22 * s, "Black"), fill=col, anchor="lm" if left else "rm",
                       stroke_width=max(2, int(4 * s)), stroke_fill=(255, 255, 255))      # 12-16 小修：20 → 22、描边 3 → 4
                continue
            if not (150 * s < sy < H):
                continue
            boss = k == getattr(m, "boss", -1)
            ft = font((34 if boss else (30 if big else 28)) * s, "Black")
            txt = fd["name"]
            tw = d.textlength(txt, font=ft)
            ph = (46 if boss else (40 if big else 38)) * s
            pw = tw + (64 if boss else 22) * s
            boxes.append([sx - pw / 2, sy - ph - 8 * s, pw, ph, k, sx, sy, ft, txt, boss])
        boxes.sort(key=lambda bx_: bx_[1], reverse=True)    # 叠在一起的名牌往上错开
        placed = []
        obst = list(getattr(self, "_bub_boxes", []))         # 12-16 小修：别人的台词气泡也当障碍（原来名牌会被气泡名签压住）
        for bx_ in boxes:
            x0, y0, pw, ph = bx_[0], bx_[1], bx_[2], bx_[3]
            for _ in range(6):
                hit = [p for p in placed + obst if x0 < p[0] + p[2] + 4 * s and p[0] < x0 + pw + 4 * s and y0 < p[1] + p[3] + 3 * s and p[1] < y0 + ph + 3 * s]
                if not hit:
                    break
                y0 = min(p[1] for p in hit) - ph - 4 * s
            if self.g38:
                y0 = max(y0, (self.hud_bottom + 14) * s)
            bx_[1] = y0
            placed.append(bx_)
        self._tag_boxes = [(p[0], p[1], p[2], p[3]) for p in placed]
        for (x0, y0, pw, ph, k, sx, sy, ft, txt, boss) in placed:
            col = self.tag_col(k)
            team = self.tcol[k] is not None
            if y0 + ph < sy - 8 * s - 1:                     # 被挤上去的：一根细线连回头顶
                d.line([(sx, y0 + ph), (sx, sy - 9 * s)], fill=col + (200,), width=max(1, int(2 * s)))
            if boss:
                gold = (246, 200, 92)
                d.rounded_rectangle((x0, y0, x0 + pw, y0 + ph), int(ph / 2), fill=(70, 16, 40, 235), outline=gold + (255,), width=max(2, int(3 * s)))
                self.crown(d, x0 + 28 * s, y0 + ph / 2, 26 * s, gold + (255,), outline=(120, 60, 20, 255))
                d.text((x0 + 46 * s + (pw - 54 * s) / 2, y0 + ph / 2), txt, font=ft, fill=(255, 240, 220), anchor="mm")
                d.polygon([(sx - 8 * s, y0 + ph), (sx + 8 * s, y0 + ph), (sx, y0 + ph + 9 * s)], fill=gold + (255,))
                continue
            d.rounded_rectangle((x0, y0, x0 + pw, y0 + ph), int(ph / 2), fill=col + (225 if team else 215,),
                                outline=(255, 255, 255, 230) if team else None, width=max(1, int(2 * s)) if team else 0)
            ty = y0 + ph
            d.polygon([(sx - 7 * s, ty - 1 * s), (sx + 7 * s, ty - 1 * s), (sx, ty + 7 * s)], fill=col + (215,))
            lum = 0.3 * col[0] + 0.59 * col[1] + 0.11 * col[2]
            d.text((x0 + pw / 2, y0 + ph / 2), txt, font=ft, fill=(40, 30, 26) if lum > 170 else (255, 255, 255), anchor="mm")

    # -------------------------------------------------------------- 台词气泡
    @staticmethod
    def wrap2(d, text, ft, maxw):
        if d.textlength(text, font=ft) <= maxw or len(text) <= 6:
            return [text]
        best, bk = None, None
        n = len(text)
        for k in range(2, n - 1):
            a, b = text[:k], text[k:]
            if b[0] in "，。！？、…；：,.!?）」』":       # 标点不放在行首
                continue
            wa, wb = d.textlength(a, font=ft), d.textlength(b, font=ft)
            cost = max(wa, wb) - (12 if a[-1] in "，。！？、…；：,.!?" else 0)
            if best is None or cost < best:
                best, bk = cost, k
        return [text[:bk], text[bk:]] if bk else [text]

    def bubble_img(self, k, text, trig, s):
        """一个气泡：奶白圆角底（和信息栏同一种底色、圆角、阴影）、角色主色细边（组队用队伍色）、左上角名签；
        遗言深色底；胜利句金边。返回 (图, 气泡框在图里的位置, 底色, 边色, 边宽)。"""
        m = self.m
        fd = m.fighters[k]
        tagc = self.tag_col(k)
        win, last = trig == "WIN", trig == "LAST"
        ft = font((34 if win else 30) * s, "Bold")
        tmp = ImageDraw.Draw(Image.new("RGBA", (8, 8)))
        lines = self.wrap2(tmp, text, ft, 330 * s)
        lh = (44 if win else 40) * s
        tw = max(tmp.textlength(l, font=ft) for l in lines)
        chip_ft = font(20 * s, "Black")                   # 12-16 小修：17 → 20（1080p 下名签看得清）
        chip = fd["name"] + (" · 遗言" if last else (" · 胜利" if win else ""))
        cwid = tmp.textlength(chip, font=chip_ft) + 24 * s
        bw = max(tw + 40 * s, cwid + 30 * s, 120 * s)
        bh = len(lines) * lh + 34 * s
        pad = 30 * s
        im = Image.new("RGBA", (int(bw + 2 * pad), int(bh + 2 * pad + 24 * s)), (0, 0, 0, 0))
        x0, y0 = pad, pad + 12 * s
        if win:
            panel, edge, ink = (255, 250, 238, 248), (236, 178, 52), INK
        elif last:
            panel, edge, ink = (48, 42, 46, 240), (150, 140, 140), (248, 242, 236)
        else:
            panel, edge, ink = (255, 252, 246, 246), tagc, INK
        shadow_panel(im, (x0, y0, x0 + bw, y0 + bh), int(20 * s), fill=panel, blur=8, alpha=70)
        d = ImageDraw.Draw(im)
        ew = max(2, int((4 if win else 3) * s))
        d.rounded_rectangle((x0, y0, x0 + bw, y0 + bh), int(20 * s), outline=edge + (255,), width=ew)
        for q, l in enumerate(lines):
            d.text((x0 + bw / 2, y0 + 17 * s + lh * (q + 0.5)), l, font=ft, fill=ink, anchor="mm")
        cc = (236, 178, 52) if win else (tagc if not last else (110, 100, 104))
        d.rounded_rectangle((x0 + 14 * s, y0 - 15 * s, x0 + 14 * s + cwid, y0 + 15 * s), int(15 * s), fill=cc + (255,),
                            outline=(255, 255, 255, 255), width=max(1, int(2 * s)))
        lum = 0.3 * cc[0] + 0.59 * cc[1] + 0.11 * cc[2]
        d.text((x0 + 14 * s + cwid / 2, y0), chip, font=chip_ft, fill=(40, 30, 26) if lum > 170 else (255, 255, 255), anchor="mm")
        return im, (x0, y0, bw, bh), panel, edge, ew

    def bubbles(self, cv, i, s):
        """普通句 / 遗言：从事件那一步起 60 步（顿帧、慢放会拉长）贴在头顶；切立绘时不画；获胜画面开始后只画胜利句（每个胜者一个）。
        气泡躲开信息栏、K.O. 大字、名次表、获胜横幅，几个气泡叠在一起时往上错开。返回有气泡的人（他们的名牌就不画了）。"""
        tl, m = self.tl, self.m
        W, H = cv.size
        fr = tl.frames[i]
        self._bub_boxes = []                                 # 12-16 小修：记下气泡位置，误伤字样躲开
        if fr["fz"] == "super" or not self.says:
            return set()
        winf = tl.win_f
        items = []
        solo = len(getattr(tl, "winners", [])) == 1
        for d0 in self.says:
            if d0["trig"] == "WIN":
                if winf is None or i < winf + 10:
                    continue
                if solo:                                     # 12-16 美化：单人获胜的胜利句在底下字幕里，不再挂气泡
                    continue
                age, rem = i - (winf + 10), 99
            else:
                if winf is not None and i >= winf:
                    continue
                if not (d0["f"] <= i < d0["f1"]):
                    continue
                age, rem = i - d0["f"], d0["f1"] - i
            items.append((d0, age, rem))
        if not items:
            return set()
        top_lim = (self.hud_bottom + 16) * s
        excl = []
        if tl.ko_f is not None and 2 <= i - tl.ko_f < 76:
            excl.append((W / 2 - 400 * s, H * 0.45 - 140 * s, 800 * s, 250 * s))
        if tl.win_f is not None and i >= tl.win_f + 18 and len(m.fighters) > 2 and m.rank and not m.team_mode():
            excl.append((W - 470 * s, 160 * s, 470 * s, 600 * s))
        if tl.win_f is not None and i >= tl.win_f:
            excl.append((W / 2 - 460 * s, H - 196 * s, 920 * s, 196 * s))
        excl += self._banner_boxes(i, s, W, H)               # 12-16 小修：也躲开出局 / 结界横幅（原来会被不透明横幅盖住，三队 #790 K2 的台词看不见）
        placed, who = [], set()
        for (d0, age, rem) in sorted(items, key=lambda it: (it[0]["trig"] != "LAST", it[0]["who"])):
            k = d0["who"]
            hx, hy, st = self.head_xy(i, k, W, H, extra=0.25)
            if not st["vis"] or st.get("fade", 0) > 0.5:
                continue
            im, (bx0, by0, bw, bh), panel, edge, ew = self.bubble_img(k, d0["text"], d0["trig"], s)
            tail = 20 * s
            rx = min(max(hx - bw / 2, 14 * s), W - 14 * s - bw)
            ry = hy - tail - bh
            side = False
            if ry < top_lim:                                 # 头太靠上：放到头的旁边（靠画面中间那一侧）
                side = True
                ry = max(top_lim, hy - bh * 0.6)
                rx = hx + 60 * s if hx < W / 2 else hx - 60 * s - bw
                rx = min(max(rx, 14 * s), W - 14 * s - bw)
            for _ in range(8):
                obst = placed + excl
                hit = [p for p in obst if rx < p[0] + p[2] + 6 * s and p[0] < rx + bw + 6 * s and ry < p[1] + p[3] + 14 * s and p[1] < ry + bh + 14 * s]
                if not hit:
                    break
                up = min(p[1] for p in hit) - bh - 16 * s
                if up >= top_lim:
                    ry = up
                else:
                    ry = max(p[1] + p[3] for p in hit) + 16 * s
            ry = min(ry, H - bh - 20 * s)
            placed.append((rx, ry, bw, bh))
            self._bub_boxes = [(p[0], p[1] - 18 * s, p[2], p[3] + 18 * s) for p in placed]   # 连名签一起
            who.add(k)
            # 尾巴：从气泡边上指向头顶
            ax, ay = hx, hy - 4 * s
            if ay > ry + bh + 4 * s:
                tx0 = min(max(ax, rx + 26 * s), rx + bw - 26 * s)
                base = [(tx0 - 13 * s, ry + bh - 2 * s), (tx0 + 13 * s, ry + bh - 2 * s)]
                inner = [(tx0 - 10 * s, ry + bh - 4 * s), (tx0 + 10 * s, ry + bh - 4 * s)]
            else:
                ty0 = min(max(ay, ry + 22 * s), ry + bh - 22 * s)
                ex = rx + 2 * s if ax < rx + bw / 2 else rx + bw - 2 * s
                dx_ = 2 * s if ax < rx + bw / 2 else -2 * s
                base = [(ex, ty0 - 12 * s), (ex, ty0 + 12 * s)]
                inner = [(ex + dx_, ty0 - 9 * s), (ex + dx_, ty0 + 9 * s)]
            mx_, my_ = (base[0][0] + base[1][0]) / 2, (base[0][1] + base[1][1]) / 2
            L = math.hypot(ax - mx_, ay - my_)
            if L > 120 * s:                                  # 离头太远就截短尾巴
                ax, ay = mx_ + (ax - mx_) * 120 * s / L, my_ + (ay - my_) * 120 * s / L
                L = 120 * s
            ux, uy = (ax - mx_) / max(L, 1e-3), (ay - my_) / max(L, 1e-3)
            tip_in = (ax - ux * ew * 1.8, ay - uy * ew * 1.8)
            pop = 0.72 + 0.28 * ease_out_back(min(1.0, (age + 1) / 6.0))
            if rem < 6:                                      # 12-16 小修：退场先缩回去、最后 3 帧才变淡（原来 6 帧整块半透明）
                pop *= 0.8 + 0.2 * rem / 6.0
            a = min(1.0, (age + 1) / 3.0) * min(1.0, rem / 3.0)
            lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
            dl = ImageDraw.Draw(lay)
            if L > 6 * s:
                dl.polygon([base[0], base[1], (ax, ay)], fill=edge + (255,))
                dl.polygon([inner[0], inner[1], tip_in], fill=panel)
            if pop < 0.999:
                im = im.resize((max(1, int(im.size[0] * pop)), max(1, int(im.size[1] * pop))), Image.BILINEAR)
            cxb, cyb = rx + bw / 2, ry + bh / 2
            ox, oy = (bx0 + bw / 2) * pop, (by0 + bh / 2) * pop
            paste(lay, im, cxb - ox, cyb - oy)
            cv.alpha_composite(self.fade(lay, a))
        return who

    # -------------------------------------------------------------- 误伤（同队命中）
    def _banner_boxes(self, i, s, W, H):
        """12-16 小修：这一帧出局横幅、结界横幅、K.O. 大字大概占的地方（给误伤字样躲开用，宽度按最长的横幅估）。"""
        out = []
        final = self.tl.final_ko
        for e in self.ko:
            if final is not None and e is final:
                continue
            if 0 <= i - e["f"] < 80:
                yb = 150 * s if self.layout in ("duel", "quad") else (self.hud_bottom + 34) * s
                out.append((W / 2 - 400 * s, yb - 6 * s, 800 * s, 108 * s))
        if self.shrink_f is not None and 0 <= i - self.shrink_f < 75:
            out.append((W / 2 - 320 * s, (204 if self.g38 else 172) * s, 640 * s, 136 * s))
        if self.tl.ko_f is not None and 2 <= i - self.tl.ko_f < 76:
            out.append((W / 2 - 400 * s, H * 0.45 - 140 * s, 800 * s, 250 * s))
        return out

    def ff_pops(self, cv, i, s, skip=()):
        """同队命中：被打的人头旁弹"误伤！"+ 一行"队友 X 打的"。
        12-16 第八轮小修：两个队友同一下互相打中（对撞）时合并成一条"A 和 B 互相打中"；同一时刻还有几条时按框错开，
        并躲开名牌、台词气泡和信息栏（原来各画各的，三队样片 16 秒两条挤成一行、字叠在一起）。副标题 18 → 22，垫一块深色底。"""
        self._ff_boxes = []
        if not self.ff:
            return
        W, H = cv.size
        last = {}
        for e in self.ff:
            if 0 <= i - e["f"] < 30:
                last[e["vic"]] = e
        m = self.m
        items, used = [], set()
        for v in sorted(last, key=lambda q: last[q]["f"]):
            if v in skip or v in used:                       # 这个人头上正挂着气泡（多半是遗言），误伤字样就不叠了，横幅里会写
                continue
            e = last[v]
            a_ = e["att"]
            if a_ in last and a_ not in skip and a_ not in used and last[a_]["att"] == v and abs(last[a_]["f"] - e["f"]) <= 8:
                used |= {v, a_}
                e2 = last[a_]
                cnt = len({q["f"] for q in self.ff if {q["vic"], q["att"]} == {v, a_} and 0 <= max(e["f"], e2["f"]) - q["f"] < 60})   # 对撞两边同一帧算一下
                sub_ = "%s 和 %s 互相打中" % (m.fighters[min(v, a_)]["name"], m.fighters[max(v, a_)]["name"])
                items.append(dict(vics=(v, a_), f=min(e["f"], e2["f"]), cnt=cnt, sub=sub_))
            else:
                used.add(v)
                cnt = sum(1 for q in self.ff if q["vic"] == v and q["att"] == a_ and 0 <= e["f"] - q["f"] < 60)
                items.append(dict(vics=(v,), f=e["f"], cnt=cnt, sub="队友 %s 打的" % m.fighters[a_]["name"]))
        if not items:
            return
        top_lim = (self.hud_bottom + 24) * s
        obst = (list(getattr(self, "_tag_boxes", [])) + list(getattr(self, "_bub_boxes", [])) + list(getattr(self, "_combo_boxes", [])) +
                self._banner_boxes(i, s, W, H))
        placed = []
        ft_m, ft_s = font(34 * s, "Black"), font(22 * s, "Black")
        tmp = ImageDraw.Draw(cv)
        for it in items:
            hs = [self.head_xy(i, v, W, H, extra=0.15) for v in it["vics"]]
            hs = [h for h in hs if 0 < h[0] < W and h[2]["vis"]]
            if not hs:
                continue
            age = i - it["f"]
            hx = sum(h[0] for h in hs) / len(hs)
            hy = min(h[1] for h in hs)
            txt = "误伤！" if it["cnt"] <= 1 else "误伤 ×%d" % it["cnt"]
            bw = max(tmp.textlength(txt, font=ft_m), tmp.textlength(it["sub"], font=ft_s) + 20 * s) + 12 * s
            bh = 76 * s
            if len(hs) > 1:                                  # 合并的：挂在两人正上方
                x0 = hx - bw / 2
            else:                                            # 单个：头的右边，靠右出画就挪到左边
                x0 = hx + 34 * s
                if x0 + bw > W - 16 * s:
                    x0 = hx - 34 * s - bw
            x0 = min(max(x0, 16 * s), W - 16 * s - bw)
            y0 = hy - 52 * s - bh - age * 0.8 * s

            def hits(x_, y_):
                return [p for p in obst + placed if x_ < p[0] + p[2] + 6 * s and p[0] < x_ + bw + 6 * s and
                        y_ < p[1] + p[3] + 6 * s and p[1] < y_ + bh + 6 * s]

            def inside(x_, y_):
                return 16 * s <= x_ <= W - 16 * s - bw and top_lim <= y_ <= H - bh - 16 * s
            # 候选位置：头顶（被挡就往上叠）→ 头的左右两边 → 再在头附近一圈找；取第一个不挡名牌 / 气泡 / 连击 / 横幅、不出画的
            cands = []
            yy = y0
            for _ in range(6):
                cands.append((x0, yy))
                h_ = hits(x0, yy)
                if not h_:
                    break
                yy = min(p[1] for p in h_) - bh - 8 * s
                if yy < top_lim:
                    break
            xs_ = [h[0] for h in hs]
            ys_ = hy - 10 * s - age * 0.8 * s
            cands += [(max(xs_) + 56 * s, ys_), (min(xs_) - 56 * s - bw, ys_)]
            near = []
            for cx_ in (x0, hx - bw / 2, max(xs_) + 56 * s, min(xs_) - 56 * s - bw):
                cx_ = min(max(cx_, 16 * s), W - 16 * s - bw)
                for k_ in range(int((H - bh - 16 * s - top_lim) / (16 * s)) + 1):
                    near.append((cx_, top_lim + k_ * 16 * s))
            near.sort(key=lambda p: (p[0] - x0) ** 2 + (p[1] - y0) ** 2)
            pick = next(((cx_, cy_) for cx_, cy_ in cands + near if inside(cx_, cy_) and not hits(cx_, cy_)), None)
            if pick is None:
                pick = (x0, min(max(y0, top_lim), H - bh - 16 * s))
            x0, y0 = pick
            placed.append((x0, y0, bw, bh))
            self._ff_boxes = placed
            pop = 1.0 + 0.5 * max(0.0, 1 - age / 5.0) ** 2
            a = min(1.0, (age + 1) / 2.0) * (1.0 if age < 22 else max(0.0, 1 - (age - 22) / 8.0))
            lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
            dl = ImageDraw.Draw(lay)
            cx = x0 + bw / 2
            dl.text((cx, y0 + 20 * s), txt, font=font(34 * s * pop, "Black"), fill=(255, 206, 70), anchor="mm",
                    stroke_width=max(2, int(5 * s)), stroke_fill=(120, 26, 20))
            sw = tmp.textlength(it["sub"], font=ft_s) + 20 * s
            dl.rounded_rectangle((cx - sw / 2, y0 + 42 * s, cx + sw / 2, y0 + 74 * s), int(16 * s), fill=(96, 22, 18, 225),
                                 outline=(255, 206, 70, 255), width=max(1, int(2 * s)))
            dl.text((cx, y0 + 58 * s), it["sub"], font=ft_s, fill=(255, 255, 255), anchor="mm")
            cv.alpha_composite(self.fade(lay, a))

    # -------------------------------------------------------------- 开场：出场名单条 + Boss 亮相
    def mode_text(self):
        m = self.m
        n = len(m.fighters)
        if self.layout == "boss":
            return "Boss 战 · %d 打 1" % (n - 1)
        if m.team_mode():
            sizes = [sum(1 for k in range(n) if m.team_of(k) == t) for t in m.team_ids()]
            vs = "v".join(str(x) for x in sizes)
            if len(sizes) == 2:
                return "组队 %s" % vs
            return "%s队混战 %s" % ({3: "三", 4: "四", 5: "五", 6: "六"}.get(len(sizes), str(len(sizes))), vs)
        if n == 2:
            return "一对一"
        if n == 4:
            return "四人混战"
        return "%s人混战" % {3: "三", 5: "五", 6: "六"}.get(n, str(n))

    def intro_roster(self, cv, i, s):
        """5～6 人 / 组队 / Boss 局开场亮相时，底下一条出场名单（按队分组），镜头正对着谁就点亮谁。"""
        tl, m = self.tl, self.m
        if self.layout in ("duel", "quad") or not getattr(tl, "intro_shots", None):
            return
        pre = tl.pre
        if i >= pre + 6:
            return
        if tl.boss_intro and tl.boss_intro[0] <= i < tl.boss_intro[1] + 8:
            return
        cur = None
        for (k, f0, f1) in tl.intro_shots:
            if f0 <= i < f1:
                cur = k
        W, H = cv.size
        a = min(1.0, (i + 1) / 6.0) * (1.0 if i < pre - 4 else max(0.0, 1 - (i - pre + 4) / 10.0))
        if tl.boss_intro and i < tl.boss_intro[0]:
            a *= min(1.0, (tl.boss_intro[0] - i) / 4.0)
        if tl.boss_intro and i >= tl.boss_intro[1] + 8:
            a *= min(1.0, (i - tl.boss_intro[1] - 8) / 6.0)
        groups = self._groups()
        lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
        d = ImageDraw.Draw(lay)
        cw, chh, gap, ggap = 236 * s, 66 * s, 10 * s, 30 * s
        n = sum(len(g) for g in groups)
        total = n * cw + sum(len(g) - 1 for g in groups) * gap + (len(groups) - 1) * ggap
        x = W / 2 - total / 2
        y = H - 120 * s
        title = "%s · %s" % (m.stage.get("title", ""), self.mode_text())
        d.text((W / 2, y - 32 * s), title, font=font(32 * s, "Black"), fill=(255, 255, 255), anchor="mm", stroke_width=max(2, int(5 * s)),
               stroke_fill=(50, 36, 30))
        for gi, g in enumerate(groups):
            if gi:
                x += ggap
            gx0 = x
            for j, k in enumerate(g):
                if j:
                    x += gap
                fd = m.fighters[k]
                col = rgb(fd["color"])
                tc = self.tag_col(k)
                on = (k == cur)
                card = Image.new("RGBA", (int(cw + 40 * s), int(chh + 40 * s)), (0, 0, 0, 0))
                ox = oy = 20 * s
                boss = k == getattr(m, "boss", -1)
                shadow_panel(card, (ox, oy, ox + cw, oy + chh), int(16 * s), blur=6, alpha=70, fill=((70, 16, 40, 255) if boss else PANEL_SOLID))
                dc = ImageDraw.Draw(card)
                dc.rounded_rectangle((ox, oy, ox + cw, oy + chh), int(16 * s), outline=((246, 200, 92) if boss else tc) + (255,),
                                     width=max(2, int((5 if on else 3) * s)))
                av = avatar(fd["key"], int(50 * s))
                dc.rounded_rectangle((ox + 8 * s, oy + 5 * s, ox + 14 * s + av.size[0], oy + 11 * s + av.size[1]), int(14 * s), fill=col + (255,))
                paste(card, av, ox + 11 * s, oy + 8 * s)
                dc = ImageDraw.Draw(card)
                dc.text((ox + 72 * s, oy + 8 * s), fd["name"], font=font(23 * s, "Black"), fill=(255, 240, 220) if boss else INK)
                dc.text((ox + 72 * s, oy + 38 * s), ("BOSS · " if boss else "") + fd["skill_name"], font=font(17 * s, "Bold"),
                        fill=(246, 200, 92) if boss else mixc(col, INK, 0.35))
                if not on:                                   # 12-16 小修：没轮到的卡原来整张 62% 半透明（红墙透上来、字看不清）→ 底板不透明、往浅灰褪色
                    arr = np.array(card).astype(np.float32)
                    arr[..., :3] = arr[..., :3] * 0.62 + np.array([226, 220, 212], np.float32) * 0.38
                    card = Image.fromarray(arr.astype(np.uint8))
                sc = 1.08 if on else 1.0
                if sc != 1.0:
                    card = card.resize((int(card.size[0] * sc), int(card.size[1] * sc)), Image.BILINEAR)
                paste(lay, card, x + cw / 2 - card.size[0] / 2, y + chh / 2 - card.size[1] / 2)
                x += cw
            if m.team_mode():
                tc = self.tcol[g[0]]
                lab = TL.team_label(m, m.team_of(g[0]))
                ft = font(18 * s, "Black")
                tw = d.textlength(lab, font=ft) + 24 * s
                cx = (gx0 + x) / 2
                d.rounded_rectangle((cx - tw / 2, y + chh + 4 * s, cx + tw / 2, y + chh + 30 * s), int(13 * s), fill=tc + (255,),
                                    outline=(255, 255, 255, 255), width=max(1, int(2 * s)))
                lum = 0.3 * tc[0] + 0.59 * tc[1] + 0.11 * tc[2]
                d.text((cx, y + chh + 17 * s), lab, font=ft, fill=(40, 30, 26) if lum > 170 else (255, 255, 255), anchor="mm")
        cv.alpha_composite(self.fade(lay, a))

    def boss_reveal(self, cv, i, s):
        """Boss 亮相：四周压暗 → 深红金边斜色带从一侧扫入，立绘、"BOSS 登场"、名字、体力倍数（和让血），镜头慢慢推近 Boss。"""
        tl, m = self.tl, self.m
        if not getattr(tl, "boss_intro", None):
            return
        f0, f1 = tl.boss_intro
        if not (f0 <= i < f1 + 8):
            return
        W, H = cv.size
        b = m.boss
        fd = m.fighters[b]
        q = i - f0
        n = f1 - f0
        inn = 1 - (1 - min(1.0, q / 7.0)) ** 3
        out = max(0.0, (q - (n - 4)) / 12.0)
        hx, hy, st = self.head_xy(i, b, W, H, extra=-0.9)
        dark = 0.55 * min(1.0, q / 5.0) * (1 - min(1.0, out))
        if dark > 0:
            yy, xx = np.mgrid[0:H:2, 0:W:2]
            rr = np.sqrt((xx - hx) ** 2 + (yy - hy) ** 2) / (0.3 * W)
            k = np.clip((rr - 0.55) / 0.7, 0, 1) * dark
            k = np.array(Image.fromarray((k * 255).astype(np.uint8)).resize((W, H), Image.BILINEAR)).astype(float) / 255.0
            arr = np.array(cv).astype(float)
            tint = np.array([30, 8, 22])
            arr[:, :, :3] = arr[:, :, :3] * (1 - k[..., None]) + tint * k[..., None]
            cv.paste(Image.fromarray(arr.astype(np.uint8)), (0, 0))
        gold, red = (246, 200, 92), (150, 30, 70)
        lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
        dl = ImageDraw.Draw(lay)
        left = hx > W / 2                       # 色带和字放在 Boss 的另一侧
        cy = H * 0.82                           # 色带在 Boss 脚下（镜头把 Boss 摆在画面中上）
        bh = 200 * s
        ang = math.radians(-6 if left else 6)
        L = W * 1.5
        x_off = (-1 if left else 1) * (1 - inn) * W * 1.1
        cxb = W / 2 + x_off

        def rot(px, py):
            dx, dy = px - cxb, py - cy
            return cxb + dx * math.cos(ang) - dy * math.sin(ang), cy + dx * math.sin(ang) + dy * math.cos(ang)
        dl.polygon([rot(cxb - L / 2, cy - bh / 2), rot(cxb + L / 2, cy - bh / 2), rot(cxb + L / 2, cy + bh / 2), rot(cxb - L / 2, cy + bh / 2)],
                   fill=red + (222,))
        for edge in (-1, 1):
            y0 = cy + edge * bh / 2
            dl.line([rot(cxb - L / 2, y0), rot(cxb + L / 2, y0)], fill=gold + (255,), width=int(7 * s))
        rs = np.random.RandomState(5)
        for _ in range(20):
            yy0 = cy + rs.uniform(-0.42, 0.42) * bh
            ln = rs.uniform(0.15, 0.35) * W
            xx0 = ((rs.uniform(0, W * 1.6) + (0.05 * W * q) * (-1 if left else 1)) % (W * 1.6)) - W * 0.3
            dl.line([rot(xx0, yy0), rot(xx0 + ln, yy0)], fill=(255, 210, 150, 90), width=max(1, int(rs.uniform(2, 4) * s)))
        pw_ = 0
        if art_path(fd["key"]):
            art = portrait(fd["key"], int(470 * s))
            pw_ = art.size[0]
            ax = (W * 0.99 - art.size[0] if not left else W * 0.01) + x_off * 0.9
            paste(lay, art, ax, cy + bh / 2 - art.size[1] + 30 * s)
        # 字放在立绘旁边、Boss 的另一侧（镜头把 Boss 摆在左三分之一，见 timeline 的 Boss 亮相机位）
        tx = (W * 0.99 - pw_ * 1.0 if not left else W * 0.01 + pw_ * 1.0) + x_off
        anc = "rm" if not left else "lm"
        dl = ImageDraw.Draw(lay)
        dl.text((tx, cy - 64 * s), "BOSS 登场", font=font(36 * s, "Black"), fill=gold, anchor=anc, stroke_width=int(4 * s), stroke_fill=(60, 10, 30))
        dl.text((tx, cy + 2 * s), fd["name"], font=font(90 * s, "Black"), fill=(255, 246, 236), anchor=anc, stroke_width=int(7 * s),
                stroke_fill=(60, 10, 30))
        mult = m.boss_pct / 100.0
        line = "体力 ×%s（%d）" % (("%.2f" % mult).rstrip("0").rstrip("."), m.hpmax(b))
        if m.give_pct:
            line += " · 开局让出 %d%%" % m.give_pct
        line += " · %s" % fd["skill_name"]
        dl.text((tx, cy + 72 * s), line, font=font(32 * s, "Black"), fill=(255, 226, 170), anchor=anc, stroke_width=int(4 * s),
                stroke_fill=(60, 10, 30))
        cv.alpha_composite(self.fade(lay, 1.0 - min(1.0, out)))
        if q < 3:
            cv.alpha_composite(Image.new("RGBA", cv.size, (255, 236, 220, int(120 * (1 - q / 3.0)))))

    # -------------------------------------------------------------- 终局：胜队横幅（组队 / Boss）
    def win_team(self, cv, i, s, age):
        m = self.m
        W, H = cv.size
        wt = m.winner_team
        a = min(1.0, age / 6.0)
        lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
        d = ImageDraw.Draw(lay)
        if wt is None or wt < 0:
            txt, col, mem = "平局", (150, 140, 130), []
        else:
            mem = [k for k in range(len(m.fighters)) if m.team_of(k) == wt]
            lab = TL.team_label(m, wt)
            if self.layout == "boss" and m.boss in mem:
                txt = "Boss %s 获胜" % m.fighters[m.boss]["name"]
                col = (192, 40, 94)
            else:
                txt = "%s 获胜" % lab
                col = self.tcol[mem[0]] if mem and self.tcol[mem[0]] else (150, 140, 130)
        ft = font(42 * s, "Black")
        avs = int(58 * s)
        tw = d.textlength(txt, font=ft)
        boss_won = self.layout == "boss" and wt is not None and wt >= 0 and m.boss in mem
        bw = tw + 64 * s + len(mem) * (avs + 10 * s) + (46 * s if boss_won else 0)
        bh = 86 * s
        x0, y0 = W / 2 - bw / 2, H - 150 * s + (1 - a) * 30 * s
        shadow_panel(lay, (x0, y0, x0 + bw, y0 + bh), int(40 * s))
        d = ImageDraw.Draw(lay)
        d.rounded_rectangle((x0, y0, x0 + bw, y0 + bh), int(40 * s), outline=col + (255,), width=int(5 * s))
        x = x0 + 26 * s
        for k in mem:
            av = avatar(m.fighters[k]["key"], avs)
            if not m.st[k][-1].alive:                         # 倒下的队友：头像变灰
                arr = np.array(av).astype(float)
                g = arr[:, :, :3].mean(axis=2, keepdims=True)
                arr[:, :, :3] = g * 0.8
                av = Image.fromarray(arr.astype(np.uint8))
            d.rounded_rectangle((x - 3 * s, y0 + (bh - avs) / 2 - 3 * s, x + avs + 3 * s, y0 + (bh + avs) / 2 + 3 * s), int(16 * s),
                                fill=rgb(m.fighters[k]["color"]) + (255,))
            paste(lay, av, x, y0 + (bh - avs) / 2)
            x += avs + 10 * s
        d = ImageDraw.Draw(lay)
        if boss_won:
            self.crown(d, x + 20 * s, y0 + bh / 2 - 2 * s, 34 * s, (246, 200, 92, 255), outline=(120, 60, 20, 255))
            x += 46 * s
        d.text((x + 8 * s, y0 + bh / 2), txt, font=ft, fill=INK, anchor="lm")
        cv.alpha_composite(self.fade(lay, a))

    # -------------------------------------------------------------- 样片剪接处
    def cut_fx(self, cv, i, s):
        W, H = cv.size
        for (f, n) in getattr(self.tl, "cut_frames", []):
            age = i - f
            if 0 <= age < 3:
                cv.alpha_composite(Image.new("RGBA", cv.size, (255, 255, 255, int(170 * (1 - age / 3.0)))))
            if 0 <= age < 36:                                # 左下角一个小签，不挡画面
                a = min(1.0, (age + 1) / 4.0) * (1.0 if age < 26 else (36 - age) / 10.0)
                lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
                txt = "样片略过中间 %d 秒" % int(round(n / 30.0))
                ft = font(24 * s, "Black")
                tw = ImageDraw.Draw(lay).textlength(txt, font=ft)
                shadow_panel(lay, (24 * s, H - 78 * s, 24 * s + tw + 36 * s, H - 34 * s), int(22 * s))
                ImageDraw.Draw(lay).text((42 * s, H - 56 * s), txt, font=ft, fill=SUB, anchor="lm")
                cv.alpha_composite(self.fade(lay, a))

    # ============================================================== 12-16 美化：名号卡、KO 冲击帧、读秒判定板、胜利字幕
    def name_cards(self, cv, i, s):
        """比武大会开场：镜头对着谁，谁的名号卡就从画面另一侧滑进来（名号用行楷一笔写出来，下面一行兵器）。Boss 用原来的 Boss 亮相。"""
        tl, m = self.tl, self.m
        if not getattr(tl, "jianghu", False) or not getattr(tl, "intro_shots", None) or i >= tl.pre:
            return
        for (k, f0, f1) in tl.intro_shots:
            if not (f0 <= i < f1):
                continue
            if self.layout == "boss" and k == m.boss:
                return
            fd = m.fighters[k]
            age, rem = i - f0, f1 - i
            card = JH.name_card(fd, s, compact=True, age=age, team_col=self.tcol[k])
            W, H = cv.size
            hx, hy, st = self.head_xy(i, k, W, H)
            right = hx < W / 2
            u = JH.ease_back(min(1.0, (age + 1) / 7.0))
            out = max(0.0, (5 - rem) / 5.0)
            x = (W * 0.55 if right else W * 0.45 - card.size[0]) + (1 - u) * 140 * s * (1 if right else -1) + out * 80 * s * (1 if right else -1)
            y = max((self.hud_bottom + 40) * s, H * 0.26)
            a = min(1.0, (age + 1) / 4.0) * (1 - out)
            sh = Image.new("RGBA", (card.size[0] + 60, card.size[1] + 60), (0, 0, 0, 0))
            ImageDraw.Draw(sh).rounded_rectangle((30, 36, 30 + card.size[0], 36 + card.size[1]), int(18 * s), fill=(0, 0, 0, 120))
            sh = sh.filter(ImageFilter.GaussianBlur(12))
            lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
            paste(lay, sh, x - 30, y - 30)
            paste(lay, card, x, y)
            cv.alpha_composite(self.fade(lay, a))
            return

    def ko_fx(self, cv, i, s):
        """KO 收尾（画在 3D 画面上、信息栏之前）：慢放时四周压暗 + 速度线；终结一击顿帧的前 3 帧是冲击帧（反相墨白 + 放射线 + 星爆）。"""
        tl, m = self.tl, self.m
        if tl.final_ko is None or tl.final_ko.get("f", -1) < 0:
            return
        W, H = cv.size
        e = tl.ko_hit or tl.final_ko
        hx, hy = self.project(i, (e["x"], 0.0, e["z"] + (0.0 if e is tl.ko_hit else 0.9)), W, H)
        hx, hy = min(max(hx, 0.1 * W), 0.9 * W), min(max(hy, 0.15 * H), 0.85 * H)
        a0 = tl.frame_of(tl.final_ko["s"] - TL.KO_SLOW[0])
        a1 = tl.win_f if tl.win_f is not None else a0 + 90
        if a0 <= i < a1 + 10:
            a = min(1.0, (i - a0 + 1) / 8.0) * (1.0 if i < a1 else max(0.0, 1 - (i - a1) / 10.0))
            JH.speed_vignette(cv, hx, hy, 0.75 * a, seed=i % 3)
        fz = getattr(tl, "ko_freeze", None)
        if fz and 0 <= i - fz[0] < 3:
            kl = tl.final_ko.get("killer", -1)
            col = rgb(m.fighters[kl]["color"]) if kl is not None and kl >= 0 else (255, 200, 80)
            JH.impact(cv, hx, hy, i - fz[0], col=mixc(col, (255, 220, 120), 0.35))

    def judge(self, cv, i, s):
        """读秒判胜：时间到大字收起来以后弹出判定板——每人（组队按队）剩余体力的条一格格涨上来，赢的一行盖"胜"字印。"""
        tl, m = self.tl, self.m
        jf = getattr(tl, "judge_f", None)
        if jf is None or tl.win_f is None or not (jf <= i < tl.win_f + 10):
            return
        n = len(m.fighters)
        if n > 2 and not m.team_mode():
            return                                           # 个人混战读秒照旧出名次表
        W, H = cv.size
        age = i - jf
        out = max(0.0, (i - tl.win_f) / 10.0)
        rows = []
        if m.team_mode() and n > 2:
            for t in m.team_ids():
                mem = [k for k in range(n) if m.team_of(k) == t]
                hp = sum(max(0.0, self.hp[min(i, tl.n - 1), k]) for k in mem)
                mx = sum(m.hpmax(k) for k in mem)
                rows.append(dict(lab=TL.team_label(m, t), keys=mem, hp=hp, mx=mx, win=(t == m.winner_team),
                                 col=self.tcol[mem[0]] or rgb(m.fighters[mem[0]]["color"])))
        else:
            for k in range(n):
                rows.append(dict(lab=m.fighters[k]["name"], keys=[k], hp=max(0.0, self.hp[min(i, tl.n - 1), k]), mx=m.hpmax(k),
                                 win=(k == m.winner), col=rgb(m.fighters[k]["color"])))
        pw, rh = 980 * s, 104 * s
        ph = 150 * s + rh * len(rows)
        # 判定板放在画面下方（两个人的上半身、头顶名牌留在上面看得见）
        x0, y0 = W / 2 - pw / 2, H - ph - 44 * s + (1 - JH.ease_out(min(1.0, (age + 1) / 7.0))) * 40 * s + out * 50 * s
        lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
        bg = JH.card_bg(int(pw), int(ph), (200, 170, 110), seed=41)
        bg = JH.round_mask(bg, int(26 * s))
        sh = Image.new("RGBA", (bg.size[0] + 80, bg.size[1] + 80), (0, 0, 0, 0))
        ImageDraw.Draw(sh).rounded_rectangle((40, 48, 40 + bg.size[0], 48 + bg.size[1]), int(26 * s), fill=(0, 0, 0, 130))
        paste(lay, sh.filter(ImageFilter.GaussianBlur(14)), x0 - 40, y0 - 40)
        paste(lay, bg, x0, y0)
        d = ImageDraw.Draw(lay)
        d.rounded_rectangle((x0, y0, x0 + pw, y0 + ph), int(26 * s), outline=JH.GOLD + (255,), width=max(2, int(3 * s)))
        d.text((x0 + 40 * s, y0 + 70 * s), "判定", font=font(92 * s, path=FONT_XK), fill=JH.CREAM, anchor="lm",
               stroke_width=max(1, int(2 * s)), stroke_fill=(40, 26, 20))
        sub = "时间到 · 按%s剩余体力" % ("各队" if (m.team_mode() and n > 2) else "")
        d.text((x0 + 250 * s, y0 + 78 * s), sub, font=font(30 * s, "Bold"), fill=(226, 214, 196), anchor="lm")
        grow = JH.ease_out((age - 6) / 22.0)
        decided = age >= 34
        for r, row in enumerate(rows):
            yy = y0 + 140 * s + r * rh
            cx = x0 + 40 * s
            for k in row["keys"][:3]:
                av = avatar(m.fighters[k]["key"], int(70 * s))
                if decided and not row["win"]:
                    arr = np.array(av).astype(float)
                    arr[..., :3] = arr[..., :3].mean(axis=2, keepdims=True) * 0.7
                    av = Image.fromarray(arr.astype(np.uint8))
                d.rounded_rectangle((cx - 3 * s, yy - 3 * s, cx + av.size[0] + 3 * s, yy + av.size[1] + 3 * s), int(16 * s),
                                    fill=row["col"] + (255,))
                paste(lay, av, cx, yy)
                cx += av.size[0] + 10 * s
            d = ImageDraw.Draw(lay)
            d.text((cx + 10 * s, yy + 20 * s), row["lab"], font=font(34 * s, "Black"),
                   fill=JH.CREAM if (row["win"] or not decided) else (150, 142, 132), anchor="lm")
            bx0, bx1 = x0 + 330 * s, x0 + pw - 220 * s
            by, bh = yy + 44 * s, 26 * s
            d.rounded_rectangle((bx0, by, bx1, by + bh), int(13 * s), fill=(20, 16, 20, 255), outline=(110, 96, 86, 255), width=max(1, int(2 * s)))
            frac = row["hp"] / max(1.0, row["mx"]) * grow
            if frac > 0.002:
                fc = row["col"] if (row["win"] or not decided) else (120, 112, 106)
                d.rounded_rectangle((bx0 + 3 * s, by + 3 * s, bx0 + 3 * s + (bx1 - bx0 - 6 * s) * frac, by + bh - 3 * s), int(10 * s), fill=fc + (255,))
            d.text((bx1 + 22 * s, by + bh / 2), "%d" % int(round(row["hp"] * grow)), font=font(46 * s, "Black"),
                   fill=JH.GOLD if (row["win"] and decided) else JH.CREAM, anchor="lm")
            if decided and row["win"]:
                q = age - 34
                sc = 1.0 + 0.9 * (1 - JH.ease_out(min(1.0, (q + 1) / 6.0)))
                st_ = JH.seal("胜", int(84 * s * sc))
                paste(lay, st_, x0 + pw - 30 * s - st_.size[0] / 2 - 40 * s, yy + 36 * s - st_.size[1] / 2)
                d = ImageDraw.Draw(lay)
        cv.alpha_composite(self.fade(lay, min(1.0, (age + 1) / 5.0) * (1 - min(1.0, out))))

    def victory(self, cv, i, s):
        """单人获胜：画面下方一条深色渐变，左边名号（行楷）+"胜"字印 + 结果签（K.O. 胜 / 读秒判定胜），下面一行它自己写的胜利句
        （一字一字打出来）。组队 / 围攻赢了的几个人照旧：胜队横幅 + 各自头顶胜利句气泡。返回 True = 这一帧画了（旧的获胜横幅不再画）。"""
        tl, m = self.tl, self.m
        if tl.win_f is None or i < tl.win_f:
            return False
        ws = getattr(tl, "winners", [])
        if len(ws) != 1:
            return False
        k = ws[0]
        fd = m.fighters[k]
        W, H = cv.size
        age = i - tl.win_f
        col = rgb(fd["color"])
        a = min(1.0, (age + 1) / 8.0)
        # 底下一条深色渐变
        hh = int(H * 0.36)
        g = (np.clip((np.arange(hh) / hh - 0.05) / 0.95, 0, 1) ** 1.3 * 215 * a).astype(np.uint8)
        band = Image.new("RGBA", (W, hh), (10, 8, 12, 0))
        band.putalpha(Image.fromarray(np.repeat(g[:, None], W, axis=1)))
        cv.alpha_composite(band, (0, H - hh))
        lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
        d = ImageDraw.Draw(lay)
        x0 = W * 0.07
        title = fd.get("title") or fd["name"]
        sub = "神秘模型" if fd["key"] == "mask_fish" else "蒙面高手" if fd.get("masked") else (fd.get("model") or fd["name"])
        res = "读秒判定胜" if tl.time_e is not None else ("K.O. 胜" if tl.final_ko is not None else "胜")
        if self.g38 and tl.time_e is not None:
            res = "读秒判定胜 · 264 : 261（+3）"
        if len(m.fighters) > 2 and tl.final_ko is not None:
            res = "Boss 守擂成功" if k == getattr(m, "boss", -1) else "K.O. · 最后站着的人"
        y1 = H - 250 * s
        # 小签：模型名 / 蒙面高手 + 结果
        ft_c = font(28 * s, "Black")
        cw = d.textlength(sub, font=ft_c) + 30 * s
        d.rounded_rectangle((x0, y1 - 58 * s, x0 + cw, y1 - 14 * s), int(22 * s), fill=(col if not fd.get("masked") else (64, 64, 78)) + (255,))
        lum = 0.3 * col[0] + 0.59 * col[1] + 0.11 * col[2]
        d.text((x0 + cw / 2, y1 - 36 * s), sub, font=ft_c, fill=(30, 24, 22) if (lum > 170 and not fd.get("masked")) else (255, 255, 255), anchor="mm")
        rw = d.textlength(res, font=ft_c) + 30 * s
        d.rounded_rectangle((x0 + cw + 12 * s, y1 - 58 * s, x0 + cw + 12 * s + rw, y1 - 14 * s), int(22 * s), outline=JH.GOLD + (255,),
                            width=max(2, int(3 * s)), fill=(30, 22, 18, 220))
        d.text((x0 + cw + 12 * s + rw / 2, y1 - 36 * s), res, font=ft_c, fill=JH.GOLD, anchor="mm")
        # 名号（行楷，一笔写出来）
        ft_t = font(128 * s, path=FONT_XK)
        tw = d.textlength(title, font=ft_t)
        d.text((x0 + 5 * s, y1 + 6 * s), title, font=ft_t, fill=(0, 0, 0, 170))
        d.text((x0, y1), title, font=ft_t, fill=JH.CREAM, stroke_width=max(1, int(2 * s)), stroke_fill=(40, 26, 20))
        lay = JH.brush_reveal(lay, (x0, y1, x0 + tw, y1 + 140 * s), (age - 2) / 10.0)
        if age >= 9:                                         # "胜"字印砸下来
            q = age - 9
            sc = 1.0 + 1.1 * (1 - JH.ease_out(min(1.0, (q + 1) / 5.0)))
            st_ = JH.seal("胜", int(108 * s * sc))
            paste(lay, st_, x0 + tw + 34 * s + 54 * s - st_.size[0] / 2, y1 + 66 * s - st_.size[1] / 2)
        # 胜利句（它自己写进程序的 victory 台词）
        qs = [d0 for d0 in self.says if d0["trig"] == "WIN" and d0["who"] == k]
        if qs and age >= 16:
            txt = qs[0]["text"]
            nch = int((age - 16) / 1.6) + 1
            ft_q = font(46 * s, "Bold", path=FONT_SERIF)
            d = ImageDraw.Draw(lay)
            shown = "「" + txt[:nch] + ("」" if nch >= len(txt) else "")
            d.text((x0 + 4 * s, H - 92 * s + 3 * s), shown, font=ft_q, fill=(0, 0, 0, 160), anchor="lm")
            d.text((x0, H - 92 * s), shown, font=ft_q, fill=(255, 246, 230), anchor="lm")
        cv.alpha_composite(self.fade(lay, a))
        return True

    def frame(self, im, i):
        cv = im.convert("RGBA")
        s = cv.size[0] / 1920.0
        self.ko_fx(cv, i, s)                             # 12-16 美化：KO 慢放压暗 / 冲击帧（画在 3D 画面上，信息栏照常压在上面）
        self.super_fx(cv, i, s)
        self.boss_reveal(cv, i, s)
        if self.g38:
            import g38_director
            g38_director.draw_annotations(self, cv, i, s)
        # 第八轮：先算台词气泡（有气泡的人不再画名牌，气泡上自带名签），名牌 → 气泡 → 信息栏 → 连击 → 误伤 → 横幅 / K.O.
        lay_b = Image.new("RGBA", cv.size, (0, 0, 0, 0))
        who = self.bubbles(lay_b, i, s)
        skip_tags = set(who)
        if self.g38 and self.tl.win_f is not None and i >= self.tl.win_f:
            skip_tags |= set(range(len(self.m.fighters)))
        self.tags2(cv, i, s, skip=skip_tags)
        self.combos(cv, i, s)
        cv.alpha_composite(lay_b)
        if self.g38:
            import g38_director
            g38_director.draw_hud(self, cv, i, s)
        elif self.layout == "boss":
            self.hud_boss(cv, i, s)
        elif self.layout == "row":
            self.hud_row(cv, i, s)
        elif self.layout == "quad":
            self.hud4(cv, i, s)
        else:
            self.hud(cv, i, s)
        self.ff_pops(cv, i, s, skip=who)
        self.intro_roster(cv, i, s)
        self.name_cards(cv, i, s)
        self.events_fx(cv, i, s)
        if not self.g38:
            self.judge(cv, i, s)
        self.cut_fx(cv, i, s)
        return cv.convert("RGB")


def Timeline_INTRO():
    return TL.INTRO


def main():
    src, out = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)
    m = source.load()
    tl = TL.Timeline(m)
    C = Composer(m, tl)
    a, b = 0, tl.n
    only = None
    if len(sys.argv) > 3:
        if ":" in sys.argv[3]:
            a, b = [int(v) for v in sys.argv[3].split(":")]
        else:
            only = [int(v) for v in sys.argv[3].split(",")]
    rng = only if only else range(a, min(b, tl.n))
    for i in rng:
        fn = None
        for ext in (".jpg", ".png"):
            for pat in ("%05d", "f%05d"):
                p = os.path.join(src, (pat % i) + ext)
                if os.path.exists(p):
                    fn = p
                    break
            if fn:
                break
        if not fn:
            continue
        o = os.path.join(out, "%05d.jpg" % i)
        if os.path.exists(o) and os.path.getmtime(o) > os.path.getmtime(fn) and not only:
            continue
        C.frame(Image.open(fn), i).save(o, quality=94)
    print("COMPOSE_DONE", a, b, flush=True)


if __name__ == "__main__":
    main()
