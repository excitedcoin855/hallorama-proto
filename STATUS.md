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
| **Milestone 2** | Live Hallorama Studio v3 (7-tab modular zero-CDN LED Box & Wire Console + v2 CRUD + composite workflows + client-side Web Crypto zero-copy `vault://` register + Queue-of-One 12 GB Local AI VRAM Job Broker) | `Tested` | `validate data` OK (`districts=12`, `assets_manifest=1`), `chaos_bot --runs 2000 --seed 42` OK (`dev` `0.938s`, `release` `0.891s`), dual-mode `pytest` `63/63` (unset & `HALLORAMA_REQUIRE_UE_OUTPUTS=1`), repo `data/` & `assets/` untouched |
| **Phase 6** | Playable Vertical Slice (`D01` -> `D12`), Enhanced Input Character/Controller/GameMode, In-World Interactions & Sky-Warp Pads, Minimal Pure-Slate HUD, Real AI 3D/Audio `inbox/` Pipeline & Validator Schema Cache | `Tested` | UBT Editor `16.12s` + Game `33.34s` ok, `sync_audio.py` ok (`total=0`), `L_D01_Foundry` (`12` actors/OFPA) & `L_D12_Spire` (`9` actors/OFPA) rebuilt + 12-district report refreshed, `Hallorama.Phase1–Phase6` `22/22` ok, `validate data` ok, `chaos_bot --runs 2000 --seed 42` ok (`dev` `0.124s`, `release` `0.123s`), dual-mode `pytest` `69/69` (`9.73s` unset / `9.32s` UE-required), repo `data/` & `assets/` clean |

## Current Focus
- Phase 6 verified on `feat/phase6-playable-vertical-slice` (NOT committed yet):
  - Playable C++ vertical slice (`AHalloramaCharacter`, `AHalloramaPlayerController` with GC-safe `UPROPERTY(Transient) TObjectPtr<...>` Enhanced Input, `AHalloramaGameMode`, `UHalloramaInteractableComponent`, `AHalloramaWarpPadActor`, `UHalloramaHUDSubsystem`, `SHalloramaGameplayHUD`).
  - Live-only `FTimerHandle` clocks in `UHalloramaDeadlineSubsystem`, `UHalloramaCutsceneSubsystem`, and `UHalloramaSkyWarpSubsystem` (zero `Tick()` polling; headless tests remain 100% deterministic).
  - Pure Python 3.13 stdlib `tools/ingest/audio_ingest.py` + `tools/ue_scripts/sync_audio.py` + embedded-texture extraction in `blender_normalize_mesh.py` + Studio `/api/ingest` audio routing.
  - Validator `_SCHEMA_CACHE` keyed by `(resolved, st_mtime_ns, st_size)` delivering ~15× speedup on `pytest` (`9.32s`–`9.73s`) and `0.123s`–`0.124s` on 2,000-run Chaos Bot.
  - `L_D01_Foundry` and `L_D12_Spire` rebuilt with `AHalloramaGameMode`, Sky-Warp pads, and interactive `D01.PowerCore.01`, `D01.Watchtower.02`, `D12.SkyGate.01`, `D12.AriaRescue` (`D02`–`D11` untouched).

## Frozen Constraints Checklist
- [x] `.gitignore` preserved (`inbox/` ignored, `.pytest_cache/` added)
- [x] `.gitattributes` preserved (`lockable` on `*.uasset`/`*.umap`, LFS on `assets/**`)
- [x] `.github/workflows/ci.yml` keeps `git lfs fsck --pointers`, Python 3.13, `requirements-dev.txt`, validate + pytest
- [x] Entity 3-state schema puts `mesh` inside each state (`Intact_0`, `Taken_1`, `Broken_2`) and makes `world_var` optional for generic props
- [x] World variables `AB`, `AC`, `LA`, `SV` defined as `uint8` `0..255` with exact labels & persistence
- [x] `T_m` deadline, `T_cs` cutscene (`auto_duck`, decoupled `face_anim`/`face_offset_sec`), district `fog_mood`/`fog_overrides`, and `quicksave` (`uint8_nonzero`, `parent_save_id` lineage, `fog_mood`) enforced in `SCHEMA.json`
- [x] Frozen laws captured in `DECISIONS.md` and `GEMINI.md`
