#include "io.h"
#include "routes.h"
#include <map>
#include <set>
#include <queue>

namespace warehouse {

enum State { Idle, Pickup, Carry, ToCharger, Charging, Dead };
constexpr const char* names[] = {"IDLE","TO_PICKUP","DELIVERING","TO_CHARGER","CHARGING","DEAD"};
enum class Status { Pending, Assigned, Picked, Closed };

struct Order {
    int id, pickup, drop, priority, arrival;
    Status status = Status::Pending;
    int robot = -1;
};
struct Earlier {
    bool operator()(const Order* a, const Order* b) const {
        if (a->priority != b->priority) return a->priority > b->priority;
        if (a->arrival != b->arrival) return a->arrival < b->arrival;
        return a->id < b->id;
    }
};
struct Robot {
    int pos, battery;
    State state = Idle;
    int goal = -1, streak = 0, stopped = -1, steps = 0, waited = 0;
    Order* order = nullptr;
    Route path, delivery;
    Robot(int p, int b) : pos(p), battery(b) {}
};
struct Parameters {
    int full, rate, low, margin, period, radius;
};
struct Metrics {
    int delivered = 0, lost = 0, rejected = 0, cancelled = 0, open = 0;
    int longest = 0;
    long long latency = 0;
};

class Simulation {
    Grid& g;
    Input& in;
    Output out;
    Parameters cfg;
    Metrics totals;
    int t = 0, remaining = 0, nextEvent = -1;
    std::vector<Robot> bots;
    std::vector<int> occupied, reserved, diff, candidates, energy;
    std::map<int, Order> orders; // pointers stay valid for the entire run
    std::set<Order*, Earlier> pending, deferred;
    bool retry = false;
    Route pickupPath, bestPath, deliveryPath;

    int readCell() {
        int x = in.number(), y = in.number();
        return g.cell(x, y);
    }
    void makeIdle(Robot& r) {
        r.state = Idle;
        r.order = nullptr;
        r.goal = -1;
        r.streak = 0;
        if (r.battery >= cfg.low) retry = true;
    }
    void cancel(int id) {
        auto it = orders.find(id);
        if (it == orders.end()) {
            out.line(t, " CANCEL_FAIL ", id);
            return;
        }
        // Even a failed cancellation counts if the order was accepted.
        ++totals.cancelled;
        Order& o = it->second;
        if (o.status == Status::Pending) {
            pending.erase(&o);
            deferred.erase(&o);
        } else if (o.status == Status::Assigned) {
            makeIdle(bots[o.robot]);
        } else {
            out.line(t, " CANCEL_FAIL ", id);
            return;
        }
        o.status = Status::Closed;
        --totals.open;
        out.line(t, " CANCEL ", id);
    }
    void events() {
        const int old = g.version;
        while (nextEvent == t) {
            auto kind = in.word();
            if (kind == "ORDER") {
                int id = in.number(), pickup = readCell(), drop = readCell(), pr = in.number();
                if (pickup < 0 || drop < 0) {
                    ++totals.rejected;
                    out.line(t, " REJECT ", id);
                } else {
                    auto it = orders.emplace(id, Order{id,pickup,drop,pr,t}).first;
                    pending.insert(&it->second);
                    ++totals.open;
                }
            } else if (kind == "CANCEL") {
                cancel(in.number());
            } else {
                g.change(readCell(), kind == "BLOCK");
            }
            nextEvent = --remaining ? in.number() : -1;
        }
        if (g.version != old) retry = true;
    }
    void recover() {
        for (int i = 0; i < int(bots.size()); ++i) {
            Robot& r = bots[i];
            if (r.state == Dead && t-r.stopped >= 100 && !occupied[r.pos]) {
                occupied[r.pos] = 1;
                r.battery = cfg.full / 2;
                makeIdle(r);
                out.line(t, " RESCUE R", i);
            }
        }
        candidates.clear();
        for (int i = 0; i < int(bots.size()); ++i) {
            Robot& r = bots[i];
            if (r.state == Charging) {
                r.battery = std::min(cfg.full, r.battery + cfg.rate);
                if (r.battery*10 >= cfg.full*9) {
                    --reserved[r.pos];
                    makeIdle(r);
                    out.line(t, " CHARGED R", i);
                }
            }
            if (r.state == Idle && r.battery >= cfg.low) candidates.push_back(i);
        }
    }

    // After many failed orders, find the highest battery any eligible
    // robot can have on arrival at each pickup. This stays an upper bound
    // as candidates are removed during the rest of this dispatch phase.
    void buildEnergyBound() {
        energy.assign(g.size, -1);
        std::priority_queue<std::pair<int,int>> wave;
        for (int i : candidates) {
            auto& r = bots[i];
            energy[r.pos] = r.battery;
            wave.emplace(r.battery, r.pos); // even a blocked origin may exit
        }
        while (!wave.empty()) {
            auto [charge, p] = wave.top();
            wave.pop();
            if (charge < energy[p] || !charge) continue;
            for (int dir : g.dirs) {
                int q = p + dir;
                if (g.open(q) && charge-1 > energy[q]) {
                    energy[q] = charge-1;
                    wave.emplace(charge-1, q);
                }
            }
        }
    }

    int choose(Order& o, int& best) {
        if ((!g.open(o.drop) && o.pickup != o.drop) || cfg.margin > cfg.full) return -1;
        int minTrip = g.lower(o.pickup, o.drop) + cfg.margin;
        int bound = -1;
        if (!energy.empty()) {
            bound = energy[o.pickup];
        } else {
            for (int i : candidates) {
                const Robot& r = bots[i];
                if (!g.open(o.pickup) && r.pos != o.pickup) continue;
                bound = std::max(bound, r.battery - g.lower(r.pos, o.pickup));
            }
        }
        if (bound < minTrip) return -1;
        int reserve = cfg.margin + g.nearestDistance(o.drop);
        if (reserve > bound || g.nearestDistance(o.pickup) == inf) return -1;
        int b = g.solve(o.pickup, o.drop, bound - reserve, deliveryPath);
        if (b == inf) return -1;
        int cost = b + reserve;

        int who = -1;
        best = inf;
        for (int i : candidates) {
            Robot& r = bots[i];
            // The baseline updates on <=, so the larger ID wins ties.
            int limit = std::min(r.battery - cost, best - (i < who));
            if (g.lower(r.pos, o.pickup) > limit) continue;
            int d = g.solve(r.pos, o.pickup, limit, pickupPath);
            if (d != inf) {
                who = i;
                best = d;
                std::swap(pickupPath, bestPath);
            }
        }
        return who;
    }

    void dispatch() {
        if (candidates.empty() || !g.available) return;
        // Previously infeasible orders cannot become feasible by removing
        // idle robots. Retry on map changes or addition of eligible robots.
        if (retry) {
            if (pending.empty()) pending.swap(deferred);
            else pending.merge(deferred);
            retry = false;
        }
        energy.clear();
        int failed = 0;
        while (!pending.empty() && !candidates.empty()) {
            auto node = pending.extract(pending.begin());
            Order& o = *node.value();
            int distance = inf;
            int i = choose(o, distance);
            if (i == -1) {
                deferred.insert(std::move(node));
                if (++failed == 8 && pending.size() >= 8) buildEnergyBound();
                continue;
            }
            auto it = std::find(candidates.begin(), candidates.end(), i);
            *it = candidates.back();
            candidates.pop_back();
            Robot& r = bots[i];
            r.state = Pickup;
            r.order = &o;
            r.goal = o.pickup;
            r.streak = 0;
            std::swap(r.path, bestPath);
            std::swap(r.delivery, deliveryPath);
            o.status = Status::Assigned;
            o.robot = i;
            out.line(t, " ASSIGN ", o.id, " R", i, " ", distance);
        }
    }
    void seekCharge() {
        for (int i = 0; i < int(bots.size()); ++i) {
            Robot& r = bots[i];
            if (r.state != Idle || r.battery >= cfg.low) continue;
            int p = g.station(r.pos, r.battery - cfg.margin, reserved);
            if (p == -1) continue;
            ++reserved[p];
            r.state = ToCharger;
            r.goal = p;
            r.path.clear();
            r.streak = 0;
            out.line(t, " GO_CHARGE R", i, " ", g.x(p), " ", g.y(p));
        }
    }

    void arrive(Robot& r, int i) {
        r.streak = 0;
        if (r.state == Pickup) {
            r.order->status = Status::Picked;
            r.state = Carry;
            r.goal = r.order->drop;
            std::swap(r.path, r.delivery);
            out.line(t, " PICK ", r.order->id, " R", i);
        } else if (r.state == Carry) {
            r.order->status = Status::Closed;
            int lat = t - r.order->arrival;
            ++totals.delivered;
            --totals.open;
            totals.latency += lat;
            totals.longest = std::max(totals.longest, lat);
            out.line(t, " DELIVER ", r.order->id, " R", i, " ", lat);
            makeIdle(r);
        } else {
            r.state = Charging;
            out.line(t, " CHARGE R", i);
        }
    }
    void stop(Robot& r, int i) {
        out.line(t, " DEAD R", i);
        if (r.state == Pickup) {
            r.order->status = Status::Pending;
            pending.insert(r.order);
            out.line(t, " REQUEUE ", r.order->id);
        } else if (r.state == Carry) {
            r.order->status = Status::Closed;
            ++totals.lost;
            --totals.open;
            out.line(t, " LOST ", r.order->id);
        } else {
            --reserved[r.goal];
        }
        occupied[r.pos] = 0;
        r.state = Dead;
        r.stopped = t;
        r.order = nullptr;
        r.goal = -1;
    }
    void move(Robot& r, int i) {
        if (r.state != Pickup && r.state != Carry && r.state != ToCharger) return;
        if (r.pos == r.goal) return arrive(r,i);
        if (!r.battery) return stop(r,i);
        int next = g.open(r.goal) ? g.next(r.pos, r.goal, r.path) : -1;
        if (next == -1) {
            ++r.waited; // no route: leave the occupancy streak untouched
            return;
        }
        if (occupied[next]) {
            if (r.streak >= 4 && next != r.goal) {
                for (int delta : g.dirs) {
                    int p = r.pos + delta;
                    if (!g.open(p) || occupied[p]) continue;
                    next = p;
                    r.path.sidestep();
                    out.line(t, " SIDESTEP R", i);
                    break;
                }
            }
            if (occupied[next]) {
                ++r.waited;
                ++r.streak;
                return;
            }
        } else {
            r.path.advance();
        }
        occupied[r.pos] = 0;
        occupied[next] = 1;
        r.pos = next;
        --r.battery;
        ++r.steps;
        r.streak = 0;
        if (r.pos == r.goal) arrive(r,i);
    }

    void report() {
        int count[6] = {};
        std::fill(diff.begin(), diff.end(), 0);
        // Add one horizontal interval per row of each Manhattan diamond.
        for (const Robot& r : bots) {
            ++count[r.state];
            if (r.state == Dead) continue;
            int x = g.x(r.pos), y = g.y(r.pos), rad = cfg.radius;
            for (int j = std::max(1,y-rad); j <= std::min(g.h-2,y+rad); ++j) {
                int half = rad - std::abs(j-y);
                ++diff[j*g.w + std::max(1, x-half)];
                --diff[j*g.w + std::min(g.w-1, x+half+1)];
            }
        }
        int hot = -1, peak = -1, n = 0;
        for (int p = 0; p < g.size; ++p) {
            n += diff[p];
            if (n > peak && g.floor(p)) { hot = p; peak = n; }
        }
        out.line(t, " REPORT pending=", pending.size()+deferred.size(), " idle=", count[Idle],
                 " to_pickup=", count[Pickup], " delivering=", count[Carry],
                 " to_charger=", count[ToCharger], " charging=", count[Charging],
                 " dead=", count[Dead], " hot=", g.x(hot), ",", g.y(hot), ",", peak);
    }
    void finish() {
        auto& m = totals;
        out.line("SUMMARY delivered=", m.delivered, " lost=", m.lost, " rejected=", m.rejected,
                 " cancelled=", m.cancelled, " open=", m.open);
        long long avg = m.delivered ? (m.latency + m.delivered/2)/m.delivered : 0;
        out.line("LATENCY sum=", m.latency, " max=", m.longest, " avg=", avg);
        for (int i = 0; i < int(bots.size()); ++i) {
            auto& r = bots[i];
            out.line("ROBOT R", i, " ", g.x(r.pos), " ", g.y(r.pos), " ", r.battery,
                     " ", names[r.state], " ", r.steps, " ", r.waited);
        }
    }
public:
    Simulation(Grid& grid, Input& input) : g(grid), in(input), occupied(g.size),
        reserved(g.size,-1), diff(g.size) {
        for (int p : g.chargers) reserved[p] = 0;
        in.word();
        cfg = {in.number(),in.number(),in.number(),in.number(),in.number(),in.number()};
        in.word();
        int n = in.number();
        bots.reserve(n);
        for (int i = 0; i < n; ++i) {
            int p = readCell();
            bots.emplace_back(p, cfg.full);
            occupied[p] = 1;
        }
        in.word();
        remaining = in.number();
        if (remaining) nextEvent = in.number();
    }

    void run(int ticks) {
        for (t = 0; t < ticks; ++t) {
            events();
            recover();
            dispatch();
            seekCharge();
            for (int i = 0; i < int(bots.size()); ++i) move(bots[i],i);
            if ((t+1) % cfg.period == 0) report();
        }
        finish();
    }
};

} // namespace warehouse

int main() {
    warehouse::Input input;
    int w = input.number(), h = input.number(), ticks = input.number();
    std::vector<std::string> rows(h);
    for (auto& row : rows) row = input.word();
    warehouse::Grid grid(w, h, rows);
    warehouse::Simulation(grid,input).run(ticks);
}
