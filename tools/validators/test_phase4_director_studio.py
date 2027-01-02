from __future__ import annotations

import json
from pathlib import Path

from fastapi.testclient import TestClient

from tools.director_ui.server import create_app
from tools.validators.validate import REPO_ROOT


def test_director_studio_districts_overview() -> None:
    client = TestClient(create_app())
    res = client.get("/api/districts")
    assert res.status_code == 200
    ids = {d["district_id"] for d in res.json()["districts"]}
    assert ids == {f"D{i:02d}" for i in range(1, 13)}


def test_director_studio_mission_roundtrip_and_422_rejections() -> None:
    client = TestClient(create_app())
    orig_path = REPO_ROOT / "data" / "missions" / "m01_aria_rescue.json"
    orig_bytes = orig_path.read_bytes()
    orig_text = orig_path.read_text(encoding="utf-8")
    orig_doc = client.get("/api/missions/M01_AriaRescue").json()

    try:
        # Mismatched inner mission_id -> 422, file untouched
        bad_id = json.loads(json.dumps(orig_doc))
        bad_id["mission_id"] = "M99_Wrong"
        assert client.put("/api/missions/M01_AriaRescue", json=bad_id).status_code == 422
        assert orig_path.read_text(encoding="utf-8") == orig_text

        # Invalid fallback_rule -> 422, file untouched
        bad_fb = json.loads(json.dumps(orig_doc))
        bad_fb["deadlines"][0]["fallback_rule"] = "RESPAWN_FREE"
        assert client.put("/api/missions/M01_AriaRescue", json=bad_fb).status_code == 422
        assert orig_path.read_text(encoding="utf-8") == orig_text

        # Orphan entity reference -> 422, file untouched
        bad_ref = json.loads(json.dumps(orig_doc))
        bad_ref["steps"][0]["target_entity_id"] = "D01.Ghost.99"
        assert client.put("/api/missions/M01_AriaRescue", json=bad_ref).status_code == 422
        assert orig_path.read_text(encoding="utf-8") == orig_text

        # inbox/ leak -> 422, file untouched
        bad_inbox = json.loads(json.dumps(orig_doc))
        bad_inbox["notes"] = "inbox/raw_mission.json"
        assert client.put("/api/missions/M01_AriaRescue", json=bad_inbox).status_code == 422
        assert orig_path.read_text(encoding="utf-8") == orig_text

        # Valid round-trip edit + restore
        good = json.loads(json.dumps(orig_doc))
        good["notes"] = "phase4_api_roundtrip"
        res = client.put("/api/missions/M01_AriaRescue", json=good)
        assert res.status_code == 200
        assert client.get("/api/missions/M01_AriaRescue").json()["notes"] == "phase4_api_roundtrip"
        assert client.put("/api/missions/M01_AriaRescue", json=orig_doc).status_code == 200
    finally:
        orig_path.write_bytes(orig_bytes)


def test_director_studio_cutscene_roundtrip_and_422_rejections() -> None:
    client = TestClient(create_app())
    orig_path = REPO_ROOT / "data" / "cutscenes" / "cs_d12_aria_outcome.json"
    orig_bytes = orig_path.read_bytes()
    orig_text = orig_path.read_text(encoding="utf-8")
    orig_doc = client.get("/api/cutscenes/CS_D12_AriaOutcome").json()

    try:
        # Mismatched cutscene_id -> 422
        bad_id = json.loads(json.dumps(orig_doc))
        bad_id["cutscene_id"] = "CS_Wrong"
        assert client.put("/api/cutscenes/CS_D12_AriaOutcome", json=bad_id).status_code == 422
        assert orig_path.read_text(encoding="utf-8") == orig_text

        # Fade overflow -> 422
        bad_fade = json.loads(json.dumps(orig_doc))
        bad_fade["music"]["fade_in_sec"] = 20.0
        bad_fade["music"]["fade_out_sec"] = 10.0
        assert client.put("/api/cutscenes/CS_D12_AriaOutcome", json=bad_fade).status_code == 422
        assert orig_path.read_text(encoding="utf-8") == orig_text

        # Non-numeric face_offset_sec -> 422
        bad_offset = json.loads(json.dumps(orig_doc))
        bad_offset["dialogue_cues"][0]["face_offset_sec"] = "early"
        assert client.put("/api/cutscenes/CS_D12_AriaOutcome", json=bad_offset).status_code == 422
        assert orig_path.read_text(encoding="utf-8") == orig_text

        # Cue at_sec > duration_sec -> 422
        bad_cue = json.loads(json.dumps(orig_doc))
        bad_cue["dialogue_cues"][0]["at_sec"] = 99.0
        assert client.put("/api/cutscenes/CS_D12_AriaOutcome", json=bad_cue).status_code == 422
        assert orig_path.read_text(encoding="utf-8") == orig_text

        # Valid round-trip edit + restore
        good = json.loads(json.dumps(orig_doc))
        good["notes"] = "phase4_cs_roundtrip"
        res = client.put("/api/cutscenes/CS_D12_AriaOutcome", json=good)
        assert res.status_code == 200
        assert client.get("/api/cutscenes/CS_D12_AriaOutcome").json()["notes"] == "phase4_cs_roundtrip"
        assert client.put("/api/cutscenes/CS_D12_AriaOutcome", json=orig_doc).status_code == 200
    finally:
        orig_path.write_bytes(orig_bytes)


def test_director_studio_validate_chaos_endpoint() -> None:
    client = TestClient(create_app())
    res = client.post("/api/validate-chaos", json={"runs": 200, "seed": 42})
    assert res.status_code == 200
    body = res.json()
    assert body["ok"] is True
    assert body["validation_ok"] is True
    assert body["chaos_ok"] is True
    assert body["chaos_stats"]["runs_completed"] == 200
