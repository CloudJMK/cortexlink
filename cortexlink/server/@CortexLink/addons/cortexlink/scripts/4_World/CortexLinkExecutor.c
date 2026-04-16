// Translates high-level agent actions into in-game behavior on the NPC.
//
// Design rule: every action must either succeed, fail cleanly with a status
// string the next observation will report back, or mark itself in_progress so
// the agent knows it's still running. The agent is responsible for deciding
// when to abort; the executor never second-guesses a plan.
//
// The NPC-side hooks intentionally go through AI Bandits' public API where
// possible (path-to, shoot-at, pickup). If AI Bandits isn't loaded, we fall
// back to engine-level primitives (SetPosition, DamageSystem) so a developer
// can still smoke-test without the dependency.

class CortexLinkExecutor
{
    static void Apply(CortexLinkAgentNPC npc)
    {
        if (!npc || !npc.IsAlive())
        {
            if (npc) npc.SetStatus("failed:dead_or_missing");
            return;
        }

        CortexLinkAction a = npc.CurrentAction();
        if (!a)
        {
            DoIdle(npc);
            npc.SetStatus("ok");
            return;
        }

        string result;
        switch (a.kind)
        {
            case "move_to":   result = DoMoveTo(npc, a);   break;
            case "look_at":   result = DoLookAt(npc, a);   break;
            case "follow":    result = DoFollow(npc, a);   break;
            case "attack":    result = DoAttack(npc, a);   break;
            case "say":       result = DoSay(npc, a);      break;
            case "pickup":    result = DoPickup(npc, a);   break;
            case "drop":      result = DoDrop(npc, a);     break;
            case "use":       result = DoUse(npc, a);      break;
            case "wait":      result = DoWait(npc, a);     break;
            case "idle":      DoIdle(npc); result = "ok";  break;
            default:          result = "failed:unknown_action:" + a.kind;
        }

        npc.SetStatus(result);

        // Advance to next sub-action unless the current one is still running.
        if (result != "in_progress") npc.AdvanceAction();
    }

    // ---------- Action implementations -------------------------------------

    static string DoMoveTo(CortexLinkAgentNPC npc, CortexLinkAction a)
    {
        // AI Bandits exposes PathTo on its SurvivorBase derivative. We look it
        // up by name so the mod still compiles without AI Bandits present.
        if (CallMovePath(npc.m_Entity, a.target)) return "in_progress";
        // Fallback for non-navmesh NPCs — teleport-step 1 m per tick.
        vector here = npc.m_Entity.GetPosition();
        vector dir  = a.target - here;
        float  d    = dir.Length();
        if (d < 1.5) return "ok";
        dir.Normalize();
        npc.m_Entity.SetPosition(here + dir * Math.Clamp(d, 0, 1.0));
        return "in_progress";
    }

    static string DoLookAt(CortexLinkAgentNPC npc, CortexLinkAction a)
    {
        vector diff = a.target - npc.m_Entity.GetPosition();
        diff[1] = 0;
        diff.Normalize();
        npc.m_Entity.SetDirection(diff);
        return "ok";
    }

    static string DoFollow(CortexLinkAgentNPC npc, CortexLinkAction a)
    {
        Object tgt = GetGame().GetObjectByNetworkId(a.entityId, 0);
        if (!tgt) tgt = FindObjectById(a.entityId);
        if (!tgt) return "failed:target_missing";
        return DoMoveTo(npc, ActionToMove(tgt.GetPosition()));
    }

    static string DoAttack(CortexLinkAgentNPC npc, CortexLinkAction a)
    {
        Object tgt = FindObjectById(a.entityId);
        if (!tgt) return "failed:target_missing";
        EntityAI eaTgt = EntityAI.Cast(tgt);
        if (!eaTgt) return "failed:target_not_damageable";

        if (CallShootAt(npc.m_Entity, eaTgt)) return "in_progress";

        // Fallback: apply direct damage if within melee range.
        vector here = npc.m_Entity.GetPosition();
        if (vector.Distance(here, eaTgt.GetPosition()) > 2.0) return "failed:out_of_range";
        eaTgt.DecreaseHealth("", "", 20.0);
        return "ok";
    }

    static string DoSay(CortexLinkAgentNPC npc, CortexLinkAction a)
    {
        if (a.text == "") return "failed:empty_text";
        // Global chat, attributed to the agent persona.
        string line = "[" + npc.m_PersonaId + "#" + npc.m_AgentId + "] " + a.text;
        GetGame().ChatPlayer(line);
        return "ok";
    }

    static string DoPickup(CortexLinkAgentNPC npc, CortexLinkAction a)
    {
        // Two modes: by entityId (specific) or by className (nearest match).
        Object item;
        if (a.entityId != 0)
        {
            item = FindObjectById(a.entityId);
        }
        else if (a.className != "")
        {
            item = FindNearestItem(npc.m_Entity.GetPosition(), a.className, 10.0);
        }
        if (!item) return "failed:no_such_item";
        ItemBase ib = ItemBase.Cast(item);
        if (!ib) return "failed:not_an_item";

        PlayerBase pb = PlayerBase.Cast(npc.m_Entity);
        if (!pb) return "failed:not_a_player_npc";

        if (vector.Distance(pb.GetPosition(), ib.GetPosition()) > 3.0)
            return "failed:too_far";

        pb.GetHumanInventory().TakeEntityToHands(InventoryMode.SERVER, ib);
        return "ok";
    }

    static string DoDrop(CortexLinkAgentNPC npc, CortexLinkAction a)
    {
        PlayerBase pb = PlayerBase.Cast(npc.m_Entity);
        if (!pb) return "failed:not_a_player_npc";
        EntityAI inHands = pb.GetHumanInventory().GetEntityInHands();
        if (!inHands) return "failed:nothing_in_hands";
        pb.GetHumanInventory().DropEntityInHands(InventoryMode.SERVER, inHands);
        return "ok";
    }

    static string DoUse(CortexLinkAgentNPC npc, CortexLinkAction a)
    {
        // "use" runs the default single-hand action on the held item (eat, drink,
        // bandage self, reload). For now we report back — hooks vary widely
        // across item classes and keeping the set orthogonal is more important
        // than being exhaustive.
        return "failed:use_not_implemented";
    }

    static string DoWait(CortexLinkAgentNPC npc, CortexLinkAction a)
    {
        // Wait is essentially a no-op that keeps in_progress until `duration`
        // elapses relative to plan start. The agent can use this to pace itself.
        float elapsed = GetGame().GetTime() * 0.001 - (npc.m_PlanExpiresAt - 5.0);
        if (elapsed >= a.duration) return "ok";
        return "in_progress";
    }

    static void DoIdle(CortexLinkAgentNPC npc)
    {
        // No-op. AI Bandits' own idle animation loop takes over when we don't
        // push a nav target.
    }

    // ---------- Helpers ----------------------------------------------------

    // Use reflection (GameScript.CallFunction) so we compile with or without
    // AI Bandits present. AI Bandits' SurvivorBase derivative typically
    // exposes `PathTo(vector pos)` / `ShootAt(EntityAI target)`. If the
    // function isn't found we return false and the caller uses the fallback.
    // GameScript.CallFunction returns a non-negative value on success.
    static bool CallMovePath(DayZPlayerImplement entity, vector pos)
    {
        Man man = Man.Cast(entity);
        if (!man) return false;
        int rc = GetGame().GameScript.CallFunction(man, "PathTo", null, pos);
        return rc >= 0;
    }

    static bool CallShootAt(DayZPlayerImplement entity, EntityAI target)
    {
        Man man = Man.Cast(entity);
        if (!man) return false;
        int rc = GetGame().GameScript.CallFunction(man, "ShootAt", null, target);
        return rc >= 0;
    }

    static Object FindObjectById(int id)
    {
        // Runtime object registry lookup — works for items and entities.
        return GetGame().GetObjectByNetworkId(id, 0);
    }

    static Object FindNearestItem(vector pos, string className, float radius)
    {
        array<Object> found = new array<Object>();
        array<CargoBase> cargo = new array<CargoBase>();
        GetGame().GetObjectsAtPosition3D(pos, radius, found, cargo);
        Object best;
        float bestDist = radius + 1.0;
        foreach (Object o : found)
        {
            if (o.GetType() != className) continue;
            float d = vector.Distance(pos, o.GetPosition());
            if (d < bestDist) { best = o; bestDist = d; }
        }
        return best;
    }

    static CortexLinkAction ActionToMove(vector p)
    {
        CortexLinkAction a = new CortexLinkAction();
        a.kind   = "move_to";
        a.target = p;
        return a;
    }
}
