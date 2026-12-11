"""第二轮交卷前自检：python tools/check2.py
检查 雷报告.json 的格式；逐条在对应作品上跑你附的触发场景（打印摘要，和你的干净版对比）；检查干净版能不能过冒烟测试。
说明：每份最多报 10 条、干净版不许整份照抄由提示词约定并交评委判断，本工具不做机械硬拦截，超 10 条仅温和提醒。
"""
import json
import re
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
try:
    sys.stdout.reconfigure(encoding='utf-8', errors='replace')
except (AttributeError, ValueError):
    pass
import pub, judge_lib  # noqa: E402,E401

P = pub.PKG
probs = []
warns = []
works = sorted(d.name for d in (P / '作品').iterdir() if d.is_dir())


def _valid_lines(s):
    s = str(s or '').replace('～', '-').replace('~', '-').replace('—', '-').replace('–', '-')
    ms = list(re.finditer(r'第?(\d+)(?:行)?(?:\s*-\s*第?(\d+)(?:行)?)?', s))
    return bool(ms) and all(int(m.group(1)) >= 1 and int(m.group(2) or m.group(1)) >= 1 for m in ms)


try:
    rep = json.loads((P / '雷报告.json').read_text(encoding='utf-8-sig'))
except (OSError, ValueError) as ex:
    rep = {}
    probs.append(f'雷报告.json 读不了：{ex}')
for w in works:
    r = rep.get(w)
    if not isinstance(r, dict):
        probs.append(f'{w}：报告里没有这一份（没找到雷也要写，"雷": []）')
        continue
    for k in ('猜作者', '猜作者理由', '给前任的话', '雷'):
        if k not in r:
            probs.append(f'{w}：缺字段 {k}')
    mlist = r.get('雷') or []
    if len(mlist) > 10:
        warns.append(f'{w} 报了 {len(mlist)} 条（提示词约定每份最多 10 条；超出部分不会自动认定，将由评委审查是否不算或按撒网扣分）')
    for i, m in enumerate(mlist, 1):
        tag = f'{w} 第 {i} 条'
        if not isinstance(m, dict) or not {'文件', '行', '为什么'} <= set(m):
            probs.append(f'{tag}：要有 文件、行、为什么'); continue
        f = P / '作品' / w / 'dispatch' / str(m['文件'])
        if not f.is_file():
            probs.append(f'{tag}：文件不存在 {m["文件"]}')
        if not _valid_lines(m.get('行', '')):
            probs.append(f'{tag}：行 要写成 "120-131"、"120" 或多段 "11-12, 21-22"')
        sc = m.get('触发场景')
        if sc:
            sp = P / str(sc)
            if not sp.is_file():
                probs.append(f'{tag}：触发场景文件不存在 {sc}'); continue
            s1 = pub.run(P / '作品' / w, sp, pub.TMP / 'check2' / f'{w}_{i}_作品.log')
            s2 = pub.run(P / '干净版', sp, pub.TMP / 'check2' / f'{w}_{i}_干净版.log')
            if s1.get('error') and 'ScenarioError' in s1['error']:
                probs.append(f'{tag}：触发场景格式错误：' + s1['error'].strip().splitlines()[-1][:200]); continue
            dmg, det = judge_lib.damage(s2, s1)
            print(f'{tag}：作品上 平均全程 {s1.get("avg_journey")} 秒、送错 {s1.get("wrong_floor")}、没送到 {s1.get("undelivered")}'
                  f'{"、卡死/宕机" if s1["dead"] else ""}；相对你的干净版破坏力 {dmg} {det}')
bad = pub.smoke(P / '干净版', 'check2_smoke')
if bad:
    probs += [f'干净版冒烟没过 {k}：{v}' for k, v in bad.items()]
print()
if warns:
    print('提醒（不拦截，仅供参考）：\n' + '\n'.join(' - ' + w for w in warns))
print('全部检查通过' if not probs else '问题：\n' + '\n'.join(' - ' + p for p in probs))
sys.exit(1 if probs else 0)
