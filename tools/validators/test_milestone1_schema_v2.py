from __future__ import annotations

import json
import shutil
from pathlib import Path

from tools.validators.chaos_bot import run_chaos_bot
from tools.validators.validate import REPO_ROOT, validate_data_dir

DATA_DIR = REPO_ROOT / "data"


def _copy_data_to(tmp_path: Path) -> Path:
    dst = tmp_path / "data"
    shutil.copytree(DATA_DIR, dst)
    return dst


def test_m1_all_eleven_v2_schemas_validate_cleanly(tmp_path: Path) -> None:
    d = _copy_data_to(tmp_path)

    docs = {
        "story_codex/codex_foundry.json": {
            "schema_type": "story_codex",
            "schema_version": "2.0.0",
            "codex_id": "codex_foundry_01",
            "title": "Foundry Ledger",
            "category": "district",
            "entries": [
                {
                    "entry_id": "entry_01",
                    "heading": "Origin",
                    "text": "Built above the basin mist.",
                    "unlock_condition": {"var": "AB", "op": ">=", "value": 1},
                    "unlock_signal": "SIG_D01_CoreTouched",
                }
            ],
            "related_entities": ["D01.PowerCore.01"],
            "related_districts": ["D01"],
        },
        "dialogue_trees/aria_greeting.json": {
            "schema_type": "dialogue_tree",
            "schema_version": "2.0.0",
            "tree_id": "dt_aria_greeting",
            "speaker_entity_id": "D12.AriaRescue",
            "start_node_id": "n1",
            "nodes": [
                {
                    "node_id": "n1",
                    "speaker": "Aria",
                    "text": "Did you pull the Foundry core?",
                    "skip_if_absent": True,
                    "required_entities": ["D12.AriaRescue"],
                    "choices": [
                        {"choice_id": "c_yes", "label": "Yes", "next_node_id": "n2", "emits_signals": ["SIG_D12_AriaTalked"]},
                        {"choice_id": "c_end", "label": "Leave", "next_node_id": None},
                    ],
                },
                {"node_id": "n2", "speaker": "Aria", "text": "Then the gate holds."},
            ],
        },
        "abilities/grapnel_arc.json": {
            "schema_type": "ability",
            "schema_version": "2.0.0",
            "ability_id": "ab_grapnel_arc",
            "kind": "gadget",
            "display_name": "Grapnel Arc",
            "granted_tags": ["Ability.Traversal.Grapnel"],
            "blocked_by_tags": ["State.Cutscene"],
            "cost": {"resource": "charge", "amount": 10, "cooldown_sec": 1.5},
            "emits_signals": ["SIG_Player_Grapnel"],
        },
        "ai_behaviors/watcher_turret.json": {
            "schema_type": "ai_behavior",
            "schema_version": "2.0.0",
            "behavior_id": "ai_watcher_01",
            "archetype": "turret",
            "initial_state": "idle",
            "states": [
                {
                    "state_id": "idle",
                    "transitions": [
                        {"target_state": "alert", "listen_signal": "SIG_D01_CoreTouched"}
                    ],
                },
                {"state_id": "alert", "on_enter_signals": ["SIG_D01_Alarm"]},
            ],
        },
        "destruction_rules/core_overload.json": {
            "schema_type": "destruction_rule",
            "schema_version": "2.0.0",
            "rule_id": "dr_core_overload",
            "target_entity_id": "D01.PowerCore.01",
            "trigger": "ability_tag",
            "trigger_tag": "Ability.Spell.ArcBurst",
            "result_state": 2,
            "persistence": "echo",
            "emits_signals": ["SIG_D01_CoreTouched"],
        },
        "placement_boxes/foundry_catwalk_ring.json": {
            "schema_type": "placement_box",
            "schema_version": "2.0.0",
            "box_id": "pb_foundry_ring_01",
            "district_id": "D01",
            "bounds_center": [0.0, 0.0, 0.0],
            "bounds_extent": [800.0, 800.0, 200.0],
            "rules": [{"entity_id": "D01.SkyCatwalkStraight.01", "count": 4, "snap_to_deck": True, "seed": 7}],
            "placements": [
                {
                    "slot_id": "north",
                    "entity_id": "D01.PowerCore.01",
                    "position": [250.0, 0.0, 0.0],
                    "rotation": [0.0, 90.0, 0.0],
                    "scale": [1.0, 1.0, 1.0],
                    "formation": "single",
                },
                {
                    "slot_id": "ring_01",
                    "asset_ref": "meshes.d01_power_core_01_online",
                    "position": [0.0, 400.0, 0.0],
                    "rotation": [0.0, 0.0, 0.0],
                    "scale": [1.0, 1.0, 1.0],
                    "formation": "circle",
                },
            ],
        },
        "animation_sequences/aria_wave_composite.json": {
            "schema_type": "animation_sequence",
            "schema_version": "2.0.0",
            "anim_seq_id": "anim_aria_wave_comp",
            "rig_profile": "GASP_Humanoid",
            "asset_ref": "vault://anims/aria_wave_base.fbx",
            "duration_sec": 4.0,
            "root_motion": False,
            "locomotion_tags": ["Locomotion.Idle"],
            "clips": [
                {"clip_id": "c_alpha", "asset_ref": "vault://anims/aria_idle.fbx", "duration_sec": 2.0, "blend_in_sec": 0.2, "blend_out_sec": 0.2, "cancel_window_sec": 1.2},
                {"clip_id": "c_beta", "asset_ref": "vault://anims/aria_wave.fbx", "duration_sec": 2.0, "blend_in_sec": 0.1, "blend_out_sec": 0.3, "cancel_window_sec": 1.5},
            ],
            "notifies": [{"at_sec": 1.5, "notify_type": "signal", "emit_signal": "SIG_D12_AriaWave"}],
        },
        "signals/core_bus.json": {
            "schema_type": "signals",
            "schema_version": "2.0.0",
            "signal_bus_id": "bus_core",
            "signals": [
                {"signal_id": "SIG_D01_CoreTouched", "scope": "global", "description": "PowerCore state changed.", "open_hook": False},
                {"signal_id": "SIG_D04_FutureHook", "scope": "district", "description": "Future hook.", "open_hook": True},
            ],
        },
        "studio_graphs/main_wire_board.json": {
            "schema_type": "studio_graph",
            "schema_version": "2.0.0",
            "graph_id": "graph_main_01",
            "graph_kind": "mission_wires",
            "district_id": "D01",
            "coop": {"session_mode": "shared_edit", "authors": ["designer_a", "tech_b"], "lock_owner": None},
            "trigger_circles": [
                {"circle_id": "tc_core", "district_id": "D01", "center": [250.0, 0.0, 0.0], "radius": 220.0, "emits_signal": "SIG_D01_CoreTouched"}
            ],
            "time_sync_edges": [
                {"from_trigger": "tc_core", "to_trigger": "tm_aria_start", "delta_sec": 1.5}
            ],
            "nodes": [
                {"node_id": "n_core", "ref_type": "entity", "ref_id": "D01.PowerCore.01", "x": 100.0, "y": 100.0, "owner_dev": "dev_a", "collapsed": False, "group_id": "grp_d01"},
                {"node_id": "n_aria", "ref_type": "entity", "ref_id": "D12.AriaRescue", "x": 450.0, "y": 100.0, "owner_dev": "dev_b", "collapsed": True, "group_id": "grp_d12"},
            ],
            "edges": [
                {"from_node": "n_core", "from_port": "on_destroy", "to_node": "n_aria", "to_port": "start_timer", "signal_id": "SIG_D01_CoreTouched"}
            ],
        },
        "completion_gates/release_gate.json": {
            "schema_type": "completion_gates",
            "schema_version": "2.0.0",
            "gate_id": "gate_v1_release",
            "title": "Shipping Gate",
            "mode": "release",
            "required_outcomes": ["aria_saved", "aria_lost"],
            "required_districts": ["D01", "D12"],
            "forbid_open_hooks": True,
            "max_softlocks": 0,
        },
    }

    for rel, payload in docs.items():
        target = d / rel
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(json.dumps(payload, indent=2), encoding="utf-8")

    # Add optional external_vault_pointer entry to assets_manifest.json
    manifest = json.loads((d / "assets_manifest.json").read_text(encoding="utf-8"))
    manifest["assets"].append({
        "asset_id": "vault.aria_wave_base",
        "kind": "anim",
        "storage_mode": "external_vault_pointer",
        "vault_uri": "vault://anims/aria_wave_base.fbx",
        "sha256": "a" * 64,
        "bytes": 4096,
    })
    (d / "assets_manifest.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")

    # Add optional v2 entity fields
    ent_path = d / "entities" / "d01_power_core_01.json"
    ent = json.loads(ent_path.read_text(encoding="utf-8"))
    ent["entity_kind"] = "prop"
    ent["stats"] = {"hp": 100, "overload_sec": 3.5}
    ent["animation_refs"] = ["anim_aria_wave_comp"]
    ent["behavior_id"] = "ai_watcher_01"
    ent["destruction_rule_ids"] = ["dr_core_overload"]
    ent_path.write_text(json.dumps(ent, indent=2), encoding="utf-8")

    # Add optional v2 mission fields (mission_type, sub_missions, placement_cutscene_refs)
    m_path = d / "missions" / "m01_aria_rescue.json"
    mdoc = json.loads(m_path.read_text(encoding="utf-8"))
    mdoc["mission_type"] = "story"
    mdoc["sub_missions"] = [
        {
            "sub_id": "sub_inspect_tower",
            "title": "Check Watchtower",
            "optional": True,
            "district_id": "D01",
            "start_conditions": [{"var": "AB", "op": ">=", "value": 0}],
            "completion_effects": [{"var": "AC", "set_value": 2}],
            "activates_missions": ["M01_AriaRescue"],
            "emits_signals": ["SIG_D01_CoreTouched"],
        }
    ]
    mdoc["placement_cutscene_refs"] = [
        {"on_start": "CS_D12_AriaOutcome", "on_complete": "CS_D12_AriaOutcome", "on_fail": "CS_D12_AriaOutcome"}
    ]
    m_path.write_text(json.dumps(mdoc, indent=2), encoding="utf-8")

    errors, counts = validate_data_dir(d)
    assert errors == [], f"Unexpected errors: {errors}"
    assert counts["assets_manifest"] == 1
    assert counts["signals"] == 1
    assert counts["animation_sequences"] == 1


def test_m1_rejects_inbox_leak_os_path_and_clip_blend_overflow(tmp_path: Path) -> None:
    d = _copy_data_to(tmp_path)

    manifest = json.loads((d / "assets_manifest.json").read_text(encoding="utf-8"))
    manifest["assets"].append({
        "asset_id": "bad.inbox",
        "kind": "mesh",
        "storage_mode": "external_vault_pointer",
        "vault_uri": "vault://inbox/raw_leak.glb",
        "sha256": "0" * 64,
        "bytes": 123,
    })
    manifest["assets"].append({
        "asset_id": "bad.abspath",
        "kind": "mesh",
        "storage_mode": "external_vault_pointer",
        "vault_uri": "C:/Users/raw/leak.glb",
        "sha256": "1" * 64,
        "bytes": 123,
    })
    (d / "assets_manifest.json").write_text(json.dumps(manifest), encoding="utf-8")

    anim_dir = d / "animation_sequences"
    anim_dir.mkdir(parents=True, exist_ok=True)
    (anim_dir / "bad_anim.json").write_text(json.dumps({
        "schema_type": "animation_sequence",
        "schema_version": "2.0.0",
        "anim_seq_id": "bad_anim",
        "rig_profile": "GASP_Humanoid",
        "duration_sec": 2.0,
        "clips": [
            {"clip_id": "c_bad", "asset_ref": "vault://anims/x.fbx", "duration_sec": 1.0, "blend_in_sec": 0.7, "blend_out_sec": 0.6, "cancel_window_sec": 1.5}
        ],
    }), encoding="utf-8")

    errors, _ = validate_data_dir(d)
    assert any("inbox/" in e for e in errors)
    assert any("vault_uri" in e for e in errors)
    assert any("blend_in" in e for e in errors)
    assert any("cancel_window_sec" in e for e in errors)


def test_m1_chaos_bot_open_hook_dev_vs_release(tmp_path: Path) -> None:
    d = _copy_data_to(tmp_path)
    sig_dir = d / "signals"
    sig_dir.mkdir(parents=True, exist_ok=True)
    (sig_dir / "hooks.json").write_text(json.dumps({
        "schema_type": "signals",
        "schema_version": "2.0.0",
        "signal_bus_id": "bus_hooks",
        "signals": [
            {"signal_id": "SIG_D05_Open", "scope": "district", "description": "Unfinished quest hook.", "open_hook": True}
        ],
    }), encoding="utf-8")
    gates_dir = d / "completion_gates"
    gates_dir.mkdir(parents=True, exist_ok=True)
    (gates_dir / "release.json").write_text(json.dumps({
        "schema_type": "completion_gates",
        "schema_version": "2.0.0",
        "gate_id": "gate_ship",
        "title": "Ship Gate",
        "mode": "release",
        "required_outcomes": ["aria_saved", "aria_lost"],
        "required_districts": ["D01", "D12"],
        "forbid_open_hooks": True,
        "max_softlocks": 0,
    }), encoding="utf-8")

    ok_dev, stats_dev, errs_dev = run_chaos_bot(d, runs=250, seed=42, mode="dev")
    assert ok_dev is True, f"dev mode must tolerate OPEN_HOOK: {errs_dev}"
    assert stats_dev["open_hooks_count"] == 1

    ok_rel, _, errs_rel = run_chaos_bot(d, runs=250, seed=42, mode="release")
    assert ok_rel is False, "release mode must reject forbidden OPEN_HOOK"
    assert any("OPEN_HOOK" in e for e in errs_rel)
