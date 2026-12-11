# -*- coding: utf-8 -*-
"""客流画像与时段判断。

物业只告诉我们"NORMAL / UPPEAK"两个模式，但真实一天里早高峰、午饭、
下班、加班的形态差别很大。这里用最近几分钟的按钮与到达统计做一个轻量
画像，给派梯和待机策略提供参考；所有状态都来自场景事件，不读系统时间。
"""
from . import config


MORNING = 'MORNING'
LUNCH = 'LUNCH'
EVENING = 'EVENING'
FLAT = 'FLAT'


class TrafficProfiler:
    """滑动窗口客流估计器。

    只做计数和简单比值，不引入随机性或模型权重。窗口内的事件按类型
    分别累计，并保留最近若干个分桶用于观察趋势。
    """

    def __init__(self):
        self.mode = 'NORMAL'
        self.mode_since = 0
        self.peak_started = -1
        self.mode_switches = 0
        # 到达/按钮事件的累计计数
        self.arrivals = 0
        self.vip_arrivals = 0
        self.hall_up = 0
        self.hall_down = 0
        self.car_calls = 0
        self.lobby_up = 0
        self.floor_down = 0
        self.bucket = [0, 0, 0, 0]      # 大堂上行/楼上下行/普通上行/普通下行
        self.bucket_tick = 0
        self.last_phase = FLAT

    # ------------------------------------------------------------------
    # 事件入口
    # ------------------------------------------------------------------
    def on_mode(self, t, mode):
        if mode == self.mode:
            return
        self.mode = mode
        self.mode_since = t
        self.mode_switches += 1
        if mode == 'UPPEAK':
            # 每次进入早高峰都重新开一个疏运窗口。
            self.peak_started = t

    def note_arrival(self, t, src, dst, vip):
        self.arrivals += 1
        if vip:
            self.vip_arrivals += 1
        if src == config.LOBBY and dst > src:
            self.lobby_up += 1
        elif dst < src and src > config.LOBBY:
            self.floor_down += 1

    def note_hall(self, t, floor, direction):
        if direction == 'UP':
            self.hall_up += 1
            if floor == config.LOBBY:
                self.bucket[0] += 1
            else:
                self.bucket[2] += 1
        elif direction == 'DOWN':
            self.hall_down += 1
            if floor > config.LOBBY:
                self.bucket[1] += 1
            else:
                self.bucket[3] += 1

    def note_car_call(self, t, floor, vip):
        self.car_calls += 1

    # ------------------------------------------------------------------
    # 模式判断
    # ------------------------------------------------------------------
    @property
    def peak_mode(self):
        return self.mode == 'UPPEAK'

    def pullback_active(self, now):
        """早高峰开始后的初始疏运窗口。

        窗口内优先把运力投向大堂；窗口结束后楼上任务恢复正常派梯，
        否则楼上的乘客会被饿住。
        """
        if self.mode != 'UPPEAK':
            return False
        if self.peak_started < 0:
            return False
        return 0 <= now - self.peak_started < config.PEAK_PULLBACK_SECONDS

    def phase(self, now):
        """根据窗口内的呼叫方向粗略判断客流形态。

        - 大堂上行占绝对多数：早高峰；
        - 楼上下行明显偏多：午饭/下班；
        - 两边都比较多：平峰。
        """
        up = self.hall_up
        down = self.hall_down
        total = up + down
        if total < 6:
            return FLAT
        if up >= down * 2 and self.lobby_up > 0:
            return MORNING
        if down >= up * 2 and self.floor_down > 0:
            return LUNCH if now < 1800 else EVENING
        return FLAT

    def phase_label(self, now):
        p = self.phase(now)
        return {
            MORNING: '早高峰',
            LUNCH: '午间',
            EVENING: '晚高峰',
            FLAT: '平峰',
        }.get(p, '平峰')

    # ------------------------------------------------------------------
    # 周期采样
    # ------------------------------------------------------------------
    def tick(self, t):
        """每 tick 调用；每 TRAFFIC_BUCKET 秒滚动一次分桶。"""
        if t - self.bucket_tick >= config.TRAFFIC_BUCKET:
            self.bucket_tick = t
            # 分桶只用于屏显上的趋势箭头，保留最近四个桶的占比。
            for i in range(3):
                self.bucket[i] = (self.bucket[i] * 3 + self.bucket[i + 1]) // 4
            self.bucket[3] = max(0, self.bucket[3] - 1)
        self.last_phase = self.phase(t)

    def lobby_pressure(self):
        """大堂上行的拥挤程度估计（无量纲，用于评分补贴）。"""
        return self.bucket[0] + self.hall_up // 3

    def summary(self):
        return {
            'arrivals': self.arrivals,
            'vips': self.vip_arrivals,
            'hall_up': self.hall_up,
            'hall_down': self.hall_down,
            'mode': self.mode,
        }
