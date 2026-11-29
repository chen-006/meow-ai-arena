"""配对模拟：真实的 ladder / pairing / bt 代码、真实 SQLite 库，只把"跑对局"换成按合成实力抽胜负。

  python -B server/rank/tests/simulate_pairing.py --players 50 --hours 3 --out sim_50.json

流程：清零状态开局（所有玩家 0 局，只有官方 AI 历史）→ 跑 --hours 小时；第 1 小时末 3 位老玩家交新版本
（实力 +300），再来 2 位新玩家（实力取玩家最强附近）。评测机 4 个槽，每局约 0.635 秒（一对镜像局 1.27 秒），
所以每 0.3175 秒完成一对；分数每 60 秒全量重算一次（和线上一样）。
"""
from __future__ import annotations

import argparse
import json
import os
import random
import secrets
import statistics
import sys
import tempfile
import time

sys.path.insert(0, os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", "..")))

from server.rank import bt, ladder, pairing  # noqa: E402
from server.rank import config as cfg  # noqa: E402
from server.rank.db import RankDB  # noqa: E402
from server.rank.official_seed import load_official_roster  # noqa: E402

GAME, SEASON = cfg.DEFAULT_GAME_ID, cfg.DEFAULT_SEASON_ID
PAIR_SEC = 1.27 / 4       # 4 个槽并行，每完成一对镜像局的间隔
SPARRING_TRUE = {"weak": -330.0, "mid": -150.0, "strong": 20.0}


def setup(db: RankDB, n_players: int, rng: random.Random) -> dict[str, float]:
    """建 26 位官方 AI（真实 id，历史对局会自动同步进 results）和 n 位玩家；返回每个版本的真实实力。"""
    now = int(time.time()) - 10
    true: dict[str, float] = {}
    with db.write_tx() as conn:
        for o in load_official_roster():
            bid, vid = o["bot_id"], o["version_id"]
            conn.execute("INSERT INTO bots(id, game_id, user_id, is_official, official_group, name, active_version_id, "
                         "created_at, updated_at) VALUES (?, ?, NULL, 1, ?, ?, ?, ?, ?)",
                         (bid, GAME, o["official_group"], o["name"], vid, now, now))
            conn.execute("INSERT INTO bot_versions(id, bot_id, game_id, version_no, lang, source_gzip, source_bytes, "
                         "source_sha256, state, qualified_at, created_at) VALUES (?, ?, ?, 1, 'cpp17', x'00', 1, ?, "
                         "'active', ?, ?)", (vid, bid, GAME, secrets.token_hex(8), now, now))
            conn.execute("INSERT INTO ratings(game_id, season_id, bot_id, version_id, is_active, is_official, "
                         "updated_at) VALUES (?, ?, ?, ?, 1, 1, ?)", (GAME, SEASON, bid, vid, now))
            true[vid] = SPARRING_TRUE.get(o["slug"], 0.0)
        for i in range(n_players):
            vid = add_version(conn, f"p{i:03d}", rng.gauss(150.0, 220.0), true, now)
            ladder.activate(db, conn, GAME, SEASON, vid, now)
    # 官方 AI 的真实实力 = 只用历史对局算出的分数（与 official_zero_target 同口径）
    pairs = ladder.load_official_h2h()["pairs"]
    players = sorted({v for p in pairs for v in p[:2]} - ladder.SPARRING_VERSIONS)
    fit = bt.fit(players, {(a, b): (w + 0.5 * d, w + d + l) for a, b, w, d, l in pairs})
    center = statistics.mean(fit[v][0] for v in players if v in ladder.HAIXUAN_VERSIONS)
    for v in players:
        true[v] = fit[v][0] - center
    return true


def add_version(conn, name: str, strength: float, true: dict[str, float], now: int) -> str:
    uid, bid = "u_" + name, "b_" + name
    no = conn.execute("SELECT MAX(version_no) FROM bot_versions WHERE bot_id = ?", (bid,)).fetchone()[0]
    if no is None:
        conn.execute("INSERT INTO users(id, nick, nick_key, recovery_hash, session_hash, ip_hash, created_at, "
                     "last_seen_at) VALUES (?, ?, ?, ?, ?, ?, ?, ?)",
                     (uid, name, name, secrets.token_hex(8), secrets.token_hex(8), secrets.token_hex(4), now, now))
        conn.execute("INSERT INTO bots(id, game_id, user_id, is_official, name, created_at, updated_at) "
                     "VALUES (?, ?, ?, 0, ?, ?, ?)", (bid, GAME, uid, name, now, now))
    vid = f"v_{name}_{(no or 0) + 1}"
    conn.execute("INSERT INTO bot_versions(id, bot_id, game_id, version_no, lang, source_gzip, source_bytes, "
                 "source_sha256, state, created_at) VALUES (?, ?, ?, ?, 'cpp17', x'00', 1, ?, 'preflight', ?)",
                 (vid, bid, GAME, (no or 0) + 1, secrets.token_hex(8), now))
    true[vid] = strength
    return vid


class Sim:
    def __init__(self, n_players: int, seed: int):
        self.rng = random.Random(seed)
        self.tmp = tempfile.mkdtemp(prefix="simpair_")
        self.db = RankDB(os.path.join(self.tmp, "rank.sqlite"), self.tmp)
        ladder.migrate(self.db, GAME, SEASON)
        self.true = setup(self.db, n_players, self.rng)
        ladder.refit(self.db, GAME, SEASON)
        self.t = 0.0
        self.next_refit = 60.0
        self.n = 0
        self.log: list[tuple[float, str, str]] = []           # (时间, 玩家, 对手)
        self.refit_sec: list[float] = []

    def step(self) -> None:
        """评测机完成一对：没有排队的就让 ladder 排，领最早的一对，按真实实力抽两局，写 results 和逐局记录。"""
        with self.db.write_tx() as conn:
            ladder.schedule_idle_pairs(self.db, conn, GAME, SEASON, rng=self.rng)
            job = conn.execute("SELECT id, payload_json FROM jobs WHERE status = 'queued' AND job_type = 'ranked_pair' "
                               "ORDER BY created_at, rowid LIMIT 1").fetchone()
            p = json.loads(job["payload_json"])
            va, vb = p["version_a"], p["version_b"]
            conn.execute("UPDATE jobs SET status = 'completed', finished_at = ? WHERE id = ?", (int(time.time()), job["id"]))
            games = []
            for v0, v1 in ((va, vb), (vb, va)):
                r = self.rng.random()
                s0 = 0.5 if r < 0.01 else (1.0 if r < 0.01 + 0.99 * bt.win_prob(self.true[v0], self.true[v1]) else 0.0)
                games.append((v0, v1, s0))
                self.n += 1
                mid = f"m_{self.n:08d}"
                conn.execute("INSERT INTO matches(id, pair_id, game_id, season_id, match_kind, map_id, seed, steps, "
                             "winner_seat, digest, seats_json, worker_id, created_at) VALUES (?, ?, ?, ?, 'ranked', ?, 1, 1, "
                             "?, '', '[]', 'sim', ?)", (mid, p["pair_id"], GAME, SEASON, p["map_id"],
                                                       0 if s0 > 0.75 else (1 if s0 < 0.25 else -1), int(self.t)))
                for seat, (me, opp, sc) in enumerate(((v0, v1, s0), (v1, v0, 1 - s0))):
                    conn.execute("INSERT INTO match_participants(match_id, seat, bot_id, version_id, opp_bot_id, "
                                 "opp_version_id, score, created_at) VALUES (?, ?, '', ?, '', ?, ?, ?)",
                                 (mid, seat, me, opp, sc, int(self.t)))
            ladder.record_games(conn, p["map_id"], games)
        self.log.append((self.t, va, vb))
        self.t += PAIR_SEC
        if self.t >= self.next_refit:
            t0 = time.perf_counter()
            ladder.refit(self.db, GAME, SEASON)
            self.refit_sec.append(time.perf_counter() - t0)
            self.next_refit += 60.0

    def board(self) -> list[dict]:
        with self.db.read_conn() as conn:
            return ladder.get_ranked_entries(conn, GAME, SEASON)

    def submit(self, name: str, strength: float) -> str:
        with self.db.write_tx() as conn:
            vid = add_version(conn, name, strength, self.true, int(time.time()))
            ladder.activate(self.db, conn, GAME, SEASON, vid, int(time.time()))
        return vid


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--players", type=int, default=50)
    ap.add_argument("--hours", type=float, default=3.0)
    ap.add_argument("--seed", type=int, default=20261128)
    ap.add_argument("--out", default="")
    args = ap.parse_args()
    started = time.time()
    sim = Sim(args.players, args.seed)
    first = {e["version_id"]: e for e in sim.board()}
    early = {}                                   # 第 1 分钟、第 10 分钟各排了哪些对（清零那一刻起）
    new_versions: dict[str, dict] = {}
    tracks: dict[str, list] = {}
    hour_marks, cut = [], 3600.0
    top10_by_hour = []
    while sim.t < args.hours * 3600:
        sim.step()
        for m in (60.0, 600.0):
            if m not in early and sim.t >= m:
                early[m] = list(sim.log)
        if not new_versions and sim.t >= 3600:
            board = [e for e in sim.board() if not e["is_official"]]
            for e in sim.rng.sample(board, 3):                                   # 老玩家交新版本，实力 +300
                name = e["bot_id"][2:]
                new_versions[sim.submit(name, sim.true[e["version_id"]] + 300)] = {"kind": "resubmit +300", "at": sim.t}
            best = max(sim.true[e["version_id"]] for e in board)
            for k in range(2):                                                   # 新玩家首次提交，实力接近榜首
                new_versions[sim.submit(f"new{k}", best - 50 * k)] = {"kind": "new player", "at": sim.t}
        if new_versions and int(sim.t) % 60 == 0 and sim.t - int(sim.t) < PAIR_SEC:
            entries = sim.board()
            true_rank = {e["version_id"]: i + 1 for i, e in enumerate(sorted(entries, key=lambda e: -sim.true[e["version_id"]]))}
            for e in entries:
                if e["version_id"] in new_versions:
                    tracks.setdefault(e["version_id"], []).append(
                        (round((sim.t - new_versions[e["version_id"]]["at"]) / 60, 1), e["rank"], true_rank[e["version_id"]], e["games_played"]))
        if sim.t >= cut:
            hour_marks.append(len(sim.log))
            players = [e for e in sim.board() if not e["is_official"]]
            top10_by_hour.append([e["version_id"] for e in sorted(players, key=lambda e: e["rank"])[:10]])
            cut += 3600
    ladder.refit(sim.db, GAME, SEASON)

    def summary(log, hours):
        cnt = {v: 0 for v in first if not first[v]["is_official"]}
        pvp = 0
        for _, a, b in log:
            cnt[a] = cnt.get(a, 0) + 2
            if not b.startswith("v:official:"):
                cnt[b] = cnt.get(b, 0) + 2
                pvp += 1
        vals = sorted(v for k, v in cnt.items() if k in first)
        return {"pairs": len(log), "player_vs_player_share": round(pvp / max(1, len(log)), 3),
                "games_per_player_per_hour": {"min": round(vals[0] / hours, 1), "median": round(statistics.median(vals) / hours, 1),
                                              "max": round(vals[-1] / hours, 1)},
                "players_with_0_games": sum(1 for v in vals if v == 0)}

    def officials_used(log):
        c = {}
        for _, _, b in log:
            if b.startswith("v:official:"):
                c[b.split(":")[-1]] = c.get(b.split(":")[-1], 0) + 2
        return dict(sorted(c.items(), key=lambda kv: -kv[1]))

    per_hour = []
    prev = 0
    for h, mark in enumerate(hour_marks):
        seg = sim.log[prev:mark]
        top = top10_by_hour[h]
        tops = set(top)
        pair_cnt = {}
        for _, a, b in seg:
            if a in tops and b in tops:
                k = pairing.pair_key(a, b)
                pair_cnt[k] = pair_cnt.get(k, 0) + 2
        allp = [pair_cnt.get(pairing.pair_key(a, b), 0) for i, a in enumerate(top) for b in top[i + 1:]]
        cnt = {}
        for _, a, b in seg:
            for v in (a, b):
                if not v.startswith("v:official:"):
                    cnt[v] = cnt.get(v, 0) + 2
        current = [e["version_id"] for e in sim.board() if not e["is_official"]]
        vals = sorted(cnt.get(v, 0) for v in current)
        per_hour.append({"hour": h + 1, "games_per_player": {"min": vals[0], "median": statistics.median(vals), "max": vals[-1]},
                         "players_with_0_games": sum(1 for v in vals if v == 0),
                         "top10_pairwise_games_this_hour": {"min": min(allp), "median": statistics.median(allp), "max": max(allp),
                                                            "pairs_with_0": sum(1 for x in allp if x == 0), "of": len(allp)}})
        prev = mark
    with sim.db.read_conn() as conn:
        recs = ladder.records(conn)
    board = sim.board()
    players = [e for e in board if not e["is_official"]]
    top10 = [e["version_id"] for e in players[:10]]
    res = {
        "players": args.players, "hours": args.hours, "seed": args.seed, "slots": 4, "pair_sec": round(PAIR_SEC, 4),
        "first_minute": {**summary(early[60.0], 1 / 60), "officials_used_games": officials_used(early[60.0])},
        "first_10_minutes": {**summary(early[600.0], 1 / 6), "officials_used_games": officials_used(early[600.0])},
        "per_hour": per_hour,
        "top10_pairwise_games_total": {"min": min(sum(recs.get(pairing.pair_key(a, b), [0, 0, 0])) for i, a in enumerate(top10) for b in top10[i + 1:])},
        "rank_corr_final": round(spearman([e["rating"] for e in players], [sim.true[e["version_id"]] for e in players]), 3),
        "new_versions": {v: {**info, "track_min_rank_truerank_games": tracks.get(v, [])[:12] + tracks.get(v, [])[12::30]}
                         for v, info in new_versions.items()},
        "refit_sec": {"median": round(statistics.median(sim.refit_sec), 3), "max": round(max(sim.refit_sec), 3),
                      "versions": len(board)},
        "wall_sec": round(time.time() - started, 1),
    }
    text = json.dumps(res, ensure_ascii=False, indent=1)
    if args.out:
        with open(args.out, "w", encoding="utf-8") as f:
            f.write(text)
    print(text)


def spearman(xs: list[float], ys: list[float]) -> float:
    def ranks(v):
        order = sorted(range(len(v)), key=lambda i: v[i])
        r = [0.0] * len(v)
        for k, i in enumerate(order):
            r[i] = k
        return r
    return statistics.correlation(ranks(xs), ranks(ys))


if __name__ == "__main__":
    main()
