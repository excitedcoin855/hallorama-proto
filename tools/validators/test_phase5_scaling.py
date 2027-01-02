from __future__ import annotations

import json
import os
import shutil
from pathlib import Path

import pytest
from fastapi.testclient import TestClient

from tools.director_ui.server import create_app
from tools.scaffold.__main__ import main as scaffold_cli_main
from tools.scaffold.builders import ScaffoldError, dispatch_scaffold
from tools.validators.chaos_bot import eval_district_fog_mood, run_chaos_bot
from tools.validators.validate import REPO_ROOT, validate_data_dir

DATA_DIR = REPO_ROOT / "data"


def test_chaos_bot_2000_runs_full_12_districts_fast_and_deterministic() -> None:
    ok1, stats1, errs1 = run_chaos_bot(DATA_DIR, runs=2000, seed=42, max_elapsed_sec=5.0)
    ok2, stats2, errs2 = run_chaos_bot(DATA_DIR, runs=2000, seed=42, max_elapsed_sec=5.0)
    assert ok1, errs1
    assert ok2, errs2
    assert stats1["districts_count"] == 12
    assert stats1["runs_completed"] == 2000
    assert stats1["elapsed_sec"] < 5.0
    assert stats1["fog_mood_transitions"] > 0
    for key in ("outcomes_hit", "locked_rejections", "warps", "saves_restored", "cue_skips", "deadlines_expired", "fog_mood_transitions"):
        assert stats1[key] == stats2[key]


def test_chaos_bot_catches_isolated_district(tmp_path: Path) -> None:
    data = tmp_path / "data"
    shutil.copytree(DATA_DIR, data)
    isolated = {
        "schema_type": "district",
        "schema_version": "1.0.0",
        "district_id": "D10",
        "display_name": "Isolated Test",
        "biome_tag": "void",
        "master_material": "/Game/Materials/M_Hallorama_Shared",
        "fog_mood": "calm_mist",
        "atmosphere": {
            "fog_density": 0.05,
            "fog_color_hex": "#334455",
            "volumetric_scattering": 2.0,
            "sky_tint_hex": "#667788",
            "ambient_intensity": 0.5,
        },
        "entities": [],
        "connected_districts": [],
    }
    (data / "districts" / "d10_weather_mast.json").write_text(json.dumps(isolated), encoding="utf-8")
    ok, _, errors = run_chaos_bot(data, runs=50, seed=42)
    assert not ok
    assert any("ISOLATED_DISTRICT" in e for e in errors)


def test_fog_override_last_match_precedence_matches_cpp() -> None:
    d04 = json.loads((DATA_DIR / "districts" / "d04_relay_causeway.json").read_text(encoding="utf-8"))
    d08 = json.loads((DATA_DIR / "districts" / "d08_echo_crossing.json").read_text(encoding="utf-8"))
    d11 = json.loads((DATA_DIR / "districts" / "d11_lantern_steps.json").read_text(encoding="utf-8"))
    d12 = json.loads((DATA_DIR / "districts" / "d12_spire.json").read_text(encoding="utf-8"))

    assert eval_district_fog_mood(d04, {"AB": 2, "AC": 2, "LA": 0, "SV": 0}) == "storm_amber"
    assert eval_district_fog_mood(d08, {"AB": 0, "AC": 2, "LA": 0, "SV": 1}) == "calm_mist"
    assert eval_district_fog_mood(d08, {"AB": 0, "AC": 2, "LA": 0, "SV": 0}) == "storm_amber"
    assert eval_district_fog_mood(d11, {"AB": 0, "AC": 0, "LA": 2, "SV": 2}) == "echo_corrupt"
    assert eval_district_fog_mood(d12, {"AB": 2, "AC": 0, "LA": 0, "SV": 0}) == "echo_corrupt"


def test_scaffold_cli_isolated_in_tmp_path(tmp_path: Path) -> None:
    data = tmp_path / "data"
    shutil.copytree(DATA_DIR, data)

    rc = scaffold_cli_main([
        "--data", str(data), "entity",
        "--id", "D04.RelayBeacon.01",
        "--name", "Relay Beacon",
        "--district", "D04",
        "--category", "beacon",
    ])
    assert rc == 0
    rc = scaffold_cli_main([
        "--data", str(data), "mission",
        "--id", "M02_RelayCheck",
        "--title", "Relay Check",
        "--source", "D01",
        "--target", "D04",
    ])
    assert rc == 0
    rc = scaffold_cli_main([
        "--data", str(data), "cutscene",
        "--id", "CS_D04_Signal",
        "--district", "D04",
        "--duration", "12",
    ])
    assert rc == 0

    errors, counts = validate_data_dir(data)
    assert errors == [], errors
    assert counts["entities"] >= 8
    assert counts["missions"] == 2
    assert counts["cutscenes"] == 2

    # Duplicate ID rejected cleanly
    with pytest.raises(ScaffoldError):
        dispatch_scaffold("district", {"id": "D01", "name": "Dup", "biome": "mist", "connect": ["D02"]}, data_dir=data)

    # Path traversal rejected cleanly
    with pytest.raises(ScaffoldError):
        dispatch_scaffold("entity", {"id": "D04.Bad", "name": "Bad", "district": "D04", "reuse_mesh": "assets/meshes/../../secret.glb"}, data_dir=data)


def test_director_api_scaffold_strict_422_and_dry_run() -> None:
    client = TestClient(create_app())
    before = {p.name for p in (DATA_DIR / "entities").glob("*.json")}

    # Invalid kind -> 422
    assert client.post("/api/scaffold", json={"kind": "invalid", "params": {}}).status_code == 422
    # Duplicate district -> 422
    assert client.post("/api/scaffold", json={"kind": "district", "params": {"id": "D01", "name": "Dup", "biome": "mist", "connect": ["D02"]}}).status_code == 422
    # Path traversal -> 422
    assert client.post("/api/scaffold", json={"kind": "entity", "params": {"id": "D04.Bad.01", "name": "Bad", "district": "D04", "reuse_mesh": "assets/meshes/../bad.glb"}}).status_code == 422
    # Dry-run valid entity -> 201 without writing to disk
    res = client.post("/api/scaffold", json={"kind": "entity", "dry_run": True, "params": {"id": "D04.DryRun.01", "name": "Dry Run", "district": "D04", "category": "beacon"}})
    assert res.status_code == 201
    assert res.json()["dry_run"] is True

    after = {p.name for p in (DATA_DIR / "entities").glob("*.json")}
    assert before == after


def test_phase5_all_12_ofpa_maps_if_required() -> None:
    report_path = REPO_ROOT / "game" / "Saved" / "Logs" / "district_map_build_report.json"
    if not report_path.exists():
        if os.environ.get("HALLORAMA_REQUIRE_UE_OUTPUTS") == "1":
            pytest.fail(f"Missing required UE output: {report_path}")
        pytest.skip("UE district map report not present on this host")

    report = json.loads(report_path.read_text(encoding="utf-8"))
    assert report["total"] == 12
    ids = {d["district_id"] for d in report["districts"]}
    assert ids == {f"D{i:02d}" for i in range(1, 13)}

    for entry in report["districts"]:
        rel = entry["map_path"].removeprefix("/Game/").split("/")
        ext_dir = REPO_ROOT / "game" / "Content" / "__ExternalActors__" / Path(*rel)
        assert ext_dir.is_dir(), f"Missing OFPA folder: {ext_dir}"
        assert any(ext_dir.rglob("*.uasset")), f"Empty OFPA folder: {ext_dir}"
