# STATUS.md — Hallorama Proto Phase Tracker

| Phase | Scope | Status | Verification Gate |
| --- | --- | --- | --- |
| **Phase 0** | Foundation & Validation Harness (`SCHEMA.json`, `world_vars.json`, sample `data/` fixtures, `GEMINI.md`, `DECISIONS.md`, `tools/validators`, CI) | `Tested` | `python -m tools.validators.validate data` & `python -m pytest tools/validators -v` |
| **Phase 1** | Unreal Shell, Master Material (`/Game/Materials/M_Hallorama_Shared`), Dirty-Flag `WorldState`, Atomic Quicksave (`save.tmp`, 5-slot ring + Decision Anchors) & F1 Dev Bar | `Tested` | UBT `17/17` ok, `build_master_material.py` & `build_sandbox_map.py` 0 errors, `Hallorama.Phase1` 6/6 ok, `validate data` ok, `pytest` 34/34 passed |
| **Phase 2** | `inbox/` AI Auto-Ingest via Blender `bpy` + `Pillow`, 3-State Sync, Entity Shelf UI & Sky-Warp Fog Sandbox | `Tested` | Generator -> `inbox/` (13 files) -> Blender+Pillow ingest (6 GLBs, 7 PNGs), UBT `24/24`, UE sync (`4 synced, 3 skipped_missing_source`), OFPA (`9` external actors), `Hallorama.Phase1+Phase2` `9/9`, `validate data` OK, `pytest` `40/40` |
| **Phase 3** | 2-District Vertical Slice (`D01`->`D12`), `T_m` Rescue Loop & Chaos Bot | `Tested` | `phase3-batch` ingest (9 GLBs, 11 PNGs), UBT `20/20`, UE sync (`synced=7, skipped=0`), OFPA (`L_D01_Foundry`: 10, `L_D12_Spire`: 7), `Hallorama.Phase1+Phase2+Phase3` `12/12`, `chaos_bot` 1,000 runs OK, `validate data` OK, `pytest` `46/46` |
| **Phase 4** | Mission Wire Board & Master-Clock Cutscene Studio UI (`T_cs`) | `Planned` | Live edit push into UE + `skip_if_absent` & music end-behavior tests |
| **Phase 5** | Multi-District Scaling (`D01`–`D12`) | `Planned` | All 12 districts validated, fog/streaming perf budgets met |

## Current Focus
- Phase 3 verified on `feat/phase3-vertical-slice-chaos-bot` (ready for audit & commit; do not commit yet):
  - Decision 1 applied: `ue_map_path` standardized to `/Game/Maps/L_D01_Foundry` and `/Game/Maps/L_D12_Spire`.
  - Cross-district ripple verified: `D01` `AB=2` -> `warp D12` flips `D12` fog mood to `echo_corrupt` via dirty flag.
  - Full mid-timer reload re-subscription verified: `TM_D12_AriaRescue` -> advance 172s (8.0s left) -> save -> expire (`SV=2`, `LA=2`, `Fallen_Beacon`) -> reload (`SV=0`, exact `8.0s`) -> `rescue` (`SV=1`, timer canceled) -> late expiry cannot overwrite locked `SV=1`.
  - `chaos_bot --data data --runs 1000 --seed 42` added to `.github/workflows/ci.yml`.
  - `sync_entities.py` updated to be LFS-lock-safe (`synced=7, skipped=0`).

## Frozen Constraints Checklist
- [x] `.gitignore` preserved (`inbox/` ignored, `.pytest_cache/` added)
- [x] `.gitattributes` preserved (`lockable` on `*.uasset`/`*.umap`, LFS on `assets/**`)
- [x] `.github/workflows/ci.yml` keeps `git lfs fsck --pointers`, Python 3.13, `requirements-dev.txt`, validate + pytest
- [x] Entity 3-state schema puts `mesh` inside each state (`Intact_0`, `Taken_1`, `Broken_2`) and makes `world_var` optional for generic props
- [x] World variables `AB`, `AC`, `LA`, `SV` defined as `uint8` `0..255` with exact labels & persistence
- [x] `T_m` deadline, `T_cs` cutscene (`auto_duck`, decoupled `face_anim`/`face_offset_sec`), district `fog_mood`/`fog_overrides`, and `quicksave` (`uint8_nonzero`, `parent_save_id` lineage, `fog_mood`) enforced in `SCHEMA.json`
- [x] Frozen laws captured in `DECISIONS.md` and `GEMINI.md`
