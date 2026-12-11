"""场景文件（事件序列）的读取与合法性检查。

格式：每行一个事件，`#` 之后是注释，空行忽略。时间 t 是整数秒（0～3600）。
    ARRIVE  t 乘客编号 出发层 目的层 体重kg [VIP]   乘客到达某层排队（VIP = 刷卡的老板）
    CARBTN  t 车 楼层                              车里有人按了某层按钮（车是 A/B/C；车里没人时这个事件无效）
    HALLBTN t 楼层 UP|DOWN                          有人在某层按了厅外按钮（不一定有人要坐）
    MAINT   t 车 ON|OFF                             某部电梯报修 / 修好
    MODE    t NORMAL|UPPEAK                         切换运行模式（UPPEAK = 早高峰）
同一秒的多个事件按文件里的先后顺序处理。
"""
from __future__ import annotations

from .engine import FLOORS, BOSS_FLOOR, CAR_NAMES

MAX_T = 3600
MAX_PASSENGERS = 400
MAX_EVENTS = 800


class ScenarioError(ValueError):
    pass


def parse(text):
    events = []
    ids = set()
    n_pass = 0
    for ln, raw in enumerate(text.splitlines(), 1):
        line = raw.split('#', 1)[0].strip()
        if not line:
            continue
        tok = line.split()
        kind = tok[0].upper()
        try:
            t = int(tok[1])
        except (IndexError, ValueError):
            raise ScenarioError(f'第 {ln} 行：缺少时间或时间不是整数')
        if not 0 <= t <= MAX_T:
            raise ScenarioError(f'第 {ln} 行：时间要在 0～{MAX_T}')

        def floor(s):
            try:
                f = int(s)
            except ValueError:
                raise ScenarioError(f'第 {ln} 行：楼层 {s!r} 不是整数')
            if not 1 <= f <= FLOORS:
                raise ScenarioError(f'第 {ln} 行：楼层要在 1～{FLOORS}')
            return f

        def car(s):
            s = s.upper()
            if s not in CAR_NAMES:
                raise ScenarioError(f'第 {ln} 行：电梯只能是 A/B/C')
            return CAR_NAMES.index(s)

        if kind == 'ARRIVE':
            if len(tok) not in (6, 7):
                raise ScenarioError(f'第 {ln} 行：ARRIVE t 编号 出发层 目的层 体重 [VIP]')
            pid = tok[2]
            if pid in ids or not pid.replace('_', '').replace('-', '').isalnum() or len(pid) > 16:
                raise ScenarioError(f'第 {ln} 行：乘客编号重复或不合法（字母数字下划线，≤16 字符）')
            ids.add(pid)
            src, dst = floor(tok[3]), floor(tok[4])
            if src == dst:
                raise ScenarioError(f'第 {ln} 行：出发层和目的层相同')
            w = int(tok[5])
            if not 40 <= w <= 120:
                raise ScenarioError(f'第 {ln} 行：体重要在 40～120')
            vip = len(tok) == 7
            if vip and tok[6].upper() != 'VIP':
                raise ScenarioError(f'第 {ln} 行：第 7 列只能是 VIP')
            if dst == BOSS_FLOOR and not vip:
                raise ScenarioError(f'第 {ln} 行：只有 VIP 能去 {BOSS_FLOOR} 楼（老板层）')
            events.append((t, 'ARRIVE', pid, src, dst, w, vip))
            n_pass += 1
        elif kind == 'CARBTN':
            if len(tok) != 4:
                raise ScenarioError(f'第 {ln} 行：CARBTN t 车 楼层')
            events.append((t, 'CARBTN', car(tok[2]), floor(tok[3])))
        elif kind == 'HALLBTN':
            if len(tok) != 4 or tok[3].upper() not in ('UP', 'DOWN'):
                raise ScenarioError(f'第 {ln} 行：HALLBTN t 楼层 UP|DOWN')
            f, d = floor(tok[2]), tok[3].upper()
            if (f == FLOORS and d == 'UP') or (f == 1 and d == 'DOWN'):
                raise ScenarioError(f'第 {ln} 行：顶层没有上行按钮、1 楼没有下行按钮')
            events.append((t, 'HALLBTN', f, d))
        elif kind == 'MAINT':
            if len(tok) != 4 or tok[3].upper() not in ('ON', 'OFF'):
                raise ScenarioError(f'第 {ln} 行：MAINT t 车 ON|OFF')
            events.append((t, 'MAINT', car(tok[2]), tok[3].upper() == 'ON'))
        elif kind == 'MODE':
            if len(tok) != 3 or tok[2].upper() not in ('NORMAL', 'UPPEAK'):
                raise ScenarioError(f'第 {ln} 行：MODE t NORMAL|UPPEAK')
            events.append((t, 'MODE', tok[2].upper()))
        else:
            raise ScenarioError(f'第 {ln} 行：不认识的事件 {tok[0]}')
    if n_pass > MAX_PASSENGERS:
        raise ScenarioError(f'乘客最多 {MAX_PASSENGERS} 人')
    if len(events) > MAX_EVENTS:
        raise ScenarioError(f'事件最多 {MAX_EVENTS} 个')
    return events


def load(path):
    with open(path, encoding='utf-8-sig') as f:
        return parse(f.read())
