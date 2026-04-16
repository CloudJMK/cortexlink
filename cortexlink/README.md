# CortexLink — Local AI Control for Modded DayZ NPCs

CortexLink gives a local Python agent (LangGraph-style, running a local LLM on an RTX 4070 Ti) **full dynamic control of one or more AI NPCs in a modded, self-hosted DayZ server**. Everything runs on a single Windows 11 box. Nothing touches the game client, so there is **zero BattlEye risk** — BattlEye is a client-side anti-cheat, and CortexLink is a **server-only mod**. Any vanilla or modded client can connect.

> Target rig — "Bob-Main-PC": i5-13600K, RTX 4070 Ti (12 GB), 64 GB RAM, Windows 11.

---

## What it does

1. A server-only Enforce Script mod (`@CortexLink`) registers one or more in-game NPCs as *agent-controlled*.
2. Each server tick (default 1 Hz) the mod snapshots each agent's **observation** and writes it to `$profile:CortexLink/in/npc_<id>.json` using the engine's native `JsonFileLoader`.
3. A Python daemon polls that directory every ~150 ms. New observations go through a **LangGraph** agent powered by **Ollama + Qwen 2.5 7B Instruct** (fits easily in 12 GB VRAM, ~70 tok/s). The resulting plan is written to `$profile:CortexLink/out/npc_<id>.json`.
4. On the next tick the mod reads the plan, checks `forTick`, and applies it via the `CommandExecutor` — move, look, attack, follow, pick up, drop, say, wait.
5. Short/long-term memory persists in SQLite + Chroma so agents remember players and places across sessions.

```
┌──────────────────────────────────────────────┐
│  DayZ Dedicated Server (Windows)             │
│  DayZServer_x64.exe -mod=@CortexLink;...     │
│  ┌────────────────────────────────────────┐  │
│  │ @CortexLink  (server-only mod)         │  │
│  │   CortexLinkManager  (1 Hz tick)       │  │
│  │   AgentNPC × N                         │  │
│  │   Executor      → apply to NPC         │  │
│  │   Transport     ↓ write obs JSON       │  │
│  │                 ↑ read plan JSON       │  │
│  └───────────────────┬────────────────────┘  │
└──────────────────────┼───────────────────────┘
                       │ local filesystem
                       │ C:\DayZServer\profiles\CortexLink\
                       │   ├─ in\npc_<id>.json       (mod → agent)
                       │   ├─ out\npc_<id>.json      (agent → mod)
                       │   ├─ agents\<id>.json       (persona handshake)
                       │   └─ scratchpad.json        (shared squad memo)
                       │
┌──────────────────────▼───────────────────────┐
│  Python daemon  (LangGraph + Ollama)         │
│   polls in/*.json  every poll_interval_s     │
│   Plan  →  Act  →  Reflect (LangGraph)       │
│   writes plans to out/npc_<id>.json          │
│   Memory: SQLite (events) + Chroma (RAG)     │
└──────────────────────────────────────────────┘
```

---

## Why this shape

**Server-only mod, no client-side code.** BattlEye only inspects the client. Since CortexLink ships as a server-only addon and never patches anything a player downloads, players join with a vanilla or lightly-modded client and BattlEye stays silent. There is nothing for it to flag.

**File-based IPC, not HTTP.** Enforce Script's `RestApi` works, but in practice it's flaky on dedicated servers — whitelist configuration drifts between DayZ versions, occasional silent drops during heavy ticks, and no feedback when a request never fires. File IPC is what every battle-tested DayZ mod (including AI Bandits) already uses for server↔external-process bridges. It's synchronous, inspectable with any text editor, trivial to debug (`Get-Content -Wait npc_1.json`), and zero external network configuration. Atomicity is handled by (a) writing observations via the engine's `JsonFileLoader` — a single completed `FPrint` per tick — and (b) sequence-numbering every message with `tick` / `forTick` so neither side can act on a stale or partially-written record.

**Async cadence is preserved.** The server ticks at 1 Hz and drops the observation; the Python daemon polls at 150 ms and picks it up *whenever the LLM is free*. The executor always applies the *latest* plan and continues the previous one while a new one is being generated. If the agent stalls, plans naturally expire after 5 s and the NPC idles. You never block the server's simulation loop.

**AI Bandits (Workshop 3628006769) as the spawner.** AI Bandits gives you a battle-tested way to actually put human-shaped AI into the world. CortexLink takes over the decision loop for any AI Bandit entity spawned through `CortexLinkManager.SpawnAgent` — the bandit's navigation, shooting, and animation stay intact, but *what* it does each second is decided by your LLM.

**LangGraph, modest model, JSON output.** Qwen 2.5 7B Instruct is excellent at structured JSON, runs at 60–90 tok/s on a 4070 Ti at Q5_K_M, and leaves 5 GB of VRAM headroom. A tiny LangGraph (`observe → plan → reflect`) keeps the reasoning trace inspectable and hot-swappable for RL or larger models later.

---

## Repository layout

```
cortexlink/
├── README.md                    ← you are here
├── SETUP.md                     ← step-by-step install on Bob-Main-PC
├── server/
│   └── @CortexLink/             ← drop into DayZServer install root
│       ├── meta.cpp
│       └── addons/cortexlink/
│           ├── config.cpp
│           └── scripts/
│               ├── 3_Game/CortexLinkMission.c
│               └── 4_World/
│                   ├── CortexLinkConfig.c
│                   ├── CortexLinkManager.c
│                   ├── CortexLinkAgentNPC.c
│                   ├── CortexLinkTypes.c         ← Observation + Command DTOs
│                   ├── CortexLinkTransport.c     ← FileHandle / JsonFileLoader IPC
│                   └── CortexLinkExecutor.c      ← action → NPC behavior
├── agent/
│   ├── requirements.txt
│   ├── run.py                   ← `python run.py`
│   ├── smoke-test.py            ← drop fake observation files to test the agent alone
│   ├── prompts/system.md
│   └── cortex/
│       ├── __init__.py
│       ├── daemon.py            ← polling loop (replaces FastAPI server)
│       ├── agent.py             ← LangGraph graph
│       ├── llm.py               ← Ollama client (JSON mode)
│       ├── schemas.py           ← Pydantic contracts shared with mod
│       ├── memory.py            ← SQLite + Chroma
│       └── config.py
├── config/
│   └── cortexlink.json          ← shared runtime config (both sides read it)
└── scripts/
    ├── start-server.bat         ← launches DayZ dedicated
    └── start-agent.ps1          ← launches Ollama + Python daemon
```

---

## Quick start (TL;DR — full detail in [SETUP.md](SETUP.md))

```powershell
# 1. Install prerequisites (once)
winget install Ollama.Ollama
winget install Python.Python.3.12
ollama pull qwen2.5:7b-instruct-q5_K_M

# 2. Copy the mod into your server
xcopy /E /I cortexlink\server\@CortexLink "C:\DayZServer\@CortexLink"

# 3. Make the IPC directory the mod and daemon will share
mkdir C:\DayZServer\profiles\CortexLink\in
mkdir C:\DayZServer\profiles\CortexLink\out
mkdir C:\DayZServer\profiles\CortexLink\agents

# 4. Start the agent daemon (watches the IPC directory)
.\cortexlink\scripts\start-agent.ps1

# 5. Start the DayZ server — note the explicit -profiles=
.\cortexlink\scripts\start-server.bat
```

Join the server, run `#login <adminpass>`, then in chat:

```
#cortex spawn scientist 7500 0 3500
#cortex list
#cortex despawn 1
```

The first NPC's decisions show up in the server RPT; you can also `tail -f` the `in/npc_1.json` and `out/npc_1.json` files in VS Code to watch the conversation.

---

## Performance notes (Bob-Main-PC)

| Component                | Budget              | Headroom                         |
|--------------------------|---------------------|----------------------------------|
| DayZ dedicated server    | 2–3 CPU cores, ~4 GB RAM | i5-13600K has 14C/20T — plenty    |
| Ollama + Qwen 2.5 7B Q5  | ~5.5 GB VRAM, 1 CPU | 4070 Ti has 12 GB — room for vision LoRA later |
| Python daemon            | 1 CPU, ~200 MB RAM  | negligible                       |
| Chroma (RAG)             | ~200 MB RAM         | negligible                       |

Latency you should see end-to-end (observation file written → plan file read back):

- Snapshot + JSON save: 2–8 ms
- Filesystem poll + read: 0–150 ms (average ~75 ms)
- LLM (7B Q5, 256 out tok): 280–650 ms
- JSON write + mod read: 2–5 ms
- **Total: ~400–800 ms typical, well under a 1 s tick**

If you push N ≥ 8 agents, lower `poll_interval_s` to 0.05 or increase `tick_interval_sec` to 1.5 s. The mod still serves new observations at full cadence; the daemon simply round-robins.

---

## Extensibility

**RAG / long-term memory.** `memory.py` already embeds tick summaries into Chroma. Any custom retriever plugs into the `Plan` node via `Agent.retriever`.

**Vision.** Add a sibling file channel: mod writes `$profile:CortexLink/vision/npc_<id>.png` via the engine's screenshot hooks; the daemon passes it through SmolVLM-256M or Moondream2 on the same 4070 Ti.

**RL.** Each tick writes an `(obs, action, reward)` row to `memory/episodes.sqlite`. Rewards can be shaped from game events already captured in the observation. Swap the `Plan` node for a PPO policy; keep the same JSON contract.

**Multi-agent coordination.** The daemon processes all observations in one pass and shares a scratchpad via `scratchpad.json`. Turn on `coop_mode` in `cortexlink.json` and each agent sees the squad scratchpad on its next tick.

**Bigger models.** Point `ollama_model` at `qwen2.5:14b-instruct-q4_K_M` (~8.5 GB) or `qwen2.5-coder:7b` for tool-heavy play. No code changes; `#cortex reload` applies it.

---

## Development in VS Code

Open `cortexlink/` as a workspace. Recommended extensions:

- **Python** (ms-python.python) — agent side
- **Enfusion Workbench** or the community **Enfusion Script Language Support** — Enforce Script syntax highlighting
- **File Watcher** or just open `C:\DayZServer\profiles\CortexLink\in\npc_1.json` and `out\npc_1.json` side-by-side with auto-refresh on — live view of the obs/plan exchange
- **SQLite Viewer** — inspect `memory/events.sqlite` while the agent is running

Run configurations (`agent/.vscode/launch.json` included):

- `Agent: run daemon` — main loop with auto-reload
- `Agent: smoke test` — drops a synthetic observation into `in/` and prints the plan the agent writes back — exercises the full stack without the DayZ server running

---

## Safety & scope

- **No client-side code.** Nothing in `@CortexLink` is shipped to joining clients.
- **Local filesystem only.** No network interface is opened. The daemon doesn't bind any port.
- **Offline.** Ollama runs fully local. Nothing about gameplay leaves the machine.
- **Kill switch.** `#cortex pause` halts all ticks; `#cortex kill` despawns every agent and purges the IPC directory.

---

## Where to go next

Once you have one scientist wandering Chernarus and reacting to you, try:

- `#cortex spawn medic` — a companion NPC that follows you and heals on `health < 60`
- `#cortex spawn raider 3` — a squad of three with the shared scratchpad enabled
- Drop a vision LoRA in and let them shoot at what they *see*, not what the server tells them is there

Happy modding.
