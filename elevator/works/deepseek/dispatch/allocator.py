# -*- coding: utf-8 -*-
"""厅外呼叫登记与派梯。

设计要点：
- records 保存所有仍在等待的厅外任务，key 是 (楼层, 方向)；
- pending 只保存"尚未派给任何轿厢"的任务，派梯时从 pending 里取；
- 任务一旦派给某台轿厢就离开 pending，直到被服务、被跳停释放，
  或轿厢进入维护需要交回；
- 服务完成时按方向灯语义消费任务，和模拟器的熄灯规则保持一致。
"""
from . import config
from .models import HallCall, UP, DOWN, NONE
from .safety import FloorAccessPolicy


class HallCallRegistry:
    """厅外任务的唯一事实来源。"""

    def __init__(self):
        self.plans = []
        self.policy = FloorAccessPolicy()
        self.records = {}       # (floor, direction) -> HallCall
        self.pending = []       # 未派梯的任务（可能暂时不满足派梯条件）
        self.last_reject = ''

    def bind(self, plans):
        self.plans = plans

    # ------------------------------------------------------------------
    # 登记
    # ------------------------------------------------------------------
    def register(self, t, floor, direction, vip, traffic):
        """登记一次厅外按下；返回任务对象，被拒绝时返回 None。"""
        if direction not in (UP, DOWN):
            return None
        if floor < config.LOBBY or floor > config.BOSS_FLOOR:
            return None
        if not self.policy.geometry_allowed(floor, direction):
            return None

        key = (floor, direction)
        rec = self.records.get(key)
        if rec is not None:
            rec.last_t = t
            rec.presses += 1
            rec.vip = vip
            # 如果它已经在待派队列里，不重复入队；如果被释放过，重新入队。
            if rec.car < 0:
                self._enqueue(rec)
            return rec

        # 老板层没有 VIP 授权视为误按：既不生成任务，也不惊动任何轿厢。
        if floor == config.BOSS_FLOOR and not vip:
            self.last_reject = 'unauthorized_boss_floor'
            return None

        rec = HallCall(floor=floor, direction=direction, first_t=t, last_t=t,
                       vip=bool(vip), presses=1)
        self.records[key] = rec
        self._enqueue(rec)
        return rec

    def _enqueue(self, rec):
        if rec.car >= 0:
            return
        if rec.queued:
            return
        rec.queued = True
        self.pending.append(rec)

    # ------------------------------------------------------------------
    # 派梯
    # ------------------------------------------------------------------
    def assign_round(self, t, views, traffic, scorer):
        """尝试给所有待派任务找一台轿厢。"""
        if not self.pending:
            return 0
        counts = self.assigned_counts()
        keep = []
        assigned = 0
        for rec in self.pending:
            if rec.car >= 0:
                rec.queued = False
                continue
            if not self._eligible(rec, t, traffic):
                keep.append(rec)
                continue
            best = None
            best_key = None
            for plan in self.plans:
                key = scorer.score(plan, rec, t, views, traffic, counts)
                if key is None:
                    continue
                if best_key is None or key < best_key:
                    best_key = key
                    best = plan
            if best is None:
                keep.append(rec)
                continue
            rec.car = best.index
            rec.queued = False
            rec.claim_t = t
            counts[best.index] = counts.get(best.index, 0) + 1
            # VIP 厅外任务进入专程接送模式：先去接人，途中不捡普通任务。
            if rec.vip and best.priority_floor < 0:
                best.priority_floor = rec.floor
            assigned += 1
        self.pending = [r for r in keep if r.car < 0 and r.queued]
        return assigned

    def _eligible(self, rec, now, traffic):
        """早高峰疏运窗口内，非大堂任务先让路给大堂。

        注意：只应该在窗口内让路，窗口结束后楼上任务必须恢复正常派梯，
        否则楼上的乘客会被长期饿住。
        """
        if rec.vip or rec.floor == config.LOBBY:
            return True
        return not traffic.peak_mode

    # ------------------------------------------------------------------
    # 释放与消费
    # ------------------------------------------------------------------
    def decline(self, rec, car, t):
        """轿厢主动跳过任务：记一个短期冷却，再交回待派队列。"""
        if rec is None:
            return
        rec.note_decline(car, t)
        self.release_call(rec, t)

    def release_call(self, rec, t):
        """把一个任务交回待派队列（例如满载跳停、轿厢维护）。"""
        if rec is None:
            return
        old = rec.car
        rec.car = -1
        rec.claim_t = -1
        if old >= 0 and 0 <= old < len(self.plans):
            plan = self.plans[old]
            if plan.priority_floor == rec.floor:
                plan.priority_floor = -1
        self._enqueue(rec)

    def release_car(self, car, t):
        """轿厢退出服务时，把它背着的任务全部交回待派队列。"""
        for rec in list(self.records.values()):
            if rec.car != car:
                continue
            rec.car = -1
            rec.claim_t = -1
            self._enqueue(rec)
        if 0 <= car < len(self.plans):
            self.plans[car].priority_floor = -1

    def drop(self, rec, t):
        """权限巡检判定任务无效：移出任务表，并解除已派轿厢的承诺。"""
        if rec is None:
            return
        if self.records.get(rec.key) is rec:
            self.records.pop(rec.key, None)
        if 0 <= rec.car < len(self.plans):
            plan = self.plans[rec.car]
            if plan.priority_floor == rec.floor:
                plan.priority_floor = -1
        rec.car = -1
        rec.queued = False
        if self.pending:
            self.pending = [r for r in self.pending if r is not rec]

    def consume(self, floor, indicator, t):
        """一次开门会按方向灯语义熄灭厅外灯，任务同步出队。"""
        keys = []
        if indicator in (UP, NONE):
            keys.append((floor, UP))
        if indicator in (DOWN, NONE):
            keys.append((floor, DOWN))
        for key in keys:
            rec = self.records.pop(key, None)
            if rec is None:
                continue
            # 谁开门都算服务完成；如果这个任务原本要求某台轿厢专程去接，
            # 要同步解除那台轿厢的专程状态，避免它事后再空跑一趟老板层。
            if 0 <= rec.car < len(self.plans):
                plan = self.plans[rec.car]
                if plan.priority_floor == rec.floor:
                    plan.priority_floor = -1
            rec.car = -1
            rec.queued = False
            if self.pending:
                self.pending = [r for r in self.pending if r is not rec]

    # ------------------------------------------------------------------
    # 查询
    # ------------------------------------------------------------------
    def active(self, floor, direction):
        rec = self.records.get((floor, direction))
        if rec is None:
            return None
        if floor == config.BOSS_FLOOR and not rec.vip:
            return None
        return rec

    def assigned_to(self, car):
        """返回该轿厢当前背着的所有厅外任务。"""
        return [r for r in self.records.values() if r.car == car]

    def assigned_counts(self):
        counts = {}
        for rec in self.records.values():
            if rec.car >= 0:
                counts[rec.car] = counts.get(rec.car, 0) + 1
        return counts

    def directions_at(self, floor):
        """该层当前所有有效方向（用于开门方向灯）。"""
        out = []
        for d in (UP, DOWN):
            rec = self.records.get((floor, d))
            if rec is not None and not (floor == config.BOSS_FLOOR and not rec.vip):
                out.append(d)
        return out

    def waiting_count(self):
        return len(self.records)
