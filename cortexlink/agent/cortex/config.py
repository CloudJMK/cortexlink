"""Runtime configuration.

Reads the same ``C:\\CortexLink\\cortexlink.json`` the Enforce Script side
loads — single source of truth, easy to ``#cortex reload`` from in-game chat.
"""
from __future__ import annotations

import json
import os
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

DEFAULT_CONFIG_PATH = Path(os.environ.get("CORTEXLINK_CONFIG", r"C:\CortexLink\cortexlink.json"))
DEFAULT_MEMORY_DIR  = Path(os.environ.get("CORTEXLINK_MEMORY", r"C:\CortexLink\memory"))


@dataclass
class Settings:
    # Filesystem IPC — MUST match $profile:CortexLink on the mod side.
    # If -profiles=C:\DayZServer\profiles is set on the server command line
    # (see scripts\start-server.bat) this resolves correctly out of the box.
    ipc_root: Path = Path(r"C:\DayZServer\profiles\CortexLink")
    poll_interval_s: float = 0.15

    log_level: str = "info"

    ollama_url: str = "http://127.0.0.1:11434"
    ollama_model: str = "qwen2.5:7b-instruct-q5_K_M"
    ollama_keep_alive: str = "30m"
    llm_timeout_s: float = 5.0
    max_output_tokens: int = 256
    temperature: float = 0.4

    tick_interval_sec: float = 1.0
    coop_mode: bool = False

    memory_dir: Path = DEFAULT_MEMORY_DIR
    chroma_collection: str = "cortexlink_events"

    raw: dict[str, Any] = field(default_factory=dict)

    @classmethod
    def load(cls, path: Path = DEFAULT_CONFIG_PATH) -> "Settings":
        s = cls()
        if path.exists():
            data = json.loads(path.read_text(encoding="utf-8"))
            s.raw = data
            if "ipc_root" in data:
                s.ipc_root = Path(data["ipc_root"])
            s.poll_interval_s    = float(data.get("poll_interval_s", s.poll_interval_s))
            s.ollama_url         = data.get("ollama_url",         s.ollama_url)
            s.ollama_model       = data.get("ollama_model",       s.ollama_model)
            s.ollama_keep_alive  = data.get("ollama_keep_alive",  s.ollama_keep_alive)
            s.llm_timeout_s      = float(data.get("llm_timeout_s", s.llm_timeout_s))
            s.max_output_tokens  = int(data.get("max_output_tokens", s.max_output_tokens))
            s.temperature        = float(data.get("temperature", s.temperature))
            s.tick_interval_sec  = float(data.get("tick_interval_sec", s.tick_interval_sec))
            s.coop_mode          = bool(data.get("coop_mode", s.coop_mode))
        s.memory_dir.mkdir(parents=True, exist_ok=True)
        s.ipc_root.mkdir(parents=True, exist_ok=True)
        return s


settings = Settings.load()
