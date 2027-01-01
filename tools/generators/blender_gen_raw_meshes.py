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
    print(f"[GENERATOR] Wrote 6 raw GLB test drops to {out_dir}")


if __name__ == "__main__":
    main()
