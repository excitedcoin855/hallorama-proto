# GEMINI.md — Hallorama Proto Agent & Developer Guide

This repository (`hallorama-proto`) is a clean, schema-validated Unreal Engine 5 prototype spanning districts `D01`–`D12`.

## Frozen Architectural Laws (Non-Negotiable)

1. **Single Source of Truth (One-Way Push):** Plain-text JSON files under `data/` are the sole source of truth. Data flows **one-way** from `data/` into Unreal Engine (`game/`). Dual-serialization is forbidden — never author competing state definitions inside Blueprints, DataTables, or `.uasset` binaries.
2. **Dirty-Flag Subscriptions Only:** World-state consumers react strictly through dirty-flag change subscriptions on `WorldState` variables (`uint8` `0..255`). **Zero per-frame variable polling** in `Tick()` or Blueprint Event Tick.
3. **Hybrid Visual Law:** PS2-era low-poly geometry and crisp low-res textures paired with modern AAA volumetric fog, scattering, and lighting. All entities and districts bind to the shared master material `"/Game/Materials/M_Hallorama_Shared"`.
4. **Atomic Quicksaves & Decision Anchors:** Runtime saves write atomically via `save.tmp` followed by an atomic rename/replace. Standard quicksaves use a **5-slot rolling ring** (`save_type: "quick_ring"`, `slot_index: 0..4`). Key narrative branch points create immutable **Decision Anchors** (`save_type: "decision_anchor"`, `anchor_id`).
5. **Raw AI Staging Isolation:** All raw generative AI outputs stay exclusively in the gitignored `inbox/` directory. No document in `data/` or committed asset under `assets/` may reference `inbox/`.

## Repository Layout

- `SCHEMA.json` — Draft 2020-12 JSON Schema covering all `data/` document types.
- `DECISIONS.md` — Frozen laws and architectural decision records.
- `STATUS.md` — Phase 0–5 tracker.
- `data/`
  - `world_vars.json` — Canonical `uint8` (`0..255`) world variables (`AB`, `AC`, `LA`, `SV`, etc.).
  - `entities/` — 3-state entity definitions (`Intact_0`, `Taken_1`, `Broken_2`), each state owning its portable `mesh` path (`assets/meshes/*.glb`) and optional `texture` (`assets/textures/*.png`).
  - `districts/` — District atmosphere, entity bindings, and warp topology (`D01`–`D12`).
  - `missions/` — Mission flow and `T_m` deadlines (`pause_in_cutscene`, `include_teleport_travel`, `fallback_rule`, `fallback_action`).
  - `cutscenes/` — Master-clock `T_cs` cutscenes with music fades/end behavior and `dialogue_cues` (`skip_if_absent`).
  - `saves/` — Schema-validated save fixtures/templates (`quick_ring` and `decision_anchor`). Runtime saves go to `game/Saved/SaveGames/` atomically via `save.tmp`.
- `assets/` — LFS-tracked clean compiled outputs (`meshes/*.glb`, `textures/*.png`, `audio/*.wav|.ogg`).
- `inbox/` — Gitignored local staging for raw AI outputs.
- `tools/`
  - `validators/` — Data validator (`python -m tools.validators.validate data`) and pytest suite.
  - `ingest/` — (Phase 2) Blender `bpy` + `Pillow` pipeline turning `inbox/` raw outputs into clean `assets/`.
  - `generators/` — (Phase 3+) Chaos Bot and procedural helpers.
  - `director_ui/` — (Phase 2/4) Entity Shelf UI, Mission Wire Board, Cutscene Studio UI.
- `game/` — (Phase 1+) Unreal Engine 5 project (`*.uasset`/`*.umap` locked via Git LFS).

## Validation Commands

Use the local Python 3.13 virtual environment (`.venv`):

```powershell
.\.venv\Scripts\python.exe -m tools.validators.validate data
.\.venv\Scripts\python.exe -m pytest tools/validators -v
```

Never bypass `.gitignore` (keep `inbox/` ignored) or `.gitattributes` (keep `lockable` on `*.uasset`/`*.umap` and LFS tracking on `assets/**`).
