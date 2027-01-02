"""Pure builders + staging-copy validation for scaffolding data/ documents atomically."""

from __future__ import annotations

import json
import os
import re
import shutil
import tempfile
from pathlib import Path
from typing import Any

from tools.validators.validate import REPO_ROOT, validate_data_dir

ALLOWED_KINDS = ("district", "entity", "mission", "cutscene")
MASTER_MATERIAL_CONST = "/Game/Materials/M_Hallorama_Shared"

DISTRICT_ID_RE = re.compile(r"^D(0[1-9]|1[0-2])$")
ENTITY_ID_RE = re.compile(r"^D(0[1-9]|1[0-2])\.[A-Za-z][A-Za-z0-9_]*(\.[0-9]{2})?$")
MISSION_ID_RE = re.compile(r"^M[0-9]{2}_[A-Za-z0-9_]+$")
CUTSCENE_ID_RE = re.compile(r"^CS_[A-Za-z0-9_]+$")
SAFE_SLUG_RE = re.compile(r"[^a-z0-9_]+")
FOG_MOODS = ("calm_mist", "storm_amber", "echo_corrupt")
ENTITY_CATEGORIES = ("prop", "structure", "gate", "npc", "interactable", "beacon")


class ScaffoldError(ValueError):
    """Structured scaffolding failure mapped to HTTP 422 in the Director API."""


def _slug(value: str) -> str:
    slug = SAFE_SLUG_RE.sub("_", value.lower()).strip("_")
    if not slug or ".." in slug:
        raise ScaffoldError(f"Unsafe slug derived from '{value}'")
    return slug


def _camel_slug(value: str) -> str:
    parts = re.findall(r"[A-Za-z0-9]+", value)
    return "".join(p[:1].upper() + p[1:] for p in parts) or "District"


def _assert_safe_child(parent: Path, filename: str) -> Path:
    if not filename or "/" in filename or "\\" in filename or ".." in filename or "\x00" in filename:
        raise ScaffoldError(f"Path traversal or invalid filename rejected: '{filename}'")
    resolved_parent = parent.resolve()
    candidate = (parent / filename).resolve()
    try:
        candidate.relative_to(resolved_parent)
    except ValueError as exc:
        raise ScaffoldError(f"Path '{filename}' escapes '{parent}'") from exc
    return candidate


def _check_existing_id(subdir: Path, id_field: str, id_value: str) -> None:
    if not subdir.exists():
        return
    for p in sorted(subdir.glob("*.json")):
        try:
            doc = json.loads(p.read_text(encoding="utf-8"))
        except json.JSONDecodeError:
            continue
        if doc.get(id_field) == id_value:
            raise ScaffoldError(f"Duplicate {id_field} '{id_value}' already exists in {p.name}")


def _check_no_inbox(doc: Any) -> None:
    raw = json.dumps(doc).lower().replace("\\", "/")
    if '"inbox/' in raw or "/inbox/" in raw:
        raise ScaffoldError("Scaffold document must not reference gitignored inbox/")


def _stage_validate_and_write(
    data_dir: Path,
    subdir_name: str,
    filename: str,
    doc: dict[str, Any],
    dry_run: bool = False,
) -> Path:
    _check_no_inbox(doc)
    target_dir = data_dir / subdir_name
    target_path = _assert_safe_child(target_dir, filename)
    if target_path.exists():
        raise ScaffoldError(f"Target file already exists: {target_path.name}")

    with tempfile.TemporaryDirectory(prefix="hallorama_scaffold_") as tmp_dir:
        staged_root = Path(tmp_dir) / "data"
        shutil.copytree(data_dir, staged_root)
        staged_target = _assert_safe_child(staged_root / subdir_name, filename)
        staged_target.parent.mkdir(parents=True, exist_ok=True)
        staged_target.write_text(json.dumps(doc, indent=2) + "\n", encoding="utf-8")
        errors, _ = validate_data_dir(staged_root)
        if errors:
            raise ScaffoldError("Validation failed:\n" + "\n".join(errors))

    if not dry_run:
        target_path.parent.mkdir(parents=True, exist_ok=True)
        tmp_path = target_path.with_suffix(target_path.suffix + ".tmp")
        tmp_path.write_text(json.dumps(doc, indent=2) + "\n", encoding="utf-8")
        os.replace(tmp_path, target_path)
    return target_path


def scaffold_district(
    data_dir: Path,
    district_id: str,
    display_name: str,
    biome_tag: str,
    connected_districts: list[str],
    fog_mood: str = "calm_mist",
    entities: list[str] | None = None,
    dry_run: bool = False,
) -> dict[str, Any]:
    if not DISTRICT_ID_RE.match(district_id):
        raise ScaffoldError(f"Invalid district_id '{district_id}' (expected D01..D12)")
    if fog_mood not in FOG_MOODS:
        raise ScaffoldError(f"Invalid fog_mood '{fog_mood}'")
    if not display_name.strip() or not biome_tag.strip():
        raise ScaffoldError("display_name and biome_tag must be non-empty")
    _check_existing_id(data_dir / "districts", "district_id", district_id)

    doc: dict[str, Any] = {
        "schema_type": "district",
        "schema_version": "1.0.0",
        "district_id": district_id,
        "display_name": display_name.strip(),
        "biome_tag": _slug(biome_tag),
        "master_material": MASTER_MATERIAL_CONST,
        "ue_map_path": f"/Game/Maps/L_{district_id}_{_camel_slug(display_name)}",
        "fog_mood": fog_mood,
        "fog_overrides": [],
        "atmosphere": {
            "fog_density": 0.05,
            "fog_color_hex": "#3A4B5C",
            "volumetric_scattering": 2.4,
            "sky_tint_hex": "#667D92",
            "ambient_intensity": 0.6,
        },
        "entities": list(dict.fromkeys(entities or ["D01.SkyCatwalkStraight.01"])),
        "connected_districts": list(dict.fromkeys(connected_districts)),
        "warp_entry_points": [
            {"entry_id": f"{_slug(display_name)}_pad_01", "location": [0.0, 0.0, 100.0]}
        ],
    }
    filename = f"{district_id.lower()}_{_slug(display_name)}.json"
    out_path = _stage_validate_and_write(data_dir, "districts", filename, doc, dry_run=dry_run)
    return {"ok": True, "kind": "district", "id": district_id, "path": str(out_path), "dry_run": dry_run, "document": doc}


def scaffold_entity(
    data_dir: Path,
    entity_id: str,
    display_name: str,
    district_id: str,
    category: str = "prop",
    reuse_mesh: str = "assets/meshes/sky_catwalk_straight.glb",
    reuse_texture: str = "assets/textures/sky_catwalk_straight.png",
    dry_run: bool = False,
) -> dict[str, Any]:
    if not ENTITY_ID_RE.match(entity_id):
        raise ScaffoldError(f"Invalid entity_id '{entity_id}' (expected e.g. D04.Beacon.01)")
    if not DISTRICT_ID_RE.match(district_id):
        raise ScaffoldError(f"Invalid district_id '{district_id}'")
    if category not in ENTITY_CATEGORIES:
        raise ScaffoldError(f"Invalid category '{category}'")
    if ".." in reuse_mesh or ".." in reuse_texture:
        raise ScaffoldError("Path traversal rejected in mesh/texture path")
    _check_existing_id(data_dir / "entities", "entity_id", entity_id)

    safe_folder = entity_id.replace(".", "_")
    doc: dict[str, Any] = {
        "schema_type": "entity",
        "schema_version": "1.0.0",
        "entity_id": entity_id,
        "display_name": display_name.strip(),
        "district_id": district_id,
        "category": category,
        "master_material": MASTER_MATERIAL_CONST,
        "ue_asset_path": f"/Game/Entities/{safe_folder}",
        "states": {
            "Intact_0": {
                "state_value": 0,
                "label": "Intact",
                "mesh": reuse_mesh,
                "texture": reuse_texture,
                "visible": True,
                "collision": True,
                "material_params": {"RoughnessValue": 0.85, "EmissiveStrength": 0.0},
            },
            "Taken_1": {
                "state_value": 1,
                "label": "Taken",
                "mesh": reuse_mesh,
                "texture": reuse_texture,
                "visible": False,
                "collision": False,
                "material_params": {"RoughnessValue": 0.92, "EmissiveStrength": 0.0},
            },
            "Broken_2": {
                "state_value": 2,
                "label": "Broken",
                "mesh": reuse_mesh,
                "texture": reuse_texture,
                "visible": True,
                "collision": True,
                "material_params": {"RoughnessValue": 0.95, "EmissiveStrength": 0.2},
            },
        },
        "tags": ["scaffolded"],
    }
    filename = f"{_slug(entity_id)}.json"
    out_path = _stage_validate_and_write(data_dir, "entities", filename, doc, dry_run=dry_run)
    return {"ok": True, "kind": "entity", "id": entity_id, "path": str(out_path), "dry_run": dry_run, "document": doc}


def scaffold_mission(
    data_dir: Path,
    mission_id: str,
    title: str,
    source_district: str,
    target_district: str,
    dry_run: bool = False,
) -> dict[str, Any]:
    if not MISSION_ID_RE.match(mission_id):
        raise ScaffoldError(f"Invalid mission_id '{mission_id}' (expected M02_Name)")
    if not DISTRICT_ID_RE.match(source_district) or not DISTRICT_ID_RE.match(target_district):
        raise ScaffoldError("source_district and target_district must be D01..D12")
    _check_existing_id(data_dir / "missions", "mission_id", mission_id)

    doc: dict[str, Any] = {
        "schema_type": "mission",
        "schema_version": "1.0.0",
        "mission_id": mission_id,
        "title": title.strip(),
        "source_district": source_district,
        "target_district": target_district,
        "steps": [
            {
                "step_id": f"{_slug(mission_id)}_step_01",
                "district_id": target_district,
                "summary": f"Travel from {source_district} to {target_district} and complete objective.",
            }
        ],
        "deadlines": [],
        "outcomes": [
            {
                "outcome_id": f"{_slug(mission_id)}_complete",
                "conditions": [{"var": "SV", "op": ">=", "value": 0}],
                "effects": [],
            }
        ],
    }
    filename = f"{_slug(mission_id)}.json"
    out_path = _stage_validate_and_write(data_dir, "missions", filename, doc, dry_run=dry_run)
    return {"ok": True, "kind": "mission", "id": mission_id, "path": str(out_path), "dry_run": dry_run, "document": doc}


def scaffold_cutscene(
    data_dir: Path,
    cutscene_id: str,
    district_id: str,
    duration_sec: float = 12.0,
    music_track: str = "assets/audio/ambient_sky.ogg",
    dry_run: bool = False,
) -> dict[str, Any]:
    if not CUTSCENE_ID_RE.match(cutscene_id):
        raise ScaffoldError(f"Invalid cutscene_id '{cutscene_id}' (expected CS_Name)")
    if not DISTRICT_ID_RE.match(district_id):
        raise ScaffoldError(f"Invalid district_id '{district_id}'")
    if duration_sec <= 0.0:
        raise ScaffoldError("duration_sec must be > 0")
    if ".." in music_track:
        raise ScaffoldError("Path traversal rejected in music_track")
    _check_existing_id(data_dir / "cutscenes", "cutscene_id", cutscene_id)

    fade = min(1.0, round(duration_sec * 0.1, 2))
    doc: dict[str, Any] = {
        "schema_type": "cutscene",
        "schema_version": "1.0.0",
        "cutscene_id": cutscene_id,
        "clock": "T_cs",
        "duration_sec": float(duration_sec),
        "district_id": district_id,
        "music": {
            "track": music_track,
            "fade_in_sec": fade,
            "fade_out_sec": fade,
            "end_behavior": "Fade_Out",
            "auto_duck": True,
        },
        "dialogue_cues": [],
        "camera_cues": [
            {
                "cue_id": f"{_slug(cutscene_id)}_cam_01",
                "at_sec": 0.0,
                "shot_type": "wide_fog_establish",
            }
        ],
        "world_var_triggers": [],
    }
    filename = f"{_slug(cutscene_id)}.json"
    out_path = _stage_validate_and_write(data_dir, "cutscenes", filename, doc, dry_run=dry_run)
    return {"ok": True, "kind": "cutscene", "id": cutscene_id, "path": str(out_path), "dry_run": dry_run, "document": doc}


def dispatch_scaffold(
    kind: str,
    params: dict[str, Any],
    data_dir: Path | None = None,
    dry_run: bool = False,
) -> dict[str, Any]:
    if kind not in ALLOWED_KINDS:
        raise ScaffoldError(f"Unsupported scaffold kind '{kind}' (allowed: {', '.join(ALLOWED_KINDS)})")
    root = data_dir or (REPO_ROOT / "data")
    if kind == "district":
        return scaffold_district(
            data_dir=root,
            district_id=str(params.get("id", "")),
            display_name=str(params.get("name", "")),
            biome_tag=str(params.get("biome", "sky_plateau")),
            connected_districts=list(params.get("connect", [])),
            fog_mood=str(params.get("fog_mood", "calm_mist")),
            entities=params.get("entities"),
            dry_run=dry_run,
        )
    if kind == "entity":
        return scaffold_entity(
            data_dir=root,
            entity_id=str(params.get("id", "")),
            display_name=str(params.get("name", "")),
            district_id=str(params.get("district", "")),
            category=str(params.get("category", "prop")),
            reuse_mesh=str(params.get("reuse_mesh", "assets/meshes/sky_catwalk_straight.glb")),
            reuse_texture=str(params.get("reuse_texture", "assets/textures/sky_catwalk_straight.png")),
            dry_run=dry_run,
        )
    if kind == "mission":
        return scaffold_mission(
            data_dir=root,
            mission_id=str(params.get("id", "")),
            title=str(params.get("title", "")),
            source_district=str(params.get("source", "")),
            target_district=str(params.get("target", "")),
            dry_run=dry_run,
        )
    return scaffold_cutscene(
        data_dir=root,
        cutscene_id=str(params.get("id", "")),
        district_id=str(params.get("district", "")),
        duration_sec=float(params.get("duration", 12.0)),
        music_track=str(params.get("music_track", "assets/audio/ambient_sky.ogg")),
        dry_run=dry_run,
    )
