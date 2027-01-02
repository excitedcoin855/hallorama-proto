"""Comprehensive CI-safe tests for Milestone 2: Hallorama Studio v3 & AI VRAM Job Broker.

All tests run strictly in isolated `tmp_path` copies of `data/`, `inbox/`, `assets/`, and `logs/`
so repository `data/` and `assets/` remain completely unmodified.
"""

from __future__ import annotations

import base64
import hashlib
import json
import shutil
import time
from pathlib import Path

from fastapi.testclient import TestClient

from tools.director_ui.server import create_app
from tools.validators.validate import REPO_ROOT, validate_data_dir

DATA_DIR = REPO_ROOT / "data"


def _make_isolated_env(tmp_path: Path):
    data_copy = tmp_path / "data"
    shutil.copytree(DATA_DIR, data_copy)
    inbox_dir = tmp_path / "inbox"
    inbox_dir.mkdir(parents=True, exist_ok=True)
    logs_dir = tmp_path / "logs"
    logs_dir.mkdir(parents=True, exist_ok=True)
    assets_dir = tmp_path / "assets"
    for sub in ("meshes", "textures", "audio"):
        (assets_dir / sub).mkdir(parents=True, exist_ok=True)
    return data_copy, inbox_dir, logs_dir, assets_dir


def test_m2_v2_crud_roundtrips_lazy_dirs_and_delete_guard(tmp_path: Path) -> None:
    data_copy, inbox_dir, logs_dir, assets_dir = _make_isolated_env(tmp_path)
    # Optional v2 subdirs must NOT exist initially
    assert not (data_copy / "story_codex").exists()

    app = create_app(data_dir=data_copy, inbox_dir=inbox_dir, logs_dir=logs_dir, assets_dir=assets_dir, ai_adapter="mock")
    with TestClient(app) as client:
        samples = [
            ("/api/story-codex", "codex_id", "codex_t1", {
                "schema_type": "story_codex", "schema_version": "2.0.0", "codex_id": "codex_t1",
                "title": "Foundry Notes", "category": "lore", "entries": [{"entry_id": "e1", "text": "Mist."}],
            }),
            ("/api/dialogue-trees", "tree_id", "dt_t1", {
                "schema_type": "dialogue_tree", "schema_version": "2.0.0", "tree_id": "dt_t1",
                "start_node_id": "n1", "nodes": [{"node_id": "n1", "speaker": "Aria", "text": "Hi."}],
            }),
            ("/api/abilities", "ability_id", "ab_t1", {
                "schema_type": "ability", "schema_version": "2.0.0", "ability_id": "ab_t1",
                "kind": "gadget", "display_name": "Arc Grapple",
            }),
            ("/api/ai-behaviors", "behavior_id", "ai_t1", {
                "schema_type": "ai_behavior", "schema_version": "2.0.0", "behavior_id": "ai_t1",
                "archetype": "npc", "initial_state": "idle", "states": [{"state_id": "idle"}],
            }),
            ("/api/destruction-rules", "rule_id", "dr_t1", {
                "schema_type": "destruction_rule", "schema_version": "2.0.0", "rule_id": "dr_t1",
                "target_entity_id": "D01.PowerCore.01", "trigger": "damage", "threshold": 50, "result_state": 2,
            }),
            ("/api/placement-boxes", "box_id", "pb_t1", {
                "schema_type": "placement_box", "schema_version": "2.0.0", "box_id": "pb_t1",
                "district_id": "D01", "bounds_center": [0, 0, 0], "bounds_extent": [400, 400, 100],
                "placements": [{"entity_id": "D01.PowerCore.01", "position": [0, 0, 0], "rotation": [0, 0, 0], "scale": [1, 1, 1], "formation": "single"}],
            }),
            ("/api/animation-sequences", "anim_seq_id", "anim_t1", {
                "schema_type": "animation_sequence", "schema_version": "2.0.0", "anim_seq_id": "anim_t1",
                "rig_profile": "GASP_Humanoid", "duration_sec": 2.0,
                "clips": [{"clip_id": "a", "asset_ref": "vault://anims/a.fbx", "duration_sec": 1.0, "blend_in_sec": 0.1, "blend_out_sec": 0.1}],
            }),
            ("/api/signals", "signal_bus_id", "bus_t1", {
                "schema_type": "signals", "schema_version": "2.0.0", "signal_bus_id": "bus_t1",
                "signals": [{"signal_id": "SIG_D01_Test", "scope": "district", "description": "test"}],
            }),
            ("/api/studio-graphs", "graph_id", "g_t1", {
                "schema_type": "studio_graph", "schema_version": "2.0.0", "graph_id": "g_t1",
                "graph_kind": "mission_wires", "district_id": "D01", "nodes": [], "edges": [],
            }),
            ("/api/completion-gates", "gate_id", "gate_t1", {
                "schema_type": "completion_gates", "schema_version": "2.0.0", "gate_id": "gate_t1",
                "title": "Test Gate", "mode": "release", "required_outcomes": ["aria_saved"],
                "required_districts": ["D01"], "forbid_open_hooks": True, "max_softlocks": 0,
            }),
        ]

        for route, id_field, item_id, doc in samples:
            r_post = client.post(route, json=doc)
            assert r_post.status_code == 201, f"POST {route} failed: {r_post.text}"
            # Duplicate rejected with 409
            assert client.post(route, json=doc).status_code == 409
            # GET ok
            assert client.get(f"{route}/{item_id}").status_code == 200
            # Mismatched ID PUT rejected with 422
            bad = dict(doc)
            bad[id_field] = "WRONG_ID"
            assert client.put(f"{route}/{item_id}", json=bad).status_code == 422
            # Valid PUT ok
            doc_upd = dict(doc)
            doc_upd["notes"] = "m2_updated"
            assert client.put(f"{route}/{item_id}", json=doc_upd).status_code == 200
            assert client.get(f"{route}/{item_id}").json()["notes"] == "m2_updated"

        # Path traversal guard
        assert client.get("/api/story-codex/..%2Fworld_vars").status_code in (400, 404)

        # Delete every created doc cleanly
        for route, _, item_id, _ in samples:
            assert client.delete(f"{route}/{item_id}").status_code == 200

        # Reference delete guard: bind entity -> behavior_id, then confirm deleting behavior returns 422
        assert client.post("/api/ai-behaviors", json=samples[3][3]).status_code == 201
        assert client.put("/api/entities/D01.PowerCore.01", json={"behavior_id": "ai_t1"}).status_code == 200
        assert client.delete("/api/ai-behaviors/ai_t1").status_code == 422

        errors, _ = validate_data_dir(data_copy)
        assert errors == []


def test_m2_vault_register_security_and_zero_copy(tmp_path: Path) -> None:
    data_copy, inbox_dir, logs_dir, assets_dir = _make_isolated_env(tmp_path)
    ext_file = tmp_path / "external_ssd_mesh.glb"
    ext_bytes = b"hallorama-external-vault-bytes-12345"
    ext_file.write_bytes(ext_bytes)
    expected_sha = hashlib.sha256(ext_bytes).hexdigest()

    app = create_app(data_dir=data_copy, inbox_dir=inbox_dir, logs_dir=logs_dir, assets_dir=assets_dir, ai_adapter="mock")
    with TestClient(app) as client:
        # Reject inbox/, OS absolute path, .. traversal, missing local_source_path
        for bad_uri in ("vault://inbox/leak.glb", "C:/Users/raw/leak.glb", "\\\\server\\share\\x.glb", "vault://a/../b.glb"):
            res = client.post("/api/studio/vault-register", json={
                "asset_id": "vault.bad", "kind": "mesh", "vault_uri": bad_uri,
                "sha256": expected_sha, "bytes": len(ext_bytes),
            })
            assert res.status_code == 422, f"Expected 422 for {bad_uri}, got {res.status_code}"

        assert client.post("/api/studio/vault-register", json={
            "asset_id": "vault.missing", "kind": "mesh", "vault_uri": "vault://meshes/m.glb",
            "local_source_path": str(tmp_path / "nope.glb"),
        }).status_code == 422

        # Register via client-computed sha256 + bytes (true zero-copy browser path)
        r1 = client.post("/api/studio/vault-register", json={
            "asset_id": "vault.browser_mesh", "kind": "mesh",
            "vault_uri": "vault://meshes/hero.glb", "sha256": expected_sha, "bytes": len(ext_bytes),
        })
        assert r1.status_code == 201

        # Register via local_source_path — must NOT leak local_source_path into JSON
        r2 = client.post("/api/studio/vault-register", json={
            "asset_id": "vault.local_mesh", "kind": "mesh",
            "vault_uri": "vault://meshes/ext_ssd.glb", "local_source_path": str(ext_file),
        })
        assert r2.status_code == 201
        assert r2.json()["asset"]["sha256"] == expected_sha
        manifest_text = (data_copy / "assets_manifest.json").read_text(encoding="utf-8")
        assert str(ext_file) not in manifest_text
        assert "local_source_path" not in manifest_text
        # Zero binaries copied into assets/
        assert list(assets_dir.rglob("*.*")) == []


def test_m2_composite_workflows_impact_and_voice_take(tmp_path: Path) -> None:
    data_copy, inbox_dir, logs_dir, assets_dir = _make_isolated_env(tmp_path)
    app = create_app(data_dir=data_copy, inbox_dir=inbox_dir, logs_dir=logs_dir, assets_dir=assets_dir, ai_adapter="mock")
    with TestClient(app) as client:
        # 1. One-click generate-cutscene passes validate_data_dir immediately
        r_gen = client.post("/api/studio/generate-cutscene", json={"mission_id": "M01_AriaRescue", "pin": "on_start"})
        assert r_gen.status_code == 201, r_gen.text
        cs_id = r_gen.json()["cutscene"]["cutscene_id"]
        assert validate_data_dir(data_copy)[0] == []

        # 2. Package placement + cutscene with Trigger Circle & time_sync_edge
        r_box = client.post("/api/placement-boxes", json={
            "schema_type": "placement_box", "schema_version": "2.0.0", "box_id": "pb_pkg_01",
            "district_id": "D01", "bounds_center": [0, 0, 0], "bounds_extent": [500, 500, 100],
            "placements": [{"entity_id": "D01.PowerCore.01", "position": [0, 0, 0], "rotation": [0, 0, 0], "scale": [1, 1, 1], "formation": "circle"}],
        })
        assert r_box.status_code == 201
        r_pkg = client.post("/api/studio/package-placement-cutscene", json={
            "graph_id": "graph_pkg_test",
            "box_id": "pb_pkg_01",
            "mission_id": "M01_AriaRescue",
            "entity_id": "D01.PowerCore.01",
            "cutscene_id": cs_id,
            "trigger_circles": [{"circle_id": "tc_1", "district_id": "D01", "center": [0, 0, 0], "radius": 200.0, "emits_signal": "SIG_D01_Start"}],
            "time_sync_edges": [{"from_trigger": "tc_1", "to_trigger": "cs_start", "delta_sec": 0.5}],
        })
        assert r_pkg.status_code == 201, r_pkg.text
        assert len(r_pkg.json()["graph"]["trigger_circles"]) == 1

        # 3. Blast-Radius Inspector finds cross-file references
        r_imp = client.get("/api/studio/impact/entity/D01.PowerCore.01")
        assert r_imp.status_code == 200
        assert r_imp.json()["total_refs"] >= 3

        # 4. Chaos Bot dev vs release badges
        assert client.post("/api/signals", json={
            "schema_type": "signals", "schema_version": "2.0.0", "signal_bus_id": "bus_open",
            "signals": [{"signal_id": "SIG_D04_OpenHook", "scope": "district", "description": "WIP", "open_hook": True}],
        }).status_code == 201
        c_dev = client.post("/api/studio/chaos", json={"runs": 200, "seed": 42, "mode": "dev"}).json()
        assert c_dev["ok"] is True
        assert "SIG_D04_OpenHook" in c_dev["node_badges"]
        c_rel = client.post("/api/studio/chaos", json={"runs": 200, "seed": 42, "mode": "release"}).json()
        assert c_rel["ok"] is False

        # 5. Voice-take strict filename allowlist & inbox/ containment
        b64 = base64.b64encode(b"RIFFdemo").decode("ascii")
        assert client.post("/api/studio/voice-take", json={"filename": "../evil.wav", "data_base64": b64}).status_code == 422
        assert client.post("/api/studio/voice-take", json={"filename": "bad.mp3", "data_base64": b64}).status_code == 422
        r_vt = client.post("/api/studio/voice-take", json={"filename": "aria_01.wav", "data_base64": b64})
        assert r_vt.status_code == 201
        assert (inbox_dir / "aria_01.wav").exists()


def test_m2_vram_broker_queue_of_one_ue_guard_and_auto_resume(tmp_path: Path) -> None:
    data_copy, inbox_dir, logs_dir, assets_dir = _make_isolated_env(tmp_path)
    ue_state = {"running": True}

    app = create_app(
        data_dir=data_copy,
        inbox_dir=inbox_dir,
        logs_dir=logs_dir,
        assets_dir=assets_dir,
        ai_adapter="mock",
        is_unreal_running_fn=lambda: ue_state["running"],
    )
    with TestClient(app) as client:
        # Heavy job submitted while Unreal is running -> held in queued_waiting_for_ue_close
        j1 = client.post("/api/ai/jobs", json={
            "kind": "mesh_3d", "prompt": "rusty sky beacon", "vram_heavy": True, "params": {"mock_delay_sec": 0.05},
        }).json()["job"]
        assert j1["status"] == "queued_waiting_for_ue_close"

        # Cancelable while waiting
        j_cancel = client.post("/api/ai/jobs", json={"kind": "texture", "prompt": "cancel me", "vram_heavy": True}).json()["job"]
        assert client.post(f"/api/ai/jobs/{j_cancel['job_id']}/cancel").json()["job"]["status"] == "canceled"

        # Second heavy job queued to prove single-worker concurrency serialization
        j2 = client.post("/api/ai/jobs", json={
            "kind": "story_json", "prompt": "lore beat", "vram_heavy": True, "params": {"mock_delay_sec": 0.05},
        }).json()["job"]

        # Simulate Unreal closing -> /api/ai/status auto-resumes waiting jobs!
        ue_state["running"] = False
        st = client.get("/api/ai/status").json()
        assert st["unreal_running"] is False

        deadline = time.monotonic() + 3.0
        while time.monotonic() < deadline:
            r1 = client.get(f"/api/ai/jobs/{j1['job_id']}").json()
            r2 = client.get(f"/api/ai/jobs/{j2['job_id']}").json()
            if r1["status"] == "completed" and r2["status"] == "completed":
                break
            time.sleep(0.03)

        assert r1["status"] == "completed"
        assert r2["status"] == "completed"
        assert r1["output_file"].startswith("inbox/")
        assert r2["output_file"].startswith("inbox/")
        assert client.get("/api/ai/status").json()["max_concurrent_observed"] == 1
        assert not (logs_dir / "vram_broker.lock").exists()
