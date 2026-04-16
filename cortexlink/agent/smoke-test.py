"""Exercise the daemon end-to-end without the DayZ server.

Drops a synthetic ``agents/999.json`` + ``in/npc_999.json`` into the IPC root
the daemon is watching, waits for the plan file to appear in ``out/``, prints
it, then cleans up.

Run it in a second terminal while ``.\\scripts\\start-agent.ps1`` is running.
"""
from __future__ import annotations

import json
import sys
import time
from pathlib import Path

from cortex.config import settings

AGENT_ID = 999
IPC      = Path(settings.ipc_root)
TIMEOUT_SEC = 20.0


def main() -> int:
    (IPC / "agents").mkdir(parents=True, exist_ok=True)
    (IPC / "in").mkdir(parents=True, exist_ok=True)
    (IPC / "out").mkdir(parents=True, exist_ok=True)

    meta = {
        "agentId": AGENT_ID,
        "personaId": "scientist",
        "systemPrompt": (
            "You are a cautious ex-researcher surviving in Chernarus. "
            "You avoid combat, scavenge methodically, and speak in short clipped sentences."
        ),
    }
    (IPC / "agents" / f"{AGENT_ID}.json").write_text(json.dumps(meta), encoding="utf-8")

    obs = {
        "agentId": AGENT_ID, "personaId": "scientist",
        "t": time.time(), "tick": 1,
        "position": [7500.0, 0.0, 3500.0],
        "forward":  [1.0, 0.0, 0.0],
        "health": 92.0, "blood": 4500.0, "hunger": 40.0, "thirst": 55.0,
        "inCombat": False, "lastActionStatus": "ok",
        "nearby": [
            {"id": 1001, "className": "SurvivorM_Mirek", "kind": "player",
             "position": [7512.0, 0.0, 3508.0], "distance": 14.4, "health": 70.0,
             "hostileToMe": False, "heldItem": "Mosin9130"},
        ],
        "inventory": [
            {"className": "BandageDressing", "quantity": 1, "slot": "Inventory"},
        ],
        "events": [], "scratchpad": "",
    }
    in_path  = IPC / "in"  / f"npc_{AGENT_ID}.json"
    out_path = IPC / "out" / f"npc_{AGENT_ID}.json"
    if out_path.exists():
        out_path.unlink()
    in_path.write_text(json.dumps(obs), encoding="utf-8")
    print(f"[smoke] wrote fake observation for agent {AGENT_ID} → {in_path}")

    deadline = time.monotonic() + TIMEOUT_SEC
    while time.monotonic() < deadline:
        if out_path.exists():
            try:
                plan = json.loads(out_path.read_text(encoding="utf-8"))
                print(f"[smoke] plan received after "
                      f"{TIMEOUT_SEC - (deadline - time.monotonic()):.2f}s:")
                print(json.dumps(plan, indent=2))
                in_path.unlink(missing_ok=True)
                out_path.unlink(missing_ok=True)
                (IPC / "agents" / f"{AGENT_ID}.json").unlink(missing_ok=True)
                return 0
            except (OSError, json.JSONDecodeError):
                pass
        time.sleep(0.1)

    print(f"[smoke] timed out after {TIMEOUT_SEC}s — is the daemon running?", file=sys.stderr)
    return 1


if __name__ == "__main__":
    sys.exit(main())
