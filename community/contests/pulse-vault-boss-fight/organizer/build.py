"""Build the v0.9.7 simulator and starter with C++20 g++."""

from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import shutil
import subprocess


ROOT = Path(__file__).resolve().parent
PRACTICE = ROOT / "practice"
SIMULATOR = "boss_sim.exe"
STARTER = "starter.exe"
PRACTICE_FILES = (
    "README.md",
    "开赛说明.txt",
    "practice.py",
    "compile_bot.py",
    "equipment.json",
    "starter.cpp",
    "examples/lab.json",
    "examples/loadout.json",
    "examples/throw_demo.py",
    "submission/bot.cpp",
    "submission/loadout.json",
    "third_party/nlohmann/json.hpp",
    "third_party/nlohmann/LICENSE.MIT",
)
PROGRAMS = (SIMULATOR, STARTER)
KIT_FILES = (*PRACTICE_FILES, *PROGRAMS)


def compiler_path(requested):
    requested_path = Path(requested).expanduser()
    path = requested_path if requested_path.is_file() else shutil.which(requested)
    if not path:
        raise ValueError(f"g++ was not found: {requested}. Pass --compiler with its path.")
    return Path(path).resolve(strict=True)


def practice_source(name):
    path = Path(name)
    return (ROOT if path.parts[0] == "third_party" else PRACTICE) / path


def simulator_sources():
    return (
        *sorted((ROOT / "src").glob("*.cpp")),
        *sorted((ROOT / "src").glob("*.hpp")),
        ROOT / "third_party" / "nlohmann" / "json.hpp",
        ROOT / "third_party" / "nlohmann" / "LICENSE.MIT",
    )


def run_compile(compiler, stage, arguments):
    temporary = str(stage / "tmp")
    env = {**os.environ, "TMP": temporary, "TEMP": temporary, "TMPDIR": temporary,
           "SOURCE_DATE_EPOCH": "0"}
    subprocess.run([str(compiler), *arguments], cwd=stage, env=env, check=True)


def build_kit(compiler, stage, sources):
    for name, data in sources.items():
        path = Path(name)
        destination = stage / path
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_bytes(data)
    kit = stage / "kit"
    for name in PRACTICE_FILES:
        destination = kit / name
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(practice_source(name), destination)
    (stage / "tmp").mkdir()
    (stage / "obj").mkdir()
    sources = sorted((stage / "src").glob("*.cpp"))
    if not sources:
        raise ValueError("no C++ sources found in src/")
    compile_flags = ["-std=c++20", "-O2", "-Ithird_party", "-Isrc"]

    def compile_one(source):
        object_file = f"obj/{source.stem}.o"
        run_compile(compiler, stage, [*compile_flags, "-c", f"src/{source.name}", "-o", object_file])
        return object_file

    with ThreadPoolExecutor(max_workers=min(5, len(sources))) as pool:
        objects = list(pool.map(compile_one, sources))
    link_flags = ["-static"] if os.name == "nt" else []
    run_compile(compiler, stage, [*link_flags, *objects, "-o", f"kit/{SIMULATOR}"])
    run_compile(compiler, stage, [*compile_flags, *link_flags, "kit/starter.cpp", "-o", f"kit/{STARTER}"])

    catalog = json.loads((kit / "equipment.json").read_text(encoding="utf-8-sig"))
    built_catalog = json.loads(subprocess.check_output(
        [str(kit / SIMULATOR), "--equipment-catalog"], cwd=stage, timeout=10,
    ))
    if built_catalog != catalog:
        raise ValueError("practice/equipment.json differs from the simulator catalog")
    return kit
