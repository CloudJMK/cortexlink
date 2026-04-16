// Boot hook. The mission is the first server-side script context that's
// guaranteed to be alive; we wait until OnMissionStart so the world, players,
// and any dependent mods (CF, AI Bandits) are up before we tick.

modded class MissionServer
{
    ref CortexLinkManager m_CortexLink;

    override void OnInit()
    {
        super.OnInit();
        Print("[CortexLink] Mission OnInit");
    }

    override void OnMissionStart()
    {
        super.OnMissionStart();

        if (!m_CortexLink)
        {
            m_CortexLink = CortexLinkManager.GetInstance();
            m_CortexLink.Boot();
        }
    }

    override void OnMissionFinish()
    {
        if (m_CortexLink)
        {
            m_CortexLink.Shutdown();
            m_CortexLink = null;
        }
        super.OnMissionFinish();
    }

    // Admin chat commands — see SETUP.md §6.
    // We key off '#cortex ' so we don't collide with other mods' '#' hooks.
    override void OnEvent(EventType eventTypeId, Param params)
    {
        super.OnEvent(eventTypeId, params);

        if (eventTypeId == ChatMessageEventTypeID)
        {
            ChatMessageEventParams p = ChatMessageEventParams.Cast(params);
            if (!p) return;

            string text = p.param2;
            if (text.IndexOf("#cortex ") != 0) return;

            // Only accept from admins. In DayZ a logged-in admin's identity
            // is tagged with a priv id via #login; we check membership.
            PlayerIdentity ident = p.param4;
            if (!ident || !CortexLinkConfig.IsAdmin(ident.GetPlainId()))
            {
                Print("[CortexLink] chat cmd rejected: not admin (" + ident.GetName() + ")");
                return;
            }

            if (m_CortexLink) m_CortexLink.HandleAdminChat(text);
        }
    }
}
