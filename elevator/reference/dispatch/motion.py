# -*- coding: utf-8 -*-
"""
运行决策：电梯到了一层要不要停、停着的时候往哪走、停下开门时亮哪个方向灯。

用的是经典的"集选控制"（collective selective）：
  * 顺着当前方向走，把路上同方向的呼叫都捎上；
  * 当前方向上没有目标了才掉头；
  * 停靠时亮的方向灯决定谁能上车（亮 ↑ 只有上行的人进来）。

两部梯年代（2017）的版本在 legacy.py。
"""

from .constants import UP, DOWN, NONE, LOBBY
from .hall_calls import opposite

OUT = 'OUT'      # 停止服务灯：开门让车里的人下，但外面的人不能进


def _clear_hall_calls(ctl, car, floor, indicator):
    """开门亮了方向灯，对应方向的厅外呼叫就算接到了（不管原来分给谁）。"""
    if indicator == OUT:
        return
    dirs = (UP, DOWN) if indicator == NONE else (indicator,)
    for d in dirs:
        call = ctl.book.remove(floor, d)
        ctl.vip.call_removed(call, car.index)


def choose_indicator(ctl, car, floor):
    """正常停靠（不在老板直达、不在报修）时亮哪个方向灯。"""
    book = ctl.book
    s = car.direction
    up_mine = book.is_mine(car.index, floor, UP)
    down_mine = book.is_mine(car.index, floor, DOWN)
    if s == UP:
        if up_mine or car.has_ahead(book, floor, UP):
            return UP
        if down_mine or car.has_ahead(book, floor, DOWN):
            return DOWN
        return NONE
    if s == DOWN:
        if down_mine or car.has_ahead(book, floor, DOWN):
            return DOWN
        if up_mine or car.has_ahead(book, floor, UP):
            return UP
        return NONE
    # 服务方向 NONE：本层的呼叫优先（上行优先），再看哪边有目标（上面优先）
    if up_mine:
        return UP
    if down_mine:
        return DOWN
    if car.has_ahead(book, floor, UP):
        return UP
    if car.has_ahead(book, floor, DOWN):
        return DOWN
    return NONE


def open_here(ctl, car, floor):
    """在 floor 停靠开门。返回 (报站楼层, 方向灯)，并更新调度账本。"""
    car.car_calls.discard(floor)

    # 老板直达：接驾
    if car.vip_phase == 'PICKUP' and floor == car.vip_floor:
        indicator = car.vip_dir
        car.direction = indicator
        car.vip_door_opened = True
        _clear_hall_calls(ctl, car, floor, indicator)
        return floor, indicator

    # 老板直达：送到
    if car.vip_phase == 'DELIVER' and floor == car.vip_dest:
        car.reset_vip()

    if car.maintenance:
        # 报修的电梯只放人下，不让人上
        if car.car_calls:
            car.direction = UP if car.has_ahead(ctl.book, floor, UP) else DOWN
        else:
            car.direction = NONE
        return floor, OUT

    if car.parking and floor == LOBBY:
        car.parking = False

    indicator = choose_indicator(ctl, car, floor)
    if indicator == NONE and ctl.modes.is_uppeak() and floor == LOBBY:
        indicator = UP          # 早高峰在大堂一律亮 ↑ 等人
    car.direction = indicator
    _clear_hall_calls(ctl, car, floor, indicator)
    return floor, indicator


def should_stop(ctl, car, floor, s):
    """正常运行（不在老板直达、不在报修）时，服务方向为 s 的电梯在 floor 要不要停下开门。"""
    book = ctl.book
    if floor in car.car_calls:
        return True
    if car.parking and floor == LOBBY:
        return True
    if car.is_full():
        return False           # 满载只停车内按的楼层
    if s == NONE:
        return book.is_mine(car.index, floor, UP) or book.is_mine(car.index, floor, DOWN)
    if book.is_mine(car.index, floor, s):
        return True
    if book.is_mine(car.index, floor, opposite(s)) and not car.has_ahead(book, floor, s):
        return True            # 走到头了，掉头接反方向的人
    return False


def _toward(car, floor, target):
    d = UP if target > floor else DOWN
    car.direction = d
    return d


def at_floor(ctl, car, floor, moving):
    """行驶中到达 floor：返回 ('CONTINUE',) / ('STOP', 报站, 方向灯) / ('HALT',)。"""
    book = ctl.book
    s = UP if moving > 0 else DOWN
    car.direction = s

    if car.vip_phase == 'PICKUP':
        if floor == car.vip_floor:
            return ('STOP',) + open_here(ctl, car, floor)
        return ('CONTINUE',) if car.has_ahead(book, floor, s) else ('HALT',)

    if car.vip_phase == 'DELIVER':
        if floor == car.vip_dest:
            return ('STOP',) + open_here(ctl, car, floor)
        return ('CONTINUE',) if car.has_ahead(book, floor, s) else ('HALT',)

    if car.maintenance:
        if floor in car.car_calls:
            return ('STOP',) + open_here(ctl, car, floor)
        if not car.car_calls and floor == LOBBY:
            car.direction = NONE
            return ('HALT',)
        return ('CONTINUE',) if car.has_ahead(book, floor, s) else ('HALT',)

    if should_stop(ctl, car, floor, s):
        return ('STOP',) + open_here(ctl, car, floor)
    if car.has_ahead(book, floor, s):
        return ('CONTINUE',)
    return ('HALT',)


def when_idle(ctl, car, floor):
    """停着、门关着：返回 ('UP',) / ('DOWN',) / ('OPEN', 报站, 方向灯) / ('WAIT',)。"""
    book = ctl.book

    if car.vip_phase == 'PICKUP':
        if floor == car.vip_floor:
            if car.vip_door_opened:
                ctl.vip.cancel_pickup(car)       # 门开过了老板没上：不接了
            else:
                return ('OPEN',) + open_here(ctl, car, floor)
        else:
            return (_toward(car, floor, car.vip_floor),)

    if car.vip_phase == 'DELIVER':
        if floor == car.vip_dest:
            return ('OPEN',) + open_here(ctl, car, floor)
        return (_toward(car, floor, car.vip_dest),)

    if car.maintenance:
        if floor in car.car_calls:
            return ('OPEN',) + open_here(ctl, car, floor)
        if not car.car_calls:
            if floor != LOBBY:
                car.direction = DOWN
                return (DOWN,)
            car.direction = NONE
            return ('WAIT',)
        # 车里还有人：按下面的通用规则走

    elif should_stop(ctl, car, floor, car.direction):
        return ('OPEN',) + open_here(ctl, car, floor)

    if not car.targets(book):
        if ctl.modes.is_uppeak() and not car.maintenance:
            if floor != LOBBY:
                car.parking = True
                car.direction = DOWN
                return (DOWN,)
            return ('OPEN',) + open_here(ctl, car, floor)
        car.direction = NONE
        return ('WAIT',)

    s = car.direction
    if s != NONE and car.has_ahead(book, floor, s):
        d = s
    elif s != NONE and car.has_ahead(book, floor, opposite(s)):
        d = opposite(s)
    else:
        d = UP if car.nearest_target(book, floor) > floor else DOWN
    car.direction = d
    return (d,)
