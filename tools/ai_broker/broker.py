"""Queue-of-One Local AI VRAM Job Broker (12 GB VRAM laptop GPU safe).

Features:
- Strictly single active worker guarded by `logs/vram_broker.lock` (stale-PID recovery).
- Detects `UnrealEditor.exe` running before dispatching `vram_heavy=True` jobs, holding them
  in `queued_waiting_for_ue_close` instead of risking an OOM crash.
- Auto-resumes waiting jobs when `get_status()` / `resume()` sees Unreal closed.
- Daemon worker thread + explicit `shutdown()` wired into FastAPI lifespan so pytest never hangs.
"""

from __future__ import annotations

import collections
import dataclasses
import datetime
import json
import os
import shutil
import subprocess
import threading
import uuid
from pathlib import Path
from typing import Any, Callable

from tools.ai_broker.adapters import RunnerAdapter, build_default_adapters

VALID_JOB_KINDS = {"story_json", "mesh_3d", "texture", "voice_tts", "music", "sfx"}


def _utc_now() -> str:
    return datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def _pid_alive(pid: int) -> bool:
    if pid <= 0:
        return False
    try:
        os.kill(pid, 0)
        return True
    except PermissionError:
        return True
    except OSError:
        return False


def default_is_unreal_running() -> bool:
    """Safe shell=False check for a live UnrealEditor process."""
    if os.name == "nt":
        try:
            proc = subprocess.run(
                ["tasklist", "/FI", "IMAGENAME eq UnrealEditor.exe", "/NH"],
                capture_output=True,
                text=True,
                timeout=3,
                shell=False,
            )
            return "unrealeditor.exe" in (proc.stdout or "").lower()
        except (OSError, subprocess.SubprocessError):
            return False
    pgrep = shutil.which("pgrep")
    if not pgrep:
        return False
    try:
        proc = subprocess.run(
            [pgrep, "-f", "UnrealEditor"],
            capture_output=True,
            text=True,
            timeout=3,
            shell=False,
        )
        return proc.returncode == 0
    except (OSError, subprocess.SubprocessError):
        return False


@dataclasses.dataclass
class BrokerConfig:
    logs_dir: Path
    inbox_dir: Path
    default_adapter: str = "mock"
    vram_budget_gb: int = 12


@dataclasses.dataclass
class JobRecord:
    job_id: str
    kind: str
    adapter: str
    prompt: str
    vram_heavy: bool
    status: str  # queued | queued_waiting_for_ue_close | running | completed | failed | canceled
    created_utc: str
    updated_utc: str
    params: dict[str, Any] = dataclasses.field(default_factory=dict)
    warnings: list[str] = dataclasses.field(default_factory=list)
    output_file: str | None = None
    summary: str = ""
    error: str | None = None

    def to_dict(self) -> dict[str, Any]:
        return dataclasses.asdict(self)


class VramJobBroker:
    def __init__(
        self,
        config: BrokerConfig,
        adapters: dict[str, RunnerAdapter] | None = None,
        is_unreal_running_fn: Callable[[], bool] | None = None,
    ) -> None:
        self.config = config
        self.adapters = adapters if adapters is not None else build_default_adapters()
        self._is_unreal_running = is_unreal_running_fn or default_is_unreal_running
        self._lock_path = self.config.logs_dir / "vram_broker.lock"
        self._jobs_path = self.config.logs_dir / "vram_broker_jobs.json"

        self._mu = threading.Lock()
        self._cond = threading.Condition(self._mu)
        self._queue: collections.deque[str] = collections.deque()
        self._jobs: dict[str, JobRecord] = {}
        self._cancel_events: dict[str, threading.Event] = {}
        self._active_job_id: str | None = None
        self._max_concurrent_observed = 0
        self._current_concurrent = 0
        self._stopping = False
        self._worker: threading.Thread | None = None

    def _ensure_worker_started_locked(self) -> None:
        if self._worker is None or not self._worker.is_alive():
            self._worker = threading.Thread(target=self._worker_loop, name="HalloramaVramBroker", daemon=True)
            self._worker.start()

    def _acquire_lockfile(self, job_id: str) -> bool:
        self.config.logs_dir.mkdir(parents=True, exist_ok=True)
        payload = json.dumps({"pid": os.getpid(), "job_id": job_id, "started_utc": _utc_now()})
        for _ in range(2):
            try:
                fd = os.open(str(self._lock_path), os.O_CREAT | os.O_EXCL | os.O_WRONLY)
                try:
                    os.write(fd, payload.encode("utf-8"))
                finally:
                    os.close(fd)
                return True
            except FileExistsError:
                # Stale-PID recovery
                try:
                    existing = json.loads(self._lock_path.read_text(encoding="utf-8"))
                    old_pid = int(existing.get("pid", -1))
                except (OSError, ValueError, json.JSONDecodeError):
                    old_pid = -1
                if old_pid != os.getpid() and not _pid_alive(old_pid):
                    try:
                        self._lock_path.unlink(missing_ok=True)
                        continue
                    except OSError:
                        return False
                return False
        return False

    def _release_lockfile(self) -> None:
        try:
            self._lock_path.unlink(missing_ok=True)
        except OSError:
            pass

    def _persist_jobs_locked(self) -> None:
        try:
            self.config.logs_dir.mkdir(parents=True, exist_ok=True)
            tmp = self._jobs_path.with_suffix(".json.tmp")
            data = [j.to_dict() for j in list(self._jobs.values())[-50:]]
            tmp.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")
            os.replace(tmp, self._jobs_path)
        except OSError:
            pass

    def is_unreal_running(self) -> bool:
        return bool(self._is_unreal_running())

    def submit_job(
        self,
        kind: str,
        prompt: str,
        adapter: str | None = None,
        vram_heavy: bool = True,
        params: dict[str, Any] | None = None,
    ) -> JobRecord:
        if kind not in VALID_JOB_KINDS:
            raise ValueError(f"Unsupported AI job kind '{kind}' (allowed: {sorted(VALID_JOB_KINDS)})")
        chosen_adapter = adapter or self.config.default_adapter
        if chosen_adapter not in self.adapters:
            raise ValueError(f"Unknown adapter '{chosen_adapter}' (available: {sorted(self.adapters)})")
        runner = self.adapters[chosen_adapter]
        if kind not in runner.supported_kinds:
            raise ValueError(f"Adapter '{chosen_adapter}' does not support kind '{kind}'")

        ue_running = bool(self._is_unreal_running())
        warnings: list[str] = []
        status = "queued"
        if vram_heavy and ue_running:
            status = "queued_waiting_for_ue_close"
            warnings.append(
                f"UnrealEditor.exe detected running; holding heavy GPU job to protect {self.config.vram_budget_gb} GB VRAM."
            )

        now = _utc_now()
        job_id = f"job_{uuid.uuid4().hex[:10]}"
        rec = JobRecord(
            job_id=job_id,
            kind=kind,
            adapter=chosen_adapter,
            prompt=prompt,
            vram_heavy=bool(vram_heavy),
            status=status,
            created_utc=now,
            updated_utc=now,
            params=dict(params or {}),
            warnings=warnings,
        )
        with self._cond:
            self._jobs[job_id] = rec
            self._cancel_events[job_id] = threading.Event()
            self._queue.append(job_id)
            self._ensure_worker_started_locked()
            self._persist_jobs_locked()
            self._cond.notify_all()
        return rec

    def _wake_waiting_jobs_locked(self, ue_running: bool) -> int:
        resumed = 0
        if ue_running:
            return 0
        for job_id in self._queue:
            job = self._jobs.get(job_id)
            if job and job.status == "queued_waiting_for_ue_close":
                job.status = "queued"
                job.updated_utc = _utc_now()
                resumed += 1
        if resumed > 0:
            self._ensure_worker_started_locked()
            self._persist_jobs_locked()
            self._cond.notify_all()
        return resumed

    def resume(self) -> dict[str, Any]:
        ue_running = bool(self._is_unreal_running())
        with self._cond:
            resumed = self._wake_waiting_jobs_locked(ue_running)
        return {"ok": True, "unreal_running": ue_running, "resumed_count": resumed}

    def get_status(self) -> dict[str, Any]:
        ue_running = bool(self._is_unreal_running())
        with self._cond:
            # Lightweight auto-resume check on status poll
            self._wake_waiting_jobs_locked(ue_running)
            waiting_ue = sum(1 for j in self._jobs.values() if j.status == "queued_waiting_for_ue_close")
            queued = sum(1 for j in self._jobs.values() if j.status == "queued")
            return {
                "active_job_id": self._active_job_id,
                "queue_depth": queued + waiting_ue,
                "queued_count": queued,
                "waiting_for_ue_close_count": waiting_ue,
                "lock_held": self._lock_path.exists(),
                "unreal_running": ue_running,
                "vram_guard_active": ue_running,
                "vram_budget_gb": self.config.vram_budget_gb,
                "adapter": self.config.default_adapter,
                "available_adapters": sorted(self.adapters.keys()),
                "max_concurrent_observed": self._max_concurrent_observed,
            }

    def list_jobs(self) -> list[dict[str, Any]]:
        with self._mu:
            return [j.to_dict() for j in reversed(list(self._jobs.values()))]

    def get_job(self, job_id: str) -> dict[str, Any] | None:
        with self._mu:
            rec = self._jobs.get(job_id)
            return rec.to_dict() if rec else None

    def cancel_job(self, job_id: str) -> tuple[bool, dict[str, Any] | None]:
        with self._cond:
            rec = self._jobs.get(job_id)
            if not rec:
                return False, None
            ev = self._cancel_events.get(job_id)
            if ev:
                ev.set()
            if rec.status in ("queued", "queued_waiting_for_ue_close"):
                rec.status = "canceled"
                rec.summary = "Canceled while queued"
                rec.updated_utc = _utc_now()
                try:
                    self._queue.remove(job_id)
                except ValueError:
                    pass
                self._persist_jobs_locked()
            self._cond.notify_all()
            return True, rec.to_dict()

    def _pick_next_runnable_locked(self, ue_running: bool) -> JobRecord | None:
        for job_id in list(self._queue):
            job = self._jobs.get(job_id)
            if not job or job.status == "canceled":
                self._queue.remove(job_id)
                continue
            if job.vram_heavy and ue_running:
                if job.status != "queued_waiting_for_ue_close":
                    job.status = "queued_waiting_for_ue_close"
                    job.updated_utc = _utc_now()
                continue
            self._queue.remove(job_id)
            return job
        return None

    def _worker_loop(self) -> None:
        while True:
            with self._cond:
                if self._stopping:
                    return
                if not self._queue:
                    self._cond.wait(timeout=0.5)
                    continue
                ue_running = bool(self._is_unreal_running())
                if not ue_running:
                    self._wake_waiting_jobs_locked(False)
                job = self._pick_next_runnable_locked(ue_running)
                if job is None:
                    self._cond.wait(timeout=0.15)
                    continue
                if not self._acquire_lockfile(job.job_id):
                    self._queue.appendleft(job.job_id)
                    self._cond.wait(timeout=0.05)
                    continue
                self._active_job_id = job.job_id
                self._current_concurrent += 1
                self._max_concurrent_observed = max(self._max_concurrent_observed, self._current_concurrent)
                job.status = "running"
                job.updated_utc = _utc_now()
                self._persist_jobs_locked()
                cancel_ev = self._cancel_events[job.job_id]
                runner = self.adapters[job.adapter]

            try:
                result = runner.run(
                    job.job_id,
                    job.kind,
                    job.prompt,
                    job.params,
                    self.config.inbox_dir,
                    cancel_ev,
                )
                with self._cond:
                    job.status = result.get("status", "completed")
                    job.output_file = result.get("output_file")
                    job.summary = result.get("summary", "")
                    job.updated_utc = _utc_now()
            except Exception as exc:
                with self._cond:
                    job.status = "failed"
                    job.error = str(exc)
                    job.updated_utc = _utc_now()
            finally:
                with self._cond:
                    self._current_concurrent = max(0, self._current_concurrent - 1)
                    self._active_job_id = None
                    self._release_lockfile()
                    self._persist_jobs_locked()
                    self._cond.notify_all()

    def shutdown(self, timeout: float = 2.0) -> None:
        with self._cond:
            self._stopping = True
            for ev in self._cancel_events.values():
                ev.set()
            self._cond.notify_all()
        if self._worker is not None and self._worker.is_alive():
            self._worker.join(timeout=timeout)
        self._release_lockfile()
