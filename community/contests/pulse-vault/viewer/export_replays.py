"""Export the public record replays from one or more official final archives."""

import argparse
import base64
import gzip
import html
import json
import re
import sys
from functools import lru_cache
from hashlib import sha256
from pathlib import Path
from tempfile import TemporaryDirectory


HERE = Path(__file__).resolve().parent
sys.dont_write_bytecode = True
sys.path.insert(0, str(HERE.parent / "organizer"))

from referee.classic_simulator.arena_clean import make_arena_game
from referee.classic_simulator.spectator import export_native_html
from referee.classic_simulator.standalone import play_action_tape
from tournament.run_classic_tournament import _load_openings, _stage_manifest


RECORDS = {
    "Sol": (64, 207, 249),
    "Astra": (217, 93, 44),
    "Neon": (159, 165, 165),
    "Hydrogen": (123, 182, 182),
    "Carbon": (148, 165, 181),
}
WORLD_FIELDS = (
    "active_bombs", "chests", "enemies", "ground_items", "player",
    "shop_stock", "signals", "traps", "true_tiles",
)
ENEMY_FIELDS = (
    "ai_state", "appeared", "awake", "disguise", "facing", "falling", "flee_dir",
    "grabbing", "headless", "hp", "id", "in_water", "is_boss", "max_hp", "native_id",
    "native_type", "patrol_dir", "phase", "phased_out", "previous_pos", "primed", "shield",
    "split", "state_dir", "telegraph", "translucent", "type", "variant", "verticalShield", "x", "y",
)
def fields(data, names):
    return {name: data[name] for name in names if name in data}


def world(snapshot):
    return {
        **fields(snapshot, WORLD_FIELDS),
        "enemies": [fields(enemy, ENEMY_FIELDS) for enemy in snapshot["enemies"]],
    }


@lru_cache(maxsize=1)
def registered_openings():
    return {opening.opening_id: opening for opening in _load_openings(_stage_manifest("final"))}


def archive_path(root, relative):
    path = (root / relative).resolve()
    if not path.is_relative_to(root.resolve() / "replays"):
        raise ValueError("Replay source is outside the archive's replays directory")
    return path


def checked_replay(root, row, game, opening_digests):
    bot = row["bot_name"]
    opening_id = game["opening_id"]
    label = f"{bot} {opening_id}"
    if (not game["replay_verified"] or not game["cleared"] or game["depth"] != 3
            or game["exit_reason"] != "STAIRS" or game["start_floor"] != 1 or game["timeouts"]):
        raise ValueError(f"{label}: expected a replay-verified three-floor clear without timeouts")
    expected_digest = game.get("replay_sha256")
    if "replay" in game:
        data = archive_path(root, game["replay"]).read_bytes()
    elif "replay_gzip" in game:
        data = gzip.decompress(archive_path(root, game["replay_gzip"]).read_bytes())
    else:
        if not isinstance(expected_digest, str) or re.fullmatch(r"[0-9a-f]{64}", expected_digest) is None:
            raise ValueError(f"{label}: action-only replay requires a valid replay_sha256 in scores.json")
        opening = registered_openings().get(opening_id)
        if opening is None or opening.digest != opening_digests.get(opening_id):
            raise ValueError(f"{label}: opening SHA-256 differs from scores.json")
        simulator = make_arena_game(opening.source, bot_name=bot, start_floor=1, stage="final",
                                    rules_version=game["rules_version"], yellow_to_black=game.get("yellow_to_black"))
        play_action_tape(simulator, archive_path(root, game["actions"]))
        data = simulator.replay_bytes()
    digest = sha256(data).hexdigest()
    if "replay_sha256" in game and digest != expected_digest:
        raise ValueError(f"{label}: replay SHA-256 differs from scores.json")
    replay = json.loads(data)
    meta = replay["meta"]
    for name in ("cleared", "depth", "exit_reason", "final_coins", "reason", "total_beats", "total_kills"):
        if game[name] != meta[name]:
            raise ValueError(f"{label}: {name} differs from scores.json")
    if meta["bot_name"] != bot or meta["opening_id"] != opening_id:
        raise ValueError(f"{label}: replay entrant or opening differs from scores.json")
    return replay, digest


def compact_replay(replay):
    depths = []
    picked = spent = 0
    for depth in replay["depths"]:
        frames = []
        for frame in depth["frames"]:
            for event in frame["events"]:
                if event["kind"] == "PICKUP" and event["item"]["kind"] == "COINS":
                    picked += event["item"]["amount"]
                if event["kind"] == "SHOP_PURCHASE":
                    spent += event["price"]
            frames.append({
                **world(frame),
                **fields(frame, ("action", "beat", "events", "turn_id")),
                "player_observation": frame["player_observation"],
            })
        frames[-1]["player_view"] = depth["frames"][-1]["player_view"]
        depths.append({
            **fields(depth, ("depth", "width", "height", "max_beats")),
            "opening": world(depth["opening"]),
            "observation": fields(depth["observation"], ("beat", "turn_id")),
            "frames": frames,
        })
    meta = fields(replay["meta"], ("bot_name", "mode", "opening_id", "reason", "final_coins", "total_beats"))
    if sum(len(depth["frames"]) for depth in depths) != meta["total_beats"]:
        raise ValueError("Frame count differs from the official beat count")
    if depths[0]["opening"]["player"]["coins"] + picked - spent != meta["final_coins"]:
        raise ValueError("Pickup and purchase events do not reconcile with the final wallet")
    if depths[-1]["frames"][-1]["player_view"]["player"]["coins"] != meta["final_coins"]:
        raise ValueError("Final visible wallet differs from scores.json")
    meta.update(picked=picked, spent=spent)
    return {"depths": depths, "meta": meta, "schema_version": replay["schema_version"]}


def packed_payload(replay):
    # Validate before compression so resource references cannot be hidden inside the payload.
    content = json.dumps(replay, ensure_ascii=False)
    if re.search(r'data:audio|file:/|[A-Za-z]:[\\/]|"\\\\\\\\', content, re.I):
        raise ValueError("Unexpected audio or absolute local path in the public replay data")

    # Intern equal lists and dictionaries before compressing. The map and visibility
    # lists repeat across beats, frequently with a few changed coordinates.
    nodes = []
    cache = {}

    def visit(value):
        if isinstance(value, dict):
            node = {key: visit(child) for key, child in value.items()}
        elif isinstance(value, list):
            node = [visit(child) for child in value]
        else:
            return value
        key = json.dumps(node, separators=(",", ":"), ensure_ascii=False)
        if key not in cache:
            cache[key] = len(nodes)
            nodes.append(key)
        return [cache[key]]

    root = visit(replay)[0]
    assert root == len(nodes) - 1
    packed = ("[" + ",".join(nodes) + "]").encode()
    return base64.b64encode(gzip.compress(packed, mtime=0)).decode("ascii")


def replace_once(source, old, new):
    if source.count(old) != 1:
        raise ValueError(f"Official viewer marker changed: {old}")
    return source.replace(old, new, 1)


def remove_section(source, start, end):
    left = source.index(start)
    return source[:left] + source[source.index(end, left):]


UNPACK = '''  async function loadRecord() {
    try {
      const embedded = byId("replay-data").textContent.trim();
      if (typeof DecompressionStream === "undefined") {
        throw new Error("此浏览器缺少解压功能，请用较新的浏览器打开。");
      }
      const bytes = Uint8Array.from(atob(embedded), character => character.charCodeAt(0));
      const data = new Blob([bytes]).stream().pipeThrough(new DecompressionStream("gzip"));
      const nodes = JSON.parse(await new Response(data).text());
      const unpack = value => Array.isArray(value) ? nodes[value[0]] : value;
      for (let i = 0; i < nodes.length; i++) {
        const node = nodes[i];
        nodes[i] = Array.isArray(node)
          ? node.map(unpack)
          : Object.fromEntries(Object.entries(node).map(([key, value]) => [key, unpack(value)]));
      }
      startReplay(nodes.at(-1), false);
    } catch (error) {
      setStatus("无法读取内嵌回放。 " + error.message, true);
    }
  }
  void loadRecord();
'''


def release_template():
    with TemporaryDirectory() as directory:
        source = Path(directory) / "empty.json"
        output = source.with_suffix(".html")
        source.write_text(json.dumps({"meta": {"evidence_status": "arena_clean_opening", "mode": "classic_arena_clean"},
                                      "schema_version": "classic-native-replay/v1", "depths": []}), encoding="utf-8")
        export_native_html(source, output)
        official = output.read_text(encoding="utf-8")

    page, script = official.split("  <script>\n", 1)
    script = script.split("  </script>", 1)[0]
    style = re.search(r"  <style>\n(.*?)  </style>", page, re.S)
    if style is None:
        raise ValueError("Official viewer stylesheet changed")
    css = re.sub(r'^    (?:\.audio-group|#audio-toggle\[[^\n]+\]|#audio-badge) [^\n{]*\{[^}]*\}\n', '', style[1], flags=re.M) + '''
    .back { color:var(--warm); text-underline-offset:.24em; }
    #record-totals { color:var(--muted); margin:.25rem 0 0; }
    #classic-input-json { max-height:22rem; overflow:auto; }
    '''
    page = page[:style.start()] + '  <link rel="stylesheet" href="../replay.css">' + page[style.end():]
    page = replace_once(page, "script-src 'unsafe-inline'; style-src 'unsafe-inline';",
                        "script-src 'self' file:; style-src 'self' file:;")
    page = replace_once(page, "<title>节奏地牢 · 观战回放</title>", "<title>{{TITLE}}</title>")
    page = replace_once(page, '<h1>节奏地牢</h1>', '<h1>脉冲地宫</h1>')
    page = re.sub(r'<p class="subtitle">.*?</p>', '<p class="subtitle">v1.9.9 终场观战</p>', page, count=1)
    page = re.sub(r'<label class="file-button">打开回放.*?</label>', '<a class="back" href="../index.html">返回回放目录</a>', page, count=1)
    page = replace_once(page, '<title>{{TITLE}}</title>',
                        '<title>{{TITLE}}</title>\n  <meta name="pulse-vault-replay-sha256" content="{{SHA256}}">')
    page = replace_once(page, '<p id="replay-details"></p>', '<p id="replay-details"></p><p id="record-totals"></p>')
    page = replace_once(page, '<strong>打开一份 v1.2、v1.3 或 v1.4 回放</strong>\n            <span>选择 JSON 文件，或把文件拖到窗口里。</span>',
                        '<strong>正在读取本局回放</strong><span>回放数据随页面附带。</span>')
    page = remove_section(page, '            <div class="audio-group"', '            <span class="key-hint">')
    page = replace_once(page, '空格播放 · ← → 逐拍 · M 静音', '空格播放 · ← → 逐拍')
    page = replace_once(page, ' style="max-height:22rem;overflow:auto"', '')
    page = replace_once(page, '<span id="hud-think"></span>', '')
    page = re.sub(r'<script id="replay-data".*?</script>', '<script id="replay-data" type="application/octet-stream">{{DATA}}</script>', page, count=1)
    page = replace_once(page, '  <script id="local-music-data" type="application/json"></script>', '  <script src="../replay.js"></script>')
    page += '</body>\n</html>\n'

    script = remove_section(script, '  // --- Crypt of the NecroDancer', '  const playback =')
    script = replace_once(script, 'anchorSongSec:0, anchorAudioTime:null, anchorPerfSec:0', 'anchorSongSec:0, anchorPerfSec:0')
    script = remove_section(script, '  function midiHz(', '  function frameLayer(')
    script = remove_section(script, '  function ensureAudioContext(', '  function drawBeatBar(')
    script = remove_section(script, '  function detectMusicLayer(', '  function syncPlaybackClock(')
    script = remove_section(script, '    const ac = ensureAudioContext();', '  function currentSongSec(')
    clock = '  function currentSongSec() {\n'
    script = replace_once(script, clock, '  }\n\n' + clock)
    script = remove_section(script, '    const ac = audio.ctx;', '    return playback.anchorSongSec + Math.max(0, performance.now()')
    script = replace_once(script, 'function syncPlaybackClock(restartAudio = true)', 'function syncPlaybackClock()')
    script = script.replace('syncPlaybackClock(true)', 'syncPlaybackClock()')
    script = remove_section(script, '        if (!audio.buffers[newLayer])', '        playback.beatPhase =')
    script = script.replace('    updateAudioBadge(scene);\n', '').replace('    updateAudioBadge();\n', '')
    script = script.replace('    stopOstSource();\n', '').replace('      playFrameSfx(scene, playback.speed);\n', '')
    script = replace_once(script, '      const scene = sceneAtCurrentFrame();\n      render();', '      render();')
    script = replace_once(script, '    const ac = ensureAudioContext();\n', '')
    script = remove_section(script, '    if (ac && ac.state === "suspended")', '    enqueue();')
    script = remove_section(script, '  async function openFile(', '  byId("play").addEventListener(')
    script = remove_section(script, '    else if (event.code==="KeyM")', ' else return;')
    script = remove_section(script, '  const embeddedMusic =', '  const embedded =')
    script = script[:script.index('  const embedded =')] + UNPACK
    script = remove_section(script, '    setText("hud-think",', '    const list = byId("events");')
    script = replace_once(script, '      const hasPublicFrames = depth.frames[0]?.player_observation != null;', '      const hasPublicFrames = true;')
    script = remove_section(script, '        const bot = frame?.observation;', '        validateView(frame,')
    script = replace_once(script, '        validateView(bot,bot?.tiles,depth.width,depth.height,currentRules);\n', '')
    script = remove_section(script, '          bot.turn_id === frame.turn_id', '          Array.isArray(frame.events)')
    script = replace_once(script, 'Object.hasOwn(actionNames,frame.action) && Number.isFinite(frame.think_ms)', 'Object.hasOwn(actionNames,frame.action)')
    script = replace_once(script, '    const context = "经典正式赛 · 净化开局";', '''    const context = `终场 ${meta.opening_id} · 三层通关`;
    setText("record-totals", `${meta.total_beats} 拍 · 终局钱包 ${meta.final_coins} 金 · 累计赚金 ${meta.picked} 金`);''')
    for marker in ("AudioContext", "local-music", "data:audio", "file://", "http://", "https://"):
        if marker in page or marker in script:
            raise ValueError(f"Unexpected resource in the release template: {marker}")
    return page, css, script


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("scores", type=Path, nargs="+", help="One or more verified v1.9.9 final scores.json files")
    parser.add_argument("--output", type=Path, default=HERE, help="Viewer directory for the generated assets")
    args = parser.parse_args()
    page, css, script = release_template()
    outputs = []
    exported = set()
    for path in args.scores:
        scores = json.loads(path.read_bytes())
        if (not scores["official_valid"] or scores["stage"] != "final" or scores["official_count"] != 250
                or scores["rules_version"] != "classic-hidden-encounters/v17"):
            raise ValueError(f"{path.name}: expected the verified 250-map v1.9.9 final")
        opening_digests = {opening["opening_id"]: opening["sha256"] for opening in scores["openings"]}
        for row in scores["rows"]:
            bot = row["bot_name"]
            if bot not in RECORDS or bot in exported:
                raise ValueError(f"Unexpected or duplicate entrant in the supplied final archives: {bot}")
            exported.add(bot)
            games = {game["opening_id"]: game for game in row["games"]}
            for number in dict.fromkeys(RECORDS[bot]):
                game = games[f"fresh-{number:03}"]
                replay, digest = checked_replay(path.parent, row, game, opening_digests)
                record = compact_replay(replay)
                title = html.escape(f"{bot} #{number:03} · 脉冲地宫")
                content = (page.replace("{{TITLE}}", title)
                           .replace("{{SHA256}}", digest)
                           .replace("{{DATA}}", packed_payload(record)))
                outputs.append((f"{bot.lower()}-{number:03}.html", content, record["meta"]))

    directory = args.output / "replays"
    directory.mkdir(parents=True, exist_ok=True)
    (args.output / "replay.css").write_text(css, encoding="utf-8", newline="\n")
    (args.output / "replay.js").write_text(script, encoding="utf-8", newline="\n")
    for name, content, meta in outputs:
        output = directory / name
        output.write_text(content, encoding="utf-8", newline="\n")
        print(name, output.stat().st_size, meta, flush=True)


if __name__ == "__main__":
    main()
