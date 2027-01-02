from __future__ import annotations

import argparse
import json
import sys

from tools.ingest.pipeline import (
    ingest_default_phase2_batch,
    ingest_phase3_batch,
    ingest_single_inbox_drop,
)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Ingest raw inbox/ AI drops into assets/ and data/entities/.")
    parser.add_argument(
        "target",
        nargs="?",
        default="phase2-batch",
        help="Either 'phase2-batch', 'phase3-batch', or a bare filename inside inbox/.",
    )
    parser.add_argument("--texture-size", type=int, default=256, choices=[128, 256])
    parser.add_argument("--tri-budget", type=int, default=600)
    parser.add_argument("--target-max-dim", type=float, default=2.4)
    parser.add_argument("--blender-exe", default=None)
    parser.add_argument("--role", default="voice", choices=["voice", "sfx", "music"])
    args = parser.parse_args(argv)

    if args.target == "phase2-batch":
        report = ingest_default_phase2_batch(
            blender_exe=args.blender_exe,
            texture_size=args.texture_size,
        )
    elif args.target == "phase3-batch":
        report = ingest_phase3_batch(
            blender_exe=args.blender_exe,
            texture_size=args.texture_size,
        )
    else:
        report = ingest_single_inbox_drop(
            args.target,
            target_max_dim=args.target_max_dim,
            tri_budget=args.tri_budget,
            texture_size=args.texture_size,
            blender_exe=args.blender_exe,
            audio_role=args.role,
        )
    print(json.dumps(report, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())
