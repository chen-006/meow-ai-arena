"""Export the ten public record replays from the official final scores.json."""

import argparse
import base64
import gzip
import html
import json
import re
import sys
from pathlib import Path
from tempfile import TemporaryDirectory


HERE = Path(__file__).resolve().parent
sys.dont_write_bytecode = True
sys.path.insert(0, str(HERE.parent / "organizer"))

from referee.classic_simulator.spectator import export_native_html


RECORDS = {
    "Sol": (64, 207, 249),
    "Astra": (217, 93, 44),
    "Neon": (159, 165, 165),
    "Hydrogen": (123, 182, 182),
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


def checked_replay(root, row, game):
    replay = json.loads((root / game["replay"]).read_bytes())
    meta = replay["meta"]
    for name in ("cleared", "depth", "exit_reason", "final_coins", "reason", "total_beats", "total_kills"):
        if game[name] != meta[name]:
            raise ValueError(f"{row['bot_name']} {game['opening_id']}: {name} differs from scores.json")
    if meta["bot_name"] != row["bot_name"] or meta["opening_id"] != game["opening_id"]:
        raise ValueError("Replay filename and recorded entrant/opening differ")
    if not game["replay_verified"] or not game["cleared"] or game["depth"] != 3 or game["timeouts"]:
        raise ValueError("Expected replay-verified three-floor clear without timeouts")
    return replay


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
    page = re.sub(r'<label class="file-button">打开回放.*?</label>', '<a class="back" href="../index.html">返回十局目录</a>', page, count=1)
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
    parser.add_argument("scores", type=Path, help="The verified v1.9.9 final scores.json")
    args = parser.parse_args()
    scores = json.loads(args.scores.read_bytes())
    if not scores["official_valid"] or scores["stage"] != "final" or scores["rules_version"] != "classic-hidden-encounters/v17" or scores["official_count"] != 250:
        raise ValueError("Expected the verified 250-map v1.9.9 final")
    page, css, script = release_template()
    (HERE / "replay.css").write_text(css, encoding="utf-8", newline="\n")
    (HERE / "replay.js").write_text(script, encoding="utf-8", newline="\n")
    directory = HERE / "replays"
    directory.mkdir(exist_ok=True)
    for row in scores["rows"]:
        bot = row["bot_name"]
        for number in dict.fromkeys(RECORDS[bot]):
            opening_id = f"fresh-{number:03}"
            game = next(game for game in row["games"] if game["opening_id"] == opening_id)
            record = compact_replay(checked_replay(args.scores.parent, row, game))
            title = html.escape(f"{bot} #{number:03} · 脉冲地宫")
            output = directory / f"{bot.lower()}-{number:03}.html"
            output.write_text(page.replace("{{TITLE}}", title).replace("{{DATA}}", packed_payload(record)),
                              encoding="utf-8", newline="\n")
            print(output.name, output.stat().st_size, record["meta"], flush=True)


if __name__ == "__main__":
    main()
