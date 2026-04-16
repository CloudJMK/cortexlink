"""Entry point — `python run.py` from the `agent/` folder.

Kept intentionally tiny so launch scripts don't need to know anything about
internals. The daemon polls the IPC directory defined in
``cortex/config.py``/``cortexlink.json`` — no network sockets are opened.
"""
from __future__ import annotations

from cortex.daemon import main

if __name__ == "__main__":
    main()
