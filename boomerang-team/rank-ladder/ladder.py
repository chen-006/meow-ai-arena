"""排位赛的数据库胶水：唯一汇总表 results、计分、排期、榜单与交手查询。

规则全文见 docs/排位规则_开源说明.md；评分数学在 bt.py，配对规则在 pairing.py。
- 计分只用"现役版本之间"的对局（每个账号一个现役版本 + 官方 AI）；旧版本退役后它的对局不再计入任何人。
- 局数、战绩、直接交手、交手矩阵全部来自 results 表，且都经过同一个查询函数 records()。
- 逐局记录（matches）只用于展示和回放，按时间清理，与计分无关。
"""
from __future__ import annotations

from contextlib import nullcontext
from functools import lru_cache
import json
import math
import os
import random
import secrets
import sqlite3
import time
from typing import Any, Iterable

from . import bt, pairing, public_play
from . import config as cfg
from .bot_names import display_bot_name
from .errors import ACTIVE_BOT_SQL, public_github
from .official_seed import ROSTER13, SPARRING, load_official_h2h

_rng = random.SystemRandom()
QUEUE_PAIRS = 4            # 一次排几对空闲局（只为摊薄读表开销，不影响谁和谁打）
SAME_IP_DAYS = 30          # 同来源：同一账号，或近 30 天用过同一 IP 的账号互不配对
SPARRING_VERSIONS = {f"v:official:{slug}" for slug, *_ in SPARRING}
HAIXUAN_VERSIONS = {f"v:official:{slug}" for slug, *_ in ROSTER13}


# ============================================================================
# 1. 唯一汇总表 results 与迁移
# ============================================================================

RESULTS_SQL = """
CREATE TABLE IF NOT EXISTS results (
  version_a TEXT NOT NULL,             -- 规范顺序：version_a < version_b
  version_b TEXT NOT NULL,
  map       TEXT NOT NULL,             -- 地图 id；'*' = 来源没有分图（官方 AI 历史对局、旧版压实汇总）
  a_wins    INTEGER NOT NULL DEFAULT 0,
  draws     INTEGER NOT NULL DEFAULT 0,
  b_wins    INTEGER NOT NULL DEFAULT 0,
  PRIMARY KEY (version_a, version_b, map)
) WITHOUT ROWID;
CREATE INDEX IF NOT EXISTS idx_results_b ON results(version_b);
"""

# 旧版（Active-HBT）留下的汇总表、触发器和视图：新规则不用，迁移时删掉。
_LEGACY_TABLES = ("raw_pair_results", "pair_map_counts", "idle_job_hours", "version_opp_stats",
                  "idle_pair_coverage", "idle_coverage_turn", "idle_top_eligibility", "compacted_pair_stats")


def ensure_schema(conn: sqlite3.Connection) -> None:
    """建 results 表、删旧版汇总表；每次启动把官方 AI 历史对局同步进 results。"""
    for statement in RESULTS_SQL.split(";"):
        if statement.strip():
            conn.execute(statement)
    for (name,) in conn.execute(
        "SELECT name FROM sqlite_master WHERE type = 'trigger' AND "
        "(name LIKE 'raw_pair_%' OR name LIKE 'idle_hour_%' OR name = 'pair_map_count_add')"
    ).fetchall():
        conn.execute(f"DROP TRIGGER IF EXISTS {name}")
    conn.execute("DROP VIEW IF EXISTS valid_match_pair_result")
    conn.execute("DROP INDEX IF EXISTS idx_matches_compact_due")   # 旧版压实用的索引，清理改用 idx_matches_prune
    for table in _LEGACY_TABLES:
        conn.execute(f"DROP TABLE IF EXISTS {table}")
    sync_official_history(conn)


def sync_official_history(conn: sqlite3.Connection) -> None:
    """官方 AI 之间的历史 1v1（official_h2h.json）写成 map='*' 的格子，文件更新后重启即生效。"""
    conn.execute("DELETE FROM results WHERE map = '*' AND version_a LIKE 'v:official:%' AND version_b LIKE 'v:official:%'")
    rows = []
    for va, vb, w, d, l in load_official_h2h()["pairs"]:
        rows.append((va, vb, "*", w, d, l) if va < vb else (vb, va, "*", l, d, w))
    conn.executemany(
        """INSERT INTO results VALUES (?, ?, ?, ?, ?, ?) ON CONFLICT DO UPDATE SET
           a_wins = a_wins + excluded.a_wins, draws = draws + excluded.draws, b_wins = b_wins + excluded.b_wins""",
        rows,
    )


def migrate(db: Any, game_id: str, season_id: str) -> None:
    """一次性清零（meta rules_v6_reset）：清空全部对局数据，所有现役版本从零开始。

    清掉：逐局记录、汇总表（官方 AI 历史对局除外）、分数与实力曲线、排位任务；
    回放与私密日志目录改名为 *.pre-reset2-<时间戳>（试打的回放也在里面，一并作废）。
    保留：账号、Bot、各版本源码与版本记录（回滚要用）、讨论版、官方 AI 与 official_h2h.json。
    旧规则下还在定级的版本：现役的直接转正，其余作废。
    """
    with db.write_tx() as conn:
        if conn.execute("SELECT 1 FROM meta WHERE k = 'rules_v6_reset'").fetchone():
            return
        now = int(time.time())
        conn.execute("DELETE FROM match_participants")
        conn.execute("DELETE FROM matches")
        conn.execute("UPDATE match_totals SET total = 0")
        conn.execute("DELETE FROM results WHERE map != '*' OR version_a NOT LIKE 'v:official:%'"
                     " OR version_b NOT LIKE 'v:official:%'")
        conn.execute("DELETE FROM rating_snapshots")
        conn.execute("DELETE FROM jobs WHERE job_type IN ('placement_pair', 'ranked_pair', 'bg_refine_pair')")
        conn.execute("UPDATE workers SET active_jobs = (SELECT COUNT(*) FROM jobs WHERE worker_id = workers.id "
                     "AND status IN ('leased', 'running'))")
        conn.execute(
            """UPDATE ratings SET bt_rating = 0, bt_se = ?, ci95_low = ?, ci95_high = ?, games_played = 0,
               wins = 0, draws = 0, losses = 0, faults_total = 0, p99_step_ms = 0, max_step_ms = 0, updated_at = ?""",
            (cfg.PRIOR_SD, -1.96 * cfg.PRIOR_SD, 1.96 * cfg.PRIOR_SD, now),
        )
        conn.execute("""UPDATE bot_versions SET state = 'active', qualified_at = COALESCE(qualified_at, ?),
                        activated_at = COALESCE(activated_at, ?)
                        WHERE state = 'placing' AND id IN (SELECT active_version_id FROM bots)""", (now, now))
        conn.execute("UPDATE bot_versions SET state = 'cancelled' WHERE state = 'placing'")
        conn.execute("INSERT INTO meta(k, v) VALUES ('rules_v6_reset', ?)", (str(now),))
    refit(db, game_id, season_id)
    # 回放与私密日志：整个目录改名搁到一边（瞬间完成；确认上线无误后由运维删掉），再建空目录
    for folder in (db.replays_dir, db.private_logs_dir):
        if os.path.isdir(folder):
            os.replace(folder, f"{folder}.pre-reset2-{now}")
        os.makedirs(folder, exist_ok=True)


def record_games(conn: sqlite3.Connection, map_id: str, games: list[tuple[str, str, float]]) -> None:
    """把一对镜像局里的有效对局计入 results：games = [(座位 0 版本, 座位 1 版本, 座位 0 得分)]。"""
    for v0, v1, s0 in games:
        if v0 == v1:
            continue
        a, b, sa = (v0, v1, s0) if v0 < v1 else (v1, v0, 1.0 - s0)
        conn.execute(
            """INSERT INTO results VALUES (?, ?, ?, ?, ?, ?) ON CONFLICT DO UPDATE SET
               a_wins = a_wins + excluded.a_wins, draws = draws + excluded.draws, b_wins = b_wins + excluded.b_wins""",
            (a, b, map_id, int(sa > 0.75), int(0.25 <= sa <= 0.75), int(sa < 0.25)),
        )


# ============================================================================
# 2. 唯一的战绩查询
# ============================================================================

def records(
    conn: sqlite3.Connection, versions: Iterable[str] | None = None, *, by_map: bool = False,
) -> dict[tuple, list[int]]:
    """全站唯一的战绩查询：{(a, b): [a 胜, 平, b 胜]}，a < b，各图合计（by_map 时键为 (a, b, 图)）。

    versions 给定时只取至少一方在其中的格子。
    """
    sql = "SELECT version_a, version_b, map, a_wins, draws, b_wins FROM results"
    params: tuple = ()
    if versions is not None:
        ids = json.dumps(sorted(set(versions)))
        sql += (" WHERE version_a IN (SELECT value FROM json_each(?))"
                " OR version_b IN (SELECT value FROM json_each(?))")
        params = (ids, ids)
    out: dict[tuple, list[int]] = {}
    for a, b, m, w, d, l in conn.execute(sql, params):
        acc = out.setdefault((a, b, m) if by_map else (a, b), [0, 0, 0])
        acc[0] += w
        acc[1] += d
        acc[2] += l
    return out


def oriented(rec: list[int], me_first: bool) -> tuple[int, int, int]:
    """把 [a 胜, 平, b 胜] 换成"我方"视角的 (胜, 平, 负)。"""
    return (rec[0], rec[1], rec[2]) if me_first else (rec[2], rec[1], rec[0])


def _wdl_dict(w: int, d: int, l: int) -> dict[str, Any]:
    g = w + d + l
    return {"games": g, "wins": w, "draws": d, "losses": l,
            "win_rate": round((w + 0.5 * d) / g * 100.0, 1) if g else None}


# ============================================================================
# 3. 现役版本与评分
# ============================================================================

_CURRENT_SQL = f"""
    SELECT b.id AS bot_id, b.name AS bot_name, b.user_id, b.is_official, b.official_group, b.official_meta_json,
           v.id AS version_id, v.version_no, v.lang, v.source_sha256, v.is_public_source,
           u.nick AS author_nick, u.github_id, u.github_login, u.github_avatar_url,
           r.bt_rating, r.bt_se, r.p99_step_ms, r.max_step_ms, r.updated_at
    FROM bots b
    JOIN bot_versions v ON v.id = b.active_version_id
    LEFT JOIN users u ON u.id = b.user_id
    LEFT JOIN ratings r ON r.version_id = v.id AND r.game_id = ? AND r.season_id = ?
    WHERE b.game_id = ? AND {ACTIVE_BOT_SQL} AND v.state = 'active'
"""


def current_versions(conn: sqlite3.Connection, game_id: str, season_id: str) -> list[dict[str, Any]]:
    """全部现役版本：每个可见账号的出战版本 + 官方 AI。"""
    out = []
    for row in conn.execute(_CURRENT_SQL, (game_id, season_id, game_id)):
        e = dict(row)
        e["rating"] = float(e["bt_rating"] if e["bt_rating"] is not None else 0.0)
        out.append(e)
    return out


@lru_cache(maxsize=1)
def official_zero_target() -> float:
    """刻度零点：23 位模型官方 AI（不含 3 个陪练）的平均分要等于这个数。

    它只由官方 AI 历史 1v1 对局决定：单独拟合这些对局，把 13 位第 11 集海选版的平均定为 0
    （第 11 集 1v1 榜的零点就是这样定的），再取 23 位的平均。
    """
    pairs = load_official_h2h()["pairs"]
    players = sorted({v for p in pairs for v in p[:2]} - SPARRING_VERSIONS)
    if not players:
        return 0.0
    fitted = bt.fit(players, {(a, b): (w + 0.5 * d, w + d + l) for a, b, w, d, l in pairs})
    haixuan = [fitted[v][0] for v in players if v in HAIXUAN_VERSIONS]
    center = sum(haixuan) / len(haixuan) if haixuan else 0.0
    return sum(fitted[v][0] - center for v in players) / len(players)


def refit(db: Any, game_id: str, season_id: str, *, connection: sqlite3.Connection | None = None) -> dict[str, Any]:
    """用全部现役版本之间的对局重算 BT 分数与标准误，整体平移到官方刻度，写回 ratings。"""
    started = time.monotonic()
    with (db.read_conn() if connection is None else nullcontext(connection)) as conn:
        current = current_versions(conn, game_id, season_id)
        ids = [e["version_id"] for e in current]
        idset = set(ids)
        cells = {k: v for k, v in records(conn).items() if k[0] in idset and k[1] in idset}
        steps = _recent_step_ms(conn, [e["version_id"] for e in current if not e["is_official"]])
    if not ids:
        return {"updated": 0}
    games = {k: (w + 0.5 * d, w + d + l) for k, (w, d, l) in cells.items()}
    mean_old = sum(e["rating"] for e in current) / len(current)
    models = [v for v in ids if v.startswith("v:official:") and v not in SPARRING_VERSIONS]
    fitted = bt.fit(ids, games, init={e["version_id"]: e["rating"] - mean_old for e in current}, anchor=models)

    shift = official_zero_target() - sum(fitted[v][0] for v in models) / len(models) if models else 0.0
    totals = {v: [0, 0, 0] for v in ids}
    for (a, b), rec in cells.items():
        for v, me_first in ((a, True), (b, False)):
            for k, x in enumerate(oriented(rec, me_first)):
                totals[v][k] += x

    now = int(time.time())
    rows, snaps = [], []
    for e in current:
        vid = e["version_id"]
        rating, se = round(fitted[vid][0] + shift, 2), round(fitted[vid][1], 2)
        w, d, l = totals[vid]
        p99, slowest = steps.get(vid, (e["p99_step_ms"] or 0.0, e["max_step_ms"] or 0.0))
        rows.append((rating, se, round(rating - 1.96 * se, 2), round(rating + 1.96 * se, 2),
                     w + d + l, w, d, l, p99, slowest, now, game_id, season_id, vid))
        snaps.append((game_id, season_id, e["bot_id"], vid, rating, se, rows[-1][2], rows[-1][3], w + d + l, now))
    with (db.write_tx() if connection is None else nullcontext(connection)) as conn:
        conn.executemany(
            """UPDATE ratings SET bt_rating = ?, bt_se = ?, ci95_low = ?, ci95_high = ?, games_played = ?,
               wins = ?, draws = ?, losses = ?, p99_step_ms = ?, max_step_ms = ?, updated_at = ?
               WHERE game_id = ? AND season_id = ? AND version_id = ?""",
            rows,
        )
        written = _write_snapshots(conn, snaps)
    return {"updated": len(rows), "pairs": len(cells), "shift": round(shift, 2),
            "snapshots": written, "sec": round(time.monotonic() - started, 3)}


def _write_snapshots(conn: sqlite3.Connection, snaps: list[tuple]) -> int:
    """实力曲线：局数比上一个点多 5%（至少 2 局）或分数变化 ≥ 8 分时记一个点。"""
    last = {
        row[0]: (row[1], row[2]) for row in conn.execute(
            """SELECT s.version_id, s.games_played, s.bt_rating FROM rating_snapshots s
               JOIN (SELECT version_id, MAX(id) AS id FROM rating_snapshots GROUP BY version_id) t ON t.id = s.id"""
        )
    }
    due = [s for s in snaps if s[8] > 0 and (
        s[3] not in last or s[8] - last[s[3]][0] >= max(2, last[s[3]][0] // 20) or abs(s[4] - last[s[3]][1]) >= 8.0
    )]
    conn.executemany(
        """INSERT INTO rating_snapshots(game_id, season_id, bot_id, version_id, bt_rating, bt_se,
           ci95_low, ci95_high, games_played, ts) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)""",
        due,
    )
    return len(due)


def _recent_step_ms(conn: sqlite3.Connection, version_ids: list[str]) -> dict[str, tuple[float, float]]:
    """非评分信息：最近 100 局里每局 p99 单步耗时的 95 分位，和最近 100 局的最慢一步。"""
    out = {}
    for vid in version_ids:
        rows = conn.execute(
            """SELECT p99_step_ms, max_step_ms FROM match_participants WHERE version_id = ? AND p99_step_ms > 0
               ORDER BY created_at DESC, match_id DESC LIMIT 100""", (vid,),
        ).fetchall()
        if rows:
            p99s = sorted(float(r[0]) for r in rows)
            out[vid] = (round(p99s[min(len(p99s) - 1, math.ceil(len(p99s) * 0.95) - 1)], 2),
                        round(max(float(r[1]) for r in rows), 2))
    return out


# ============================================================================
# 4. 配对与排期
# ============================================================================

def _ip_sets(conn: sqlite3.Connection, user_ids: Iterable[str]) -> dict[str, set[str]]:
    """每个账号近 SAME_IP_DAYS 天用过的 IP（哈希）。"""
    ids = json.dumps(sorted({u for u in user_ids if u}))
    out: dict[str, set[str]] = {}
    for uid, ip in conn.execute(
        "SELECT user_id, ip_hash FROM user_recent_ips WHERE user_id IN (SELECT value FROM json_each(?)) "
        "AND last_seen_at >= ?", (ids, int(time.time()) - SAME_IP_DAYS * 86400),
    ):
        out.setdefault(uid, set()).add(ip)
    return out


def may_meet(a: dict[str, Any], b: dict[str, Any], ips: dict[str, set[str]]) -> bool:
    """能否配对：不和自己打、官方 AI 之间不打、同来源（同账号或近 30 天同 IP）的玩家不打。"""
    if a["bot_id"] == b["bot_id"] or (a["is_official"] and b["is_official"]):
        return False
    if a["is_official"] or b["is_official"]:
        return True
    if a["user_id"] == b["user_id"]:
        return False
    return not (ips.get(a["user_id"], set()) & ips.get(b["user_id"], set()))


def _inflight(conn: sqlite3.Connection, game_id: str, season_id: str) -> list[tuple[str, str, str]]:
    """排队中和正在打的配对：[(版本 a, 版本 b, 地图)]。"""
    return [tuple(r) for r in conn.execute(
        """SELECT json_extract(payload_json, '$.version_a'), json_extract(payload_json, '$.version_b'),
                  json_extract(payload_json, '$.map_id')
           FROM jobs WHERE game_id = ? AND season_id = ? AND status IN ('queued', 'leased', 'running')
             AND job_type = 'ranked_pair'""", (game_id, season_id),
    )]


def _map_choice(conn: sqlite3.Connection, game_id: str, a: str, b: str,
                inflight: list[tuple], rng: random.Random) -> str:
    """这对打得最少的地图（含排队中的），平手随机。"""
    key = pairing.pair_key(a, b)
    played: dict[str, int] = {}
    for (x, y, m), rec in records(conn, [a], by_map=True).items():
        if (x, y) == key:
            played[m] = played.get(m, 0) + sum(rec)
    for x, y, m in inflight:
        if pairing.pair_key(x, y) == key:
            played[m] = played.get(m, 0) + 2
    return pairing.pick_map([m["id"] for m in cfg.GAMES[game_id]["maps"]], played, rng)


def _enqueue_pair(db: Any, conn: sqlite3.Connection, game_id: str, season_id: str,
                  a: dict[str, Any], b: dict[str, Any], map_id: str) -> str:
    """排一对镜像局（同图同种子、左右各一局）。"""
    return db.enqueue_job(
        conn, game_id, season_id, "ranked_pair", cfg.PRIORITY_IDLE,
        {
            "plan": 5, "source": "idle", "pair_id": "pair_" + secrets.token_hex(8),
            "match_kind": "ranked", "mode": 0, "map_id": map_id,
            "seed": secrets.randbelow(2_000_000_000) + 1,
            "bot_a": a["bot_id"], "version_a": a["version_id"], "lang_a": a["lang"], "sha_a": a["source_sha256"],
            "name_a": display_bot_name(a["bot_name"], bool(a["is_official"])),
            "bot_b": b["bot_id"], "version_b": b["version_id"], "lang_b": b["lang"], "sha_b": b["source_sha256"],
            "name_b": display_bot_name(b["bot_name"], bool(b["is_official"])),
        },
        target_version_id=a["version_id"],
    )


def _last_played(conn: sqlite3.Connection, version_ids: list[str]) -> dict[str, float]:
    """每个版本最近一次上场的先后（match_participants 的 rowid，越大越近；没打过 = 0）。"""
    out = {}
    for vid in version_ids:
        row = conn.execute("SELECT rowid FROM match_participants WHERE version_id = ? "
                           "ORDER BY created_at DESC, rowid DESC LIMIT 1", (vid,)).fetchone()
        out[vid] = float(row[0]) if row else 0.0
    return out


def schedule_idle_pairs(db: Any, conn: sqlite3.Connection, game_id: str, season_id: str,
                        rng: random.Random = _rng) -> int:
    """评测机没活时排几对：最久没上场的玩家，对榜上邻居里和他打得最少的那位。返回排了几对。"""
    if not cfg.IDLE_MATCHES or conn.execute(
        "SELECT 1 FROM jobs WHERE game_id = ? AND season_id = ? AND status = 'queued' AND job_type = 'ranked_pair'",
        (game_id, season_id),
    ).fetchone():
        return 0
    pool = sorted(current_versions(conn, game_id, season_id), key=lambda e: (-e["rating"], e["version_id"]))
    by_id = {e["version_id"]: e for e in pool}
    players = [v for v, e in by_id.items() if not e["is_official"]]
    if not players:
        return 0
    ips = _ip_sets(conn, (e["user_id"] for e in pool))
    order = [e["version_id"] for e in pool]
    games = {k: sum(rec) for k, rec in records(conn, players).items()}
    last = _last_played(conn, players)
    inflight = _inflight(conn, game_id, season_id)
    busy = len(last) + 1e12                  # 正在打或排着队的，当作刚上过场
    for a, b, _ in inflight:
        games[pairing.pair_key(a, b)] = games.get(pairing.pair_key(a, b), 0) + 2
        last[a] = last[b] = busy
    queued = 0
    for _ in range(QUEUE_PAIRS):
        pick = pairing.pick_pair(players, order, last, games, lambda x, y: may_meet(by_id[x], by_id[y], ips), rng)
        if pick is None:
            break
        a, b = by_id[pick[0]], by_id[pick[1]]   # 玩家放 a 位（target_version_id 指向玩家）
        map_id = _map_choice(conn, game_id, a["version_id"], b["version_id"], inflight, rng)
        _enqueue_pair(db, conn, game_id, season_id, a, b, map_id)
        inflight.append((a["version_id"], b["version_id"], map_id))
        key = pairing.pair_key(*pick)
        games[key] = games.get(key, 0) + 2
        busy += 1
        last[pick[0]] = last[pick[1]] = busy
        queued += 1
    return queued


# ============================================================================
# 5. 新版本：过体检直接成为现役，进同一个配对池
# ============================================================================

def prior_rating(conn: sqlite3.Connection, game_id: str, season_id: str, bot_id: str) -> float:
    """新版本的起始分（只用于下一次重算前的配对）：本人当前版本的分数；第一次提交取玩家平均分。"""
    row = conn.execute(
        """SELECT r.bt_rating FROM bots b JOIN ratings r ON r.version_id = b.active_version_id
           AND r.game_id = ? AND r.season_id = ? WHERE b.id = ?""", (game_id, season_id, bot_id),
    ).fetchone()
    if row and row[0] is not None:
        return float(row[0])
    players = [e["rating"] for e in current_versions(conn, game_id, season_id) if not e["is_official"]]
    return sum(players) / len(players) if players else official_zero_target()


def activate(db: Any, conn: sqlite3.Connection, game_id: str, season_id: str, version_id: str, now: int) -> None:
    """过了编译体检或回滚：version_id 成为本账号的现役版本（之前的退役），直接进配对池。"""
    bot_id = conn.execute("SELECT bot_id FROM bot_versions WHERE id = ?", (version_id,)).fetchone()[0]
    prior = round(prior_rating(conn, game_id, season_id, bot_id), 2)
    conn.execute(
        """INSERT INTO ratings(game_id, season_id, bot_id, version_id, is_active, is_official, bt_rating, bt_se,
           ci95_low, ci95_high, updated_at) VALUES (?, ?, ?, ?, 1, 0, ?, ?, ?, ?, ?)
           ON CONFLICT DO UPDATE SET is_active = 1, bt_rating = excluded.bt_rating, bt_se = excluded.bt_se""",
        (game_id, season_id, bot_id, version_id, prior, cfg.PRIOR_SD,
         prior - 1.96 * cfg.PRIOR_SD, prior + 1.96 * cfg.PRIOR_SD, now),
    )
    conn.execute("""UPDATE bot_versions SET state = 'active', qualified_at = COALESCE(qualified_at, ?),
                    activated_at = ? WHERE id = ?""", (now, now, version_id))
    previous = conn.execute("SELECT active_version_id FROM bots WHERE id = ?", (bot_id,)).fetchone()[0]
    conn.execute("UPDATE bots SET active_version_id = ?, updated_at = ? WHERE id = ?", (version_id, now, bot_id))
    if previous and previous != version_id:
        # 旧版本退役：对局保留但不再计分，取消涉及它的排队配对
        conn.execute("UPDATE bot_versions SET state = 'superseded' WHERE id = ? AND state = 'active'", (previous,))
        conn.execute("UPDATE ratings SET is_active = 0 WHERE version_id = ?", (previous,))
        conn.execute(
            """UPDATE jobs SET status = 'cancelled', finished_at = ?
               WHERE game_id = ? AND season_id = ? AND status = 'queued' AND job_type = 'ranked_pair'
                 AND (json_extract(payload_json, '$.version_a') = ? OR json_extract(payload_json, '$.version_b') = ?)""",
            (now, game_id, season_id, previous, previous),
        )
    public_play.ensure_wasm_job(db, conn, bot_id)


def online_games_total(conn: sqlite3.Connection) -> int:
    """全站累计线上对局数（results 里除官方 AI 之间历史对局以外的全部局）。"""
    return int(conn.execute(
        """SELECT COALESCE(SUM(a_wins + draws + b_wins), 0) FROM results
           WHERE NOT (map = '*' AND version_a LIKE 'v:official:%' AND version_b LIKE 'v:official:%')"""
    ).fetchone()[0])


def cancel_pending_versions(db: Any, conn: sqlite3.Connection, bot_id: str, now: int) -> None:
    """取消本账号还没走完编译体检的草稿版本（只留最新提交的那个）。"""
    for draft in conn.execute(
        "SELECT id FROM bot_versions WHERE bot_id = ? AND state IN ('queued', 'compiling', 'preflight')", (bot_id,),
    ).fetchall():
        conn.execute("UPDATE bot_versions SET state = 'cancelled' WHERE id = ?", (draft["id"],))
        db.cancel_version_jobs(conn, draft["id"], now)


# ============================================================================
# 6. 榜单、档案与交手矩阵（全部读 records()）
# ============================================================================

def get_ranked_entries(conn: sqlite3.Connection, game_id: str = cfg.DEFAULT_GAME_ID,
                       season_id: str = cfg.DEFAULT_SEASON_ID) -> list[dict[str, Any]]:
    """榜单：全部现役版本按分数排名次。"""
    current = current_versions(conn, game_id, season_id)
    ids = {e["version_id"] for e in current}
    online = {v: [0, 0, 0] for v in ids}
    history = {v: 0 for v in ids}
    for (a, b), rec in records(conn, ids).items():
        for v, other, me_first in ((a, b, True), (b, a, False)):
            if v not in ids or other not in ids:
                continue
            if v.startswith("v:official:") and other.startswith("v:official:"):
                history[v] += sum(rec)       # 官方 AI 之间只有历史对局
            else:
                for k, x in enumerate(oriented(rec, me_first)):
                    online[v][k] += x
    ranked = sorted(current, key=lambda e: (-e["rating"], e["version_id"]))
    out = []
    for idx, e in enumerate(ranked, start=1):
        vid = e["version_id"]
        meta = json.loads(e["official_meta_json"]) if e["official_meta_json"] else {}
        off = bool(e["is_official"])
        w, d, l = online[vid]
        out.append({
            "rank": idx,
            "total": len(ranked),
            "bot_id": e["bot_id"], "user_id": e["user_id"], "version_id": vid, "version_no": int(e["version_no"]),
            "name": display_bot_name(e["bot_name"], off),
            "author_nick": "官方 AI" if off else (e["author_nick"] or "匿名"),
            "is_official": off, "official_group": e["official_group"],
            "avatar": meta.get("avatar") if off else e["github_avatar_url"],
            **public_github(e),
            "color": meta.get("color") if off else None,
            "lang": e["lang"],
            "rating": round(e["rating"], 1),
            "se": round(float(e["bt_se"] if e["bt_se"] is not None else cfg.PRIOR_SD), 1),
            "games_played": w + d + l, "wins": w, "draws": d, "losses": l,
            "history_games": history[vid],
            "is_public_source": bool(e["is_public_source"] or off),
            "p99_step_ms": round(float(e["p99_step_ms"] or 0.0), 2),
            "max_step_ms": round(float(e["max_step_ms"] or 0.0), 2),
            "updated_at": int(e["updated_at"] or 0),
        })
    return out


def _version_labels(conn: sqlite3.Connection, version_ids: Iterable[str]) -> dict[str, sqlite3.Row]:
    ids = json.dumps(sorted(set(version_ids)))
    return {r["id"]: r for r in conn.execute(
        """SELECT v.id, v.version_no, v.state, b.id AS bot_id, b.name, b.is_official, b.official_group
           FROM bot_versions v JOIN bots b ON b.id = v.bot_id WHERE v.id IN (SELECT value FROM json_each(?))""",
        (ids,),
    )}


def version_records(conn: sqlite3.Connection, version_id: str | None,
                    entries: list[dict[str, Any]]) -> dict[str, Any]:
    """档案页：直接交手（对方现役版本，计分）、对旧版本（不计分）、总战绩（仅供参考）。"""
    if not version_id:
        return {"head_to_head": [], "vs_retired": [], "overall": _wdl_dict(0, 0, 0)}
    by_vid = {e["version_id"]: e for e in entries}
    me = by_vid.get(version_id)
    cells = {}
    for (a, b), rec in records(conn, [version_id]).items():
        other = b if a == version_id else a
        cells[other] = oriented(rec, a == version_id)
    labels = _version_labels(conn, [v for v in cells if v not in by_vid])
    h2h, retired, total = [], [], [0, 0, 0]
    for other, (w, d, l) in sorted(cells.items(), key=lambda kv: (-sum(kv[1]), kv[0])):
        for k, x in enumerate((w, d, l)):
            total[k] += x
        opp = by_vid.get(other)
        if opp is not None:
            expected = round(bt.win_prob(me["rating"], opp["rating"]) * 100.0, 1) if me else None
            h2h.append({
                "opp_bot_id": opp["bot_id"], "opp_version_id": other, "opp_version_no": opp["version_no"],
                "opp_name": opp["name"], "opp_is_official": opp["is_official"],
                "opp_official_group": opp["official_group"], "opp_rank": opp["rank"],
                "opp_rating": opp["rating"], "opp_se": opp["se"], "opp_avatar": opp["avatar"],
                "opp_author_nick": opp["author_nick"], "opp_github_avatar_url": opp.get("github_avatar_url"),
                **_wdl_dict(w, d, l), "expected_win_rate": expected,
            })
        elif other in labels:
            lab = labels[other]
            retired.append({
                "opp_bot_id": lab["bot_id"], "opp_version_id": other, "opp_version_no": int(lab["version_no"]),
                "opp_name": display_bot_name(lab["name"], bool(lab["is_official"])),
                "opp_is_official": bool(lab["is_official"]), **_wdl_dict(w, d, l),
            })
    return {"head_to_head": h2h, "vs_retired": retired, "overall": _wdl_dict(*total)}


def sum_wdl(rows: Iterable[dict[str, Any]]) -> dict[str, Any]:
    """把若干行战绩加总成一行 {games, wins, draws, losses, win_rate}。"""
    w = d = l = 0
    for r in rows:
        w, d, l = w + r["wins"], d + r["draws"], l + r["losses"]
    return _wdl_dict(w, d, l)


def by_opponent_bot(rows: list[dict[str, Any]]) -> list[dict[str, Any]]:
    """按对手账号合并（同一对手的多个版本合成一行），局数多的在前。"""
    merged: dict[str, dict[str, Any]] = {}
    for r in rows:
        m = merged.setdefault(r["opp_bot_id"], {"opp_bot_id": r["opp_bot_id"], "opp_name": r["opp_name"],
                                               "opp_is_official": r["opp_is_official"], "wins": 0, "draws": 0, "losses": 0})
        for k in ("wins", "draws", "losses"):
            m[k] += r[k]
    out = [{**m, **_wdl_dict(m["wins"], m["draws"], m["losses"])} for m in merged.values()]
    return sorted(out, key=lambda r: (-r["games"], r["opp_bot_id"]))


def version_totals(conn: sqlite3.Connection, version_ids: list[str]) -> dict[str, int]:
    """每个版本在 results 里的总局数（不论对手是否现役）。"""
    out = {v: 0 for v in version_ids}
    for (a, b), rec in records(conn, version_ids).items():
        for v in (a, b):
            if v in out:
                out[v] += sum(rec)
    return out


def games_count(conn: sqlite3.Connection, versions: list[str], opp_versions: list[str] | None = None) -> int:
    """results 里的局数：versions 一方的全部局（给定 opp_versions 时只数和这些版本的局）。"""
    mine, opps = set(versions), set(opp_versions or ())
    total = 0
    for (a, b), rec in records(conn, mine).items():
        if opp_versions is None or (a in mine and b in opps) or (b in mine and a in opps):
            total += sum(rec)
    return total


def get_head_to_head_matrix(
    conn: sqlite3.Connection, game_id: str = cfg.DEFAULT_GAME_ID, season_id: str = cfg.DEFAULT_SEASON_ID, *,
    top: int = 10, bot_id: str | None = None, radius: int = 4, ranked_entries: list[dict[str, Any]] | None = None,
) -> dict[str, Any]:
    """交手矩阵：前 N 名，或某位选手上下各 radius 名之间，两两的直接交手（格子 (i,j) 恰是 (j,i) 的转置）。"""
    entries = ranked_entries or get_ranked_entries(conn, game_id, season_id)
    pos = next((i for i, e in enumerate(entries) if e["bot_id"] == bot_id), None) if bot_id else None
    if pos is None:
        selected = entries[: max(2, min(20, int(top)))]
    else:
        rad = max(1, min(8, int(radius)))
        lo = max(0, min(pos - rad, len(entries) - (2 * rad + 1)))
        selected = entries[lo: lo + 2 * rad + 1]
    vids = [e["version_id"] for e in selected]
    sel = set(vids)
    cells_db = {k: v for k, v in records(conn, sel).items() if k[0] in sel and k[1] in sel}
    cells = []
    for ei in selected:
        row = []
        for ej in selected:
            if ei is ej:
                row.append(None)
                continue
            key = pairing.pair_key(ei["version_id"], ej["version_id"])
            w, d, l = oriented(cells_db.get(key, [0, 0, 0]), key[0] == ei["version_id"])
            source = "official_history" if ei["is_official"] and ej["is_official"] else "online"
            row.append({**_wdl_dict(w, d, l), "source": source})
        cells.append(row)
    keep = ("rank", "bot_id", "version_id", "version_no", "name", "is_official", "official_group", "avatar",
            "author_nick", "github_avatar_url", "rating", "se")
    return {"game_id": game_id, "season_id": season_id, "scope": "active_versions", "focus_bot_id": bot_id,
            "entrants": [{k: e.get(k) for k in keep} for e in selected], "cells": cells}


def enrich_match_seats(conn: sqlite3.Connection, game_id: str, season_id: str,
                       seats: list[dict[str, Any]]) -> list[dict[str, Any]]:
    """对局页：给每个座位补上当时出战的版本号、该版本分数，以及这个账号现在的名次。"""
    by_bot = {e["bot_id"]: e for e in get_ranked_entries(conn, game_id, season_id)}
    labels = _version_labels(conn, [s["version_id"] for s in seats if s.get("version_id")])
    ratings = {r[0]: (r[1], r[2]) for r in conn.execute(
        "SELECT version_id, bt_rating, bt_se FROM ratings WHERE version_id IN (SELECT value FROM json_each(?))",
        (json.dumps(list(labels)),),
    )}
    out = []
    for raw in seats:
        s = dict(raw)
        lab = labels.get(s.get("version_id"))
        if lab is not None:
            s["version_no"] = int(lab["version_no"])
            s["version_state"] = lab["state"]
            s["current_name"] = display_bot_name(lab["name"], bool(lab["is_official"]))
            s["is_official"] = bool(lab["is_official"])
            s["official_group"] = lab["official_group"]
            r = ratings.get(lab["id"])
            s["version_rating"] = round(float(r[0]), 1) if r else None
            s["version_se"] = round(float(r[1]), 1) if r else None
        info = by_bot.get(s.get("bot_id"))
        s["is_active_version"] = bool(info and info["version_id"] == s.get("version_id"))
        if info is not None:
            for k in ("rank", "rating", "se", "avatar", "author_nick", "official_group", "github_avatar_url"):
                s[k] = info.get(k)
        out.append(s)
    return out
