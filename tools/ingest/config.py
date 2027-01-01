from __future__ import annotations

from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
INBOX_DIR = REPO_ROOT / "inbox"
ASSETS_MESHES_DIR = REPO_ROOT / "assets" / "meshes"
ASSETS_TEXTURES_DIR = REPO_ROOT / "assets" / "textures"
DATA_ENTITIES_DIR = REPO_ROOT / "data" / "entities"
DATA_DIR = REPO_ROOT / "data"
MASTER_MATERIAL_CONST = "/Game/Materials/M_Hallorama_Shared"
DEFAULT_BLENDER_EXE = r"C:\Program Files\Blender Foundation\Blender 4.5\blender.exe"

CATEGORY_TRI_BUDGETS: dict[str, int] = {
    "interactable": 600,
    "prop": 450,
    "structure": 1200,
    "gate": 1000,
    "npc": 900,
    "beacon": 500,
}

DEFAULT_TEXTURE_SIZE = 256
SMALL_TEXTURE_SIZE = 128
DEFAULT_DITHER_STRENGTH = 0.08
