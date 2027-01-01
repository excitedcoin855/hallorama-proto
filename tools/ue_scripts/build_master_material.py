"""Build and verify /Game/Materials/M_Hallorama_Shared (+ smoke-test Material Instances).

Compatible with UE 5.8 bundled Python 3.11.8.
Run headlessly via:
    UnrealEditor-Cmd.exe game/HalloramaProto.uproject -run=pythonscript -script=... -NullRHI -unattended -nop4 -nosplash
"""

import unreal

MASTER_MAT_DIR = "/Game/Materials"
MASTER_MAT_NAME = "M_Hallorama_Shared"
MASTER_MAT_PATH = f"{MASTER_MAT_DIR}/{MASTER_MAT_NAME}"
INSTANCES_DIR = f"{MASTER_MAT_DIR}/Instances"

EXPECTED_SCALARS = ["UVScaleX", "UVScaleY", "DitherAmount", "RoughnessValue", "MetallicValue", "EmissiveStrength"]
EXPECTED_VECTORS = ["TintColor", "EmissiveColor"]
EXPECTED_TEXTURES = ["AlbedoTex", "EmissiveTex"]


def _ensure_asset_dir(path):
    if not unreal.EditorAssetLibrary.does_directory_exist(path):
        unreal.EditorAssetLibrary.make_directory(path)


def _create_fallback_texture(name, rgba):
    tex_path = f"{MASTER_MAT_DIR}/{name}"
    if unreal.EditorAssetLibrary.does_asset_exist(tex_path):
        tex = unreal.EditorAssetLibrary.load_asset(tex_path)
    else:
        tex_factory = unreal.TextureFactory()
        # Use a tiny transient 4x4 raw RGBA texture via create_texture2d if available, else TextureRenderTarget not ideal.
        # Fallback: import minimal PNG written to Saved/Temp for deterministic nearest-filtered Texture2D.
        import os
        import struct
        import zlib

        tmp_dir = os.path.join(unreal.Paths.project_saved_dir(), "Temp")
        os.makedirs(tmp_dir, exist_ok=True)
        png_path = os.path.join(tmp_dir, f"{name}.png")

        width, height = 4, 4
        raw_rows = b"".join(b"\x00" + bytes(rgba) * width for _ in range(height))

        def _chunk(ctype, data):
            crc = zlib.crc32(ctype + data) & 0xFFFFFFFF
            return struct.pack(">I", len(data)) + ctype + data + struct.pack(">I", crc)

        png_bytes = (
            b"\x89PNG\r\n\x1a\n"
            + _chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
            + _chunk(b"IDAT", zlib.compress(raw_rows))
            + _chunk(b"IEND", b"")
        )
        with open(png_path, "wb") as f:
            f.write(png_bytes)

        task = unreal.AssetImportTask()
        task.filename = png_path
        task.destination_path = MASTER_MAT_DIR
        task.destination_name = name
        task.automated = True
        task.replace_existing = True
        task.save = True
        unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
        tex = unreal.EditorAssetLibrary.load_asset(tex_path)

    if tex:
        tex.set_editor_property("filter", unreal.TextureFilter.TF_NEAREST)
        tex.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
        unreal.EditorAssetLibrary.save_loaded_asset(tex)
    return tex


def build_master_material():
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    mel = unreal.MaterialEditingLibrary

    _ensure_asset_dir(MASTER_MAT_DIR)
    _ensure_asset_dir(INSTANCES_DIR)

    white_tex = _create_fallback_texture("T_Hallorama_Fallback_White", (220, 225, 230, 255))
    black_tex = _create_fallback_texture("T_Hallorama_Fallback_Black", (0, 0, 0, 255))

    if unreal.EditorAssetLibrary.does_asset_exist(MASTER_MAT_PATH):
        mat = unreal.EditorAssetLibrary.load_asset(MASTER_MAT_PATH)
        mel.delete_all_material_expressions(mat)
    else:
        mat = asset_tools.create_asset(
            MASTER_MAT_NAME,
            MASTER_MAT_DIR,
            unreal.Material,
            unreal.MaterialFactoryNew(),
        )

    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_SURFACE)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)

    # UV scaling
    uv_node = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -900, 0)
    uv_x = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -900, 120)
    uv_x.set_editor_property("parameter_name", "UVScaleX")
    uv_x.set_editor_property("default_value", 1.0)
    uv_y = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -900, 200)
    uv_y.set_editor_property("parameter_name", "UVScaleY")
    uv_y.set_editor_property("default_value", 1.0)
    uv_append = mel.create_material_expression(mat, unreal.MaterialExpressionAppendVector, -700, 150)
    mel.connect_material_expressions(uv_x, "", uv_append, "A")
    mel.connect_material_expressions(uv_y, "", uv_append, "B")
    uv_mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -520, 40)
    mel.connect_material_expressions(uv_node, "", uv_mul, "A")
    mel.connect_material_expressions(uv_append, "", uv_mul, "B")

    # Albedo + Tint
    albedo_tex = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -320, -120)
    albedo_tex.set_editor_property("parameter_name", "AlbedoTex")
    if white_tex:
        albedo_tex.set_editor_property("texture", white_tex)
    mel.connect_material_expressions(uv_mul, "", albedo_tex, "UVs")

    tint = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -320, 140)
    tint.set_editor_property("parameter_name", "TintColor")
    tint.set_editor_property("default_value", unreal.LinearColor(1.0, 1.0, 1.0, 1.0))

    albedo_mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -60, -40)
    mel.connect_material_expressions(albedo_tex, "RGB", albedo_mul, "A")
    mel.connect_material_expressions(tint, "", albedo_mul, "B")

    # Subtle opaque-safe 4x4 Bayer ordered dither for retro PS2 feel (self-contained, no engine function path coupling)
    dither_amt = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -60, 180)
    dither_amt.set_editor_property("parameter_name", "DitherAmount")
    dither_amt.set_editor_property("default_value", 0.15)

    screen_pos = mel.create_material_expression(mat, unreal.MaterialExpressionScreenPosition, -520, 340)
    bayer = mel.create_material_expression(mat, unreal.MaterialExpressionCustom, -260, 320)
    bayer.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    bayer.set_editor_property(
        "code",
        "int2 p = int2(floor(ViewportUV * 256.0)) & 3;"
        "int idx = p.y * 4 + p.x;"
        "const float m[16] = {0,8,2,10,12,4,14,6,3,11,1,9,15,7,13,5};"
        "return (m[idx] / 15.0) * 2.0 - 1.0;",
    )
    bayer_input = unreal.CustomInput()
    bayer_input.set_editor_property("input_name", "ViewportUV")
    bayer.set_editor_property("inputs", [bayer_input])
    mel.connect_material_expressions(screen_pos, "", bayer, "ViewportUV")

    dither_scale = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 80, 220)
    mel.connect_material_expressions(bayer, "", dither_scale, "A")
    mel.connect_material_expressions(dither_amt, "", dither_scale, "B")
    dither_add = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, 220, 80)
    mel.connect_material_expressions(albedo_mul, "", dither_add, "A")
    mel.connect_material_expressions(dither_scale, "", dither_add, "B")
    mel.connect_material_property(dither_add, "", unreal.MaterialProperty.MP_BASE_COLOR)

    # Roughness & Metallic
    roughness = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, 120, 340)
    roughness.set_editor_property("parameter_name", "RoughnessValue")
    roughness.set_editor_property("default_value", 0.85)
    mel.connect_material_property(roughness, "", unreal.MaterialProperty.MP_ROUGHNESS)

    metallic = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, 120, 440)
    metallic.set_editor_property("parameter_name", "MetallicValue")
    metallic.set_editor_property("default_value", 0.0)
    mel.connect_material_property(metallic, "", unreal.MaterialProperty.MP_METALLIC)

    # Selective emissive glow
    em_tex = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -320, 520)
    em_tex.set_editor_property("parameter_name", "EmissiveTex")
    if black_tex:
        em_tex.set_editor_property("texture", black_tex)
    mel.connect_material_expressions(uv_mul, "", em_tex, "UVs")

    em_color = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -320, 760)
    em_color.set_editor_property("parameter_name", "EmissiveColor")
    em_color.set_editor_property("default_value", unreal.LinearColor(1.0, 1.0, 1.0, 1.0))

    em_strength = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -60, 760)
    em_strength.set_editor_property("parameter_name", "EmissiveStrength")
    em_strength.set_editor_property("default_value", 0.0)

    em_mul1 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -60, 560)
    mel.connect_material_expressions(em_tex, "RGB", em_mul1, "A")
    mel.connect_material_expressions(em_color, "", em_mul1, "B")
    em_mul2 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 140, 620)
    mel.connect_material_expressions(em_mul1, "", em_mul2, "A")
    mel.connect_material_expressions(em_strength, "", em_mul2, "B")
    mel.connect_material_property(em_mul2, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    mel.layout_material_expressions(mat)
    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)

    # Lightweight smoke-test Material Instances
    mi_presets = {
        "MI_Hallorama_Test_Online": {
            "tint": unreal.LinearColor(0.25, 0.85, 0.95, 1.0),
            "emissive": 2.5,
            "roughness": 0.65,
        },
        "MI_Hallorama_Test_Taken": {
            "tint": unreal.LinearColor(0.35, 0.35, 0.38, 1.0),
            "emissive": 0.1,
            "roughness": 0.92,
        },
        "MI_Hallorama_Test_Broken": {
            "tint": unreal.LinearColor(0.85, 0.30, 0.15, 1.0),
            "emissive": 1.2,
            "roughness": 0.95,
        },
    }
    for mi_name, cfg in mi_presets.items():
        mi_path = f"{INSTANCES_DIR}/{mi_name}"
        if unreal.EditorAssetLibrary.does_asset_exist(mi_path):
            mi = unreal.EditorAssetLibrary.load_asset(mi_path)
        else:
            mi = asset_tools.create_asset(
                mi_name,
                INSTANCES_DIR,
                unreal.MaterialInstanceConstant,
                unreal.MaterialInstanceConstantFactoryNew(),
            )
        mel.set_material_instance_parent(mi, mat)
        mel.set_material_instance_vector_parameter_value(mi, "TintColor", cfg["tint"])
        mel.set_material_instance_scalar_parameter_value(mi, "EmissiveStrength", cfg["emissive"])
        mel.set_material_instance_scalar_parameter_value(mi, "RoughnessValue", cfg["roughness"])
        unreal.EditorAssetLibrary.save_loaded_asset(mi)

    # Verify parameters exist
    scalars = [str(n) for n in mel.get_scalar_parameter_names(mat)]
    vectors = [str(n) for n in mel.get_vector_parameter_names(mat)]
    textures = [str(n) for n in mel.get_texture_parameter_names(mat)]

    missing = (
        [p for p in EXPECTED_SCALARS if p not in scalars]
        + [p for p in EXPECTED_VECTORS if p not in vectors]
        + [p for p in EXPECTED_TEXTURES if p not in textures]
    )
    if missing:
        raise RuntimeError(f"M_Hallorama_Shared missing expected parameters: {missing}")

    unreal.log(f"[HALLORAMA] Verified {MASTER_MAT_PATH} | scalars={scalars} vectors={vectors} textures={textures}")


if __name__ == "__main__":
    build_master_material()
