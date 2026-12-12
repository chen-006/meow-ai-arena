"""Verify one local Duet Arena contest game and export a standalone replay."""

import argparse
import base64
import gzip
import hashlib
from html import escape
import json
from pathlib import Path
import re
import subprocess
import sys


VIEWER = Path(__file__).resolve().parent
LEVELS = {"ringer": "单人战", "duet": "双人战", "relay": "连战"}
OUTCOMES = {"WIN": "胜利", "DEATH": "阵亡", "LIMIT": "拍数耗尽"}
ACTIONS = {
    "UP", "DOWN", "LEFT", "RIGHT", "WAIT", "USE_ITEM", "USE_ITEM_2", "USE_FOOD",
    "USE_FOOD_2", "USE_BOMB", "THROW_UP", "THROW_DOWN", "THROW_LEFT", "THROW_RIGHT",
}
FRAME_FIELDS = {
    "type", "turn_id", "stage", "level", "phase", "map", "players", "enemies",
    "events", "effects", "active_bombs", "ground_items", "encounter", "outcome",
    "beats", "cost", "max_beats",
}
MILESTONES = {
    "BELL_RUNG": "敲钟", "BELL_BROKEN": "撞碎钟", "GONG_STRUCK": "撞锣",
    "STAGE_CHANGED": "转入双人战", "BUTTON_PAIR_ACTIVATED": "双人踩板",
    "DUET_FINALE": "指挥家二阶段", "LUTE_PICKED_UP": "拾取金琴",
}
VIEWER_NAMES = {
    "cadence": "lead", "dorian": "partner", "DEAD_RINGER": "BELL_WARDEN",
    "dead_ringer": "bell_warden", "NECRODANCER": "CONDUCTOR",
    "NECRODANCER_TELEPORT": "CONDUCTOR_TELEPORT", "NECRO_GARGOYLE": "STONE_GARGOYLE",
}
LIMIT_LABEL = """(() => {
  const pill = document.getElementById("outcome-pill");
  const update = () => {
    if (pill.textContent === "✕ 挑战阵亡") pill.textContent = "达到拍数上限";
  };
  new MutationObserver(update).observe(pill, {childList: true});
  update();
})();"""


def unique_keys(pairs):
    obj = {}
    for key, value in pairs:
        if key in obj:
            raise ValueError("JSON 中有重复键")
        obj[key] = value
    return obj


def reject_constant(_):
    raise ValueError("JSON 中有非有限数字")


def parse_object(data):
    value = json.loads(data, object_pairs_hook=unique_keys, parse_constant=reject_constant)
    if not isinstance(value, dict):
        raise ValueError("需要 JSON 对象")
    return value


def encode(value):
    return (json.dumps(value, ensure_ascii=False, allow_nan=False, separators=(",", ":"),
                       sort_keys=True) + "\n").encode("utf-8")


def digest(data):
    return hashlib.sha256(data).hexdigest()


def is_digest(value):
    return isinstance(value, str) and re.fullmatch(r"[0-9a-f]{64}", value) is not None


def select_case(report, level, ordinal):
    if type(report.get("version")) is not int or report["version"] != 1:
        raise ValueError("仅支持第 1 版 contest 比赛记录")
    info = report.get("contest")
    cases = report.get("cases")
    if not isinstance(info, dict) or not is_digest(info.get("sim_sha256")) or not isinstance(cases, list):
        raise ValueError("比赛记录缺少 contest.sim_sha256 或 cases")
    count = 0
    for case in cases:
        if not isinstance(case, dict) or not isinstance(case.get("reset"), dict):
            raise ValueError("cases 中有无效的开局记录")
        if case["reset"].get("level") == level:
            count += 1
            if count == ordinal:
                return info["sim_sha256"], case
    raise ValueError(f"{LEVELS[level]}只有 {count} 局，无法选择第 {ordinal} 局")


def replay(case, sim):
    reset = case["reset"]
    actions = case.get("actions")
    result = case.get("result")
    expected_hash = case.get("public_sha256")
    if reset.get("op") != "reset" or not isinstance(reset.get("loadout"), dict):
        raise ValueError("所选局的开局请求无效")
    if not isinstance(actions, list) or any(not isinstance(a, str) or a not in ACTIONS for a in actions):
        raise ValueError("所选局的动作列表无效")
    if not isinstance(result, dict) or result.get("outcome") not in OUTCOMES:
        raise ValueError("所选局没有完整终局，无法导出")
    if type(result.get("beats")) is not int or type(result.get("cost")) is not int or not is_digest(expected_hash):
        raise ValueError("所选局的终局字段或 public_sha256 无效")

    requests = encode(reset) + b"".join(
        encode({"op": "step", "turn_id": turn, "action": action})
        for turn, action in enumerate(actions, 1)
    )
    process = subprocess.run([str(sim)], input=requests, capture_output=True, timeout=30)
    if process.returncode:
        raise ValueError(f"模拟器执行失败，退出代码 {process.returncode}")
    lines = process.stdout.splitlines()
    if len(lines) != len(actions) + 1:
        raise ValueError("模拟器返回的帧数与动作记录不符")
    frames = [parse_object(line) for line in lines]
    for turn, frame in enumerate(frames[:-1], 1):
        if frame.get("type") != "turn" or type(frame.get("turn_id")) is not int or frame["turn_id"] != turn:
            raise ValueError(f"模拟器在第 {turn} 拍返回了无效观测")
    terminal = frames[-1]
    summary = {field: terminal.get(field) for field in ("outcome", "beats", "stage", "cost")}
    if terminal.get("type") != "result" or summary != result:
        raise ValueError("终局不符，结果、拍数、阶段或花费与比赛记录不同")
    hasher = hashlib.sha256()
    for frame in frames:
        hasher.update(encode(frame))
    if hasher.hexdigest() != expected_hash:
        raise ValueError("public_sha256 不符，逐拍观测与比赛记录不同")
    return frames


def public_data(value):
    """Use the viewer's actor names and omit reset metadata from the display."""
    if isinstance(value, dict):
        return {
            VIEWER_NAMES.get(key, key): public_data(item) for key, item in value.items()
            if not re.search(r"(?:^|_)(?:seeds?|paths?|filename)(?:_|$)", key.lower())
        }
    if isinstance(value, list):
        return [public_data(item) for item in value]
    if isinstance(value, str):
        return VIEWER_NAMES.get(value, value)
    return value


def payload(name, ordinal, case, frames):
    milestones = {0: "开局", len(frames) - 1: OUTCOMES[case["result"]["outcome"]]}
    noted = set()
    for index, frame in enumerate(frames):
        for event in frame.get("events", []):
            kind = event.get("type")
            if kind in MILESTONES and kind not in noted:
                milestones.setdefault(index, MILESTONES[kind])
                noted.add(kind)
    replay_data = {
        "name": name,
        "skin": "sol",
        "id": str(ordinal),
        "actions": case["actions"],
        "frames": [public_data({key: value for key, value in frame.items() if key in FRAME_FIELDS})
                   for frame in frames],
        "result": case["result"],
        "kit": public_data(case["reset"]["loadout"]),
        "hash": case["public_sha256"],
        "milestones": sorted(milestones.items()),
    }
    return base64.b64encode(gzip.compress(encode(replay_data), mtime=0)).decode("ascii")


def replace_one(html, pattern, replacement):
    updated, count = re.subn(pattern, lambda _: replacement, html, flags=re.DOTALL)
    if count != 1:
        raise ValueError("播放器页面结构不匹配，请使用同一份 viewer 文件")
    return updated


def render(name, level, ordinal, case, frames):
    html = (VIEWER / "replays" / "astra62-relay-194.html").read_text(encoding="utf-8")
    assets = VIEWER / "assets"
    css = (assets / "replay.css").read_text(encoding="utf-8")
    if "</style" in css.lower():
        raise ValueError("播放器样式包含保留标签")
    scripts = {}
    hashes = []
    sources = {filename: (assets / filename).read_text(encoding="utf-8")
               for filename in ("atlas.js", "replay.js")}
    result = case["result"]
    if result["outcome"] == "LIMIT":
        sources["limit"] = LIMIT_LABEL
    for key, source in sources.items():
        content = "\n" + source.rstrip("\n") + "\n"
        if "</script" in content.lower():
            raise ValueError("播放器脚本包含保留标签")
        scripts[key] = f"<script>{content}</script>"
        hashes.append("'sha256-" + base64.b64encode(hashlib.sha256(content.encode("utf-8")).digest()).decode("ascii") + "'")
    policy = ("default-src 'none'; img-src data:; style-src 'unsafe-inline'; base-uri 'none'; "
              "form-action 'none'; script-src " + " ".join(hashes))
    heading = escape(f"{name} · {LEVELS[level]}第 {ordinal} 局")
    summary = f"{OUTCOMES[result['outcome']]} · {result['beats']} 拍 · 花费 {result['cost']} 金币"
    replacements = (
        (r'<meta charset="utf-8">', '<meta charset="utf-8">\n' +
         f'<meta http-equiv="Content-Security-Policy" content="{policy}">'),
        (r"<title>.*?</title>", f"<title>{heading}</title>"),
        (r'<div class="eyebrow">.*?</div>', '<div class="eyebrow">已核对的本地回放</div>'),
        (r"<h1>.*?</h1>", f"<h1>{heading}</h1>"),
        (r'<p class="lead-desc">.*?</p>', f'<p class="lead-desc">{summary}</p>'),
        (r'\n    <div class="hdr-actions">.*?</div>', ""),
        (r'<link rel="stylesheet" href="\.\./assets/replay\.css">', f"<style>\n{css}</style>"),
        (r'<script id="data" type="application/octet-stream">.*?</script>',
         f'<script id="data" type="application/octet-stream">{payload(name, ordinal, case, frames)}</script>'),
        (r'<script defer src="\.\./assets/atlas\.js"></script>', scripts["atlas.js"]),
        (r'<script defer src="\.\./assets/replay\.js"></script>',
         scripts["replay.js"] + ("\n" + scripts["limit"] if "limit" in scripts else "")),
    )
    for pattern, replacement in replacements:
        html = replace_one(html, pattern, replacement)
    return html


def main():
    parser = argparse.ArgumentParser(description="复算一局双人首领赛记录，导出可离线观看的 HTML。")
    parser.add_argument("record", type=Path, help="practice.py contest 或裁判产出的比赛 JSON")
    parser.add_argument("--sim", required=True, type=Path, help="记录所用的 boss_sim.exe")
    parser.add_argument("--level", required=True, choices=LEVELS, help="关卡类型")
    parser.add_argument("--ordinal", required=True, type=int, help="该关卡在记录中的第几局，从 1 开始")
    parser.add_argument("--out", required=True, type=Path, help="新的 HTML 路径")
    parser.add_argument("--name", default="本地选手", help="回放显示名")
    args = parser.parse_args()
    name = args.name.strip()
    try:
        if args.ordinal < 1:
            raise ValueError("关内序号必须从 1 开始")
        if not name or len(name) > 80 or not name.isprintable() or any(c in "<>&" for c in name):
            raise ValueError("显示名限 1 至 80 个可打印字符，不能包含 <、>、&")
        if args.out.suffix.lower() != ".html":
            raise ValueError("输出文件后缀应为 .html")
        if args.out.exists():
            raise ValueError("输出文件已存在，请另选文件名")
        sim = args.sim.expanduser().resolve(strict=True)
        report = parse_object(args.record.read_bytes())
        sim_hash, case = select_case(report, args.level, args.ordinal)
        if digest(sim.read_bytes()) != sim_hash:
            raise ValueError("模拟器 SHA-256 与比赛记录不符，请使用记录对应的模拟器")
        frames = replay(case, sim)
        output = render(name, args.level, args.ordinal, case, frames)
        args.out.parent.mkdir(parents=True, exist_ok=True)
        with args.out.open("x", encoding="utf-8", newline="\n") as stream:
            stream.write(output)
    except subprocess.TimeoutExpired:
        print("导出失败：模拟器 30 秒内未完成回放", file=sys.stderr)
        return 1
    except (OSError, ValueError, TypeError, KeyError) as error:
        print(f"导出失败：{error}", file=sys.stderr)
        return 1
    print(f"已核对终局与 public_sha256，导出 {args.out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
