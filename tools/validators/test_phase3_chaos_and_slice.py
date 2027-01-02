from __future__ import annotations

import json
import os
import shutil
from pathlib import Path

import pytest

from tools.validators.chaos_bot import run_chaos_bot
from tools.validators.validate import REPO_ROOT

DATA_DIR = REPO_ROOT / "data"
SYNC_REPORT_PATH = REPO_ROOT / "game" / "Saved" / "Logs" / "entity_sync_report.json"
INGEST_P3_PATH = REPO_ROOT / "logs" / "ingest_report_phase3.json"
D01_EXT = REPO_ROOT / "game" / "Content" / "__ExternalActors__" / "Maps" / "L_D01_Foundry"
D12_EXT = REPO_ROOT / "game" / "Content" / "__ExternalActors__" / "Maps" / "L_D12_Spire"
REQUIRE_UE = os.environ.get("HALLORAMA_REQUIRE_UE_OUTPUTS") == "1"


def _copy_data(tmp_path: Path) -> Path:
    dest = tmp_path / "data"
    shutil.copytree(DATA_DIR, dest)
    return dest


def test_chaos_bot_1000_runs_pass_and_deterministic() -> None:
    ok1, stats1, errs1 = run_chaos_bot(DATA_DIR, runs=1000, seed=42)
    ok2, stats2, errs2 = run_chaos_bot(DATA_DIR, runs=1000, seed=42)
    assert ok1 and errs1 == []
    assert ok2 and errs2 == []
    stats1.pop("elapsed_sec", None)
    stats2.pop("elapsed_sec", None)
    assert stats1 == stats2
    assert stats1["runs_completed"] == 1000
    assert stats1["outcomes_hit"].get("aria_saved", 0) > 0
    assert stats1["outcomes_hit"].get("aria_lost", 0) > 0


def test_chaos_bot_catches_injected_softlock(tmp_path: Path) -> None:
    data = _copy_data(tmp_path)
    mission_path = data / "missions" / "m01_aria_rescue.json"
    mdoc = json.loads(mission_path.read_text(encoding="utf-8"))
    # Only allow aria_saved when SV==1; setting SV=2 locks out the sole outcome -> hard softlock!
    mdoc["outcomes"] = [o for o in mdoc["outcomes"] if o["outcome_id"] == "aria_saved"]
    mission_path.write_text(json.dumps(mdoc, indent=2), encoding="utf-8")

    ok, _, errors = run_chaos_bot(data, runs=200, seed=7)
    assert not ok
    assert any("SOFTLOCK" in e and "seed=7" in e for e in errors)


def test_chaos_bot_catches_orphan_id(tmp_path: Path) -> None:
    data = _copy_data(tmp_path)
    dist_path = data / "districts" / "d01_foundry.json"
    ddoc = json.loads(dist_path.read_text(encoding="utf-8"))
    ddoc["entities"].append("D01.Phantom.99")
    dist_path.write_text(json.dumps(ddoc, indent=2), encoding="utf-8")

    ok, _, errors = run_chaos_bot(data, runs=10, seed=42)
    assert not ok
    assert any("ORPHAN_ENTITY" in e for e in errors)


def test_chaos_bot_catches_unreachable_condition(tmp_path: Path) -> None:
    data = _copy_data(tmp_path)
    mission_path = data / "missions" / "m01_aria_rescue.json"
    mdoc = json.loads(mission_path.read_text(encoding="utf-8"))
    mdoc["steps"][0]["requires"] = [{"var": "AB", "op": "==", "value": 99}]
    mission_path.write_text(json.dumps(mdoc, indent=2), encoding="utf-8")

    ok, _, errors = run_chaos_bot(data, runs=10, seed=42)
    assert not ok
    assert any("UNREACHABLE_CONDITION" in e for e in errors)


def test_chaos_bot_catches_missing_skip_if_absent(tmp_path: Path) -> None:
    data = _copy_data(tmp_path)
    cs_path = data / "cutscenes" / "cs_d12_aria_outcome.json"
    cdoc = json.loads(cs_path.read_text(encoding="utf-8"))
    cdoc["dialogue_cues"][0]["skip_if_absent"] = False
    cs_path.write_text(json.dumps(cdoc, indent=2), encoding="utf-8")

    ok, _, errors = run_chaos_bot(data, runs=10, seed=42)
    assert not ok
    assert any("MISSING_SKIP_IF_ABSENT" in e for e in errors)


def test_phase3_full_ue_sync_and_dual_ofpa_maps() -> None:
    if not SYNC_REPORT_PATH.exists():
        if REQUIRE_UE:
            pytest.fail(f"HALLORAMA_REQUIRE_UE_OUTPUTS=1 but missing {SYNC_REPORT_PATH}")
        pytest.skip("UE entity_sync_report.json not present (local-only verification).")

    report = json.loads(SYNC_REPORT_PATH.read_text(encoding="utf-8"))
    assert report["synced_count"] == 7
    assert report["skipped_count"] == 0
    for ent in report["entities"]:
        assert ent["status"] == "synced"
        for slot_name, slot in ent["states"].items():
            assert slot["master_material_parent"] == "/Game/Materials/M_Hallorama_Shared"
            tex = slot.get("albedo_texture")
            assert tex is not None, f"Missing albedo texture for {ent['entity_id']}.{slot_name}"
            assert "NEAREST" in tex["filter"]
            assert "NO_MIPMAPS" in tex["mip_gen_settings"]

    for ext_dir in (D01_EXT, D12_EXT):
        assert ext_dir.exists(), f"Missing OFPA __ExternalActors__ dir: {ext_dir}"
        assert any(ext_dir.rglob("*.uasset")), f"No external actor .uasset files in {ext_dir}"
