"""Pluggable local-only runner adapters for the Queue-of-One VRAM Job Broker.

All generated outputs land strictly inside gitignored `inbox/`.
Zero external cloud calls; `mock` adapter is deterministic for offline CI/testing.
"""

from __future__ import annotations

import json
import re
import threading
import time
import urllib.error
import urllib.request
from pathlib import Path
from typing import Any, Protocol

SAFE_SLUG_RE = re.compile(r"[^a-z0-9_]+")


class RunnerAdapter(Protocol):
    name: str
    supported_kinds: frozenset[str]

    def check_available(self) -> bool:
        ...

    def run(
        self,
        job_id: str,
        kind: str,
        prompt: str,
        params: dict[str, Any],
        inbox_dir: Path,
        cancel_event: threading.Event,
    ) -> dict[str, Any]:
        ...


def _slug(text: str) -> str:
    return SAFE_SLUG_RE.sub("_", text.lower()).strip("_")[:40] or "job"


class MockAdapter:
    """Deterministic offline/CI adapter writing small metadata artifacts into inbox/."""

    name = "mock"
    supported_kinds = frozenset({"story_json", "mesh_3d", "texture", "voice_tts", "music", "sfx"})

    def check_available(self) -> bool:
        return True

    def run(
        self,
        job_id: str,
        kind: str,
        prompt: str,
        params: dict[str, Any],
        inbox_dir: Path,
        cancel_event: threading.Event,
    ) -> dict[str, Any]:
        delay_sec = float(params.get("mock_delay_sec", 0.0))
        if delay_sec > 0.0:
            deadline = time.monotonic() + min(delay_sec, 2.0)
            while time.monotonic() < deadline:
                if cancel_event.is_set():
                    return {"status": "canceled", "output_file": None, "summary": "Canceled during mock execution"}
                time.sleep(0.01)

        if cancel_event.is_set():
            return {"status": "canceled", "output_file": None, "summary": "Canceled before writing output"}

        inbox_dir.mkdir(parents=True, exist_ok=True)
        ext_map = {
            "story_json": ".json",
            "mesh_3d": ".json",
            "texture": ".json",
            "voice_tts": ".json",
            "music": ".json",
            "sfx": ".json",
        }
        out_name = f"ai_mock_{_slug(kind)}_{_slug(job_id)}{ext_map.get(kind, '.json')}"
        out_path = inbox_dir / out_name
        payload = {
            "adapter": self.name,
            "job_id": job_id,
            "kind": kind,
            "prompt": prompt,
            "note": "Deterministic mock output staged strictly in inbox/.",
        }
        out_path.write_text(json.dumps(payload, indent=2) + "\n", encoding="utf-8")
        return {
            "status": "completed",
            "output_file": f"inbox/{out_name}",
            "summary": f"Mock generated {out_name}",
        }


def _http_probe(url: str, timeout: float = 0.6) -> bool:
    try:
        with urllib.request.urlopen(url, timeout=timeout) as resp:
            return 200 <= resp.status < 500
    except (urllib.error.URLError, TimeoutError, OSError):
        return False


class LlamaServerAdapter:
    """Local loopback llama-server adapter (Qwen3-14B for story/JSON drafts)."""

    name = "llama_server"
    supported_kinds = frozenset({"story_json"})

    def __init__(self, base_url: str = "http://127.0.0.1:8080") -> None:
        self.base_url = base_url.rstrip("/")

    def check_available(self) -> bool:
        return _http_probe(f"{self.base_url}/health")

    def run(
        self,
        job_id: str,
        kind: str,
        prompt: str,
        params: dict[str, Any],
        inbox_dir: Path,
        cancel_event: threading.Event,
    ) -> dict[str, Any]:
        if cancel_event.is_set():
            return {"status": "canceled", "output_file": None, "summary": "Canceled"}
        if not self.check_available():
            raise RuntimeError(f"llama-server unreachable at {self.base_url}")

        body = json.dumps({
            "model": params.get("model", "local-qwen3"),
            "messages": [{"role": "user", "content": prompt}],
            "temperature": float(params.get("temperature", 0.3)),
            "max_tokens": int(params.get("max_tokens", 1024)),
        }).encode("utf-8")
        req = urllib.request.Request(
            f"{self.base_url}/v1/chat/completions",
            data=body,
            headers={"Content-Type": "application/json"},
            method="POST",
        )
        with urllib.request.urlopen(req, timeout=120) as resp:
            data = json.loads(resp.read().decode("utf-8"))
        inbox_dir.mkdir(parents=True, exist_ok=True)
        out_name = f"ai_llama_{_slug(job_id)}.json"
        (inbox_dir / out_name).write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")
        return {"status": "completed", "output_file": f"inbox/{out_name}", "summary": f"Saved {out_name}"}


class ComfyUIAdapter:
    """Local loopback ComfyUI adapter (FLUX / TRELLIS.2 / Hi3DGen / ACE-Step / Stable Audio)."""

    name = "comfyui"
    supported_kinds = frozenset({"mesh_3d", "texture", "music", "sfx"})

    def __init__(self, base_url: str = "http://127.0.0.1:8188") -> None:
        self.base_url = base_url.rstrip("/")

    def check_available(self) -> bool:
        return _http_probe(f"{self.base_url}/system_stats")

    def run(
        self,
        job_id: str,
        kind: str,
        prompt: str,
        params: dict[str, Any],
        inbox_dir: Path,
        cancel_event: threading.Event,
    ) -> dict[str, Any]:
        if cancel_event.is_set():
            return {"status": "canceled", "output_file": None, "summary": "Canceled"}
        if not self.check_available():
            raise RuntimeError(f"ComfyUI unreachable at {self.base_url}")
        workflow = params.get("workflow")
        if not isinstance(workflow, dict):
            raise RuntimeError("ComfyUI job requires params.workflow dict")

        body = json.dumps({"prompt": workflow, "client_id": f"hallorama_{job_id}"}).encode("utf-8")
        req = urllib.request.Request(
            f"{self.base_url}/prompt",
            data=body,
            headers={"Content-Type": "application/json"},
            method="POST",
        )
        with urllib.request.urlopen(req, timeout=60) as resp:
            data = json.loads(resp.read().decode("utf-8"))
        inbox_dir.mkdir(parents=True, exist_ok=True)
        out_name = f"ai_comfy_{_slug(kind)}_{_slug(job_id)}.json"
        (inbox_dir / out_name).write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")
        return {"status": "completed", "output_file": f"inbox/{out_name}", "summary": f"Queued ComfyUI job {out_name}"}


class Qwen3TTSAdapter:
    """Local loopback Qwen3-TTS adapter staging voice takes strictly in inbox/."""

    name = "qwen3_tts"
    supported_kinds = frozenset({"voice_tts"})

    def __init__(self, base_url: str = "http://127.0.0.1:7860") -> None:
        self.base_url = base_url.rstrip("/")

    def check_available(self) -> bool:
        return _http_probe(f"{self.base_url}/health")

    def run(
        self,
        job_id: str,
        kind: str,
        prompt: str,
        params: dict[str, Any],
        inbox_dir: Path,
        cancel_event: threading.Event,
    ) -> dict[str, Any]:
        if cancel_event.is_set():
            return {"status": "canceled", "output_file": None, "summary": "Canceled"}
        if not self.check_available():
            raise RuntimeError(f"Qwen3-TTS server unreachable at {self.base_url}")
        body = json.dumps({"text": prompt, "speaker": params.get("speaker", "aria")}).encode("utf-8")
        req = urllib.request.Request(
            f"{self.base_url}/synthesize",
            data=body,
            headers={"Content-Type": "application/json"},
            method="POST",
        )
        with urllib.request.urlopen(req, timeout=120) as resp:
            audio_bytes = resp.read()
        inbox_dir.mkdir(parents=True, exist_ok=True)
        out_name = f"ai_tts_{_slug(job_id)}.wav"
        (inbox_dir / out_name).write_bytes(audio_bytes)
        return {"status": "completed", "output_file": f"inbox/{out_name}", "summary": f"Synthesized {out_name}"}


def build_default_adapters() -> dict[str, RunnerAdapter]:
    return {
        "mock": MockAdapter(),
        "llama_server": LlamaServerAdapter(),
        "comfyui": ComfyUIAdapter(),
        "qwen3_tts": Qwen3TTSAdapter(),
    }
