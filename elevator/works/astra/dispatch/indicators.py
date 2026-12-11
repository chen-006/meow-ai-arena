"""Landing-facing status display, with precedence for service withdrawal."""

from .building import DOWN, OUT, UP
from .itinerary import DRAIN


ARROWS = {UP: "↑", DOWN: "↓", OUT: "·"}
STATES = {"OPENING": "开门", "OPEN": "候梯", "CLOSING": "关门"}


def _activity(car, view, order):
    if car.withdrawn:
        return "报修送客" if view.count else "暂停服务"
    route = car.panel.route()
    if route.express:
        return "直达 %02d" % route.next_card_stop(view.floor)
    if car.heavy:
        return "满载送客"
    if order:
        if order.staging:
            return "大堂回补"
        if order.priority:
            label = "专程接客"
        elif order.approach == DRAIN:
            label = "送完接客"
        else:
            label = "接客"
        return "%s %02d" % (label, order.landing.floor)
    if view.count:
        return "送客"
    if car.parking.target is not None:
        return "回候梯层"
    return "待命"


def render(car, view, order):
    if view.state in STATES:
        motion = ARROWS.get(view.indicator, "·") + STATES[view.state]
    elif view.moving:
        motion = "↑运行" if view.moving > 0 else "↓运行"
    else:
        motion = "停靠"
    service = _activity(car, view, order)
    return "%s %02d %s %s" % (view.name, view.floor, motion, service)
