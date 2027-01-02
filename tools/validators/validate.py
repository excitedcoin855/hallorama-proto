from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path
from typing import Any

from jsonschema import Draft202012Validator

REPO_ROOT = Path(__file__).resolve().parents[2]
DEFAULT_SCHEMA_PATH = REPO_ROOT / "SCHEMA.json"

SUBDIR_SCHEMA_TYPES = {
    "entities": "entity",
    "districts": "district",
    "missions": "mission",
    "cutscenes": "cutscene",
    "saves": "quicksave",
}

OPTIONAL_V2_SUBDIR_SCHEMA_TYPES = {
    "story_codex": "story_codex",
    "dialogue_trees": "dialogue_tree",
    "abilities": "ability",
    "ai_behaviors": "ai_behavior",
    "destruction_rules": "destruction_rule",
    "placement_boxes": "placement_box",
    "animation_sequences": "animation_sequence",
    "signals": "signals",
    "studio_graphs": "studio_graph",
    "completion_gates": "completion_gates",
}


def load_json(path: Path) -> Any:
    return json.loads(path.read_text(encoding="utf-8"))


_SCHEMA_CACHE: dict[tuple[Path, int, int], tuple[dict[str, Any], dict[str, Draft202012Validator]]] = {}


def _get_cached_schema_and_validators(
    schema_path: Path,
) -> tuple[dict[str, Any], dict[str, Draft202012Validator]]:
    resolved = schema_path.resolve()
    st = resolved.stat()
    key = (resolved, st.st_mtime_ns, st.st_size)
    cached = _SCHEMA_CACHE.get(key)
    if cached is not None:
        return cached
    schema = load_json(resolved)
    Draft202012Validator.check_schema(schema)
    entry: tuple[dict[str, Any], dict[str, Draft202012Validator]] = (schema, {})
    _SCHEMA_CACHE.clear()
    _SCHEMA_CACHE[key] = entry
    return entry


def build_validator(schema_path: Path = DEFAULT_SCHEMA_PATH) -> Draft202012Validator:
    schema, _ = _get_cached_schema_and_validators(schema_path)
    return Draft202012Validator(schema)


def _walk_strings(value: Any, trail: str = "$") -> list[tuple[str, str]]:
    results: list[tuple[str, str]] = []
    if isinstance(value, str):
        results.append((trail, value))
    elif isinstance(value, dict):
        for k, v in value.items():
            results.extend(_walk_strings(v, f"{trail}.{k}"))
    elif isinstance(value, list):
        for idx, item in enumerate(value):
            results.extend(_walk_strings(item, f"{trail}[{idx}]"))
    return results


def _schema_errors_for_def(
    schema: dict[str, Any],
    def_name: str,
    doc: Any,
    label: str,
    validator_cache: dict[str, Draft202012Validator] | None = None,
) -> list[str]:
    validator = validator_cache.get(def_name) if validator_cache is not None else None
    if validator is None:
        subschema = {
            "$schema": schema.get("$schema", "https://json-schema.org/draft/2020-12/schema"),
            "$defs": schema["$defs"],
            "$ref": f"#/$defs/{def_name}",
        }
        validator = Draft202012Validator(subschema)
        if validator_cache is not None:
            validator_cache[def_name] = validator
    errors: list[str] = []
    for err in sorted(validator.iter_errors(doc), key=lambda e: list(e.absolute_path)):
        path_str = ".".join(str(p) for p in err.absolute_path) or "<root>"
        errors.append(f"{label}: schema error at {path_str}: {err.message}")
    return errors


def _validate_var_ref(
    label: str,
    ctx: str,
    var_key: str,
    value: int | None,
    variables: dict[str, dict[str, Any]],
    errors: list[str],
) -> None:
    if var_key not in variables:
        errors.append(f"{label}: {ctx} references unknown world_var '{var_key}'")
        return
    if value is not None:
        states = variables[var_key]["states"]
        if str(value) not in states:
            errors.append(
                f"{label}: {ctx} uses undeclared state {value} for world_var '{var_key}' "
                f"(allowed: {sorted(int(k) for k in states)})"
            )


def _check_path_hygiene(label: str, doc: Any, errors: list[str]) -> None:
    for trail, text in _walk_strings(doc):
        lower = text.lower().replace("\\", "/")
        if lower.startswith("inbox/") or "/inbox/" in lower or lower.startswith("vault://inbox/"):
            errors.append(f"{label}: {trail} references gitignored inbox/: {text!r}")
        if (
            lower.startswith("assets/")
            or lower.startswith("/game/")
            or lower.startswith("vault://")
        ) and ".." in lower.split("/"):
            errors.append(f"{label}: {trail} contains forbidden path traversal '..': {text!r}")


def _def_name_for_schema_type(schema_type: str) -> str:
    if schema_type == "signals":
        return "signal_doc"
    if schema_type == "completion_gates":
        return "completion_gate_doc"
    return f"{schema_type}_doc"


def _validate_mission_step(
    label: str,
    step: dict[str, Any],
    district_ids: set[str],
    entity_ids: set[str],
    cutscene_ids: set[str],
    variables: dict[str, dict[str, Any]],
    errors: list[str],
    prefix: str = "step",
) -> None:
    sid = step.get("step_id", "?")
    if step.get("district_id") not in district_ids:
        errors.append(f"{label}: {prefix} '{sid}' references unknown district_id '{step.get('district_id')}'")
    if "target_entity_id" in step and step["target_entity_id"] not in entity_ids:
        errors.append(f"{label}: {prefix} '{sid}' references unknown target_entity_id '{step['target_entity_id']}'")
    if "cutscene_id" in step and step["cutscene_id"] not in cutscene_ids:
        errors.append(f"{label}: {prefix} '{sid}' references unknown cutscene_id '{step['cutscene_id']}'")
    for cond in step.get("requires", []) if isinstance(step.get("requires"), list) else []:
        if isinstance(cond, dict):
            _validate_var_ref(label, f"{prefix} '{sid}' requires", cond.get("var", ""), cond.get("value"), variables, errors)
    for eff in step.get("effects", []) if isinstance(step.get("effects"), list) else []:
        if isinstance(eff, dict):
            _validate_var_ref(label, f"{prefix} '{sid}' effects", eff.get("var", ""), eff.get("set_value"), variables, errors)


def validate_data_dir(
    data_dir: Path,
    schema_path: Path = DEFAULT_SCHEMA_PATH,
) -> tuple[list[str], dict[str, int]]:
    """Validate all JSON documents under data_dir against SCHEMA.json and cross-file rules."""
    errors: list[str] = []
    counts: dict[str, int] = {
        "world_vars": 0,
        "entities": 0,
        "districts": 0,
        "missions": 0,
        "cutscenes": 0,
        "saves": 0,
    }

    if not data_dir.exists() or not data_dir.is_dir():
        return [f"data directory does not exist: {data_dir}"], counts

    schema, def_validators = _get_cached_schema_and_validators(schema_path)

    world_vars_path = data_dir / "world_vars.json"
    variables: dict[str, dict[str, Any]] = {}
    if not world_vars_path.exists():
        errors.append(f"missing required file: {world_vars_path}")
    else:
        try:
            wv_doc = load_json(world_vars_path)
        except json.JSONDecodeError as exc:
            errors.append(f"{world_vars_path}: invalid JSON: {exc}")
            wv_doc = None
        if wv_doc is not None:
            counts["world_vars"] = 1
            wv_label = str(world_vars_path)
            _check_path_hygiene(wv_label, wv_doc, errors)
            errors.extend(_schema_errors_for_def(schema, "world_vars_doc", wv_doc, wv_label, def_validators))
            if isinstance(wv_doc, dict):
                for section in ("variables", "dynamic_variables"):
                    sec_map = wv_doc.get(section)
                    if isinstance(sec_map, dict):
                        for var_key, var_def in sec_map.items():
                            variables[var_key] = var_def
                            if isinstance(var_def, dict):
                                states = var_def.get("states", {})
                                default_val = var_def.get("default_value")
                                if isinstance(states, dict) and str(default_val) not in states:
                                    errors.append(
                                        f"{wv_label}: variable '{var_key}' default_value "
                                        f"{default_val} is not present in states"
                                    )

    # Optional v2 root assets_manifest.json
    manifest_asset_ids: set[str] = set()
    manifest_path = data_dir / "assets_manifest.json"
    if manifest_path.exists():
        m_label = str(manifest_path)
        try:
            m_doc = load_json(manifest_path)
        except json.JSONDecodeError as exc:
            errors.append(f"{m_label}: invalid JSON: {exc}")
            m_doc = None
        if m_doc is not None:
            counts["assets_manifest"] = 1
            _check_path_hygiene(m_label, m_doc, errors)
            errors.extend(_schema_errors_for_def(schema, "assets_manifest_doc", m_doc, m_label, def_validators))
            if isinstance(m_doc, dict) and isinstance(m_doc.get("assets"), list):
                for item in m_doc["assets"]:
                    if isinstance(item, dict) and isinstance(item.get("asset_id"), str):
                        aid = item["asset_id"]
                        if aid in manifest_asset_ids:
                            errors.append(f"{m_label}: duplicate asset_id '{aid}'")
                        manifest_asset_ids.add(aid)

    loaded: dict[str, list[tuple[Path, dict[str, Any]]]] = {k: [] for k in SUBDIR_SCHEMA_TYPES}

    for subdir, expected_type in SUBDIR_SCHEMA_TYPES.items():
        dir_path = data_dir / subdir
        if not dir_path.exists():
            errors.append(f"missing required subdirectory: {dir_path}")
            continue
        def_name = f"{expected_type}_doc"
        for json_file in sorted(dir_path.glob("*.json")):
            label = str(json_file)
            try:
                doc = load_json(json_file)
            except json.JSONDecodeError as exc:
                errors.append(f"{label}: invalid JSON: {exc}")
                continue
            counts[subdir] += 1
            _check_path_hygiene(label, doc, errors)
            errors.extend(_schema_errors_for_def(schema, def_name, doc, label, def_validators))
            if isinstance(doc, dict):
                if doc.get("schema_type") != expected_type:
                    errors.append(
                        f"{label}: expected schema_type '{expected_type}' inside {subdir}/, "
                        f"got {doc.get('schema_type')!r}"
                    )
                loaded[subdir].append((json_file, doc))

    # Optional v2 subdirectories (silently skipped when absent for Phase 0-5 compatibility)
    loaded_v2: dict[str, list[tuple[Path, dict[str, Any]]]] = {k: [] for k in OPTIONAL_V2_SUBDIR_SCHEMA_TYPES}
    for subdir, expected_type in OPTIONAL_V2_SUBDIR_SCHEMA_TYPES.items():
        dir_path = data_dir / subdir
        if not dir_path.exists():
            continue
        json_files = sorted(dir_path.glob("*.json"))
        if not json_files:
            continue
        counts[subdir] = 0
        def_name = _def_name_for_schema_type(expected_type)
        for json_file in json_files:
            label = str(json_file)
            try:
                doc = load_json(json_file)
            except json.JSONDecodeError as exc:
                errors.append(f"{label}: invalid JSON: {exc}")
                continue
            counts[subdir] += 1
            _check_path_hygiene(label, doc, errors)
            errors.extend(_schema_errors_for_def(schema, def_name, doc, label, def_validators))
            if isinstance(doc, dict):
                if doc.get("schema_type") != expected_type:
                    errors.append(
                        f"{label}: expected schema_type '{expected_type}' inside {subdir}/, "
                        f"got {doc.get('schema_type')!r}"
                    )
                loaded_v2[subdir].append((json_file, doc))

    # Build registries & enforce uniqueness
    entity_ids: set[str] = set()
    district_ids: set[str] = set()
    mission_ids: set[str] = set()
    cutscene_ids: set[str] = set()
    deadline_ids: set[str] = set()
    save_ids: set[str] = set()
    signal_ids: set[str] = set()
    ability_ids: set[str] = set()
    dialogue_tree_ids: set[str] = set()
    anim_seq_ids: set[str] = set()
    outcome_ids: set[str] = set()

    for path, doc in loaded["entities"]:
        eid = doc.get("entity_id")
        if isinstance(eid, str):
            if eid in entity_ids:
                errors.append(f"{path}: duplicate entity_id '{eid}'")
            entity_ids.add(eid)

    for path, doc in loaded["districts"]:
        did = doc.get("district_id")
        if isinstance(did, str):
            if did in district_ids:
                errors.append(f"{path}: duplicate district_id '{did}'")
            district_ids.add(did)

    for path, doc in loaded["missions"]:
        mid = doc.get("mission_id")
        if isinstance(mid, str):
            if mid in mission_ids:
                errors.append(f"{path}: duplicate mission_id '{mid}'")
            mission_ids.add(mid)
        for dl in doc.get("deadlines", []) if isinstance(doc.get("deadlines"), list) else []:
            if isinstance(dl, dict) and isinstance(dl.get("deadline_id"), str):
                dlid = dl["deadline_id"]
                if dlid in deadline_ids:
                    errors.append(f"{path}: duplicate deadline_id '{dlid}'")
                deadline_ids.add(dlid)
        for out in doc.get("outcomes", []) if isinstance(doc.get("outcomes"), list) else []:
            if isinstance(out, dict) and isinstance(out.get("outcome_id"), str):
                outcome_ids.add(out["outcome_id"])

    for path, doc in loaded["cutscenes"]:
        cid = doc.get("cutscene_id")
        if isinstance(cid, str):
            if cid in cutscene_ids:
                errors.append(f"{path}: duplicate cutscene_id '{cid}'")
            cutscene_ids.add(cid)

    for path, doc in loaded["saves"]:
        sid = doc.get("save_id")
        if isinstance(sid, str):
            if sid in save_ids:
                errors.append(f"{path}: duplicate save_id '{sid}'")
            save_ids.add(sid)

    for path, doc in loaded_v2["signals"]:
        for sig in doc.get("signals", []) if isinstance(doc.get("signals"), list) else []:
            if isinstance(sig, dict) and isinstance(sig.get("signal_id"), str):
                sig_id = sig["signal_id"]
                if sig_id in signal_ids:
                    errors.append(f"{path}: duplicate signal_id '{sig_id}'")
                signal_ids.add(sig_id)

    for path, doc in loaded_v2["abilities"]:
        aid = doc.get("ability_id")
        if isinstance(aid, str):
            if aid in ability_ids:
                errors.append(f"{path}: duplicate ability_id '{aid}'")
            ability_ids.add(aid)

    for path, doc in loaded_v2["dialogue_trees"]:
        tid = doc.get("tree_id")
        if isinstance(tid, str):
            if tid in dialogue_tree_ids:
                errors.append(f"{path}: duplicate tree_id '{tid}'")
            dialogue_tree_ids.add(tid)

    for path, doc in loaded_v2["animation_sequences"]:
        asid = doc.get("anim_seq_id")
        if isinstance(asid, str):
            if asid in anim_seq_ids:
                errors.append(f"{path}: duplicate anim_seq_id '{asid}'")
            anim_seq_ids.add(asid)

    # Cross-file semantic validation (v1 core)
    if variables:
        for path, doc in loaded["entities"]:
            label = str(path)
            var_key = doc.get("world_var")
            if isinstance(var_key, str):
                _validate_var_ref(label, "world_var", var_key, None, variables, errors)
                if var_key in variables:
                    var_def = variables[var_key]
                    if doc.get("entity_id") != var_def.get("id"):
                        errors.append(
                            f"{label}: entity_id {doc.get('entity_id')!r} does not match "
                            f"world_vars[{var_key!r}].id {var_def.get('id')!r}"
                        )
                    var_states = var_def.get("states", {})
                    for slot_name, slot in (doc.get("states") or {}).items():
                        if isinstance(slot, dict):
                            sval = str(slot.get("state_value"))
                            if sval in var_states and slot.get("label") != var_states[sval]:
                                errors.append(
                                    f"{label}: states.{slot_name}.label {slot.get('label')!r} "
                                    f"does not match world_vars[{var_key!r}].states[{sval!r}] "
                                    f"{var_states[sval]!r}"
                                )
            did = doc.get("district_id")
            if isinstance(did, str) and district_ids and did not in district_ids:
                errors.append(f"{label}: references unknown district_id '{did}'")

        for path, doc in loaded["districts"]:
            label = str(path)
            for eid in doc.get("entities", []) if isinstance(doc.get("entities"), list) else []:
                if eid not in entity_ids:
                    errors.append(f"{label}: references unknown entity_id '{eid}'")
            for cdid in doc.get("connected_districts", []) if isinstance(doc.get("connected_districts"), list) else []:
                if cdid not in district_ids:
                    errors.append(f"{label}: connected_districts references unknown '{cdid}'")
            for idx, ov in enumerate(doc.get("fog_overrides", []) if isinstance(doc.get("fog_overrides"), list) else []):
                if isinstance(ov, dict) and isinstance(ov.get("condition"), dict):
                    cond = ov["condition"]
                    _validate_var_ref(label, f"fog_overrides[{idx}].condition", cond.get("var", ""), cond.get("value"), variables, errors)

        for path, doc in loaded["missions"]:
            label = str(path)
            for field in ("source_district", "target_district"):
                did = doc.get(field)
                if isinstance(did, str) and did not in district_ids:
                    errors.append(f"{label}: {field} references unknown district_id '{did}'")
            for step in doc.get("steps", []) if isinstance(doc.get("steps"), list) else []:
                if isinstance(step, dict):
                    _validate_mission_step(label, step, district_ids, entity_ids, cutscene_ids, variables, errors)
            for sm in doc.get("sub_missions", []) if isinstance(doc.get("sub_missions"), list) else []:
                if isinstance(sm, dict):
                    sm_id = sm.get("sub_id", "?")
                    sm_did = sm.get("district_id")
                    if isinstance(sm_did, str) and sm_did not in district_ids:
                        errors.append(f"{label}: sub_mission '{sm_id}' references unknown district_id '{sm_did}'")
                    for cond in sm.get("start_conditions", []) if isinstance(sm.get("start_conditions"), list) else []:
                        if isinstance(cond, dict):
                            _validate_var_ref(label, f"sub_mission '{sm_id}' start_conditions", cond.get("var", ""), cond.get("value"), variables, errors)
                    for eff in sm.get("completion_effects", []) if isinstance(sm.get("completion_effects"), list) else []:
                        if isinstance(eff, dict):
                            _validate_var_ref(label, f"sub_mission '{sm_id}' completion_effects", eff.get("var", ""), eff.get("set_value"), variables, errors)
                    for act_mid in sm.get("activates_missions", []) if isinstance(sm.get("activates_missions"), list) else []:
                        if act_mid not in mission_ids:
                            errors.append(f"{label}: sub_mission '{sm_id}' activates unknown mission_id '{act_mid}'")
            for pcr in doc.get("placement_cutscene_refs", []) if isinstance(doc.get("placement_cutscene_refs"), list) else []:
                if isinstance(pcr, dict):
                    for hook in ("on_start", "on_complete", "on_fail"):
                        cs_ref = pcr.get(hook)
                        if isinstance(cs_ref, str) and cs_ref not in cutscene_ids:
                            errors.append(f"{label}: placement_cutscene_refs.{hook} references unknown cutscene_id '{cs_ref}'")
            for dl in doc.get("deadlines", []) if isinstance(doc.get("deadlines"), list) else []:
                if not isinstance(dl, dict):
                    continue
                dlid = dl.get("deadline_id", "?")
                sc = dl.get("success_condition")
                if isinstance(sc, dict):
                    _validate_var_ref(label, f"deadline '{dlid}' success_condition", sc.get("var", ""), sc.get("value"), variables, errors)
                fa = dl.get("fallback_action")
                if isinstance(fa, dict):
                    if "cutscene_id" in fa and fa["cutscene_id"] not in cutscene_ids:
                        errors.append(f"{label}: deadline '{dlid}' fallback_action references unknown cutscene_id '{fa['cutscene_id']}'")
                    if "spawn_entity_id" in fa and fa["spawn_entity_id"] not in entity_ids:
                        errors.append(f"{label}: deadline '{dlid}' fallback_action references unknown spawn_entity_id '{fa['spawn_entity_id']}'")
                    for eff in fa.get("effects", []) if isinstance(fa.get("effects"), list) else []:
                        if isinstance(eff, dict):
                            _validate_var_ref(label, f"deadline '{dlid}' fallback_action.effects", eff.get("var", ""), eff.get("set_value"), variables, errors)
            for out in doc.get("outcomes", []) if isinstance(doc.get("outcomes"), list) else []:
                if not isinstance(out, dict):
                    continue
                oid = out.get("outcome_id", "?")
                if "cutscene_id" in out and out["cutscene_id"] not in cutscene_ids:
                    errors.append(f"{label}: outcome '{oid}' references unknown cutscene_id '{out['cutscene_id']}'")
                for cond in out.get("conditions", []) if isinstance(out.get("conditions"), list) else []:
                    if isinstance(cond, dict):
                        _validate_var_ref(label, f"outcome '{oid}' conditions", cond.get("var", ""), cond.get("value"), variables, errors)
                for eff in out.get("effects", []) if isinstance(out.get("effects"), list) else []:
                    if isinstance(eff, dict):
                        _validate_var_ref(label, f"outcome '{oid}' effects", eff.get("var", ""), eff.get("set_value"), variables, errors)

        for path, doc in loaded["cutscenes"]:
            label = str(path)
            duration = doc.get("duration_sec")
            if doc.get("district_id") not in district_ids:
                errors.append(f"{label}: references unknown district_id '{doc.get('district_id')}'")
            music = doc.get("music")
            if isinstance(music, dict) and isinstance(duration, (int, float)):
                fi = music.get("fade_in_sec", 0)
                fo = music.get("fade_out_sec", 0)
                if isinstance(fi, (int, float)) and isinstance(fo, (int, float)) and (fi + fo > duration):
                    errors.append(f"{label}: music fade_in_sec ({fi}) + fade_out_sec ({fo}) exceeds duration_sec ({duration})")
            for cue in doc.get("dialogue_cues", []) if isinstance(doc.get("dialogue_cues"), list) else []:
                if not isinstance(cue, dict):
                    continue
                cid = cue.get("cue_id", "?")
                at_s = cue.get("at_sec")
                dur_s = cue.get("duration_sec")
                if isinstance(duration, (int, float)) and isinstance(at_s, (int, float)) and isinstance(dur_s, (int, float)) and at_s + dur_s > duration:
                    errors.append(f"{label}: dialogue cue '{cid}' ({at_s} + {dur_s}) exceeds cutscene duration_sec ({duration})")
                for eid in cue.get("required_entities", []) if isinstance(cue.get("required_entities"), list) else []:
                    if eid not in entity_ids:
                        errors.append(f"{label}: dialogue cue '{cid}' references unknown entity_id '{eid}'")
                cond = cue.get("condition")
                if isinstance(cond, dict):
                    _validate_var_ref(label, f"dialogue cue '{cid}' condition", cond.get("var", ""), cond.get("value"), variables, errors)
            for cam in doc.get("camera_cues", []) if isinstance(doc.get("camera_cues"), list) else []:
                if not isinstance(cam, dict):
                    continue
                cid = cam.get("cue_id", "?")
                at_s = cam.get("at_sec")
                if isinstance(duration, (int, float)) and isinstance(at_s, (int, float)) and at_s > duration:
                    errors.append(f"{label}: camera cue '{cid}' at_sec ({at_s}) exceeds cutscene duration_sec ({duration})")
                feid = cam.get("focus_entity_id")
                if isinstance(feid, str) and feid not in entity_ids:
                    errors.append(f"{label}: camera cue '{cid}' references unknown focus_entity_id '{feid}'")
            for trig in doc.get("world_var_triggers", []) if isinstance(doc.get("world_var_triggers"), list) else []:
                if not isinstance(trig, dict):
                    continue
                at_s = trig.get("at_sec")
                if isinstance(duration, (int, float)) and isinstance(at_s, (int, float)) and at_s > duration:
                    errors.append(f"{label}: world_var_trigger at_sec ({at_s}) exceeds cutscene duration_sec ({duration})")
                eff = trig.get("effect")
                if isinstance(eff, dict):
                    _validate_var_ref(label, "world_var_trigger effect", eff.get("var", ""), eff.get("set_value"), variables, errors)

        save_lineage: dict[str, tuple[str, str | None]] = {}
        for path, doc in loaded["saves"]:
            label = str(path)
            if doc.get("district_id") not in district_ids:
                errors.append(f"{label}: references unknown district_id '{doc.get('district_id')}'")
            ws = doc.get("world_state")
            if isinstance(ws, dict):
                for var_key, val in ws.items():
                    _validate_var_ref(label, "world_state", var_key, val, variables, errors)
            for timer in doc.get("active_timers", []) if isinstance(doc.get("active_timers"), list) else []:
                if isinstance(timer, dict):
                    dlid = timer.get("deadline_id")
                    if dlid not in deadline_ids:
                        errors.append(f"{label}: active_timers references unknown deadline_id '{dlid}'")
            sid = doc.get("save_id")
            parent_id = doc.get("parent_save_id")
            if isinstance(sid, str):
                if isinstance(parent_id, str):
                    if parent_id not in save_ids:
                        errors.append(f"{label}: parent_save_id '{parent_id}' does not match any existing save_id")
                    save_lineage[sid] = (label, parent_id)
                else:
                    save_lineage[sid] = (label, None)

        reported_cycles: set[tuple[str, ...]] = set()
        for start_id in sorted(save_lineage):
            visited_order: list[str] = []
            visited_index: dict[str, int] = {}
            curr: str | None = start_id
            while curr is not None and curr in save_lineage:
                if curr in visited_index:
                    cycle = visited_order[visited_index[curr]:]
                    canonical = tuple(sorted(cycle))
                    if canonical not in reported_cycles:
                        reported_cycles.add(canonical)
                        label = save_lineage[curr][0]
                        cycle_str = " -> ".join(cycle + [curr])
                        errors.append(f"{label}: cyclic parent_save_id lineage detected: {cycle_str}")
                    break
                visited_index[curr] = len(visited_order)
                visited_order.append(curr)
                curr = save_lineage[curr][1]

        # Cross-file semantic validation (v2 optional extensions)
        for path, doc in loaded_v2["dialogue_trees"]:
            label = str(path)
            sp = doc.get("speaker_entity_id")
            if isinstance(sp, str) and sp not in entity_ids:
                errors.append(f"{label}: speaker_entity_id references unknown entity_id '{sp}'")
            nodes = doc.get("nodes") if isinstance(doc.get("nodes"), list) else []
            node_ids: set[str] = set()
            for n in nodes:
                if isinstance(n, dict) and isinstance(n.get("node_id"), str):
                    nid = n["node_id"]
                    if nid in node_ids:
                        errors.append(f"{label}: duplicate dialogue node_id '{nid}'")
                    node_ids.add(nid)
            start = doc.get("start_node_id")
            if isinstance(start, str) and start not in node_ids:
                errors.append(f"{label}: start_node_id '{start}' not found in nodes")
            for n in nodes:
                if not isinstance(n, dict):
                    continue
                nid = n.get("node_id", "?")
                for ch in n.get("choices", []) if isinstance(n.get("choices"), list) else []:
                    if isinstance(ch, dict):
                        nxt = ch.get("next_node_id")
                        if isinstance(nxt, str) and nxt not in node_ids:
                            errors.append(f"{label}: node '{nid}' choice '{ch.get('choice_id')}' targets unknown node '{nxt}'")

        for path, doc in loaded_v2["ai_behaviors"]:
            label = str(path)
            states = doc.get("states") if isinstance(doc.get("states"), list) else []
            state_ids: set[str] = set()
            for st in states:
                if isinstance(st, dict) and isinstance(st.get("state_id"), str):
                    st_id = st["state_id"]
                    if st_id in state_ids:
                        errors.append(f"{label}: duplicate ai_behavior state_id '{st_id}'")
                    state_ids.add(st_id)
            init_s = doc.get("initial_state")
            if isinstance(init_s, str) and init_s not in state_ids:
                errors.append(f"{label}: initial_state '{init_s}' not found in states")
            for st in states:
                if not isinstance(st, dict):
                    continue
                for tr in st.get("transitions", []) if isinstance(st.get("transitions"), list) else []:
                    if isinstance(tr, dict):
                        tgt = tr.get("target_state")
                        if isinstance(tgt, str) and tgt not in state_ids:
                            errors.append(f"{label}: transition targets unknown state '{tgt}'")

        for path, doc in loaded_v2["destruction_rules"]:
            label = str(path)
            tgt = doc.get("target_entity_id")
            if isinstance(tgt, str) and tgt not in entity_ids:
                errors.append(f"{label}: target_entity_id references unknown entity_id '{tgt}'")

        for path, doc in loaded_v2["placement_boxes"]:
            label = str(path)
            did = doc.get("district_id")
            if isinstance(did, str) and did not in district_ids:
                errors.append(f"{label}: references unknown district_id '{did}'")
            for entry in (doc.get("rules") or []) + (doc.get("placements") or []):
                if isinstance(entry, dict):
                    eid = entry.get("entity_id")
                    if isinstance(eid, str) and eid not in entity_ids:
                        errors.append(f"{label}: placement references unknown entity_id '{eid}'")

        for path, doc in loaded_v2["animation_sequences"]:
            label = str(path)
            dur = doc.get("duration_sec")
            if isinstance(dur, (int, float)):
                for ntf in doc.get("notifies", []) if isinstance(doc.get("notifies"), list) else []:
                    if isinstance(ntf, dict) and isinstance(ntf.get("at_sec"), (int, float)) and ntf["at_sec"] > dur:
                        errors.append(f"{label}: notify at_sec ({ntf['at_sec']}) exceeds duration_sec ({dur})")
                for clip in doc.get("clips", []) if isinstance(doc.get("clips"), list) else []:
                    if isinstance(clip, dict):
                        cid = clip.get("clip_id", "?")
                        cdur = float(clip.get("duration_sec", 0.0))
                        bi = float(clip.get("blend_in_sec", 0.0))
                        bo = float(clip.get("blend_out_sec", 0.0))
                        cw = clip.get("cancel_window_sec")
                        if bi + bo > cdur:
                            errors.append(f"{label}: clip '{cid}' blend_in ({bi}) + blend_out ({bo}) exceeds clip duration_sec ({cdur})")
                        if isinstance(cw, (int, float)) and cw > cdur:
                            errors.append(f"{label}: clip '{cid}' cancel_window_sec ({cw}) exceeds clip duration_sec ({cdur})")
                comp = doc.get("composite_clips")
                if isinstance(comp, dict):
                    for seg_name, seg in comp.items():
                        if isinstance(seg, dict):
                            s0 = float(seg.get("start_sec", 0.0))
                            sd = float(seg.get("duration_sec", 0.0))
                            if s0 + sd > float(dur):
                                errors.append(
                                    f"{label}: composite_clips.{seg_name} ({s0} + {sd}) exceeds duration_sec ({dur})"
                                )

        for path, doc in loaded_v2["studio_graphs"]:
            label = str(path)
            gdid = doc.get("district_id")
            if isinstance(gdid, str) and gdid not in district_ids:
                errors.append(f"{label}: references unknown district_id '{gdid}'")
            node_ids = set()
            for n in doc.get("nodes", []) if isinstance(doc.get("nodes"), list) else []:
                if isinstance(n, dict) and isinstance(n.get("node_id"), str):
                    nid = n["node_id"]
                    if nid in node_ids:
                        errors.append(f"{label}: duplicate graph node_id '{nid}'")
                    node_ids.add(nid)
            for e in doc.get("edges", []) if isinstance(doc.get("edges"), list) else []:
                if isinstance(e, dict):
                    if e.get("from_node") not in node_ids:
                        errors.append(f"{label}: edge from_node '{e.get('from_node')}' not in nodes")
                    if e.get("to_node") not in node_ids:
                        errors.append(f"{label}: edge to_node '{e.get('to_node')}' not in nodes")
            for tc in doc.get("trigger_circles", []) if isinstance(doc.get("trigger_circles"), list) else []:
                if isinstance(tc, dict):
                    tdid = tc.get("district_id")
                    if isinstance(tdid, str) and tdid not in district_ids:
                        errors.append(f"{label}: trigger_circle '{tc.get('circle_id')}' references unknown district '{tdid}'")

        behavior_ids = {d.get("behavior_id") for _, d in loaded_v2["ai_behaviors"] if isinstance(d.get("behavior_id"), str)}
        destruction_ids = {d.get("rule_id") for _, d in loaded_v2["destruction_rules"] if isinstance(d.get("rule_id"), str)}
        for path, doc in loaded["entities"]:
            label = str(path)
            bid = doc.get("behavior_id")
            if isinstance(bid, str) and bid not in behavior_ids:
                errors.append(f"{label}: behavior_id references unknown '{bid}'")
            for drid in doc.get("destruction_rule_ids", []) if isinstance(doc.get("destruction_rule_ids"), list) else []:
                if drid not in destruction_ids:
                    errors.append(f"{label}: destruction_rule_ids references unknown '{drid}'")
            for aref in doc.get("animation_refs", []) if isinstance(doc.get("animation_refs"), list) else []:
                if aref not in anim_seq_ids:
                    errors.append(f"{label}: animation_refs references unknown '{aref}'")

        for path, doc in loaded_v2["completion_gates"]:
            label = str(path)
            for did in doc.get("required_districts", []) if isinstance(doc.get("required_districts"), list) else []:
                if did not in district_ids:
                    errors.append(f"{label}: required_districts references unknown '{did}'")
            for oid in doc.get("required_outcomes", []) if isinstance(doc.get("required_outcomes"), list) else []:
                if oid not in outcome_ids:
                    errors.append(f"{label}: required_outcomes references unknown '{oid}'")

    return errors, counts


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Validate hallorama-proto JSON data against SCHEMA.json and cross-file rules."
    )
    parser.add_argument("data_dir", nargs="?", default="data", help="Path to the data directory (default: data).")
    parser.add_argument("--schema", default=str(DEFAULT_SCHEMA_PATH), help="Path to SCHEMA.json (default: repo root SCHEMA.json).")
    args = parser.parse_args(argv)

    errors, counts = validate_data_dir(Path(args.data_dir), Path(args.schema))
    summary = ", ".join(f"{k}={v}" for k, v in counts.items())
    if errors:
        print(f"VALIDATION FAILED ({len(errors)} error(s)) [{summary}]")
        for err in errors:
            print(f"  - {err}")
        return 1

    print(f"VALIDATION OK [{summary}]")
    return 0


if __name__ == "__main__":
    sys.exit(main())
