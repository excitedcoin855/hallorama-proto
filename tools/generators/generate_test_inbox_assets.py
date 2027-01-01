"""Generate deterministic raw test meshes (.glb) and textures (.png) into gitignored inbox/."""

from __future__ import annotations

import argparse
import os
import subprocess
from pathlib import Path

from PIL import Image, ImageDraw

REPO_ROOT = Path(__file__).resolve().parents[2]
DEFAULT_BLENDER_EXE = r"C:\Program Files\Blender Foundation\Blender 4.5\blender.exe"


def _make_panel_texture(
    path: Path,
    base_rgb: tuple[int, int, int],
    accent_rgb: tuple[int, int, int],
    size: int = 1024,
    stripes: bool = False,
) -> None:
    img = Image.new("RGB", (size, size), base_rgb)
    draw = ImageDraw.Draw(img)

    step = size // 8
    for i in range(0, size, step):
        shade = tuple(max(0, c - 18) for c in base_rgb)
        draw.line([(i, 0), (i, size)], fill=shade, width=6)
        draw.line([(0, i), (size, i)], fill=shade, width=6)

    for r in range(step // 2, size, step):
        for c in range(step // 2, size, step):
            draw.ellipse([c - 10, r - 10, c + 10, r + 10], fill=accent_rgb)

    if stripes:
        for offset in range(-size, size * 2, 96):
            draw.polygon(
                [(offset, size), (offset + 44, size), (offset + 220, size - 220), (offset + 176, size - 220)],
                fill=accent_rgb,
            )

    draw.rectangle([24, 24, size - 24, size - 24], outline=accent_rgb, width=10)
    path.parent.mkdir(parents=True, exist_ok=True)
    img.save(path, "PNG")


def _make_emissive_texture(path: Path, glow_rgb: tuple[int, int, int], size: int = 512) -> None:
    img = Image.new("RGB", (size, size), (0, 0, 0))
    draw = ImageDraw.Draw(img)
    pad = size // 5
    draw.rectangle([pad, pad, size - pad, size - pad], outline=glow_rgb, width=28)
    for y in range(pad + 60, size - pad, 56):
        draw.rectangle([pad + 48, y, size - pad - 48, y + 18], fill=glow_rgb)
    path.parent.mkdir(parents=True, exist_ok=True)
    img.save(path, "PNG")


def generate_inbox_assets(
    inbox_dir: Path | None = None,
    blender_exe: str | None = None,
) -> list[Path]:
    out_dir = inbox_dir or (REPO_ROOT / "inbox")
    out_dir.mkdir(parents=True, exist_ok=True)

    blender = blender_exe or os.environ.get("BLENDER_EXE", DEFAULT_BLENDER_EXE)
    bpy_script = REPO_ROOT / "tools" / "generators" / "blender_gen_raw_meshes.py"

    proc = subprocess.run(
        [
            blender,
            "--background",
            "--python",
            str(bpy_script),
            "--",
            "--out-dir",
            str(out_dir),
        ],
        check=True,
        capture_output=True,
        text=True,
        shell=False,
    )
    if proc.stdout:
        for line in proc.stdout.splitlines():
            if "[GENERATOR]" in line:
                print(line)

    # Raw 1024x1024 textures staged in inbox/
    _make_panel_texture(out_dir / "raw_d01_power_core_01_online.png", (48, 72, 94), (62, 224, 245))
    _make_panel_texture(out_dir / "raw_d01_power_core_01_taken.png", (62, 62, 68), (112, 118, 128))
    _make_panel_texture(out_dir / "raw_d01_power_core_01_destroyed.png", (56, 40, 38), (235, 116, 42), stripes=True)
    _make_emissive_texture(out_dir / "raw_d01_power_core_01_online_emissive.png", (55, 225, 255))

    _make_panel_texture(out_dir / "raw_sky_catwalk_straight.png", (72, 80, 88), (224, 178, 62), stripes=True)
    _make_panel_texture(out_dir / "raw_sky_catwalk_corner.png", (68, 78, 86), (224, 178, 62), stripes=True)
    _make_panel_texture(out_dir / "raw_sky_catwalk_ramp.png", (74, 82, 92), (224, 178, 62), stripes=True)

    # Phase 3 vertical-slice entities (D01.Watchtower.02, D12.SkyGate.01, D12.AriaRescue)
    _make_panel_texture(out_dir / "raw_d01_watchtower_02_intact.png", (64, 72, 82), (168, 192, 212))
    _make_panel_texture(out_dir / "raw_d01_watchtower_02_sabotaged.png", (58, 44, 42), (195, 92, 42), stripes=True)
    _make_panel_texture(out_dir / "raw_d01_watchtower_02_rewired.png", (42, 76, 86), (82, 240, 195))
    _make_emissive_texture(out_dir / "raw_d01_watchtower_02_rewired_emissive.png", (62, 245, 190))

    _make_panel_texture(out_dir / "raw_d12_skygate_01_shut.png", (52, 58, 72), (148, 168, 210))
    _make_panel_texture(out_dir / "raw_d12_skygate_01_open.png", (46, 72, 68), (92, 224, 185))
    _make_panel_texture(out_dir / "raw_d12_skygate_01_sealed.png", (64, 38, 44), (224, 78, 82), stripes=True)

    _make_panel_texture(out_dir / "raw_d12_aria_pending.png", (70, 96, 128), (220, 232, 250))
    _make_panel_texture(out_dir / "raw_d12_aria_saved.png", (58, 124, 108), (160, 250, 210))
    _make_panel_texture(out_dir / "raw_d12_aria_fallen_beacon.png", (68, 52, 34), (245, 164, 48), stripes=True)
    _make_emissive_texture(out_dir / "raw_d12_aria_fallen_beacon_emissive.png", (255, 168, 42))

    return sorted(p for p in out_dir.iterdir() if p.is_file())


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Generate raw test GLB/PNG drops into inbox/.")
    parser.add_argument("--inbox-dir", default=str(REPO_ROOT / "inbox"))
    parser.add_argument("--blender-exe", default=None)
    args = parser.parse_args(argv)
    files = generate_inbox_assets(Path(args.inbox_dir), args.blender_exe)
    print(f"[GENERATOR] Total staged files in {args.inbox_dir}: {len(files)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
