"""Regression for a restarted first-stage league group (no referee process)."""
import ast
import pathlib
import tempfile
import threading
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
LEAGUE = ROOT / "organizer" / "联赛.py"


def worker(output, arena):
    tree = ast.parse(LEAGUE.read_text(encoding="utf-8"))
    main = next(n for n in tree.body if isinstance(n, ast.FunctionDef) and n.name == "main")
    go = next(n for n in ast.walk(main) if isinstance(n, ast.FunctionDef) and n.name == "go")
    pool = [0, 1]
    ns = dict(O=output, B=output, P=output, arena=arena, pool=pool,
              cv=threading.Condition(), a=type("Args", (), {"cores": None})())
    exec(compile(ast.Module(body=[go], type_ignores=[]), str(LEAGUE), "exec"), ns)
    return ns["go"], pool


class LeagueRestartTests(unittest.TestCase):
    def test_retry_does_not_duplicate_rows(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = pathlib.Path(tmp)
            file = out / "d_a_b.tmp"
            other = out / "other.tmp"
            other.write_text("untouched")
            file.write_text('{"game":0}\n')
            def arena(*args):
                path = args[args.index("--out")+1]
                with path.open("a") as f:
                    f.write('{"game":0}\n')
            go, pool = worker(out, arena)
            task = (2, "duel", "d_a_b", ["a", "b"], 1, 123)
            go(task)
            self.assertEqual(file.read_text().splitlines(), ['{"game":0}'])
            self.assertEqual(other.read_text(), "untouched")
            self.assertEqual(pool, [0, 1])

    def test_failed_run_releases_cores_and_retry_replaces_partial(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = pathlib.Path(tmp)
            attempts = 0
            def arena(*args):
                nonlocal attempts
                attempts += 1
                path = args[args.index("--out")+1]
                with path.open("a") as f:
                    f.write('{"game":0}\n')
                if attempts == 1:
                    raise RuntimeError("synthetic interruption")
            go, pool = worker(out, arena)
            task = (2, "duel", "d_a_b", ["a", "b"], 1, 123)
            with self.assertRaises(RuntimeError):
                go(task)
            self.assertEqual(pool, [0, 1])
            go(task)
            self.assertEqual((out / "d_a_b.tmp").read_text().splitlines(), ['{"game":0}'])
            self.assertEqual(pool, [0, 1])


if __name__ == "__main__":
    unittest.main()
