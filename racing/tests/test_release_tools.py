"""Portable regression fixtures; no real referee, contestants, model CLI, or network."""
import argparse
import ast
import importlib.util
import json
import os
import pathlib
from pathlib import Path
import shutil
import sys
import tempfile
import time
import types
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
PUBLIC = ROOT / "organizer/公共.py"


def load(path, name):
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def extract(path, name, namespace, cls=None):
    # Importing 公共.py would start platform-specific setup; test just the
    # actual function bodies, supplying controlled dependencies.
    tree = ast.parse(path.read_text(encoding="utf-8"))
    scope = tree.body if cls is None else next(n for n in tree.body if isinstance(n, ast.ClassDef) and n.name == cls).body
    node = next(n for n in scope if isinstance(n, ast.FunctionDef) and n.name == name)
    exec(compile(ast.Module(body=[node], type_ignores=[]), str(path), "exec"), namespace)
    return namespace[name]


class BuildTests(unittest.TestCase):
    def test_both_stage_builders(self):
        for stage in ("阶段一", "阶段二"):
            with self.subTest(stage=stage), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                mod = load(ROOT / "workspace" / stage / "build.py", "builder")
                mod.H = root
                src = root / "player.cpp"
                src.write_bytes(b'#include "driver.hpp"\r\nint main(){return v;}\r\n')
                (root / "driver.hpp").write_bytes("const int v=3; // 中文\r\n".encode())
                expected = mod.merge(src)
                c1, c2 = root / "custom.exe", root / "other.exe"
                c1.touch()
                c2.touch()
                commands = []

                def fake_run(args, **kw):
                    commands.append(args)
                    self.assertEqual(Path(args[-3]).read_bytes(), expected.encode("utf-8"))
                    Path(args[-1]).write_bytes(b"fake-exe")
                    return types.SimpleNamespace(returncode=0, stderr=b"")

                with patch.object(mod.shutil, "which", side_effect=lambda name: {"custom": str(c1), "g++": str(c2)}.get(name)), patch.object(mod.subprocess, "run", side_effect=fake_run), patch.dict(os.environ, {"CXX": "custom"}):
                    e, text = mod.build(src, quiet=True, return_source=True)
                    self.assertEqual(text, expected)
                    self.assertEqual(commands[0][0], str(c1))
                    self.assertEqual(mod.build(src, quiet=True), e)
                    self.assertEqual(len(commands), 1)
                    os.environ.pop("CXX")
                    other = mod.build(src, quiet=True)
                    self.assertNotEqual(other, e)
                    self.assertEqual(commands[-1][0], str(c2))
                    os.environ["CXX"] = "missing"
                    with self.assertRaises(SystemExit):
                        mod.build(src, quiet=True)

    def test_portable_compiler_without_path(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            stage = root / "racing/workspace/阶段一"
            stage.mkdir(parents=True)
            tool = root / "tools/w64devkit/bin/g++.exe"
            tool.parent.mkdir(parents=True)
            tool.touch()
            mod = load(ROOT / "workspace/阶段一/build.py", "portable_builder")
            mod.H = stage
            src = stage / "player.cpp"
            src.write_bytes(b"int main(){}\n")
            with patch.dict(os.environ, {}, clear=True), patch.object(mod.shutil, "which", return_value=None), patch.object(mod.subprocess, "run", return_value=types.SimpleNamespace(returncode=0, stderr=b"")) as run:
                mod.build(src, quiet=True)
                self.assertEqual(run.call_args.args[0][0], str(tool))

    def test_engine_selected_compiler_propagates(self):
        mod = load(ROOT / "build_engine.py", "engine_build")
        with tempfile.TemporaryDirectory() as tmp:
            compiler = Path(tmp) / "different-name.exe"
            compiler.touch()
            with patch.dict(os.environ, {"CXX": "custom"}), patch.object(mod.shutil, "which", return_value=str(compiler)):
                self.assertEqual(mod.compiler(), str(compiler))
                self.assertEqual(os.environ["CXX"], str(compiler))
            with patch.dict(os.environ, {"CXX": "missing"}), patch.object(mod.shutil, "which", return_value=None):
                with self.assertRaises(SystemExit):
                    mod.compiler()

    def test_checked_snapshot_is_exact_compiled_source(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            mod = load(ROOT / "workspace/阶段一/build.py", "snapshot_builder")
            mod.H = root
            src = root / "player.cpp"
            src.write_bytes(b'#include "driver.hpp"\nint main(){return v;}\n')
            header = root / "driver.hpp"
            header.write_bytes(b"const int v=3;\n")
            expected = mod.merge(src)
            compiler = root / "compiler.exe"
            compiler.touch()
            arena_calls = []

            def fake_compile(args, **kw):
                self.assertEqual(Path(args[-3]).read_bytes(), expected.encode())
                Path(args[-1]).write_bytes(b"fake-exe")
                return types.SimpleNamespace(returncode=0, stderr=b"")

            def fresh(d):
                d.mkdir(parents=True, exist_ok=True)
                return d

            def arena(mode, seats, *opt):
                # User edits while the check is running. Backup must still
                # equal the source actually compiled, not the new version.
                header.unlink(missing_ok=True)
                src.write_bytes(b"INVALID AFTER COMPILE\n")
                out = Path(opt[opt.index("--out") + 1])
                with out.open("a", encoding="utf-8") as f:
                    f.write(json.dumps({"seats": ["you"], "fault": [""]}) + "\n")
                arena_calls.append(mode)

            ns = dict(H=root, build=mod.build, pathlib=pathlib, argparse=argparse, json=json, sys=sys, time=time, ready=lambda: None, fresh=fresh, arena=arena, shutil=shutil, __doc__="")
            main = extract(ROOT / "workspace/阶段一/match.py", "main", ns)
            with patch.object(sys, "argv", ["match.py", "check", str(src)]), patch.dict(os.environ, {"CXX": str(compiler)}), patch.object(mod.shutil, "which", return_value=str(compiler)), patch.object(mod.subprocess, "run", side_effect=fake_compile):
                main()
            backup = root / "checked/player.cpp"
            self.assertEqual(arena_calls, ["duel", "ffa"])
            self.assertEqual(backup.read_bytes(), expected.encode())
            self.assertEqual(mod.merge(backup), expected)


    def test_stage_two_checked_snapshot_for_solo_and_duo(self):
        for mine, car, fault in ((True, 0, ""), (False, 0, ""), (False, 1, ""), (True, 0, "timeout"), (False, 1, "timeout")):
            with self.subTest(mine=mine, car=car, fault=fault), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                mod = load(ROOT / "workspace/阶段二/build.py", "stage2_snapshot_builder")
                mod.H = root
                src = root / "player.cpp"
                src.write_bytes(b'#include "driver.hpp"\r\nint main(){return value;}\r\n')
                header = root / "driver.hpp"
                header.write_bytes("const int value = 3; // 中文\r\n".encode())
                expected = mod.merge(src)
                compiler = root / "compiler.exe"
                compiler.touch()
                backup = root / ("checked/my_solo.cpp" if mine else "duo/checked.cpp")
                backup.parent.mkdir()
                backup.write_bytes(b"previous checked source\n")
                diagnostics = []
                def fake_compile(args, **kw):
                    self.assertEqual(Path(args[-3]).read_bytes(), expected.encode())
                    Path(args[-1]).write_bytes(b"fake-exe")
                    return types.SimpleNamespace(returncode=0, stderr=b"")
                def fresh(d):
                    d.mkdir(parents=True, exist_ok=True)
                    return d
                def arena(seats, *opt):
                    self.assertEqual(seats[1], "weak")
                    parts = seats[0].split("=", 1)[1].split("+")
                    self.assertEqual(len(parts), 1 if mine else 2)
                    if not mine:
                        self.assertEqual(parts[1-car], "partner")
                    self.assertTrue(Path(parts[0 if mine else car]).exists())
                    self.assertEqual(opt[opt.index("--games") + 1], 4)
                    # Source changes while the actual compiled version is checked.
                    header.unlink()
                    src.write_bytes(b"INVALID AFTER COMPILE\n")
                    out = Path(opt[opt.index("--out") + 1])
                    out.write_text(json.dumps({"seats": ["us"], "fault": [fault]}) + "\n", encoding="utf-8")
                ns = dict(H=root, DUO=root/"duo", MATE=root/"mate", ME={"car":car}, build=mod.build,
                          merge=mod.merge, lines=mod.lines, pathlib=pathlib, argparse=argparse,
                          json=json, sys=sys, time=time, ready=lambda: None, fresh=fresh,
                          arena=arena, same=lambda src, checked_source=None: diagnostics.append(checked_source),
                          __doc__="")
                main = extract(ROOT / "workspace/阶段二/match.py", "main", ns)
                argv = ["match.py", "check", str(src)] + (["--mine"] if mine else [])
                with patch.object(sys, "argv", argv), patch.dict(os.environ, {"CXX": str(compiler)}), patch.object(mod.shutil, "which", return_value=str(compiler)), patch.object(mod.subprocess, "run", side_effect=fake_compile):
                    if fault:
                        with self.assertRaises(SystemExit):
                            main()
                    else:
                        main()
                self.assertEqual(backup.read_bytes(), b"previous checked source\n" if fault else expected.encode())
                self.assertEqual(diagnostics, [] if fault else [expected])
                if not fault:
                    self.assertEqual(mod.merge(backup), expected)
                self.assertFalse((backup.parent / (backup.stem + ".tmp~")).exists())


    def test_stage_two_similarity_uses_checked_snapshot(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            mod = load(ROOT / "workspace/阶段二/build.py", "similarity_builder")
            mod.H = root
            src = root / "player.cpp"
            src.write_text("INVALID AFTER COMPILE\n", encoding="utf-8")
            mate = root / "mate"
            mate.mkdir()
            checked_source = "int main(){return 12345;}\n"
            (mate / "checked.cpp").write_text(checked_source, encoding="utf-8")
            ns = dict(H=root, MATE=mate, merge=mod.merge, lines=mod.lines)
            same = extract(ROOT / "workspace/阶段二/match.py", "same", ns)
            with patch("builtins.print") as output:
                same(src, checked_source)
            self.assertIn("100%", output.call_args.args[0])

    def test_organizer_uses_same_compiler_and_backup(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            mod = load(ROOT / "workspace/阶段一/build.py", "collect_builder")
            mod.H = root
            d = root / "seat"
            d.mkdir()
            backup = d / "checked.cpp"
            backup.write_bytes("int main(){return 3;} // 中文\n".encode())
            out = root / "out.cpp"
            chosen = str(root / "custom.exe")
            commands = []
            def fake_run(args, **kw):
                commands.append(args)
                self.assertEqual(args[0], chosen)
                self.assertEqual(Path(args[-3]).read_bytes(), backup.read_bytes())
                Path(args[-1]).write_bytes(b"fake-exe")
                return types.SimpleNamespace(returncode=0)

            ns = dict(pathlib=pathlib, merge=mod.merge, size=mod.size, LIMIT=mod.LIMIT, NOWIN=0,
                      build_engine=types.SimpleNamespace(compiler=lambda: chosen), sp=types.SimpleNamespace(run=fake_run))
            extract(PUBLIC, "build", ns)
            collect = extract(PUBLIC, "collect", ns)
            self.assertEqual(collect(d, "missing.cpp", "checked.cpp", "template.cpp", out), "check 过的版本")
            self.assertEqual(out.read_bytes(), backup.read_bytes())
            self.assertFalse(out.with_suffix(".exe").exists())
            self.assertEqual(len(commands), 1)


class LedgerTests(unittest.TestCase):
    def test_initial_and_outage_deadline(self):
        clock = types.SimpleNamespace(t=1080.0)
        clock.time = lambda: clock.t
        clock.sleep = lambda dt: setattr(clock, "t", clock.t + dt)
        clock.strftime, clock.localtime = time.strftime, time.localtime
        ledger = types.SimpleNamespace(end=1600.0, ends={}, key={"fixture": ("seat", False)}, now={}, hist=[])
        do = extract(PUBLIC, "do", {"time": clock}, "Ledger")
        frames = []

        def push(path, raw):
            deadline = json.loads(raw)["deadline"]
            self.assertEqual(ledger.ends["seat"], deadline)
            frames.append(deadline)

        calls = []
        def run(p, *args, **kwargs):
            calls.append(1)
            if len(calls) == 1:
                p["trouble"] = "fixture"
                clock.t += 1
                return None, 1, False
            # Simulate a timely split after the original global deadline.
            clock.t = 1640.0
            self.assertNotEqual(do(ledger, {"seat": "fixture", "do": "set", "me": 40})["text"], "已经截止，改不了了")
            p["trouble"] = ""
            return None, 1, True

        ns = dict(time=clock, json=json, push=push, run=run, log=lambda *args: None, OUTAGE=3600,
                  报警=types.SimpleNamespace(halted=lambda *args: False))
        play = extract(PUBLIC, "play_stage", ns)
        play({"code": "seat", "model": "fixture"}, "", "", "", "", "", 10, 0, "", "", "",
             extend=lambda e: ledger.ends.__setitem__("seat", e))
        self.assertEqual(frames, [1680.0, 1700.0])
        self.assertEqual(ledger.now["seat"], .4)
        clock.t = 1701.0
        self.assertEqual(do(ledger, {"seat": "fixture", "do": "set", "me": 50})["text"], "已经截止，改不了了")
        self.assertEqual(ledger.now["seat"], .4)


if __name__ == "__main__":
    unittest.main()
