"""Filesystem-based daemon.

Replaces the v1 FastAPI server. The mod drops observation files into
``{ipc_root}/in/npc_<id>.json`` and reads plans from
``{ipc_root}/out/npc_<id>.json``. This process simply polls those directories
and keeps the two sides in sync.

Design invariants:

* We never process the same observation twice — we key off the ``tick`` field.
* We never overwrite an unread plan — we always write the latest and let the
  mod dedupe via ``forTick``.
* If an observation file is mid-write and ``json.loads`` fails, we log once
  and skip; the next pass will see the completed file.
* On despawn (mod deletes ``agents/<id>.json``) we drop the agent state from
  memory so the next spawn with the same id starts fresh.
"""
from __future__ import annotations

import asyncio
import json
import logging
import signal
import sys
from pathlib import Path

from cortex.agent import Agent
from cortex.config import settings
from cortex.schemas import Observation, Plan, RegisterPayload

log = logging.getLogger("cortex.daemon")


class Daemon:
    def __init__(self) -> None:
        self.agent = Agent()
        self.root = Path(settings.ipc_root)
        self.in_dir     = self.root / "in"
        self.out_dir    = self.root / "out"
        self.agents_dir = self.root / "agents"
        for d in (self.in_dir, self.out_dir, self.agents_dir):
            d.mkdir(parents=True, exist_ok=True)

        # agentId → last observation.tick we consumed
        self._seen_tick: dict[int, int] = {}
        # agentIds the Agent has been told about (register/deregister bookkeeping)
        self._known: set[int] = set()
        # mtime cache for agents/*.json so we only re-register on changes
        self._agent_meta_mtime: dict[int, float] = {}

        self._stop = asyncio.Event()

    # ---------- Lifecycle ----------------------------------------------

    async def start(self) -> None:
        await self.agent.start()
        log.info(
            "Daemon watching %s (poll %.0fms)",
            self.root, settings.poll_interval_s * 1000,
        )

    async def run(self) -> None:
        await self.start()
        # Ctrl-C / SIGTERM
        loop = asyncio.get_running_loop()
        for sig in (signal.SIGINT, signal.SIGTERM):
            try:
                loop.add_signal_handler(sig, self._stop.set)
            except NotImplementedError:
                # Windows: signals handled via KeyboardInterrupt
                pass

        try:
            while not self._stop.is_set():
                try:
                    await self._one_pass()
                except Exception:
                    log.exception("pass failed, continuing")
                try:
                    await asyncio.wait_for(self._stop.wait(),
                                           timeout=settings.poll_interval_s)
                except asyncio.TimeoutError:
                    pass
        finally:
            await self.agent.aclose()

    # ---------- Core loop ----------------------------------------------

    async def _one_pass(self) -> None:
        self._reconcile_agents()

        observations = self._collect_observations()
        if not observations:
            return

        plans, scratchpad = await self.agent.tick_batch(observations)

        for plan in plans:
            self._write_plan(plan)

        if settings.coop_mode and scratchpad:
            self._write_scratchpad(scratchpad)

    # ---------- Agent registration handshake ---------------------------

    def _reconcile_agents(self) -> None:
        present: set[int] = set()
        for f in self.agents_dir.glob("*.json"):
            try:
                aid = int(f.stem)
            except ValueError:
                continue
            present.add(aid)
            mtime = f.stat().st_mtime
            if self._agent_meta_mtime.get(aid) == mtime:
                continue
            try:
                data = json.loads(f.read_text(encoding="utf-8"))
                payload = RegisterPayload.model_validate(data)
            except (OSError, json.JSONDecodeError, ValueError) as e:
                log.warning("bad agent meta %s: %s", f.name, e)
                continue
            self.agent.register(payload)
            self._known.add(aid)
            self._agent_meta_mtime[aid] = mtime

        for aid in list(self._known - present):
            self.agent.deregister(aid)
            self._known.discard(aid)
            self._seen_tick.pop(aid, None)
            self._agent_meta_mtime.pop(aid, None)

    # ---------- Observations in -----------------------------------------

    def _collect_observations(self) -> list[Observation]:
        out: list[Observation] = []
        for f in self.in_dir.glob("npc_*.json"):
            try:
                text = f.read_text(encoding="utf-8")
                data = json.loads(text)
            except (OSError, json.JSONDecodeError):
                # almost certainly a mid-write race — skip silently, retry next pass
                continue
            try:
                obs = Observation.model_validate(data)
            except Exception as e:
                log.warning("invalid observation in %s: %s", f.name, e)
                continue

            last = self._seen_tick.get(obs.agentId, -1)
            if obs.tick <= last:
                continue
            self._seen_tick[obs.agentId] = obs.tick
            out.append(obs)

        return out

    # ---------- Plans out ----------------------------------------------

    def _write_plan(self, plan: Plan) -> None:
        dst = self.out_dir / f"npc_{plan.agentId}.json"
        tmp = dst.with_suffix(".json.tmp")
        body = plan.model_dump_json()
        tmp.write_text(body, encoding="utf-8")
        # On Windows, os.replace / Path.replace is atomic for same-volume renames.
        tmp.replace(dst)

    def _write_scratchpad(self, text: str) -> None:
        dst = self.root / "scratchpad.json"
        tmp = dst.with_suffix(".json.tmp")
        tmp.write_text(json.dumps({"text": text}), encoding="utf-8")
        tmp.replace(dst)


def main() -> None:
    logging.basicConfig(
        level=getattr(logging, settings.log_level.upper(), logging.INFO),
        format="[cortex] %(asctime)s %(levelname).1s %(name)s: %(message)s",
        datefmt="%H:%M:%S",
    )
    log.info("CortexLink daemon starting — ipc_root=%s model=%s",
             settings.ipc_root, settings.ollama_model)
    try:
        asyncio.run(Daemon().run())
    except KeyboardInterrupt:
        log.info("interrupted")
        sys.exit(0)


if __name__ == "__main__":
    main()
