"""Swappable Game Cartridge registry & blank game/district scaffolding.

Cartridge layout:
- `demo_vertical_slice` -> `<repo>/data` (untouched Phases 1–6 baseline)
- `<cartridge_id>`      -> `<repo>/games/<cartridge_id>/data`
- `<repo>/games/active_cartridge.json` stores `{ "active_cartridge": "<id>" }` atomically.
"""

from __future__ import annotations

import json
import os
import re
from pathlib import Path
from typing import Any

from fastapi import HTTPException

from tools.validators.validate import validate_data_dir

CARTRIDGE_ID_RE = re.compile(r"^[a-z][a-z0-9_]{1,39}$")
DISTRICT_ID_RE = re.compile(r"^[A-Z](?:0[1-9]|[1-9][0-9])$")
DEMO_CARTRIDGE_ID = "demo_vertical_slice"
REQUIRED_SUBDIRS = ("entities", "districts", "missions", "cutscenes", "saves")


def _atomic_write_json(target: Path, payload: dict[str, Any]) -> None:
    target.parent.mkdir(parents=True, exist_ok=True)
    tmp = target.with_suffix(".json.tmp")
    tmp.write_text(json.dumps(payload, indent=2) + "\n", encoding="utf-8")
    os.replace(tmp, target)


def validate_cartridge_id(cartridge_id: str) -> str:
    if not isinstance(cartridge_id, str) or not CARTRIDGE_ID_RE.match(cartridge_id):
        raise HTTPException(
            status_code=422,
            detail=f"Invalid cartridge_id {cartridge_id!r} (must match ^[a-z][a-z0-9_]{{1,39}}$)",
        )
    if "inbox" in cartridge_id.lower() or ".." in cartridge_id:
        raise HTTPException(status_code=422, detail="Forbidden cartridge_id")
    return cartridge_id


def active_cartridge_file(cartridges_root: Path) -> Path:
    return cartridges_root / "active_cartridge.json"


def get_active_cartridge_id(cartridges_root: Path, *, default: str = DEMO_CARTRIDGE_ID) -> str:
    cfg = active_cartridge_file(cartridges_root)
    if not cfg.exists():
        return default
    try:
        doc = json.loads(cfg.read_text(encoding="utf-8"))
        cid = doc.get("active_cartridge")
        if isinstance(cid, str) and CARTRIDGE_ID_RE.match(cid):
            return cid
    except (OSError, json.JSONDecodeError):
        pass
    return default


def set_active_cartridge_id(cartridges_root: Path, cartridge_id: str) -> str:
    validate_cartridge_id(cartridge_id)
    _atomic_write_json(active_cartridge_file(cartridges_root), {"active_cartridge": cartridge_id})
    return cartridge_id


def resolve_cartridge_data_dir(repo_root: Path, cartridges_root: Path, cartridge_id: str) -> Path:
    validate_cartridge_id(cartridge_id)
    if cartridge_id == DEMO_CARTRIDGE_ID:
        return (repo_root / "data").resolve()
    root_resolved = cartridges_root.resolve()
    target = (root_resolved / cartridge_id / "data").resolve()
    try:
        target.relative_to(root_resolved)
    except ValueError as exc:
        raise HTTPException(status_code=400, detail="Cartridge path escapes games/ root") from exc
    return target


def list_cartridges(repo_root: Path, cartridges_root: Path) -> list[dict[str, Any]]:
    items: list[dict[str, Any]] = [
        {
            "cartridge_id": DEMO_CARTRIDGE_ID,
            "display_name": "Hallorama Demo Slice (D01–D12)",
            "starter_district": "D01",
            "map_prefix": "L_D",
            "data_dir": "data",
            "is_builtin": True,
        }
    ]
    if cartridges_root.exists():
        for child in sorted(cartridges_root.iterdir()):
            if not child.is_dir():
                continue
            meta_path = child / "cartridge.json"
            data_dir = child / "data"
            if meta_path.exists() and data_dir.exists():
                try:
                    meta = json.loads(meta_path.read_text(encoding="utf-8"))
                except (OSError, json.JSONDecodeError):
                    continue
                items.append({
                    "cartridge_id": meta.get("cartridge_id", child.name),
                    "display_name": meta.get("display_name", child.name.title()),
                    "starter_district": meta.get("starter_district", "Q01"),
                    "map_prefix": meta.get("map_prefix", "L_Q"),
                    "codex_id": meta.get("codex_id"),
                    "description": meta.get("description", ""),
                    "data_dir": f"games/{child.name}/data",
                    "is_builtin": False,
                })
    return items


def _slug(value: str) -> str:
    return re.sub(r"[^a-z0-9_]+", "_", value.lower()).strip("_") or "doc"


def create_cartridge(
    cartridges_root: Path,
    *,
    cartridge_id: str,
    display_name: str,
    starter_district: str = "Q01",
    starter_district_name: str | None = None,
    biome_tag: str = "mist_sanctuary",
    fog_mood: str = "calm_mist",
    description: str = "",
) -> dict[str, Any]:
    validate_cartridge_id(cartridge_id)
    if cartridge_id == DEMO_CARTRIDGE_ID:
        raise HTTPException(status_code=409, detail="Cannot overwrite built-in demo_vertical_slice cartridge")
    if not DISTRICT_ID_RE.match(starter_district):
        raise HTTPException(
            status_code=422,
            detail=f"Invalid starter_district {starter_district!r} (must match ^[A-Z](?:0[1-9]|[1-9][0-9])$)",
        )
    if fog_mood not in ("calm_mist", "storm_amber", "echo_corrupt"):
        raise HTTPException(status_code=422, detail=f"Invalid fog_mood {fog_mood!r}")

    cart_dir = cartridges_root / cartridge_id
    if cart_dir.exists():
        raise HTTPException(status_code=409, detail=f"Cartridge already exists: {cartridge_id}")

    data_dir = cart_dir / "data"
    for sub in REQUIRED_SUBDIRS:
        sub_dir = data_dir / sub
        sub_dir.mkdir(parents=True, exist_ok=True)
        (sub_dir / ".gitkeep").write_text("", encoding="utf-8")

    codex_id = f"CODEX_{cartridge_id.upper()}_CORE"
    graph_id = f"SG_{cartridge_id.title().replace('_', '')}_Main"
    d_name = starter_district_name or f"Threshold of {display_name}"
    map_prefix = f"L_{starter_district[0]}"
    map_path = f"/Game/Maps/{map_prefix}{starter_district[1:]}_{_slug(d_name).title().replace('_', '')}"

    meta = {
        "schema_type": "cartridge",
        "schema_version": "2.0.0",
        "cartridge_id": cartridge_id,
        "display_name": display_name,
        "starter_district": starter_district,
        "map_prefix": map_prefix,
        "codex_id": codex_id,
        "description": description or f"Blank cartridge for {display_name}.",
    }
    _atomic_write_json(cart_dir / "cartridge.json", meta)
    _atomic_write_json(
        data_dir / "world_vars.json",
        {
            "schema_type": "world_vars",
            "schema_version": "2.0.0",
            "variables": {},
            "dynamic_variables": {},
            "gameplay_tags": [f"Story.Swavasista.Seeded", f"District.{starter_district}.Start"],
        },
    )
    _atomic_write_json(
        data_dir / "assets_manifest.json",
        {
            "schema_type": "assets_manifest",
            "schema_version": "2.0.0",
            "registry_version": "1.0.0",
            "assets": [],
        },
    )
    _atomic_write_json(
        data_dir / "districts" / f"{_slug(starter_district)}_{_slug(d_name)}.json",
        {
            "schema_type": "district",
            "schema_version": "2.0.0",
            "district_id": starter_district,
            "display_name": d_name,
            "biome_tag": biome_tag,
            "ue_map_path": map_path,
            "master_material": "/Game/Materials/M_Hallorama_Shared",
            "fog_mood": fog_mood,
            "fog_overrides": [],
            "atmosphere": {
                "fog_density": 0.025,
                "fog_color_hex": "#3B4A5C",
                "volumetric_scattering": 1.6,
                "sky_tint_hex": "#5E7385",
                "ambient_intensity": 0.85,
            },
            "entities": [],
            "connected_districts": [],
            "warp_entry_points": [{"entry_id": "origin_spawn", "location": [0, 0, 110]}],
            "notes": f"Starter district for {display_name}.",
        },
    )
    _atomic_write_json(
        data_dir / "story_codex" / f"{_slug(codex_id)}.json",
        {
            "schema_type": "story_codex",
            "schema_version": "2.0.0",
            "codex_id": codex_id,
            "title": f"The Swavasista — {display_name} Core Chronicle",
            "category": "lore",
            "entries": [
                {
                    "entry_id": "swavasista_prelude_01",
                    "heading": f"Prelude: Dawn of {display_name}",
                    "text": f"## The Swavasista\nThe Chronicle of {display_name} begins here. Use Spawn Linked Box to turn any chapter beat into a mission, entity, or dialogue tree.",
                    "gameplay_tags": ["Story.Swavasista.Seeded"],
                }
            ],
            "related_districts": [starter_district],
            "notes": f"Seeded Goddess-led chronicle for {display_name}.",
        },
    )
    _atomic_write_json(
        data_dir / "studio_graphs" / f"{_slug(graph_id)}.json",
        {
            "schema_type": "studio_graph",
            "schema_version": "2.0.0",
            "graph_id": graph_id,
            "graph_kind": "mission_wires",
            "district_id": starter_district,
            "nodes": [
                {"node_id": f"node_{_slug(starter_district)}", "ref_type": "district", "ref_id": starter_district, "label": f"{starter_district} {d_name}", "x": 160, "y": 140},
                {"node_id": "node_swavasista_core", "ref_type": "story_codex", "ref_id": codex_id, "label": "The Swavasista", "x": 460, "y": 140},
            ],
            "edges": [
                {"from_node": "node_swavasista_core", "from_port": "chronicle", "to_node": f"node_{_slug(starter_district)}", "to_port": "district"}
            ],
        },
    )

    errors, counts = validate_data_dir(data_dir)
    if errors:
        raise HTTPException(status_code=422, detail={"message": "Generated cartridge failed validation", "errors": errors})

    return {"ok": True, "cartridge": meta, "counts": counts}
