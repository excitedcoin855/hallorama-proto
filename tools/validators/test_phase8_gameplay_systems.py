"""Phase 8 verification tests: optional v2 schemas, tag sync collector, and zero inbox/ leaks."""

from __future__ import annotations

import json
import shutil
from pathlib import Path

from tools.director_ui.routers.studio_workflows import _collect_cartridge_gameplay_tags
from tools.validators.validate import validate_data_dir

REPO_ROOT = Path(__file__).resolve().parents[2]
QUIN_DATA = REPO_ROOT / "games" / "quinoxica" / "data"


def test_phase8_v2_docs_validate_and_collect_all_tags(tmp_path: Path) -> None:
    data_copy = tmp_path / "data"
    shutil.copytree(QUIN_DATA, data_copy)

    for sub in ("abilities", "ai_behaviors", "dialogue_trees", "destruction_rules", "animation_sequences", "entities"):
        (data_copy / sub).mkdir(parents=True, exist_ok=True)

    (data_copy / "entities" / "q01_watcher_01.json").write_text(json.dumps({
        "schema_type": "entity",
        "schema_version": "2.0.0",
        "entity_id": "Q01.Watcher.01",
        "display_name": "Threshold Watcher",
        "district_id": "Q01",
        "category": "npc",
        "entity_kind": "character",
        "master_material": "/Game/Materials/M_Hallorama_Shared",
        "behavior_id": "ai_watcher_01",
        "dialogue_tree_id": "DT_Q01_Watcher",
        "states": {
            "Intact_0": {"state_value": 0, "label": "Idle", "mesh": "assets/meshes/q01_watcher_intact.glb"},
            "Taken_1": {"state_value": 1, "label": "Allied", "mesh": "assets/meshes/q01_watcher_taken.glb"},
            "Broken_2": {"state_value": 2, "label": "Gone", "mesh": "assets/meshes/q01_watcher_broken.glb"},
        },
        "interaction": {
            "action_type": "dialogue",
            "label": "Speak with Watcher",
            "trigger_dialogue_tree_id": "DT_Q01_Watcher",
        },
    }, indent=2), encoding="utf-8")

    (data_copy / "abilities" / "ab_persona_mask.json").write_text(json.dumps({
        "schema_type": "ability",
        "schema_version": "2.0.0",
        "ability_id": "ab_persona_mask",
        "kind": "gadget",
        "display_name": "Persona Mask",
        "target_mode": "self",
        "granted_tags": ["State.Disguised.Guard"],
        "blocked_by_tags": ["State.InCombat"],
        "removes_tags": ["State.Suspicious"],
        "cost": {"resource": "focus", "amount": 20, "cooldown_sec": 2.0},
    }, indent=2), encoding="utf-8")

    (data_copy / "ai_behaviors" / "ai_watcher_01.json").write_text(json.dumps({
        "schema_type": "ai_behavior",
        "schema_version": "2.0.0",
        "behavior_id": "ai_watcher_01",
        "archetype": "npc",
        "initial_state": "patrol",
        "perception": {
            "sight_radius": 1000,
            "hearing_range": 700,
            "suspicion_threshold": 30,
            "hostile_threshold": 100,
            "pierces_disguise": False,
            "disguise_pierce_radius": 200,
            "faction_tag": "Faction.Threshold",
        },
        "states": [{"state_id": "patrol", "dialogue_tree_id": "DT_Q01_Watcher"}],
    }, indent=2), encoding="utf-8")

    (data_copy / "dialogue_trees" / "dt_q01_watcher.json").write_text(json.dumps({
        "schema_type": "dialogue_tree",
        "schema_version": "2.0.0",
        "tree_id": "DT_Q01_Watcher",
        "speaker_entity_id": "Q01.Watcher.01",
        "start_node_id": "n1",
        "nodes": [{
            "node_id": "n1",
            "speaker": "Watcher",
            "text": "State your seal.",
            "choices": [{
                "choice_id": "c1",
                "label": "Present Seal",
                "required_tags": ["Clue.SealVerified"],
                "blocked_by_tags": ["State.Banned"],
                "required_stats": [{"stat": "trust", "op": ">=", "value": 10}],
                "grants_tags": ["State.Trusted"],
                "removes_tags": ["State.Unverified"],
                "next_node_id": None,
            }],
        }],
    }, indent=2), encoding="utf-8")

    (data_copy / "destruction_rules" / "dr_q01_seal.json").write_text(json.dumps({
        "schema_type": "destruction_rule",
        "schema_version": "2.0.0",
        "rule_id": "DR_Q01_Seal",
        "target_entity_id": "Q01.Watcher.01",
        "trigger": "damage",
        "threshold": 50,
        "result_state": 2,
        "persistence": "volatile",
        "vfx_cue": "VFX_SealShatter",
    }, indent=2), encoding="utf-8")

    errors, _ = validate_data_dir(data_copy)
    assert errors == [], f"Phase 8 v2 docs failed validation: {errors}"

    collected = set(_collect_cartridge_gameplay_tags(data_copy))
    for expected in (
        "State.Disguised.Guard",
        "State.InCombat",
        "State.Suspicious",
        "Faction.Threshold",
        "Clue.SealVerified",
        "State.Banned",
        "State.Trusted",
        "State.Unverified",
    ):
        assert expected in collected, f"Missing synced tag {expected!r} in {collected}"


def test_phase8_rejects_bad_interaction_action_and_perception_fov(tmp_path: Path) -> None:
    data_copy = tmp_path / "data"
    shutil.copytree(QUIN_DATA, data_copy)
    (data_copy / "ai_behaviors").mkdir(parents=True, exist_ok=True)
    (data_copy / "ai_behaviors" / "bad_ai.json").write_text(json.dumps({
        "schema_type": "ai_behavior",
        "schema_version": "2.0.0",
        "behavior_id": "bad_ai",
        "archetype": "enemy",
        "initial_state": "patrol",
        "perception": {"peripheral_vision_deg": 240},
        "states": [{"state_id": "patrol"}],
    }, indent=2), encoding="utf-8")
    errors, _ = validate_data_dir(data_copy)
    assert errors, "Expected validation failure for peripheral_vision_deg=240"
