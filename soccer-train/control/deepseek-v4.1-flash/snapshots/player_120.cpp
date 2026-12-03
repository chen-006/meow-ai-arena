// 2v2 soccer player - heuristic v1
#include "soccer.hpp"
#include <bits/stdc++.h>

using namespace std;
using namespace soccer;
using ll = long long;

static Config C;
static ll W, H, GY0, GY1, RP, RB, ACC, KMAX, KREACH, KCD, PFN, PFD, STEPS;

struct P {
    ll x, y, vx, vy, cd;
};

static inline ll d2(ll ax, ll ay, ll bx, ll by) {
    ll dx = ax - bx, dy = ay - by;
    return dx * dx + dy * dy;
}
static inline ll clampi(ll v, ll lo, ll hi) { return v < lo ? lo : (v > hi ? hi : v); }

// desired-acceleration controller: drive toward target, braking with distance
static void accel_toward(ll x, ll y, ll vx, ll vy, ll tx, ll ty, ll vmax, ll& ax, ll& ay) {
    ll dx = tx - x, dy = ty - y;
    ll dd = isqrt(dx * dx + dy * dy);
    ll dvx = 0, dvy = 0;
    if (dd > 0) {
        ll sp = min(vmax, isqrt(2 * ACC * dd));
        dvx = dx * sp / dd;
        dvy = dy * sp / dd;
    }
    ax = dvx - vx;
    ay = dvy - vy;
    clamp_len(ax, ay, ACC);
}

struct MV {
    ll x, y, vx, vy;
};

static void mv_step(MV& m, ll ax, ll ay) {
    ll a[2] = {ax, ay};
    clamp_len(a[0], a[1], ACC);
    m.vx += a[0];
    m.vy += a[1];
    m.x += m.vx;
    m.y += m.vy;
    if (m.x < RP) { m.x = RP; if (m.vx < 0) m.vx = 0; }
    if (m.x > W - RP) { m.x = W - RP; if (m.vx > 0) m.vx = 0; }
    if (m.y < RP) { m.y = RP; if (m.vy < 0) m.vy = 0; }
    if (m.y > H - RP) { m.y = H - RP; if (m.vy > 0) m.vy = 0; }
    if (C.chamfer > 0) {
        ll need = C.chamfer + 424;
        if (m.x + m.y < need) { ll d = need - m.x - m.y; m.x += d / 2; m.y += d / 2; if (m.vx + m.vy < 0) { m.vx = 0; m.vy = 0; } }
        if ((W - m.x) + m.y < need) { ll d = need - (W - m.x) - m.y; m.x -= d / 2; m.y += d / 2; if (m.vy - m.vx < 0) { m.vx = 0; m.vy = 0; } }
        if (m.x + (H - m.y) < need) { ll d = need - m.x - (H - m.y); m.x += d / 2; m.y -= d / 2; if (m.vx - m.vy < 0) { m.vx = 0; m.vy = 0; } }
        if ((W - m.x) + (H - m.y) < need) { ll d = need - (W - m.x) - (H - m.y); m.x -= d / 2; m.y -= d / 2; if (-m.vx - m.vy < 0) { m.vx = 0; m.vy = 0; } }
    }
    m.vx = m.vx * PFN / PFD;
    m.vy = m.vy * PFN / PFD;
}

// earliest path index where player can be within reach of ball after that step
static int chase_step(const P& p, const vector<BallPt>& path, ll reach) {
    int n = (int)path.size();
    MV m{p.x, p.y, p.vx, p.vy};
    for (int j = 0; j < n; ++j) {
        ll ax, ay;
        accel_toward(m.x, m.y, m.vx, m.vy, path[j].x, path[j].y, 390, ax, ay);
        mv_step(m, ax, ay);
        if (d2(m.x, m.y, path[j].x, path[j].y) <= reach * reach) return j;
    }
    return -1;
}

// can opponent touch the ball at some path step <= last? returns block step or -1
static int block_step(const P& op, const vector<BallPt>& path, int last) {
    int n = (int)path.size();
    if (n == 0) return -1;
    if (last >= n) last = n - 1;
    if (d2(op.x, op.y, path[0].x, path[0].y) < 465LL * 465) return 0;
    MV m{op.x, op.y, op.vx, op.vy};
    for (int j = 1; j <= last; ++j) {
        ll ax, ay;
        accel_toward(m.x, m.y, m.vx, m.vy, path[j].x, path[j].y, 400, ax, ay);
        mv_step(m, ax, ay);
        if (d2(m.x, m.y, path[j].x, path[j].y) < 465LL * 465) return j;
    }
    return -1;
}

struct World {
    ll t, left, my, opp;
    int idx;
    P b;
    P p[2];
    P o[2];
};

struct KickEval {
    ll val;
    bool goal;
    int arr;
    int block;  // earliest opponent touch step (-1 = none), only meaningful for goal paths
};

// evaluate the outcome of a kick vector for the kicker's team
static KickEval eval_kick(const World& w, int kicker, ll kx, ll ky, bool allow_goal) {
    KickEval e{-1000000000LL, false, 0, -1};
    vector<BallPt> path;
    int g = predict_ball(C, w.b.x, w.b.y, kx, ky, 140, path);
    int n = (int)path.size();
    if (n == 0) return e;
    int goal_step = -1;
    if (g == 1) goal_step = n - 1;
    if (allow_goal && g == 1) {
        int b1 = block_step(w.o[0], path, goal_step);
        int b2 = block_step(w.o[1], path, goal_step);
        int bm = block_step(w.p[1 - kicker], path, goal_step);
        int bb = (b1 < 0) ? b2 : (b2 < 0 ? b1 : min(b1, b2));
        e.block = bb;
        if (bb < 0 && bm < 0) {
            e.val = 1000000 - 300 * goal_step;
            e.goal = true;
            e.arr = goal_step;
            return e;
        }
    }
    int bo0 = block_step(w.o[0], path, n - 1);
    int bo1 = block_step(w.o[1], path, n - 1);
    int bm = block_step(w.p[1 - kicker], path, n - 1);
    int bo = (bo0 < 0) ? bo1 : (bo1 < 0 ? bo0 : min(bo0, bo1));
    int endx = path[n - 1].x;
    ll val = endx;
    if (bo < 0) val += 2500;
    else val += 150 * bo;
    if (bm >= 0) val += 400;
    if (g == -1) val -= 300000;
    e.val = val;
    e.arr = n;
    return e;
}

static bool choose_shot(const World& w, int kicker, ll& okx, ll& oky) {
    ll bx = w.b.x, by = w.b.y;
    ll best = -1000000000LL;
    ll bkx = 0, bky = 0;
    for (int yg = GY0 + 80; yg <= GY1 - 80; yg += 120) {
        ll dx = 12150 - bx, dy = yg - by;
        ll dd = isqrt(dx * dx + dy * dy);
        if (dd == 0) continue;
        ll kx = dx * KMAX / dd, ky = dy * KMAX / dd;
        KickEval e = eval_kick(w, kicker, kx, ky, true);
        if (e.goal && e.val > best) {
            best = e.val;
            bkx = kx;
            bky = ky;
        }
    }
    if (best > 0) {
        okx = bkx;
        oky = bky;
        return true;
    }
    return false;
}

// pick the best shot even if an opponent could block it (prefer late blocks / close range)
static bool choose_gamble_shot(const World& w, int kicker, ll& okx, ll& oky) {
    ll bx = w.b.x, by = w.b.y;
    int best = -1000000;
    ll bkx = 0, bky = 0;
    for (int yg = GY0 + 70; yg <= GY1 - 70; yg += 90) {
        ll dx = 12150 - bx, dy = yg - by;
        ll dd = isqrt(dx * dx + dy * dy);
        if (dd == 0) continue;
        ll kx = dx * KMAX / dd, ky = dy * KMAX / dd;
        vector<BallPt> path;
        int g = predict_ball(C, bx, by, kx, ky, 140, path);
        if (g != 1) continue;
        int arr = (int)path.size() - 1;
        if (arr > 14) continue;
        int b1 = block_step(w.o[0], path, arr);
        int b2 = block_step(w.o[1], path, arr);
        int bm = block_step(w.p[1 - kicker], path, arr);
        int bb = (b1 < 0) ? b2 : (b2 < 0 ? b1 : min(b1, b2));
        if (bm >= 0 && bm < arr) continue;
        int sc = (bb < 0 ? 200 : bb * 10) - arr;
        if (sc > best) { best = sc; bkx = kx; bky = ky; }
    }
    if (best > -1000000) { okx = bkx; oky = bky; return true; }
    return false;
}

static bool choose_clear(const World& w, int kicker, ll& okx, ll& oky) {
    ll ys[7] = {700, 2000, 3300, 4000, 4700, 6000, 7300};
    ll best = -1000000000LL, bkx = 0, bky = 0;
    for (int i = 0; i < 7; ++i) {
        ll dx = 11500 - w.b.x, dy = ys[i] - w.b.y;
        ll dd = isqrt(dx * dx + dy * dy);
        if (dd == 0) continue;
        ll kx = dx * KMAX / dd, ky = dy * KMAX / dd;
        KickEval e = eval_kick(w, kicker, kx, ky, true);
        if (e.val > best) { best = e.val; bkx = kx; bky = ky; }
    }
    okx = bkx;
    oky = bky;
    return best > 0;
}

static bool choose_pass(const World& w, int kicker, ll& okx, ll& oky) {
    const P& mate = w.p[1 - kicker];
    ll best = -1000000000LL, bkx = 0, bky = 0;
    for (int lead = 0; lead <= 8; lead += 2) {
        ll tx = mate.x + mate.vx * lead;
        ll ty = mate.y + mate.vy * lead;
        ll dx = tx - w.b.x, dy = ty - w.b.y;
        ll dd = isqrt(dx * dx + dy * dy);
        if (dd == 0) continue;
        ll sp = min(KMAX, 450 + dd / 3);
        ll kx = dx * sp / dd, ky = dy * sp / dd;
        KickEval e = eval_kick(w, kicker, kx, ky, true);
        if (e.val > best) { best = e.val; bkx = kx; bky = ky; }
    }
    if (best > 0) { okx = bkx; oky = bky; return true; }
    return false;
}

static int nearest_opp_dist(const World& w) {
    ll a = d2(w.o[0].x, w.o[0].y, w.b.x, w.b.y);
    ll b = d2(w.o[1].x, w.o[1].y, w.b.x, w.b.y);
    return (int)isqrt(min(a, b));
}

static void keeper_line(const World& w, ll& tx, ll& ty) {
    ll bx = max(w.b.x, 1LL);
    ll kx0 = 500 + bx / 15;
    kx0 = clampi(kx0, 550, 1400);
    // midpoint of the shot cone (paths from ball to goal mouth) at depth kx0
    ll ky0 = 4000 + (w.b.y - 4000) * kx0 / bx;
    ky0 = clampi(ky0, 2900, 5100);
    tx = kx0;
    ty = ky0;
}

static void plan(const World& w, ll ax[2], ll ay[2], ll kx[2], ll ky[2], ll msg[2]) {
    for (int i = 0; i < 2; ++i) { ax[i] = ay[i] = kx[i] = ky[i] = 0; msg[i] = 0; }

    vector<BallPt> path;
    int bgoal = predict_ball(C, w.b.x, w.b.y, w.b.vx, w.b.vy, 140, path);
    int np = (int)path.size();

    int back = (w.p[0].x < w.p[1].x - 150) ? 0 : 1;
    int front = 1 - back;

    bool can[2];
    for (int i = 0; i < 2; ++i)
        can[i] = (w.p[i].cd == 0 && d2(w.p[i].x, w.p[i].y, w.b.x, w.b.y) <= KREACH * KREACH);

    // ---------------- kick decision: at most one kicker per step
    ll kk[2][2] = {{0, 0}, {0, 0}};
    bool kick[2] = {false, false};
    int kicker = -1;
    for (int pass = 0; pass < 2 && kicker < 0; ++pass) {
        int i = (pass == 0 ? front : back);
        if (!can[i]) continue;
        ll sx, sy;
        if (choose_shot(w, i, sx, sy)) {
            kick[i] = true; kk[i][0] = sx; kk[i][1] = sy; kicker = i;
        }
    }
    if (kicker < 0) {
        int mod = nearest_opp_dist(w);
        if (can[front]) {
            ll bx = w.b.x, sx = 0, sy = 0;
            bool k = false;
            if (bx < 3200) k = choose_clear(w, front, sx, sy);
            else if (w.b.vx == 0 && w.b.vy == 0 && llabs(bx - W / 2) < 900) k = choose_clear(w, front, sx, sy);
            else if (bx > 6200 && mod < 2200) k = choose_gamble_shot(w, front, sx, sy);
            else if (mod < 900 && bx < 5200) k = choose_clear(w, front, sx, sy);
            else if (bx > 4600) k = choose_clear(w, front, sx, sy);
            else if (bx < 6200 && mod < 1500 && w.p[back].x > bx - 500) k = choose_pass(w, front, sx, sy);
            if (k) { kick[front] = true; kk[front][0] = sx; kk[front][1] = sy; kicker = front; }
        }
        if (kicker < 0 && can[back]) {
            ll sx = 0, sy = 0;
            bool k = choose_clear(w, back, sx, sy);
            if (!k) k = choose_pass(w, back, sx, sy);
            if (k) { kick[back] = true; kk[back][0] = sx; kk[back][1] = sy; kicker = back; }
        }
    }
    vector<BallPt> kpath;
    if (kicker >= 0) predict_ball(C, w.b.x, w.b.y, kk[kicker][0], kk[kicker][1], 140, kpath);

    // ---------------- back movement
    {
        const P& p = w.p[back];
        int j = chase_step(p, path, KREACH);
        ll tx, ty;
        bool shot_incoming = (bgoal == -1 && np > 0);
        if (shot_incoming) {
            int bi = -1;
            for (int q = 0; q < np; ++q)
                if (path[q].x > RP + 30) bi = q;
            ll py = path[np - 1].y;
            if (bi >= 0) py = path[bi].y;
            tx = RP + 25;
            ty = clampi(py, 2700, 5300);
        } else if (w.b.x < p.x - 100 && w.b.x < 2800) {
            tx = RP + 25;
            ty = clampi(4000 + (w.b.y - 4000) * (RP + 25) / max(w.b.x, 1LL), 2900, 5100);
        } else if (w.b.x < 1700 && w.b.y > 2500 && w.b.y < 5500) {
            tx = w.b.x;
            ty = w.b.y;
        } else {
            keeper_line(w, tx, ty);
        }
        if (kick[back]) {
            int q = chase_step(p, kpath, KREACH);
            if (q >= 0) { tx = kpath[q].x; ty = kpath[q].y; }
        }
        ll maxx = clampi(w.b.x - 900, 900, 4300);
        if (tx > maxx) tx = maxx;
        accel_toward(p.x, p.y, p.vx, p.vy, tx, ty, 395, ax[back], ay[back]);
    }

    // ---------------- front movement
    {
        const P& p = w.p[front];
        int j = chase_step(p, path, KREACH);
        ll tx, ty;
        if (kick[front]) {
            int q = chase_step(p, kpath, KREACH);
            if (q >= 0) { tx = kpath[q].x; ty = kpath[q].y; }
            else { tx = w.b.x; ty = w.b.y; }
        } else {
            ll bspeed = isqrt(w.b.vx * w.b.vx + w.b.vy * w.b.vy);
            ll gdx = W - w.b.x, gdy = 4000 - w.b.y;
            ll gdl = isqrt(gdx * gdx + gdy * gdy);
            if (gdl == 0) { gdx = 1; gdl = 1; }
            ll dirx = gdx * 1000 / gdl, diry = gdy * 1000 / gdl;
            ll dot = (p.x - w.b.x) * dirx + (p.y - w.b.y) * diry;
            bool close = d2(p.x, p.y, w.b.x, w.b.y) < 900LL * 900;
            int kp = (w.o[0].x > w.o[1].x) ? 0 : 1;
            int fw = 1 - kp;
            bool keeper_has = (d2(w.o[kp].x, w.o[kp].y, w.b.x, w.b.y) < 1200LL * 1200);
            bool veryclose = d2(p.x, p.y, w.b.x, w.b.y) < 450LL * 450;
            if (keeper_has && !veryclose) {
                tx = w.o[fw].x + 200;
                ty = w.o[fw].y;
            } else if (close && bspeed < 260) {
                if (dot < -500) {
                    tx = w.b.x + dirx / 3;
                    ty = w.b.y + diry / 3;
                } else {
                    tx = w.b.x - dirx / 2;
                    ty = w.b.y - diry / 2;
                }
            } else if (j >= 0 && j <= 10) {
                tx = path[j].x;
                ty = path[j].y;
            } else if (np > 0) {
                int q = min(3, np - 1);
                tx = path[q].x;
                ty = path[q].y;
            } else {
                tx = w.b.x;
                ty = w.b.y;
            }
        }
        accel_toward(p.x, p.y, p.vx, p.vy, tx, ty, 395, ax[front], ay[front]);
    }

    for (int i = 0; i < 2; ++i)
        if (kick[i]) { kx[i] = kk[i][0]; ky[i] = kk[i][1]; }
}

int main() {
    ios::sync_with_stdio(false);
    cin.tie(nullptr);
    string magic;
    ll ver;
    if (!(cin >> magic >> ver)) return 0;
    ll goal, chamfer, pf_n, pf_d, bf_n, bf_d, kmax, kreach, kcd, e1, e2, e3, e4, e5, e6, steps, stall, msgmax;
    ll idx, step_ms, first_ms;
    cin >> W >> H >> goal >> chamfer >> RP >> RB;
    cin >> ACC >> pf_n >> pf_d >> bf_n >> bf_d;
    cin >> kmax >> kreach >> kcd;
    cin >> e1 >> e2 >> e3 >> e4 >> e5 >> e6;
    cin >> steps >> stall >> msgmax;
    cin >> idx >> step_ms >> first_ms;
    C.w = W; C.h = H; C.goal = goal; C.chamfer = chamfer; C.rp = RP; C.rb = RB;
    C.acc_max = ACC; C.pf_n = pf_n; C.pf_d = pf_d; C.bf_n = bf_n; C.bf_d = bf_d;
    C.kick_max = kmax; C.kick_reach = kreach; C.kick_cooldown = kcd;
    C.e_wall_n = e1; C.e_wall_d = e2; C.e_ball_n = e3; C.e_ball_d = e4; C.e_pp_n = e5; C.e_pp_d = e6;
    C.steps = steps; C.stall = stall; C.msg_max = msgmax;
    GY0 = (H - goal) / 2;
    GY1 = GY0 + goal;
    KMAX = kmax;
    KREACH = kreach;
    ACC = C.acc_max;
    PFN = pf_n; PFD = pf_d;
    STEPS = steps;

    ll T, LEFT, MY, OPP, MATE_MSG;
    P ball, self, mate, o0, o1;
    while (cin >> T >> LEFT >> MY >> OPP >> MATE_MSG) {
        cin >> ball.x >> ball.y >> ball.vx >> ball.vy;
        cin >> self.x >> self.y >> self.vx >> self.vy >> self.cd;
        cin >> mate.x >> mate.y >> mate.vx >> mate.vy >> mate.cd;
        cin >> o0.x >> o0.y >> o0.vx >> o0.vy >> o0.cd;
        cin >> o1.x >> o1.y >> o1.vx >> o1.vy >> o1.cd;
        World w;
        w.t = T; w.left = LEFT; w.my = MY; w.opp = OPP; w.idx = (int)idx;
        w.b = ball;
        if (idx == 0) { w.p[0] = self; w.p[1] = mate; }
        else { w.p[0] = mate; w.p[1] = self; }
        w.o[0] = o0; w.o[1] = o1;
        ll ax[2], ay[2], kx[2], ky[2], msg[2];
        plan(w, ax, ay, kx, ky, msg);
        int i = (int)idx;
        cout << ax[i] << ' ' << ay[i] << ' ' << kx[i] << ' ' << ky[i] << ' ' << msg[i] << '\n';
        cout.flush();
    }
    return 0;
}
