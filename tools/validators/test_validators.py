from __future__ import annotations

import json
import shutil
from pathlib import Path

import pytest

from tools.validators.validate import REPO_ROOT, validate_data_dir

DATA_DIR = REPO_ROOT / "data"


def _copy_data(tmp_path: Path) -> Path:
    dest = tmp_path / "data"
    shutil.copytree(DATA_DIR, dest)
    return dest


def _mutate_json(path: Path, mutator) -> None:
    obj = json.loads(path.read_text(encoding="utf-8"))
    mutator(obj)
    path.write_text(json.dumps(obj, indent=2), encoding="utf-8")


def test_repo_data_validates_cleanly() -> None:
    errors, counts = validate_data_dir(DATA_DIR)
    assert errors == [], "\n".join(errors)
    assert counts["world_vars"] == 1
    assert counts["entities"] >= 4
    assert counts["districts"] == 12
    assert counts["missions"] == 1
    assert counts["cutscenes"] == 1
    assert counts["saves"] == 2


def test_world_vars_reject_uint8_out_of_range(tmp_path: Path) -> None:
    data = _copy_data(tmp_path)
    _mutate_json(data / "world_vars.json", lambda d: d["variables"]["AB"].update({"default_value": 256}))
    errors, _ = validate_data_dir(data)
    assert any("default_value" in e for e in errors)


def test_world_vars_exact_persistence_enforced(tmp_path: Path) -> None:
    data = _copy_data(tmp_path)
    _mutate_json(data / "world_vars.json", lambda d: d["variables"]["LA"].update({"persistence": "echo"}))
    errors, _ = validate_data_dir(data)
    assert any("persistence" in e or "locked" in e for e in errors)


def test_entity_requires_mesh_inside_each_state(tmp_path: Path) -> None:
    data = _copy_data(tmp_path)
    _mutate_json(
        data / "entities" / "d01_power_core_01.json",
        lambda d: d["states"]["Broken_2"].pop("mesh"),
    )
    errors, _ = validate_data_dir(data)
    assert any("mesh" in e for e in errors)


def test_entity_rejects_top_level_mesh_ref(tmp_path: Path) -> None:
    data = _copy_data(tmp_path)
    _mutate_json(
        data / "entities" / "d01_power_core_01.json",
        lambda d: d.update({"mesh_ref": "assets/meshes/legacy.glb"}),
    )
    errors, _ = validate_data_dir(data)
    assert any("mesh_ref" in e for e in errors)


def test_entity_rejects_inbox_path(tmp_path: Path) -> None:
    data = _copy_data(tmp_path)
    _mutate_json(
        data / "entities" / "d01_power_core_01.json",
        lambda d: d["states"]["Taken_1"].update({"mesh": "inbox/raw_core.glb"}),
    )
    errors, _ = validate_data_dir(data)
    assert any("inbox/" in e for e in errors)


def test_entity_locks_master_material_const(tmp_path: Path) -> None:
    data = _copy_data(tmp_path)
    _mutate_json(
        data / "entities" / "d01_power_core_01.json",
        lambda d: d.update({"master_material": "/Game/Materials/M_Wrong"}),
    )
    errors, _ = validate_data_dir(data)
    assert any("M_Hallorama_Shared" in e for e in errors)


@pytest.mark.parametrize(
    "field",
    ["pause_in_cutscene", "include_teleport_travel", "fallback_rule", "fallback_action"],
)
def test_mission_deadline_requires_tm_fields(tmp_path: Path, field: str) -> None:
    data = _copy_data(tmp_path)
    _mutate_json(
        data / "missions" / "m01_aria_rescue.json",
        lambda d: d["deadlines"][0].pop(field),
    )
    errors, _ = validate_data_dir(data)
    assert any(field in e for e in errors)


def test_mission_deadline_rejects_bad_fallback_rule(tmp_path: Path) -> None:
    data = _copy_data(tmp_path)
    _mutate_json(
        data / "missions" / "m01_aria_rescue.json",
        lambda d: d["deadlines"][0].update({"fallback_rule": "RESPAWN_MAGIC"}),
    )
    errors, _ = validate_data_dir(data)
    assert any("RESPAWN_MAGIC" in e or "fallback_rule" in e for e in errors)


@pytest.mark.parametrize("field", ["fade_in_sec", "fade_out_sec", "end_behavior"])
def test_cutscene_requires_music_fields(tmp_path: Path, field: str) -> None:
    data = _copy_data(tmp_path)
    _mutate_json(
        data / "cutscenes" / "cs_d12_aria_outcome.json",
        lambda d: d["music"].pop(field),
    )
    errors, _ = validate_data_dir(data)
    assert any(field in e for e in errors)


def test_cutscene_rejects_bad_music_end_behavior(tmp_path: Path) -> None:
    data = _copy_data(tmp_path)
    _mutate_json(
        data / "cutscenes" / "cs_d12_aria_outcome.json",
        lambda d: d["music"].update({"end_behavior": "Explode"}),
    )
    errors, _ = validate_data_dir(data)
    assert any("Explode" in e or "end_behavior" in e for e in errors)


def test_cutscene_dialogue_requires_skip_if_absent(tmp_path: Path) -> None:
    data = _copy_data(tmp_path)
    _mutate_json(
        data / "cutscenes" / "cs_d12_aria_outcome.json",
        lambda d: d["dialogue_cues"][0].pop("skip_if_absent"),
    )
    errors, _ = validate_data_dir(data)
    assert any("skip_if_absent" in e for e in errors)


def test_cutscene_rejects_fade_sum_exceeding_duration(tmp_path: Path) -> None:
    data = _copy_data(tmp_path)
    _mutate_json(
        data / "cutscenes" / "cs_d12_aria_outcome.json",
        lambda d: d["music"].update({"fade_in_sec": 20.0, "fade_out_sec": 10.0}),
    )
    errors, _ = validate_data_dir(data)
    assert any("exceeds duration_sec" in e for e in errors)


def test_quicksave_requires_save_type(tmp_path: Path) -> None:
    data = _copy_data(tmp_path)
    _mutate_json(
        data / "saves" / "sample_quick_ring.json",
        lambda d: d.pop("save_type"),
    )
    errors, _ = validate_data_dir(data)
    assert any("save_type" in e for e in errors)


def test_quicksave_ring_rejects_slot_outside_0_to_4(tmp_path: Path) -> None:
    data = _copy_data(tmp_path)
    _mutate_json(
        data / "saves" / "sample_quick_ring.json",
        lambda d: d.update({"slot_index": 5}),
    )
    errors, _ = validate_data_dir(data)
    assert any("slot_index" in e or "5 is greater than the maximum" in e for e in errors)


def test_decision_anchor_requires_anchor_id(tmp_path: Path) -> None:
    data = _copy_data(tmp_path)
    _mutate_json(
        data / "saves" / "sample_decision_anchor.json",
        lambda d: d.pop("anchor_id"),
    )
    errors, _ = validate_data_dir(data)
    assert any("anchor_id" in e for e in errors)


def test_cross_file_rejects_unknown_world_var_and_state(tmp_path: Path) -> None:
    data = _copy_data(tmp_path)
    _mutate_json(
        data / "saves" / "sample_quick_ring.json",
        lambda d: d["world_state"].update({"AB": 99}),
    )
    errors, _ = validate_data_dir(data)
    assert any("undeclared state 99" in e for e in errors)


def test_quicksave_rejects_zero_value_in_world_state(tmp_path: Path) -> None:
    data = _copy_data(tmp_path)
    _mutate_json(
        data / "saves" / "sample_quick_ring.json",
        lambda d: d["world_state"].update({"AB": 0}),
    )
    errors, _ = validate_data_dir(data)
    assert any("0 is less than the minimum of 1" in e or "world_state.AB" in e for e in errors)


def test_duplicate_entity_id_across_files_fails(tmp_path: Path) -> None:
    data = _copy_data(tmp_path)
    shutil.copy2(
        data / "entities" / "d01_power_core_01.json",
        data / "entities" / "d01_power_core_01_dup.json",
    )
    errors, _ = validate_data_dir(data)
    assert any("duplicate entity_id 'D01.PowerCore.01'" in e for e in errors)


def test_district_rejects_orphan_entity_id(tmp_path: Path) -> None:
    data = _copy_data(tmp_path)
    _mutate_json(
        data / "districts" / "d01_foundry.json",
        lambda d: d["entities"].append("D01.GhostProp.99"),
    )
    errors, _ = validate_data_dir(data)
    assert any("unknown entity_id 'D01.GhostProp.99'" in e for e in errors)


def test_quicksave_rejects_missing_parent_save_id(tmp_path: Path) -> None:
    data = _copy_data(tmp_path)
    _mutate_json(
        data / "saves" / "sample_quick_ring.json",
        lambda d: d.update({"parent_save_id": "nonexistent_anchor"}),
    )
    errors, _ = validate_data_dir(data)
    assert any("parent_save_id 'nonexistent_anchor'" in e for e in errors)


def test_quicksave_rejects_cyclic_parent_save_id(tmp_path: Path) -> None:
    data = _copy_data(tmp_path)
    _mutate_json(
        data / "saves" / "sample_decision_anchor.json",
        lambda d: d.update({"parent_save_id": "qs_ring_slot_0"}),
    )
    errors, _ = validate_data_dir(data)
    assert any("cyclic parent_save_id" in e for e in errors)


def test_entity_without_world_var_is_allowed(tmp_path: Path) -> None:
    data = _copy_data(tmp_path)
    prop_doc = {
        "schema_type": "entity",
        "schema_version": "1.0.0",
        "entity_id": "D01.CrateProp.01",
        "display_name": "Generic Foundry Crate",
        "district_id": "D01",
        "category": "prop",
        "master_material": "/Game/Materials/M_Hallorama_Shared",
        "states": {
            "Intact_0": {
                "state_value": 0,
                "label": "Intact",
                "mesh": "assets/meshes/d01_crate_01_intact.glb",
            },
            "Taken_1": {
                "state_value": 1,
                "label": "Taken",
                "mesh": "assets/meshes/d01_crate_01_taken.glb",
            },
            "Broken_2": {
                "state_value": 2,
                "label": "Broken",
                "mesh": "assets/meshes/d01_crate_01_broken.glb",
            },
        },
    }
    (data / "entities" / "d01_crate_prop_01.json").write_text(
        json.dumps(prop_doc, indent=2), encoding="utf-8"
    )
    errors, _ = validate_data_dir(data)
    assert errors == [], "\n".join(errors)


def test_cutscene_music_requires_auto_duck(tmp_path: Path) -> None:
    data = _copy_data(tmp_path)
    _mutate_json(
        data / "cutscenes" / "cs_d12_aria_outcome.json",
        lambda d: d["music"].pop("auto_duck"),
    )
    errors, _ = validate_data_dir(data)
    assert any("auto_duck" in e for e in errors)


def test_district_requires_fog_mood(tmp_path: Path) -> None:
    data = _copy_data(tmp_path)
    _mutate_json(
        data / "districts" / "d01_foundry.json",
        lambda d: d.pop("fog_mood"),
    )
    errors, _ = validate_data_dir(data)
    assert any("fog_mood" in e for e in errors)
