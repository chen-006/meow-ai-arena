"""Local service state. Hardware position and the service sweep are separate:
a car can travel up to collect a down-going party.
"""

from .building import HEAVY_LOAD
from .cabin import CabinRegister
from .corridor import RideBudget
from .coverage import ParkingOrder
from .itinerary import Sweep
from .observations import CarObserver


class CarState:
    def __init__(self, index):
        self.index = index
        self.heading = 0
        self.withdrawn = False
        self.solo = False
        self.heavy = False
        self.panel = CabinRegister()
        self.observer = CarObserver()
        self.parking = ParkingOrder()
        self.ride_budget = RideBudget()

    def set_withdrawal(self, now, withdrawn):
        if withdrawn != self.withdrawn:
            self.withdrawn = withdrawn
            self.parking.release(now)

    def observe(self, now, view):
        completed = self.observer.sample(now, view)
        self.ride_budget.advance(now, view.count != 0)
        if not view.count:
            self.panel.reset()
        if view.load >= HEAVY_LOAD:
            self.heavy = True
        elif view.load <= HEAVY_LOAD - 40:
            self.heavy = False
        if view.count or completed:
            self.parking.release(now)
        return completed

    def cabinet_button(self, now, floor, card, view):
        boarded = self.observer.is_boarding(now, view)
        if floor == view.floor and view.state in ("OPEN", "OPENING"):
            # The current sill is already announced. Any matching occupant
            # will leave during this opening, including a passenger re-press.
            return False
        weight = view.load - self.observer.load if boarded else 0
        self.panel.touch(now, floor, weight, card)
        return boarded

    def sweep(self, view, route, discharge=False):
        use_confirmed = discharge or self.heavy or self.withdrawn
        floors = route.destinations(use_confirmed)
        heading = self.heading or view.moving
        return Sweep.build(view.floor, heading, floors)
