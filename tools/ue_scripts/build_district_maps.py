"""Build/verify OFPA floating sky district maps from data/districts/*.json.

LFS-lock-safe: skips read-only locked maps (`skipped_locked_readonly`) and, unless
`--force-overwrite` is passed, skips already-built maps that have an existing
`__ExternalActors__/Maps/<MapName>/` folder (`skipped_existing`).

Usage (UE 5.8 headless Python 3.11.8):
    UnrealEditor-Cmd.exe HalloramaProto.uproject -ExecutePythonScript=build_district_maps.py -- --all
    UnrealEditor-Cmd.exe HalloramaProto.uproject -ExecutePythonScript=build_district_maps.py -- --districts D01 D12 --force-overwrite
"""

import argparse
import json
import math
import os
import stat
import sys

import unreal

DEFAULT_PLACEMENTS = {
    "D01": [
        ("D01.PowerCore.01", (250, 0, 0)),
        ("D01.Watchtower.02", (-350, 500, 0)),
        ("D01.SkyCatwalkStraight.01", (0, 800, 180)),
        ("D01.SkyCatwalkCorner.01", (500, 800, 180)),
        ("D01.SkyCatwalkRamp.01", (-500, 800, 80)),
    ],
    "D12": [
        ("D12.SkyGate.01", (400, 0, 0)),
        ("D12.AriaRescue", (750, 0, 0)),
    ],
}

# Explicit PlayerStart spawn/look-at overrides so districts open framed on-deck.
DEFAULT_PLAYER_STARTS = {
    "D01": (unreal.Vector(-150, -350, 110), unreal.Vector(50, 200, 60)),
    "D12": (unreal.Vector(-150, 0, 110), unreal.Vector(500, 0, 60)),
}

# Sky-Warp pad placements for the vertical slice districts.
DEFAULT_WARP_PADS = {
    "D01": [(unreal.Vector(0, -260, 0), "D12", "Sky-Warp to Spire")],
    "D12": [(unreal.Vector(-180, -240, 0), "D01", "Sky-Warp to Foundry")],
}


def _repo_root():
    return os.path.abspath(os.path.join(unreal.Paths.project_dir(), ".."))


def _load_or_none(path):
    return unreal.EditorAssetLibrary.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None


def _hex_to_linear(hex_str):
    h = hex_str.lstrip("#")
    if len(h) != 6:
        return unreal.LinearColor(0.25, 0.3, 0.38, 1.0)
    r = int(h[0:2], 16) / 255.0
    g = int(h[2:4], 16) / 255.0
    b = int(h[4:6], 16) / 255.0
    return unreal.LinearColor(r ** 2.2, g ** 2.2, b ** 2.2, 1.0)


def _look_at_rotator(origin, target):
    dx = float(target.x - origin.x)
    dy = float(target.y - origin.y)
    dz = float(target.z - origin.z)
    horiz = math.sqrt(dx * dx + dy * dy)
    yaw = math.degrees(math.atan2(dy, dx))
    pitch = math.degrees(math.atan2(dz, max(horiz, 1e-4)))
    return unreal.Rotator(roll=0.0, pitch=pitch, yaw=yaw)


def _map_disk_paths(repo_root, map_path):
    rel_parts = map_path.removeprefix("/Game/").split("/")
    umap_disk = os.path.join(repo_root, "game", "Content", *rel_parts) + ".umap"
    ext_dir = os.path.join(repo_root, "game", "Content", "__ExternalActors__", *rel_parts)
    return umap_disk, ext_dir


def _count_files(directory):
    total = 0
    if not os.path.isdir(directory):
        return 0
    for _, _, files in os.walk(directory):
        total += len(files)
    return total


def _default_placements_for(dist_doc, placement_boxes_for_district=None):
    did = dist_doc["district_id"]
    if placement_boxes_for_district:
        repo_scripts = os.path.dirname(os.path.abspath(__file__))
        if repo_scripts not in sys.path:
            sys.path.insert(0, repo_scripts)
        from placement_math import expand_placement_box
        expanded = []
        for pb in placement_boxes_for_district:
            for item in expand_placement_box(pb):
                eid = item.get("entity_id")
                if eid:
                    lx, ly, lz = item["location"]
                    expanded.append((eid, unreal.Vector(float(lx), float(ly), float(lz))))
        if expanded:
            return expanded
    if did in DEFAULT_PLACEMENTS:
        return [(eid, unreal.Vector(float(x), float(y), float(z))) for eid, (x, y, z) in DEFAULT_PLACEMENTS[did]]
    ent_ids = list(dist_doc.get("entities") or [])
    placements = []
    radius = 450.0
    for idx, eid in enumerate(ent_ids):
        angle = (2.0 * math.pi * idx) / max(1, len(ent_ids))
        x = round(math.cos(angle) * radius, 1)
        y = round(math.sin(angle) * radius, 1)
        z = 120.0 if "Catwalk" in eid else 0.0
        placements.append((eid, unreal.Vector(x, y, z)))
    return placements


def _spawn_entity_actor(actor_sub, entity_doc, loc):
    eid = entity_doc["entity_id"]
    safe_folder = eid.replace(".", "_")
    slug = safe_folder.lower()
    base_path = entity_doc.get("ue_asset_path") or f"/Game/Entities/{safe_folder}"
    world_var = entity_doc.get("world_var", "")

    # Phase 8: spawn AHalloramaNPCCharacter automatically when entity declares behavior_id
    if entity_doc.get("behavior_id") and hasattr(unreal, "HalloramaNPCCharacter"):
        npc = actor_sub.spawn_actor_from_class(unreal.HalloramaNPCCharacter, loc)
        if not npc:
            raise RuntimeError(f"Failed spawning AHalloramaNPCCharacter for {eid}")
        npc.set_actor_label(safe_folder)
        npc.set_editor_property("entity_id", eid)
        npc.set_editor_property("behavior_id", str(entity_doc["behavior_id"]))
        if entity_doc.get("dialogue_tree_id"):
            npc.set_editor_property("dialogue_tree_id", str(entity_doc["dialogue_tree_id"]))
        return npc

    act = actor_sub.spawn_actor_from_class(unreal.HalloramaEntityActor, loc)
    if not act:
        raise RuntimeError(f"Failed spawning AHalloramaEntityActor for {eid}")
    act.set_actor_label(safe_folder)
    act.set_editor_property("entity_id", eid)
    if world_var:
        act.set_editor_property("world_var_key", world_var)

    visuals = []
    intact_mesh = None
    intact_mat = None
    intact_vis = True
    intact_col = True
    for slot_key in ("Intact_0", "Taken_1", "Broken_2"):
        slot_doc = entity_doc["states"][slot_key]
        tag = slot_key.lower()
        sm_asset = _load_or_none(f"{base_path}/SM_{slug}_{tag}")
        mi_asset = _load_or_none(f"{base_path}/MI_{slug}_{tag}")
        vis = bool(slot_doc.get("visible", True))
        col = bool(slot_doc.get("collision", True))
        if slot_key == "Intact_0":
            intact_mesh = sm_asset
            intact_mat = mi_asset
            intact_vis = vis
            intact_col = col
        v = unreal.HalloramaEntityStateVisual()
        v.set_editor_property("mesh", sm_asset)
        v.set_editor_property("material", mi_asset)
        v.set_editor_property("visible", vis)
        v.set_editor_property("collision", col)
        visuals.append(v)
    act.set_editor_property("state_visuals", visuals)

    # Directly assign Intact_0 preview mesh & material on the StaticMeshComponent so
    # actors render immediately in the UE Editor viewport without waiting for BeginPlay().
    smc = act.get_component_by_class(unreal.StaticMeshComponent)
    if smc:
        if intact_mesh:
            smc.set_static_mesh(intact_mesh)
        if intact_mat:
            smc.set_material(0, intact_mat)
        smc.set_visibility(intact_vis, True)
        smc.set_collision_enabled(
            unreal.CollisionEnabled.QUERY_AND_PHYSICS if intact_col else unreal.CollisionEnabled.NO_COLLISION
        )
    interaction = entity_doc.get("interaction")
    if isinstance(interaction, dict) and hasattr(act, "get_interactable_component"):
        ic = act.get_interactable_component()
        if ic:
            ic.set_editor_property("interaction_enabled", True)
            ic.set_editor_property("interact_label", str(interaction.get("label", "Interact")))
            if interaction.get("target_var"):
                ic.set_editor_property("target_var_key", interaction["target_var"])
            if interaction.get("target_value") is not None:
                ic.set_editor_property("target_state_value", int(interaction["target_value"]))
            if interaction.get("emit_signal_id"):
                ic.set_editor_property("emit_signal_id", str(interaction["emit_signal_id"]))
            if interaction.get("trigger_cutscene_id"):
                ic.set_editor_property("trigger_cutscene_id", str(interaction["trigger_cutscene_id"]))
            if interaction.get("trigger_deadline_id"):
                ic.set_editor_property("trigger_deadline_id", str(interaction["trigger_deadline_id"]))
    else:
        try:
            act.configure_default_interaction()
        except Exception as exc:
            unreal.log_warning(f"[HALLORAMA] configure_default_interaction skipped on {eid}: {exc}")
    return act


def _spawn_warp_pad(actor_sub, district_id, loc, target_district_id, prompt_label):
    pad = actor_sub.spawn_actor_from_class(unreal.HalloramaWarpPadActor, loc)
    if not pad:
        raise RuntimeError(f"Failed spawning AHalloramaWarpPadActor in {district_id} -> {target_district_id}")
    pad.set_actor_label(f"{district_id}_WarpPad_To_{target_district_id}")
    pad.set_editor_property("target_district_id", target_district_id)
    pad.set_editor_property("prompt_label", prompt_label)
    try:
        pad.sync_pad_config()
    except Exception as exc:
        unreal.log_warning(f"[HALLORAMA] sync_pad_config warning on {district_id} pad: {exc}")
    return pad


def _build_or_skip_district(repo_root, dist_doc, entities_by_id, placement_boxes=None, force_overwrite=False):
    did = dist_doc["district_id"]
    map_path = dist_doc["ue_map_path"]
    umap_disk, ext_dir = _map_disk_paths(repo_root, map_path)

    if os.path.exists(umap_disk) and not os.access(umap_disk, os.W_OK) and not force_overwrite:
        exists_in_reg = unreal.EditorAssetLibrary.does_asset_exist(map_path)
        ext_count = _count_files(ext_dir)
        unreal.log(f"[HALLORAMA] skipped_locked_readonly {map_path} (exists={exists_in_reg}, ext_actors={ext_count})")
        return {"district_id": did, "map_path": map_path, "status": "skipped_locked_readonly", "external_actors": ext_count}

    if os.path.exists(umap_disk) and _count_files(ext_dir) > 0 and not force_overwrite:
        exists_in_reg = unreal.EditorAssetLibrary.does_asset_exist(map_path)
        ext_count = _count_files(ext_dir)
        unreal.log(f"[HALLORAMA] skipped_existing {map_path} (exists={exists_in_reg}, ext_actors={ext_count})")
        return {"district_id": did, "map_path": map_path, "status": "skipped_existing", "external_actors": ext_count}

    map_dir = map_path.rsplit("/", 1)[0]
    if not unreal.EditorAssetLibrary.does_directory_exist(map_dir):
        unreal.EditorAssetLibrary.make_directory(map_dir)

    level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    editor_sub = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)

    if os.path.exists(umap_disk) and force_overwrite:
        # Clear local read-only bit on explicitly forced rebuilds (Git LFS lockable files).
        if not os.access(umap_disk, os.W_OK):
            os.chmod(umap_disk, stat.S_IWRITE | stat.S_IREAD)
        if os.path.isdir(ext_dir):
            for root_d, _, files in os.walk(ext_dir):
                for fn in files:
                    fp = os.path.join(root_d, fn)
                    if not os.access(fp, os.W_OK):
                        os.chmod(fp, stat.S_IWRITE | stat.S_IREAD)
        if not level_sub.load_level(map_path):
            raise RuntimeError(f"Failed loading existing level {map_path} for --force-overwrite")
        for existing in list(actor_sub.get_all_level_actors()):
            cls_name = existing.get_class().get_name()
            if cls_name in ("WorldSettings", "DefaultPhysicsVolume", "Brush"):
                continue
            actor_sub.destroy_actor(existing)
    else:
        if not level_sub.new_level(map_path):
            raise RuntimeError(f"Failed creating level {map_path}")

    world = editor_sub.get_editor_world()
    if not unreal.HalloramaEditorMapUtils.set_level_use_external_actors(world, True):
        raise RuntimeError(f"Failed enabling OFPA on {map_path}")

    # Assign AHalloramaGameMode via WorldSettings so Play-In-Editor spawns the playable slice directly.
    try:
        ws = world.get_world_settings()
        if ws and hasattr(unreal, "HalloramaGameMode"):
            gm_cls = unreal.HalloramaGameMode.static_class() if hasattr(unreal.HalloramaGameMode, "static_class") else unreal.HalloramaGameMode
            ws.set_editor_property("default_game_mode", gm_cls)
    except Exception as exc:
        unreal.log_warning(f"[HALLORAMA] Could not set default_game_mode on {map_path}: {exc}")

    atm = dist_doc["atmosphere"]

    # NOTE: UE Python Rotator positional args are (roll, pitch, yaw) — always use keywords!
    # Pitch -42° shines DOWN onto the deck (positive pitch shines UP from below the horizon).
    sun_rot = unreal.Rotator(roll=0.0, pitch=-42.0, yaw=30.0)
    sun = actor_sub.spawn_actor_from_class(unreal.DirectionalLight, unreal.Vector(0, 0, 800), sun_rot)
    if sun:
        sun.set_actor_label(f"{did}_Sun")
        sun_comp = sun.get_component_by_class(unreal.DirectionalLightComponent)
        if sun_comp:
            sun_comp.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE)
            sun_intensity = max(6.0, 6.0 * float(atm.get("ambient_intensity", 1.0)) + 2.5)
            sun_comp.set_editor_property("intensity", sun_intensity)
            sun_comp.set_editor_property("cast_volumetric_shadow", True)
            sun_comp.set_editor_property("atmosphere_sun_light", True)

    # SkyAtmosphere provides visible sky gradient + lighting source for real-time SkyLight capture.
    sky_atm = actor_sub.spawn_actor_from_class(unreal.SkyAtmosphere, unreal.Vector(0, 0, 0))
    if sky_atm:
        sky_atm.set_actor_label(f"{did}_SkyAtmosphere")

    sky = actor_sub.spawn_actor_from_class(unreal.SkyLight, unreal.Vector(0, 0, 600))
    if sky:
        sky.set_actor_label(f"{did}_SkyLight")
        sky_comp = sky.get_component_by_class(unreal.SkyLightComponent)
        if sky_comp:
            sky_comp.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE)
            sky_comp.set_editor_property("intensity", 1.25)
            sky_comp.set_editor_property("real_time_capture", True)
            try:
                sky_comp.recapture_sky()
            except Exception:
                pass

    fog = actor_sub.spawn_actor_from_class(unreal.ExponentialHeightFog, unreal.Vector(0, 0, 0))
    if fog:
        fog.set_actor_label(f"{did}_VolumetricFog")
        fog_comp = fog.get_component_by_class(unreal.ExponentialHeightFogComponent)
        if fog_comp:
            fog_density = min(float(atm["fog_density"]), 0.03)
            fog_comp.set_editor_property("fog_density", fog_density)
            fog_comp.set_volumetric_fog(True)
            fog_comp.set_editor_property("fog_inscattering_luminance", _hex_to_linear(atm["fog_color_hex"]))

    # PlayerStart facing district landmark(s)
    if did in DEFAULT_PLAYER_STARTS:
        ps_loc, ps_target = DEFAULT_PLAYER_STARTS[did]
        ps_rot = _look_at_rotator(ps_loc, ps_target)
        entry_id = (dist_doc.get("warp_entry_points") or [{"entry_id": "default"}])[0]["entry_id"]
    else:
        entry = (dist_doc.get("warp_entry_points") or [{"entry_id": "default", "location": [0, 0, 100]}])[0]
        ex, ey, ez = entry["location"]
        ps_loc = unreal.Vector(float(ex), float(ey), float(ez))
        ps_target = unreal.Vector(250, 0, 50)
        ps_rot = _look_at_rotator(ps_loc, ps_target)
        entry_id = entry["entry_id"]

    ps = actor_sub.spawn_actor_from_class(unreal.PlayerStart, ps_loc, ps_rot)
    if ps:
        ps.set_actor_label(f"{did}_{entry_id}")

    # Floating district deck slab (top surface at Z=0, spanning ±1200cm in X/Y)
    cube_mesh = _load_or_none("/Engine/BasicShapes/Cube")
    mi_taken = _load_or_none("/Game/Materials/Instances/MI_Hallorama_Test_Taken")
    deck = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0, 0, -50))
    if deck and cube_mesh:
        deck.set_actor_label(f"{did}_Deck")
        deck.set_actor_scale3d(unreal.Vector(24.0, 24.0, 1.0))
        deck.static_mesh_component.set_static_mesh(cube_mesh)
        if mi_taken:
            deck.static_mesh_component.set_material(0, mi_taken)

    pb_list = [pb for pb in (placement_boxes or []) if pb.get("district_id") == did]
    for eid, loc in _default_placements_for(dist_doc, pb_list):
        if eid in entities_by_id:
            _spawn_entity_actor(actor_sub, entities_by_id[eid], loc)

    for pad_loc, target_did, pad_label in DEFAULT_WARP_PADS.get(did, []):
        _spawn_warp_pad(actor_sub, did, pad_loc, target_did, pad_label)

    # Frame the Editor viewport camera toward the primary landmark
    cam_origin = ps_loc + unreal.Vector(0.0, 0.0, 120.0)
    cam_rot = _look_at_rotator(cam_origin, ps_target)
    try:
        editor_sub.set_level_viewport_camera_info(cam_origin, cam_rot)
    except Exception:
        pass

    actor_count = len(actor_sub.get_all_level_actors())
    level_sub.save_current_level()
    unreal.EditorAssetLibrary.save_asset(map_path, only_if_is_dirty=False)
    ext_count = _count_files(ext_dir)
    unreal.log(f"[HALLORAMA] Built OFPA district map {map_path} (actors={actor_count}, ext_actors={ext_count})")
    return {"district_id": did, "map_path": map_path, "status": "built", "actors": actor_count, "external_actors": ext_count}


def _parse_args():
    raw_argv = sys.argv[1:]
    if "--" in raw_argv:
        raw_argv = raw_argv[raw_argv.index("--") + 1:]
    parser = argparse.ArgumentParser()
    parser.add_argument("--districts", nargs="*", default=None)
    parser.add_argument("--all", action="store_true")
    parser.add_argument("--force-overwrite", action="store_true")
    parser.add_argument("--data-dir", default=None, help="Optional cartridge data directory (defaults to <repo>/data).")
    return parser.parse_args(raw_argv)


def main():
    args = _parse_args()
    repo_root = _repo_root()
    data_dir = os.path.abspath(args.data_dir) if args.data_dir else os.path.join(repo_root, "data")
    is_default_data = os.path.normcase(data_dir) == os.path.normcase(os.path.join(repo_root, "data"))
    cart_suffix = "" if is_default_data else f"_{os.path.basename(os.path.dirname(data_dir))}"

    entities_by_id = {}
    ent_dir = os.path.join(data_dir, "entities")
    if os.path.isdir(ent_dir):
        for fname in sorted(os.listdir(ent_dir)):
            if fname.endswith(".json"):
                with open(os.path.join(ent_dir, fname), "r", encoding="utf-8") as fh:
                    doc = json.load(fh)
                    entities_by_id[doc["entity_id"]] = doc

    placement_boxes = []
    pb_dir = os.path.join(data_dir, "placement_boxes")
    if os.path.isdir(pb_dir):
        for fname in sorted(os.listdir(pb_dir)):
            if fname.endswith(".json"):
                with open(os.path.join(pb_dir, fname), "r", encoding="utf-8") as fh:
                    placement_boxes.append(json.load(fh))

    dist_dir = os.path.join(data_dir, "districts")
    districts = {}
    if os.path.isdir(dist_dir):
        for fname in sorted(os.listdir(dist_dir)):
            if fname.endswith(".json"):
                with open(os.path.join(dist_dir, fname), "r", encoding="utf-8") as fh:
                    doc = json.load(fh)
                    districts[doc["district_id"]] = doc

    if args.all or not args.districts:
        target_ids = sorted(districts.keys())
    else:
        target_ids = [d.upper() for d in args.districts]

    results = []
    for did in target_ids:
        if did not in districts:
            raise RuntimeError(f"Unknown district_id requested: {did}")
        results.append(
            _build_or_skip_district(
                repo_root,
                districts[did],
                entities_by_id,
                placement_boxes=placement_boxes,
                force_overwrite=args.force_overwrite,
            )
        )

    summary = {
        "total": len(results),
        "built": sum(1 for r in results if r["status"] == "built"),
        "skipped_existing": sum(1 for r in results if r["status"] == "skipped_existing"),
        "skipped_locked_readonly": sum(1 for r in results if r["status"] == "skipped_locked_readonly"),
        "data_dir": data_dir,
        "districts": results,
    }
    report_dir = os.path.join(repo_root, "game", "Saved", "Logs")
    os.makedirs(report_dir, exist_ok=True)
    report_path = os.path.join(report_dir, f"district_map_build_report{cart_suffix}.json")
    with open(report_path, "w", encoding="utf-8") as fh:
        json.dump(summary, fh, indent=2)
    unreal.log(f"[HALLORAMA] District build report written: {report_path}")


if __name__ == "__main__":
    main()
