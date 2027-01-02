"""FastAPI router exposing Queue-of-One Local AI VRAM Job Broker endpoints."""

from __future__ import annotations

from typing import Any

from fastapi import APIRouter, HTTPException
from pydantic import BaseModel, Field

from tools.director_ui.storage import StudioContext


class SubmitAIJobRequest(BaseModel):
    kind: str
    prompt: str = Field(min_length=1)
    adapter: str | None = None
    vram_heavy: bool = True
    params: dict[str, Any] = Field(default_factory=dict)


def build_ai_broker_router(ctx: StudioContext) -> APIRouter:
    router = APIRouter(prefix="/api/ai", tags=["ai_broker"])

    @router.get("/status")
    def ai_status() -> dict[str, Any]:
        return ctx.broker.get_status()

    @router.get("/jobs")
    def list_ai_jobs() -> dict[str, Any]:
        return {"jobs": ctx.broker.list_jobs()}

    @router.post("/jobs", status_code=202)
    def submit_ai_job(req: SubmitAIJobRequest) -> dict[str, Any]:
        try:
            rec = ctx.broker.submit_job(
                kind=req.kind,
                prompt=req.prompt,
                adapter=req.adapter,
                vram_heavy=req.vram_heavy,
                params=req.params,
            )
            return {"ok": True, "job": rec.to_dict()}
        except ValueError as exc:
            raise HTTPException(status_code=422, detail=str(exc)) from exc

    @router.get("/jobs/{job_id}")
    def get_ai_job(job_id: str) -> dict[str, Any]:
        rec = ctx.broker.get_job(job_id)
        if not rec:
            raise HTTPException(status_code=404, detail=f"Unknown job_id: {job_id}")
        return rec

    @router.post("/jobs/{job_id}/cancel")
    def cancel_ai_job(job_id: str) -> dict[str, Any]:
        found, rec = ctx.broker.cancel_job(job_id)
        if not found:
            raise HTTPException(status_code=404, detail=f"Unknown job_id: {job_id}")
        return {"ok": True, "job": rec}

    @router.post("/resume")
    def resume_ai_jobs() -> dict[str, Any]:
        return ctx.broker.resume()

    return router
