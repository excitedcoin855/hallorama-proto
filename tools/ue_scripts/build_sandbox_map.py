"""Build OFPA sandbox map /Game/Maps/L_Phase1_Sandbox with volumetric fog, AHalloramaEntityActor, and catwalk kit.

Compatible with UE 5.8 bundled Python 3.11.8.
"""

import unreal

MAP_DIR = "/Game/Maps"
MAP_NAME = "L_Phase1_Sandbox"
MAP_PATH = f"{MAP_DIR}/{MAP_NAME}"
MI_TAKEN_PATH = "/Game/Materials/Instances/MI_Hallorama_Test_Taken"


def _load_or_none(path):
    return unreal.EditorAssetLibrary.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None


def build_sandbox_map():
    if not unreal.EditorAssetLibrary.does_directory_exist(MAP_DIR):
        unreal.EditorAssetLibrary.make_directory(MAP_DIR)

    level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    editor_sub = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)

    if not level_sub.new_level(MAP_PATH):
        raise RuntimeError(f"Failed to create new level at {MAP_PATH}")

    world = editor_sub.get_editor_world()
    if world:
        ok_ofpa = unreal.HalloramaEditorMapUtils.set_level_use_external_actors(world, True)
        if not ok_ofpa:
            raise RuntimeError("HalloramaEditorMapUtils.set_level_use_external_actors(world, True) returned False")
        unreal.log("[HALLORAMA] Enabled OFPA (Use External Actors) on L_Phase1_Sandbox")

    # Directional light + sky light + volumetric fog
    sun = actor_sub.spawn_actor_from_class(unreal.DirectionalLight, unreal.Vector(0, 0, 500), unreal.Rotator(-45, 35, 0))
    if sun:
        sun.set_actor_label("Hallorama_Sun")
        sun_comp = sun.get_component_by_class(unreal.DirectionalLightComponent)
        if sun_comp:
            sun_comp.set_editor_property("intensity", 6.0)
            sun_comp.set_editor_property("cast_volumetric_shadow", True)

    sky = actor_sub.spawn_actor_from_class(unreal.SkyLight, unreal.Vector(0, 0, 400))
    if sky:
        sky.set_actor_label("Hallorama_SkyLight")

    fog = actor_sub.spawn_actor_from_class(unreal.ExponentialHeightFog, unreal.Vector(0, 0, 0))
    if fog:
        fog.set_actor_label("Hallorama_VolumetricFog")
        fog_comp = fog.get_component_by_class(unreal.ExponentialHeightFogComponent)
        if fog_comp:
            fog_comp.set_editor_property("fog_density", 0.045)
            fog_comp.set_volumetric_fog(True)
            fog_comp.set_editor_property("fog_inscattering_luminance", unreal.LinearColor(0.23, 0.29, 0.36, 1.0))

    player_start = actor_sub.spawn_actor_from_class(unreal.PlayerStart, unreal.Vector(-400, 0, 120))
    if player_start:
        player_start.set_actor_label("Hallorama_PlayerStart")

    cube_mesh = _load_or_none("/Engine/BasicShapes/Cube")
    mi_taken = _load_or_none(MI_TAKEN_PATH)

    floor = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0, 0, -50))
    if floor and cube_mesh:
        floor.set_actor_label("Hallorama_Floor")
        floor.set_actor_scale3d(unreal.Vector(20.0, 20.0, 1.0))
        sm = floor.static_mesh_component
        sm.set_static_mesh(cube_mesh)
        if mi_taken:
            sm.set_material(0, mi_taken)

    # Spawn reactive 3-state AHalloramaEntityActor bound to D01.PowerCore.01 (AB)
    core_actor = actor_sub.spawn_actor_from_class(unreal.HalloramaEntityActor, unreal.Vector(200, 0, 0))
    if core_actor:
        core_actor.set_actor_label("D01_PowerCore_01")
        core_actor.set_editor_property("entity_id", "D01.PowerCore.01")
        core_actor.set_editor_property("world_var_key", "AB")
        visuals = []
        for slot_name in ("intact_0", "taken_1", "broken_2"):
            v = unreal.HalloramaEntityStateVisual()
            v.set_editor_property("mesh", _load_or_none(f"/Game/Entities/D01_PowerCore_01/SM_d01_powercore_01_{slot_name}"))
            v.set_editor_property("material", _load_or_none(f"/Game/Entities/D01_PowerCore_01/MI_d01_powercore_01_{slot_name}"))
            v.set_editor_property("visible", True)
            v.set_editor_property("collision", True)
            visuals.append(v)
        # Fallback if property name is visible/collision (UE strips leading 'b' on bool UPROPERTY)
        try:
            core_actor.set_editor_property("state_visuals", visuals)
        except Exception as exc:
            unreal.log_warning(f"[HALLORAMA] state_visuals note (BeginPlay loads via JSON if unset): {exc}")

    # Place synced 3-piece modular sky-catwalk kit
    catwalk_placements = [
        ("Catwalk_Straight_01", "/Game/Entities/D01_SkyCatwalkStraight_01/SM_d01_skycatwalkstraight_01_intact_0",
         "/Game/Entities/D01_SkyCatwalkStraight_01/MI_d01_skycatwalkstraight_01_intact_0", unreal.Vector(0, 450, 200)),
        ("Catwalk_Corner_01", "/Game/Entities/D01_SkyCatwalkCorner_01/SM_d01_skycatwalkcorner_01_intact_0",
         "/Game/Entities/D01_SkyCatwalkCorner_01/MI_d01_skycatwalkcorner_01_intact_0", unreal.Vector(500, 450, 200)),
        ("Catwalk_Ramp_01", "/Game/Entities/D01_SkyCatwalkRamp_01/SM_d01_skycatwalkramp_01_intact_0",
         "/Game/Entities/D01_SkyCatwalkRamp_01/MI_d01_skycatwalkramp_01_intact_0", unreal.Vector(-500, 450, 100)),
    ]
    for label, sm_path, mi_path, loc in catwalk_placements:
        mesh_asset = _load_or_none(sm_path)
        if not mesh_asset:
            continue
        act = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, loc)
        if act:
            act.set_actor_label(label)
            act.static_mesh_component.set_static_mesh(mesh_asset)
            mi_asset = _load_or_none(mi_path)
            if mi_asset:
                act.static_mesh_component.set_material(0, mi_asset)

    level_sub.save_current_level()
    unreal.EditorAssetLibrary.save_asset(MAP_PATH, only_if_is_dirty=False)
    unreal.log(f"[HALLORAMA] Built and saved OFPA map {MAP_PATH}")


if __name__ == "__main__":
    build_sandbox_map()
