# -*- coding: utf-8 -*-
"""生成场地用的贴图（PIL）：围板 LED 广告条、中圈标志。python make_assets.py [输出目录]"""
import os
import sys

from PIL import Image, ImageDraw, ImageFilter, ImageFont

FONT_VF = r"C:\Windows\Fonts\NotoSansSC-VF.ttf"
HERE = os.path.dirname(os.path.abspath(__file__))
OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(HERE), "素材", "贴图")


def font(size, weight="Black"):
    f = ImageFont.truetype(FONT_VF, size)
    try:
        f.set_variation_by_name(weight)
    except Exception:
        pass
    return f


ADS = [
    ("AI 训练 AI", "#4FF0FF", "#0B1A2E"),
    ("TPU · 限时训练", "#FFC94A", "#1E140A"),
    ("2v2 足球", "#FF6FB5", "#22091A"),
    ("自我对弈 · 强化学习", "#8CFF7A", "#0C1E0E"),
    ("神经网络 ≤ 256k 字符", "#B79CFF", "#140E2A"),
    ("第 8 集原版规则", "#FF8A5B", "#24100A"),
]


def ad_strip(path, unit_w=1024, h=128):
    W = unit_w * len(ADS)
    im = Image.new("RGB", (W, h), (8, 10, 18))
    glow = Image.new("RGB", (W, h), (0, 0, 0))
    d = ImageDraw.Draw(im)
    g = ImageDraw.Draw(glow)
    for i, (txt, fg, bg) in enumerate(ADS):
        x0 = i * unit_w
        d.rectangle((x0, 0, x0 + unit_w - 1, h - 1), fill=bg)
        # LED 点阵感：横向细暗线
        for y in range(0, h, 4):
            d.line((x0, y, x0 + unit_w, y), fill=tuple(max(0, int(c * 0.7)) for c in Image.new("RGB", (1, 1), bg).getpixel((0, 0))))
        f = font(70)
        d.text((x0 + unit_w / 2, h / 2 + 2), txt, font=f, fill=fg, anchor="mm")
        g.text((x0 + unit_w / 2, h / 2 + 2), txt, font=f, fill=fg, anchor="mm")
        d.rectangle((x0, 0, x0 + 5, h), fill=(20, 22, 30))
    glow = glow.filter(ImageFilter.GaussianBlur(10))
    from PIL import ImageChops
    out = ImageChops.add(im, Image.eval(glow, lambda v: v // 2))
    out.save(path)


def center_logo(path, s=1024):
    """中圈里的草皮印花：一个足球 + "AI 训练 AI"，白色半透明（Blender 里乘到草皮上）。"""
    im = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.text((s / 2, s / 2), "AI 训练 AI", font=font(150), fill=(255, 255, 255, 255), anchor="mm")
    d.text((s / 2, s / 2 + 150), "TRAIN · PLAY · LEARN", font=font(54, "Bold"), fill=(255, 255, 255, 255), anchor="mm")
    im.save(path)


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    ad_strip(os.path.join(OUT, "围板广告.png"))
    center_logo(os.path.join(OUT, "中圈印花.png"))
    print("OK", OUT)
