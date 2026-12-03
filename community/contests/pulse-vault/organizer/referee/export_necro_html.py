"""Export a v1.2, v1.3, or v1.4 replay to the referee's offline spectator HTML."""

from __future__ import annotations

import argparse
import base64
import json
import os
import secrets
from pathlib import Path
from tempfile import NamedTemporaryFile
from urllib.parse import quote


TEMPLATE = Path(__file__).with_name("necro_viewer.html")
DATA_NODE = '<script id="replay-data" type="application/json"></script>'
LOCAL_MUSIC_NODE = '<script id="local-music-data" type="application/json"></script>'


def shared_music_tag(output: Path) -> str | None:
    """Use only soundtrack and output locations opted into by the local user."""
    profile = Path(os.environ.get("LOCALAPPDATA") or Path.home() / ".config") / "PulseVault" / "local-music.json"
    if not profile.is_file():
        return None
    settings = json.loads(profile.read_text(encoding="utf-8-sig"))
    directory = output.resolve().parent
    if not any(directory.is_relative_to(Path(root).resolve()) for root in settings["replay_roots"]):
        return None
    bundle = Path(settings["music_bundle"]).resolve()
    if not bundle.is_file():
        return None
    if bundle.drive == directory.drive:
        url = quote(Path(os.path.relpath(bundle, directory)).as_posix())
    else:
        url = bundle.as_uri()
    return f'<script src="{url}"></script>'


def link_shared_music(page: str, tag: str) -> str:
    nonce = secrets.token_urlsafe(18)
    policy = "script-src 'unsafe-inline';"
    # A nonce in script-src would disable the viewer's existing inline script.
    # Authorize both the first-party player and the local soundtrack loader.
    if page.count(policy) != 1 or page.count(LOCAL_MUSIC_NODE) != 1:
        raise ValueError("本地原声导出需要观战页的脚本策略和音乐节点。")
    return (page.replace(policy, f"script-src 'nonce-{nonce}';", 1)
            .replace("<script>", f'<script nonce="{nonce}">')
            .replace(LOCAL_MUSIC_NODE, tag.replace("<script ", f'<script nonce="{nonce}" '), 1))


def embed_local_music(page: str, replay: dict, music_dir: Path | None, *, output: Path | None = None) -> str:
    """Optionally embed local Zone 1 OST tracks for private offline viewing/recording only."""
    if music_dir is None:
        tag = None
        if tag:
            return link_shared_music(page, tag)
        return page
    if page.count(LOCAL_MUSIC_NODE) != 1:
        raise ValueError("观战模板缺少本地音乐数据节点。")
    depths = sorted({int(d["depth"]) for d in replay.get("depths", []) if d.get("depth") in (1, 2, 3)}) or [1, 2, 3]
    tracks: dict[str, str] = {}
    for depth in depths:
        for ext in (".ogg", ".mp3", ".wav"):
            candidate = music_dir / f"zone1_{depth}{ext}"
            if candidate.is_file():
                tracks[str(depth)] = base64.b64encode(candidate.read_bytes()).decode("ascii")
                break
    if not tracks:
        raise ValueError(f"在 {music_dir} 中未找到 zone1_1 / zone1_2 / zone1_3 音频文件。")
    payload = json.dumps(tracks, ensure_ascii=True, separators=(",", ":"))
    return page.replace(LOCAL_MUSIC_NODE, LOCAL_MUSIC_NODE.replace("</script>", payload + "</script>"), 1)


def spectator_path(replay_path: Path) -> Path:
    name = replay_path.stem.removesuffix(".replay")
    return replay_path.with_name(f"{name}.spectator.html")


def export_html(replay_path: Path, output_path: Path, *, music_dir: Path | None = None) -> None:
    """Embed the original replay data without rewriting its vocabulary or fields."""
    if replay_path.resolve() == output_path.resolve():
        raise ValueError("回放与观战页必须使用不同的文件路径。")
    with replay_path.open(encoding="utf-8") as source:
        replay = json.load(source)
    if not isinstance(replay, dict) or replay.get("schema_version") not in ("1.2", "1.3", "1.4"):
        raise ValueError("观战器支持 v1.2、v1.3 和 v1.4 回放。")

    # An unescaped '<' can close the inert script node or change its parse state.
    payload = json.dumps(replay, ensure_ascii=True, allow_nan=False, separators=(",", ":"))
    payload = payload.replace("<", r"\u003c")
    template = TEMPLATE.read_text(encoding="utf-8")
    if template.count(DATA_NODE) != 1:
        raise ValueError("观战模板需要且只允许一个回放数据节点。")
    page = template.replace(DATA_NODE, DATA_NODE.replace("</script>", payload + "</script>"), 1)
    page = embed_local_music(page, replay, music_dir, output=output_path)

    staged = None
    try:
        with NamedTemporaryFile(
            "w", dir=output_path.parent, encoding="utf-8", newline="\n", delete=False
        ) as temporary:
            staged = Path(temporary.name)
            temporary.write(page)
        staged.replace(output_path)
    finally:
        if staged is not None:
            staged.unlink(missing_ok=True)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("replay", type=Path, help="回放 JSON")
    parser.add_argument("output", type=Path, nargs="?", help="观战 HTML，默认存到回放旁边")
    parser.add_argument("--music-dir", type=Path, default=None,
                        help="可选：仅限本地私用，内嵌 Steam data/music 中的 zone1_1~3 音乐（切勿上传公开仓库）")
    args = parser.parse_args()
    try:
        export_html(
            args.replay,
            args.output if args.output is not None else spectator_path(args.replay),
            music_dir=args.music_dir,
        )
    except (OSError, ValueError) as error:
        parser.exit(1, f"{parser.prog}: {error}\n")


if __name__ == "__main__":
    main()
