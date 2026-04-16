"""Wire format shared with the Enforce Script mod.

These Pydantic models mirror ``CortexLinkTypes.c`` exactly. Fields names are
camelCase on purpose — the Enforce Script JSON serializer emits camelCase and
we don't want to maintain a translation layer.

If you rename a field here, update both files.
"""
from __future__ import annotations

from typing import Literal

from pydantic import BaseModel, ConfigDict, Field


class _Base(BaseModel):
    model_config = ConfigDict(extra="ignore", populate_by_name=True)


# ------------------------- Observations (server → agent) ---------------------

Vec3 = tuple[float, float, float]


class Entity(_Base):
    id: int
    className: str = ""
    kind: Literal["player", "zombie", "agent", "animal", "vehicle", "item", "other"] = "other"
    position: Vec3 = (0.0, 0.0, 0.0)
    distance: float = 0.0
    health: float = -1.0
    hostileToMe: bool = False
    heldItem: str = ""


class InventoryItem(_Base):
    className: str
    quantity: int = 1
    slot: str = ""


class Event(_Base):
    tAgo: float
    kind: str
    payload: str = ""


class Observation(_Base):
    agentId: int
    personaId: str
    t: float
    tick: int
    position: Vec3
    forward: Vec3 = (1.0, 0.0, 0.0)
    health: float = 100.0
    blood: float = 5000.0
    hunger: float = 50.0
    thirst: float = 50.0
    inCombat: bool = False
    lastActionStatus: str = "ok"
    nearby: list[Entity] = Field(default_factory=list)
    inventory: list[InventoryItem] = Field(default_factory=list)
    events: list[Event] = Field(default_factory=list)
    scratchpad: str = ""


class ObservationBatch(_Base):
    t: float
    tick: int
    observations: list[Observation]


# ------------------------- Commands (agent → server) -------------------------

ActionKind = Literal[
    "move_to", "look_at", "follow", "attack",
    "say", "pickup", "drop", "use", "wait", "idle",
]


class Action(_Base):
    kind: ActionKind
    target: Vec3 = (0.0, 0.0, 0.0)
    entityId: int = 0
    className: str = ""
    text: str = ""
    duration: float = 0.0
    priority: int = 0


class Plan(_Base):
    agentId: int
    forTick: int
    reasoning: str = ""
    personaUpdate: str = ""
    actions: list[Action] = Field(default_factory=list)


class PlanBatch(_Base):
    plans: list[Plan]
    scratchpad: str = ""


# ------------------------- Registration handshake ---------------------------

class RegisterPayload(_Base):
    agentId: int
    personaId: str
    systemPrompt: str = ""


class DeregisterPayload(_Base):
    agentId: int
