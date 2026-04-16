// Wire-format DTOs.
// These classes are serialized with JsonSerializer and must stay in lockstep
// with agent/cortex/schemas.py. Do not rename fields without updating both.

// ---------- Observations (server → agent) ----------------------------------

class CortexLinkEntity
{
    int    id;             // net id of the observed entity
    string className;      // "SurvivorM_Jose", "ZmbM_SoldierNormal_Beret", etc.
    string kind;           // "player" | "zombie" | "agent" | "animal" | "vehicle" | "item"
    vector position;
    float  distance;
    float  health;         // 0..100, -1 if unknown
    bool   hostileToMe;    // simple heuristic (aggroed or recently damaged me)
    string heldItem;       // class name of currently held item, "" if none
}

class CortexLinkInventoryItem
{
    string className;
    int    quantity;
    string slot;           // "Hands", "Shoulder", "HipsterBag", etc.
}

class CortexLinkEvent
{
    float  tAgo;           // seconds ago this event happened
    string kind;           // "damaged_by" | "heard_gunshot" | "saw_corpse" | "chat" | "tool_feedback"
    string payload;        // short free-form detail
}

class CortexLinkObservation
{
    int    agentId;
    string personaId;
    float  t;              // server time in seconds
    int    tick;
    vector position;
    vector forward;        // unit vector agent is facing
    float  health;
    float  blood;
    float  hunger;
    float  thirst;
    bool   inCombat;
    string lastActionStatus; // "ok" | "failed:<reason>" | "in_progress"
    ref array<ref CortexLinkEntity>        nearby    = new array<ref CortexLinkEntity>();
    ref array<ref CortexLinkInventoryItem> inventory = new array<ref CortexLinkInventoryItem>();
    ref array<ref CortexLinkEvent>         events    = new array<ref CortexLinkEvent>();
    string scratchpad;     // shared squad scratch if coop_mode
}

// Batched wrapper (one POST per tick for all agents).
class CortexLinkObservationBatch
{
    float  t;
    int    tick;
    ref array<ref CortexLinkObservation> observations = new array<ref CortexLinkObservation>();
}

// ---------- Commands (agent → server) --------------------------------------

// Single atomic action. The executor translates these onto the NPC.
// Keep the action set small and orthogonal; composition lives in the agent.
class CortexLinkAction
{
    string kind;        // "move_to" | "look_at" | "follow" | "attack" | "say" | "pickup" | "drop" | "use" | "wait" | "idle"
    vector target;      // for move_to / look_at
    int    entityId;    // for follow / attack / pickup (specific)
    string className;   // for pickup (nearest by class) / use / drop (slot or class)
    string text;        // for say
    float  duration;    // for wait / how long to stick to this action before reconsidering
    int    priority;    // higher overrides lower; defaults 0
}

class CortexLinkPlan
{
    int    agentId;
    int    forTick;         // which observation this was in reply to
    string reasoning;       // short, optional — for logs + replay tooling
    string personaUpdate;   // optional, replaces persona system prompt if non-empty
    ref array<ref CortexLinkAction> actions = new array<ref CortexLinkAction>();
}

class CortexLinkPlanBatch
{
    ref array<ref CortexLinkPlan> plans = new array<ref CortexLinkPlan>();
    string scratchpad;  // written back into shared squad scratch
}
