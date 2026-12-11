"""Office tower group controller. The simulator supplies one clock for all cars."""

from .allocation import AssignmentBoard
from .building import CAPACITY, DOWN, MAX_RIDER, PENTHOUSE
from .car import CarState
from .coverage import CoverageDirector
from .doors import DoorPolicy
from .indicators import render
from .landings import LandingDesk
from .motion import MotionDesk
from .traffic import DemandMonitor


class Controller:
    def on_start(self, views):
        self._step_time = -1
        self.cars = [CarState(view.index) for view in views]
        self.hall = LandingDesk()
        self.board = AssignmentBoard(len(views))
        self.coverage = CoverageDirector()
        self.traffic = DemandMonitor()
        self.doors = DoorPolicy(self.hall)
        self.motion = MotionDesk(
            self.hall, self.board, self.doors, self.coverage, self.traffic,
        )

    def on_hall_call(self, t, floor, direction, vip, views):
        signal = self.hall.press(t, floor, direction, vip, self._step_time == t)
        if signal is not None:
            self.traffic.station_edge(t, signal.landing)
            self.board.wake()

    def on_car_call(self, t, car, floor, vip, views):
        view = views[car]
        boarded = self.cars[car].cabinet_button(t, floor, vip, view)
        if boarded:
            self.traffic.boarding(t, view.floor, floor)
            if vip and view.floor == PENTHOUSE:
                self.hall.card_boarded(t, car)
        self.board.wake()

    def on_maintenance(self, t, car, on, views):
        self.cars[car].set_withdrawal(t, on)
        self.board.wake()

    def on_mode(self, t, mode, views):
        self.traffic.set_mode(mode)
        self.coverage.wake()
        self.board.wake()

    def on_tick(self, t, views):
        self._step_time = t
        self.traffic.advance(t)
        members = tuple(car.index for car in self.cars if not car.withdrawn)
        for car, view in zip(self.cars, views):
            car.solo = len(members) == 1 and not car.withdrawn
            completed = car.observe(t, view)
            if completed:
                self.traffic.lobby.door_completed(t, completed, view)
                self.hall.end_visit(car.index)
                self.board.wake()
        self.coverage.review(t, members, self.traffic)
        self.board.review(t, self.cars, views, self.hall, self.coverage.plan, self.traffic)

    def at_floor(self, t, car, view):
        return self.motion.command(t, self.cars[car], view)

    def when_idle(self, t, car, view):
        return self.motion.command(t, self.cars[car], view)

    def door_open(self, t, car, view):
        order = self.board.order_for(car, self.hall)
        command = self.doors.closing(t, self.cars[car], view, self.traffic, order)
        if view.floor == PENTHOUSE and view.indicator == DOWN and command == "CLOSE":
            if CAPACITY - view.load >= MAX_RIDER:
                self.hall.card_queue_empty(car)
        return command

    def display(self, t, car, view):
        order = self.board.order_for(car, self.hall)
        return render(self.cars[car], view, order)
