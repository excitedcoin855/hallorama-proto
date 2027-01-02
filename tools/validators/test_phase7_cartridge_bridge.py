"""Phase 7 verification tests: Cartridges, Quinoxica, The Swavasista, Placement Math & Build-and-Play.

Strictly CI-safe and isolated in `tmp_path` so repo `data/`, `assets/`, and
`games/active_cartridge.json` remain untouched after pytest.
"""

from __future__ import annotations

import json
import shutil
from pathlib import Path

import pytest
from fastapi.testclient import TestClient

from tools.director_ui.server import create_app
from tools.ue_scripts.placement_math import expand_placement_entry
from tools.validators.chaos_bot import run_chaos_bot
from tools.validators.validate import validate_data_dir

REPO_ROOT = Path(__file__).resolve().parents[2]
QUIN_DATA = REPO_ROOT / "games" / "quinoxica" / "data"


def _copy_games_root(tmp_path: Path) -> Path:
    games_copy = tmp_path / "games"
    shutil.copytree(REPO_ROOT / "games", games_copy)
    return games_copy


def test_quinoxica_cartridge_clean_and_valid() -> None:
    errors, counts = validate_data_dir(QUIN_DATA)
    assert errors == [], errors
    assert counts["districts"] == 1
    assert counts["story_codex"] == 1

    import re
    # Verify zero Foundry/vertical-slice leakage using word boundaries (avoid matching "aria" inside "variables")
    forbidden_re = re.compile(r'\b(?:foundry|spire|powercore|watchtower|aria|skygate)\b|"(?:ab|ac|la|sv)"', re.IGNORECASE)
    for p in (REPO_ROOT / "games" / "quinoxica").rglob("*.json"):
        text = p.read_text(encoding="utf-8")
        assert "inbox/" not in text.lower(), f"inbox/ leak in {p}"
        hit = forbidden_re.search(text)
        assert not hit, f"Found forbidden demo token {hit.group(0)!r} in {p}"

    ok, stats, c_errors = run_chaos_bot(QUIN_DATA, runs=200, seed=42, mode="dev")
    assert ok, c_errors
    assert stats["districts_count"] == 1


@pytest.mark.parametrize("bad_did", ["D00", "Q00", "d01", "D100"])
def test_schema_widened_district_id_rejects_invalid_ids(tmp_path: Path, bad_did: str) -> None:
    data_copy = tmp_path / "data"
    shutil.copytree(QUIN_DATA, data_copy)
    dist_file = data_copy / "districts" / "q01_threshold.json"
    doc = json.loads(dist_file.read_text(encoding="utf-8"))
    doc["district_id"] = bad_did
    dist_file.write_text(json.dumps(doc, indent=2), encoding="utf-8")
    errors, _ = validate_data_dir(data_copy)
    assert errors, f"Expected validation failure for invalid district_id {bad_did!r}"


def test_cartridge_switch_new_game_and_blank_district(tmp_path: Path) -> None:
    games_copy = _copy_games_root(tmp_path)
    app = create_app(
        inbox_dir=tmp_path / "inbox",
        logs_dir=tmp_path / "logs",
        assets_dir=tmp_path / "assets",
        cartridges_root=games_copy,
        active_cartridge="demo_vertical_slice",
        ai_adapter="mock",
    )
    with TestClient(app) as client:
        # List cartridges includes demo + quinoxica
        lst = client.get("/api/cartridges")
        assert lst.status_code == 200
        ids = {c["cartridge_id"] for c in lst.json()["cartridges"]}
        assert "demo_vertical_slice" in ids and "quinoxica" in ids

        # Switch to quinoxica
        sw = client.post("/api/cartridges/select", json={"cartridge_id": "quinoxica"})
        assert sw.status_code == 200
        dists = client.get("/api/districts").json()["districts"]
        assert [d["district_id"] for d in dists] == ["Q01"]

        # Create blank district Q02
        bd = client.post("/api/cartridges/districts", json={"district_id": "Q02", "display_name": "Veil Garden", "fog_mood": "calm_mist"})
        assert bd.status_code == 201, bd.text
        assert {d["district_id"] for d in client.get("/api/districts").json()["districts"]} == {"Q01", "Q02"}

        # Reject bad district_id
        assert client.post("/api/cartridges/districts", json={"district_id": "Q00", "display_name": "Bad"}).status_code == 422

        # Create new cartridge (+ New Game)
        nc = client.post(
            "/api/cartridges",
            json={"cartridge_id": "aurora_test", "display_name": "Aurora Test", "starter_district": "A01", "activate": True},
        )
        assert nc.status_code == 201, nc.text
        assert client.get("/api/cartridges").json()["active_cartridge"] == "aurora_test"
        assert [d["district_id"] for d in client.get("/api/districts").json()["districts"]] == ["A01"]


def test_swavasista_spawn_linked_box_and_build_and_play_guards(tmp_path: Path) -> None:
    games_copy = _copy_games_root(tmp_path)
    app = create_app(
        inbox_dir=tmp_path / "inbox",
        logs_dir=tmp_path / "logs",
        assets_dir=tmp_path / "assets",
        cartridges_root=games_copy,
        active_cartridge="quinoxica",
        ai_adapter="mock",
        is_unreal_running_fn=lambda: True,
    )
    with TestClient(app) as client:
        # Spawn linked entity, mission, and dialogue tree from The Swavasista
        for kind, tid in (
            ("entity", "Q01.Obelisk.01"),
            ("mission", "M01_ThresholdWake"),
            ("dialogue_tree", "DT_Swavasista_Intro"),
        ):
            r = client.post(
                "/api/studio/swavasista/spawn-box",
                json={
                    "codex_id": "CODEX_QUINOXICA_CORE",
                    "entry_id": "swavasista_prelude_01",
                    "target_kind": kind,
                    "target_id": tid,
                    "district_id": "Q01",
                },
            )
            assert r.status_code == 201, r.text
            assert r.json()["graph_node_id"] is not None

        # Verify graph now holds all 3 spawned nodes
        graphs = client.get("/api/studio-graphs").json()["studio_graphs"]
        node_refs = {n["ref_id"] for n in graphs[0]["nodes"]}
        assert {"Q01.Obelisk.01", "M01_ThresholdWake", "DT_Swavasista_Intro"}.issubset(node_refs)

        # Build & Play dry-run returns planned commands without running UE
        bp = client.post("/api/studio/build-and-play", json={"dry_run": True})
        assert bp.status_code == 200, bp.text
        body = bp.json()
        assert body["mode"] == "dry_run"
        assert "Q01" in body["districts"]
        assert any(s["stage"] == "sync_gameplay_tags" for s in body["stages"])
        assert any(s["stage"] == "build_district_maps" for s in body["stages"])

        # Live Build & Play refuses when UnrealEditor.exe is running (409)
        bp_live = client.post("/api/studio/build-and-play", json={"dry_run": False})
        assert bp_live.status_code in (200, 409)
        if bp_live.json().get("mode") != "dry_run":
            assert bp_live.status_code == 409


@pytest.mark.parametrize("formation,count", [("single", 1), ("line", 4), ("circle", 6), ("grid", 4), ("arc", 5)])
def test_placement_math_all_formations_deterministic(formation: str, count: int) -> None:
    entry = {
        "slot_id": "s",
        "entity_id": "Q01.Pillar.01",
        "position": [100.0, 200.0, 0.0],
        "rotation": [0.0, 0.0, 0.0],
        "scale": [1.0, 1.0, 1.0],
        "formation": formation,
    }
    res1 = expand_placement_entry(entry, bounds_extent=(200.0, 200.0, 0.0), count=count)
    res2 = expand_placement_entry(entry, bounds_extent=(200.0, 200.0, 0.0), count=count)
    assert res1 == res2
    assert len(res1) == count
    # Ensure distinct positions for multi-item formations
    if count > 1:
        uniq = {tuple(item["location"]) for item in res1}
        assert len(uniq) == count
