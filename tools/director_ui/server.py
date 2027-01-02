"""Unified Hallorama Studio v3 localhost FastAPI server.

Strictly bound to 127.0.0.1 with strict root path containment, shell=False subprocess calls,
staging-copy schema/cross-file validation before every atomic .tmp -> os.replace write, and
a Queue-of-One Local AI VRAM Job Broker cleanly shut down via FastAPI lifespan.
"""

from __future__ import annotations

import json
import os
import subprocess
from contextlib import asynccontextmanager
from pathlib import Path
from typing import Any, Callable

from fastapi import Body, FastAPI, HTTPException
from fastapi.responses import FileResponse, HTMLResponse
from fastapi.staticfiles import StaticFiles
from pydantic import BaseModel, Field

from tools.ai_broker.broker import BrokerConfig, VramJobBroker
from tools.director_ui.cartridges import (
    DEMO_CARTRIDGE_ID,
    get_active_cartridge_id,
    resolve_cartridge_data_dir,
)
from tools.director_ui.routers.ai_broker_routes import build_ai_broker_router
from tools.director_ui.routers.cartridges_routes import build_cartridges_router
from tools.director_ui.routers.studio_workflows import build_studio_workflows_router
from tools.director_ui.routers.v2_crud import build_v2_crud_router
from tools.director_ui.storage import (
    StudioContext,
    load_json_map,
    safe_resolve_under,
    stage_validate_and_write,
)
from tools.ingest.config import (
    DATA_DIR,
    INBOX_DIR,
    REPO_ROOT,
)
from tools.ingest.pipeline import ingest_single_inbox_drop
from tools.scaffold.builders import ScaffoldError, dispatch_scaffold
from tools.validators.chaos_bot import run_chaos_bot
from tools.validators.validate import validate_data_dir

STATIC_DIR = Path(__file__).resolve().parent / "static"
UE_CMD_DEFAULT = Path(r"C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe")
UPROJECT_PATH = REPO_ROOT / "game" / "HalloramaProto.uproject"
SYNC_SCRIPT_PATH = REPO_ROOT / "tools" / "ue_scripts" / "sync_entities.py"
SYNC_REPORT_PATH = REPO_ROOT / "game" / "Saved" / "Logs" / "entity_sync_report.json"

ALLOWED_INBOX_EXTS = {".glb", ".gltf", ".fbx", ".png", ".wav", ".webm", ".ogg", ".mp3", ".flac"}
ALLOWED_ENTITY_TOP_FIELDS = {
    "display_name", "tags", "notes", "entity_kind", "stats",
    "animation_refs", "behavior_id", "destruction_rule_ids", "gameplay_tags", "asset_refs",
}
ALLOWED_STATE_FIELDS = {"visible", "collision", "material_params", "vfx_cue", "notes"}


class EntityUpdateRequest(BaseModel):
    display_name: str | None = None
    tags: list[str] | None = None
    notes: str | None = None
    entity_kind: str | None = None
    stats: dict[str, Any] | None = None
    animation_refs: list[str] | None = None
    behavior_id: str | None = None
    destruction_rule_ids: list[str] | None = None
    gameplay_tags: list[str] | None = None
    asset_refs: list[str] | None = None
    states: dict[str, dict[str, Any]] | None = None
    master_material: str | None = None
    world_var: str | None = None
    mesh: str | None = None


class IngestRequest(BaseModel):
    filename: str
    target_max_dim: float = Field(default=2.4, gt=0.1, le=50.0)
    tri_budget: int = Field(default=600, ge=16, le=10000)
    texture_size: int = Field(default=256)
    audio_role: str = Field(default="voice")


class SyncUERequest(BaseModel):
    entity_id: str | None = None


class ChaosValidateRequest(BaseModel):
    runs: int = Field(default=200, ge=1, le=2000)
    seed: int = Field(default=42)
    mode: str = Field(default="dev")


def _entity_with_urls(ctx: StudioContext, doc: dict[str, Any]) -> dict[str, Any]:
    out = dict(doc)
    states_out: dict[str, Any] = {}
    for slot_name, slot in (doc.get("states") or {}).items():
        slot_copy = dict(slot)
        mesh_rel = str(slot.get("mesh", ""))
        if mesh_rel.startswith("assets/"):
            slot_copy["mesh_url"] = "/" + mesh_rel
            slot_copy["mesh_exists"] = (ctx.repo_root / mesh_rel).exists()
        tex_rel = str(slot.get("texture", ""))
        if tex_rel.startswith("assets/"):
            slot_copy["texture_url"] = "/" + tex_rel
            slot_copy["texture_exists"] = (ctx.repo_root / tex_rel).exists()
        states_out[slot_name] = slot_copy
    out["states"] = states_out
    return out


def create_app(
    data_dir: Path | None = None,
    inbox_dir: Path | None = None,
    logs_dir: Path | None = None,
    assets_dir: Path | None = None,
    cartridges_root: Path | None = None,
    active_cartridge: str | None = None,
    ai_adapter: str | None = None,
    is_unreal_running_fn: Callable[[], bool] | None = None,
) -> FastAPI:
    resolved_cartridges = Path(cartridges_root) if cartridges_root is not None else (REPO_ROOT / "games")
    persist_active = cartridges_root is not None or data_dir is None
    if data_dir is not None:
        resolved_cartridge_id = active_cartridge or DEMO_CARTRIDGE_ID
        resolved_data = Path(data_dir)
    else:
        resolved_cartridge_id = active_cartridge or get_active_cartridge_id(resolved_cartridges)
        resolved_data = resolve_cartridge_data_dir(REPO_ROOT, resolved_cartridges, resolved_cartridge_id)
        if not resolved_data.exists():
            resolved_cartridge_id = DEMO_CARTRIDGE_ID
            resolved_data = DATA_DIR
    resolved_inbox = Path(inbox_dir) if inbox_dir is not None else INBOX_DIR
    resolved_logs = Path(logs_dir) if logs_dir is not None else (REPO_ROOT / "logs")
    resolved_assets = Path(assets_dir) if assets_dir is not None else (REPO_ROOT / "assets")
    default_adapter = ai_adapter or os.environ.get("HALLORAMA_AI_ADAPTER", "mock")

    broker = VramJobBroker(
        BrokerConfig(
            logs_dir=resolved_logs,
            inbox_dir=resolved_inbox,
            default_adapter=default_adapter,
            vram_budget_gb=12,
        ),
        is_unreal_running_fn=is_unreal_running_fn,
    )
    ctx = StudioContext(
        repo_root=REPO_ROOT,
        data_dir=resolved_data,
        inbox_dir=resolved_inbox,
        assets_dir=resolved_assets,
        logs_dir=resolved_logs,
        broker=broker,
        cartridge_id=resolved_cartridge_id,
        cartridges_root=resolved_cartridges,
        persist_active_cartridge=persist_active,
    )

    @asynccontextmanager
    async def lifespan(_app: FastAPI):
        try:
            yield
        finally:
            ctx.broker.shutdown(timeout=2.0)

    app = FastAPI(title="Hallorama Studio v3", version="3.0.0", lifespan=lifespan)
    app.state.studio_ctx = ctx

    if STATIC_DIR.exists():
        app.mount("/static", StaticFiles(directory=str(STATIC_DIR)), name="static")

    @app.get("/", response_class=HTMLResponse)
    def index() -> HTMLResponse:
        index_path = STATIC_DIR / "index.html"
        if not index_path.exists():
            return HTMLResponse("<h1>Hallorama Studio v3</h1>")
        return HTMLResponse(index_path.read_text(encoding="utf-8"))

    # --- Entities (v1 + optional v2 fields) ---
    @app.get("/api/entities")
    def list_entities() -> dict[str, Any]:
        mapping = load_json_map(ctx.entities_dir, "entity_id")
        errors, counts = validate_data_dir(ctx.data_dir)
        items = [_entity_with_urls(ctx, doc) for _, doc in mapping.values()]
        return {"entities": items, "validation_ok": len(errors) == 0, "errors": errors, "counts": counts}

    @app.get("/api/entities/{entity_id}")
    def get_entity(entity_id: str) -> dict[str, Any]:
        mapping = load_json_map(ctx.entities_dir, "entity_id")
        if entity_id not in mapping:
            raise HTTPException(status_code=404, detail=f"Unknown entity_id: {entity_id}")
        return _entity_with_urls(ctx, mapping[entity_id][1])

    @app.put("/api/entities/{entity_id}")
    def update_entity(entity_id: str, payload: EntityUpdateRequest) -> dict[str, Any]:
        mapping = load_json_map(ctx.entities_dir, "entity_id")
        if entity_id not in mapping:
            raise HTTPException(status_code=404, detail=f"Unknown entity_id: {entity_id}")

        json_path, doc = mapping[entity_id]
        updated = json.loads(json.dumps(doc))

        if payload.master_material is not None and payload.master_material != "/Game/Materials/M_Hallorama_Shared":
            raise HTTPException(status_code=422, detail="master_material must remain '/Game/Materials/M_Hallorama_Shared'")
        if payload.mesh is not None and "inbox" in payload.mesh.lower():
            raise HTTPException(status_code=422, detail="inbox/ references are forbidden")
        if payload.world_var is not None and payload.world_var != doc.get("world_var"):
            raise HTTPException(status_code=422, detail="world_var cannot be rebound through Entity Shelf metadata edit")

        for field_name in ALLOWED_ENTITY_TOP_FIELDS:
            val = getattr(payload, field_name)
            if val is not None:
                updated[field_name] = val

        if payload.states is not None:
            for slot_name, patch in payload.states.items():
                if slot_name not in updated.get("states", {}):
                    raise HTTPException(status_code=422, detail=f"Unknown state slot: {slot_name}")
                for k, v in patch.items():
                    if k not in ALLOWED_STATE_FIELDS:
                        raise HTTPException(
                            status_code=422,
                            detail=f"Field '{k}' is not editable via Entity Shelf (allowed: {sorted(ALLOWED_STATE_FIELDS)})",
                        )
                    updated["states"][slot_name][k] = v

        stage_validate_and_write(ctx, json_path, updated)
        return {"ok": True, "entity": _entity_with_urls(ctx, updated)}

    # --- Districts (read-only) ---
    @app.get("/api/districts")
    def list_districts() -> dict[str, Any]:
        mapping = load_json_map(ctx.districts_dir, "district_id")
        return {"districts": [doc for _, doc in mapping.values()]}

    # --- Missions ---
    @app.get("/api/missions")
    def list_missions() -> dict[str, Any]:
        mapping = load_json_map(ctx.missions_dir, "mission_id")
        return {"missions": [doc for _, doc in mapping.values()]}

    @app.get("/api/missions/{mission_id}")
    def get_mission(mission_id: str) -> dict[str, Any]:
        mapping = load_json_map(ctx.missions_dir, "mission_id")
        if mission_id not in mapping:
            raise HTTPException(status_code=404, detail=f"Unknown mission_id: {mission_id}")
        return mapping[mission_id][1]

    @app.put("/api/missions/{mission_id}")
    def update_mission(mission_id: str, payload: dict[str, Any] = Body(...)) -> dict[str, Any]:
        mapping = load_json_map(ctx.missions_dir, "mission_id")
        if mission_id not in mapping:
            raise HTTPException(status_code=404, detail=f"Unknown mission_id: {mission_id}")
        if payload.get("mission_id") != mission_id:
            raise HTTPException(
                status_code=422,
                detail=f"Mismatched mission_id: path='{mission_id}' body='{payload.get('mission_id')}'",
            )
        json_path, _ = mapping[mission_id]
        stage_validate_and_write(ctx, json_path, payload)
        return {"ok": True, "mission": payload}

    # --- Cutscenes ---
    @app.get("/api/cutscenes")
    def list_cutscenes() -> dict[str, Any]:
        mapping = load_json_map(ctx.cutscenes_dir, "cutscene_id")
        return {"cutscenes": [doc for _, doc in mapping.values()]}

    @app.get("/api/cutscenes/{cutscene_id}")
    def get_cutscene(cutscene_id: str) -> dict[str, Any]:
        mapping = load_json_map(ctx.cutscenes_dir, "cutscene_id")
        if cutscene_id not in mapping:
            raise HTTPException(status_code=404, detail=f"Unknown cutscene_id: {cutscene_id}")
        return mapping[cutscene_id][1]

    @app.put("/api/cutscenes/{cutscene_id}")
    def update_cutscene(cutscene_id: str, payload: dict[str, Any] = Body(...)) -> dict[str, Any]:
        mapping = load_json_map(ctx.cutscenes_dir, "cutscene_id")
        if cutscene_id not in mapping:
            raise HTTPException(status_code=404, detail=f"Unknown cutscene_id: {cutscene_id}")
        if payload.get("cutscene_id") != cutscene_id:
            raise HTTPException(
                status_code=422,
                detail=f"Mismatched cutscene_id: path='{cutscene_id}' body='{payload.get('cutscene_id')}'",
            )
        json_path, _ = mapping[cutscene_id]
        stage_validate_and_write(ctx, json_path, payload)
        return {"ok": True, "cutscene": payload}

    # --- Validate + Chaos Bot (legacy compat) ---
    @app.post("/api/validate-chaos")
    def validate_and_chaos(req: ChaosValidateRequest | None = None) -> dict[str, Any]:
        runs = req.runs if req else 200
        seed = req.seed if req else 42
        mode = req.mode if (req and req.mode in ("dev", "release")) else "dev"
        val_errors, counts = validate_data_dir(ctx.data_dir)
        chaos_ok, chaos_stats, chaos_errors = run_chaos_bot(ctx.data_dir, runs=runs, seed=seed, mode=mode)
        return {
            "ok": (len(val_errors) == 0 and chaos_ok),
            "validation_ok": len(val_errors) == 0,
            "validation_errors": val_errors,
            "counts": counts,
            "chaos_ok": chaos_ok,
            "chaos_stats": chaos_stats,
            "chaos_errors": chaos_errors,
        }

    # --- Scaffold (strict allowlisted kinds + staging validation) ---
    @app.post("/api/scaffold", status_code=201)
    def scaffold_document(payload: dict[str, Any] = Body(...)) -> dict[str, Any]:
        kind = str(payload.get("kind", ""))
        params = payload.get("params")
        dry_run = bool(payload.get("dry_run", False))
        if not isinstance(params, dict):
            raise HTTPException(status_code=422, detail="params must be an object")
        try:
            return dispatch_scaffold(kind, params, data_dir=ctx.data_dir, dry_run=dry_run)
        except ScaffoldError as exc:
            raise HTTPException(status_code=422, detail=str(exc)) from exc

    # --- Staging / Ingest / UE Sync ---
    @app.get("/api/inbox")
    def list_inbox() -> dict[str, Any]:
        if not ctx.inbox_dir.exists():
            return {"files": []}
        files: list[dict[str, Any]] = []
        for entry in sorted(ctx.inbox_dir.iterdir()):
            if entry.is_file() and entry.suffix.lower() in ALLOWED_INBOX_EXTS:
                stat = entry.stat()
                ext = entry.suffix.lower()
                kind = "audio" if ext in {".wav", ".webm", ".ogg", ".mp3", ".flac"} else ("texture" if ext == ".png" else "mesh")
                files.append({
                    "name": entry.name,
                    "ext": ext,
                    "kind": kind,
                    "bytes": stat.st_size,
                    "mtime": int(stat.st_mtime),
                })
        return {"files": files}

    @app.post("/api/ingest")
    def trigger_ingest(req: IngestRequest) -> dict[str, Any]:
        if req.texture_size not in (128, 256):
            raise HTTPException(status_code=422, detail="texture_size must be 128 or 256")
        if Path(req.filename).name != req.filename:
            raise HTTPException(status_code=400, detail="filename must be a bare filename inside inbox/")
        safe_resolve_under(ctx.inbox_dir, req.filename)
        try:
            ext = Path(req.filename).suffix.lower()
            if ext in {".wav", ".ogg", ".mp3", ".webm", ".flac"}:
                from tools.ingest.audio_ingest import ingest_audio_drop
                result = ingest_audio_drop(
                    req.filename,
                    role=req.audio_role,
                    inbox_dir=ctx.inbox_dir,
                    assets_audio_dir=ctx.assets_dir / "audio",
                    manifest_path=ctx.assets_manifest_path,
                )
            else:
                result = ingest_single_inbox_drop(
                    req.filename,
                    target_max_dim=req.target_max_dim,
                    tri_budget=req.tri_budget,
                    texture_size=req.texture_size,
                    audio_role=req.audio_role,
                )
            return {"ok": True, "result": result}
        except FileNotFoundError as exc:
            raise HTTPException(status_code=404, detail=str(exc)) from exc
        except ValueError as exc:
            raise HTTPException(status_code=422, detail=str(exc)) from exc
        except subprocess.CalledProcessError as exc:
            raise HTTPException(status_code=500, detail=f"Blender ingest failed: {exc.stderr}") from exc

    @app.post("/api/sync-ue")
    def trigger_ue_sync(req: SyncUERequest | None = None) -> dict[str, Any]:
        ue_exe = Path(os.environ.get("UE_CMD_EXE", str(UE_CMD_DEFAULT)))
        if not ue_exe.exists() or not UPROJECT_PATH.exists():
            raise HTTPException(status_code=503, detail="UnrealEditor-Cmd.exe or HalloramaProto.uproject unavailable")

        script_arg = str(SYNC_SCRIPT_PATH)
        if req and req.entity_id:
            mapping = load_json_map(ctx.entities_dir, "entity_id")
            if req.entity_id not in mapping:
                raise HTTPException(status_code=404, detail=f"Unknown entity_id: {req.entity_id}")
            script_arg = f"{SYNC_SCRIPT_PATH} --entity {req.entity_id}"

        proc = subprocess.run(
            [
                str(ue_exe),
                str(UPROJECT_PATH),
                "-run=pythonscript",
                f"-script={script_arg}",
                "-DisablePlugins=ModelContextProtocol",
                "-NullRHI",
                "-unattended",
                "-nop4",
                "-nosplash",
            ],
            capture_output=True,
            text=True,
            shell=False,
        )
        report = None
        if SYNC_REPORT_PATH.exists():
            report = json.loads(SYNC_REPORT_PATH.read_text(encoding="utf-8"))
        if proc.returncode != 0:
            raise HTTPException(
                status_code=500,
                detail={"message": "UE sync failed", "returncode": proc.returncode, "report": report},
            )
        return {"ok": True, "report": report}

    @app.get("/assets/{subpath:path}")
    def serve_asset(subpath: str) -> FileResponse:
        target = safe_resolve_under(ctx.assets_dir, subpath)
        if not target.exists() or not target.is_file():
            raise HTTPException(status_code=404, detail="Asset not found")
        allowed_roots = (
            (ctx.assets_dir / "meshes").resolve(),
            (ctx.assets_dir / "textures").resolve(),
            (ctx.assets_dir / "audio").resolve(),
        )
        if not any(target.is_relative_to(r) for r in allowed_roots):
            raise HTTPException(status_code=403, detail="Only assets/meshes, textures, and audio are served")
        return FileResponse(str(target))

    # Mount Milestone 2 v2 CRUD, cartridges, composite workflows, and AI VRAM broker routers
    app.include_router(build_cartridges_router(ctx))
    app.include_router(build_v2_crud_router(ctx))
    app.include_router(build_studio_workflows_router(ctx))
    app.include_router(build_ai_broker_router(ctx))
    return app


app = create_app()
