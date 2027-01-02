"""Headless Blender 4.5 normalization script for raw AI 3D drops (.glb/.gltf/.fbx).

Compatible with Blender 4.5 bundled Python 3.11.11.
Operations:
  1. Clear scene and import .glb/.gltf or .fbx
  2. Join mesh objects & apply transforms
  3. Scale uniformly to target real-world height/max-dim in meters
  4. Snap pivot to bottom-center (bbox_center_x, bbox_center_y, bbox_min_z)
  5. Clean doubles/normals & verify UV map (smart_project fallback)
  6. Decimate (COLLAPSE) if tri count exceeds triangle budget
  7. Export clean .glb to assets/meshes/ and print JSON stats line
"""

import argparse
import json
import math
import os
import sys

import bmesh
import bpy
from mathutils import Vector


def _clear_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)


def _import_mesh(src_path):
    ext = os.path.splitext(src_path)[1].lower()
    if ext in (".glb", ".gltf"):
        bpy.ops.import_scene.gltf(filepath=src_path)
    elif ext == ".fbx":
        bpy.ops.import_scene.fbx(filepath=src_path)
    else:
        raise ValueError(f"Unsupported input mesh format: {ext}")


def _world_bbox(obj):
    corners = [obj.matrix_world @ Vector(c) for c in obj.bound_box]
    xs = [c.x for c in corners]
    ys = [c.y for c in corners]
    zs = [c.z for c in corners]
    return Vector((min(xs), min(ys), min(zs))), Vector((max(xs), max(ys), max(zs)))


def _tri_count(obj):
    mesh = obj.data
    mesh.calc_loop_triangles()
    return len(mesh.loop_triangles)


def _extract_embedded_textures(mesh_obj, extract_dir, stem):
    """Extract Principled BSDF Base Color & Emission textures before clearing materials."""
    extracted = []
    if not extract_dir:
        return extracted
    os.makedirs(extract_dir, exist_ok=True)
    seen_roles = set()

    def _save_image_node(node, role):
        if role in seen_roles or not node or node.type != "TEX_IMAGE" or not node.image:
            return
        img = node.image
        out_path = os.path.join(extract_dir, f"{stem}_{role}.png")
        try:
            old_fmt = img.file_format
            img.file_format = "PNG"
            img.save_render(out_path)
            img.file_format = old_fmt
        except Exception:
            try:
                img.filepath_raw = out_path
                img.file_format = "PNG"
                img.save()
            except Exception:
                return
        if os.path.exists(out_path) and os.path.getsize(out_path) > 0:
            seen_roles.add(role)
            extracted.append({"role": role, "raw_path": out_path})

    for mat in mesh_obj.data.materials:
        if not mat or not mat.use_nodes or not mat.node_tree:
            continue
        for node in mat.node_tree.nodes:
            if node.type != "BSDF_PRINCIPLED":
                continue
            bc = node.inputs.get("Base Color")
            if bc and bc.is_linked:
                _save_image_node(bc.links[0].from_node, "albedo")
            for em_name in ("Emission Color", "Emission"):
                em = node.inputs.get(em_name)
                if em and em.is_linked:
                    _save_image_node(em.links[0].from_node, "emissive")
                    break
    return extracted


def normalize_mesh(src_path, dst_path, target_max_dim=2.4, tri_budget=600, extract_textures_dir=None):
    _clear_scene()
    _import_mesh(src_path)

    mesh_objs = [o for o in bpy.context.scene.objects if o.type == "MESH"]
    if not mesh_objs:
        raise RuntimeError(f"No mesh objects imported from {src_path}")

    bpy.ops.object.select_all(action="DESELECT")
    for obj in mesh_objs:
        obj.select_set(True)
    primary = mesh_objs[0]
    bpy.context.view_layer.objects.active = primary
    if len(mesh_objs) > 1:
        bpy.ops.object.join()

    # Apply existing rotation & scale
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    raw_tris = _tri_count(primary)

    # Real-world meter scaling by largest bounding dimension
    bmin, bmax = _world_bbox(primary)
    dims = bmax - bmin
    max_dim = max(dims.x, dims.y, dims.z, 1e-6)
    scale_factor = float(target_max_dim) / float(max_dim)
    primary.scale = (scale_factor, scale_factor, scale_factor)
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)

    # Bottom-center pivot snap
    bmin, bmax = _world_bbox(primary)
    pivot_offset = Vector(((bmin.x + bmax.x) * 0.5, (bmin.y + bmax.y) * 0.5, bmin.z))
    for vert in primary.data.vertices:
        vert.co -= pivot_offset
    primary.location = (0.0, 0.0, 0.0)
    primary.data.update()

    # Cleanup doubles & recalculate outward normals
    bm = bmesh.new()
    bm.from_mesh(primary.data)
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=0.0005)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(primary.data)
    bm.free()
    primary.data.update()

    # Ensure UV map exists
    if not primary.data.uv_layers:
        bpy.ops.object.mode_set(mode="EDIT")
        bpy.ops.mesh.select_all(action="SELECT")
        bpy.ops.uv.smart_project(angle_limit=math.radians(66.0))
        bpy.ops.object.mode_set(mode="OBJECT")

    # Decimate to crisp PS2 triangle budget
    current_tris = _tri_count(primary)
    if current_tris > tri_budget and current_tris > 0:
        ratio = max(0.04, min(1.0, float(tri_budget) / float(current_tris)))
        dec = primary.modifiers.new(name="PS2Decimate", type="DECIMATE")
        dec.decimate_type = "COLLAPSE"
        dec.ratio = ratio
        dec.use_collapse_triangulate = True
        bpy.context.view_layer.objects.active = primary
        bpy.ops.object.modifier_apply(modifier=dec.name)

    # Final triangulation for deterministic glTF export
    tri = primary.modifiers.new(name="FinalTri", type="TRIANGULATE")
    bpy.context.view_layer.objects.active = primary
    bpy.ops.object.modifier_apply(modifier=tri.name)

    # Extract any embedded PBR albedo/emissive textures before clearing materials
    dst_stem = os.path.splitext(os.path.basename(dst_path))[0]
    extracted_textures = _extract_embedded_textures(primary, extract_textures_dir, dst_stem)

    # Drop bloated embedded materials; Unreal binds /Game/Materials/M_Hallorama_Shared
    primary.data.materials.clear()

    out_tris = _tri_count(primary)
    final_min, final_max = _world_bbox(primary)
    final_dims = final_max - final_min

    os.makedirs(os.path.dirname(os.path.abspath(dst_path)), exist_ok=True)
    bpy.ops.export_scene.gltf(
        filepath=os.path.abspath(dst_path),
        export_format="GLB",
        use_selection=True,
        export_apply=True,
        export_yup=True,
        export_texcoords=True,
        export_normals=True,
        export_materials="NONE",
    )

    stats = {
        "src": os.path.basename(src_path),
        "dst": os.path.basename(dst_path),
        "raw_tris": raw_tris,
        "out_tris": out_tris,
        "tri_budget": tri_budget,
        "bbox_m": [round(final_dims.x, 4), round(final_dims.y, 4), round(final_dims.z, 4)],
        "pivot_z": round(final_min.z, 5),
        "has_uv": bool(primary.data.uv_layers),
        "extracted_textures": extracted_textures,
    }
    print(f"INGEST_STATS_JSON:{json.dumps(stats)}")


def main():
    argv = sys.argv
    if "--" in argv:
        argv = argv[argv.index("--") + 1 :]
    else:
        argv = []

    parser = argparse.ArgumentParser()
    parser.add_argument("--src", required=True)
    parser.add_argument("--dst", required=True)
    parser.add_argument("--target-max-dim", type=float, default=2.4)
    parser.add_argument("--tri-budget", type=int, default=600)
    parser.add_argument("--extract-textures-dir", default=None)
    args = parser.parse_args(argv)

    normalize_mesh(args.src, args.dst, args.target_max_dim, args.tri_budget, args.extract_textures_dir)


if __name__ == "__main__":
    main()
