"""Headless Blender 4.5 script generating intentionally messy raw .glb test assets into inbox/.

Compatible with Blender 4.5 bundled Python 3.11.11.
Usage:
    blender --background --python tools/generators/blender_gen_raw_meshes.py -- --out-dir inbox
"""

import argparse
import math
import os
import sys

import bpy


def _clear_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)


def _export_glb(out_path):
    os.makedirs(os.path.dirname(out_path), exist_ok=True)
    bpy.ops.export_scene.gltf(
        filepath=out_path,
        export_format="GLB",
        use_selection=False,
        export_apply=True,
        export_yup=True,
        export_texcoords=True,
        export_normals=True,
    )


def _add_uv_if_missing(obj):
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    if not obj.data.uv_layers:
        bpy.ops.object.mode_set(mode="EDIT")
        bpy.ops.mesh.select_all(action="SELECT")
        bpy.ops.uv.smart_project(angle_limit=math.radians(66.0))
        bpy.ops.object.mode_set(mode="OBJECT")


def _subdiv_for_raw_density(obj, levels=2):
    mod = obj.modifiers.new(name="RawSubsurf", type="SUBSURF")
    mod.levels = levels
    mod.render_levels = levels
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.modifier_apply(modifier=mod.name)


def _gen_power_core_online(out_path):
    _clear_scene()
    # Intentionally oversized (scale ~4.0x) and offset pivot to stress-test normalization
    bpy.ops.mesh.primitive_cylinder_add(vertices=32, radius=1.6, depth=4.4, location=(2.0, -1.5, 4.0))
    outer = bpy.context.active_object
    _subdiv_for_raw_density(outer, 2)

    bpy.ops.mesh.primitive_uv_sphere_add(segments=32, ring_count=16, radius=1.0, location=(2.0, -1.5, 4.2))
    core = bpy.context.active_object

    for z_off in (-1.2, 0.0, 1.2):
        bpy.ops.mesh.primitive_torus_add(
            major_segments=32, minor_segments=12, major_radius=1.85, minor_radius=0.22,
            location=(2.0, -1.5, 4.0 + z_off)
        )

    bpy.ops.object.select_all(action="SELECT")
    bpy.context.view_layer.objects.active = outer
    bpy.ops.object.join()
    _add_uv_if_missing(outer)
    _export_glb(out_path)


def _gen_power_core_taken(out_path):
    _clear_scene()
    # Empty open cradle without inner glowing sphere
    bpy.ops.mesh.primitive_cylinder_add(vertices=28, radius=1.6, depth=0.6, location=(0.8, 0.5, 1.2))
    base = bpy.context.active_object
    _subdiv_for_raw_density(base, 2)

    bpy.ops.mesh.primitive_cylinder_add(vertices=28, radius=1.55, depth=0.55, location=(0.8, 0.5, 5.0))
    cap = bpy.context.active_object
    _subdiv_for_raw_density(cap, 1)

    for angle_deg in (0, 90, 180, 270):
        rad = math.radians(angle_deg)
        bpy.ops.mesh.primitive_cube_add(
            size=0.45,
            location=(0.8 + math.cos(rad) * 1.4, 0.5 + math.sin(rad) * 1.4, 3.1),
        )
        pillar = bpy.context.active_object
        pillar.scale = (0.7, 0.7, 8.2)
        bpy.ops.object.transform_apply(scale=True)

    bpy.ops.object.select_all(action="SELECT")
    bpy.context.view_layer.objects.active = base
    bpy.ops.object.join()
    _add_uv_if_missing(base)
    _export_glb(out_path)


def _gen_power_core_destroyed(out_path):
    _clear_scene()
    bpy.ops.mesh.primitive_cylinder_add(vertices=28, radius=1.7, depth=2.1, location=(-1.0, 0.8, 2.0), rotation=(0.35, -0.2, 0.5))
    husk = bpy.context.active_object
    _subdiv_for_raw_density(husk, 2)

    for i, (dx, dy, dz, rot) in enumerate([
        (1.6, 0.4, 0.7, (0.4, 0.2, 0.8)),
        (-1.4, -1.2, 0.5, (-0.5, 0.6, 0.2)),
        (0.5, -1.6, 0.9, (0.2, -0.7, 1.1)),
        (-0.2, 1.7, 0.6, (0.8, 0.1, -0.4)),
    ]):
        bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=2, radius=0.48 + (i * 0.08), location=(-1.0 + dx, 0.8 + dy, 0.8 + dz))
        shard = bpy.context.active_object
        shard.rotation_euler = rot
        shard.scale = (1.3, 0.7, 0.9)
        bpy.ops.object.transform_apply(scale=True, rotation=True)

    bpy.ops.object.select_all(action="SELECT")
    bpy.context.view_layer.objects.active = husk
    bpy.ops.object.join()
    _add_uv_if_missing(husk)
    _export_glb(out_path)


def _gen_catwalk_straight(out_path):
    _clear_scene()
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=(0.0, 0.0, 1.0))
    deck = bpy.context.active_object
    deck.scale = (8.0, 3.0, 0.35)
    bpy.ops.object.transform_apply(scale=True)
    _subdiv_for_raw_density(deck, 2)

    for y_sign in (-1.0, 1.0):
        bpy.ops.mesh.primitive_cube_add(size=1.0, location=(0.0, y_sign * 1.4, 1.9))
        rail = bpy.context.active_object
        rail.scale = (8.0, 0.16, 1.2)
        bpy.ops.object.transform_apply(scale=True)

    bpy.ops.object.select_all(action="SELECT")
    bpy.context.view_layer.objects.active = deck
    bpy.ops.object.join()
    _add_uv_if_missing(deck)
    _export_glb(out_path)


def _gen_catwalk_corner(out_path):
    _clear_scene()
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=(0.0, 0.0, 0.6))
    a = bpy.context.active_object
    a.scale = (4.0, 4.0, 0.35)
    bpy.ops.object.transform_apply(scale=True)
    _subdiv_for_raw_density(a, 2)

    bpy.ops.mesh.primitive_cube_add(size=1.0, location=(0.0, 1.9, 1.5))
    r1 = bpy.context.active_object
    r1.scale = (4.0, 0.16, 1.2)
    bpy.ops.object.transform_apply(scale=True)

    bpy.ops.mesh.primitive_cube_add(size=1.0, location=(1.9, 0.0, 1.5))
    r2 = bpy.context.active_object
    r2.scale = (0.16, 4.0, 1.2)
    bpy.ops.object.transform_apply(scale=True)

    bpy.ops.object.select_all(action="SELECT")
    bpy.context.view_layer.objects.active = a
    bpy.ops.object.join()
    _add_uv_if_missing(a)
    _export_glb(out_path)


def _gen_catwalk_ramp(out_path):
    _clear_scene()
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=(0.0, 0.0, 1.8), rotation=(0.0, math.radians(-22.0), 0.0))
    deck = bpy.context.active_object
    deck.scale = (8.0, 3.0, 0.35)
    bpy.ops.object.transform_apply(scale=True, rotation=True)
    _subdiv_for_raw_density(deck, 2)

    for y_sign in (-1.0, 1.0):
        bpy.ops.mesh.primitive_cube_add(
            size=1.0,
            location=(0.0, y_sign * 1.4, 2.75),
            rotation=(0.0, math.radians(-22.0), 0.0),
        )
        rail = bpy.context.active_object
        rail.scale = (8.0, 0.16, 1.2)
        bpy.ops.object.transform_apply(scale=True, rotation=True)

    bpy.ops.object.select_all(action="SELECT")
    bpy.context.view_layer.objects.active = deck
    bpy.ops.object.join()
    _add_uv_if_missing(deck)
    _export_glb(out_path)


def _gen_watchtower_intact(out_path):
    _clear_scene()
    bpy.ops.mesh.primitive_cylinder_add(vertices=8, radius=1.2, depth=6.2, location=(0.4, -0.3, 3.5))
    shaft = bpy.context.active_object
    _subdiv_for_raw_density(shaft, 2)
    bpy.ops.mesh.primitive_cube_add(size=2.2, location=(0.4, -0.3, 6.8))
    cab = bpy.context.active_object
    bpy.ops.mesh.primitive_cone_add(vertices=16, radius1=1.3, depth=0.8, location=(1.4, -0.3, 7.2), rotation=(0.0, math.radians(70.0), 0.0))
    bpy.ops.object.select_all(action="SELECT")
    bpy.context.view_layer.objects.active = shaft
    bpy.ops.object.join()
    _add_uv_if_missing(shaft)
    _export_glb(out_path)


def _gen_watchtower_sabotaged(out_path):
    _clear_scene()
    bpy.ops.mesh.primitive_cylinder_add(vertices=8, radius=1.2, depth=5.4, location=(-0.5, 0.2, 2.8), rotation=(0.12, -0.14, 0.2))
    shaft = bpy.context.active_object
    _subdiv_for_raw_density(shaft, 2)
    bpy.ops.mesh.primitive_cube_add(size=2.0, location=(-1.0, 0.4, 5.6), rotation=(0.25, -0.3, 0.4))
    bpy.ops.mesh.primitive_cone_add(vertices=16, radius1=1.2, depth=0.7, location=(0.8, -0.8, 0.6), rotation=(1.1, 0.4, 0.3))
    bpy.ops.object.select_all(action="SELECT")
    bpy.context.view_layer.objects.active = shaft
    bpy.ops.object.join()
    _add_uv_if_missing(shaft)
    _export_glb(out_path)


def _gen_watchtower_rewired(out_path):
    _clear_scene()
    bpy.ops.mesh.primitive_cylinder_add(vertices=8, radius=1.2, depth=6.2, location=(0.0, 0.0, 3.1))
    shaft = bpy.context.active_object
    _subdiv_for_raw_density(shaft, 2)
    bpy.ops.mesh.primitive_cube_add(size=2.2, location=(0.0, 0.0, 6.4))
    for x_off in (-1.0, 1.0):
        bpy.ops.mesh.primitive_cylinder_add(vertices=12, radius=0.14, depth=3.2, location=(x_off, 0.0, 8.6))
    bpy.ops.mesh.primitive_torus_add(major_segments=24, minor_segments=8, major_radius=1.8, minor_radius=0.15, location=(0.0, 0.0, 7.6))
    bpy.ops.object.select_all(action="SELECT")
    bpy.context.view_layer.objects.active = shaft
    bpy.ops.object.join()
    _add_uv_if_missing(shaft)
    _export_glb(out_path)


def _gen_skygate_shut(out_path):
    _clear_scene()
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=(0.0, 0.0, 2.5))
    frame = bpy.context.active_object
    frame.scale = (5.4, 1.2, 5.0)
    bpy.ops.object.transform_apply(scale=True)
    _subdiv_for_raw_density(frame, 2)
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=(0.0, 0.0, 2.4))
    door = bpy.context.active_object
    door.scale = (3.8, 0.5, 4.2)
    bpy.ops.object.transform_apply(scale=True)
    bpy.ops.object.select_all(action="SELECT")
    bpy.context.view_layer.objects.active = frame
    bpy.ops.object.join()
    _add_uv_if_missing(frame)
    _export_glb(out_path)


def _gen_skygate_open(out_path):
    _clear_scene()
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=(-2.3, 0.0, 2.5))
    left_p = bpy.context.active_object
    left_p.scale = (1.0, 1.2, 5.0)
    bpy.ops.object.transform_apply(scale=True)
    _subdiv_for_raw_density(left_p, 2)
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=(2.3, 0.0, 2.5))
    right_p = bpy.context.active_object
    right_p.scale = (1.0, 1.2, 5.0)
    bpy.ops.object.transform_apply(scale=True)
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=(0.0, 0.0, 4.7))
    lintel = bpy.context.active_object
    lintel.scale = (5.6, 1.3, 0.8)
    bpy.ops.object.transform_apply(scale=True)
    bpy.ops.object.select_all(action="SELECT")
    bpy.context.view_layer.objects.active = left_p
    bpy.ops.object.join()
    _add_uv_if_missing(left_p)
    _export_glb(out_path)


def _gen_skygate_sealed(out_path):
    _clear_scene()
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=(0.0, 0.0, 2.5))
    slab = bpy.context.active_object
    slab.scale = (5.5, 1.5, 5.0)
    bpy.ops.object.transform_apply(scale=True)
    _subdiv_for_raw_density(slab, 2)
    for angle_deg in (32.0, -32.0):
        bpy.ops.mesh.primitive_cube_add(size=1.0, location=(0.0, 0.78, 2.5), rotation=(0.0, math.radians(angle_deg), 0.0))
        bar = bpy.context.active_object
        bar.scale = (5.2, 0.35, 0.48)
        bpy.ops.object.transform_apply(scale=True, rotation=True)
    bpy.ops.object.select_all(action="SELECT")
    bpy.context.view_layer.objects.active = slab
    bpy.ops.object.join()
    _add_uv_if_missing(slab)
    _export_glb(out_path)


def _gen_aria_pending(out_path):
    _clear_scene()
    bpy.ops.mesh.primitive_cylinder_add(vertices=16, radius=0.45, depth=1.1, location=(0.0, 0.0, 0.65))
    torso = bpy.context.active_object
    _subdiv_for_raw_density(torso, 2)
    bpy.ops.mesh.primitive_uv_sphere_add(segments=16, ring_count=12, radius=0.28, location=(0.0, 0.0, 1.52))
    bpy.ops.mesh.primitive_torus_add(major_segments=20, minor_segments=8, major_radius=0.65, minor_radius=0.06, location=(0.0, 0.0, 0.08))
    bpy.ops.object.select_all(action="SELECT")
    bpy.context.view_layer.objects.active = torso
    bpy.ops.object.join()
    _add_uv_if_missing(torso)
    _export_glb(out_path)


def _gen_aria_saved(out_path):
    _clear_scene()
    bpy.ops.mesh.primitive_cylinder_add(vertices=16, radius=0.42, depth=1.2, location=(0.0, 0.0, 0.7))
    torso = bpy.context.active_object
    _subdiv_for_raw_density(torso, 2)
    bpy.ops.mesh.primitive_uv_sphere_add(segments=16, ring_count=12, radius=0.27, location=(0.0, 0.0, 1.56))
    bpy.ops.mesh.primitive_cube_add(size=0.35, location=(0.45, 0.0, 0.95))
    bpy.ops.object.select_all(action="SELECT")
    bpy.context.view_layer.objects.active = torso
    bpy.ops.object.join()
    _add_uv_if_missing(torso)
    _export_glb(out_path)


def _gen_aria_fallen_beacon(out_path):
    _clear_scene()
    bpy.ops.mesh.primitive_cylinder_add(vertices=16, radius=0.32, depth=0.9, location=(0.0, 0.0, 0.35), rotation=(0.9, 0.25, 0.4))
    beacon = bpy.context.active_object
    _subdiv_for_raw_density(beacon, 2)
    bpy.ops.mesh.primitive_torus_add(major_segments=20, minor_segments=8, major_radius=0.72, minor_radius=0.09, location=(0.15, -0.1, 0.1), rotation=(0.15, -0.1, 0.0))
    bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=2, radius=0.22, location=(0.0, 0.0, 0.72))
    bpy.ops.object.select_all(action="SELECT")
    bpy.context.view_layer.objects.active = beacon
    bpy.ops.object.join()
    _add_uv_if_missing(beacon)
    _export_glb(out_path)


def main():
    argv = sys.argv
    if "--" in argv:
        argv = argv[argv.index("--") + 1 :]
    else:
        argv = []

    parser = argparse.ArgumentParser()
    parser.add_argument("--out-dir", required=True)
    args = parser.parse_args(argv)

    out_dir = os.path.abspath(args.out_dir)
    os.makedirs(out_dir, exist_ok=True)

    _gen_power_core_online(os.path.join(out_dir, "raw_d01_power_core_01_online.glb"))
    _gen_power_core_taken(os.path.join(out_dir, "raw_d01_power_core_01_taken.glb"))
    _gen_power_core_destroyed(os.path.join(out_dir, "raw_d01_power_core_01_destroyed.glb"))
    _gen_catwalk_straight(os.path.join(out_dir, "raw_sky_catwalk_straight.glb"))
    _gen_catwalk_corner(os.path.join(out_dir, "raw_sky_catwalk_corner.glb"))
    _gen_catwalk_ramp(os.path.join(out_dir, "raw_sky_catwalk_ramp.glb"))
    _gen_watchtower_intact(os.path.join(out_dir, "raw_d01_watchtower_02_intact.glb"))
    _gen_watchtower_sabotaged(os.path.join(out_dir, "raw_d01_watchtower_02_sabotaged.glb"))
    _gen_watchtower_rewired(os.path.join(out_dir, "raw_d01_watchtower_02_rewired.glb"))
    _gen_skygate_shut(os.path.join(out_dir, "raw_d12_skygate_01_shut.glb"))
    _gen_skygate_open(os.path.join(out_dir, "raw_d12_skygate_01_open.glb"))
    _gen_skygate_sealed(os.path.join(out_dir, "raw_d12_skygate_01_sealed.glb"))
    _gen_aria_pending(os.path.join(out_dir, "raw_d12_aria_pending.glb"))
    _gen_aria_saved(os.path.join(out_dir, "raw_d12_aria_saved.glb"))
    _gen_aria_fallen_beacon(os.path.join(out_dir, "raw_d12_aria_fallen_beacon.glb"))
    print(f"[GENERATOR] Wrote 15 raw GLB test drops to {out_dir}")


if __name__ == "__main__":
    main()
