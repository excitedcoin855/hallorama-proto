"""Unified Director Studio localhost FastAPI server.

Strictly bound to 127.0.0.1 with strict root path containment, shell=False subprocess calls,
and staging-copy schema/cross-file validation before every atomic .tmp -> os.replace write.
"""

from __future__ import annotations

import json
import os
import shutil
import subprocess
import tempfile
from pathlib import Path
from typing import Any

from fastapi import Body, FastAPI, HTTPException
from fastapi.responses import FileResponse, HTMLResponse
from fastapi.staticfiles import StaticFiles
from pydantic import BaseModel, Field

from tools.ingest.config import (
    ASSETS_MESHES_DIR,
    ASSETS_TEXTURES_DIR,
    DATA_DIR,
    DATA_ENTITIES_DIR,
    INBOX_DIR,
    REPO_ROOT,
)
from tools.ingest.pipeline import ingest_single_inbox_drop
from tools.scaffold.builders import ScaffoldError, dispatch_scaffold
from tools.validators.chaos_bot import run_chaos_bot
from tools.validators.validate import validate_data_dir

DATA_DISTRICTS_DIR = DATA_DIR / "districts"
DATA_MISSIONS_DIR = DATA_DIR / "missions"
DATA_CUTSCENES_DIR = DATA_DIR / "cutscenes"

STATIC_DIR = Path(__file__).resolve().parent / "static"
UE_CMD_DEFAULT = Path(r"C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe")
UPROJECT_PATH = REPO_ROOT / "game" / "HalloramaProto.uproject"
SYNC_SCRIPT_PATH = REPO_ROOT / "tools" / "ue_scripts" / "sync_entities.py"
SYNC_REPORT_PATH = REPO_ROOT / "game" / "Saved" / "Logs" / "entity_sync_report.json"

ALLOWED_INBOX_EXTS = {".glb", ".gltf", ".fbx", ".png"}
ALLOWED_ENTITY_TOP_FIELDS = {"display_name", "tags", "notes"}
ALLOWED_STATE_FIELDS = {"visible", "collision", "material_params", "vfx_cue", "notes"}


def _safe_resolve_under(base: Path, rel: str) -> Path:
    if not rel or "\x00" in rel:
        raise HTTPException(status_code=400, detail="Invalid path")
    candidate = (base / rel).resolve()
    base_resolved = base.resolve()
    try:
        candidate.relative_to(base_resolved)
    except ValueError as exc:
        raise HTTPException(status_code=400, detail="Path escapes allowed directory") from exc
    return candidate


def _load_json_map(subdir: Path, id_field: str) -> dict[str, tuple[Path, dict[str, Any]]]:
    mapping: dict[str, tuple[Path, dict[str, Any]]] = {}
    if not subdir.exists():
        return mapping
    for json_path in sorted(subdir.glob("*.json")):
        doc = json.loads(json_path.read_text(encoding="utf-8"))
        item_id = doc.get(id_field)
        if isinstance(item_id, str):
            mapping[item_id] = (json_path, doc)
    return mapping


def _stage_validate_and_write(target_path: Path, updated_doc: dict[str, Any]) -> None:
    """Validate candidate doc in a temp copy of data/ BEFORE touching real files on disk."""
    raw_check = json.dumps(updated_doc).lower().replace("\\", "/")
    if "inbox/" in raw_check:
        raise HTTPException(status_code=422, detail="inbox/ references are forbidden in data/")

    rel_to_data = target_path.resolve().relative_to(DATA_DIR.resolve())
    with tempfile.TemporaryDirectory() as tmp_root:
        staged_data = Path(tmp_root) / "data"
        shutil.copytree(DATA_DIR, staged_data)
        staged_target = staged_data / rel_to_data
        staged_target.write_text(json.dumps(updated_doc, indent=2) + "\n", encoding="utf-8")

        errors, _ = validate_data_dir(staged_data)
        if errors:
            raise HTTPException(
                status_code=422,
                detail={"message": "Schema/cross-file validation failed", "errors": errors},
            )

    tmp_path = target_path.with_suffix(".json.tmp")
    tmp_path.write_text(json.dumps(updated_doc, indent=2) + "\n", encoding="utf-8")
    os.replace(tmp_path, target_path)


def _entity_with_urls(doc: dict[str, Any]) -> dict[str, Any]:
    out = dict(doc)
    states_out: dict[str, Any] = {}
    for slot_name, slot in (doc.get("states") or {}).items():
        slot_copy = dict(slot)
        mesh_rel = str(slot.get("mesh", ""))
        if mesh_rel.startswith("assets/"):
            slot_copy["mesh_url"] = "/" + mesh_rel
            slot_copy["mesh_exists"] = (REPO_ROOT / mesh_rel).exists()
        tex_rel = str(slot.get("texture", ""))
        if tex_rel.startswith("assets/"):
            slot_copy["texture_url"] = "/" + tex_rel
            slot_copy["texture_exists"] = (REPO_ROOT / tex_rel).exists()
        states_out[slot_name] = slot_copy
    out["states"] = states_out
    return out


class EntityUpdateRequest(BaseModel):
    display_name: str | None = None
    tags: list[str] | None = None
    notes: str | None = None
    states: dict[str, dict[str, Any]] | None = None
    master_material: str | None = None
    world_var: str | None = None
    mesh: str | None = None


class IngestRequest(BaseModel):
    filename: str
    target_max_dim: float = Field(default=2.4, gt=0.1, le=50.0)
    tri_budget: int = Field(default=600, ge=16, le=10000)
    texture_size: int = Field(default=256)


class SyncUERequest(BaseModel):
    entity_id: str | None = None


class ChaosValidateRequest(BaseModel):
    runs: int = Field(default=200, ge=1, le=1000)
    seed: int = Field(default=42)


def create_app() -> FastAPI:
    app = FastAPI(title="Hallorama Director Studio", version="0.4.0")

    if STATIC_DIR.exists():
        app.mount("/static", StaticFiles(directory=str(STATIC_DIR)), name="static")

    @app.get("/", response_class=HTMLResponse)
    def index() -> HTMLResponse:
        index_path = STATIC_DIR / "index.html"
        if not index_path.exists():
            return HTMLResponse("<h1>Hallorama Director Studio</h1>")
        return HTMLResponse(index_path.read_text(encoding="utf-8"))

    # --- Entities ---
    @app.get("/api/entities")
    def list_entities() -> dict[str, Any]:
        mapping = _load_json_map(DATA_ENTITIES_DIR, "entity_id")
        errors, counts = validate_data_dir(DATA_DIR)
        items = [_entity_with_urls(doc) for _, doc in mapping.values()]
        return {"entities": items, "validation_ok": len(errors) == 0, "errors": errors, "counts": counts}

    @app.get("/api/entities/{entity_id}")
    def get_entity(entity_id: str) -> dict[str, Any]:
        mapping = _load_json_map(DATA_ENTITIES_DIR, "entity_id")
        if entity_id not in mapping:
            raise HTTPException(status_code=404, detail=f"Unknown entity_id: {entity_id}")
        return _entity_with_urls(mapping[entity_id][1])

    @app.put("/api/entities/{entity_id}")
    def update_entity(entity_id: str, payload: EntityUpdateRequest) -> dict[str, Any]:
        mapping = _load_json_map(DATA_ENTITIES_DIR, "entity_id")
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

        _stage_validate_and_write(json_path, updated)
        return {"ok": True, "entity": _entity_with_urls(updated)}

    # --- Districts (read-only) ---
    @app.get("/api/districts")
    def list_districts() -> dict[str, Any]:
        mapping = _load_json_map(DATA_DISTRICTS_DIR, "district_id")
        return {"districts": [doc for _, doc in mapping.values()]}

    # --- Missions ---
    @app.get("/api/missions")
    def list_missions() -> dict[str, Any]:
        mapping = _load_json_map(DATA_MISSIONS_DIR, "mission_id")
        return {"missions": [doc for _, doc in mapping.values()]}

    @app.get("/api/missions/{mission_id}")
    def get_mission(mission_id: str) -> dict[str, Any]:
        mapping = _load_json_map(DATA_MISSIONS_DIR, "mission_id")
        if mission_id not in mapping:
            raise HTTPException(status_code=404, detail=f"Unknown mission_id: {mission_id}")
        return mapping[mission_id][1]

    @app.put("/api/missions/{mission_id}")
    def update_mission(mission_id: str, payload: dict[str, Any] = Body(...)) -> dict[str, Any]:
        mapping = _load_json_map(DATA_MISSIONS_DIR, "mission_id")
        if mission_id not in mapping:
            raise HTTPException(status_code=404, detail=f"Unknown mission_id: {mission_id}")
        if payload.get("mission_id") != mission_id:
            raise HTTPException(
                status_code=422,
                detail=f"Mismatched mission_id: path='{mission_id}' body='{payload.get('mission_id')}'",
            )
        json_path, _ = mapping[mission_id]
        _stage_validate_and_write(json_path, payload)
        return {"ok": True, "mission": payload}

    # --- Cutscenes ---
    @app.get("/api/cutscenes")
    def list_cutscenes() -> dict[str, Any]:
        mapping = _load_json_map(DATA_CUTSCENES_DIR, "cutscene_id")
        return {"cutscenes": [doc for _, doc in mapping.values()]}

    @app.get("/api/cutscenes/{cutscene_id}")
    def get_cutscene(cutscene_id: str) -> dict[str, Any]:
        mapping = _load_json_map(DATA_CUTSCENES_DIR, "cutscene_id")
        if cutscene_id not in mapping:
            raise HTTPException(status_code=404, detail=f"Unknown cutscene_id: {cutscene_id}")
        return mapping[cutscene_id][1]

    @app.put("/api/cutscenes/{cutscene_id}")
    def update_cutscene(cutscene_id: str, payload: dict[str, Any] = Body(...)) -> dict[str, Any]:
        mapping = _load_json_map(DATA_CUTSCENES_DIR, "cutscene_id")
        if cutscene_id not in mapping:
            raise HTTPException(status_code=404, detail=f"Unknown cutscene_id: {cutscene_id}")
        if payload.get("cutscene_id") != cutscene_id:
            raise HTTPException(
                status_code=422,
                detail=f"Mismatched cutscene_id: path='{cutscene_id}' body='{payload.get('cutscene_id')}'",
            )
        json_path, _ = mapping[cutscene_id]
        _stage_validate_and_write(json_path, payload)
        return {"ok": True, "cutscene": payload}

    # --- Validate + Chaos Bot ---
    @app.post("/api/validate-chaos")
    def validate_and_chaos(req: ChaosValidateRequest | None = None) -> dict[str, Any]:
        runs = req.runs if req else 200
        seed = req.seed if req else 42
        val_errors, counts = validate_data_dir(DATA_DIR)
        chaos_ok, chaos_stats, chaos_errors = run_chaos_bot(DATA_DIR, runs=runs, seed=seed)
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
            return dispatch_scaffold(kind, params, data_dir=DATA_DIR, dry_run=dry_run)
        except ScaffoldError as exc:
            raise HTTPException(status_code=422, detail=str(exc)) from exc

    # --- Staging / Ingest / UE Sync ---
    @app.get("/api/inbox")
    def list_inbox() -> dict[str, Any]:
        if not INBOX_DIR.exists():
            return {"files": []}
        files: list[dict[str, Any]] = []
        for entry in sorted(INBOX_DIR.iterdir()):
            if entry.is_file() and entry.suffix.lower() in ALLOWED_INBOX_EXTS:
                stat = entry.stat()
                files.append({
                    "name": entry.name,
                    "ext": entry.suffix.lower(),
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
        _safe_resolve_under(INBOX_DIR, req.filename)
        try:
            result = ingest_single_inbox_drop(
                req.filename,
                target_max_dim=req.target_max_dim,
                tri_budget=req.tri_budget,
                texture_size=req.texture_size,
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
            mapping = _load_json_map(DATA_ENTITIES_DIR, "entity_id")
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
        target = _safe_resolve_under(REPO_ROOT / "assets", subpath)
        if not target.exists() or not target.is_file():
            raise HTTPException(status_code=404, detail="Asset not found")
        allowed_roots = (ASSETS_MESHES_DIR.resolve(), ASSETS_TEXTURES_DIR.resolve())
        if not any(target.is_relative_to(r) for r in allowed_roots):
            raise HTTPException(status_code=403, detail="Only assets/meshes and assets/textures are served")
        return FileResponse(str(target))

    return app


app = create_app()
