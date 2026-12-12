import gzip
import io
import json
import sys
import unittest
from contextlib import redirect_stdout
from hashlib import sha256
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace
from unittest.mock import patch

from viewer import export_replays


class ReplayExportTest(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(TemporaryDirectory()))
        (self.root / "replays").mkdir()
        self.row = {"bot_name": "Sol"}
        self.game = {
            "opening_id": "fresh-064", "replay_verified": True, "cleared": True,
            "depth": 3, "exit_reason": "STAIRS", "start_floor": 1, "timeouts": 0,
            "final_coins": 7, "reason": "CLEARED", "total_beats": 3, "total_kills": 0,
            "rules_version": "classic-hidden-encounters/v17",
        }
        self.replay = {
            "meta": {**self.game, **self.row},
            "schema_version": "classic-native-replay/v1",
            "depths": [
                {"depth": depth, "opening": {"enemies": [], "player": {"coins": 7}},
                 "observation": {}, "frames": [
                     {"enemies": [], "events": [], "player_observation": {},
                      "player_view": {"player": {"coins": 7}}},
                 ]}
                for depth in (1, 2, 3)
            ],
        }
        self.data = self.encode(self.replay)
        self.digest = sha256(self.data).hexdigest()
        self.opening = SimpleNamespace(source="test opening", digest="test opening digest")
        self.opening_digests = {self.game["opening_id"]: self.opening.digest}

    @staticmethod
    def encode(replay):
        return (json.dumps(replay, indent=2) + "\n").encode("utf-8")

    def complete_game(self, source="replay", data=None):
        if data is None:
            data = self.data
        relative = "replays/game.json"
        if source == "replay_gzip":
            relative += ".gz"
            data = gzip.compress(data, mtime=0)
        (self.root / relative).write_bytes(data)
        return {**self.game, source: relative}

    def checked(self, game):
        return export_replays.checked_replay(self.root, self.row, game, self.opening_digests)

    def test_complete_replays_use_original_uncompressed_bytes(self):
        for source in ("replay", "replay_gzip"):
            game = self.complete_game(source)
            for digest_fields in ({}, {"replay_sha256": self.digest}):
                with self.subTest(source=source, digest_fields=digest_fields):
                    self.assertEqual(self.checked({**game, **digest_fields}), (self.replay, self.digest))

    def test_complete_replays_reject_wrong_or_empty_digest_fields(self):
        for source in ("replay", "replay_gzip"):
            game = self.complete_game(source)
            for digest in ("0" * 64, "", None):
                with self.subTest(source=source, digest=digest):
                    with self.assertRaisesRegex(ValueError, "replay SHA-256 differs"):
                        self.checked({**game, "replay_sha256": digest})

    def test_action_only_rebuild_verifies_the_reconstructed_replay(self):
        actions = "replays/game.actions.jsonl"
        game = {**self.game, "actions": actions, "replay_sha256": self.digest}
        with (
            patch.object(export_replays, "registered_openings", return_value={self.game["opening_id"]: self.opening}),
            patch.object(export_replays, "make_arena_game") as make_game,
            patch.object(export_replays, "play_action_tape") as play_tape,
        ):
            simulator = make_game.return_value
            simulator.replay_bytes.return_value = self.data
            self.assertEqual(self.checked(game), (self.replay, self.digest))
            make_game.assert_called_once_with(
                self.opening.source, bot_name="Sol", start_floor=1, stage="final",
                rules_version=self.game["rules_version"], yellow_to_black=None,
            )
            play_tape.assert_called_once_with(simulator, self.root.resolve() / actions)

            with self.assertRaisesRegex(ValueError, "replay SHA-256 differs"):
                self.checked({**game, "replay_sha256": "0" * 64})

    def test_action_only_rejects_missing_or_invalid_digest_before_rebuilding(self):
        game = {**self.game, "actions": "replays/game.actions.jsonl"}
        digest_cases = ({}, {"replay_sha256": None}, {"replay_sha256": ""}, {"replay_sha256": "z" * 64})
        with (
            patch.object(export_replays, "registered_openings") as openings,
            patch.object(export_replays, "make_arena_game") as make_game,
        ):
            for digest_fields in digest_cases:
                with self.subTest(digest_fields=digest_fields):
                    with self.assertRaisesRegex(ValueError, "requires a valid replay_sha256"):
                        self.checked({**game, **digest_fields})
            openings.assert_not_called()
            make_game.assert_not_called()

    def test_complete_replay_without_digest_still_validates_terminal_state_and_identity(self):
        for field, value, message in (
            ("final_coins", 8, "final_coins differs"),
            ("bot_name", "Astra", "replay entrant or opening differs"),
            ("opening_id", "fresh-065", "replay entrant or opening differs"),
        ):
            with self.subTest(field=field):
                replay = {**self.replay, "meta": {**self.replay["meta"], field: value}}
                game = self.complete_game(data=self.encode(replay))
                with self.assertRaisesRegex(ValueError, message):
                    self.checked(game)

    def test_main_writes_the_computed_digest_to_html(self):
        path = self.root / "scores.json"
        output = self.root / "viewer"
        scores = {
            "official_valid": True, "stage": "final", "official_count": 250,
            "rules_version": self.game["rules_version"],
            "openings": [{"opening_id": self.game["opening_id"], "sha256": self.opening.digest}],
            "rows": [{**self.row, "games": [self.complete_game("replay_gzip")]}],
        }
        path.write_text(json.dumps(scores), encoding="utf-8")
        with (
            patch.object(export_replays, "RECORDS", {"Sol": (64,)}),
            patch.object(sys, "argv", ["export_replays.py", str(path), "--output", str(output)]),
            redirect_stdout(io.StringIO()),
        ):
            export_replays.main()

        html = (output / "replays" / "sol-064.html").read_text(encoding="utf-8")
        self.assertIn(f'<meta name="pulse-vault-replay-sha256" content="{self.digest}">', html)
