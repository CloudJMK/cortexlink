"""Two-tier memory.

* **SQLite** — raw tick log: every (obs, plan) pair, enough to replay an
  episode for prompt tuning, supervised fine-tuning, or RL.

* **Chroma** — embedding-backed summary store. After every N ticks we roll up
  the last window into a 1-2 sentence memory and index it. The Plan node
  retrieves top-k relevant memories on each tick.

Both are fully local, persisted under ``C:\\CortexLink\\memory\\``.
"""
from __future__ import annotations

import json
import logging
import sqlite3
import time
from pathlib import Path
from typing import Iterable

from cortex.config import settings
from cortex.schemas import Observation, Plan

log = logging.getLogger("cortex.memory")

_SCHEMA = """
CREATE TABLE IF NOT EXISTS ticks (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    ts          REAL    NOT NULL,
    agent_id    INTEGER NOT NULL,
    tick        INTEGER NOT NULL,
    obs_json    TEXT    NOT NULL,
    plan_json   TEXT,
    latency_ms  INTEGER
);
CREATE INDEX IF NOT EXISTS ix_ticks_agent ON ticks(agent_id, tick);
"""


class EventLog:
    def __init__(self, path: Path | None = None) -> None:
        self.path = path or (settings.memory_dir / "events.sqlite")
        self._conn = sqlite3.connect(self.path, check_same_thread=False)
        self._conn.executescript(_SCHEMA)
        self._conn.commit()

    def record(self, obs: Observation, plan: Plan | None, latency_ms: int) -> None:
        self._conn.execute(
            "INSERT INTO ticks(ts, agent_id, tick, obs_json, plan_json, latency_ms) VALUES(?,?,?,?,?,?)",
            (
                time.time(),
                obs.agentId,
                obs.tick,
                obs.model_dump_json(),
                plan.model_dump_json() if plan else None,
                latency_ms,
            ),
        )
        self._conn.commit()

    def recent(self, agent_id: int, limit: int = 5) -> list[dict]:
        cur = self._conn.execute(
            "SELECT obs_json, plan_json FROM ticks WHERE agent_id=? ORDER BY id DESC LIMIT ?",
            (agent_id, limit),
        )
        rows = cur.fetchall()
        out = []
        for obs_json, plan_json in rows:
            out.append({
                "obs":  json.loads(obs_json),
                "plan": json.loads(plan_json) if plan_json else None,
            })
        return out

    def close(self) -> None:
        self._conn.close()


class RagMemory:
    """Optional — only imports Chroma when used so a missing C++ build of
    chromadb never breaks the base loop."""

    def __init__(self) -> None:
        self._client = None
        self._coll = None

    def _lazy(self) -> None:
        if self._coll is not None:
            return
        try:
            import chromadb
        except ImportError:
            log.warning("chromadb not installed; RAG disabled")
            return
        self._client = chromadb.PersistentClient(path=str(settings.memory_dir / "chroma"))
        self._coll = self._client.get_or_create_collection(settings.chroma_collection)

    def add(self, agent_id: int, text: str, metadata: dict | None = None) -> None:
        self._lazy()
        if not self._coll:
            return
        self._coll.add(
            ids=[f"{agent_id}-{int(time.time()*1000)}"],
            documents=[text],
            metadatas=[{"agent_id": agent_id, **(metadata or {})}],
        )

    def query(self, agent_id: int, text: str, k: int = 3) -> list[str]:
        self._lazy()
        if not self._coll:
            return []
        res = self._coll.query(
            query_texts=[text],
            n_results=k,
            where={"agent_id": agent_id},
        )
        docs: Iterable[list[str]] = res.get("documents") or []
        for d in docs:
            return list(d)
        return []
