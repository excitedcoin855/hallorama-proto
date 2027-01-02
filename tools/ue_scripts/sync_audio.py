"""One-way UE 5.8 audio sync: assets/audio/*.wav|.ogg -> /Game/Audio/<stem>.

LFS-lock-safe:
- Cleanly exits 0 with an empty report when assets/audio/ has no audio files yet.
- Skips already-imported assets unless `--force` is passed.
- Writes report to game/Saved/Logs/audio_sync_report.json.

Compatible with UE 5.8 bundled Python 3.11.8.
"""

import argparse
import json
import os

import unreal

AUDIO_EXTS = (".wav", ".ogg")
DEST_DIR = "/Game/Audio"


def _repo_root():
    return os.path.abspath(os.path.join(unreal.Paths.project_dir(), ".."))


def _ensure_dir(asset_dir):
    if not unreal.EditorAssetLibrary.does_directory_exist(asset_dir):
        unreal.EditorAssetLibrary.make_directory(asset_dir)


def _import_sound(src_abs, dest_name):
    task = unreal.AssetImportTask()
    task.filename = src_abs
    task.destination_path = DEST_DIR
    task.destination_name = dest_name
    task.automated = True
    task.replace_existing = True
    task.save = True
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])

    target_path = f"{DEST_DIR}/{dest_name}"
    imported = list(task.get_editor_property("imported_object_paths") or [])
    if unreal.EditorAssetLibrary.does_asset_exist(target_path):
        return unreal.EditorAssetLibrary.load_asset(target_path)
    for obj_path in imported:
        pkg_path = obj_path.split(".")[0]
        if unreal.EditorAssetLibrary.does_asset_exist(pkg_path):
            return unreal.EditorAssetLibrary.load_asset(pkg_path)
    return None


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--force", action="store_true", help="Force reimport of existing audio assets.")
    args, _ = parser.parse_known_args()

    repo_root = _repo_root()
    src_dir = os.path.join(repo_root, "assets", "audio")
    report_path = os.path.join(unreal.Paths.project_saved_dir(), "Logs", "audio_sync_report.json")
    os.makedirs(os.path.dirname(report_path), exist_ok=True)

    results = []
    if os.path.isdir(src_dir):
        _ensure_dir(DEST_DIR)
        for fname in sorted(os.listdir(src_dir)):
            if not fname.lower().endswith(AUDIO_EXTS):
                continue
            stem = os.path.splitext(fname)[0]
            dest_path = f"{DEST_DIR}/{stem}"
            src_abs = os.path.join(src_dir, fname)
            if not args.force and unreal.EditorAssetLibrary.does_asset_exist(dest_path):
                results.append({"file": fname, "ue_path": dest_path, "status": "skipped_existing"})
                continue
            asset = _import_sound(src_abs, stem)
            if asset is None:
                raise RuntimeError(f"Failed importing audio asset '{fname}' -> {dest_path}")
            results.append({"file": fname, "ue_path": asset.get_path_name(), "status": "synced"})

    report = {
        "dest_dir": DEST_DIR,
        "total": len(results),
        "synced_count": sum(1 for r in results if r["status"] == "synced"),
        "skipped_count": sum(1 for r in results if r["status"] == "skipped_existing"),
        "assets": results,
    }
    with open(report_path, "w", encoding="utf-8") as fh:
        json.dump(report, fh, indent=2)
    unreal.log(
        f"[HALLORAMA] Audio sync complete: total={report['total']} synced={report['synced_count']} skipped={report['skipped_count']} -> {report_path}"
    )


if __name__ == "__main__":
    main()
