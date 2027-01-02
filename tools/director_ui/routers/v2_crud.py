"""Allowlisted CRUD routers for all Milestone 1 SCHEMA.json v2 document collections."""

from __future__ import annotations

import json
from typing import Any

from fastapi import APIRouter, Body, HTTPException

from tools.director_ui.storage import (
    StudioContext,
    load_json_map,
    slugify_filename,
    stage_validate_and_delete,
    stage_validate_and_write,
    validate_safe_id,
)

V2_COLLECTIONS: list[tuple[str, str, str, str]] = [
    # (route_slug, data_subdir, schema_type, id_field)
    ("studio-graphs", "studio_graphs", "studio_graph", "graph_id"),
    ("signals", "signals", "signals", "signal_bus_id"),
    ("placement-boxes", "placement_boxes", "placement_box", "box_id"),
    ("animation-sequences", "animation_sequences", "animation_sequence", "anim_seq_id"),
    ("destruction-rules", "destruction_rules", "destruction_rule", "rule_id"),
    ("story-codex", "story_codex", "story_codex", "codex_id"),
    ("dialogue-trees", "dialogue_trees", "dialogue_tree", "tree_id"),
    ("abilities", "abilities", "ability", "ability_id"),
    ("ai-behaviors", "ai_behaviors", "ai_behavior", "behavior_id"),
    ("completion-gates", "completion_gates", "completion_gates", "gate_id"),
]


def _register_collection(
    router: APIRouter,
    ctx: StudioContext,
    route_slug: str,
    subdir_name: str,
    schema_type: str,
    id_field: str,
) -> None:
    response_list_key = subdir_name
    response_item_key = schema_type if schema_type != "signals" else "signal_bus"

    @router.get(f"/{route_slug}")
    def list_items(_subdir: str = subdir_name, _idf: str = id_field, _rk: str = response_list_key) -> dict[str, Any]:
        mapping = load_json_map(ctx.data_dir / _subdir, _idf)
        return {_rk: [doc for _, doc in mapping.values()]}

    @router.get(f"/{route_slug}/{{item_id}}")
    def get_item(item_id: str, _subdir: str = subdir_name, _idf: str = id_field) -> dict[str, Any]:
        validate_safe_id(item_id)
        mapping = load_json_map(ctx.data_dir / _subdir, _idf)
        if item_id not in mapping:
            raise HTTPException(status_code=404, detail=f"Unknown {_idf}: {item_id}")
        return mapping[item_id][1]

    @router.post(f"/{route_slug}", status_code=201)
    def create_item(
        payload: dict[str, Any] = Body(...),
        _subdir: str = subdir_name,
        _stype: str = schema_type,
        _idf: str = id_field,
        _rk: str = response_item_key,
    ) -> dict[str, Any]:
        item_id = payload.get(_idf)
        if not isinstance(item_id, str) or not item_id.strip():
            raise HTTPException(status_code=422, detail=f"Missing required field '{_idf}'")
        validate_safe_id(item_id)
        if payload.get("schema_type") not in (None, _stype):
            raise HTTPException(status_code=422, detail=f"schema_type must be '{_stype}'")
        payload.setdefault("schema_type", _stype)
        payload.setdefault("schema_version", "2.0.0")

        subdir = ctx.data_dir / _subdir
        mapping = load_json_map(subdir, _idf)
        if item_id in mapping:
            raise HTTPException(status_code=409, detail=f"Duplicate {_idf}: {item_id}")

        target_path = subdir / f"{slugify_filename(item_id)}.json"
        if target_path.exists():
            raise HTTPException(status_code=409, detail=f"Target file already exists: {target_path.name}")
        stage_validate_and_write(ctx, target_path, payload)
        return {"ok": True, _rk: payload}

    @router.put(f"/{route_slug}/{{item_id}}")
    def update_item(
        item_id: str,
        payload: dict[str, Any] = Body(...),
        _subdir: str = subdir_name,
        _stype: str = schema_type,
        _idf: str = id_field,
        _rk: str = response_item_key,
    ) -> dict[str, Any]:
        validate_safe_id(item_id)
        if payload.get(_idf) != item_id:
            raise HTTPException(
                status_code=422,
                detail=f"Mismatched {_idf}: path='{item_id}' body='{payload.get(_idf)}'",
            )
        if payload.get("schema_type") != _stype:
            raise HTTPException(status_code=422, detail=f"schema_type must be '{_stype}'")
        subdir = ctx.data_dir / _subdir
        mapping = load_json_map(subdir, _idf)
        if item_id not in mapping:
            raise HTTPException(status_code=404, detail=f"Unknown {_idf}: {item_id}")
        json_path, _ = mapping[item_id]
        stage_validate_and_write(ctx, json_path, payload)
        return {"ok": True, _rk: payload}

    @router.delete(f"/{route_slug}/{{item_id}}")
    def delete_item(item_id: str, _subdir: str = subdir_name, _idf: str = id_field) -> dict[str, Any]:
        validate_safe_id(item_id)
        subdir = ctx.data_dir / _subdir
        mapping = load_json_map(subdir, _idf)
        if item_id not in mapping:
            raise HTTPException(status_code=404, detail=f"Unknown {_idf}: {item_id}")
        json_path, _ = mapping[item_id]
        stage_validate_and_delete(ctx, json_path)
        return {"ok": True, "deleted": item_id}


def build_v2_crud_router(ctx: StudioContext) -> APIRouter:
    router = APIRouter(prefix="/api", tags=["v2_crud"])

    for route_slug, subdir_name, schema_type, id_field in V2_COLLECTIONS:
        _register_collection(router, ctx, route_slug, subdir_name, schema_type, id_field)

    # Singleton: data/assets_manifest.json
    @router.get("/assets-manifest")
    def get_assets_manifest() -> dict[str, Any]:
        if not ctx.assets_manifest_path.exists():
            return {
                "schema_type": "assets_manifest",
                "schema_version": "2.0.0",
                "registry_version": "1.0.0",
                "assets": [],
            }
        return json.loads(ctx.assets_manifest_path.read_text(encoding="utf-8"))

    @router.put("/assets-manifest")
    def put_assets_manifest(payload: dict[str, Any] = Body(...)) -> dict[str, Any]:
        if payload.get("schema_type") != "assets_manifest":
            raise HTTPException(status_code=422, detail="schema_type must be 'assets_manifest'")
        stage_validate_and_write(ctx, ctx.assets_manifest_path, payload)
        return {"ok": True, "assets_manifest": payload}

    # Read-only world_vars for Simulator Bar
    @router.get("/world-vars")
    def get_world_vars() -> dict[str, Any]:
        wv_path = ctx.data_dir / "world_vars.json"
        if not wv_path.exists():
            raise HTTPException(status_code=404, detail="world_vars.json not found")
        return json.loads(wv_path.read_text(encoding="utf-8"))

    return router
