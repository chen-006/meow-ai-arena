"""Demonstrate ordinary and at-feet weapon pickup in the default lab."""

import json
import sys

ACTIONS = ("THROW_LEFT", "LEFT", "THROW_LEFT", "WAIT", "RIGHT", "LEFT")

for line in sys.stdin:
    turn = json.loads(line)["turn_id"]
    action = ACTIONS[turn - 1] if turn <= len(ACTIONS) else "WAIT"
    print(json.dumps({"turn_id": turn, "action": action}), flush=True)
