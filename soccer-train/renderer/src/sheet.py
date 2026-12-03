# -*- coding: utf-8 -*-
"""拼联系表：python sheet.py 输出.jpg 图1 图2 ... [--cols 3] [--w 640] [--labels a,b,c]"""
import sys
from PIL import Image, ImageDraw, ImageFont


def main():
    a = sys.argv[1:]
    out = a[0]
    cols, w, labels, files = 3, 640, None, []
    k = 1
    while k < len(a):
        if a[k] == "--cols":
            cols = int(a[k + 1]); k += 2
        elif a[k] == "--w":
            w = int(a[k + 1]); k += 2
        elif a[k] == "--labels":
            labels = a[k + 1].split(","); k += 2
        else:
            files.append(a[k]); k += 1
    ims = [Image.open(f).convert("RGB") for f in files]
    h = int(w * ims[0].size[1] / ims[0].size[0])
    rows = (len(ims) + cols - 1) // cols
    cv = Image.new("RGB", (cols * w + (cols - 1) * 4, rows * h + (rows - 1) * 4), (30, 30, 30))
    try:
        ft = ImageFont.truetype(r"C:\Windows\Fonts\NotoSansSC-VF.ttf", 18)
    except Exception:
        ft = ImageFont.load_default()
    d = ImageDraw.Draw(cv)
    for i, im in enumerate(ims):
        x, y = (i % cols) * (w + 4), (i // cols) * (h + 4)
        cv.paste(im.resize((w, h), Image.LANCZOS), (x, y))
        if labels and i < len(labels):
            d.rectangle((x, y + h - 26, x + 8 + 11 * len(labels[i]), y + h), fill=(0, 0, 0))
            d.text((x + 5, y + h - 25), labels[i], fill=(255, 255, 255), font=ft)
    cv.save(out, quality=88)


if __name__ == "__main__":
    main()
