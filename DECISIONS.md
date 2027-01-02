# DECISIONS.md — Hallorama Proto Architecture & Frozen Laws

This document records the frozen architectural laws and binding Phase 0 design decisions. Any change requires an explicit ADR update and schema migration.

## Frozen Laws

### Law 1 — Plain-Text JSON Single Source of Truth + One-Way Push
Plain-text JSON files under `data/` are the single source of truth for world variables, entities, districts, missions, cutscenes, and save schemas. Unreal Engine (`game/`) consumes these files through a **one-way push** import/sync path. **No dual-serialization**: do not maintain parallel authoritative copies in Blueprints, DataTables, or `.uasset` binaries.

### Law 2 — Dirty-Flag Subscriptions Only (Zero Per-Frame Variable Polling)
All gameplay, visual, audio, and UI reactions to `WorldState` changes MUST use **dirty-flag subscriptions** (event dispatch on actual value change). **Per-frame polling of world variables** in `Tick()` or Blueprint Event Tick is strictly forbidden.

### Law 3 — PS2 Low-Poly + Modern AAA Volumetric Fog Hybrid Visuals
The art direction pairs crisp PS2-era low-poly geometry and compact PNG textures with modern AAA volumetric fog, scattering, and atmospheric lighting. Every entity and district binds to the shared master material constant `"/Game/Materials/M_Hallorama_Shared"`.

### Law 4 — Atomic `save.tmp` Quicksaves, 5-Slot Rolling Ring & Decision Anchors
Saves are written to `save.tmp`, flushed, and atomically replaced onto the target file to eliminate torn/corrupt writes.
- Standard quicksaves use a **5-slot rolling ring** (`save_type: "quick_ring"`, `slot_index` in `0..4`).
- Critical narrative junctions snapshot as **Decision Anchors** (`save_type: "decision_anchor"`, explicit `anchor_id`).

### Law 5 — Raw AI Outputs Stay in Gitignored `inbox/`
All raw generative AI meshes, textures, and audio land strictly in `inbox/` (gitignored). Only cleaned, normalized outputs processed into `assets/meshes/*.glb`, `assets/textures/*.png`, and `assets/audio/*.wav|*.ogg` may be referenced by `data/` or committed via Git LFS.

---

## Phase 0 Decision Records

### ADR-001: Entity 3-State Schema With Per-State Portable `mesh`
- **Decision:** Every entity JSON declares `states.Intact_0` (`0`), `states.Taken_1` (`1`), and `states.Broken_2` (`2`). Each state slot owns its own `mesh` path (`assets/meshes/*.glb`) and optional `texture` (`assets/textures/*.png`). Top-level `mesh_ref` is disallowed. `master_material` is locked to `const "/Game/Materials/M_Hallorama_Shared"`. Optional `ue_asset_path` is permitted for Unreal import bindings without breaking portability.
- **Rationale:** Damaged, taken, and intact states frequently require distinct geometry/UV layouts, and repo-relative paths keep CI validation independent of Unreal Engine.

### ADR-002: `uint8` World Variables (`0..255`) With Persistence Tiers
- **Decision:** All world variables are unsigned 8-bit integers (`0..255`) declared in `data/world_vars.json` with persistence modes `echo`, `locked` (or `volatile`). Initial canonical variables:
  - `AB` — `D01.PowerCore.01` (`0=Online`, `1=Taken`, `2=Destroyed`), persistence `echo`
  - `AC` — `D01.Watchtower.02` (`0=Intact`, `1=Sabotaged`, `2=Rewired`), persistence `echo`
  - `LA` — `D12.SkyGate.01` (`0=Powered_Shut`, `1=Forced_Open`, `2=Sealed_Forever`), persistence `locked`
  - `SV` — `D12.AriaRescue` (`0=Pending`, `1=Saved_In_Time`, `2=Lost_Expired`), persistence `locked`
- **Rationale:** Compact `uint8` storage keeps dirty-flag diffs, atomic save serialization, and Chaos Bot state-space exploration fast and deterministic.

### ADR-003: Dual-Clock Contracts (`T_m` Mission Deadlines & `T_cs` Cutscenes)
- **Decision:**
  - Mission deadlines (`clock: "T_m"`) require `pause_in_cutscene` (bool), `include_teleport_travel` (bool), `fallback_rule` (`"EMPTY" | "FALLEN_BEACON" | "RIVAL_SOLO"`), and a concrete `fallback_action` object.
  - Cutscenes (`clock: "T_cs"`) require `music.fade_in_sec`, `music.fade_out_sec`, `music.end_behavior` (`"Stop" | "Fade_Out" | "Carry_To_Gameplay"`), and `skip_if_absent` (bool) on every `dialogue_cues` entry.
- **Rationale:** Explicit clock and absence rules guarantee deterministic behavior when players warp between districts, pause inside cinematics, or trigger cutscenes after entities have already been taken/destroyed.

### ADR-004: Repository Hygiene & LFS Locking
- **Decision:** Preserve `.gitignore` (`inbox/` ignored, UE local caches ignored) and `.gitattributes` (`lockable` on `*.uasset`/`*.umap`, Git LFS on `assets/**/*.glb|fbx|png|wav|ogg`). CI runs `git lfs fsck --pointers` on Python 3.13 with `requirements-dev.txt`, `python -m tools.validators.validate data`, and `python -m pytest tools/validators -v`.

---

## Milestone 1 Decision Records (Living-World Architecture Upgrade)

### ADR-005: Dynamic Sparse `WorldState` (`TMap<FName, uint8>` + `GameplayTags`)
- **Decision:** Extend the runtime state model to support dynamic sparse `FName` keys (`^[A-Za-z][A-Za-z0-9_.]{1,47}$`) and hierarchical `GameplayTags` while keeping legacy 2-letter canonical keys (`AB`, `AC`, `LA`, `SV`) frozen and backward-compatible. Only non-zero values serialize into atomic delta saves, and dirty-flag change subscriptions remain mandatory (zero per-frame polling).
- **Rationale:** Scaling to dozens of districts, sub-missions, and emergent systems requires extensible keys and semantic tags without breaking Phase 0–5 fixtures or bloating save files.

### ADR-006: Global Signal Bus Portals (`Emit` / `Listen`)
- **Decision:** Cross-district missions, cutscenes, dialogue trees, AI behaviors, and destruction rules interlink through named Signal Bus Portals (`SIG_<Scope>_<Name>`) defined in `data/signals/*.json`. Producers emit signals without holding direct references to downstream consumers.
- **Rationale:** Decouples district cartridges and eliminates fragile cross-file ID spaghetti while remaining deterministic and statically validatable.

### ADR-007: Open-World Chaos Bot (`OPEN_HOOK` vs `SOFTLOCK` & `--mode=release`)
- **Decision:** Default `dev` mode classifies declared unfinished hooks (`open_hook: true` on signals, missions, or steps) as non-fatal **`OPEN_HOOK`** warnings, while keeping unreachable outcomes, cycles, orphan hard references, and missing `skip_if_absent` guards as fatal **`SOFTLOCK`** errors. Passing `--mode=release` activates the **Game Completion Gate** (`data/completion_gates/*.json`), failing if open hooks remain when `forbid_open_hooks: true` or if required districts/outcomes/signals are missing.
- **Rationale:** Lets open-world content evolve iteratively without blocking daily PRs, while guaranteeing shipping builds have zero dangling threads.

### ADR-008: Zero-Copy External Asset Pointer Registry & Queue-of-One VRAM Job Broker
- **Decision:** `data/assets_manifest.json` registers compiled assets and zero-copy external pointers (`assets/...` or `vault://...` URIs, never `inbox/`) with logical `asset_id`, SHA-256 digest, byte size, optional `ue_asset_path`, and VRAM budget metadata. Local generative AI jobs (3D mesh, TTS voice, music, diffusion) run strictly through a **Queue-of-One VRAM Job Broker** (single active GPU worker guarded by a lockfile under gitignored `logs/`).
- **Rationale:** Prevents binary duplication across JSON/LFS and prevents local GPU OOM collisions when multiple creative tools run concurrently.

### ADR-009: Modular Game Cartridge Layout (`GameFeatures` + `ModularGameplay`)
- **Decision:** Future vertical/district mechanics are packaged as isolated UE `GameFeatures` cartridges under `game/Plugins/GameFeatures/<Cartridge>/` using `ModularGameplay` components injected into characters/worlds, keeping the core `HalloramaProto` module compact.
- **Rationale:** Supports independent iteration, toggling, and testing of district-specific mechanics without bloating the core runtime shell.

### ADR-010: Unified GAS Ability Box & StateTree AI Behavior Box
- **Decision:** Player gadgets, spells, and traversal actions share one data-driven **Ability Box** (`data/abilities/*.json`) targeting Unreal's Gameplay Ability System (`GameplayAbilities`, `GameplayTags`). NPC, companion, and enemy logic shares one **StateTree AI Behavior Box** (`data/ai_behaviors/*.json`) transitioning strictly on dirty-flag `WorldState` and Signal Bus events.
- **Rationale:** One authoring schema and runtime pipeline avoids duplicating cooldown, cost, tag-blocking, and transition logic across separate gadget/spell/AI systems.

### ADR-011: UE 5.8 GASP / Mover Fluidity Backbone & Composite Animation Clips
- **Decision:** Character locomotion and traversal target UE 5.8's Game Animation Sample (`GASP`) / `Mover` fluidity backbone layered beneath the PS2 low-poly visual law. `data/animation_sequences/*.json` models both single clips and composite multi-segment clips (`α+β+γ+δ` slots) with notifies for signals, audio, and VFX.
- **Rationale:** Delivers modern responsive movement and authored composite animation blends while keeping timing contracts declarative and CI-validatable.
