// TwinShift - independent replicas of the same team controller.
// All positions are in the common attacking frame. Every decision uses only
// the current protocol observation, so there is no message or clock skew.
#include "soccer.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

namespace twin {
using std::clamp;
using std::max;
using std::min;
constexpr int N = 36;
constexpr double PI = 3.141592653589793;
struct V {
    double x = 0, y = 0;
    V operator+(V b) const { return {x + b.x, y + b.y}; }
    V operator-(V b) const { return {x - b.x, y - b.y}; }
    V operator*(double k) const { return {x * k, y * k}; }
    double norm2() const { return x * x + y * y; }
    double norm() const { return std::sqrt(norm2()); }
    V unit() const { return (*this) * (1. / max(1e-12, norm())); }
    double dot(V b) const { return x * b.x + y * b.y; }
};
V dir(double a) {
    return {std::cos(a), std::sin(a)};
}
V roundv(V v) {
    return {std::round(v.x), std::round(v.y)};
}
V kick(V v) {
    long long x = std::lround(v.x), y = std::lround(v.y);
    soccer::clamp_len(x, y, 800);
    return {double(x), double(y)};
}
V acc(V v) {
    if (v.norm2() < .05) {
        return {};
    }
    V a = roundv(v.unit() * 40.3);
    if (a.norm2() >= 1681) {
        a = roundv(v.unit() * 40.0);
    }
    return a;
}
V adj(V v) {
    return v.norm2() > 1600 ? acc(v) : roundv(v);
}
constexpr V own{0, 4000}, net{12000, 4000};
constexpr double INF = 1e7;
double coastFactor[N + 1], thrustRadius[N + 1];
std::vector<V> fullKicks, controlKicks;
// With drag 0.9, accumulated displacement from v is H(n) v,
// H(n) = 1 + 0.9 H(n-1). Bounded accelerations sweep a disk of radius
// approximately 40 sum H(k), with a small allowance for rounding.
void init() {
    for (int i = 1; i <= N; ++i) {
        coastFactor[i] = .9 * coastFactor[i - 1] + 1;
        thrustRadius[i] = thrustRadius[i - 1] + 39.9 * coastFactor[i];
    }
    fullKicks.reserve(400);
    controlKicks.reserve(960);
    for (int a = 0; a < 400; ++a) {
        V d = dir(2 * PI * a / 400);
        fullKicks.push_back(kick(d * 800));
        if (a % 5 == 0) {
            for (int s = 80; s <= 700; s += 55) {
                controlKicks.push_back(kick(d * s));
            }
        }
    }
}
struct Player {
    V p, v;
    int cd;
    V coast[N + 1];
};
// Projection up to 36 ticks. The search evaluates thousands of candidate
// kicks, so this bounded array uses an exact specialization of the v1
// wall equations. We leave player contacts to the intercept estimator.
struct Path {
    V contact[N + 1], q[N + 1], v[N + 1];
    int end = 0, goal = 0;
    void make(V b, V w) {
        contact[0] = q[0] = b;
        v[0] = w;
        goal = 0;
        end = N;
        // Integer wall integrator is also used in the kick candidate loop.
        long long x = b.x, y = b.y, u = w.x, s = w.y;
        for (int k = 1; k <= N; k++) {
            x += u;
            y += s;
            contact[k] = {double(x), double(y)};
            if (y >= 3000 && y <= 5000 && (x < 0 || x > 12000)) {
                end = k;
                goal = x < 0 ? -1 : 1;
                q[k] = contact[k];
                v[k] = {};
                break;
            }
            bounce(x, y, u, s);
            u = u * 97 / 100;
            s = s * 97 / 100;
            q[k] = {double(x), double(y)};
            v[k] = {double(u), double(s)};
        }
    }
    static void bounce(long long& x, long long& y, long long& u, long long& s) {
        if (y < 3000 || y > 5000) {
            if (x < 150) {
                x = 150;
                if (u < 0) {
                    u -= 9 * u / 5;
                }
            }
            if (x > 11850) {
                x = 11850;
                if (u > 0) {
                    u -= 9 * u / 5;
                }
            }
        }
        if (y < 150) {
            y = 150;
            if (s < 0) {
                s -= 9 * s / 5;
            }
        }
        if (y > 7850) {
            y = 7850;
            if (s > 0) {
                s -= 9 * s / 5;
            }
        }
        if (x < 1100 || x > 10900) {
            const int a = x < 6000 ? 1 : -1, b = y < 4000 ? 1 : -1;
            long long pen = 1212 - (a > 0 ? x : 12000 - x) - (b > 0 ? y : 8000 - y);
            if (pen > 0) {
                x += a * ((pen + 1) / 2);
                y += b * ((pen + 1) / 2);
                long long dot = a * u + b * s;
                if (dot < 0) {
                    u -= 9 * dot * a / 10;
                    s -= 9 * dot * b / 10;
                }
            }
        }
    }
};
struct Arrival {
    int t = N + 1;
    double gap = -INF;
    V q;
};
struct Plan {
    double val = -INF;
    V w;
    int receiver = -1, intercept = 0;
};
struct Team {
    Player p[4];
    V ball, speed;
    int time, left, us, them;
    bool can[4];
    int attacker = 0, keeper = 1;
    V moves[2], kicks[2];
    Arrival arrive[4];
    Path flight;
    void prepare() {
        for (int i = 0; i < 4; i++) {
            auto& z = p[i];
            can[i] = z.cd == 0 && (z.p - ball).norm2() <= 250000;
            for (int k = 0; k <= N; k++) {
                V r = z.p + z.v * coastFactor[k];
                z.coast[k] = {clamp(r.x, 300., 11700.), clamp(r.y, 300., 7700.)};
            }
        }
    }
    static double edge(V q) { return max(max(300 - q.x, q.x - 11700), max(300 - q.y, q.y - 7700)); }
    double distance(int i, V q, int k) const { return (q - p[i].coast[k]).norm(); }
    Arrival chase(int i, int cd) const {
        Arrival a;
        for (int k = 0; k <= flight.end; k++) {
            bool bodyOnly = cd > k || (flight.goal && k == flight.end);
            V q = bodyOnly ? flight.contact[k] : flight.q[k];
            double radius = bodyOnly ? 449. : 499.;
            double slack = thrustRadius[k] + radius - distance(i, q, k);
            if (edge(q) > radius) {
                continue;
            }
            if (slack >= 0 && (k >= cd || flight.goal == -1)) {
                return {k, slack, q};
            }
            if (slack > a.gap) {
                a = {k, slack, q};
            }
        }
        return a;
    }
    V steer(int i, V q, int k, double behind = 0.) const {
        const Player& z = p[i];
        k = clamp(k, 1, N);
        V ideal = q - z.coast[k];
        if (behind > 0) {
            V sweet = ideal - (net - q).unit() * behind;
            double d = ideal.norm(), r = thrustRadius[k];
            if (sweet.norm() < r) {
                return adj(sweet * (40. / r));
            }
            // Project an approach onto the intersection of the reach circle
            // with the ball's touch circle. Preserve an exact contact lane.
            if (d > 1 && d < r + 462 && d + r > 462) {
                double c = (d * d + r * r - 462. * 462) / (2 * r * d);
                V e = ideal * (1. / d), a = sweet.unit();
                if (e.dot(a) < c) {
                    V tangent{-e.y, e.x};
                    double arc = std::sqrt(max(0., 1 - c * c));
                    return acc(e * c + tangent * (tangent.dot(a) > 0 ? arc : -arc));
                }
                return acc(a);
            }
        }
        if (k <= 2 && ideal.norm() < thrustRadius[k]) {
            return adj(ideal * (40. / thrustRadius[k]));
        }
        return acc(ideal);
    }
    V brake(int i, V target) const {
        V d = target - p[i].p;
        double r = d.norm();
        double speed = min(354., min(r * .32, std::sqrt(r * 65)));
        return adj((d.unit() * speed - p[i].v) * .82);
    }
    void roles() {
        double cost[2];
        for (int i = 0; i < 2; i++) {
            const auto& z = p[i];
            // The cheaper player to recover to the goal is the keeper.
            // A faster route to the ball makes a player more valuable up front.
            double protect = (z.p + z.v * 3.2 - own).norm();
            cost[i] = protect - 260. * arrive[i].t;
        }
        keeper = cost[0] < cost[1] ? 0 : 1;
        attacker = keeper ^ 1;
    }
    double guard_line(V q) const {
        V d = q - own;
        return clamp(.24 * d.x, 540., 1080.);
    }
    // Hedge a central shot from distance and shade the near post against
    // a winger. Braking matters more than being exactly on the angle.
    V guard(int i, V q) const {
        double x = guard_line(q);
        double y = 4000 + (q.y - 4000) * min(.82, x / max(900., q.x)) *
                              clamp((8100. - q.x) / 3500., .24, 1.);
        y += clamp((2600. - q.x) / 1400., 0., 1.) * clamp((q.y - 4000) / 1700., -1., 1.) * 570.;
        return brake(i, {x, clamp(y, 2550., 5450.)});
    }
    int nearest(int a, int b) const {
        if ((arrive[a].gap < 0) != (arrive[b].gap < 0)) {
            return arrive[a].gap >= 0 ? a : b;
        }
        if (arrive[a].t != arrive[b].t) {
            return arrive[a].t < arrive[b].t ? a : b;
        }
        return arrive[a].gap > arrive[b].gap ? a : b;
    }

    // A candidate opponent kick is made before we can observe it. For each
    // first thrust, intersect the remaining reachable balls with its flight.
    // This lets the last defender hedge the two posts before the ball moves.
    V cover(int i, V nominal) const {
        constexpr int H = 10;
        if (ball.x > 9750) {
            return nominal;
        }
        struct Lane {
            V rel[H + 1];
            int len;
            double radius[H + 1];
        };
        Lane lanes[56];
        int count = 0;
        for (int s : {800, 765}) {
            for (int y = 2860; y <= 5140; y += 95) {
                V shot = kick((V{-275., double(y)} - ball).unit() * s);
                Path tr;
                tr.make(ball, shot);
                if (tr.goal != -1) {
                    continue;
                }
                Lane& l = lanes[count++];
                l.len = min(H, tr.end);
                for (int k = 1; k <= l.len; ++k) {
                    bool bodyOnly = k == tr.end || k < p[i].cd;
                    V q = bodyOnly ? tr.contact[k] : tr.q[k];
                    double radius = bodyOnly ? 448. : 495.;
                    l.rel[k] = q - p[i].coast[k];
                    l.radius[k] = thrustRadius[k - 1] + radius;
                    if (edge(q) > radius) {
                        l.radius[k] = -1e5;
                    }
                }
            }
        }
        if (!count) {
            return nominal;
        }
        V best = nominal;
        double high = -INF;
        for (int j = -1; j < 24; j++) {
            V a = j < 0 ? nominal : acc(dir(j * PI / 12));
            double sum = 0, minScore = 200;
            for (int b = 0; b < count; b++) {
                const Lane& l = lanes[b];
                double m = -2000;
                for (int k = 1; k <= l.len; ++k) {
                    m = max(m, l.radius[k] - (l.rel[k] - a * coastFactor[k]).norm());
                }
                sum += clamp(m, -145., 65.);
                minScore = min(minScore, clamp(m, -265., 110.));
            }
            double value = sum / count + .38 * minScore - .003 * (a - nominal).norm2();
            if (value > high) {
                high = value, best = a;
            }
        }
        return best;
    }

    void place(bool anticipate = true) {
        int enemy = nearest(2, 3);
        int te = arrive[enemy].gap >= 0 ? arrive[enemy].t : N + 1;
        V threat = arrive[enemy].q;
        for (int i = 0; i < 2; i++) {
            const auto& a = arrive[i];
            int grace = i == keeper ? 0 : 2;
            bool danger = flight.goal < 0 && (flight.end <= 11 || te >= a.t - 1 || te > 5);
            bool get = i == attacker || danger ||
                       (a.t <= te + grace && a.t < arrive[i ^ 1].t && a.q.x < 3900) ||
                       (a.q.x < 1650 && a.t < 9 && a.t <= te + 1);
            V go;
            if (get) {
                if (a.t <= te + 1 || danger || can[i]) {
                    go = steer(i, a.q, a.t, (a.t <= te - 1 && !danger) ? 375 : 0);
                } else if (i == keeper) {
                    go = guard(i, threat);
                } else {
                    double cushion = clamp((6400. - threat.x) * .30, 0., 1100.);
                    V hold = threat + (own - threat).unit() * (720. + cushion);
                    go = steer(i, hold, max(2, te));
                }
            } else {
                go = guard(i, threat);
            }
            if (i == attacker && !danger && a.t > te + 1 && !can[i]) {
                // Keep a second screen if both opponents have left their own goal.
                double high = max(p[2].p.x + 2 * p[2].v.x, p[3].p.x + 2 * p[3].v.x);
                if (high < 7900 && threat.x < 8000) {
                    V target = threat + (own - threat).unit() *
                                            clamp(.16 * (threat - own).norm(), 310., 780.);
                    int other = enemy ^ 1;
                    // Deny a square pass as the goalkeeper covers the shooter.
                    int eta = clamp(te + int((p[other].p - threat).norm() / 720.), 2, 14);
                    V pivot = p[other].coast[eta];
                    if (pivot.x < 4400 && threat.x < 5600 && (pivot - threat).norm() > 1500) {
                        V block = pivot + (own - pivot).unit() * 460.;
                        target = target * .23 + block * .77;
                    }
                    target.x = clamp(target.x, 715., 4950.);
                    target.y = clamp(target.y, 1330., 6670.);
                    go = steer(i, target, max(3, te + 1));
                }
            }
            if (i == keeper && get && !danger && a.t >= te && a.q.x >= 1800 && !can[i]) {
                go = guard(i, threat);
            }
            if (anticipate && (can[2] || can[3]) && i == keeper) {
                go = cover(i, go);
            }
            if (danger && a.t > 0 && !can[2] && !can[3]) {
                go = acc(a.q - p[i].coast[a.t]);
            }
            moves[i] = go;
        }
    }

    // An opponent does not observe this kick until after its first action.
    // Separate free-flight geometry from the race to control that flight.
    void rank(int owner, V w, Plan& best) const {
        if (w.norm2() == 0) {
            return;
        }
        long long x = ball.x, y = ball.y, u = w.x, v = w.y;
        double room = INF;
        int first = N, recv = -1, ours = N;
        double slack = 0;
        V capture, loss, drop;
        double farx = 0;
        for (int t = 1; t <= 25; t++) {
            x += u;
            y += v;
            // Body contact is resolved after movement but before any wall correction.
            V contact{double(x), double(y)};
            farx = max(farx, contact.x);
            bool goal = (x < 0 || x > 12000) && y >= 3000 && y <= 5000;
            if (goal && x < 0) {
                return;
            }
            for (int i = 0; i < 2; ++i) {
                double d = distance(i, contact, t);
                if (t == 1 && d < 472) {
                    return;
                }
                if (t < 5 && d < 340 && i == owner) {
                    return;
                }
                if (t < 4 && d < 340 && i != owner && recv == -1) {
                    return;
                }
            }
            // A kick on the next turn sees the wall-corrected position.
            if (!goal) {
                Path::bounce(x, y, u, v);
            }
            V q{double(x), double(y)};
            double r = thrustRadius[t - 1] + coastFactor[t] * 14;
            for (int j = 2; j < 4; j++) {
                double body = max(edge(contact), distance(j, contact, t) - r) - 450.;
                double foot = INF;
                if (!goal && t >= p[j].cd) {
                    foot = max(edge(q), distance(j, q, t) - r) - 500.;
                }
                room = min(room, min(body, foot));
                if ((body < 0 || foot <= 0) && t < first) {
                    first = t;
                    loss = body < 0 ? contact : q;
                }
            }
            if (goal) {
                double s = first == N ? 1300 + min(500., room) * .4 - 6 * t
                                      : 410 + max(-390., room * 1.4) - 7 * t;
                if (room < -140) {
                    s -= max(0., (10500 - loss.x) * .025);
                }
                // A receiver cannot turn a short pass into a later shot once
                // the clock runs out. Use any viable immediate attempt.
                if (left <= 10 && us <= them) {
                    if (t <= left) {
                        s += 850;
                    } else {
                        s -= 600;
                    }
                }
                if (s > best.val) {
                    best = {s, w, -1, 0};
                }
                return;
            }
            if (ours == N) {
                for (int i = 0; i < 2; i++) {
                    int cd = i == owner ? 6 : p[i].cd;
                    double remain = thrustRadius[t] + 492 - distance(i, q, t);
                    if (t >= cd && remain >= 35) {
                        recv = i;
                        ours = t;
                        slack = remain;
                        capture = q;
                        break;
                    }
                }
            }
            if (t >= first + 1 && t >= 5 && room < -270) {
                break;
            }
            if (ours < N && t >= ours + 4 && room < -120) {
                break;
            }
            u = u * 97 / 100;
            v = v * 97 / 100;
            drop = q;
        }
        if (first == N) {
            loss = drop;
        }
        double val = 0;
        if (ours < first) {
            // Prefer a likely return with ball and support in scoring range.
            double f = std::abs(capture.y - 4000);
            V offset = capture - p[recv].coast[ours];
            double ahead = offset.dot((net - capture).unit());
            val = 96 + capture.x * .020 - f * .018 - ours * 4.0 + min(4, first - ours) * 13 +
                  min(200., slack) * .12;
            if (capture.x > 8150 && f < 2200) {
                val += 32;
            }
            if (capture.x < ball.x) {
                val -= min(45., (ball.x - capture.x) * .020);
            }
            if (w.norm2() < 121000 && recv == owner) {
                val += 13;
            }
            if (ahead < -150) {
                val -= 25;
            }
            if (recv == keeper && capture.x > 3800 && p[recv ^ 1].p.x > 4200) {
                val -= 47;
            }
        } else {
            val = loss.x * .013 - 70 + std::abs(loss.y - 4000) * .008 + first * 1.1;
            if (first == ours) {
                val += 55;
            }
            val += .004 * (farx - 6000);
            recv = -1;
        }
        if (ball.x < 4400) {
            if (w.x < 0) {
                val -= 220 * (4400. - ball.x) / 4400.;
            }
            if (recv >= 0) {
                val -= max(0., min(3500., ball.x + 400) - capture.x) * .07;
            }
            if (recv != owner && first <= ours + 1 && recv >= 0) {
                val -= 50;
            }
        }
        if (val > best.val) {
            best = {val, w, recv, ours};
        }
    }
    void play_ball(int i) {
        // Simultaneous kicks add. Maximum forward impulse prevents one
        // challenger from winning the horizontal component outright.
        if (can[2] || can[3]) {
            // Two players can pin the ball to the same side wall for
            // multiple cooldowns. Use a diagonal exit when chasing a goal.
            if (us <= them && (ball.y < 280 || ball.y > 7720) && speed.norm2() < 80 * 80) {
                kicks[i] = {733., ball.y < 4000 ? 320. : -320.};
            } else {
                kicks[i] = {800, 0};
            }
            return;
        }
        Plan best;
        // Sample both aim and speed. Only discrete end positions score.
        for (int y = 2890; y <= 5110; y += 25) {
            V aim{12300., double(y)};
            V d = (aim - ball).unit();
            for (int r : {800, 780, 735, 675}) {
                rank(i, kick(d * r), best);
            }
        }
        for (auto w : fullKicks) {
            rank(i, w, best);
        }
        // Search taps, wall returns and passes if no clean finish exists.
        if (best.val < 1100) {
            for (auto w : controlKicks) {
                rank(i, w, best);
            }
        }
        if (best.val < -1e5) {
            kicks[i] = {800, 0};
            return;
        }
        kicks[i] = best.w;
        flight.make(ball, best.w);
        for (int j = 0; j < 4; j++) {
            arrive[j] = chase(j, j == i ? 6 : p[j].cd);
        }
        place(false);
        if (best.receiver >= 0) {
            int k = best.receiver;
            moves[k] = steer(k, flight.q[min(flight.end, best.intercept)], best.intercept, 390.);
        }
    }
    void decide() {
        prepare();
        flight.make(ball, speed);
        for (int i = 0; i < 4; ++i) {
            arrive[i] = chase(i, p[i].cd);
        }
        roles();
        place();
        if (can[0] || can[1]) {
            play_ball(can[attacker] ? attacker : keeper);
        }
    }
};
} // namespace twin
int main() {
    using namespace twin;
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    std::string version;
    int code;
    if (!(std::cin >> version >> code)) {
        return 0;
    }
    int idx, unused;
    // The version-1 protocol sends 6, 5, 3, 6 and 3 fixed pitch and
    // physics values before the seat number and CPU budgets.
    for (int i = 0; i < 6 + 5 + 3 + 6 + 3; ++i) {
        std::cin >> unused;
    }
    if (!(std::cin >> idx >> unused >> unused) || idx < 0 || idx > 1) {
        return 0;
    }
    init();
    for (;;) {
        Team g;
        int msg;
        if (!(std::cin >> g.time >> g.left >> g.us >> g.them >> msg >> g.ball.x >> g.ball.y >>
              g.speed.x >> g.speed.y)) {
            return 0;
        }
        // Each replica reconstructs the same order: own pair by seat,
        // then the other pair by seat. The opponent frame is already flipped.
        for (int j = 0; j < 4; j++) {
            auto& z = g.p[j < 2 ? (j ^ idx) : j];
            if (!(std::cin >> z.p.x >> z.p.y >> z.v.x >> z.v.y >> z.cd)) {
                return 0;
            }
        }
        g.decide();
        V a = g.moves[idx], w = g.kicks[idx];
        std::cout << int(a.x) << ' ' << int(a.y) << ' ' << int(w.x) << ' ' << int(w.y) << " 0\n"
                  << std::flush;
    }
}
