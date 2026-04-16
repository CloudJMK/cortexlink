# CortexLink — Setup on Bob-Main-PC

Target: Windows 11 · i5-13600K · RTX 4070 Ti (12 GB) · 64 GB RAM.

Total time: ~30 minutes the first time. You only do §1 and §2 once.

---

## 1. Prerequisites

Open an **elevated PowerShell** (right-click → Run as Administrator).

```powershell
winget install --id Ollama.Ollama
winget install --id Python.Python.3.12
winget install --id Microsoft.VisualStudioCode
winget install --id Valve.Steam         # if not already installed
```

Reopen PowerShell so `ollama` and `python` are on PATH.

Pull the default model once (about 5.2 GB download):

```powershell
ollama pull qwen2.5:7b-instruct-q5_K_M
```

Verify your GPU is being used:

```powershell
ollama run qwen2.5:7b-instruct-q5_K_M "Say hi in 3 words."
# Open a second terminal:
nvidia-smi
# You should see ollama using ~5.5 GB VRAM on the 4070 Ti.
```

---

## 2. DayZ dedicated server

If you already have a working modded DayZ server, skip ahead. Otherwise:

1. In **Steam → Library → Tools**, install **DayZ Server**.
2. Copy the install to a working folder, e.g. `C:\DayZServer`, so Steam doesn't overwrite edits.
3. In Steam, subscribe to these Workshop items (the DayZ *client* handles Workshop; you'll copy the downloaded folders to the server):
   - **Community Framework** (CF) — required dependency
   - **AI Bandits** — Workshop ID `3628006769`
4. Copy the mod folders from `...\Steam\steamapps\common\DayZ\!Workshop\@CommunityFramework` and `@AIBandits` into `C:\DayZServer\`.

Confirm the server starts vanilla before adding CortexLink:

```powershell
cd C:\DayZServer
.\DayZServer_x64.exe -config=serverDZ.cfg -port=2302 -profiles=C:\DayZServer\profiles -mod=@CommunityFramework;@AIBandits -dologs -adminlog -netlog -freezecheck
```

Connect from the DayZ client (with the same mods loaded via **DayZ Launcher**) to make sure the base stack is healthy.

---

## 3. Install CortexLink

From the folder where you unpacked `cortexlink/`:

```powershell
# 3a. Copy the server mod
xcopy /E /I /Y cortexlink\server\@CortexLink C:\DayZServer\@CortexLink

# 3b. Create the shared IPC directory inside the profile. Both the mod (via
#     $profile:CortexLink/...) and the Python daemon (via ipc_root in the
#     config) will read and write here. Nothing else should touch it.
New-Item -ItemType Directory -Force -Path C:\DayZServer\profiles\CortexLink\in     | Out-Null
New-Item -ItemType Directory -Force -Path C:\DayZServer\profiles\CortexLink\out    | Out-Null
New-Item -ItemType Directory -Force -Path C:\DayZServer\profiles\CortexLink\agents | Out-Null

# 3c. Put the shared config somewhere both sides can read. Python defaults to
#     C:\CortexLink\cortexlink.json; the mod reads it from the same path.
New-Item -ItemType Directory -Force -Path C:\CortexLink | Out-Null
Copy-Item cortexlink\config\cortexlink.json C:\CortexLink\ -Force

# 3d. Create the agent venv and install deps (no more fastapi/uvicorn)
cd cortexlink\agent
py -3.12 -m venv .venv
.\.venv\Scripts\Activate.ps1
pip install --upgrade pip
pip install -r requirements.txt
```

### 3e. Tell the server to actually load the mod

Edit your launch line to add `@CortexLink` **last** (order matters — it extends CF and AI Bandits) and pin `-profiles=`:

```
-profiles=C:\DayZServer\profiles -mod=@CommunityFramework;@AIBandits;@CortexLink
```

The `-profiles=` flag is now **required** because the mod uses `$profile:CortexLink/...` paths and Python's `ipc_root` in `cortexlink.json` must point at the same absolute location. `scripts\start-server.bat` already does both.

The mod is server-only. Do **not** distribute `@CortexLink` to players — they don't need it and they won't have it.

> **No more RestApi whitelist.** If you did §3d from an earlier v1 build, remove the `restApiAllowedHosts[]` line from `serverDZ.cfg` — it's no longer needed and gets logged as an unknown setting on newer DayZ versions.

---

## 4. First run

Open **two** terminals.

### Terminal A — the agent daemon

```powershell
cd cortexlink
.\scripts\start-agent.ps1
```

You should see:

```
[cortex] Ollama reachable at http://127.0.0.1:11434
[cortex] Model qwen2.5:7b-instruct-q5_K_M loaded (5.4 GB VRAM)
[cortex] Daemon watching C:\DayZServer\profiles\CortexLink (poll 150ms)
[cortex] Memory: C:\CortexLink\memory\events.sqlite (fresh)
```

Smoke test the LLM + LangGraph path without the game:

```powershell
python agent\smoke-test.py
# [smoke] wrote fake observation for agent 999
# [smoke] plan received: [{"kind":"move_to","target":[7515,0,3495]},{"kind":"say","text":"Anyone there?"}]
```

### Terminal B — the DayZ server

```powershell
cd cortexlink
.\scripts\start-server.bat
```

In the RPT log (`C:\DayZServer\profiles\*.RPT`) watch for:

```
SCRIPT       : [CortexLink] Manager booting
SCRIPT       : [CortexLink] Transport: file IPC at $profile:CortexLink
SCRIPT       : [CortexLink] Tick interval = 1.00 s, max agents = 8
```

### Terminal C — your DayZ client

Launch **DayZ Launcher**, enable `@CommunityFramework` and `@AIBandits` only (the client never sees `@CortexLink`), and connect to `127.0.0.1:2302`.

In chat, once logged in as admin:

```
#login <your admin password from serverDZ.cfg>
#cortex spawn scientist 7500 0 3500
```

A scientist NPC spawns at (7500, 0, 3500). Within ~1.5 s you'll see their first decision in the RPT:

```
SCRIPT : [CortexLink][agent#1] obs written → in\npc_1.json (0.6 KB)
SCRIPT : [CortexLink][agent#1] plan read: move_to(7515,0,3495) → say("Anyone there?")
```

You can also open the JSON files live in VS Code:

```
C:\DayZServer\profiles\CortexLink\in\npc_1.json    ← last observation
C:\DayZServer\profiles\CortexLink\out\npc_1.json   ← last plan
```

If something goes wrong, §7 has triage.

---

## 5. Daily workflow (VS Code)

```powershell
code cortexlink
```

In VS Code:

1. Terminal 1 — `.\scripts\start-agent.ps1` (keep running)
2. Terminal 2 — `.\scripts\start-server.bat`
3. Terminal 3 — DayZ client
4. Keep `in\npc_1.json` + `out\npc_1.json` open side-by-side — you can literally watch the conversation flow.

Hot-reload: changing files under `agent/cortex/` is picked up on the next daemon pass (the daemon re-imports on file change in dev mode). Changing Enforce Script requires a server restart; you can `#cortex reload` to re-read `cortexlink.json` without restarting.

---

## 6. Admin chat commands

All are admin-only.

| Command                             | Effect                                                 |
|-------------------------------------|--------------------------------------------------------|
| `#cortex spawn <class> <x> <y> <z>` | Register a new agent NPC. `<class>` is any key in `CortexLinkConfig.c` (`scientist`, `medic`, `raider`, …). |
| `#cortex list`                      | Print all active agent IDs, classes, and positions.    |
| `#cortex despawn <id>`              | Remove agent `<id>`.                                   |
| `#cortex pause` / `#cortex resume`  | Halt/resume the tick loop.                             |
| `#cortex persona <id> <free text>`  | Hot-swap the agent's persona line (no restart).        |
| `#cortex reload`                    | Re-read `cortexlink.json` without restarting server.   |
| `#cortex kill`                      | Despawn everything, clear the registry.                |

---

## 7. Troubleshooting

**RPT: `[CortexLink] failed to open $profile:CortexLink/in/npc_1.json`.** The IPC directory doesn't exist. Re-run §3b or confirm `-profiles=C:\DayZServer\profiles` is on the server command line.

**Daemon sees no files appear.** The mod and daemon are writing to different paths. Check that `ipc_root` in `C:\CortexLink\cortexlink.json` matches where `$profile:CortexLink/` actually resolves to (usually `{-profiles value}\CortexLink`). When in doubt, `Get-Item C:\DayZServer\profiles\CortexLink\in\*.json` after spawning an agent.

**Daemon: `ollama connection refused`.** Ollama service isn't running. `Get-Service Ollama` → `Start-Service Ollama`. Or just run `ollama serve` in a throwaway terminal.

**Daemon parses observation but NPC doesn't move.** Make sure the entity class supports pathing. AI Bandits NPCs do; plain `SurvivorBase` does not. Check `CortexLinkExecutor.c` logs — `move_to` requires the target to be within ~300 m of the NPC's current cell for AI Bandits' navmesh.

**Agent skips ticks with `bad observation in ...`.** Rare mid-write race. Harmless — the next pass will catch the completed file. If it's persistent, check disk/antivirus isn't locking files; add `C:\DayZServer\profiles\CortexLink` to Defender's exclusions.

**LLM too slow.** Try `qwen2.5:7b-instruct-q4_K_M` (~4 GB VRAM, ~15% faster) or lower `max_output_tokens` in `cortexlink.json` to 128.

**I want to use a bigger model.** Stop Ollama, `ollama pull qwen2.5:14b-instruct-q4_K_M`, edit `cortexlink.json` → `"ollama_model": "qwen2.5:14b-instruct-q4_K_M"`, `#cortex reload`.

---

## 8. Uninstall

```powershell
Stop-Service -Name "DayZServer*" -ErrorAction SilentlyContinue
Remove-Item -Recurse -Force C:\DayZServer\@CortexLink
Remove-Item -Recurse -Force C:\DayZServer\profiles\CortexLink
Remove-Item -Recurse -Force C:\CortexLink
# Edit your launch: drop @CortexLink from -mod=
```

Done. No leftover client state anywhere.
