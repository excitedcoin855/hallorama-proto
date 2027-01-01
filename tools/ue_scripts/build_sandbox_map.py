"""Build OFPA sandbox map /Game/Maps/L_Phase1_Sandbox with volumetric fog and test geometry.

Compatible with UE 5.8 bundled Python 3.11.8.
"""

import unreal

MAP_DIR = "/Game/Maps"
MAP_NAME = "L_Phase1_Sandbox"
MAP_PATH = f"{MAP_DIR}/{MAP_NAME}"
MI_ONLINE_PATH = "/Game/Materials/Instances/MI_Hallorama_Test_Online"
MI_TAKEN_PATH = "/Game/Materials/Instances/MI_Hallorama_Test_Taken"


def build_sandbox_map():
    if not unreal.EditorAssetLibrary.does_directory_exist(MAP_DIR):
        unreal.EditorAssetLibrary.make_directory(MAP_DIR)

    level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

    if unreal.EditorAssetLibrary.does_asset_exist(MAP_PATH):
        unreal.EditorAssetLibrary.delete_asset(MAP_PATH)

    if not level_sub.new_level(MAP_PATH):
        raise RuntimeError(f"Failed to create new level at {MAP_PATH}")

    editor_sub = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    world = editor_sub.get_editor_world()
    if world:
        # Enable One File Per Actor (OFPA) on the sandbox map via current ULevel API
        try:
            current_level = level_sub.get_current_level()
            if current_level and hasattr(current_level, "set_use_external_actors"):
                current_level.set_use_external_actors(True)
            else:
                # Fallback: toggle via world level packaging mode using World.get_outermost or LevelEditorSubsystem
                lvl = unreal.find_object(world, "PersistentLevel")
                if lvl and hasattr(lvl, "set_use_external_actors"):
                    lvl.set_use_external_actors(True)
                else:
                    unreal.log_warning(f"[HALLORAMA] ULevel external actors API not exposed directly on {type(current_level)} (use Template OpenWorld or Editor toggle)")
        except Exception as exc:
            unreal.log_warning(f"[HALLORAMA] Could not toggle set_use_external_actors via Python: {exc}")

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

    cube_mesh = unreal.EditorAssetLibrary.load_asset("/Engine/BasicShapes/Cube")
    mi_online = unreal.EditorAssetLibrary.load_asset(MI_ONLINE_PATH)
    mi_taken = unreal.EditorAssetLibrary.load_asset(MI_TAKEN_PATH)

    floor = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0, 0, -50))
    if floor and cube_mesh:
        floor.set_actor_label("Hallorama_Floor")
        floor.set_actor_scale3d(unreal.Vector(20.0, 20.0, 1.0))
        sm = floor.static_mesh_component
        sm.set_static_mesh(cube_mesh)
        if mi_taken:
            sm.set_material(0, mi_taken)

    core = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(200, 0, 100))
    if core and cube_mesh:
        core.set_actor_label("Hallorama_D01_PowerCore_Proxy")
        core.set_actor_scale3d(unreal.Vector(1.5, 1.5, 2.0))
        sm = core.static_mesh_component
        sm.set_static_mesh(cube_mesh)
        if mi_online:
            sm.set_material(0, mi_online)

    level_sub.save_current_level()
    unreal.EditorAssetLibrary.save_asset(MAP_PATH, only_if_is_dirty=False)
    unreal.log(f"[HALLORAMA] Built and saved {MAP_PATH}")


if __name__ == "__main__":
    build_sandbox_map()
