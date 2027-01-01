"""Pillow-based PS2 retro texture cruncher: 128x128 or 256x256 + 4x4 Bayer ordered dither."""

from __future__ import annotations

from pathlib import Path

from PIL import Image

BAYER_4X4 = (
    (0, 8, 2, 10),
    (12, 4, 14, 6),
    (3, 11, 1, 9),
    (15, 7, 13, 5),
)


def crunch_texture(
    src_path: Path,
    dst_path: Path,
    size: int = 256,
    dither_strength: float = 0.08,
    quantize_levels: int = 24,
) -> dict[str, object]:
    """Resize and apply deterministic 4x4 Bayer ordered dithering to a crisp PNG."""
    if size not in (64, 128, 256, 512):
        raise ValueError(f"Unsupported retro texture size: {size}")

    with Image.open(src_path) as im:
        rgb = im.convert("RGB")
        resized = rgb.resize((size, size), Image.Resampling.LANCZOS)
        pixels = resized.load()
        step = 255.0 / max(2, quantize_levels - 1)
        spread = dither_strength * 255.0

        for y in range(size):
            row = BAYER_4X4[y & 3]
            for x in range(size):
                bayer_val = (row[x & 3] / 15.0) - 0.5
                r, g, b = pixels[x, y]
                nr = int(round(max(0.0, min(255.0, r + bayer_val * spread)) / step) * step)
                ng = int(round(max(0.0, min(255.0, g + bayer_val * spread)) / step) * step)
                nb = int(round(max(0.0, min(255.0, b + bayer_val * spread)) / step) * step)
                pixels[x, y] = (
                    max(0, min(255, nr)),
                    max(0, min(255, ng)),
                    max(0, min(255, nb)),
                )

    dst_path.parent.mkdir(parents=True, exist_ok=True)
    resized.save(dst_path, "PNG", optimize=True)
    return {
        "src": src_path.name,
        "dst": dst_path.name,
        "width": size,
        "height": size,
        "bytes": dst_path.stat().st_size,
        "mode": "RGB",
    }
