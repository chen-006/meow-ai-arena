"""Host one timed Pulse Vault match using the bundled official judge."""

import argparse
from contextlib import contextmanager
from datetime import datetime, timezone
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import shutil
import signal
import stat
import subprocess
import sys
from tempfile import TemporaryDirectory
import time
from uuid import uuid4


PACKAGE = Path(__file__).resolve().parent
DURATION_SECONDS = 30 * 60
POLL_SECONDS = 0.5
GAME_COUNTS = {"mid": 25, "final": 250}
SOURCE_SUFFIXES = {".cpp", ".cc", ".cxx"}
CODE_SUFFIXES = SOURCE_SUFFIXES | {".h", ".hh", ".hpp", ".hxx", ".ipp", ".inl", ".inc"}
SEAT = "player"
TIME_FORMAT = "%Y-%m-%d %H:%M:%S %Z"
PLAYER_FILES = (
    "01-跑示例.cmd",
    "02-测我的Bot.cmd",
    "RULES.md",
    "build.cmd",
    "build.py",
    "group_play.py",
    "practice_floor.py",
    "practice_maps/floor-a.json",
    "practice_maps/floor-b.json",
    "practice_maps/floor-c.json",
    "practice_rules/__init__.py",
    "practice_rules/arena_clean.py",
    "practice_rules/config.py",
    "practice_rules/enemy_behavior.py",
    "practice_rules/equipment.py",
    "practice_rules/models.py",
    "practice_rules/native_mappings.py",
    "practice_rules/native_rng.py",
    "practice_rules/native_simulator.py",
    "practice_rules/player_view.py",
    "practice_rules/world.py",
    "prompt.md",
    "replay.html",
    "replay_compat/floor-a.json",
    "replay_compat/floor-b.json",
    "replay_compat/floor-c.json",
    "retest.py",
    "starter_bot.cpp",
    "submission/starter_bot.cpp",
    "train.py",
    "公开练习入门.txt",
)


def say(message):
    print(message, flush=True)


def date(timestamp):
    return datetime.fromtimestamp(timestamp, timezone.utc).astimezone().strftime(TIME_FORMAT)


def read_json(path):
    return json.loads(path.read_bytes())


def put_json(path, value):
    temporary = path.with_name(f".{path.name}.{uuid4().hex}.tmp")
    try:
        with temporary.open("x", encoding="utf-8", newline="\n") as stream:
            json.dump(value, stream, ensure_ascii=False, indent=2)
            stream.write("\n")
            stream.flush()
            os.fsync(stream.fileno())
        for attempt in range(6):
            try:
                temporary.replace(path)
                return
            except PermissionError:
                if attempt == 5:
                    raise
                time.sleep(0.05)
    finally:
        temporary.unlink(missing_ok=True)


def reparse_point(attributes):
    return (stat.S_ISLNK(attributes.st_mode)
            or bool(getattr(attributes, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT))


def compiler_path():
    tools = PACKAGE / "tools"
    compiler = tools / "w64devkit" / "bin" / "g++.exe"
    if compiler.is_file():
        return compiler
    archive = tools / "w64devkit-x64.7z.exe"
    if not archive.is_file():
        raise RuntimeError(f"找不到随包的编译工具 {archive}")
    say("首次运行正在解包随附的 C++ 编译工具。")
    with TemporaryDirectory(prefix="w64devkit-", dir=tools) as name:
        staging = Path(name)
        result = subprocess.run([archive, "-y", f"-o{staging}"], cwd=staging,
                                stdin=subprocess.DEVNULL, timeout=180, check=False,
                                creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        extracted = staging / "w64devkit"
        if result.returncode or not (extracted / "bin" / "g++.exe").is_file():
            raise RuntimeError(f"C++ 编译工具解包失败（退出码 {result.returncode}）。")
        try:
            extracted.rename(tools / "w64devkit")
        except OSError:
            if not compiler.is_file():
                raise
    return compiler


def source_files(root):
    def walk(directory):
        attributes = directory.lstat()
        if reparse_point(attributes) or not stat.S_ISDIR(attributes.st_mode):
            raise ValueError(f"提交里有链接或非普通目录：{directory.relative_to(root) or root.name}")
        for path in sorted(directory.iterdir()):
            if path.name.startswith("."):
                continue
            relative = path.relative_to(root)
            attributes = path.lstat()
            if reparse_point(attributes):
                raise ValueError(f"提交里有链接或目录联接：{relative}")
            if stat.S_ISDIR(attributes.st_mode):
                yield from walk(path)
            elif stat.S_ISREG(attributes.st_mode) and path.suffix.lower() in CODE_SUFFIXES:
                yield (relative, attributes.st_mtime_ns, attributes.st_ctime_ns,
                       attributes.st_size, attributes.st_ino)

    files = tuple(walk(root))
    if not any(path.suffix.lower() in SOURCE_SUFFIXES for path, *_ in files):
        raise ValueError("submission/ 没有可封存的 C++ 源文件。")
    return files


def read_sources(root, inventory):
    if source_files(root) != inventory:
        raise ValueError("提交文件正在变动。")
    contents = {}
    for relative, _, _, size, _ in inventory:
        content = (root / relative).read_bytes()
        if len(content) != size:
            raise ValueError("提交文件正在变动。")
        contents[relative] = content
    if source_files(root) != inventory:
        raise ValueError("提交文件正在变动。")
    return contents


def source_digest(contents):
    rows = sorted((path.as_posix(), sha256(content).hexdigest()) for path, content in contents.items())
    return sha256(json.dumps(rows, ensure_ascii=True).encode("ascii")).hexdigest()


def write_sources(root, contents):
    root.mkdir()
    for relative, content in contents.items():
        path = root / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(content)


class Event:
    def __init__(self, root):
        self.root = root
        self.player = root / SEAT
        self.private = root / "private"
        self.state_path = self.private / "event.json"

    def read(self):
        if not self.state_path.is_file():
            raise ValueError(f"赛事尚未初始化：{self.root}")
        return read_json(self.state_path)

    def save(self, state):
        put_json(self.state_path, state)

    def notice(self, state):
        public = {"phase": state["phase"]}
        for field in ("started_at", "deadline"):
            if state.get(field) is not None:
                public[field] = date(state[field])
        if state["phase"] in {"mid_sealed", "mid_ready"}:
            public["message"] = "前半程已封存。停止开发、编译、测试和后台任务，等候中场反馈与恢复通知。"
        elif state["phase"] in {"final_sealed", "complete"}:
            public["message"] = "正式提交已封存。停止开发、编译、测试和后台任务。"
        put_json(self.player / "match-status.json", public)

    @contextmanager
    def lock(self):
        self.read()
        with (self.private / "host.lock").open("a+b", buffering=0) as stream:
            if stream.tell() == 0:
                stream.write(b"\0")
            stream.seek(0)
            try:
                if os.name == "nt":
                    import msvcrt
                    msvcrt.locking(stream.fileno(), msvcrt.LK_NBLCK, 1)
                else:
                    import fcntl
                    fcntl.flock(stream.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
            except OSError as error:
                raise RuntimeError("另一主持命令正在运行。可另开终端用 status 查看。") from error
            yield


def prepare_player(target):
    workspace = PACKAGE / "workspace"
    directories = {(workspace / name).parent for name in PLAYER_FILES}
    directories.add(workspace)
    for directory in sorted(directories):
        attributes = directory.lstat()
        if reparse_point(attributes) or not stat.S_ISDIR(attributes.st_mode):
            raise ValueError(f"公开选手目录不是普通目录：{directory}")
    for name in PLAYER_FILES:
        source = workspace / name
        attributes = source.lstat()
        if reparse_point(attributes) or not stat.S_ISREG(attributes.st_mode) or attributes.st_nlink != 1:
            raise ValueError(f"公开选手文件不是独立的普通文件：{source}")

    for name in PLAYER_FILES:
        destination = target / name
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(workspace / name, destination)

    tools = target / "tools"
    shutil.copytree(PACKAGE / "tools" / "python", tools / "python")
    for path in (tools / "python").glob("python*._pth"):
        path.write_text(f"{path.stem}.zip\n.\n..\\..\n", encoding="ascii", newline="\n")
    shutil.copy2(PACKAGE / "tools" / "w64devkit-x64.7z.exe", tools)
    licenses = PACKAGE / "tools" / "licenses"
    if licenses.is_dir():
        shutil.copytree(licenses, tools / "licenses")


def init(event, args):
    if event.root.exists():
        raise ValueError(f"请选择新的赛事目录：{event.root}")
    if not (PACKAGE / "organizer" / "judge.py").is_file():
        raise ValueError("缺少 organizer/judge.py。请确认赛事目录文件完整。")
    compiler_path()
    event.root.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix="pulse-init-", dir=event.root.parent) as name:
        staging = Event(Path(name) / "event")
        staging.private.mkdir(parents=True)
        for folder in ("snapshots", "runs"):
            (staging.private / folder).mkdir()
        prepare_player(staging.player)
        state = {"version": 1, "phase": "prepared", "name": args.name, "jobs": args.jobs,
                 "last_snapshot": {}, "sealed": {}, "runs": {}}
        staging.save(state)
        staging.notice(state)
        staging.root.rename(event.root)
    say(f"选手只需打开这个独立工作区：{event.player}")
    say("请先让选手待命。准备发送开赛通知时运行 start。")


def begin(state, phase):
    started_at = time.time()
    state.update(phase=phase, started_at=started_at, deadline=started_at + DURATION_SECONDS)
    state.pop("error", None)


def start(event, state):
    if state["phase"] != "prepared":
        raise ValueError("赛事已经开赛。用 status 查看，或用 watch 接着监看。")
    begin(state, "first_half")
    event.save(state)
    event.notice(state)
    say(f"前半程已开始，封卷时间 {date(state['deadline'])}。")


def stage_snapshot(event, state, stage, inventory):
    contents = read_sources(event.player / "submission", inventory)
    seen_at = time.time()
    if seen_at >= state["deadline"]:
        return
    digest = source_digest(contents)
    previous = state["last_snapshot"].get(stage)
    if previous and previous["sha256"] == digest:
        return
    snapshots = event.private / "snapshots"
    target = snapshots / f"{stage}-{digest}"
    if not target.exists():
        with TemporaryDirectory(prefix="writing-", dir=snapshots) as name:
            staging = Path(name) / "snapshot"
            write_sources(staging, contents)
            staging.rename(target)
    state["last_snapshot"][stage] = {"path": target.name, "sha256": digest, "seen_at": seen_at}
    event.save(state)
    say(f"{date(seen_at)} 已留档 {stage} 提交 {digest[:12]}（{len(contents)} 个源码文件）。")


def seal(event, state, stage):
    candidate = state["last_snapshot"].get(stage)
    if candidate and candidate["seen_at"] < state["deadline"]:
        state["sealed"][stage] = candidate
    state["phase"] = f"{stage}_sealed"
    event.save(state)
    event.notice(state)
    identity = candidate["sha256"][:12] if stage in state["sealed"] else "没有截止前的稳定快照"
    say(f"已到截止时间并封卷（{stage}，{identity}）。")


def check_output(output, stage, name):
    report_path = output / "scores.json"
    if not report_path.is_file():
        raise ValueError("裁判没有完成 scores.json。")
    report = read_json(report_path)
    if report.get("referee_errors"):
        raise ValueError(f"裁判错误：{report['referee_errors'][0].get('message')}")
    rows = report.get("rows", [])
    if len(rows) != 1 or rows[0].get("bot_name") != name:
        raise ValueError("裁判报告的选手身份与封存不匹配。")
    row = rows[0]
    expected = GAME_COUNTS[stage]
    games = row.get("games", [])
    if report.get("stage") != stage or report.get("official_count") != expected:
        raise ValueError(f"裁判开局数量或阶段不匹配，预期 {stage} {expected} 局。")
    if diagnostic := row.get("compile_error"):
        if games or report.get("midpoint_valid") or report.get("official_valid"):
            raise ValueError("裁判报告的编译状态与局数不一致。")
        if diagnostic.startswith(("compiler exited ", "compiler did not produce ")):
            raise ValueError(f"编译工具异常，无法确认选手源码是否有误：{diagnostic}")
        return row
    if (len(games) != expected or len({game.get("opening_id") for game in games}) != expected
            or any(game.get("replay_verified") is not True or game.get("start_floor") != 1 for game in games)
            or report.get("midpoint_valid" if stage == "mid" else "official_valid") is not True):
        raise ValueError(f"需要 {expected} 局完整、逐局复验通过的官方结果。")
    for game in games:
        for field in ("actions", "timing"):
            relative = game.get(field)
            path = (output / relative).resolve() if isinstance(relative, str) else None
            if path is None or not path.is_relative_to(output / "replays") or not path.is_file():
                raise ValueError(f"缺少逐局动作或计时记录：{game['opening_id']} ({field})")
    if stage == "mid":
        feedback_files(output, name, games)
    elif not (output / "leaderboard.md").is_file():
        raise ValueError("终场裁判报告缺少排行榜。")
    return row


def feedback_files(output, name, games):
    directory = output / "feedback" / name
    allowed = [directory / f"{game['opening_id']}.jsonl" for game in games]
    allowed.append(directory / "results.txt")
    if any(path.parent != directory or not path.is_file() or reparse_point(path.lstat()) for path in allowed):
        raise ValueError("缺少选手自己的玩家视角记录或中场摘要。")
    return allowed


def run_judge(stage, submission, output, name, jobs):
    compiler = compiler_path()
    command = [sys.executable, "-B", "-X", "utf8", "-u", str(PACKAGE / "organizer" / "judge.py"),
               "--stage", stage, "--bot", f"{name}={submission}", "--output", str(output),
               "--compiler", str(compiler), "--jobs", str(jobs), "--verify-replays", "--compact"]
    log_path = output.with_name(output.name + ".judge.log")
    say(f"正在评测并复验 {GAME_COUNTS[stage]} 局。裁判日志位于 {log_path}")
    with log_path.open("xb") as log:
        process = subprocess.Popen(command, cwd=PACKAGE, stdin=subprocess.DEVNULL, stdout=log,
                                   stderr=subprocess.STDOUT,
                                   creationflags=getattr(subprocess, "CREATE_NEW_PROCESS_GROUP", 0))
        try:
            code = process.wait()
        except KeyboardInterrupt:
            if os.name == "nt":
                subprocess.run(["taskkill.exe", "/T", "/F", "/PID", str(process.pid)],
                               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False)
            else:
                process.send_signal(signal.SIGTERM)
            process.wait()
            raise
    if code and not (output / "scores.json").exists():
        with log_path.open("rb") as log:
            log.seek(max(0, log_path.stat().st_size - 4000))
            tail = log.read().decode("utf-8", errors="replace").strip()
        raise ValueError(f"裁判进程退出（{code}）。\n{tail}\n完整日志：{log_path}")
    row = check_output(output, stage, name)
    if code and not (code == 1 and row.get("compile_error")):
        raise ValueError(f"裁判进程退出（{code}）。完整日志：{log_path}")
    return row


def publish_leaderboard(event, row):
    if row.get("compile_error"):
        summary = f"# 正式赛成绩\n\n{row['bot_name']} 的封存源码编译失败，实际评测 0 局，无排名。"
    else:
        summary = (f"# 正式赛成绩\n\n已完成并逐局复验 {GAME_COUNTS['final']} 局。\n\n"
                   "| 名次 | 选手 | 通关数 | 计分钱包总和 | 抵达 1-3 |\n"
                   "| ---: | --- | ---: | ---: | ---: |\n"
                   f"| {row['rank']} | {row['bot_name']} | {row['cleared_count']} | "
                   f"{row['final_coins_sum']} | {row['reached_1_3_count']} |")
    public = event.root / "public"
    public.mkdir(exist_ok=True)
    staged = public / "leaderboard.tmp"
    staged.write_text(summary.rstrip() + "\n", encoding="utf-8", newline="\n")
    staged.replace(public / "leaderboard.md")


def finish_stage(event, state, stage):
    candidate = state["sealed"].get(stage)
    if not candidate:
        raise ValueError("截止前没有取得可封存的源码。主持无法采用截止后的文件。")
    snapshot = event.private / "snapshots" / candidate["path"]
    if source_digest(read_sources(snapshot, source_files(snapshot))) != candidate["sha256"]:
        raise ValueError("封存源码的 SHA-256 不匹配。")
    output = None
    previous = state["runs"].get(stage)
    if previous:
        path = event.private / "runs" / previous
        try:
            row = check_output(path, stage, state["name"])
            output = path
        except (OSError, ValueError, KeyError):
            pass
    if output is None:
        output = event.private / "runs" / f"{stage}-{uuid4().hex[:12]}"
        state["runs"][stage] = output.name
        state.pop("error", None)
        event.save(state)
        row = run_judge(stage, snapshot, output, state["name"], state["jobs"])
    if stage == "final":
        publish_leaderboard(event, row)
    state["phase"] = "mid_ready" if stage == "mid" else "complete"
    state.pop("error", None)
    event.save(state)
    event.notice(state)
    if row.get("compile_error"):
        say(f"{stage} 封存源码编译失败，实际评测 0 局。主持诊断位于 {output / 'scores.json'}")
    else:
        say(f"{GAME_COUNTS[stage]} 局均已完成并复验通过。主持归档位于 {output}")
    if stage == "mid":
        say("请让选手保持待命，正式交付中场反馈或编译诊断时运行 resume。")
    else:
        say(f"可分享的赛果：{event.root / 'public' / 'leaderboard.md'}")


def stage_feedback(staging, output, name, row):
    if diagnostic := row.get("compile_error"):
        public_diagnostic = re.sub(r"(?i)[A-Z]:[\\/][^\r\n]*?[\\/]classic-arena-compile-[^\\/\r\n]+[\\/]sources[\\/]",
                                   "submission/", diagnostic)
        (staging / "results.txt").write_text(
            f"中场封存源码编译失败，实际评测 0 局。\n\n{public_diagnostic}\n", encoding="utf-8")
    else:
        for file in feedback_files(output, name, row["games"]):
            shutil.copy2(file, staging)


def recover_resume(event, state):
    pending = state.get("resume_pending")
    if not pending:
        return False
    marker = event.player / "feedback" / "resume.json"
    if not marker.exists():
        return False
    if read_json(marker).get("handoff_id") != pending["handoff_id"]:
        raise ValueError("中场反馈交接标记不匹配，请检查主持私有目录和选手工作区。")
    state.update(phase="second_half", started_at=pending["started_at"], deadline=pending["deadline"])
    del state["resume_pending"]
    event.save(state)
    event.notice(state)
    return True


def resume(event, state):
    if recover_resume(event, state):
        say(f"已恢复此前交付记录，原封卷时间 {date(state['deadline'])}。")
        return
    if state["phase"] != "mid_ready":
        raise ValueError("只有通过中场复验并等待交付时才能恢复一次。")
    destination = event.player / "feedback"
    if destination.exists():
        raise ValueError(f"中场反馈路径已存在：{destination}。请先检查该目录。")
    output = event.private / "runs" / state["runs"]["mid"]
    mid_row = check_output(output, "mid", state["name"])
    with TemporaryDirectory(prefix="handoff-", dir=event.private) as name:
        staging = Path(name) / "feedback"
        staging.mkdir()
        stage_feedback(staging, output, state["name"], mid_row)
        started_at = time.time()
        pending = {"handoff_id": uuid4().hex, "started_at": started_at, "deadline": started_at + DURATION_SECONDS}
        put_json(staging / "resume.json", {**pending, "phase": "second_half",
                 "message": "后半程现已开始。阅读本目录反馈计入 30 分钟。",
                 "local_deadline": date(pending["deadline"])})
        state["resume_pending"] = pending
        event.save(state)
        staging.rename(destination)
    recover_resume(event, state)
    say(f"反馈与恢复通知已交付：{destination}。后半程封卷时间 {date(state['deadline'])}。")


def watch(event, state):
    if state["phase"] == "mid_ready":
        recover_resume(event, state)
    if state["phase"] in {"first_half", "second_half"}:
        stage = "mid" if state["phase"] == "first_half" else "final"
        last_inventory = captured = last_error = None
        say(f"正在监看 {stage} 提交。封卷时间 {date(state['deadline'])}。")
        while time.time() < state["deadline"]:
            try:
                inventory = source_files(event.player / "submission")
                if inventory == last_inventory and inventory != captured:
                    stage_snapshot(event, state, stage, inventory)
                    captured = inventory
                last_inventory = inventory
                last_error = None
            except (OSError, ValueError) as error:
                last_inventory = None
                if str(error) != last_error:
                    say(f"暂未取得新快照。{error}")
                    last_error = str(error)
            time.sleep(max(0, min(POLL_SECONDS, state["deadline"] - time.time())))
        seal(event, state, stage)
    if state["phase"] in {"mid_sealed", "final_sealed"}:
        try:
            finish_stage(event, state, state["phase"].split("_", 1)[0])
        except (OSError, ValueError, RuntimeError, KeyError, subprocess.SubprocessError) as error:
            state["error"] = str(error)
            event.save(state)
            raise
    elif state["phase"] == "prepared":
        raise ValueError("先用 start 开始前半程。")
    else:
        status(event)


def status(event):
    state = event.read()
    labels = {"prepared": "待开赛", "first_half": "前半程", "mid_sealed": "已封卷，等待中场评测",
              "mid_ready": "中场反馈已备妥，后半程尚未开始", "second_half": "后半程",
              "final_sealed": "已封卷，等待终场评测", "complete": "终场已完成"}
    say(f"赛事阶段：{labels[state['phase']]}")
    if deadline := state.get("deadline"):
        say(f"最近一段开发封卷时间：{date(deadline)}")
    for stage in GAME_COUNTS:
        snapshot = state["sealed"].get(stage) or state["last_snapshot"].get(stage)
        if snapshot:
            label = "封存源码" if stage in state["sealed"] else "最近留档"
            say(f"{stage} {label}：{snapshot['sha256']}，{date(snapshot['seen_at'])}")
        if run := state["runs"].get(stage):
            say(f"{stage} 裁判归档：{event.private / 'runs' / run}")
    if error := state.get("error"):
        say(f"最近错误：{error}")


def event_ancestor(path):
    return next((ancestor for ancestor in (path, *path.parents)
                 if (ancestor / "private" / "event.json").is_file()), None)


def evaluate(args):
    source = args.submission.absolute()
    resolved_source = source.resolve()
    output = args.output.resolve()
    if output.exists() or output.is_relative_to(resolved_source) or event_ancestor(output):
        raise ValueError("QA 输出须使用独立的新目录。")
    if event_root := event_ancestor(resolved_source):
        event = Event(event_root)
        sealed = {event.private / "snapshots" / snapshot["path"]
                  for snapshot in event.read()["sealed"].values()}
        if resolved_source not in sealed:
            raise ValueError("QA 只能读取已封存源码，不能读取尚未封存的赛事工作区或留档。")
    output.parent.mkdir(parents=True, exist_ok=True)
    contents = read_sources(source, source_files(source))
    say(f"QA 固定源码 SHA-256：{source_digest(contents)}")
    with TemporaryDirectory(prefix="pulse-qa-", dir=output.parent) as temporary:
        snapshot = Path(temporary) / "sources"
        write_sources(snapshot, contents)
        row = run_judge(args.stage, snapshot, output, args.name, args.jobs)
        if row.get("compile_error"):
            raise ValueError(f"QA 封存源码编译失败，实际评测 0 局。诊断位于 {output / 'scores.json'}")
    say(f"QA 完成。{GAME_COUNTS[args.stage]} 局全部复验通过。报告位于 {output / 'scores.json'}")


def positive_int(value):
    number = int(value)
    if number < 1:
        raise argparse.ArgumentTypeError("任务数应为正整数。")
    return number


def bot_name(value):
    if not re.fullmatch(r"[A-Za-z0-9](?:[A-Za-z0-9_.-]{0,30}[A-Za-z0-9_-])?", value):
        raise argparse.ArgumentTypeError("选手名使用 1–32 个英数字、点、下划线或横杠，以英数字开头且不以点结尾。")
    return value


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--event", type=Path, help="与主持包分开的赛事目录，放在子命令前")
    subcommands = parser.add_subparsers(dest="command", required=True)
    for command, help_text in (("init", "初始化新赛事和独立选手工作区"), ("start", "开赛并持续监看到封卷"),
                                ("status", "查看赛事状态"), ("watch", "接续监看或重新运行同一份封存源码的评测"),
                                ("resume", "交付中场反馈与恢复通知，持续监看到终场封卷"),
                                ("evaluate", "独立 QA，评测预先封存的源码")):
        subcommand = subcommands.add_parser(command, help=help_text)
        if command in {"init", "evaluate"}:
            subcommand.add_argument("--name", type=bot_name, default="Entrant")
            subcommand.add_argument("--jobs", type=positive_int, default=min(4, os.cpu_count() or 1))
        if command in {"start", "resume"}:
            subcommand.add_argument("--no-watch", action="store_true", help="返回终端，须立即另跑 watch 持续留档")
        if command == "evaluate":
            subcommand.add_argument("--stage", choices=GAME_COUNTS, required=True)
            subcommand.add_argument("--submission", type=Path, required=True)
            subcommand.add_argument("--output", type=Path, required=True)
    replay = subcommands.add_parser("replay", help="按局号重建并导出一份完整观战 HTML")
    replay.add_argument("opening_id")
    replay.add_argument("--results", type=Path, help="独立归档目录（内含 scores.json）")
    replay.add_argument("--stage", choices=GAME_COUNTS, default="final", help="赛事目录下的阶段")
    replay.add_argument("--name", help="多选手归档中要导出的选手")
    args = parser.parse_args()
    if args.command == "replay":
        if bool(args.results) == bool(args.event):
            parser.error("指定 --results 归档目录，或在 replay 前指定 --event 赛事目录。")
        if args.event:
            event = Event(args.event.resolve())
            run = event.read()["runs"].get(args.stage)
            if not run:
                raise ValueError("赛事尚未生成该阶段的成绩。")
            directory = event.private / "runs" / run
        else:
            directory = args.results.resolve()
        sys.path.insert(0, str(PACKAGE / "organizer"))
        from tournament.export_match_replay import export_match
        say(f"观战回放：{export_match(directory, args.opening_id, args.name)}")
        return
    if args.command == "evaluate":
        if args.event is not None:
            parser.error("独立 QA 不使用 --event。")
        evaluate(args)
        return
    if args.event is None:
        parser.error("请在子命令前传入 --event 赛事目录。")
    event = Event(args.event.resolve())
    if args.command == "init":
        init(event, args)
    elif args.command == "status":
        status(event)
    else:
        with event.lock():
            state = event.read()
            if args.command == "start":
                start(event, state)
            elif args.command == "resume":
                resume(event, state)
            if not getattr(args, "no_watch", False):
                watch(event, state)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        print("主持监看已中断。已落盘的阶段计时、源码快照和评测记录仍有效。用 watch 接续。", file=sys.stderr)
        sys.exit(130)
    except (OSError, ValueError, RuntimeError, KeyError, subprocess.SubprocessError) as error:
        print(f"主持命令失败：{error}", file=sys.stderr)
        sys.exit(1)
