# -*- coding: utf-8 -*-
"""运行遥测：只计数、只记录，不影响调度。物业后台按需读 Controller.diagnostics()。

  * counters / per_car：累计计数（停站、改派、门禁拒绝、直达次数……）；
  * journal：最近若干条行车决策的流水（出事以后回看用，环形缓冲，不会无限增长）。
"""
from collections import Counter, deque

JOURNAL_SIZE = 400


class Telemetry(object):

    def __init__(self, n_cars=3):
        self.counters = Counter()
        self.per_car = [Counter() for _ in range(n_cars)]
        self.journal = deque(maxlen=JOURNAL_SIZE)
        self.last_t = 0

    def bump(self, key, n=1, car=None):
        self.counters[key] += n
        if car is not None:
            self.per_car[car][key] += n

    def record(self, t, car, what, detail=None):
        """记一条决策流水。detail 只存可打印的简单值。"""
        if isinstance(detail, tuple):
            detail = ' '.join(str(x) for x in detail)
        self.journal.append((t, car, what, detail))

    def tick(self, t):
        self.last_t = t

    def recent(self, car=None, n=20):
        rows = [r for r in self.journal if car is None or r[1] == car]
        return rows[-n:]

    def snapshot(self):
        return dict(t=self.last_t, total=dict(self.counters), cars=[dict(c) for c in self.per_car],
                    journal=len(self.journal))
