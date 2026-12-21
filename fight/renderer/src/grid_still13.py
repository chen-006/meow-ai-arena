# -*- coding: utf-8 -*-
r"""第七轮：九张场地"对局中"静帧拼九宫格（still13 出的 <图名>.png）。
python src\grid_still13.py <静帧目录> <输出.jpg> [标注 图名=说明 ...]"""
import os
import sys

from PIL import Image, ImageDraw, ImageFont

NINE = [("bamboo", "竹林"), ("bridge", "断桥"), ("dojo", "道场"), ("arena4", "演武场"), ("temple4", "古寺"), ("rooftop", "屋顶"),
        ("dock", "码头"), ("tower", "高塔"), ("harbor4", "港口")]


def main():
    src, dst = sys.argv[1], sys.argv[2]
    note = dict(a.split("=", 1) for a in sys.argv[3:] if "=" in a)
    w, h = 960, 540
    cv = Image.new("RGB", (w * 3 + 24, h * 3 + 24), (20, 20, 24))
    d = ImageDraw.Draw(cv)
    ft = ImageFont.truetype(r"C:\Windows\Fonts\NotoSansSC-VF.ttf", 28)
    for i, (mp, nm) in enumerate(NINE):
        p = os.path.join(src, mp + ".png")
        x, y = (i % 3) * (w + 12), (i // 3) * (h + 12)
        if os.path.exists(p):
            cv.paste(Image.open(p).convert("RGB").resize((w, h), Image.LANCZOS), (x, y))
        t = "%s（%s）%s" % (nm, mp, (" · " + note[mp]) if mp in note else "")
        tw = d.textlength(t, font=ft)
        d.rounded_rectangle((x + 10, y + h - 52, x + 30 + tw, y + h - 10), 10, fill=(0, 0, 0))
        d.text((x + 20, y + h - 50), t, fill=(255, 255, 255), font=ft)
    cv.save(dst, quality=90)


if __name__ == "__main__":
    main()
