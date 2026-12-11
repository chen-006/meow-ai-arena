# -*- coding: utf-8 -*-
"""多因子派梯评分。

群控的核心不是"谁离得近就派谁"，而是把距离、方向、载重、已背任务、
等待时长、VIP 与分区亲和度放在同一把尺子上。这里输出的是可比较的
元组，数值越小越优先；同分时用距离和轿厢编号保证结果确定。
"""
from . import config, zones
from .models import UP, DOWN, NONE


class DispatchScorer:
    """纯函数式评分器：不持有状态，便于回放和对比。"""

    def score(self, plan, call, now, views, traffic, assigned_counts):
        """给一台轿厢派某个厅外任务打分；返回 None 表示不具备资格。"""
        view = views[plan.index]

        # 维护中的轿厢只负责把车上的人送完，不再接新任务。
        if plan.maintenance:
            return None

        # 老板层是权限楼层：没有 VIP 标记的厅外任务不参与派梯。
        if call.floor == config.BOSS_FLOOR and not call.vip:
            return None

        # 最近刚从这个任务上跳停过的轿厢，冷却期内不重复派。
        if call.declined_recently(plan.index, now):
            return None

        dist = abs(view.floor - call.floor)
        score = dist * config.W_DISTANCE

        # 载重越重，顺路捎人的边际收益越低。
        score += (view.load / float(config.CAPACITY_KG)) * config.W_LOAD

        # 已经背着的厅外任务越多，越不应该再加。
        score += assigned_counts.get(plan.index, 0) * config.W_ASSIGNED

        # 车上已经有老板时，尽量不要再给它塞普通任务。
        if plan.vip_targets:
            score += config.W_VIP_ONBOARD

        # 正在执行 VIP 专程接送时，其他任务一律靠后。
        if plan.priority_floor >= 0 and plan.priority_floor != call.floor:
            score += 42.0

        # 方向一致性：同向且在前方最省时间；反向要计入掉头代价。
        if view.state == 'MOVING':
            moving = UP if view.moving > 0 else DOWN
            delta = call.floor - view.floor
            same_way = (moving == UP and delta > 0) or (moving == DOWN and delta < 0)
            if same_way:
                score *= 0.88
            else:
                score += config.W_REVERSE + dist * 0.45
        elif view.state == 'IDLE':
            # 空闲轿厢响应最快，给小补贴。
            score *= 0.92

        # 任务的等待时长：越老越应该被接走（封顶，避免长期压住近单）。
        score -= min(call.age(now), config.AGE_CAP) * config.W_AGE

        # 早高峰大堂任务与 VIP 任务的运营权重。
        if traffic.peak_mode and call.floor == config.LOBBY and call.direction == UP:
            score -= config.W_PEAK_LOBBY + min(8.0, traffic.lobby_pressure() * 0.4)
        if call.vip:
            score -= config.W_VIP

        # 分区亲和：三台梯各守一段，减少长距离空驶。
        zone = zones.zone_of(call.floor)
        if zone == plan.index:
            score -= config.W_ZONE
        elif abs(zone - plan.index) >= 2:
            score += config.W_ZONE * 0.5

        # 满载梯仍可被派单（可能很快有人下），但明显不划算。
        if view.load >= config.SKIP_PICKUP_LOAD:
            score += 24.0

        # 已经是满员人数但载重不大时，仍按载重判断，不按人头。
        if view.count >= config.MAX_BOARDING_COUNT:
            score += 6.0

        # 元组最后两项保证确定性：同分看距离，再看轿厢编号。
        return (round(score, 6), dist, plan.index)


class AssignmentPolicy:
    """评分之外的少量硬规则，集中在这里方便运营复核。"""

    @staticmethod
    def can_take(plan, call, views):
        """兜底资格检查（评分器之外的最后一道闸）。"""
        if plan.maintenance:
            return False
        if call.floor == config.BOSS_FLOOR and not call.vip:
            return False
        # 位于顶层的轿厢不能继续向上；派单时仍允许，运动层会处理。
        return True
