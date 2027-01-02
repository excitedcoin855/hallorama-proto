"""CLI entry point: python -m tools.scaffold district|entity|mission|cutscene ..."""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

from tools.scaffold.builders import (
    ENTITY_CATEGORIES,
    FOG_MOODS,
    ScaffoldError,
    dispatch_scaffold,
)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Scaffold schema-valid JSON documents under data/.")
    parser.add_argument("--data", default="data", help="Target data directory (default: data).")
    parser.add_argument("--dry-run", action="store_true", help="Validate without writing files.")
    sub = parser.add_subparsers(dest="kind", required=True)

    p_dist = sub.add_parser("district", help="Create a district JSON document.")
    p_dist.add_argument("--id", required=True)
    p_dist.add_argument("--name", required=True)
    p_dist.add_argument("--biome", required=True)
    p_dist.add_argument("--connect", nargs="+", required=True)
    p_dist.add_argument("--fog-mood", default="calm_mist", choices=FOG_MOODS)
    p_dist.add_argument("--entities", nargs="*", default=None)

    p_ent = sub.add_parser("entity", help="Create an entity JSON document.")
    p_ent.add_argument("--id", required=True)
    p_ent.add_argument("--name", required=True)
    p_ent.add_argument("--district", required=True)
    p_ent.add_argument("--category", default="prop", choices=ENTITY_CATEGORIES)
    p_ent.add_argument("--reuse-mesh", default="assets/meshes/sky_catwalk_straight.glb")
    p_ent.add_argument("--reuse-texture", default="assets/textures/sky_catwalk_straight.png")

    p_mis = sub.add_parser("mission", help="Create a mission JSON document.")
    p_mis.add_argument("--id", required=True)
    p_mis.add_argument("--title", required=True)
    p_mis.add_argument("--source", required=True)
    p_mis.add_argument("--target", required=True)

    p_cs = sub.add_parser("cutscene", help="Create a cutscene JSON document.")
    p_cs.add_argument("--id", required=True)
    p_cs.add_argument("--district", required=True)
    p_cs.add_argument("--duration", type=float, default=12.0)
    p_cs.add_argument("--music-track", default="assets/audio/ambient_sky.ogg")

    args = parser.parse_args(argv)
    params = {k: v for k, v in vars(args).items() if k not in ("data", "dry_run", "kind")}
    try:
        result = dispatch_scaffold(args.kind, params, data_dir=Path(args.data), dry_run=args.dry_run)
    except ScaffoldError as exc:
        print(f"SCAFFOLD FAILED: {exc}", file=sys.stderr)
        return 1

    print(f"SCAFFOLD OK {json.dumps({'kind': result['kind'], 'id': result['id'], 'path': result['path'], 'dry_run': result['dry_run']}, sort_keys=True)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
