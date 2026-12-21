# -*- coding: utf-8 -*-
"""把正片渲染器 src/moves.py 里的姿势表（架势、每招的起手 / 蓄满 / 打出 / 收势、受击、胜利动作）原样导成 JSON，网页的 moves.ts 照着插值。"""
import json
import os
import sys
sys.dont_write_bytecode = True
REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", "..", ".."))
R13 = os.environ.get("FIGHT_RENDER") or os.path.join(REPO, "fight", "renderer", "src")
sys.path.insert(0, R13)
import moves as M  # noqa: E402
B = M.BASE


def slim(p):
    """只记和基准姿势不同的字段。"""
    return {k: (list(v) if isinstance(v, tuple) else v) for k, v in p.items() if B.get(k) != v}


P = {k: slim(getattr(M, k)) for k in ("STANCE", "GUARD", "CROUCH", "LAND", "RISE", "FALLP", "HITP", "LIE", "ST2", "AIRB", "COUNTER_ST", "CTR_HIT",
                                      "SLASH_A", "SLASH_B", "CHARGE", "HIT_L", "HIT_H")}
E = {}
for k, S in M.ENG.items():
    E[k] = {q: slim(S[q]) for q in ("B", "A1", "A2", "H", "H2", "F")}
    E[k].update(reach=list(S["reach"]) if S.get("reach") else None, smear=S.get("smear", 0.07), ghost=S.get("ghost", 0.0))
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "src", "games", "fight", "poses.json")
json.dump(dict(base={k: (list(v) if isinstance(v, tuple) else v) for k, v in B.items()}, poses=P, eng=E), open(out, "w", encoding="utf-8"),
          ensure_ascii=False, separators=(",", ":"))
print(os.path.getsize(out) // 1024, "KB", len(E))
