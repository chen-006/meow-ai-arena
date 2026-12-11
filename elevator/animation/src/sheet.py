"""把静帧拼成联系表：python -X utf8 sheet.py 输出.jpg 图1 图2 ... [--cols 4 --w 480]"""
import sys
from PIL import Image
args = sys.argv[1:]; cols = 4; w = 480
if '--cols' in args: i = args.index('--cols'); cols = int(args[i + 1]); del args[i:i + 2]
if '--w' in args: i = args.index('--w'); w = int(args[i + 1]); del args[i:i + 2]
out, files = args[0], args[1:]
h = w * 9 // 16; rows = (len(files) + cols - 1) // cols
S = Image.new('RGB', (cols * w + (cols + 1) * 6, rows * h + (rows + 1) * 6), '#0b1220')
for i, f in enumerate(files):
    im = Image.open(f).convert('RGB').resize((w, h), Image.LANCZOS)
    S.paste(im, (6 + (i % cols) * (w + 6), 6 + (i // cols) * (h + 6)))
S.save(out, quality=88)
