"""Cartridge switcher & + New Game / + Blank District routes for Hallorama Studio v3."""

from __future__ import annotations

from typing import Any, Literal

from fastapi import APIRouter, HTTPException
from pydantic import BaseModel, Field

from tools.director_ui.cartridges import (
    DISTRICT_ID_RE,
    create_cartridge,
    list_cartridges,
    resolve_cartridge_data_dir,
    set_active_cartridge_id,
)
from tools.director_ui.storage import (
    StudioContext,
    load_json_map,
    slugify_filename,
    stage_validate_and_write,
)


class SelectCartridgeRequest(BaseModel):
    cartridge_id: str


class CreateCartridgeRequest(BaseModel):
    cartridge_id: str
    display_name: str = Field(min_length=1, max_length=80)
    starter_district: str = "Q01"
    starter_district_name: str | None = None
    biome_tag: str = "mist_sanctuary"
    fog_mood: Literal["calm_mist", "storm_amber", "echo_corrupt"] = "calm_mist"
    description: str = ""
    activate: bool = False


class CreateBlankDistrictRequest(BaseModel):
    district_id: str
    display_name: str = Field(min_length=1, max_length=80)
    biome_tag: str = "mist_sanctuary"
    fog_mood: Literal["calm_mist", "storm_amber", "echo_corrupt"] = "calm_mist"
    connect_to: list[str] = Field(default_factory=list)


def build_cartridges_router(ctx: StudioContext) -> APIRouter:
    router = APIRouter(prefix="/api/cartridges", tags=["cartridges"])

    @router.get("")
    def get_cartridges() -> dict[str, Any]:
        return {
            "active_cartridge": ctx.cartridge_id,
            "cartridges": list_cartridges(ctx.repo_root, ctx.cartridges_root),
        }

    @router.post("/select")
    def select_cartridge(req: SelectCartridgeRequest) -> dict[str, Any]:
        target_dir = resolve_cartridge_data_dir(ctx.repo_root, ctx.cartridges_root, req.cartridge_id)
        if not target_dir.exists():
            raise HTTPException(status_code=404, detail=f"Cartridge not found: {req.cartridge_id}")
        with ctx.switch_lock:
            ctx.cartridge_id = req.cartridge_id
            ctx.data_dir = target_dir
        if ctx.persist_active_cartridge:
            set_active_cartridge_id(ctx.cartridges_root, req.cartridge_id)
        return {
            "ok": True,
            "active_cartridge": ctx.cartridge_id,
            "data_dir": str(target_dir),
        }

    @router.post("", status_code=201)
    def new_cartridge(req: CreateCartridgeRequest) -> dict[str, Any]:
        res = create_cartridge(
            ctx.cartridges_root,
            cartridge_id=req.cartridge_id,
            display_name=req.display_name,
            starter_district=req.starter_district,
            starter_district_name=req.starter_district_name,
            biome_tag=req.biome_tag,
            fog_mood=req.fog_mood,
            description=req.description,
        )
        if req.activate:
            target_dir = resolve_cartridge_data_dir(ctx.repo_root, ctx.cartridges_root, req.cartridge_id)
            with ctx.switch_lock:
                ctx.cartridge_id = req.cartridge_id
                ctx.data_dir = target_dir
            if ctx.persist_active_cartridge:
                set_active_cartridge_id(ctx.cartridges_root, req.cartridge_id)
            res["active_cartridge"] = ctx.cartridge_id
        return res

    @router.post("/districts", status_code=201)
    def new_blank_district(req: CreateBlankDistrictRequest) -> dict[str, Any]:
        if not DISTRICT_ID_RE.match(req.district_id):
            raise HTTPException(
                status_code=422,
                detail=f"Invalid district_id {req.district_id!r} (must match ^[A-Z](?:0[1-9]|[1-9][0-9])$)",
            )
        existing = load_json_map(ctx.districts_dir, "district_id")
        if req.district_id in existing:
            raise HTTPException(status_code=409, detail=f"District already exists: {req.district_id}")

        slug_name = slugify_filename(req.display_name)
        map_name = f"L_{req.district_id}_{slug_name.title().replace('_', '')}"
        doc = {
            "schema_type": "district",
            "schema_version": "2.0.0",
            "district_id": req.district_id,
            "display_name": req.display_name,
            "biome_tag": req.biome_tag,
            "ue_map_path": f"/Game/Maps/{map_name}",
            "master_material": "/Game/Materials/M_Hallorama_Shared",
            "fog_mood": req.fog_mood,
            "fog_overrides": [],
            "atmosphere": {
                "fog_density": 0.025,
                "fog_color_hex": "#3B4A5C",
                "volumetric_scattering": 1.6,
                "sky_tint_hex": "#5E7385",
                "ambient_intensity": 0.85,
            },
            "entities": [],
            "connected_districts": list(req.connect_to),
            "warp_entry_points": [{"entry_id": "origin_spawn", "location": [0, 0, 110]}],
            "notes": f"Blank district created in cartridge '{ctx.cartridge_id}'.",
        }
        target_path = ctx.districts_dir / f"{req.district_id.lower()}_{slug_name}.json"
        stage_validate_and_write(ctx, target_path, doc)
        return {"ok": True, "district": doc}

    return router
