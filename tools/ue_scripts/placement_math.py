"""Pure Python deterministic Placement Box formation expansion (CI-safe, zero UE imports).

Supports all 5 SCHEMA.json v2 `placements[].formation` values:
- single
- line
- circle
- grid
- arc
"""

from __future__ import annotations

import math
from typing import Any


def expand_placement_entry(
    entry: dict[str, Any],
    *,
    bounds_extent: tuple[float, float, float] = (300.0, 300.0, 0.0),
    count: int = 1,
) -> list[dict[str, Any]]:
    """Expand a single `placement_box.placements[]` entry into world-space actor transforms."""
    formation = str(entry.get("formation") or "single").lower()
    base_pos = tuple(float(v) for v in (entry.get("position") or (0.0, 0.0, 0.0)))
    base_rot = tuple(float(v) for v in (entry.get("rotation") or (0.0, 0.0, 0.0)))
    base_scale = tuple(float(v) for v in (entry.get("scale") or (1.0, 1.0, 1.0)))
    slot_id = str(entry.get("slot_id") or entry.get("entity_id") or entry.get("asset_ref") or "slot")
    entity_id = entry.get("entity_id")
    asset_ref = entry.get("asset_ref")
    n = max(1, int(count))

    def _make(idx: int, pos: tuple[float, float, float], rot: tuple[float, float, float]) -> dict[str, Any]:
        return {
            "slot_id": slot_id if n == 1 else f"{slot_id}_{idx}",
            "entity_id": entity_id,
            "asset_ref": asset_ref,
            "location": [round(pos[0], 3), round(pos[1], 3), round(pos[2], 3)],
            "rotation": [round(rot[0], 3), round(rot[1], 3), round(rot[2], 3)],
            "scale": [round(base_scale[0], 3), round(base_scale[1], 3), round(base_scale[2], 3)],
            "formation": formation,
        }

    if formation == "single" or n == 1:
        return [_make(0, base_pos, base_rot)]

    ex, ey, _ = float(bounds_extent[0]), float(bounds_extent[1]), float(bounds_extent[2])
    out: list[dict[str, Any]] = []

    if formation == "line":
        span = max(100.0, ex * 2.0)
        yaw_rad = math.radians(base_rot[2])
        dx = math.cos(yaw_rad)
        dy = math.sin(yaw_rad)
        for i in range(n):
            t = (i / float(n - 1)) - 0.5
            offset = t * span
            out.append(_make(i, (base_pos[0] + dx * offset, base_pos[1] + dy * offset, base_pos[2]), base_rot))
        return out

    if formation == "circle":
        radius = max(100.0, min(max(ex, 100.0), max(ey, 100.0)))
        for i in range(n):
            angle = (2.0 * math.pi * i) / float(n)
            px = base_pos[0] + math.cos(angle) * radius
            py = base_pos[1] + math.sin(angle) * radius
            yaw = base_rot[2] + math.degrees(angle)
            out.append(_make(i, (px, py, base_pos[2]), (base_rot[0], base_rot[1], yaw)))
        return out

    if formation == "arc":
        radius = max(100.0, min(max(ex, 100.0), max(ey, 100.0)))
        arc_span = math.radians(180.0)
        start = math.radians(base_rot[2]) - arc_span * 0.5
        for i in range(n):
            t = i / float(n - 1)
            angle = start + t * arc_span
            px = base_pos[0] + math.cos(angle) * radius
            py = base_pos[1] + math.sin(angle) * radius
            yaw = math.degrees(angle)
            out.append(_make(i, (px, py, base_pos[2]), (base_rot[0], base_rot[1], yaw)))
        return out

    if formation == "grid":
        cols = max(1, math.ceil(math.sqrt(n)))
        rows = max(1, math.ceil(n / float(cols)))
        spacing_x = (ex * 2.0) / float(max(1, cols - 1)) if cols > 1 else 0.0
        spacing_y = (ey * 2.0) / float(max(1, rows - 1)) if rows > 1 else 0.0
        if cols > 1 and spacing_x < 10.0:
            spacing_x = 150.0
        if rows > 1 and spacing_y < 10.0:
            spacing_y = 150.0
        for i in range(n):
            r = i // cols
            c = i % cols
            px = base_pos[0] + (c - (cols - 1) * 0.5) * spacing_x
            py = base_pos[1] + (r - (rows - 1) * 0.5) * spacing_y
            out.append(_make(i, (px, py, base_pos[2]), base_rot))
        return out

    raise ValueError(f"Unsupported formation '{formation}'")


def expand_placement_box(box_doc: dict[str, Any], *, default_formation_count: int = 1) -> list[dict[str, Any]]:
    """Expand every deterministic placement entry in a placement_box_doc."""
    ext_raw = box_doc.get("bounds_extent") or [300.0, 300.0, 0.0]
    ext = (float(ext_raw[0]), float(ext_raw[1]), float(ext_raw[2]))
    expanded: list[dict[str, Any]] = []
    for entry in box_doc.get("placements") or []:
        formation = str(entry.get("formation") or "single").lower()
        count = default_formation_count if formation != "single" else 1
        # Allow optional matching rule count without breaking SCHEMA.json
        for rule in box_doc.get("rules") or []:
            if rule.get("entity_id") and rule.get("entity_id") == entry.get("entity_id"):
                count = max(count, int(rule.get("count") or 1))
                break
        expanded.extend(expand_placement_entry(entry, bounds_extent=ext, count=count))
    return expanded
