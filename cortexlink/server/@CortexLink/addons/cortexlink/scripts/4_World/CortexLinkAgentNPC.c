// One agent NPC. Wraps the underlying DayZPlayerImplement (AI Bandit or
// compatible) and owns the per-NPC state the manager cares about:
//   • the current observation being built
//   • the most recent plan from the agent (with its TTL)
//   • the damage/event ring buffer that feeds the next observation
//
// The underlying AI's locomotion and shooting is left intact — we steer it by
// setting navigation targets and high-level intents, not by driving individual
// animation states. That keeps us compatible with future AI Bandit updates.

class CortexLinkAgentNPC
{
    int                             m_AgentId;
    string                          m_PersonaId;
    ref CortexLinkPersona           m_Persona;
    DayZPlayerImplement             m_Entity;     // the in-game NPC
    int                             m_Tick;
    float                           m_SpawnedAt;

    // Last plan received from agent + how long it's still valid.
    ref CortexLinkPlan              m_ActivePlan;
    float                           m_PlanExpiresAt;
    int                             m_ActionIndex;
    string                          m_LastActionStatus;

    // Short ring buffer of recent events (damage, gunshots, chat).
    static const int                EVENT_BUFFER = 16;
    ref array<ref CortexLinkEvent>  m_Events;

    void CortexLinkAgentNPC(int id, string personaId, DayZPlayerImplement entity)
    {
        m_AgentId          = id;
        m_PersonaId        = personaId;
        m_Persona          = CortexLinkConfig.FindPersona(personaId);
        m_Entity           = entity;
        m_Tick             = 0;
        m_SpawnedAt        = GetGame().GetTime() * 0.001;
        m_Events           = new array<ref CortexLinkEvent>();
        m_LastActionStatus = "ok";
        m_PlanExpiresAt    = 0;
        m_ActionIndex      = 0;
    }

    bool IsAlive()
    {
        return m_Entity && m_Entity.IsAlive();
    }

    // Called by the manager when a damage event fires for this NPC.
    // We stash it into the ring buffer so the next observation reflects it.
    void PushEvent(string kind, string payload)
    {
        CortexLinkEvent e = new CortexLinkEvent();
        e.tAgo   = 0;
        e.kind   = kind;
        e.payload= payload;
        m_Events.InsertAt(e, 0);
        while (m_Events.Count() > EVENT_BUFFER) m_Events.Remove(m_Events.Count() - 1);
    }

    // ---------- Observation building ---------------------------------------

    ref CortexLinkObservation BuildObservation()
    {
        CortexLinkObservation obs = new CortexLinkObservation();
        obs.agentId          = m_AgentId;
        obs.personaId        = m_PersonaId;
        obs.t                = GetGame().GetTime() * 0.001;
        obs.tick             = m_Tick;
        obs.position         = m_Entity.GetPosition();
        obs.forward          = m_Entity.GetDirection();
        obs.lastActionStatus = m_LastActionStatus;

        PlayerBase pb = PlayerBase.Cast(m_Entity);
        if (pb)
        {
            obs.health  = pb.GetHealth("", "");
            obs.blood   = pb.GetHealth("GlobalHealth", "Blood");
            obs.hunger  = pb.GetStatEnergy().Get();
            obs.thirst  = pb.GetStatWater().Get();
            obs.inCombat= pb.IsInCombat();
        }

        PopulateNearby(obs);
        PopulateInventory(obs);

        // Age and copy events.
        float now = obs.t;
        for (int i = 0; i < m_Events.Count(); i++)
        {
            CortexLinkEvent src = m_Events.Get(i);
            CortexLinkEvent cp  = new CortexLinkEvent();
            cp.tAgo    = now - (m_SpawnedAt + src.tAgo);
            cp.kind    = src.kind;
            cp.payload = src.payload;
            obs.events.Insert(cp);
        }

        return obs;
    }

    void PopulateNearby(CortexLinkObservation obs)
    {
        array<Object> found = new array<Object>();
        array<CargoBase> cargo = new array<CargoBase>();
        vector pos = m_Entity.GetPosition();
        GetGame().GetObjectsAtPosition3D(pos, 80.0, found, cargo); // 80m awareness radius

        foreach (Object o : found)
        {
            if (!o || o == m_Entity) continue;

            CortexLinkEntity e = new CortexLinkEntity();
            e.id        = o.GetID();
            e.className = o.GetType();
            e.position  = o.GetPosition();
            e.distance  = vector.Distance(pos, e.position);
            e.kind      = ClassifyObject(o);
            e.health    = -1;

            EntityAI ea = EntityAI.Cast(o);
            if (ea)
            {
                e.health = ea.GetHealth("", "");
                if (ea.GetHumanInventory())
                {
                    EntityAI inHands = ea.GetHumanInventory().GetEntityInHands();
                    if (inHands) e.heldItem = inHands.GetType();
                }
            }

            e.hostileToMe = IsHostile(o);
            obs.nearby.Insert(e);

            if (obs.nearby.Count() >= 24) break; // cap the prompt size
        }
    }

    string ClassifyObject(Object o)
    {
        if (PlayerBase.Cast(o))
        {
            PlayerBase pb = PlayerBase.Cast(o);
            if (pb.GetIdentity()) return "player";
            return "agent"; // another AI NPC (incl. other CortexLink agents)
        }
        if (o.IsInherited(ZombieBase)) return "zombie";
        if (o.IsInherited(AnimalBase)) return "animal";
        if (o.IsInherited(CarScript))  return "vehicle";
        if (o.IsInherited(ItemBase))   return "item";
        return "other";
    }

    bool IsHostile(Object o)
    {
        if (o.IsInherited(ZombieBase)) return true;
        // TODO: cross-reference recent damage events against this id.
        return false;
    }

    void PopulateInventory(CortexLinkObservation obs)
    {
        PlayerBase pb = PlayerBase.Cast(m_Entity);
        if (!pb || !pb.GetInventory()) return;

        array<EntityAI> items = new array<EntityAI>();
        pb.GetInventory().EnumerateInventory(InventoryTraversalType.PREORDER, items);

        foreach (EntityAI it : items)
        {
            if (!it) continue;
            CortexLinkInventoryItem i = new CortexLinkInventoryItem();
            i.className = it.GetType();
            i.quantity  = 1;
            ItemBase ib = ItemBase.Cast(it);
            if (ib) i.quantity = ib.GetQuantity();

            InventoryLocation loc = new InventoryLocation();
            it.GetInventory().GetCurrentInventoryLocation(loc);
            i.slot = typename.EnumToString(InventoryLocationType, loc.GetType());

            obs.inventory.Insert(i);
            if (obs.inventory.Count() >= 24) break;
        }
    }

    // ---------- Plan ingestion ---------------------------------------------

    void ApplyPlan(CortexLinkPlan plan)
    {
        m_ActivePlan     = plan;
        m_ActionIndex    = 0;
        m_PlanExpiresAt  = GetGame().GetTime() * 0.001 + 5.0; // plans are good for 5s

        if (plan.personaUpdate != "" && m_Persona)
        {
            m_Persona.systemPrompt = plan.personaUpdate;
        }

        Print("[CortexLink][agent#" + m_AgentId + "] plan: " + DescribePlan(plan));
    }

    string DescribePlan(CortexLinkPlan plan)
    {
        string s = "";
        for (int i = 0; i < plan.actions.Count(); i++)
        {
            if (i > 0) s += " → ";
            CortexLinkAction a = plan.actions.Get(i);
            s += a.kind;
            if (a.kind == "say") s += "(" + a.text + ")";
            else if (a.kind == "move_to") s += "(" + a.target.ToString() + ")";
            else if (a.kind == "attack" || a.kind == "follow") s += "(#" + a.entityId + ")";
        }
        return s;
    }

    // Advance to the next sub-action if the current one is done/expired.
    ref CortexLinkAction CurrentAction()
    {
        if (!m_ActivePlan || m_ActivePlan.actions.Count() == 0) return null;
        if (m_ActionIndex >= m_ActivePlan.actions.Count()) return null;

        float now = GetGame().GetTime() * 0.001;
        if (now > m_PlanExpiresAt)
        {
            // plan is stale; stop and let next tick pull a new one
            m_ActivePlan = null;
            return null;
        }

        return m_ActivePlan.actions.Get(m_ActionIndex);
    }

    void AdvanceAction()
    {
        m_ActionIndex++;
    }

    void SetStatus(string s) { m_LastActionStatus = s; }

    // ---------- Tick book-keeping ------------------------------------------

    void Tick()
    {
        m_Tick++;
    }

    void Despawn()
    {
        if (m_Entity)
        {
            GetGame().ObjectDelete(m_Entity);
            m_Entity = null;
        }
    }
}
