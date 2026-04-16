"""LangGraph agent.

The graph is intentionally small — three nodes, linear flow — because a
per-tick NPC controller has tight latency requirements. The structure still
gives us the seam we want: swapping ``plan`` for a policy network later is a
one-node change.

    observe → plan → reflect

* **observe** — light preprocessing: extract salient facts, build RAG query,
  fetch top-k memories.
* **plan** — the LLM call. Produces a JSON ``Plan``.
* **reflect** — validates the plan, logs the (obs, plan) to SQLite, rolls up a
  short memory and pushes it into Chroma if the tick was eventful.

The agent is stateful per-NPC (``personas`` dict) so persona prompts updated
via ``#cortex persona`` take effect immediately without disturbing any in-flight
tick.
"""
from __future__ import annotations

import json
import logging
import time
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

from langgraph.graph import END, StateGraph
from pydantic import ValidationError

from cortex.config import settings
from cortex.llm import OllamaClient
from cortex.memory import EventLog, RagMemory
from cortex.schemas import Action, Observation, Plan, RegisterPayload

log = logging.getLogger("cortex.agent")

_PROMPT_PATH = Path(__file__).resolve().parent.parent / "prompts" / "system.md"
_PROMPT_TEMPLATE = _PROMPT_PATH.read_text(encoding="utf-8")


@dataclass
class AgentState:
    obs: Observation
    persona_prompt: str
    retrieved: list[str] = field(default_factory=list)
    plan: Plan | None = None
    latency_ms: int = 0


class Agent:
    """One instance per process; handles all NPCs."""

    def __init__(self) -> None:
        self._llm = OllamaClient()
        self._log = EventLog()
        self._rag = RagMemory()
        self._personas: dict[int, str] = {}          # agentId → system prompt
        self._graph = self._build_graph()
        self._scratchpad = ""                        # shared squad memo

    async def start(self) -> None:
        ok = await self._llm.ping()
        if ok:
            await self._llm.warmup()

    async def aclose(self) -> None:
        await self._llm.aclose()
        self._log.close()

    # ---------- Registration hooks --------------------------------------

    def register(self, p: RegisterPayload) -> None:
        self._personas[p.agentId] = p.systemPrompt or "You are a generic DayZ survivor."
        log.info("registered agent#%d (%s)", p.agentId, p.personaId)

    def deregister(self, agent_id: int) -> None:
        self._personas.pop(agent_id, None)
        log.info("deregistered agent#%d", agent_id)

    # ---------- Tick entry point ----------------------------------------

    async def tick_batch(self, observations: list[Observation]) -> tuple[list[Plan], str]:
        """Process every agent's observation, return aligned list of plans."""
        plans: list[Plan] = []
        for obs in observations:
            state = AgentState(
                obs=obs,
                persona_prompt=self._personas.get(obs.agentId,
                                                  "You are a generic DayZ survivor."),
            )
            final = await self._graph.ainvoke(state)
            plan = final["plan"] if isinstance(final, dict) else final.plan
            if plan is not None:
                plans.append(plan)
        return plans, self._scratchpad

    # ---------- LangGraph -----------------------------------------------

    def _build_graph(self):
        g = StateGraph(AgentState)
        g.add_node("observe", self._observe_node)
        g.add_node("plan",    self._plan_node)
        g.add_node("reflect", self._reflect_node)
        g.set_entry_point("observe")
        g.add_edge("observe", "plan")
        g.add_edge("plan",    "reflect")
        g.add_edge("reflect", END)
        return g.compile()

    async def _observe_node(self, state: AgentState) -> AgentState:
        # Construct a short query from the most recent events + any hostile
        # entities, then retrieve relevant long-term memory.
        parts: list[str] = []
        if state.obs.inCombat:
            parts.append("combat")
        for e in state.obs.events[:3]:
            parts.append(f"{e.kind}:{e.payload}")
        for ent in state.obs.nearby[:3]:
            if ent.hostileToMe:
                parts.append(f"hostile:{ent.kind}:{ent.className}")
        query = " ".join(parts) or state.persona_prompt[:80]
        state.retrieved = self._rag.query(state.obs.agentId, query, k=3)
        return state

    async def _plan_node(self, state: AgentState) -> AgentState:
        t0 = time.perf_counter()

        system = _PROMPT_TEMPLATE.replace("{persona}", state.persona_prompt)
        user = self._render_observation(state)

        try:
            raw = await self._llm.chat_json(system=system, user=user)
            raw.setdefault("agentId", state.obs.agentId)
            raw.setdefault("forTick", state.obs.tick)
            plan = Plan.model_validate(raw)
            plan = self._sanity_check(plan, state.obs)
        except (ValidationError, json.JSONDecodeError, Exception) as e:
            log.warning("plan[%d] fallback to idle: %s", state.obs.agentId, e)
            plan = Plan(agentId=state.obs.agentId, forTick=state.obs.tick,
                        reasoning=f"fallback:{type(e).__name__}",
                        actions=[Action(kind="idle")])

        state.plan = plan
        state.latency_ms = int((time.perf_counter() - t0) * 1000)
        return state

    async def _reflect_node(self, state: AgentState) -> AgentState:
        if state.plan:
            self._log.record(state.obs, state.plan, state.latency_ms)

        # Only bother the embedding store if something notable happened.
        notable = (
            state.obs.inCombat
            or state.obs.health < 50
            or any(e.kind == "damaged_by" for e in state.obs.events)
            or state.plan
            and any(a.kind in ("attack", "say") for a in state.plan.actions)
        )
        if notable and state.plan:
            summary = self._summarize(state)
            self._rag.add(state.obs.agentId, summary,
                          {"tick": state.obs.tick, "t": state.obs.t})
        return state

    # ---------- Helpers -------------------------------------------------

    def _render_observation(self, state: AgentState) -> str:
        obs = state.obs.model_dump()
        memory = "\n".join(f"- {m}" for m in state.retrieved) or "(none)"
        return (
            f"### Memory\n{memory}\n\n"
            f"### Scratchpad\n{self._scratchpad or '(empty)'}\n\n"
            f"### Observation\n{json.dumps(obs, separators=(',', ':'))}\n\n"
            f"### Reply with the JSON plan."
        )

    def _sanity_check(self, plan: Plan, obs: Observation) -> Plan:
        plan.agentId = obs.agentId
        plan.forTick = obs.tick
        if not plan.actions:
            plan.actions = [Action(kind="idle")]
        plan.actions = plan.actions[:4]
        # clamp say text length
        for a in plan.actions:
            if a.kind == "say" and len(a.text) > 80:
                a.text = a.text[:80]
        return plan

    def _summarize(self, state: AgentState) -> str:
        a = state.plan.actions[0] if state.plan and state.plan.actions else None
        desc = a.kind if a else "idle"
        return (
            f"t={state.obs.t:.0f} tick={state.obs.tick} "
            f"hp={state.obs.health:.0f} inCombat={state.obs.inCombat} "
            f"nearby={len(state.obs.nearby)} action={desc} "
            f"reason={state.plan.reasoning if state.plan else ''}"
        )

    # ---------- Squad scratchpad ----------------------------------------

    def set_scratchpad(self, text: str) -> None:
        self._scratchpad = text[:400]

    def recent(self, agent_id: int, n: int = 5) -> list[dict[str, Any]]:
        return self._log.recent(agent_id, n)
