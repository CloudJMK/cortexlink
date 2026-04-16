"""CortexLink agent package.

Small, intentional surface:

    from cortex.agent import Agent
    from cortex.schemas import Observation, Plan
    from cortex.daemon import Daemon, main

Everything else is implementation detail.
"""

__all__ = ["Agent", "Observation", "Plan", "Daemon", "main"]

from cortex.agent import Agent  # noqa: E402
from cortex.schemas import Observation, Plan  # noqa: E402
from cortex.daemon import Daemon, main  # noqa: E402
