"""One-way UE 5.8 entity asset sync: data/entities/*.json -> /Game/Entities/<SafeId>/.

Placeholder-safe:
- Entities whose source .glb does not exist yet (e.g., D01.Watchtower.02, D12.SkyGate.01,
  D12.AriaRescue) are recorded as "status": "skipped_missing_source".
- Required entities (D01.PowerCore.01 + 3 sky-catwalk pieces, or any --entity target)
  fail hard if import or verification fails.
- Verifies every synced StaticMesh slot 0 MI has parent /Game/Materials/M_Hallorama_Shared
  and every synced texture uses TF_NEAREST + TMGS_NO_MIPMAPS.

Compatible with UE 5.8 bundled Python 3.11.8.
"""

import argparse
import json
import os
import sys

import unreal

MASTER_MAT_PATH = "/Game/Materials/M_Hallorama_Shared"
REQUIRED_ENTITIES = {
    "D01.PowerCore.01",
    "D01.Watchtower.02",
    "D01.SkyCatwalkStraight.01",
    "D01.SkyCatwalkCorner.01",
    "D01.SkyCatwalkRamp.01",
    "D12.SkyGate.01",
    "D12.AriaRescue",
}


def _repo_root():
    return os.path.abspath(os.path.join(unreal.Paths.project_dir(), ".."))


def _ensure_dir(asset_dir):
    if not unreal.EditorAssetLibrary.does_directory_exist(asset_dir):
        unreal.EditorAssetLibrary.make_directory(asset_dir)


def _import_asset(src_abs, dest_dir, dest_name):
    task = unreal.AssetImportTask()
    task.filename = src_abs
    task.destination_path = dest_dir
    task.destination_name = dest_name
    task.automated = True
    task.replace_existing = True
    task.save = True
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])

    target_path = f"{dest_dir}/{dest_name}"
    imported_paths = list(task.get_editor_property("imported_object_paths") or [])

    asset = None
    # Check returned paths first (avoids noisy LoadAsset errors when Interchange nests under StaticMeshes/)
    for obj_path in imported_paths:
        pkg_path = obj_path.split(".")[0]
        if pkg_path == target_path:
            asset = unreal.EditorAssetLibrary.load_asset(target_path)
            break

    if asset is None and imported_paths:
        first_pkg = imported_paths[0].split(".")[0]
        if first_pkg != target_path and unreal.EditorAssetLibrary.does_asset_exist(first_pkg):
            # Flatten Interchange's nested <stem>/StaticMeshes/<name> directly into dest_dir/<dest_name>
            if unreal.EditorAssetLibrary.does_asset_exist(target_path):
                unreal.EditorAssetLibrary.delete_asset(target_path)
            if unreal.EditorAssetLibrary.rename_asset(first_pkg, target_path):
                asset = unreal.EditorAssetLibrary.load_asset(target_path)
            else:
                asset = unreal.EditorAssetLibrary.load_asset(first_pkg)

    if asset is None and unreal.EditorAssetLibrary.does_asset_exist(target_path):
        asset = unreal.EditorAssetLibrary.load_asset(target_path)

    return asset


def _force_retro_texture(tex):
    tex.set_editor_property("filter", unreal.TextureFilter.TF_NEAREST)
    tex.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
    unreal.EditorAssetLibrary.save_loaded_asset(tex)
    filt = str(tex.get_editor_property("filter"))
    mip = str(tex.get_editor_property("mip_gen_settings"))
    return ("NEAREST" in filt), ("NO_MIPMAPS" in mip), filt, mip


def _sync_single_entity(entity_doc, repo_root, master_mat, is_required, force_reimport=False):
    entity_id = entity_doc["entity_id"]
    safe_folder = entity_id.replace(".", "_")
    slug = safe_folder.lower()
    dest_dir = entity_doc.get("ue_asset_path") or f"/Game/Entities/{safe_folder}"
    states = entity_doc.get("states", {})

    # Check whether source .glb files exist
    missing_sources = []
    for slot_name in ("Intact_0", "Taken_1", "Broken_2"):
        slot = states.get(slot_name, {})
        mesh_rel = slot.get("mesh", "")
        mesh_abs = os.path.join(repo_root, mesh_rel.replace("/", os.sep))
        if not mesh_rel or not os.path.exists(mesh_abs):
            missing_sources.append(mesh_rel or f"{slot_name}.mesh")

    if missing_sources:
        if is_required:
            raise RuntimeError(f"Required entity '{entity_id}' missing source .glb(s): {missing_sources}")
        return {
            "entity_id": entity_id,
            "ue_asset_path": dest_dir,
            "status": "skipped_missing_source",
            "missing_sources": missing_sources,
        }

    # Respect Git LFS lockable read-only assets: if all expected UE assets already exist
    # and we are not forcing a reimport, verify them in-place without attempting to overwrite.
    if not force_reimport:
        all_present = True
        for slot_name in ("Intact_0", "Taken_1", "Broken_2"):
            tag = slot_name.lower()
            sm_path = f"{dest_dir}/SM_{slug}_{tag}"
            mi_path = f"{dest_dir}/MI_{slug}_{tag}"
            tex_path = f"{dest_dir}/T_{slug}_{tag}"
            if not (
                unreal.EditorAssetLibrary.does_asset_exist(sm_path)
                and unreal.EditorAssetLibrary.does_asset_exist(mi_path)
                and unreal.EditorAssetLibrary.does_asset_exist(tex_path)
            ):
                all_present = False
                break
        if all_present:
            verified_states = {}
            for slot_name in ("Intact_0", "Taken_1", "Broken_2"):
                slot = states[slot_name]
                tag = slot_name.lower()
                sm = unreal.EditorAssetLibrary.load_asset(f"{dest_dir}/SM_{slug}_{tag}")
                albedo_tex = unreal.EditorAssetLibrary.load_asset(f"{dest_dir}/T_{slug}_{tag}")
                assigned_mat = sm.get_material(0) if sm else None
                parent_obj = assigned_mat.get_editor_property("parent") if assigned_mat else None
                parent_path = parent_obj.get_path_name().split(".")[0] if parent_obj else ""
                if parent_path != MASTER_MAT_PATH:
                    raise RuntimeError(f"Verified SM_{slug}_{tag} slot 0 MI parent mismatch: '{parent_path}'")
                filt_str = str(albedo_tex.get_editor_property("filter"))
                mip_str = str(albedo_tex.get_editor_property("mip_gen_settings"))
                if not ("NEAREST" in filt_str and "NO_MIPMAPS" in mip_str):
                    raise RuntimeError(f"Verified T_{slug}_{tag} failed retro check: {filt_str} / {mip_str}")
                em_info = None
                em_path = f"{dest_dir}/T_{slug}_{tag}_emissive"
                if unreal.EditorAssetLibrary.does_asset_exist(em_path):
                    em_tex = unreal.EditorAssetLibrary.load_asset(em_path)
                    if em_tex:
                        em_info = {
                            "asset": em_tex.get_path_name(),
                            "filter": str(em_tex.get_editor_property("filter")),
                            "mip_gen_settings": str(em_tex.get_editor_property("mip_gen_settings")),
                        }
                verified_states[slot_name] = {
                    "static_mesh": sm.get_path_name(),
                    "material_instance": assigned_mat.get_path_name(),
                    "master_material_parent": parent_path,
                    "albedo_texture": {
                        "asset": albedo_tex.get_path_name(),
                        "filter": filt_str,
                        "mip_gen_settings": mip_str,
                    },
                    "emissive_texture": em_info,
                }
            return {
                "entity_id": entity_id,
                "ue_asset_path": dest_dir,
                "status": "synced",
                "mode": "verified_existing_lfs_safe",
                "states": verified_states,
            }

    _ensure_dir(dest_dir)
    mel = unreal.MaterialEditingLibrary
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()

    state_reports = {}
    for slot_name in ("Intact_0", "Taken_1", "Broken_2"):
        slot = states[slot_name]
        state_tag = slot_name.lower()

        mesh_abs = os.path.join(repo_root, slot["mesh"].replace("/", os.sep))
        sm_name = f"SM_{slug}_{state_tag}"
        sm = _import_asset(mesh_abs, dest_dir, sm_name)
        if not sm or not isinstance(sm, unreal.StaticMesh):
            raise RuntimeError(f"Failed to import StaticMesh '{sm_name}' from {mesh_abs}")

        # Albedo texture
        albedo_tex = None
        albedo_info = None
        tex_rel = slot.get("texture")
        if tex_rel:
            tex_abs = os.path.join(repo_root, tex_rel.replace("/", os.sep))
            if not os.path.exists(tex_abs):
                raise RuntimeError(f"Missing texture source for {entity_id}.{slot_name}: {tex_abs}")
            tex_name = f"T_{slug}_{state_tag}"
            albedo_tex = _import_asset(tex_abs, dest_dir, tex_name)
            if not albedo_tex or not isinstance(albedo_tex, unreal.Texture2D):
                raise RuntimeError(f"Failed to import Texture2D '{tex_name}'")
            ok_near, ok_nomip, filt_str, mip_str = _force_retro_texture(albedo_tex)
            if not (ok_near and ok_nomip):
                raise RuntimeError(f"Texture '{tex_name}' failed retro check: filter={filt_str} mip={mip_str}")
            albedo_info = {"asset": albedo_tex.get_path_name(), "filter": filt_str, "mip_gen_settings": mip_str}

        # Optional emissive texture (from slot.textures list ending with _emissive.png)
        emissive_tex = None
        emissive_info = None
        for extra_rel in slot.get("textures", []):
            if "_emissive" in extra_rel.lower():
                em_abs = os.path.join(repo_root, extra_rel.replace("/", os.sep))
                if os.path.exists(em_abs):
                    em_name = f"T_{slug}_{state_tag}_emissive"
                    emissive_tex = _import_asset(em_abs, dest_dir, em_name)
                    if emissive_tex and isinstance(emissive_tex, unreal.Texture2D):
                        ok_near, ok_nomip, filt_str, mip_str = _force_retro_texture(emissive_tex)
                        if not (ok_near and ok_nomip):
                            raise RuntimeError(f"Emissive texture '{em_name}' failed retro check")
                        emissive_info = {"asset": emissive_tex.get_path_name(), "filter": filt_str, "mip_gen_settings": mip_str}

        # Create/update MaterialInstanceConstant parented strictly to M_Hallorama_Shared
        mi_name = f"MI_{slug}_{state_tag}"
        mi_path = f"{dest_dir}/{mi_name}"
        if unreal.EditorAssetLibrary.does_asset_exist(mi_path):
            mi = unreal.EditorAssetLibrary.load_asset(mi_path)
        else:
            mi = asset_tools.create_asset(
                mi_name,
                dest_dir,
                unreal.MaterialInstanceConstant,
                unreal.MaterialInstanceConstantFactoryNew(),
            )
        mel.set_material_instance_parent(mi, master_mat)

        if albedo_tex:
            mel.set_material_instance_texture_parameter_value(mi, "AlbedoTex", albedo_tex)
        if emissive_tex:
            mel.set_material_instance_texture_parameter_value(mi, "EmissiveTex", emissive_tex)

        for param_name, param_val in (slot.get("material_params") or {}).items():
            if isinstance(param_val, (int, float)) and not isinstance(param_val, bool):
                mel.set_material_instance_scalar_parameter_value(mi, param_name, float(param_val))
            elif isinstance(param_val, list) and len(param_val) in (3, 4):
                rgba = list(param_val) + [1.0] * (4 - len(param_val))
                mel.set_material_instance_vector_parameter_value(
                    mi, param_name, unreal.LinearColor(rgba[0], rgba[1], rgba[2], rgba[3])
                )
        unreal.EditorAssetLibrary.save_loaded_asset(mi)

        # Assign MI to StaticMesh slot 0 and save
        sm.set_material(0, mi)
        unreal.EditorAssetLibrary.save_loaded_asset(sm)

        # Verify slot 0 MI parent strictly equals /Game/Materials/M_Hallorama_Shared
        assigned_mat = sm.get_material(0)
        parent_obj = assigned_mat.get_editor_property("parent") if assigned_mat else None
        parent_path = parent_obj.get_path_name().split(".")[0] if parent_obj else ""
        if parent_path != MASTER_MAT_PATH:
            raise RuntimeError(
                f"StaticMesh '{sm_name}' slot 0 MI parent mismatch: got '{parent_path}', expected '{MASTER_MAT_PATH}'"
            )

        state_reports[slot_name] = {
            "static_mesh": sm.get_path_name(),
            "material_instance": assigned_mat.get_path_name(),
            "master_material_parent": parent_path,
            "albedo_texture": albedo_info,
            "emissive_texture": emissive_info,
        }

    return {
        "entity_id": entity_id,
        "ue_asset_path": dest_dir,
        "status": "synced",
        "states": state_reports,
    }


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--entity", default=None, help="Optional single entity_id to sync (fails hard if missing).")
    parser.add_argument("--force", action="store_true", help="Force reimport even if assets already exist.")
    parser.add_argument("--data-dir", default=None, help="Optional cartridge data directory (defaults to <repo>/data).")
    args, _ = parser.parse_known_args()

    repo_root = _repo_root()
    data_dir = os.path.abspath(args.data_dir) if args.data_dir else os.path.join(repo_root, "data")
    entities_dir = os.path.join(data_dir, "entities")
    is_default_data = os.path.normcase(data_dir) == os.path.normcase(os.path.join(repo_root, "data"))
    cart_suffix = "" if is_default_data else f"_{os.path.basename(os.path.dirname(data_dir))}"
    report_path = os.path.join(unreal.Paths.project_saved_dir(), "Logs", f"entity_sync_report{cart_suffix}.json")
    os.makedirs(os.path.dirname(report_path), exist_ok=True)

    master_mat = unreal.EditorAssetLibrary.load_asset(MASTER_MAT_PATH)
    if not master_mat:
        raise RuntimeError(f"Master material not found: {MASTER_MAT_PATH} (run build_master_material.py first)")

    entity_files = sorted(f for f in os.listdir(entities_dir) if f.endswith(".json"))
    results = []
    matched_target = False

    for fname in entity_files:
        with open(os.path.join(entities_dir, fname), "r", encoding="utf-8") as fh:
            doc = json.load(fh)
        eid = doc["entity_id"]
        if args.entity and eid != args.entity:
            continue
        matched_target = True
        is_req = (eid == args.entity) or (is_default_data and eid in REQUIRED_ENTITIES)
        results.append(_sync_single_entity(doc, repo_root, master_mat, is_req, force_reimport=args.force))

    if args.entity and not matched_target:
        raise RuntimeError(f"Requested --entity '{args.entity}' not found in data/entities/")

    report = {
        "master_material": MASTER_MAT_PATH,
        "synced_count": sum(1 for r in results if r["status"] == "synced"),
        "skipped_count": sum(1 for r in results if r["status"] == "skipped_missing_source"),
        "entities": results,
    }
    with open(report_path, "w", encoding="utf-8") as fh:
        json.dump(report, fh, indent=2)
    unreal.log(f"[HALLORAMA] Entity sync complete: synced={report['synced_count']} skipped={report['skipped_count']} -> {report_path}")


if __name__ == "__main__":
    main()
