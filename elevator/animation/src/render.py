"""出片：python -X utf8 render.py <雷名> [--stills 0,2.5,5] [--fps 60]
page.html?m=<雷名> 用 drawFrame(v) 逐帧画（v=视频秒），Playwright 截图 → ffmpeg x264 crf16，写到 ../out/。
浏览器默认用 Playwright 自带的 Chromium（先 playwright install chromium）；想用本机 Chrome 就设环境变量 CHROME=<chrome 路径>。
ffmpeg 默认从 PATH 找，也可以设环境变量 FFMPEG=<ffmpeg 路径>。"""
import argparse, json, os, subprocess, sys, time
from pathlib import Path
from playwright.sync_api import sync_playwright

HERE = Path(__file__).resolve().parent
OUT = HERE.parent / 'out'
FFMPEG = os.environ.get('FFMPEG', 'ffmpeg')
CHROME = os.environ.get('CHROME') or None
NAMES = {'step1': '阶跃雷1_满载锁报修', 'minimax3': 'MiniMax雷3_满载接老板', 'deepseek5': 'DeepSeek雷5_早高峰封楼上',
         'neon4': 'Neon雷4_90秒永封', 'neon3': 'Neon雷3_报修照揽客', 'astra1': 'Astra雷1_值班漏车号', 'doubao': '豆包_开局8秒宕机',
         'ds_boss11': '冷开场_DeepSeek载着老板掉头', 'opus_morning': 'Opus干净版_大堂抛人老板秒开', 'kimi_idle': 'Kimi_空梯社恐15到16横跳',
         'step_boss': '阶跃_三梯抢老板', 'step_lamp': '阶跃_接老板绑走9人', 'astra_rescue': 'Astra_送完接客19画大饼', 'ds_reverse': 'DeepSeek_亮下行灯往上开',
         'opus2': 'Opus雷2_报修忘松锁', 'minimax3_stall': 'MiniMax雷3_满载接老板_停摆版'}

ap = argparse.ArgumentParser()
ap.add_argument('mines', nargs='+'); ap.add_argument('--stills'); ap.add_argument('--fps', type=int, default=60)
ap.add_argument('--dir', default=str(HERE.parent / 'work' / 'stills'))
a = ap.parse_args()

with sync_playwright() as pw:
    br = pw.chromium.launch(executable_path=CHROME, headless=True, args=['--allow-file-access-from-files'])
    for m in a.mines:
        pg = br.new_page(viewport={'width': 1920, 'height': 1080})
        errs = []; pg.on('pageerror', lambda e: errs.append(str(e))); pg.on('console', lambda msg: msg.type == 'error' and errs.append(msg.text))
        pg.goto((HERE / 'page.html').as_uri() + f'?m={m}'); pg.evaluate('window.ready')
        if errs: print(m, '页面报错:', errs); sys.exit(1)
        dur = pg.evaluate('SC.dur')
        if a.stills:
            os.makedirs(a.dir, exist_ok=True)
            vs = [float(x) for x in a.stills.split(',')] if a.stills != 'auto' else [round(dur * i / 7, 2) for i in range(8)]
            for v in vs:
                pg.evaluate(f'drawFrame({v})'); pg.screenshot(path=os.path.join(a.dir, f'{m}_v{v:05.2f}.png'))
            print(m, 'stills ok', errs)
        else:
            OUT.mkdir(exist_ok=True); out = str(OUT / f'{NAMES[m]}.mp4'); n = int(round(dur * a.fps)); t0 = time.time()
            ff = subprocess.Popen([FFMPEG, '-y', '-loglevel', 'error', '-f', 'image2pipe', '-framerate', str(a.fps), '-i', '-',
                                   '-c:v', 'libx264', '-preset', 'slow', '-crf', '16', '-pix_fmt', 'yuv420p', '-movflags', '+faststart', out],
                                  stdin=subprocess.PIPE)
            for i in range(n):
                pg.evaluate(f'drawFrame({i / a.fps})')
                ff.stdin.write(pg.screenshot(type='png'))
            ff.stdin.close(); ff.wait()
            print(m, 'video ok', out, n, 'frames', round(time.time() - t0, 1), 's', errs)
        pg.close()
    br.close()
