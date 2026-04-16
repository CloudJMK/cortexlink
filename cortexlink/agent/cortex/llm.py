"""Thin async wrapper around Ollama.

We use Ollama's ``format="json"`` mode plus an output-shape hint in the prompt.
Qwen 2.5 7B Instruct honors this reliably; we still validate with Pydantic so a
malformed reply fails fast and falls back to an idle plan rather than
corrupting the server state.
"""
from __future__ import annotations

import json
import logging
from typing import Any

import httpx
from tenacity import AsyncRetrying, retry_if_exception_type, stop_after_attempt, wait_fixed

from cortex.config import settings

log = logging.getLogger("cortex.llm")


class OllamaClient:
    def __init__(self) -> None:
        self._url   = settings.ollama_url.rstrip("/")
        self._model = settings.ollama_model
        self._client = httpx.AsyncClient(timeout=settings.llm_timeout_s)

    async def ping(self) -> bool:
        try:
            r = await self._client.get(f"{self._url}/api/tags")
            r.raise_for_status()
            names = [m["name"] for m in r.json().get("models", [])]
            if self._model not in names:
                log.warning(
                    "model %s not in Ollama registry (have: %s). "
                    "Pull it with `ollama pull %s`.",
                    self._model, names, self._model,
                )
            return True
        except Exception as e:
            log.error("Ollama unreachable at %s: %s", self._url, e)
            return False

    async def warmup(self) -> None:
        # Nudge Ollama to load the model into VRAM so the first real tick
        # doesn't pay the cold-start cost (~2-4 s for 7B Q5).
        try:
            await self._client.post(
                f"{self._url}/api/generate",
                json={"model": self._model, "prompt": "ok", "stream": False,
                      "keep_alive": settings.ollama_keep_alive,
                      "options": {"num_predict": 1}},
            )
        except Exception as e:
            log.warning("warmup failed: %s", e)

    async def chat_json(
        self,
        system: str,
        user: str,
        *,
        schema_hint: str | None = None,
        max_tokens: int | None = None,
    ) -> dict[str, Any]:
        """Return a parsed JSON dict, retrying once on malformed output."""
        body = {
            "model": self._model,
            "format": "json",
            "stream": False,
            "keep_alive": settings.ollama_keep_alive,
            "options": {
                "temperature":  settings.temperature,
                "num_predict":  max_tokens or settings.max_output_tokens,
                "num_ctx":      4096,
            },
            "messages": [
                {"role": "system", "content": system},
                {"role": "user",   "content": user},
            ],
        }

        async for attempt in AsyncRetrying(
            stop=stop_after_attempt(2),
            wait=wait_fixed(0.1),
            retry=retry_if_exception_type((httpx.HTTPError, json.JSONDecodeError)),
            reraise=True,
        ):
            with attempt:
                r = await self._client.post(f"{self._url}/api/chat", json=body)
                r.raise_for_status()
                content = r.json()["message"]["content"]
                return json.loads(content)
        raise RuntimeError("unreachable")

    async def aclose(self) -> None:
        await self._client.aclose()
