# Contributing to Hallorama Proto

## 1. Repository & Git LFS Setup

```powershell
git clone https://github.com/excitedcoin855/hallorama-proto.git
cd hallorama-proto
git lfs install
git config lfs.locksverify true
```

All `*.uasset` and `*.umap` files are marked `lockable` in `.gitattributes`, and compiled outputs under `assets/` are tracked via Git LFS.

## 2. Binary Locking (`UEGitPlugin` / Git LFS)

Before editing any existing `.uasset` or `.umap` binary:
1. Pull latest `main` (`git pull`).
2. Acquire the lock in **UEGitPlugin** (or run `git lfs lock <path>`).
3. Save and commit your changes, then release the lock (`git lfs unlock <path>`).

The batch map builder (`tools/ue_scripts/build_district_maps.py`) automatically skips read-only/locked maps (`skipped_locked_readonly`) and already-built maps (`skipped_existing`) unless `--force-overwrite` is passed.

## 3. One File Per Actor (OFPA) Rules

All district maps live in `game/Content/Maps/L_D<NN>_<Name>.umap` with external actors stored under `game/Content/__ExternalActors__/Maps/L_D<NN>_<Name>/`.
- Work on individual external actor `.uasset` files whenever possible instead of relocking the entire `.umap`.
- Never manually rename or move files inside `__ExternalActors__/`.

## 4. One-Way Data & AI `inbox/` Workflow

1. Never author competing state/quest logic inside Blueprints or DataTables — plain-text JSON under `data/` is the sole source of truth.
2. Never commit raw generative AI files — keep them in gitignored `inbox/`.
3. Use `python -m tools.ingest` (Blender 4.5 + Pillow) to normalize `.glb` and crunch crisp `128`/`256` PNG textures into `assets/`.
4. Use `python -m tools.scaffold` or the Director Studio (`python -m tools.director_ui`) to generate schema-valid JSON under `data/`.
5. Push clean assets into Unreal via `tools/ue_scripts/sync_entities.py`.

## 5. Git LFS Storage Hygiene

- Reuse shared modular kits (sky-catwalks, beacons, watchtowers) across districts `D01`–`D12` via `data/districts/*.json` and lightweight Material Instances parented to `/Game/Materials/M_Hallorama_Shared`.
- Do **not** duplicate `.glb`, `.png`, or `.wav` binaries per district.
- Periodically verify pointers and prune old local cache:
  ```powershell
  git lfs fsck --pointers
  git lfs prune
  ```

## 6. Pre-PR Verification Checklist

Before opening a pull request against `main`:
```powershell
.\.venv\Scripts\python.exe -m tools.validators.validate data
.\.venv\Scripts\python.exe -m tools.validators.chaos_bot --data data --runs 2000 --seed 42 --max-elapsed-sec 10.0
.\.venv\Scripts\python.exe -m pytest tools/validators -v
```
When changing C++ under `game/Source/` or maps/assets under `game/Content/`, also run:
```powershell
.\tools\ue_scripts\run_phase5_verify.ps1
```
Confirm `inbox/`, `logs/`, and `game/Binaries|Intermediate|Saved/` stay untracked in `git status`.
