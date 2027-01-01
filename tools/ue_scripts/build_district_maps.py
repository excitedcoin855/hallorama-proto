"""Build OFPA floating sky district maps L_D01_Foundry and L_D12_Spire from data/districts/*.json.

Compatible with UE 5.8 bundled Python 3.11.8.
"""

import json
import os

import unreal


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


def _spawn_entity_actor(actor_sub, entity_doc, loc):
    eid = entity_doc["entity_id"]
    safe_folder = eid.replace(".", "_")
    slug = safe_folder.lower()
    base_path = entity_doc.get("ue_asset_path") or f"/Game/Entities/{safe_folder}"
    world_var = entity_doc.get("world_var", "")

    act = actor_sub.spawn_actor_from_class(unreal.HalloramaEntityActor, loc)
    if not act:
        raise RuntimeError(f"Failed spawning AHalloramaEntityActor for {eid}")
    act.set_actor_label(safe_folder)
    act.set_editor_property("entity_id", eid)
    if world_var:
        act.set_editor_property("world_var_key", world_var)

    visuals = []
    for slot_key in ("Intact_0", "Taken_1", "Broken_2"):
        slot_doc = entity_doc["states"][slot_key]
        tag = slot_key.lower()
        v = unreal.HalloramaEntityStateVisual()
        v.set_editor_property("mesh", _load_or_none(f"{base_path}/SM_{slug}_{tag}"))
        v.set_editor_property("material", _load_or_none(f"{base_path}/MI_{slug}_{tag}"))
        v.set_editor_property("visible", bool(slot_doc.get("visible", True)))
        v.set_editor_property("collision", bool(slot_doc.get("collision", True)))
        visuals.append(v)
    act.set_editor_property("state_visuals", visuals)
    return act


def _build_district(dist_doc, entities_by_id, placements):
    did = dist_doc["district_id"]
    map_path = dist_doc["ue_map_path"]
    map_dir = map_path.rsplit("/", 1)[0]
    if not unreal.EditorAssetLibrary.does_directory_exist(map_dir):
        unreal.EditorAssetLibrary.make_directory(map_dir)

    level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    editor_sub = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)

    if not level_sub.new_level(map_path):
        raise RuntimeError(f"Failed creating level {map_path}")

    world = editor_sub.get_editor_world()
    if not unreal.HalloramaEditorMapUtils.set_level_use_external_actors(world, True):
        raise RuntimeError(f"Failed enabling OFPA on {map_path}")

    atm = dist_doc["atmosphere"]
    sun = actor_sub.spawn_actor_from_class(unreal.DirectionalLight, unreal.Vector(0, 0, 800), unreal.Rotator(-42, 30, 0))
    if sun:
        sun.set_actor_label(f"{did}_Sun")
        sun_comp = sun.get_component_by_class(unreal.DirectionalLightComponent)
        if sun_comp:
            sun_comp.set_editor_property("intensity", 6.0 * float(atm.get("ambient_intensity", 1.0)) + 2.0)
            sun_comp.set_editor_property("cast_volumetric_shadow", True)

    sky = actor_sub.spawn_actor_from_class(unreal.SkyLight, unreal.Vector(0, 0, 600))
    if sky:
        sky.set_actor_label(f"{did}_SkyLight")

    fog = actor_sub.spawn_actor_from_class(unreal.ExponentialHeightFog, unreal.Vector(0, 0, 0))
    if fog:
        fog.set_actor_label(f"{did}_VolumetricFog")
        fog_comp = fog.get_component_by_class(unreal.ExponentialHeightFogComponent)
        if fog_comp:
            fog_comp.set_editor_property("fog_density", float(atm["fog_density"]))
            fog_comp.set_volumetric_fog(True)
            fog_comp.set_editor_property("fog_inscattering_luminance", _hex_to_linear(atm["fog_color_hex"]))

    # Warp entry pad
    entry = (dist_doc.get("warp_entry_points") or [{"entry_id": "default", "location": [0, 0, 100]}])[0]
    ex, ey, ez = entry["location"]
    ps = actor_sub.spawn_actor_from_class(unreal.PlayerStart, unreal.Vector(float(ex), float(ey), float(ez)))
    if ps:
        ps.set_actor_label(f"{did}_{entry['entry_id']}")

    # Floating district deck slab
    cube_mesh = _load_or_none("/Engine/BasicShapes/Cube")
    mi_taken = _load_or_none("/Game/Materials/Instances/MI_Hallorama_Test_Taken")
    deck = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0, 0, -50))
    if deck and cube_mesh:
        deck.set_actor_label(f"{did}_Deck")
        deck.set_actor_scale3d(unreal.Vector(24.0, 24.0, 1.0))
        deck.static_mesh_component.set_static_mesh(cube_mesh)
        if mi_taken:
            deck.static_mesh_component.set_material(0, mi_taken)

    # Spawn bound AHalloramaEntityActor instances
    for eid, loc in placements:
        if eid in entities_by_id:
            _spawn_entity_actor(actor_sub, entities_by_id[eid], loc)

    level_sub.save_current_level()
    unreal.EditorAssetLibrary.save_asset(map_path, only_if_is_dirty=False)
    unreal.log(f"[HALLORAMA] Built OFPA district map {map_path}")


def main():
    repo_root = _repo_root()
    entities_by_id = {}
    ent_dir = os.path.join(repo_root, "data", "entities")
    for fname in sorted(os.listdir(ent_dir)):
        if fname.endswith(".json"):
            with open(os.path.join(ent_dir, fname), "r", encoding="utf-8") as fh:
                doc = json.load(fh)
                entities_by_id[doc["entity_id"]] = doc

    dist_dir = os.path.join(repo_root, "data", "districts")
    districts = {}
    for fname in sorted(os.listdir(dist_dir)):
        if fname.endswith(".json"):
            with open(os.path.join(dist_dir, fname), "r", encoding="utf-8") as fh:
                doc = json.load(fh)
                districts[doc["district_id"]] = doc

    _build_district(
        districts["D01"],
        entities_by_id,
        [
            ("D01.PowerCore.01", unreal.Vector(250, 0, 0)),
            ("D01.Watchtower.02", unreal.Vector(-350, 500, 0)),
            ("D01.SkyCatwalkStraight.01", unreal.Vector(0, 800, 180)),
            ("D01.SkyCatwalkCorner.01", unreal.Vector(500, 800, 180)),
            ("D01.SkyCatwalkRamp.01", unreal.Vector(-500, 800, 80)),
        ],
    )
    _build_district(
        districts["D12"],
        entities_by_id,
        [
            ("D12.SkyGate.01", unreal.Vector(400, 0, 0)),
            ("D12.AriaRescue", unreal.Vector(750, 0, 0)),
        ],
    )


if __name__ == "__main__":
    main()
