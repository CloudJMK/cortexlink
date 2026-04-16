// CortexLink addon descriptor.
// Server-only: no CfgVehicles, no CfgMagazines, no CfgWeapons — nothing that
// would ever need to be replicated to a joining client. We extend only the
// script modules, which the server runs in isolation.

class CfgPatches
{
    class CortexLink
    {
        units[] = {};
        weapons[] = {};
        requiredVersion = 0.1;
        requiredAddons[] =
        {
            "DZ_Data",
            "DZ_Scripts",
            "CF_Scripts",       // Community Framework
            "AIBandits_Scripts" // optional but recommended — referenced via weak bindings in Executor
        };
    };
};

class CfgMods
{
    class CortexLink
    {
        dir         = "CortexLink";
        name        = "CortexLink";
        credits     = "Bob / Bob-Main-PC";
        author      = "Bob";
        type        = "mod";
        dependencies[] = {"Game", "World", "Mission"};

        class defs
        {
            class gameScriptModule
            {
                value    = "";
                files[]  = {"CortexLink/scripts/3_Game"};
            };
            class worldScriptModule
            {
                value    = "";
                files[]  = {"CortexLink/scripts/4_World"};
            };
            class missionScriptModule
            {
                value    = "";
                files[]  = {"CortexLink/scripts/3_Game"};
            };
        };
    };
};
