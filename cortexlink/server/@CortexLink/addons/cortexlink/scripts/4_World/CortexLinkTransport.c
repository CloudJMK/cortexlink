// File-based IPC.
//
// Replaces the v1 HTTP/RestApi transport. The engine's JsonFileLoader is
// battle-tested (Community Framework, AI Bandits and many others use it for
// persistence), synchronous, and fails visibly rather than silently.
//
// Protocol
// --------
//   $profile:CortexLink/agents/<id>.json   — persona handshake  (mod → agent)
//   $profile:CortexLink/in/npc_<id>.json   — observation        (mod → agent)
//   $profile:CortexLink/out/npc_<id>.json  — plan               (agent → mod)
//   $profile:CortexLink/scratchpad.json    — shared squad memo  (both)
//
// Atomicity
// ---------
//   * Every message carries a monotonically increasing sequence number
//     (`tick` for observations, `forTick` for plans).
//   * Both sides dedupe: neither acts on a sequence <= the last one it
//     consumed for that agent.
//   * If a reader catches a mid-write file and JsonFileLoader parse fails we
//     just return null; the next poll picks up the completed version. At
//     <1 ms writes on a local NVMe and 150 ms reader polling, the race window
//     is vanishingly small.

class CortexLinkScratchpad
{
    string text = "";
}

class CortexLinkAgentMeta
{
    int    agentId;
    string personaId;
    string systemPrompt;
}

class CortexLinkTransport
{
    string m_Prefix;                       // "$profile:CortexLink"
    ref map<int, int> m_LastPlanTick;      // agentId → last forTick applied

    void CortexLinkTransport(string prefix)
    {
        m_Prefix = prefix;
        m_LastPlanTick = new map<int, int>();
        EnsureDirs();
        Print("[CortexLink] Transport: file IPC at " + m_Prefix);
    }

    void EnsureDirs()
    {
        // MakeDirectory is idempotent-ish — it simply no-ops on existing dirs.
        // We still prefer to have the operator create the directory tree in
        // SETUP.md §3b so missing-write errors surface on boot, not mid-tick.
        MakeDirectory(m_Prefix);
        MakeDirectory(m_Prefix + "/in");
        MakeDirectory(m_Prefix + "/out");
        MakeDirectory(m_Prefix + "/agents");
    }

    // ---------- Mod → agent -------------------------------------------------

    void WriteObservation(CortexLinkObservation obs)
    {
        string path = m_Prefix + "/in/npc_" + obs.agentId + ".json";
        JsonFileLoader<CortexLinkObservation>.JsonSaveFile(path, obs);

        if (CortexLinkConfig.Data().logObservations)
        {
            Print("[CortexLink][agent#" + obs.agentId + "] obs written → " + path);
        }
    }

    void WriteAgentMeta(int agentId, string personaId, string systemPrompt)
    {
        CortexLinkAgentMeta meta = new CortexLinkAgentMeta();
        meta.agentId      = agentId;
        meta.personaId    = personaId;
        meta.systemPrompt = systemPrompt;

        string path = m_Prefix + "/agents/" + agentId + ".json";
        JsonFileLoader<CortexLinkAgentMeta>.JsonSaveFile(path, meta);
    }

    void WriteScratchpad(string text)
    {
        CortexLinkScratchpad s = new CortexLinkScratchpad();
        s.text = text;
        JsonFileLoader<CortexLinkScratchpad>.JsonSaveFile(m_Prefix + "/scratchpad.json", s);
    }

    // ---------- Agent → mod -------------------------------------------------

    // Returns a new plan for this agent if one has appeared since the last
    // consumed forTick, otherwise null.
    CortexLinkPlan ReadPlanIfNew(int agentId)
    {
        string path = m_Prefix + "/out/npc_" + agentId + ".json";
        if (!FileExist(path)) return null;

        CortexLinkPlan plan = new CortexLinkPlan();
        if (!JsonFileLoader<CortexLinkPlan>.JsonLoadFile(path, plan))
        {
            // Likely a partial read during the daemon's write. Harmless; retry
            // next tick. JsonLoadFile returns false on empty/malformed JSON.
            return null;
        }

        int last = 0;
        if (m_LastPlanTick.Contains(agentId)) last = m_LastPlanTick.Get(agentId);
        if (plan.forTick <= last) return null;

        m_LastPlanTick.Set(agentId, plan.forTick);
        return plan;
    }

    string ReadScratchpad()
    {
        string path = m_Prefix + "/scratchpad.json";
        if (!FileExist(path)) return "";
        CortexLinkScratchpad s = new CortexLinkScratchpad();
        if (!JsonFileLoader<CortexLinkScratchpad>.JsonLoadFile(path, s)) return "";
        return s.text;
    }

    // ---------- Cleanup -----------------------------------------------------

    void RemoveAgent(int agentId)
    {
        string sid = agentId.ToString();
        string a = m_Prefix + "/agents/" + sid + ".json";
        string i = m_Prefix + "/in/npc_"  + sid + ".json";
        string o = m_Prefix + "/out/npc_" + sid + ".json";
        if (FileExist(a)) DeleteFile(a);
        if (FileExist(i)) DeleteFile(i);
        if (FileExist(o)) DeleteFile(o);
        m_LastPlanTick.Remove(agentId);
    }

    void Purge()
    {
        // Used by `#cortex kill`. Best-effort: we only know about currently
        // tracked agents via RemoveAgent; leftover files from a crashed prior
        // run will be overwritten/ignored on next spawn.
        m_LastPlanTick.Clear();
    }
}
