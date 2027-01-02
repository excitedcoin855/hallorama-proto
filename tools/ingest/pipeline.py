"""One-way inbox/ -> assets/ + data/entities/ ingest pipeline with schema validation."""

from __future__ import annotations

import hashlib
import json
import os
import re
import subprocess
import tempfile
from pathlib import Path
from typing import Any

from tools.ingest.audio_ingest import ingest_audio_drop, upsert_assets_manifest
from tools.ingest.config import (
    ASSETS_MESHES_DIR,
    ASSETS_TEXTURES_DIR,
    AUDIO_EXTS,
    CATEGORY_TRI_BUDGETS,
    DATA_ASSETS_MANIFEST_PATH,
    DATA_DIR,
    DATA_ENTITIES_DIR,
    DEFAULT_BLENDER_EXE,
    DEFAULT_DITHER_STRENGTH,
    DEFAULT_TEXTURE_SIZE,
    INBOX_DIR,
    MASTER_MATERIAL_CONST,
    REPO_ROOT,
)
from tools.ingest.texture_crunch import crunch_texture
from tools.validators.validate import validate_data_dir

SAFE_SLUG_RE = re.compile(r"[^a-z0-9_]+")


def safe_ue_entity_folder(entity_id: str) -> str:
    return entity_id.replace(".", "_")


def slugify_entity_id(entity_id: str) -> str:
    return SAFE_SLUG_RE.sub("_", entity_id.lower()).strip("_")


def _atomic_write_json(path: Path, data: dict[str, Any]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_suffix(path.suffix + ".tmp")
    tmp.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")
    os.replace(tmp, path)


def _assert_inside(path: Path, root: Path) -> Path:
    resolved = path.resolve()
    root_resolved = root.resolve()
    try:
        resolved.relative_to(root_resolved)
    except ValueError as exc:
        raise ValueError(f"Path '{path}' escapes allowed root '{root}'") from exc
    return resolved


def run_blender_normalize(
    src_mesh: Path,
    dst_mesh: Path,
    target_max_dim: float = 2.4,
    tri_budget: int = 600,
    blender_exe: str | None = None,
    extract_textures_dir: Path | None = None,
) -> dict[str, Any]:
    _assert_inside(src_mesh, INBOX_DIR)
    _assert_inside(dst_mesh, ASSETS_MESHES_DIR)

    blender = blender_exe or os.environ.get("BLENDER_EXE", DEFAULT_BLENDER_EXE)
    bpy_script = REPO_ROOT / "tools" / "ingest" / "blender_normalize_mesh.py"
    cmd = [
        blender,
        "--background",
        "--python",
        str(bpy_script),
        "--",
        "--src",
        str(src_mesh),
        "--dst",
        str(dst_mesh),
        "--target-max-dim",
        str(target_max_dim),
        "--tri-budget",
        str(tri_budget),
    ]
    if extract_textures_dir is not None:
        cmd.extend(["--extract-textures-dir", str(extract_textures_dir)])
    proc = subprocess.run(
        cmd,
        check=True,
        capture_output=True,
        text=True,
        shell=False,
    )
    for line in proc.stdout.splitlines():
        if line.startswith("INGEST_STATS_JSON:"):
            return json.loads(line.split("INGEST_STATS_JSON:", 1)[1])
    raise RuntimeError(f"Blender normalize did not emit INGEST_STATS_JSON for {src_mesh.name}")


def ingest_default_phase2_batch(
    blender_exe: str | None = None,
    texture_size: int = DEFAULT_TEXTURE_SIZE,
) -> dict[str, Any]:
    """Ingest D01.PowerCore.01 (3-state) + 3 modular sky-catwalk entities from inbox/."""
    report: dict[str, Any] = {"meshes": [], "textures": [], "entities": []}

    # 1. D01.PowerCore.01 (3 distinct state meshes + textures + emissive on online)
    pc_states = [
        ("Intact_0", 0, "Online", "raw_d01_power_core_01_online.glb", "d01_power_core_01_online.glb",
         "raw_d01_power_core_01_online.png", "d01_power_core_01_online.png",
         "raw_d01_power_core_01_online_emissive.png", "d01_power_core_01_online_emissive.png",
         {"EmissiveStrength": 2.5}, None),
        ("Taken_1", 1, "Taken", "raw_d01_power_core_01_taken.glb", "d01_power_core_01_taken.glb",
         "raw_d01_power_core_01_taken.png", "d01_power_core_01_taken.png",
         None, None, {"EmissiveStrength": 0.1}, None),
        ("Broken_2", 2, "Destroyed", "raw_d01_power_core_01_destroyed.glb", "d01_power_core_01_destroyed.glb",
         "raw_d01_power_core_01_destroyed.png", "d01_power_core_01_destroyed.png",
         None, None, {"EmissiveStrength": 1.2}, "spark_residue"),
    ]

    pc_state_objs: dict[str, Any] = {}
    for (
        slot_name, state_val, label, raw_glb, out_glb,
        raw_png, out_png, raw_em, out_em, mat_params, vfx_cue
    ) in pc_states:
        mesh_stats = run_blender_normalize(
            INBOX_DIR / raw_glb,
            ASSETS_MESHES_DIR / out_glb,
            target_max_dim=2.4,
            tri_budget=CATEGORY_TRI_BUDGETS["interactable"],
            blender_exe=blender_exe,
        )
        report["meshes"].append(mesh_stats)

        tex_stats = crunch_texture(
            INBOX_DIR / raw_png,
            ASSETS_TEXTURES_DIR / out_png,
            size=texture_size,
            dither_strength=DEFAULT_DITHER_STRENGTH,
        )
        report["textures"].append(tex_stats)

        textures_list = [f"assets/textures/{out_png}"]
        if raw_em and out_em and (INBOX_DIR / raw_em).exists():
            em_stats = crunch_texture(
                INBOX_DIR / raw_em,
                ASSETS_TEXTURES_DIR / out_em,
                size=128,
                dither_strength=0.04,
            )
            report["textures"].append(em_stats)
            textures_list.append(f"assets/textures/{out_em}")

        slot_obj: dict[str, Any] = {
            "state_value": state_val,
            "label": label,
            "mesh": f"assets/meshes/{out_glb}",
            "texture": f"assets/textures/{out_png}",
            "visible": True,
            "collision": True,
            "material_params": mat_params,
        }
        if len(textures_list) > 1:
            slot_obj["textures"] = textures_list
        if vfx_cue:
            slot_obj["vfx_cue"] = vfx_cue
        pc_state_objs[slot_name] = slot_obj

    pc_entity = {
        "schema_type": "entity",
        "schema_version": "1.0.0",
        "entity_id": "D01.PowerCore.01",
        "display_name": "D01 Power Core",
        "district_id": "D01",
        "world_var": "AB",
        "category": "interactable",
        "master_material": MASTER_MATERIAL_CONST,
        "ue_asset_path": f"/Game/Entities/{safe_ue_entity_folder('D01.PowerCore.01')}",
        "states": pc_state_objs,
    }
    pc_path = DATA_ENTITIES_DIR / "d01_power_core_01.json"
    _atomic_write_json(pc_path, pc_entity)
    report["entities"].append(pc_entity["entity_id"])

    # 2. 3 separate modular sky-catwalk entities (world_var omitted per schema fix!)
    catwalk_specs = [
        ("D01.SkyCatwalkStraight.01", "Sky Catwalk Straight", "raw_sky_catwalk_straight.glb",
         "sky_catwalk_straight.glb", "raw_sky_catwalk_straight.png", "sky_catwalk_straight.png", 6.0),
        ("D01.SkyCatwalkCorner.01", "Sky Catwalk Corner", "raw_sky_catwalk_corner.glb",
         "sky_catwalk_corner.glb", "raw_sky_catwalk_corner.png", "sky_catwalk_corner.png", 4.0),
        ("D01.SkyCatwalkRamp.01", "Sky Catwalk Ramp", "raw_sky_catwalk_ramp.glb",
         "sky_catwalk_ramp.glb", "raw_sky_catwalk_ramp.png", "sky_catwalk_ramp.png", 6.0),
    ]
    for entity_id, display_name, raw_glb, out_glb, raw_png, out_png, max_dim in catwalk_specs:
        mesh_stats = run_blender_normalize(
            INBOX_DIR / raw_glb,
            ASSETS_MESHES_DIR / out_glb,
            target_max_dim=max_dim,
            tri_budget=CATEGORY_TRI_BUDGETS["prop"],
            blender_exe=blender_exe,
        )
        report["meshes"].append(mesh_stats)

        tex_stats = crunch_texture(
            INBOX_DIR / raw_png,
            ASSETS_TEXTURES_DIR / out_png,
            size=texture_size,
            dither_strength=DEFAULT_DITHER_STRENGTH,
        )
        report["textures"].append(tex_stats)

        slug = slugify_entity_id(entity_id)
        entity_doc = {
            "schema_type": "entity",
            "schema_version": "1.0.0",
            "entity_id": entity_id,
            "display_name": display_name,
            "district_id": "D01",
            "category": "prop",
            "master_material": MASTER_MATERIAL_CONST,
            "ue_asset_path": f"/Game/Entities/{safe_ue_entity_folder(entity_id)}",
            "states": {
                "Intact_0": {
                    "state_value": 0,
                    "label": "Intact",
                    "mesh": f"assets/meshes/{out_glb}",
                    "texture": f"assets/textures/{out_png}",
                    "visible": True,
                    "collision": True,
                    "material_params": {"RoughnessValue": 0.85, "EmissiveStrength": 0.0},
                },
                "Taken_1": {
                    "state_value": 1,
                    "label": "Taken",
                    "mesh": f"assets/meshes/{out_glb}",
                    "texture": f"assets/textures/{out_png}",
                    "visible": False,
                    "collision": False,
                    "material_params": {"RoughnessValue": 0.92, "EmissiveStrength": 0.0},
                },
                "Broken_2": {
                    "state_value": 2,
                    "label": "Broken",
                    "mesh": f"assets/meshes/{out_glb}",
                    "texture": f"assets/textures/{out_png}",
                    "visible": True,
                    "collision": True,
                    "material_params": {"RoughnessValue": 0.95, "EmissiveStrength": 0.15},
                    "vfx_cue": "rust_dust",
                },
            },
            "tags": ["modular", "sky_catwalk"],
        }
        _atomic_write_json(DATA_ENTITIES_DIR / f"{slug}.json", entity_doc)
        report["entities"].append(entity_id)

    # Validate entire data/ tree immediately after ingest
    errors, counts = validate_data_dir(DATA_DIR)
    if errors:
        raise RuntimeError("Post-ingest validation failed:\n" + "\n".join(errors))
    report["validation"] = {"ok": True, "counts": counts}

    # Persist local ingest stats under gitignored logs/
    logs_dir = REPO_ROOT / "logs"
    logs_dir.mkdir(parents=True, exist_ok=True)
    _atomic_write_json(logs_dir / "ingest_report.json", report)
    return report


def ingest_phase3_batch(
    blender_exe: str | None = None,
    texture_size: int = DEFAULT_TEXTURE_SIZE,
) -> dict[str, Any]:
    """Ingest the 3 remaining D01/D12 vertical-slice entities from inbox/."""
    report: dict[str, Any] = {"meshes": [], "textures": [], "entities": []}

    specs = [
        (
            "D01.Watchtower.02", "d01_watchtower_02.json", "D01 Watchtower 02", "D01", "AC",
            "structure", 6.5, CATEGORY_TRI_BUDGETS["structure"],
            [
                ("Intact_0", 0, "Intact", "raw_d01_watchtower_02_intact.glb", "d01_watchtower_02_intact.glb",
                 "raw_d01_watchtower_02_intact.png", "d01_watchtower_02_intact.png", None, None,
                 {"RoughnessValue": 0.85, "EmissiveStrength": 0.0}, None, True),
                ("Taken_1", 1, "Sabotaged", "raw_d01_watchtower_02_sabotaged.glb", "d01_watchtower_02_sabotaged.glb",
                 "raw_d01_watchtower_02_sabotaged.png", "d01_watchtower_02_sabotaged.png", None, None,
                 {"RoughnessValue": 0.92, "EmissiveStrength": 0.0}, "smoke_plume", True),
                ("Broken_2", 2, "Rewired", "raw_d01_watchtower_02_rewired.glb", "d01_watchtower_02_rewired.glb",
                 "raw_d01_watchtower_02_rewired.png", "d01_watchtower_02_rewired.png",
                 "raw_d01_watchtower_02_rewired_emissive.png", "d01_watchtower_02_rewired_emissive.png",
                 {"EmissiveStrength": 1.8}, None, True),
            ],
        ),
        (
            "D12.SkyGate.01", "d12_skygate_01.json", "D12 Sky Gate", "D12", "LA",
            "gate", 5.5, CATEGORY_TRI_BUDGETS["gate"],
            [
                ("Intact_0", 0, "Powered_Shut", "raw_d12_skygate_01_shut.glb", "d12_skygate_01_shut.glb",
                 "raw_d12_skygate_01_shut.png", "d12_skygate_01_shut.png", None, None,
                 {"RoughnessValue": 0.82, "EmissiveStrength": 0.2}, None, True),
                ("Taken_1", 1, "Forced_Open", "raw_d12_skygate_01_open.glb", "d12_skygate_01_open.glb",
                 "raw_d12_skygate_01_open.png", "d12_skygate_01_open.png", None, None,
                 {"RoughnessValue": 0.85, "EmissiveStrength": 0.0}, None, False),
                ("Broken_2", 2, "Sealed_Forever", "raw_d12_skygate_01_sealed.glb", "d12_skygate_01_sealed.glb",
                 "raw_d12_skygate_01_sealed.png", "d12_skygate_01_sealed.png", None, None,
                 {"RoughnessValue": 0.94, "EmissiveStrength": 0.4}, None, True),
            ],
        ),
        (
            "D12.AriaRescue", "d12_aria_rescue.json", "Aria (D12 Rescue)", "D12", "SV",
            "npc", 1.8, CATEGORY_TRI_BUDGETS["npc"],
            [
                ("Intact_0", 0, "Pending", "raw_d12_aria_pending.glb", "d12_aria_pending.glb",
                 "raw_d12_aria_pending.png", "d12_aria_pending.png", None, None,
                 {"RoughnessValue": 0.78, "EmissiveStrength": 0.0}, None, True),
                ("Taken_1", 1, "Saved_In_Time", "raw_d12_aria_saved.glb", "d12_aria_saved.glb",
                 "raw_d12_aria_saved.png", "d12_aria_saved.png", None, None,
                 {"RoughnessValue": 0.75, "EmissiveStrength": 0.2}, None, True),
                ("Broken_2", 2, "Lost_Expired", "raw_d12_aria_fallen_beacon.glb", "d12_aria_fallen_beacon.glb",
                 "raw_d12_aria_fallen_beacon.png", "d12_aria_fallen_beacon.png",
                 "raw_d12_aria_fallen_beacon_emissive.png", "d12_aria_fallen_beacon_emissive.png",
                 {"EmissiveStrength": 2.2}, "fallen_beacon_pulse", False),
            ],
        ),
    ]

    for entity_id, filename, display_name, district_id, world_var, category, max_dim, tri_budget, state_list in specs:
        state_objs: dict[str, Any] = {}
        for (
            slot_name, state_val, label, raw_glb, out_glb, raw_png, out_png,
            raw_em, out_em, mat_params, vfx_cue, collision
        ) in state_list:
            mesh_stats = run_blender_normalize(
                INBOX_DIR / raw_glb,
                ASSETS_MESHES_DIR / out_glb,
                target_max_dim=max_dim,
                tri_budget=tri_budget,
                blender_exe=blender_exe,
            )
            report["meshes"].append(mesh_stats)

            tex_stats = crunch_texture(
                INBOX_DIR / raw_png,
                ASSETS_TEXTURES_DIR / out_png,
                size=texture_size,
                dither_strength=DEFAULT_DITHER_STRENGTH,
            )
            report["textures"].append(tex_stats)

            textures_list = [f"assets/textures/{out_png}"]
            if raw_em and out_em and (INBOX_DIR / raw_em).exists():
                em_stats = crunch_texture(
                    INBOX_DIR / raw_em,
                    ASSETS_TEXTURES_DIR / out_em,
                    size=128,
                    dither_strength=0.04,
                )
                report["textures"].append(em_stats)
                textures_list.append(f"assets/textures/{out_em}")

            slot_obj: dict[str, Any] = {
                "state_value": state_val,
                "label": label,
                "mesh": f"assets/meshes/{out_glb}",
                "texture": f"assets/textures/{out_png}",
                "visible": True,
                "collision": collision,
                "material_params": mat_params,
            }
            if len(textures_list) > 1:
                slot_obj["textures"] = textures_list
            if vfx_cue:
                slot_obj["vfx_cue"] = vfx_cue
            state_objs[slot_name] = slot_obj

        entity_doc = {
            "schema_type": "entity",
            "schema_version": "1.0.0",
            "entity_id": entity_id,
            "display_name": display_name,
            "district_id": district_id,
            "world_var": world_var,
            "category": category,
            "master_material": MASTER_MATERIAL_CONST,
            "ue_asset_path": f"/Game/Entities/{safe_ue_entity_folder(entity_id)}",
            "states": state_objs,
        }
        _atomic_write_json(DATA_ENTITIES_DIR / filename, entity_doc)
        report["entities"].append(entity_id)

    errors, counts = validate_data_dir(DATA_DIR)
    if errors:
        raise RuntimeError("Post-ingest validation failed:\n" + "\n".join(errors))
    report["validation"] = {"ok": True, "counts": counts}

    logs_dir = REPO_ROOT / "logs"
    logs_dir.mkdir(parents=True, exist_ok=True)
    _atomic_write_json(logs_dir / "ingest_report_phase3.json", report)
    return report


def ingest_single_inbox_drop(
    filename: str,
    target_max_dim: float = 2.4,
    tri_budget: int = 600,
    texture_size: int = DEFAULT_TEXTURE_SIZE,
    blender_exe: str | None = None,
    audio_role: str = "voice",
) -> dict[str, Any]:
    """Ingest a single raw .glb/.fbx, .png, or audio file from inbox/ into assets/."""
    if Path(filename).name != filename:
        raise ValueError("Invalid filename (must be a bare filename inside inbox/)")
    src = _assert_inside(INBOX_DIR / filename, INBOX_DIR)
    if not src.exists():
        raise FileNotFoundError(f"File not found in inbox/: {filename}")

    ext = src.suffix.lower()
    stem = SAFE_SLUG_RE.sub("_", src.stem.lower()).strip("_")
    if stem.startswith("raw_"):
        stem = stem[4:]

    if ext in AUDIO_EXTS:
        return ingest_audio_drop(filename, role=audio_role)

    if ext in (".glb", ".gltf", ".fbx"):
        dst = _assert_inside(ASSETS_MESHES_DIR / f"{stem}.glb", ASSETS_MESHES_DIR)
        crunched_textures: list[dict[str, Any]] = []
        with tempfile.TemporaryDirectory() as tmp_dir:
            stats = run_blender_normalize(
                src, dst, target_max_dim, tri_budget, blender_exe,
                extract_textures_dir=Path(tmp_dir),
            )
            for item in stats.get("extracted_textures") or []:
                raw_tex = Path(str(item.get("raw_path", "")))
                role = str(item.get("role", "albedo"))
                if raw_tex.exists():
                    out_name = f"{stem}.png" if role == "albedo" else f"{stem}_emissive.png"
                    tex_dst = _assert_inside(ASSETS_TEXTURES_DIR / out_name, ASSETS_TEXTURES_DIR)
                    tex_sz = 128 if role == "emissive" else texture_size
                    dither = 0.04 if role == "emissive" else DEFAULT_DITHER_STRENGTH
                    t_stats = crunch_texture(raw_tex, tex_dst, size=tex_sz, dither_strength=dither)
                    t_bytes = tex_dst.read_bytes()
                    upsert_assets_manifest(DATA_ASSETS_MANIFEST_PATH, {
                        "asset_id": f"textures.{tex_dst.stem}",
                        "kind": "texture",
                        "storage_mode": "repo_lfs",
                        "repo_path": f"assets/textures/{tex_dst.name}",
                        "sha256": hashlib.sha256(t_bytes).hexdigest(),
                        "bytes": len(t_bytes),
                        "tags": ["embedded_extract", role],
                    })
                    crunched_textures.append({"role": role, "output": f"assets/textures/{tex_dst.name}", "stats": t_stats})
        m_bytes = dst.read_bytes()
        upsert_assets_manifest(DATA_ASSETS_MANIFEST_PATH, {
            "asset_id": f"meshes.{dst.stem}",
            "kind": "mesh",
            "storage_mode": "repo_lfs",
            "repo_path": f"assets/meshes/{dst.name}",
            "sha256": hashlib.sha256(m_bytes).hexdigest(),
            "bytes": len(m_bytes),
            "tags": ["ingest_drop"],
        })
        return {"kind": "mesh", "output": f"assets/meshes/{dst.name}", "stats": stats, "extracted_textures": crunched_textures}
    if ext == ".png":
        dst = _assert_inside(ASSETS_TEXTURES_DIR / f"{stem}.png", ASSETS_TEXTURES_DIR)
        stats = crunch_texture(src, dst, size=texture_size, dither_strength=DEFAULT_DITHER_STRENGTH)
        return {"kind": "texture", "output": f"assets/textures/{dst.name}", "stats": stats}
    raise ValueError(f"Unsupported inbox file type: {ext}")
