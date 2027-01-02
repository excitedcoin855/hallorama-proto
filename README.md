# Hallorama Proto

Schema-validated **Unreal Engine 5.8** prototype spanning **12 floating sky districts (`D01`–`D12`)**, driven one-way from plain-text JSON in `data/` with dirty-flag `WorldState` subscriptions, atomic rolling quicksaves, a Blender + Pillow AI ingest pipeline, a local 3-tab Director Studio, and a deterministic Chaos Bot.

See [GEMINI.md](GEMINI.md) and [DECISIONS.md](DECISIONS.md) for the five frozen architectural laws, and [STATUS.md](STATUS.md) for the Phase 0–5 tracker.

## Quickstart

```powershell
# 1. Clone with Git LFS + lock verification
git clone https://github.com/excitedcoin855/hallorama-proto.git
cd hallorama-proto
git lfs install
git config lfs.locksverify true

# 2. Create Python 3.13 venv & install dev tools
py -3.13 -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r requirements-dev.txt

# 3. Validate data, run 2,000-run Chaos Bot, and run pytest
.\.venv\Scripts\python.exe -m tools.validators.validate data
.\.venv\Scripts\python.exe -m tools.validators.chaos_bot --data data --runs 2000 --seed 42 --max-elapsed-sec 10.0
.\.venv\Scripts\python.exe -m pytest tools/validators -v
```

## Key Workflows

- **Launch 3-Tab Director Studio (`127.0.0.1`):**
  ```powershell
  .\.venv\Scripts\python.exe -m tools.director_ui
  ```
  Tabs: **Entity Shelf** | **Mission Wire Board (+ Districts & Quick Scaffold)** | **Cutscene Studio (`T_cs`)**.
- **Scaffold New Data Docs (Schema-Validated):**
  ```powershell
  .\.venv\Scripts\python.exe -m tools.scaffold district --id D04 --name "Relay Causeway" --biome signal_span --connect D01 D03 D08 --dry-run
  .\.venv\Scripts\python.exe -m tools.scaffold entity --id D04.Beacon.01 --name "Relay Beacon" --district D04 --category beacon
  ```
- **Ingest Raw AI Drops (`inbox/` → `assets/` + `data/entities/`):**
  Drop raw `.glb`/`.fbx`/`.png` files into gitignored `inbox/`, then run `python -m tools.ingest` (requires Blender 4.5 LTS) or click **Ingest** in the Director Studio.
- **Full UE 5.8 Verification Gate:**
  ```powershell
  .\tools\ue_scripts\run_phase5_verify.ps1
  ```

## Repository Map

- `SCHEMA.json` — Draft 2020-12 contract for all `data/` documents.
- `data/` — Single source of truth (`world_vars.json`, `entities/`, `districts/`, `missions/`, `cutscenes/`, `saves/`).
- `assets/` — LFS-tracked compiled outputs (`meshes/*.glb`, `textures/*.png`, `audio/*.wav|.ogg`).
- `inbox/` — Gitignored local staging for raw generative AI outputs.
- `tools/` — `validators/`, `ingest/`, `generators/`, `scaffold/`, `director_ui/`, `ue_scripts/`.
- `game/` — UE 5.8 project (`HalloramaProto` runtime + editor-only `HalloramaProtoEditor` & `ModelContextProtocol`).

For multi-member locking, OFPA rules, and PR hygiene, see [CONTRIBUTING.md](CONTRIBUTING.md).
