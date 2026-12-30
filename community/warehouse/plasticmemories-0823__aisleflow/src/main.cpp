#include "paths.hpp"
#include "stream.hpp"

#include <map>
#include <memory>
#include <set>
#include <string_view>

namespace {
constexpr int Pending = -1, Closed = -2, Dormant = -3;
struct Job {
    int id, priority, arrival;
    Cell pickup, drop;
    int assigned = Pending; // after PICK the order is no longer cancellable
    int revision = -1, reserve = Inf;
};

struct Earlier {
    bool operator()(const Job* a, const Job* b) const {
        if (a->priority != b->priority) return a->priority > b->priority;
        if (a->arrival != b->arrival) return a->arrival < b->arrival;
        return a->id < b->id;
    }
};

enum Mode { Idle, Picking, Delivering, Docking, Charging, Dead };
constexpr std::string_view modes[] = {"IDLE",       "TO_PICKUP", "DELIVERING",
                                      "TO_CHARGER", "CHARGING",  "DEAD"};

struct Robot {
    Cell p = -1, goal = -1;
    Mode mode = Idle;
    int energy = 0, delay = 0, rescue = -1;
    int moves = 0, waits = 0;
    Job* job = nullptr;
};
struct Plans {
    Route route, spare;
};

struct Simulation {
    Input& in;
    Floor grid;
    Log log;
    int duration, capacity, rate, threshold, margin, period, radius;
    int tick = 0, count = 0;
    std::vector<Robot> robots;
    std::vector<Plans> plans;
    int deadCount = 0, chargingCount = 0;
    bool checkDocks = false;
    std::map<int, Job> jobs;
    std::set<Job*, Earlier> pending;
    std::vector<Job*> fresh;
    std::vector<int> idle;
    bool rescan = true;
    int dormant = 0;
    int eventsLeft = 0, nextTime = -1;

    int delivered = 0, lost = 0, rejected = 0, cancelled = 0, open = 0, longest = 0;
    long long latency = 0;
    std::vector<int> heat;

    Simulation(Input& source, int w, int h, int t)
        : in(source), grid(w, h), duration(t), heat(w * h) {
        for (int y = 0; y < h; ++y) grid.row(y, in.row());
        in.keyword();
        capacity = in.number();
        rate = in.number();
        threshold = in.number();
        margin = in.number();
        period = in.number();
        radius = in.number();
        in.keyword();
        count = in.number();
        robots.resize(count);
        plans.resize(count);
        idle.reserve(count);
        for (Robot& r : robots) {
            int x = in.number(), y = in.number();
            r.p = grid.locate(x, y);
            r.energy = capacity;
            grid.occupied[r.p] = 1;
        }
        grid.prepare();
        in.keyword();
        eventsLeft = in.number();
        if (eventsLeft) nextTime = in.number();
    }

    void enqueue(Job* j) {
        j->assigned = Pending;
        pending.insert(j);
        fresh.push_back(j);
    }

    void release(Robot& r) {
        r.mode = Idle;
        r.goal = -1;
        r.delay = 0;
        r.job = nullptr;
        if (r.energy >= threshold)
            rescan = true;
        else
            checkDocks = true;
    }

    void cancel(int id) {
        auto it = jobs.find(id);
        if (it != jobs.end()) {
            // Even an unsuccessful attempt on an existing order is counted.
            ++cancelled;
            Job& j = it->second;
            if (j.assigned != Closed) {
                if (j.assigned == Dormant)
                    --dormant;
                else if (j.assigned == Pending)
                    pending.erase(&j);
                else
                    release(robots[j.assigned]);
                j.assigned = Closed;
                --open;
                log.line(tick, " CANCEL ", id);
                return;
            }
        }
        log.line(tick, " CANCEL_FAIL ", id);
    }

    void events() {
        while (eventsLeft && nextTime == tick) {
            char kind = in.keyword();
            if (kind == 'O') {
                int id = in.number(), x = in.number(), y = in.number();
                int dx = in.number(), dy = in.number(), priority = in.number();
                Cell a = grid.locate(x, y), b = grid.locate(dx, dy);
                if (a == -1 || b == -1) {
                    ++rejected;
                    log.line(tick, " REJECT ", id);
                } else {
                    auto it = jobs.emplace_hint(jobs.end(), id, Job{id, priority, tick, a, b});
                    // Permanently unreachable or underfunded routes stay
                    // countable and cancellable, without repeated searches.
                    if (grid.lowerReserve(a, b) + margin > capacity) {
                        it->second.assigned = Dormant;
                        ++dormant;
                    } else {
                        enqueue(&it->second);
                    }
                    ++open;
                }
            } else if (kind == 'C') {
                cancel(in.number());
            } else {
                int x = in.number(), y = in.number();
                if (grid.setOpen(grid.locate(x, y), kind == 'U')) rescan = checkDocks = true;
            }
            if (--eventsLeft) nextTime = in.number();
        }
    }

    void service() {
        // Rescue and charging are distinct phases, including log order.
        for (int i = 0; deadCount && i < count; ++i) {
            auto& r = robots[i];
            if (r.mode == Dead && tick >= r.rescue && !grid.occupied[r.p]) {
                --deadCount;
                grid.occupied[r.p] = 1;
                r.energy = capacity / 2;
                release(r);
                log.line(tick, " RESCUE R", i);
            }
        }
        for (int i = 0; chargingCount && i < count; ++i) {
            auto& r = robots[i];
            if (r.mode != Charging) continue;
            r.energy = std::min(capacity, r.energy + rate);
            if (r.energy * 10 >= capacity * 9) {
                --chargingCount;
                --grid.reserved[r.p];
                release(r);
                log.line(tick, " CHARGED R", i);
            }
        }
    }

    bool assign(Job& j) {
        if (j.assigned != Pending) return false;
        if (j.pickup != j.drop && !grid.open[j.drop]) return false;
        const int lower = grid.lowerReserve(j.pickup, j.drop) + margin;
        int best = Inf, who = -1;
        // Descending IDs implement the legacy <= tie rule.
        for (int k = int(idle.size()) - 1; k >= 0; --k) {
            const auto& r = robots[idle[k]];
            int need = j.revision == grid.version() ? j.reserve : lower;
            if (need > r.energy) continue;
            int limit = std::min(best - 1, r.energy - need);
            int a = grid.distance(r.p, j.pickup, limit);
            if (a == Inf) continue;
            if (j.revision != grid.version()) {
                int b = grid.distance(j.pickup, j.drop);
                int c = b == Inf ? Inf : grid.toCharge(j.drop);
                j.reserve = b + c + margin;
                j.revision = grid.version();
            }
            if (a + j.reserve <= r.energy) {
                best = a;
                who = k;
                if (best == 0) break;
            }
        }
        if (who < 0) return false;
        const int id = idle[who];
        idle.erase(idle.begin() + who);
        Robot& r = robots[id];
        r.mode = Picking;
        r.job = &j;
        r.goal = j.pickup;
        r.delay = 0;
        j.assigned = id;
        log.line(tick, " ASSIGN ", j.id, " R", id, " ", best);
        return true;
    }

    void dispatch() {
        if (grid.liveChargers && !pending.empty() && (rescan || !fresh.empty())) {
            idle.clear();
            for (int i = 0; i < count; ++i)
                if (robots[i].mode == Idle && robots[i].energy >= threshold) idle.push_back(i);
            // If there are no new eligible robots and no topology changes,
            // every survivor failed with a superset of the current candidates.
            if (rescan) {
                auto it = pending.begin();
                while (it != pending.end() && !idle.empty()) {
                    if (assign(**it))
                        it = pending.erase(it);
                    else
                        ++it;
                }
            } else if (!idle.empty()) {
                std::sort(fresh.begin(), fresh.end(), Earlier{});
                for (auto* j : fresh) {
                    if (assign(*j)) pending.erase(j);
                    if (idle.empty()) break;
                }
            }
        }
        fresh.clear();
        rescan = false;
    }

    void dock() {
        if (!checkDocks) return;
        checkDocks = false;
        if (!grid.liveChargers) return;
        for (int i = 0; i < count; ++i) {
            auto& r = robots[i];
            if (r.mode != Idle || r.energy >= threshold) continue;
            Cell c = grid.chooseCharger(r.p, r.energy - margin);
            if (c == -1) continue;
            ++grid.reserved[c];
            r.mode = Docking;
            r.goal = c;
            r.delay = 0;
            log.line(tick, " GO_CHARGE R", i, " ", int(grid.xs[c]), " ", int(grid.ys[c]));
        }
    }

    void stop(Robot& r, int i) {
        log.line(tick, " DEAD R", i);
        if (r.mode == Picking) {
            enqueue(r.job);
            log.line(tick, " REQUEUE ", r.job->id);
        } else if (r.mode == Delivering) {
            ++lost;
            --open;
            log.line(tick, " LOST ", r.job->id);
        } else {
            --grid.reserved[r.goal];
        }
        grid.occupied[r.p] = 0;
        ++deadCount;
        r.mode = Dead;
        r.rescue = tick + 100;
        r.job = nullptr;
        r.goal = -1;
    }

    void arrive(Robot& r, int i) {
        r.delay = 0;
        if (r.mode == Picking) {
            r.mode = Delivering;
            r.job->assigned = Closed;
            r.goal = r.job->drop;
            log.line(tick, " PICK ", r.job->id, " R", i);
        } else if (r.mode == Delivering) {
            ++delivered;
            --open;
            int dt = tick - r.job->arrival;
            latency += dt;
            longest = std::max(longest, dt);
            log.line(tick, " DELIVER ", r.job->id, " R", i, " ", dt);
            release(r);
        } else {
            ++chargingCount;
            r.mode = Charging;
            log.line(tick, " CHARGE R", i);
        }
    }

    void move() {
        for (int i = 0; i < count; ++i) {
            auto& r = robots[i];
            if (r.mode != Picking && r.mode != Delivering && r.mode != Docking) continue;
            if (r.p == r.goal) {
                arrive(r, i);
                continue;
            }
            if (!r.energy) {
                stop(r, i);
                continue;
            }
            if (!grid.open[r.goal]) {
                ++r.waits;
                continue;
            }

            auto& [route, spare] = plans[i];
            if (route.at != r.p && spare.at == r.p) std::swap(route, spare);
            Cell q = grid.next(route, r.p, r.goal);
            if (q == -1) {
                ++r.waits;
                continue;
            }
            if (grid.occupied[q]) {
                Cell alt = -1;
                if (r.delay >= 4 && q != r.goal) {
                    for (int d : grid.offsets) {
                        Cell v = r.p + d;
                        if (grid.open[v] && !grid.occupied[v]) {
                            alt = v;
                            break;
                        }
                    }
                }
                if (alt == -1) {
                    ++r.waits;
                    ++r.delay;
                    continue;
                }
                q = alt;
                std::swap(route, spare);
                log.line(tick, " SIDESTEP R", i);
            } else if (spare.at == q && spare.goal == r.goal) {
                // Keep both suffixes when congestion repeatedly sends us
                // one step away and back to the same blocked intersection.
                std::swap(route, spare);
            } else {
                route.remaining.pop_back();
                route.at = q;
            }
            grid.occupied[r.p] = 0;
            grid.occupied[q] = 1;
            r.p = q;
            --r.energy;
            ++r.moves;
            r.delay = 0;
            if (r.p == r.goal) arrive(r, i);
        }
    }

    void report() {
        int counts[6]{};
        // Each non-dead robot contributes one horizontal interval per row
        // of its Manhattan diamond, including temporarily blocked cells.
        for (const auto& r : robots) {
            ++counts[r.mode];
            if (r.mode == Dead) continue;
            int x = grid.xs[r.p], y = grid.ys[r.p];
            int low = std::max(y - radius, 1), high = std::min(y + radius, grid.h - 2);
            for (int row = low; row <= high; ++row) {
                int span = radius - std::abs(y - row), start = row * grid.w;
                ++heat[start + std::max(x - span, 1)];
                --heat[start + std::min(x + span + 1, grid.w - 1)];
            }
        }
        int best = -1, at = -1;
        for (int y = 1; y < grid.h - 1; ++y) {
            int n = 0;
            for (int p = y * grid.w + 1; p < (y + 1) * grid.w; ++p) {
                n += heat[p];
                heat[p] = 0;
                if (n > best && grid.tile[p] != '#') {
                    at = p;
                    best = n;
                }
            }
        }
        log.line(tick, " REPORT pending=", pending.size() + dormant, " idle=", counts[Idle],
                 " to_pickup=", counts[Picking], " delivering=", counts[Delivering],
                 " to_charger=", counts[Docking], " charging=", counts[Charging],
                 " dead=", counts[Dead], " hot=", int(grid.xs[at]), ",", int(grid.ys[at]), ",",
                 best);
    }

    void run() {
        for (; tick < duration; ++tick) {
            events();
            service();
            dispatch();
            dock();
            move();
            if ((tick + 1) % period == 0) report();
        }
        log.line("SUMMARY delivered=", delivered, " lost=", lost, " rejected=", rejected,
                 " cancelled=", cancelled, " open=", open);
        log.line("LATENCY sum=", latency, " max=", longest,
                 " avg=", delivered ? (latency + delivered / 2) / delivered : 0LL);
        for (int i = 0; i < count; ++i) {
            const auto& r = robots[i];
            log.line("ROBOT R", i, " ", int(grid.xs[r.p]), " ", int(grid.ys[r.p]), " ", r.energy,
                     " ", modes[r.mode], " ", r.moves, " ", r.waits);
        }
        log.flush();
    }
};
} // namespace

int main() {
    Input in;
    int w = in.number(), h = in.number(), t = in.number();
    // Keep the bounded wavefront scratch space off the call stack.
    if (w >= 3 && h >= 3) std::make_unique<Simulation>(in, w, h, t)->run();
}
