// Runtime configuration. Loaded from C:\CortexLink\cortexlink.json on boot.
// Anything mutable at runtime (endpoint, tick interval, persona catalog, admin
// list) lives here so we can hot-reload without a server restart.

class CortexLinkPersona
{
    string id;              // "scientist", "raider", …
    string npcClassName;    // Enforce Script entity class to spawn ("SurvivorM_Jose" etc.)
    string systemPrompt;    // persona/instructions appended to the agent's system prompt
    string loadout;         // optional name of a CfgMods loadout preset
}

class CortexLinkConfigData
{
    // Absolute path the daemon also reads. The mod prepends "$profile:" to
    // engine file calls, but the daemon needs the absolute equivalent so both
    // sides end up touching the same bytes. The default assumes a
    // -profiles=C:\DayZServer\profiles launch (see start-server.bat).
    string ipc_root               = "C:\\DayZServer\\profiles\\CortexLink";
    // Path used on the mod side (engine expands $profile:). Must point at the
    // same directory as ipc_root above.
    string ipcPrefix              = "$profile:CortexLink";
    float  tickIntervalSec        = 1.0;
    int    maxAgents              = 8;
    bool   coopMode               = false;
    bool   logObservations        = false; // noisy, enable only when iterating prompts
    ref array<string> adminIds    = new array<string>();
    ref array<ref CortexLinkPersona> personas = new array<ref CortexLinkPersona>();
}

class CortexLinkConfig
{
    static ref CortexLinkConfigData s_Data;
    static const string CONFIG_PATH = "$profile:../CortexLink/cortexlink.json"; // resolved below
    static const string CONFIG_ABS  = "C:\\CortexLink\\cortexlink.json";

    static void Load()
    {
        s_Data = new CortexLinkConfigData();

        // Seed defaults so we're always runnable even with no config file.
        CortexLinkPersona scientist = new CortexLinkPersona();
        scientist.id = "scientist";
        scientist.npcClassName = "SurvivorM_Jose";
        scientist.systemPrompt = "You are a cautious ex-researcher surviving in Chernarus. You avoid combat, scavenge methodically, and speak in short clipped sentences.";
        s_Data.personas.Insert(scientist);

        CortexLinkPersona medic = new CortexLinkPersona();
        medic.id = "medic";
        medic.npcClassName = "SurvivorM_Niki";
        medic.systemPrompt = "You are a battlefield medic. You follow the nearest friendly, heal players below 60 health, and prefer cover.";
        s_Data.personas.Insert(medic);

        CortexLinkPersona raider = new CortexLinkPersona();
        raider.id = "raider";
        raider.npcClassName = "SurvivorM_Boris";
        raider.systemPrompt = "You are an aggressive bandit. You ambush from elevation, call shots to squadmates, and retreat below 30 health.";
        s_Data.personas.Insert(raider);

        // Overlay with on-disk JSON if present.
        if (FileExist(CONFIG_ABS))
        {
            JsonFileLoader<CortexLinkConfigData>.JsonLoadFile(CONFIG_ABS, s_Data);
            Print("[CortexLink] config loaded from " + CONFIG_ABS);
        }
        else
        {
            Print("[CortexLink] config file missing, using built-in defaults");
        }
    }

    static void Reload()
    {
        Load();
        Print("[CortexLink] config reloaded");
    }

    static bool IsAdmin(string plainId)
    {
        if (!s_Data) Load();
        if (s_Data.adminIds.Count() == 0) return true; // permissive if no list configured
        return s_Data.adminIds.Find(plainId) != -1;
    }

    static CortexLinkPersona FindPersona(string id)
    {
        if (!s_Data) Load();
        foreach (CortexLinkPersona p : s_Data.personas)
        {
            if (p.id == id) return p;
        }
        return null;
    }

    static CortexLinkConfigData Data()
    {
        if (!s_Data) Load();
        return s_Data;
    }
}
