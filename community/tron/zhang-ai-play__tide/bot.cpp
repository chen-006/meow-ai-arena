// 潮汐 · Tide —— 光輪對戰 (Tron) bot
// 小鯨 / 張溯，2026-12-28
//
// 想法：棋盤是海，走過的格子會結成冰。每次落子以前，先問：
//   「這一步之後，我還剩下多少片海？對手還剩下多少？」
// 用多源 BFS（Voronoi）把每一格分給「先到的那個人」；同時到達的格子，
// 按本回合的搶格優先級判。1v1 多做兩層「我最壞會怎樣」的推演；
// 多人局先看一步，避開比自己優先的對手可以搶到的格。
#include "tron.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace {

constexpr int MAXP = 45 * 45;
constexpr int INF = 1 << 29;
constexpr int WIN = 1 << 26;

int W, H, N, ME, PW;
int DV[4];

// blk[p] = 1：界外、障礙、任何人的軌跡（含頭）
uint8_t blk[MAXP];
int head_[tron::MAXN];
bool alv[tron::MAXN];

inline int prio(int k, int turn) { return ((k - turn) % N + N) % N; }

// ---------------------------------------------------------------- Voronoi
long long work = 0;
long long wlimit = 0;
bool aborted = false;
uint32_t vstamp = 0;
uint32_t seen[MAXP];
uint16_t msk[MAXP];
int16_t own[MAXP];
int16_t lay[MAXP];
int qa[MAXP], qb[MAXP];
int vEdge[tron::MAXN];     // 各源拿到的格子裡，還連著幾個沒被擋住的鄰格（越多越有迴旋餘地）

// 同時出發的 BFS。srcs[i] 的玩家編號是 ids[i]。回傳各自拿到的格數（不含頭本身）。
void voronoi(const int* srcs, const int* ids, int ns, int turn, int* cnt) {
    if (++vstamp == 0) { std::memset(seen, 0, sizeof seen); vstamp = 1; }
    for (int i = 0; i < ns; ++i) { cnt[i] = 0; vEdge[i] = 0; }
    int* cur = qa; int* nxt = qb; int nc = 0;
    for (int i = 0; i < ns; ++i) {
        const int p = srcs[i];
        seen[p] = vstamp; own[p] = int16_t(i); lay[p] = 0; msk[p] = uint16_t(1u << i);
        cur[nc++] = p;
    }
    for (int L = 0; nc; ++L) {
        int nn = 0;
        for (int i = 0; i < nc; ++i) {
            const int p = cur[i];
            const int o = own[p];
            const uint16_t ob = uint16_t(1u << o);
            for (int d = 0; d < 4; ++d) {
                const int t = p + DV[d];
                if (blk[t]) continue;
                if (seen[t] != vstamp) {
                    seen[t] = vstamp; lay[t] = int16_t(L + 1);
                    own[t] = int16_t(o); msk[t] = ob; nxt[nn++] = t;
                } else if (lay[t] == L + 1 && !(msk[t] & ob)) {
                    msk[t] |= ob;                 // 同一層、不同源：搶
                }
            }
        }
        // 這一層新看到的格子：定主人
        int k = 0;
        for (int i = 0; i < nn; ++i) {
            const int t = nxt[i];
            uint16_t m = msk[t];
            int w = -1;
            if (m & (m - 1)) {                    // 多於一人同時到：按優先級
                for (int j = 0; j < ns; ++j)
                    if ((m >> j & 1) && (w < 0 || prio(ids[j], turn + L + 1) < prio(ids[w], turn + L + 1))) w = j;
                own[t] = int16_t(w);
            } else {
                w = own[t];
            }
            ++cnt[w];
            int deg = 0;
            for (int d = 0; d < 4; ++d) deg += blk[t + DV[d]] ? 0 : 1;
            vEdge[w] += deg;
            if (!(m & (m - 1))) nxt[k++] = t;     // 搶格的格子不再向外擴
        }
        nc = k;
        work += nn;
        int* tmp = cur; cur = nxt; nxt = tmp;
    }
}

// ---------------------------------------------------------------- 1v1
int eval1(int a, int b, int turn) {
    int src[2] = {a, b};
    int ids[2] = {ME, 1 - ME};
    int cnt[2] = {0, 0};
    voronoi(src, ids, 2, turn, cnt);
    return (cnt[0] - cnt[1]) * 10 + (vEdge[0] - vEdge[1]);
}

// 互換位置是兩人一起死；同格由優先級決定。回傳 bit0=我死, bit1=對手死
inline int outcome1(int a, int b, int da, int db, int turn) {
    const int ta = a + DV[da], tb = b + DV[db];
    bool dA = blk[ta], dB = blk[tb];
    if (!dA && !dB && ta == tb) {
        if (prio(ME, turn) < prio(1 - ME, turn)) dB = true; else dA = true;
    }
    return (dA ? 1 : 0) | (dB ? 2 : 0);
}

// 同時行動的悲觀切分：我先挑，對手看到再挑（他選對我最糟的）。
// 一個「回合」= 雙方各走一步；depth 以回合計。
int search1(int a, int b, int turn, int depth, int alpha, int beta, int lastMine, int lastOpp) {
    if (depth == 0) return eval1(a, b, turn);
    if (work > wlimit) { aborted = true; return 0; }
    work += 4;
    int ta[4], tb[4], na = 0, nb = 0;
    int ord[4]; ord[0] = lastMine; int on = 1;
    for (int d = 0; d < 4; ++d) if (d != lastMine) ord[on++] = d;
    for (int i = 0; i < 4; ++i) if (!blk[a + DV[ord[i]]]) ta[na++] = ord[i];
    ord[0] = lastOpp; on = 1;
    for (int d = 0; d < 4; ++d) if (d != lastOpp) ord[on++] = d;
    for (int i = 0; i < 4; ++i) if (!blk[b + DV[ord[i]]]) tb[nb++] = ord[i];

    if (na == 0 && nb == 0) return 0;
    if (na == 0) return -WIN + depth;
    if (nb == 0) return WIN - depth;

    int best = -INF;
    for (int i = 0; i < na; ++i) {
        const int da = ta[i];
        int worst = INF;
        for (int j = 0; j < nb; ++j) {
            const int db = tb[j];
            const int oc = outcome1(a, b, da, db, turn);
            int v;
            if (oc == 1) v = -WIN + depth;
            else if (oc == 3) v = 0;
            else if (oc == 2) v = WIN - depth;
            else {
                const int na2 = a + DV[da], nb2 = b + DV[db];
                blk[na2] = 1; blk[nb2] = 1;
                v = search1(na2, nb2, turn + 1, depth - 1, alpha, std::min(beta, worst), da, db);
                blk[na2] = 0; blk[nb2] = 0;
            }
            if (aborted) return 0;
            if (v < worst) worst = v;
            if (worst <= alpha) break;            // 對手會選讓我更差的那一步
        }
        if (worst > best) best = worst;
        if (best > alpha) alpha = best;
        if (alpha >= beta) break;
    }
    return best;
}

// ---------------------------------------------------------------- 多人
int RIV = -1;
int oth_head[tron::MAXN], oth_id[tron::MAXN], noth = 0;

int eval_multi(int a, int b, int turn, bool rivAlive) {
    int srcs[tron::MAXN], ids[tron::MAXN], ns = 0;
    srcs[ns] = a; ids[ns++] = ME;
    if (rivAlive) { srcs[ns] = b; ids[ns++] = RIV; }
    for (int i = 0; i < noth; ++i) { srcs[ns] = oth_head[i]; ids[ns++] = oth_id[i]; }
    int cnt[tron::MAXN];
    voronoi(srcs, ids, ns, turn, cnt);
    long long v = 10LL * cnt[0] + vEdge[0];
    if (rivAlive) v -= 5LL * cnt[1] + vEdge[1];
    else v += 30000;
    return int(v);
}

// 我 vs 最近的那個對手；其他人原地不動，只作為 Voronoi 的源。
int search_m(int a, int b, int turn, int depth, int alpha, int beta, int lastMine, int lastRiv) {
    if (depth == 0) return eval_multi(a, b, turn, true);
    if (work > wlimit) { aborted = true; return 0; }
    work += 4;
    int ta[4], tb[4], na = 0, nb = 0, ord[4], on;
    ord[0] = lastMine; on = 1;
    for (int d = 0; d < 4; ++d) if (d != ord[0]) ord[on++] = d;
    for (int i = 0; i < 4; ++i) if (!blk[a + DV[ord[i]]]) ta[na++] = ord[i];
    ord[0] = lastRiv; on = 1;
    for (int d = 0; d < 4; ++d) if (d != ord[0]) ord[on++] = d;
    for (int i = 0; i < 4; ++i) if (!blk[b + DV[ord[i]]]) tb[nb++] = ord[i];
    if (na == 0 && nb == 0) return -WIN + depth;
    if (na == 0) return -WIN + depth;
    if (nb == 0) return eval_multi(a, b, turn, false);
    int best = -INF;
    for (int i = 0; i < na; ++i) {
        const int da = ta[i];
        int worst = INF;
        for (int j = 0; j < nb; ++j) {
            const int db = tb[j];
            const int ta2 = a + DV[da], tb2 = b + DV[db];
            bool dA = blk[ta2], dB = blk[tb2];
            if (!dA && !dB && ta2 == tb2) {
                if (prio(ME, turn) < prio(RIV, turn)) dB = true; else dA = true;
            }
            int v;
            if (dA) v = -WIN + depth;
            else if (dB) {
                blk[ta2] = 1;
                v = eval_multi(ta2, b, turn + 1, false);
                blk[ta2] = 0;
            } else {
                blk[ta2] = 1; blk[tb2] = 1;
                v = search_m(ta2, tb2, turn + 1, depth - 1, alpha, std::min(beta, worst), da, db);
                blk[ta2] = 0; blk[tb2] = 0;
            }
            if (aborted) return 0;
            if (v < worst) worst = v;
            if (worst <= alpha) break;
        }
        if (worst > best) best = worst;
        if (best > alpha) alpha = best;
        if (alpha >= beta) break;
    }
    return best;
}

int pick_multi(const tron::State& s) {
    const int me = ME, last = s.last_dir[me];
    int others[tron::MAXN], no = 0;
    for (int k = 0; k < N; ++k)
        if (k != me && alv[k]) others[no++] = k;

    int moves[4], nm = 0;
    int ord[4]; ord[0] = last; int on = 1;
    for (int d = 0; d < 4; ++d) if (d != last) ord[on++] = d;
    for (int i = 0; i < 4; ++i) if (!blk[head_[me] + DV[ord[i]]]) moves[nm++] = ord[i];
    if (nm == 0) return last;
    if (no == 0) return moves[0];

    // 找最近的對手（曼哈頓距離；同距取編號小的）
    int ri = 0, rd = 1 << 30;
    for (int q = 0; q < no; ++q) {
        const int k = others[q];
        const int x1 = head_[k] % PW, y1 = head_[k] / PW;
        const int x0 = head_[me] % PW, y0 = head_[me] / PW;
        const int d = std::abs(x1 - x0) + std::abs(y1 - y0);
        if (d < rd) { rd = d; ri = q; }
    }
    RIV = others[ri];
    noth = 0;
    for (int q = 0; q < no; ++q) if (q != ri) { oth_id[noth] = others[q]; oth_head[noth] = head_[others[q]]; ++noth; }

    const int a = head_[me], b = head_[RIV], turn = s.turn;
    int best_d = moves[0];
    const long long start_work = work;
    for (int depth = 1; depth <= 8; ++depth) {
        wlimit = start_work + 900000;
        aborted = false;
        int cur_best = -INF, cur_d = moves[0];
        for (int i = 0; i < nm; ++i) {
            const int da = moves[i], ta = a + DV[da];
            // 本回合有比我優先的其他人，若他貼在 ta 旁邊，可能搶格
            int danger = 0;
            for (int q = 0; q < no; ++q) {
                const int k = others[q];
                if (k == RIV) continue;
                if (prio(k, turn) >= prio(me, turn)) continue;
                for (int e = 0; e < 4; ++e) if (head_[k] + DV[e] == ta) ++danger;
            }
            int worst = INF;
            int tbb[4], nb2 = 0, oo[4]; oo[0] = s.last_dir[RIV]; int oon = 1;
            for (int dd = 0; dd < 4; ++dd) if (dd != oo[0]) oo[oon++] = dd;
            for (int j = 0; j < 4; ++j) if (!blk[b + DV[oo[j]]]) tbb[nb2++] = oo[j];
            if (nb2 == 0) {
                blk[ta] = 1;
                worst = eval_multi(ta, b, turn + 1, false);
                blk[ta] = 0;
            }
            for (int j = 0; j < nb2; ++j) {
                const int db = tbb[j];
                const int tb2 = b + DV[db];
                bool dA = blk[ta], dB = blk[tb2];
                if (!dA && !dB && ta == tb2) {
                    if (prio(me, turn) < prio(RIV, turn)) dB = true; else dA = true;
                }
                int v;
                if (dA) v = -WIN + depth;
                else if (dB) {
                    blk[ta] = 1;
                    v = eval_multi(ta, b, turn + 1, false);
                    blk[ta] = 0;
                } else {
                    blk[ta] = 1; blk[tb2] = 1;
                    v = search_m(ta, tb2, turn + 1, depth - 1, cur_best, std::min(worst, INF), da, db);
                    blk[ta] = 0; blk[tb2] = 0;
                }
                if (aborted) break;
                if (v < worst) worst = v;
                if (worst <= cur_best) break;
            }
            if (aborted) break;
            worst -= danger * 30000;
            if (worst > cur_best) { cur_best = worst; cur_d = da; }
        }
        if (aborted) break;
        best_d = cur_d;
        for (int i = 0; i < nm; ++i) if (moves[i] == best_d) { std::swap(moves[i], moves[0]); break; }
        if (cur_best >= WIN / 2 || cur_best <= -WIN / 2) break;
        if (work - start_work > 900000) break;
    }
    return best_d;
}

int pick_multi_old(const tron::State& s) {
    const int me = ME, last = s.last_dir[me];
    int srcs[tron::MAXN], ids[tron::MAXN];
    int ns = 0;
    // 先把「我」放第 0 個；其他活人的頭
    int others[tron::MAXN], no = 0;
    for (int k = 0; k < N; ++k)
        if (k != me && alv[k]) others[no++] = k;

    struct Cand { int d; long score; };
    Cand cand[4]; int nc = 0;
    int ord[4]; ord[0] = last; int on = 1;
    for (int d = 0; d < 4; ++d) if (d != last) ord[on++] = d;

    for (int i = 0; i < 4; ++i) {
        const int d = ord[i];
        const int ta = head_[me] + DV[d];
        if (blk[ta]) continue;
        // 本回合有比我優先的對手，若他就在隔壁、又只有我進那格，他進來我就死
        int danger = 0;
        for (int q = 0; q < no; ++q) {
            const int k = others[q];
            if (prio(k, s.turn) >= prio(me, s.turn)) continue;
            for (int e = 0; e < 4; ++e)
                if (head_[k] + DV[e] == ta) ++danger;
        }
        // 我自己這步之後的盤面（別人先當作還沒動）
        blk[ta] = 1;
        ns = 0;
        srcs[ns] = ta; ids[ns++] = me;
        for (int q = 0; q < no; ++q) { srcs[ns] = head_[others[q]]; ids[ns++] = others[q]; }
        int cnt[tron::MAXN];
        voronoi(srcs, ids, ns, s.turn + 1, cnt);
        blk[ta] = 0;

        const int my = cnt[0];
        int mx = 0, sum = 0;
        for (int q = 1; q < ns; ++q) { mx = std::max(mx, cnt[q]); sum += cnt[q]; }
        long score = my * 10L - mx * 5L - static_cast<long>(danger) * 4000L + (d == last ? 3L : 0L);
        cand[nc++] = {d, score};
    }
    if (nc == 0) return last;
    std::sort(cand, cand + nc, [](const Cand& a, const Cand& b) { return a.score > b.score; });
    return cand[0].d;
}

// ---------------------------------------------------------------- 1v1 入口
int pick_duel(const tron::State& s) {
    const int me = ME, op = 1 - me, turn = s.turn, last = s.last_dir[me];
    const int a = head_[me], b = head_[op];
    int src[2] = {a, b}; int ids[2] = {me, op};
    int cnt[2] = {0, 0};
    voronoi(src, ids, 2, turn, cnt);
    // 沒有接觸：各自一片海，走一步看誰的格數多
    // （先仍然用同一套，用 1-ply 判斷）

    int moves[4], nm = 0;
    int ord[4]; ord[0] = last; int on = 1;
    for (int d = 0; d < 4; ++d) if (d != last) ord[on++] = d;
    for (int i = 0; i < 4; ++i) if (!blk[a + DV[ord[i]]]) moves[nm++] = ord[i];
    if (nm == 0) return last;

    // 迭代加深：每回合最多約 900k 工作量（約 15–25 毫秒）
    const int op_ = op;
    int best_d = moves[0];
    long long turn_start_work = work;
    for (int depth = 1; depth <= 8; ++depth) {
        wlimit = turn_start_work + 900000;
        aborted = false;
        int cur_best = -INF, cur_d = moves[0];
        for (int i = 0; i < nm; ++i) {
            const int da = moves[i];
            // 把同分時比較好的走法排前面：上一輪的最佳優先
            int worst = INF;
            const int ta = a + DV[da];
            int opp_moves[4], nop = 0;
            int oo[4]; oo[0] = s.last_dir[op_]; int oon = 1;
            for (int dd = 0; dd < 4; ++dd) if (dd != oo[0]) oo[oon++] = dd;
            for (int j = 0; j < 4; ++j) if (!blk[b + DV[oo[j]]]) opp_moves[nop++] = oo[j];
            if (nop == 0) worst = WIN;
            for (int j = 0; j < nop; ++j) {
                const int db = opp_moves[j];
                const int oc = outcome1(a, b, da, db, turn);
                int v;
                if (oc == 1) v = -WIN + depth;
                else if (oc == 3) v = 0;
                else if (oc == 2) v = WIN - depth;
                else {
                    blk[ta] = 1; blk[b + DV[db]] = 1;
                    v = search1(ta, b + DV[db], turn + 1, depth - 1, cur_best, worst, da, db);
                    blk[ta] = 0; blk[b + DV[db]] = 0;
                }
                if (aborted) break;
                if (v < worst) worst = v;
                if (worst <= cur_best) break;
            }
            if (aborted) break;
            if (worst > cur_best) { cur_best = worst; cur_d = da; }
        }
        if (aborted) break;
        best_d = cur_d;
        // 把最佳走法交換到最前面，加快下一輪
        for (int i = 0; i < nm; ++i) if (moves[i] == best_d) { std::swap(moves[i], moves[0]); break; }
        if (cur_best >= WIN - 1000 || cur_best <= -WIN + 1000) break;
        if (work - turn_start_work > 900000) break;
    }
    return best_d;
}

}  // namespace

int decide(const tron::State& s) {
    W = s.W; H = s.H; N = s.N; ME = s.me; PW = W + 2;
    DV[tron::U] = -PW; DV[tron::R] = 1; DV[tron::D] = PW; DV[tron::L] = -1;
    std::memset(blk, 1, sizeof blk);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            blk[(y + 1) * PW + x + 1] = s.cell[y][x] != tron::EMPTY;
    for (int k = 0; k < N; ++k) {
        head_[k] = (s.y[k] + 1) * PW + s.x[k] + 1;
        alv[k] = s.alive[k];
    }
    if (N == 2) return pick_duel(s);
    return pick_multi(s);
}
