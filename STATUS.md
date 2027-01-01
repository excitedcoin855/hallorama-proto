# STATUS.md — Hallorama Proto Phase Tracker

| Phase | Scope | Status | Verification Gate |
| --- | --- | --- | --- |
| **Phase 0** | Foundation & Validation Harness (`SCHEMA.json`, `world_vars.json`, sample `data/` fixtures, `GEMINI.md`, `DECISIONS.md`, `tools/validators`, CI) | `Tested` | `python -m tools.validators.validate data` & `python -m pytest tools/validators -v` |
| **Phase 1** | Unreal Shell, Master Material (`/Game/Materials/M_Hallorama_Shared`), Dirty-Flag `WorldState`, Atomic Quicksave (`save.tmp`, 5-slot ring + Decision Anchors) & F1 Dev Bar | `Tested` | UBT `17/17` ok, `build_master_material.py` & `build_sandbox_map.py` 0 errors, `Hallorama.Phase1` 6/6 ok, `validate data` ok, `pytest` 34/34 passed |
| **Phase 2** | `inbox/` AI Auto-Ingest via Blender `bpy` + `Pillow`, 3-State Sync, Entity Shelf UI & Sky-Warp Fog Sandbox | `Planned` | End-to-end `inbox/` -> `assets/` ingest & 3-state swap test |
| **Phase 3** | 2-District Vertical Slice (`D01`->`D12`), `T_m` Rescue Loop & Chaos Bot | `Planned` | Full `AB`/`AC`/`LA`/`SV` playthrough + Chaos Bot soak test |
| **Phase 4** | Mission Wire Board & Master-Clock Cutscene Studio UI (`T_cs`) | `Planned` | Live edit push into UE + `skip_if_absent` & music end-behavior tests |
| **Phase 5** | Multi-District Scaling (`D01`–`D12`) | `Planned` | All 12 districts validated, fog/streaming perf budgets met |

## Current Focus
- Phase 1 verified on `feat/phase1-runtime-shell` (`HalloramaProtoEditor` UE 5.8.1 compiled with MSVC `14.44.35214` + SDK `10.0.22621.0`, `M_Hallorama_Shared` + 3 MIs + `L_Phase1_Sandbox.umap` built with 0 errors, `Hallorama.Phase1` 6/6 passed, `VALIDATION OK`, 34/34 pytest passed in both modes). Ready for user audit and commit (do not commit yet).
- Note on rolling-ring lineage: `parent_save_id` preserves historical lineage even after an older ring slot rotates off disk after 5+ quicksaves; Decision Anchors never rotate out and stay permanently addressable.
- Note on OFPA: `ULevel::SetUseExternalActors` is not exposed directly on UE 5.8 Python `unreal.Level`, so `L_Phase1_Sandbox.umap` was saved as a clean single-file map; toggle **Use External Actors** in Editor World Settings (or add an editor-only C++ helper in Phase 2) to split actors into `__ExternalActors__/`.

## Frozen Constraints Checklist
- [x] `.gitignore` preserved (`inbox/` ignored, `.pytest_cache/` added)
- [x] `.gitattributes` preserved (`lockable` on `*.uasset`/`*.umap`, LFS on `assets/**`)
- [x] `.github/workflows/ci.yml` keeps `git lfs fsck --pointers`, Python 3.13, `requirements-dev.txt`, validate + pytest
- [x] Entity 3-state schema puts `mesh` inside each state (`Intact_0`, `Taken_1`, `Broken_2`) and makes `world_var` optional for generic props
- [x] World variables `AB`, `AC`, `LA`, `SV` defined as `uint8` `0..255` with exact labels & persistence
- [x] `T_m` deadline, `T_cs` cutscene (`auto_duck`, decoupled `face_anim`/`face_offset_sec`), district `fog_mood`/`fog_overrides`, and `quicksave` (`uint8_nonzero`, `parent_save_id` lineage, `fog_mood`) enforced in `SCHEMA.json`
- [x] Frozen laws captured in `DECISIONS.md` and `GEMINI.md`
