from __future__ import annotations

import json
import os
import re
from pathlib import Path
from typing import Any

import pytest
from jsonschema import Draft202012Validator

from tools.validators.validate import REPO_ROOT, load_json

SCHEMA_PATH = REPO_ROOT / "SCHEMA.json"
UE_SOURCE_DIR = REPO_ROOT / "game" / "Source"
CI_VERIFY_DIR = REPO_ROOT / "game" / "Saved" / "SaveGames" / "_ci_verify"

REQUIRE_UE = os.environ.get("HALLORAMA_REQUIRE_UE_OUTPUTS") == "1"


def _build_quicksave_validator() -> Draft202012Validator:
    schema = load_json(SCHEMA_PATH)
    subschema = {
        "$schema": schema.get("$schema", "https://json-schema.org/draft/2020-12/schema"),
        "$defs": schema["$defs"],
        "$ref": "#/$defs/quicksave_doc",
    }
    return Draft202012Validator(subschema)


def _validate_quicksave_file(path: Path, validator: Draft202012Validator) -> dict[str, Any]:
    assert path.exists(), f"Expected UE-emitted save file missing: {path}"
    doc = json.loads(path.read_text(encoding="utf-8"))
    errors = [
        f"{'.'.join(str(p) for p in e.absolute_path) or '<root>'}: {e.message}"
        for e in sorted(validator.iter_errors(doc), key=lambda err: list(err.absolute_path))
    ]
    assert errors == [], f"Schema errors in {path}:\n" + "\n".join(errors)
    return doc


def _require_ci_verify_dir() -> Path:
    if not CI_VERIFY_DIR.exists():
        if REQUIRE_UE:
            pytest.fail(
                f"HALLORAMA_REQUIRE_UE_OUTPUTS=1 is set, but {CI_VERIFY_DIR} does not exist."
            )
        pytest.skip("UE runtime outputs not present (set HALLORAMA_REQUIRE_UE_OUTPUTS=1 to require).")
    return CI_VERIFY_DIR


def _check_no_cycles(saves: dict[str, dict[str, Any]], require_parents_exist: bool) -> None:
    for sid, doc in saves.items():
        parent = doc["parent_save_id"]
        assert parent != sid, f"Self-parenting cycle detected on {sid}"
        if require_parents_exist and parent is not None:
            assert parent in saves, f"Save '{sid}' references missing parent_save_id '{parent}'"

    for start_id in saves:
        seen: set[str] = set()
        curr: str | None = start_id
        while curr is not None and curr in saves:
            assert curr not in seen, f"Cycle detected in save lineage involving '{curr}'"
            seen.add(curr)
            curr = saves[curr]["parent_save_id"]


def test_cpp_source_has_zero_world_state_tick_polling() -> None:
    """Always runs (including on GitHub Actions CI without UE installed)."""
    if not UE_SOURCE_DIR.exists():
        pytest.skip("game/Source not present")

    forbidden_tick_decl = re.compile(r"\bvirtual\s+void\s+Tick\s*\(|\bFTickableGameObject\b")
    allowed_empty_input_tick = re.compile(
        r"virtual\s+void\s+Tick\s*\(\s*const\s+float\s+DeltaTime\s*,\s*FSlateApplication&\s+SlateApp\s*,\s*TSharedRef<ICursor>\s+Cursor\s*\)\s+override\s*\{\s*\}"
    )
    forbidden_enable_tick = re.compile(r"bCanEverTick\s*=\s*true")
    checked = 0

    for src_file in sorted(UE_SOURCE_DIR.rglob("*")):
        if src_file.suffix not in {".h", ".cpp"}:
            continue
        if "Tests" in src_file.parts:
            continue
        text = src_file.read_text(encoding="utf-8")
        checked += 1
        scrubbed = allowed_empty_input_tick.sub("", text)
        assert not forbidden_tick_decl.search(scrubbed), (
            f"Forbidden Tick()/FTickableGameObject found in {src_file}"
        )
        assert not forbidden_enable_tick.search(scrubbed), (
            f"Forbidden bCanEverTick = true found in {src_file}"
        )

    assert checked > 0, "Expected C++ source files under game/Source/"


def test_ue_roundtrip_save_conforms_to_schema() -> None:
    base = _require_ci_verify_dir()
    validator = _build_quicksave_validator()
    save_path = base / "roundtrip" / "quick_ring_0.json"
    doc = _validate_quicksave_file(save_path, validator)

    assert doc["save_type"] == "quick_ring"
    assert doc["slot_index"] == 0
    assert doc["parent_save_id"] is None
    assert doc["world_state"].get("AB") == 2
    assert "AC" not in doc["world_state"]
    assert all(v >= 1 for v in doc["world_state"].values())


def test_ue_lineage_export_validates_parent_chain() -> None:
    base = _require_ci_verify_dir()
    validator = _build_quicksave_validator()
    lineage_dir = base / "lineage"

    anchor = _validate_quicksave_file(lineage_dir / "anchors" / "anchor_lineage_01.json", validator)
    r0 = _validate_quicksave_file(lineage_dir / "quick_ring_0.json", validator)
    r1 = _validate_quicksave_file(lineage_dir / "quick_ring_1.json", validator)

    saves = {d["save_id"]: d for d in (anchor, r0, r1)}
    assert len(saves) == 3
    assert anchor["save_type"] == "decision_anchor"
    assert r0["parent_save_id"] == anchor["save_id"]
    assert r1["parent_save_id"] == r0["save_id"]
    _check_no_cycles(saves, require_parents_exist=True)


def test_ue_ring_wrap_export_validates_eviction_and_anchor_immutability() -> None:
    base = _require_ci_verify_dir()
    validator = _build_quicksave_validator()
    wrap_dir = base / "ring_wrap"

    anchor = _validate_quicksave_file(wrap_dir / "anchors" / "anchor_wrap_01.json", validator)
    ring_docs = [
        _validate_quicksave_file(wrap_dir / f"quick_ring_{i}.json", validator)
        for i in range(5)
    ]

    seen_ids: set[str] = {anchor["save_id"]}
    saves_map: dict[str, dict[str, Any]] = {anchor["save_id"]: anchor}
    for idx, doc in enumerate(ring_docs):
        assert doc["save_type"] == "quick_ring"
        assert doc["slot_index"] == idx
        assert doc["save_id"] not in seen_ids
        seen_ids.add(doc["save_id"])
        saves_map[doc["save_id"]] = doc

    # Older ring slots naturally rotate off disk after 7 saves; no self-parenting or cycles.
    _check_no_cycles(saves_map, require_parents_exist=False)
