# STATUS.md — Hallorama Proto Phase Tracker

| Phase | Scope | Status | Verification Gate |
| --- | --- | --- | --- |
| **Phase 0** | Foundation & Validation Harness (`SCHEMA.json`, `world_vars.json`, sample `data/` fixtures, `GEMINI.md`, `DECISIONS.md`, `tools/validators`, CI) | `Tested` | `python -m tools.validators.validate data` & `python -m pytest tools/validators -v` |
| **Phase 1** | Unreal Shell, Master Material (`/Game/Materials/M_Hallorama_Shared`), Dirty-Flag `WorldState`, Atomic Quicksave (`save.tmp`, 5-slot ring + Decision Anchors) & F1 Dev Bar | `Tested` | UBT `17/17` ok, `build_master_material.py` & `build_sandbox_map.py` 0 errors, `Hallorama.Phase1` 6/6 ok, `validate data` ok, `pytest` 34/34 passed |
| **Phase 2** | `inbox/` AI Auto-Ingest via Blender `bpy` + `Pillow`, 3-State Sync, Entity Shelf UI & Sky-Warp Fog Sandbox | `Tested` | Generator -> `inbox/` (13 files) -> Blender+Pillow ingest (6 GLBs, 7 PNGs), UBT `24/24`, UE sync (`4 synced, 3 skipped_missing_source`), OFPA (`9` external actors), `Hallorama.Phase1+Phase2` `9/9`, `validate data` OK, `pytest` `40/40` |
| **Phase 3** | 2-District Vertical Slice (`D01`->`D12`), `T_m` Rescue Loop & Chaos Bot | `Tested` | `phase3-batch` ingest (9 GLBs, 11 PNGs), UBT `20/20`, UE sync (`synced=7, skipped=0`), OFPA (`L_D01_Foundry`: 10, `L_D12_Spire`: 7), `Hallorama.Phase1+Phase2+Phase3` `12/12`, `chaos_bot` 1,000 runs OK, `validate data` OK, `pytest` `46/46` |
| **Phase 4** | Mission Wire Board & Master-Clock Cutscene Studio UI (`T_cs`) | `Tested` | UBT `12/12` + `4/4` ok, `Hallorama.Phase1–Phase4` `15/15` ok, 3-tab Director Studio + staging-validated API, `chaos_bot` 1,000 runs OK, `validate data` OK, `pytest` `50/50` |
| **Phase 5** | Multi-District Scaling (`D01`–`D12`) | `Tested` | UBT Editor `17/17` + Game `29/29` ok, `build_district_maps.py --all` (`10 built, 2 skipped_locked_readonly`), 12 OFPA district folders (`3.19 MB` total LFS), `Hallorama.Phase1–Phase5` `18/18` ok, `chaos_bot` `2,000` runs OK (`0.68s`), `validate data` OK (`districts=12`), `pytest` `56/56` |
| **Milestone 1** | Living-World Architecture Upgrade (`ADR-005`–`ADR-011`, `SCHEMA.json` v2 backward-compatible extensions, `assets_manifest.json` zero-copy `vault://` registry, Open-World Chaos Bot `dev`/`release` modes) + `D01`/`D12` lighting & preview-mesh fix | `Tested` | UBT Editor `8/8` ok, `L_D01_Foundry` (`11` actors/OFPA) & `L_D12_Spire` (`8` actors/OFPA) rebuilt, `Hallorama.Phase1–Phase5` `18/18` ok, `validate data` OK (`assets_manifest=1`, `districts=12`), `chaos_bot --runs 2000 --seed 42` OK (`dev` `0.839s`, `release` `0.797s`), `pytest` `59/59` |

## Current Focus
- Milestone 1 + `D01`/`D12` lighting/preview fix verified on `feat/phase6-playable-vertical-slice` (NOT committed yet):
  - `AHalloramaEntityActor` now renders `Intact_0` immediately in the Editor viewport (`OnConstruction`, `PostLoad`, `PostEditChangeProperty`) and for no-`world_var` props in `BeginPlay()`.
  - `build_district_maps.py` merged with Phase 5 (`--all`, LFS-lock-safe skipping, report JSON) plus downward sun (`Rotator(roll=0, pitch=-42, yaw=30)`), `ASkyAtmosphere`, `SkyLight` real-time capture, capped fog density (`<= 0.03`), direct `Intact_0` mesh/material assignment, framed `PlayerStart`/camera, and in-place `--force-overwrite` rebuild for read-only `.umap` files.
  - `DECISIONS.md` updated with `ADR-005`–`ADR-011`; `SCHEMA.json` extended backward-compatibly (`schema_version`: `"1.0.0" | "2.0.0"`) with all 11 optional v2 doc types, `sub_missions`, `composite_clips` (`α+β+γ+δ`), `placements`/`formation`, `vault://` pointers, entity `stats`/refs, and co-op + `trigger_circles`.
  - `data/assets_manifest.json` seeded with 33 SHA-256-verified compiled `assets/` pointers (zero `inbox/` references).
  - `tools/validators/chaos_bot.py` adds `OPEN_HOOK` vs `SOFTLOCK` classification and `--mode dev|release` completion gate enforcement.

## Frozen Constraints Checklist
- [x] `.gitignore` preserved (`inbox/` ignored, `.pytest_cache/` added)
- [x] `.gitattributes` preserved (`lockable` on `*.uasset`/`*.umap`, LFS on `assets/**`)
- [x] `.github/workflows/ci.yml` keeps `git lfs fsck --pointers`, Python 3.13, `requirements-dev.txt`, validate + pytest
- [x] Entity 3-state schema puts `mesh` inside each state (`Intact_0`, `Taken_1`, `Broken_2`) and makes `world_var` optional for generic props
- [x] World variables `AB`, `AC`, `LA`, `SV` defined as `uint8` `0..255` with exact labels & persistence
- [x] `T_m` deadline, `T_cs` cutscene (`auto_duck`, decoupled `face_anim`/`face_offset_sec`), district `fog_mood`/`fog_overrides`, and `quicksave` (`uint8_nonzero`, `parent_save_id` lineage, `fog_mood`) enforced in `SCHEMA.json`
- [x] Frozen laws captured in `DECISIONS.md` and `GEMINI.md`
