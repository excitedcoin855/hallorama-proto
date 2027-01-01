from __future__ import annotations

import json
import os
from pathlib import Path

import pytest
from fastapi.testclient import TestClient
from PIL import Image

from tools.director_ui.server import create_app
from tools.ingest.texture_crunch import crunch_texture
from tools.validators.validate import REPO_ROOT

SYNC_REPORT_PATH = REPO_ROOT / "game" / "Saved" / "Logs" / "entity_sync_report.json"
INGEST_REPORT_PATH = REPO_ROOT / "logs" / "ingest_report.json"
EXT_ACTORS_DIR = REPO_ROOT / "game" / "Content" / "__ExternalActors__" / "Maps" / "L_Phase1_Sandbox"
REQUIRE_UE = os.environ.get("HALLORAMA_REQUIRE_UE_OUTPUTS") == "1"


def test_texture_crunch_produces_crisp_deterministic_png(tmp_path: Path) -> None:
    src = tmp_path / "raw.png"
    dst1 = tmp_path / "out1.png"
    dst2 = tmp_path / "out2.png"

    im = Image.new("RGB", (512, 512), (60, 120, 180))
    im.save(src, "PNG")

    stats1 = crunch_texture(src, dst1, size=128, dither_strength=0.08)
    stats2 = crunch_texture(src, dst2, size=128, dither_strength=0.08)
    assert stats1["width"] == 128 and stats1["height"] == 128
    assert dst1.read_bytes() == dst2.read_bytes()
    assert "inbox" not in stats1["dst"].lower()


def test_director_ui_lists_entities_and_inbox() -> None:
    client = TestClient(create_app())
    res = client.get("/api/entities")
    assert res.status_code == 200
    body = res.json()
    assert body["validation_ok"] is True
    ids = {e["entity_id"] for e in body["entities"]}
    assert "D01.PowerCore.01" in ids

    inbox_res = client.get("/api/inbox")
    assert inbox_res.status_code == 200
    assert "files" in inbox_res.json()


def test_director_ui_rejects_forbidden_material_and_path_traversal() -> None:
    client = TestClient(create_app())
    bad_mat = client.put(
        "/api/entities/D01.PowerCore.01",
        json={"master_material": "/Game/Materials/M_Evil"},
    )
    assert bad_mat.status_code == 422

    bad_inbox = client.put(
        "/api/entities/D01.PowerCore.01",
        json={"mesh": "inbox/raw_leak.glb"},
    )
    assert bad_inbox.status_code == 422

    traversal = client.get("/assets/../data/world_vars.json")
    assert traversal.status_code in (400, 403, 404)

    bad_ingest = client.post("/api/ingest", json={"filename": "../data/world_vars.json"})
    assert bad_ingest.status_code in (400, 422)


def test_director_ui_safe_metadata_roundtrip_restores_original() -> None:
    client = TestClient(create_app())
    orig = client.get("/api/entities/D01.PowerCore.01").json()
    orig_notes = orig.get("notes", "")

    upd = client.put(
        "/api/entities/D01.PowerCore.01",
        json={"notes": "director_ui_smoke_test"},
    )
    assert upd.status_code == 200
    assert upd.json()["entity"]["notes"] == "director_ui_smoke_test"

    # Restore original notes cleanly
    restore = client.put(
        "/api/entities/D01.PowerCore.01",
        json={"notes": orig_notes},
    )
    assert restore.status_code == 200


def test_ue_entity_sync_report_and_ofpa_verified() -> None:
    if not SYNC_REPORT_PATH.exists():
        if REQUIRE_UE:
            pytest.fail(f"HALLORAMA_REQUIRE_UE_OUTPUTS=1 but missing {SYNC_REPORT_PATH}")
        pytest.skip("UE entity_sync_report.json not present (local-only verification).")

    report = json.loads(SYNC_REPORT_PATH.read_text(encoding="utf-8"))
    assert report["master_material"] == "/Game/Materials/M_Hallorama_Shared"
    by_id = {e["entity_id"]: e for e in report["entities"]}

    for required_id in (
        "D01.PowerCore.01",
        "D01.SkyCatwalkStraight.01",
        "D01.SkyCatwalkCorner.01",
        "D01.SkyCatwalkRamp.01",
    ):
        assert by_id[required_id]["status"] == "synced"
        for slot_name, slot_info in by_id[required_id]["states"].items():
            assert slot_info["master_material_parent"] == "/Game/Materials/M_Hallorama_Shared"
            tex_info = slot_info.get("albedo_texture")
            assert tex_info is not None, f"Missing albedo texture for {required_id}.{slot_name}"
            assert "NEAREST" in tex_info["filter"]
            assert "NO_MIPMAPS" in tex_info["mip_gen_settings"]

    for placeholder_id in ("D01.Watchtower.02", "D12.SkyGate.01", "D12.AriaRescue"):
        assert by_id[placeholder_id]["status"] in ("synced", "skipped_missing_source")

    assert EXT_ACTORS_DIR.exists(), f"Expected OFPA __ExternalActors__ dir missing: {EXT_ACTORS_DIR}"
    assert any(EXT_ACTORS_DIR.rglob("*.uasset")), "Expected external actor .uasset files under __ExternalActors__"


def test_ingest_stats_report_if_present() -> None:
    if not INGEST_REPORT_PATH.exists():
        if REQUIRE_UE:
            pytest.fail(f"HALLORAMA_REQUIRE_UE_OUTPUTS=1 but missing {INGEST_REPORT_PATH}")
        pytest.skip("logs/ingest_report.json not present (local-only verification).")

    report = json.loads(INGEST_REPORT_PATH.read_text(encoding="utf-8"))
    assert len(report["meshes"]) == 6
    for m in report["meshes"]:
        assert m["out_tris"] <= m["tri_budget"] + 2
        assert abs(m["pivot_z"]) < 0.01
        assert m["has_uv"] is True
    for t in report["textures"]:
        assert t["width"] in (128, 256)
        assert t["height"] in (128, 256)
