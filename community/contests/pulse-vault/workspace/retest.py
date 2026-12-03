"""用 Pulse Vault v1.9.9 原包批量复测九个公开练习。"""

import argparse
from base64 import b64encode
from contextlib import ExitStack
from datetime import datetime
import gzip
from hashlib import sha256
from html import escape
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory, mkdtemp, mkstemp


SCENARIOS = ("contact", "market", "throw", "trapdoor", "cues", "floor-a", "floor-b", "floor-c", "course")
SOURCE_SUFFIXES = {".cpp", ".cc", ".cxx"}
HEADER_SUFFIXES = {".h", ".hh", ".hpp", ".hxx", ".ipp", ".inl", ".inc"}
COMPILE_TIMEOUT_S = 90
NEW_PACKAGE = "请使用配套新版 Pulse Vault v1.9.9 公开练习工作区。"
PACKAGE_FILES = (
    "practice_floor.py",
    "practice_maps/floor-a.json", "practice_maps/floor-b.json", "practice_maps/floor-c.json",
    "practice_rules/__init__.py", "practice_rules/arena_clean.py", "practice_rules/config.py",
    "practice_rules/enemy_behavior.py", "practice_rules/equipment.py", "practice_rules/models.py",
    "practice_rules/native_mappings.py", "practice_rules/native_rng.py", "practice_rules/native_simulator.py",
    "practice_rules/player_view.py", "practice_rules/world.py", "replay.html", "train.py",
    "build.py", "build.cmd",
)
PRACTICE_FILES_SHA256 = "8b73840daa543b270520040aef32ee94ff2d2031659a4a2c16541efb1130924b"
GAME_ENDINGS = {
    "CLEARED": "通过练习", "DIED": "死亡", "TRAPDOOR": "活板门出层", "SONG_END": "曲终",
    "BOT_EOF": "Bot 停止输出", "BOT_CRASH": "Bot 崩溃", "BOT_IO_TIMEOUT": "Bot 累计响应超时",
    "INPUT_EOF": "训练输入结束", "INTERRUPTED": "练习中断",
}
COMPARISON_LABELS = {
    "regression": "通过 → 失败（退步）",
    "new_pass": "失败 → 通过（新通过）",
    "still_failing": "持续失败",
    "stable_pass": "稳定通过",
    "unavailable": "有错误，无法比较",
}
TRANSPORT_FIELDS = (
    ("timeouts", "first_timeout", "超时"),
    ("invalid_replies", "first_invalid_reply", "非法回复"),
)


def file_digest(path):
    with path.open("rb") as stream:
        digest = sha256()
        for block in iter(lambda: stream.read(65536), b""):
            digest.update(block)
    return digest


def snapshot_bot(path, source, cleanup):
    # A sibling copy preserves both Windows DLL lookup and ELF/Mach-O loader-relative paths.
    name_bound = (
        path.with_suffix(".runtimeconfig.json"), path.with_suffix(".deps.json"),
        *(path.with_name(path.name + suffix) for suffix in (".config", ".manifest", ".local")),
    )
    for companion in name_bound:
        if companion.exists():
            raise ValueError(f"发现依赖原文件名的伴随项 {companion.name}，无法安全锁定 Bot。")
    try:
        handle, name = mkstemp(prefix=".pulse-vault-retest-", suffix=path.suffix, dir=path.parent)
    except OSError:
        for item in path.parent.iterdir():
            name = item.name.casefold()
            if name.endswith((".dll", ".so", ".dylib", ".pyd")) or ".so." in name or name in {
                "lib", "libs", ".libs", "_internal", path.stem.casefold() + "_internal",
            }:
                raise ValueError("无法在 Bot 原目录创建副本，且目录含可能的邻接依赖，无法安全锁定 Bot。") from None
        temp = cleanup.enter_context(TemporaryDirectory(prefix="pulse-vault-retest-"))
        snapshot = Path(temp) / path.name
        mode = "isolated"
    else:
        os.close(handle)
        snapshot = Path(name)
        cleanup.callback(snapshot.unlink, missing_ok=True)
        mode = "sibling"

    shutil.copyfile(source, snapshot)
    if os.name != "nt":
        shutil.copymode(source, snapshot)
    digest = file_digest(snapshot).hexdigest()
    if digest != file_digest(source).hexdigest():
        raise ValueError("复制期间 Bot 文件发生变化，请在编译完成后重试。")
    return snapshot, {"filename": path.name, "sha256": digest, "copy_mode": mode}


def source_files(path):
    # Match the classic tournament: one translation unit plus sibling headers, or a source tree.
    base = path if path.is_dir() else path.parent
    paths = path.rglob("*") if path.is_dir() else (
        path, *(sibling for sibling in base.iterdir() if sibling.suffix.lower() in HEADER_SUFFIXES),
    )
    files = []
    for original in sorted(paths):
        relative = original.relative_to(base)
        if relative.suffix.lower() not in SOURCE_SUFFIXES | HEADER_SUFFIXES:
            continue
        if any(part.startswith(".") for part in relative.parts):
            continue
        if original.is_symlink():
            raise ValueError(f"源码含符号链接 {relative}。")
        if original.is_file():
            files.append((relative, original))
    return files


def snapshot_sources(path, directory):
    files = source_files(path)
    units = []
    hashes = {}
    digest = sha256()
    for relative, original in files:
        copied = directory / relative
        copied.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(original, copied)
        hashes[relative] = file_digest(copied).digest()
        digest.update(relative.as_posix().encode("utf-8") + b"\0" + hashes[relative])
        if relative.suffix.lower() in SOURCE_SUFFIXES:
            units.append(copied)
    if not units:
        raise ValueError("没有找到可编译的 C++ 源文件（.cpp、.cc、.cxx）。")
    if files != source_files(path) or any(file_digest(original).digest() != hashes[relative]
                                         for relative, original in files):
        raise ValueError("复制期间源码或头文件发生变化，请保存后重试。")
    return units, digest.hexdigest()


def compile_snapshot(units, compiler, directory):
    resolved = shutil.which(compiler)
    if resolved is None:
        raise ValueError(f"找不到 C++20 编译器 {compiler}。请设置 CXX 或使用 --compiler 指定 g++。")
    executable = Path(resolved).resolve()
    directory.mkdir()
    target = directory / ("entry.exe" if os.name == "nt" else "entry")
    flags = ["-O2", "-std=c++20"]
    if os.name == "nt":
        flags.append("-static")
    log = directory / "compiler.log"
    try:
        with log.open("wb") as output:
            code = subprocess.run(
                [executable, *flags, *units, "-o", target],
                cwd=directory, stdin=subprocess.DEVNULL, stdout=output, stderr=subprocess.STDOUT,
                timeout=COMPILE_TIMEOUT_S, creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0,
                check=False,
            ).returncode
    except subprocess.TimeoutExpired as error:
        raise ValueError(f"编译超过 {COMPILE_TIMEOUT_S} 秒。") from error
    if code:
        with log.open("rb") as output:
            diagnostic = output.read(8192).decode("utf-8", errors="replace").strip()
        raise ValueError(diagnostic or f"编译器退出码 {code}")
    if not target.is_file() or target.is_symlink():
        raise ValueError("编译器没有生成可执行文件。")
    return target


def load_viewer(workspace):
    digest = sha256()
    for name in PACKAGE_FILES:
        digest.update(name.encode("ascii") + b"\0")
        digest.update(file_digest(workspace / name).digest())
    if digest.hexdigest() != PRACTICE_FILES_SHA256:
        raise ValueError(f"练习或构建文件与新版原包不一致。{NEW_PACKAGE}")
    viewer = (workspace / "replay.html").read_text(encoding="utf-8")
    initial_position = r"""
    const match = /^#turn-(\d+)$/.exec(location.hash);
    const turn = match ? Number(match[1]) : null;
    const index = turn === null ? -1 : data.frames.findIndex(step => step.player_observation.turn_id === turn);
    if (index >= 0) frame.value = index;
    else if (turn !== null && data.terminal_view?.turn_id === turn) frame.value = data.frames.length;
    else frame.value = location.hash === "#last-actions" ? Math.max(0, data.frames.length - 4) : 0;
"""
    return viewer.replace("frame.value = 0;", initial_position.strip(), 1)


def invoke_train(workspace, arguments, log, heading):
    with log.open("ab") as stream:
        stream.write(f"\n--- {heading} ---\n".encode("utf-8"))
        stream.flush()
        return subprocess.run(
            [sys.executable, "-B", "-X", "utf8", str(workspace / "train.py"), *arguments],
            cwd=workspace, stdout=stream, stderr=subprocess.STDOUT, check=False,
        ).returncode


def recent_actions(replay):
    actions = []
    for step in replay["frames"][-4:]:
        before = step["player_observation"]
        after = step["player_view"]
        actions.append({
            "depth": before["depth"], "beat": before["beat"], "action": step["action"],
            "events": after["last_events"],
        })
    return actions


def write_player_replay(path, viewer, raw):
    # Keep the entire original JSON in each offline player without loading it on the report page.
    payload = b64encode(gzip.compress(raw, compresslevel=3, mtime=0)).decode("ascii")
    bootstrap = """
<script>
(async () => {
  const input = document.getElementById("file");
  try {
    const packed = document.getElementById("embedded-replay");
    const bytes = Uint8Array.from(atob(packed.textContent), byte => byte.charCodeAt(0));
    const stream = new Blob([bytes]).stream().pipeThrough(new DecompressionStream("gzip"));
    const blob = await new Response(stream).blob();
    const transfer = new DataTransfer();
    transfer.items.add(new File([blob], "公开复测玩家回放.json", {type:"application/json"}));
    input.files = transfer.files;
    input.dispatchEvent(new Event("change"));
    packed.remove();
  } catch {
    document.getElementById("status").textContent = "无法自动载入。请选择本页同目录下的回放 JSON。";
  }
})();
</script>
"""
    embedded = f'<script id="embedded-replay" type="application/octet-stream">{payload}</script>\n{bootstrap}'
    path.write_text(viewer.replace("</body>", f"{embedded}</body>", 1), encoding="utf-8")


def read_transport(path):
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return None
    if not isinstance(data, dict):
        return None
    report = {}
    for count_key, first_key, _ in TRANSPORT_FIELDS:
        count = data.get(count_key)
        first = data.get(first_key)
        if type(count) is not int or count < 0 or first_key not in data:
            return None
        if count:
            if not isinstance(first, dict) or any(type(first.get(key)) is not int or first[key] < 0
                                                   for key in ("turn_id", "depth", "beat")):
                return None
            first = {key: first[key] for key in ("turn_id", "depth", "beat")}
        elif first is not None:
            return None
        report.update({count_key: count, first_key: first})
    return report


def run_scenario(workspace, run_dir, viewer, scenario, bot, side):
    base = Path(side) / scenario
    replay_path = base.with_suffix(".replay.json")
    viewer_path = base.with_suffix(".html")
    log_path = base.with_suffix(".log")
    log = run_dir / log_path
    result = {"status": "error", "log": log_path.as_posix(), "transport": None}
    try:
        with TemporaryDirectory(prefix="pulse-vault-transport-") as folder:
            transport_path = Path(folder) / "transport.json"
            args = [scenario, "--bot", str(bot), "--replay", str(run_dir / replay_path),
                    "--transport-report", str(transport_path)]
            code = invoke_train(workspace, args, log, "运行公开练习")
            result["transport"] = read_transport(transport_path)
    except OSError as error:
        return dict(result, stage="启动训练器", issue=error.strerror or type(error).__name__)
    if code:
        with log.open("rb") as stream:
            stream.seek(max(0, log.stat().st_size - 8192))
            launch = b"self.process = subprocess.Popen" in stream.read()
        return dict(result, stage="启动 Bot" if launch else "运行训练器", issue=f"train.py 退出码 {code}")
    if not (run_dir / replay_path).is_file():
        return dict(result, stage="生成回放", issue="训练器未生成回放 JSON")
    result["replay_json"] = replay_path.as_posix()
    try:
        raw = (run_dir / replay_path).read_bytes()
        replay = json.loads(raw)
        final = replay["player_game_over"]
        if final.get("type") != "game_over" or any(
            key not in final for key in ("reason", "depth", "total_beats", "final_coins", "cleared")
        ):
            raise ValueError("回放缺少完整终局记录")
        result.update(title=replay["title"], final=final, verified=False)
    except OSError as error:
        return dict(result, stage="读取回放", issue=error.strerror or type(error).__name__)
    except (AttributeError, ValueError, TypeError, KeyError) as error:
        return dict(result, stage="读取回放", issue=str(error))

    try:
        code = invoke_train(workspace, [scenario, "--verify", str(run_dir / replay_path)], log, "逐拍复验")
    except OSError as error:
        return dict(result, stage="启动复验", issue=error.strerror or type(error).__name__)
    if code:
        return dict(result, stage="回放复验", issue=f"train.py --verify 退出码 {code}")

    result["verified"] = True
    try:
        result["recent_actions"] = recent_actions(replay)
        write_player_replay(run_dir / viewer_path, viewer, raw)
    except OSError as error:
        return dict(result, stage="生成报告", issue=error.strerror or type(error).__name__)
    except (ValueError, TypeError, KeyError) as error:
        return dict(result, stage="生成报告", issue=str(error))
    result["viewer"] = viewer_path.as_posix()
    if final["reason"] in {"BOT_EOF", "BOT_CRASH", "BOT_IO_TIMEOUT"}:
        return dict(result, stage="Bot 通信", issue=GAME_ENDINGS[final["reason"]])
    if final["reason"] in {"INTERRUPTED", "INPUT_EOF"}:
        return dict(result, stage="练习中断", issue=GAME_ENDINGS[final["reason"]])
    return dict(result, status="passed" if final["cleared"] else "failed")


def comparison(current, baseline):
    if "error" in (baseline, current):
        return "unavailable"
    return {
        ("passed", "failed"): "regression", ("failed", "passed"): "new_pass",
        ("failed", "failed"): "still_failing", ("passed", "passed"): "stable_pass",
    }[baseline, current]


def comparison_label(case):
    if case["comparison"] != "unavailable":
        return COMPARISON_LABELS[case["comparison"]]
    sides = [label for side, label in (("current", "本次"), ("baseline", "旧版"))
             if case[side]["status"] == "error"]
    return f"{'和'.join(sides)}{COMPARISON_LABELS['unavailable']}"


def order_cases(cases):
    ranks = list(COMPARISON_LABELS)
    cases.sort(key=lambda case: (
        case["current"]["status"] != "error",
        ranks.index(case["comparison"]) if "comparison" in case else 0,
    ))


def result_line(result):
    final = result.get("final")
    ending = ""
    if final:
        reason = final["reason"]
        ending = (f"{GAME_ENDINGS.get(reason, reason)}（{reason}） · 第 {final['depth']} 层 · "
                  f"{final['total_beats']} 拍 · 终局金币 {final['final_coins']}")
        if result.get("verified") is False:
            ending += " · 训练器记录，未通过回放复验"
    if result["status"] == "error":
        return f"{result['stage']}错误 · {ending or result['issue']}"
    label = "通过" if result["status"] == "passed" else "未通过"
    return f"{label} · {ending}"


def transport_line(result, *, html=False):
    transport = result["transport"]
    if transport is None:
        return "通信统计不可用"
    details = []
    for count_key, first_key, label in TRANSPORT_FIELDS:
        summary = f"{label} {transport[count_key]} 次"
        if first := transport[first_key]:
            turn = first["turn_id"]
            location = f"第 {first['depth']} 层第 {first['beat']} 拍（turn_id={turn}）"
            if html and "viewer" in result:
                location = f'<a href="{result["viewer"]}#turn-{turn}">{location}</a>'
            summary += f"，首次在{location}"
        details.append(summary)
    return " · ".join(details)


def render_result(result):
    status = escape(result_line(result))
    links = []
    if "viewer" in result:
        anchor = "" if result["status"] == "passed" else "#last-actions"
        links.append(f'<a class="replay" href="{result["viewer"]}{anchor}">打开玩家视野回放</a>')
    if "replay_json" in result:
        links.append(f'<a href="{result["replay_json"]}">回放 JSON</a>')
    if result["status"] == "error":
        links.append(f'<a href="{result["log"]}">查看错误日志</a>')
    recent = []
    for action in result.get("recent_actions", []):
        events = []
        for event in action["events"]:
            fields = {key: value for key, value in event.items() if key != "kind"}
            fields_text = f" {json.dumps(fields, ensure_ascii=False)}" if fields else ""
            events.append(f"{event['kind']}{fields_text}")
        info = f"第 {action['depth']} 层第 {action['beat']} 拍 · {action['action']}"
        recent.append(f"<li>{escape(info)}<br><small>{escape('；'.join(events) or '无可见事件')}</small></li>")
    details = f"<details><summary>末 {len(recent)} 拍动作与可见事件</summary><ol>{''.join(recent)}</ol></details>" if recent else ""
    transport = transport_line(result, html=True)
    return f'<p class="{result["status"]}">{status}</p><p>{transport}</p><nav>{" ".join(links)}</nav>{details}'


def counts(cases, side):
    statuses = [case[side]["status"] for case in cases]
    return f"{statuses.count('passed')} 通过 · {statuses.count('failed')} 未通过 · {statuses.count('error')} 错误"


def write_report(run_dir, report):
    cases = report["scenarios"]
    compare = "baseline" in report["bots"]
    coin_legend = "金币差按本次减旧版计算。" if compare else ""
    summaries = []
    for side, bot in report["bots"].items():
        label = "本次" if side == "current" else "旧版"
        copy_label = {"isolated": " · 独立可执行文件副本",
                      "compiled": " · 由源码快照编译"}.get(bot["copy_mode"], "")
        summaries.append(f'<p><strong>{label} · {counts(cases, side)}</strong><br>'
                         f'<code>{escape(bot["filename"])} · SHA-256 {bot["sha256"][:12]}</code>{copy_label}</p>')
    headers = "<th>公开练习</th>" + ("<th>对比结果</th><th>旧版 Bot</th>" if compare else "") + "<th>本次 Bot</th>"
    rows = []
    for case in cases:
        current = case["current"]
        name = case["scenario"]
        title = current.get("title") or case.get("baseline", {}).get("title") or name
        row = f"<tr><th scope=\"row\">{escape(title)}<br><code>{name}</code></th>"
        if compare:
            key = case["comparison"]
            delta = case.get("coin_delta")
            coin_summary = f"<br><small>终局金币差 {delta:+d}</small>" if delta is not None else ""
            row += f'<td class="{key}">{comparison_label(case)}{coin_summary}</td><td>{render_result(case["baseline"])}</td>'
        rows.append(f"{row}<td>{render_result(current)}</td></tr>")
    html = f"""<!doctype html>
<html lang="zh-CN"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>Pulse Vault 公开复测报告</title>
<style>
*{{box-sizing:border-box}}body{{background:#f6f7f8;color:#20212c;font:16px/1.45 system-ui,sans-serif;margin:0}}
main{{max-width:1150px;margin:3rem auto;padding:0 1.25rem}}a{{color:#1843a0}}p{{margin:.2rem 0 .6rem}}
table{{width:100%;border-collapse:collapse;background:#fff;margin-block:1.5rem}}thead{{background:#ebedf1}}
td,th{{padding:.85rem;border:1px solid #d5d8df;text-align:left;vertical-align:top}}
code,small{{overflow-wrap:anywhere}}.failed,.regression,.error{{color:#a5262e}}.passed,.new_pass{{color:#226337}}
.regression,.new_pass{{font-weight:700}}.replay{{display:inline-block;padding:.2rem .45rem;border:1px solid #b7c5e4;
border-radius:.3rem;text-decoration:none}}nav a{{margin-right:.45rem;white-space:nowrap}}summary{{cursor:pointer;margin-top:.45rem}}
ol{{padding-left:1.4rem}}li+li{{margin-top:.5rem}}.table{{overflow-x:auto}}
</style></head><body><main>
<h1>Pulse Vault 公开复测报告</h1>
<p>v1.9.9 原包 · 九个固定公开练习 · 通过沿用训练器的 <code>cleared</code> 判定。</p>
<p>本页只记录公开练习结果。拍数用于定位回放，turn_id 从 0 开始。{coin_legend}</p>
{"".join(summaries)}
<div class="table"><table><thead><tr>{headers}</tr></thead><tbody>{"".join(rows)}</tbody></table></div>
<p><a href="report.json">结构化报告 JSON</a></p>
</main></body></html>
"""
    (run_dir / "report.html").write_text(html, encoding="utf-8")
    (run_dir / "report.json").write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__, epilog="退出码 0 表示全部练习完成，1 表示有运行错误。")
    parser.add_argument("--bot", type=Path, required=True, help="本次 Bot 的源码目录、单个 C++ 源文件或可执行文件")
    parser.add_argument("--baseline", type=Path, help="旧版 Bot，接受同样的输入并重新运行相同场景")
    parser.add_argument("--compiler", default=os.environ.get("CXX") or "g++", help="C++20 编译器，默认读取 CXX 或使用 g++")
    parser.add_argument("--out", type=Path, help="结果根目录，默认是选手包下的 retest-results")
    if sys.version_info < (3, 9):
        parser.error("需要 Python 3.9 或更新版本。")
    args = parser.parse_args()
    workspace = Path(__file__).resolve().parent

    requested = {"current": args.bot}
    if args.baseline is not None:
        requested["baseline"] = args.baseline
    options = {"current": "--bot（本次）", "baseline": "--baseline（旧版）"}
    inputs = {}
    for side, argument in requested.items():
        try:
            path = argument.resolve()
            source = path.is_dir() or path.suffix.lower() in SOURCE_SUFFIXES
            if not (path.is_file() or path.is_dir()):
                raise ValueError(f"找不到文件或目录 {path}")
            if source and argument.is_symlink():
                raise ValueError(f"源码入口不能是符号链接 {argument}")
        except (OSError, RuntimeError, ValueError) as error:
            parser.error(f"{options[side]} 无效的 Bot 输入 · {error}")
        inputs[side] = (path, source)
    try:
        viewer = load_viewer(workspace)
    except FileNotFoundError as error:
        parser.error(f"缺少随包文件 {Path(error.filename).name}。{NEW_PACKAGE}")
    except (OSError, ValueError) as error:
        parser.error(str(error))
    bots = {}
    cases = []
    with ExitStack() as cleanup:
        work = Path(cleanup.enter_context(TemporaryDirectory(prefix="pulse-retest-")))
        frozen_binaries = {}
        frozen_sources = {}
        binaries = {}
        for side, (path, source) in inputs.items():
            try:
                if source:
                    if path not in frozen_sources:
                        frozen_sources[path] = snapshot_sources(path, work / "sources" / side)
                else:
                    binary, bots[side] = snapshot_bot(path, frozen_binaries.get(path, path), cleanup)
                    binaries[side] = binary
                    frozen_binaries.setdefault(path, binary)
            except (OSError, ValueError) as error:
                parser.error(f"{options[side]} 无法锁定 Bot {path}\n{error}")
        for side, (path, source) in inputs.items():
            if source:
                try:
                    units, digest = frozen_sources[path]
                    binary = compile_snapshot(units, args.compiler, work / side)
                    binaries[side] = binary
                    bots[side] = {"filename": path.name, "sha256": file_digest(binary).hexdigest(),
                                  "copy_mode": "compiled", "source_sha256": digest}
                except (OSError, ValueError) as error:
                    parser.error(f"{options[side]} 编译失败 {path}\n{error}")
        bots = {side: bots[side] for side in inputs}
        try:
            output = (args.out or workspace / "retest-results").resolve()
            output.mkdir(parents=True, exist_ok=True)
            stamp = datetime.now().strftime("%Y%m%d-%H%M%S")
            run_dir = Path(mkdtemp(prefix=f"{stamp}-", dir=output))
            for side in inputs:
                (run_dir / side).mkdir()
        except OSError as error:
            parser.error(f"无法创建复测目录：{error}")

        print(f"公开复测 · v1.9.9 · {len(SCENARIOS)} 个练习\n本轮目录  {run_dir}", flush=True)
        for side, bot in bots.items():
            if bot["copy_mode"] == "isolated":
                print(f"{bot['filename']} 使用独立可执行文件副本。依赖邻接资源时，请将完整 Bot 放在可写目录。")
            elif bot["copy_mode"] == "compiled":
                print(f"{options[side]} 已从源码快照编译 {bot['filename']}")
        for number, scenario in enumerate(SCENARIOS, start=1):
            case = {"scenario": scenario}
            for side in inputs:
                case[side] = run_scenario(workspace, run_dir, viewer, scenario, binaries[side], side)
            if "baseline" in inputs:
                current, baseline = case["current"], case["baseline"]
                case["comparison"] = comparison(current["status"], baseline["status"])
                if case["comparison"] != "unavailable":
                    case["coin_delta"] = current["final"]["final_coins"] - baseline["final"]["final_coins"]
            cases.append(case)
            print(f"  {scenario:<8} 已完成 {number}/{len(SCENARIOS)}", flush=True)

    order_cases(cases)
    print("逐场结果")
    for case in cases:
        if "baseline" in inputs:
            delta = case.get("coin_delta")
            coin_summary = f" · 终局金币差 {delta:+d}" if delta is not None else ""
            print(f"  {case['scenario']:<8} {comparison_label(case)}{coin_summary}")
            for side, label in (("current", "本次"), ("baseline", "旧版")):
                result = case[side]
                print(f"           {label}  {result_line(result)} · {transport_line(result)}")
        else:
            result = case["current"]
            print(f"  {case['scenario']:<8} {result_line(result)} · {transport_line(result)}")
    if "baseline" in inputs:
        print(f"旧版  {counts(cases, 'baseline')}")
    print(f"本次  {counts(cases, 'current')}")
    report = {"schema": "pulse-vault-public-retest/v1", "package": "v1.9.9", "practice_files_sha256": PRACTICE_FILES_SHA256,
              "bots": bots, "scenarios": cases}
    write_report(run_dir, report)
    print(f"打开报告  {run_dir / 'report.html'}")
    return int(any(case[side]["status"] == "error" for case in cases for side in inputs))


if __name__ == "__main__":
    raise SystemExit(main())
