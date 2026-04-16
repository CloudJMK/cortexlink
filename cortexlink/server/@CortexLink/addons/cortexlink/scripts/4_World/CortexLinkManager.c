// Singleton that owns the lifecycle of every agent NPC, the tick loop, and
// the glue between transport and executor.

class CortexLinkManager
{
    static ref CortexLinkManager s_Instance;

    ref map<int, ref CortexLinkAgentNPC> m_Agents;
    ref CortexLinkTransport              m_Transport;
    ref Timer                            m_Timer;
    int                                  m_Tick;
    int                                  m_NextId;
    bool                                 m_Paused;
    string                               m_Scratchpad;

    void CortexLinkManager()
    {
        m_Agents     = new map<int, ref CortexLinkAgentNPC>();
        m_NextId     = 1;
        m_Tick       = 0;
        m_Paused     = false;
        m_Scratchpad = "";
    }

    static CortexLinkManager GetInstance()
    {
        if (!s_Instance) s_Instance = new CortexLinkManager();
        return s_Instance;
    }

    void Boot()
    {
        Print("[CortexLink] Manager booting");
        CortexLinkConfig.Load();
        CortexLinkConfigData cfg = CortexLinkConfig.Data();
        m_Transport = new CortexLinkTransport(cfg.ipcPrefix);

        m_Timer = new Timer(CALL_CATEGORY_SYSTEM);
        m_Timer.Run(cfg.tickIntervalSec, this, "OnTick", null, true);

        Print("[CortexLink] Tick interval = " + cfg.tickIntervalSec + "s, max agents = " + cfg.maxAgents);
    }

    void Shutdown()
    {
        if (m_Timer) m_Timer.Stop();
        foreach (int k, CortexLinkAgentNPC n : m_Agents)
        {
            if (n)
            {
                m_Transport.RemoveAgent(k);
                n.Despawn();
            }
        }
        m_Agents.Clear();
    }

    // ---------- Spawn / despawn --------------------------------------------

    int SpawnAgent(string personaId, vector pos)
    {
        CortexLinkConfigData cfg = CortexLinkConfig.Data();
        if (m_Agents.Count() >= cfg.maxAgents)
        {
            Print("[CortexLink] refuse spawn — max_agents reached");
            return -1;
        }

        CortexLinkPersona persona = CortexLinkConfig.FindPersona(personaId);
        if (!persona)
        {
            Print("[CortexLink] refuse spawn — unknown persona '" + personaId + "'");
            return -1;
        }

        Object obj = GetGame().CreateObject(persona.npcClassName, pos, false, true, true);
        DayZPlayerImplement npcEntity = DayZPlayerImplement.Cast(obj);
        if (!npcEntity)
        {
            Print("[CortexLink] spawn failed — CreateObject returned null or wrong type (" + persona.npcClassName + ")");
            if (obj) GetGame().ObjectDelete(obj);
            return -1;
        }

        int id = m_NextId++;
        CortexLinkAgentNPC a = new CortexLinkAgentNPC(id, personaId, npcEntity);
        m_Agents.Insert(id, a);

        // Drop the persona handshake into the shared filesystem. The daemon
        // sees a new agents/<id>.json file on its next poll and loads the
        // persona prompt into its internal map.
        m_Transport.WriteAgentMeta(id, personaId, persona.systemPrompt);

        Print("[CortexLink] spawned agent#" + id + " (" + personaId + ") at " + pos.ToString());
        return id;
    }

    void DespawnAgent(int id)
    {
        CortexLinkAgentNPC a = m_Agents.Get(id);
        if (!a) return;
        m_Transport.RemoveAgent(id);
        a.Despawn();
        m_Agents.Remove(id);
        Print("[CortexLink] despawned agent#" + id);
    }

    // ---------- Main loop ---------------------------------------------------

    void OnTick()
    {
        if (m_Paused) return;
        m_Tick++;

        // 1. Prune dead NPCs.
        array<int> toRemove = new array<int>();
        foreach (int id, CortexLinkAgentNPC agent : m_Agents)
        {
            if (!agent || !agent.IsAlive()) toRemove.Insert(id);
        }
        foreach (int rid : toRemove) DespawnAgent(rid);

        if (m_Agents.Count() == 0) return;

        // 2. For each agent: pull a new plan from disk if present, apply the
        //    current action, write the next observation.
        if (CortexLinkConfig.Data().coopMode)
        {
            string external = m_Transport.ReadScratchpad();
            if (external != "") m_Scratchpad = external;
        }

        foreach (int _id, CortexLinkAgentNPC n : m_Agents)
        {
            // 2a. Consume any new plan the daemon has written.
            CortexLinkPlan plan = m_Transport.ReadPlanIfNew(n.m_AgentId);
            if (plan) n.ApplyPlan(plan);

            // 2b. Run one sub-action of the current plan.
            n.Tick();
            CortexLinkExecutor.Apply(n);

            // 2c. Snapshot and publish the observation for this tick.
            CortexLinkObservation o = n.BuildObservation();
            o.scratchpad = m_Scratchpad;
            m_Transport.WriteObservation(o);
        }
    }

    // ---------- Admin chat dispatcher --------------------------------------

    void HandleAdminChat(string text)
    {
        // "#cortex <verb> ..."
        TStringArray parts = new TStringArray();
        text.Split(" ", parts);
        if (parts.Count() < 2) return;
        string verb = parts.Get(1);

        if (verb == "spawn" && parts.Count() >= 5)
        {
            string persona = parts.Get(2);
            vector pos;
            pos[0] = parts.Get(3).ToFloat();
            pos[1] = 0;
            pos[2] = parts.Get(4).ToFloat();
            SpawnAgent(persona, pos);
        }
        else if (verb == "despawn" && parts.Count() >= 3)
        {
            DespawnAgent(parts.Get(2).ToInt());
        }
        else if (verb == "list")
        {
            foreach (int id, CortexLinkAgentNPC n : m_Agents)
            {
                if (!n) continue;
                vector p = n.m_Entity.GetPosition();
                Print("[CortexLink] #" + id + "  " + n.m_PersonaId + "  @ " + p.ToString());
            }
        }
        else if (verb == "pause")   { m_Paused = true;  Print("[CortexLink] paused");  }
        else if (verb == "resume")  { m_Paused = false; Print("[CortexLink] resumed"); }
        else if (verb == "reload")  { CortexLinkConfig.Reload(); }
        else if (verb == "kill")
        {
            array<int> ids = new array<int>();
            foreach (int kid, CortexLinkAgentNPC _n : m_Agents) ids.Insert(kid);
            foreach (int did : ids) DespawnAgent(did);
            m_Transport.Purge();
        }
        else if (verb == "persona" && parts.Count() >= 4)
        {
            int targetId = parts.Get(2).ToInt();
            CortexLinkAgentNPC tgt = m_Agents.Get(targetId);
            if (tgt && tgt.m_Persona)
            {
                string newPrompt = "";
                for (int i = 3; i < parts.Count(); i++)
                {
                    if (i > 3) newPrompt += " ";
                    newPrompt += parts.Get(i);
                }
                tgt.m_Persona.systemPrompt = newPrompt;
                // Republish the persona handshake so the daemon picks up the
                // new prompt on its next poll.
                m_Transport.WriteAgentMeta(targetId, tgt.m_PersonaId, newPrompt);
                Print("[CortexLink] persona updated for agent#" + targetId);
            }
        }
        else
        {
            Print("[CortexLink] unknown or malformed: " + text);
        }
    }
}
