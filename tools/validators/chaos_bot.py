"""Headless deterministic Chaos Bot simulator validating data/ state graphs & T_m invariants.

Supports Milestone 1 Open-World mode classification:
- `dev` mode (default): unresolved hooks tagged `open_hook: true` are recorded as non-fatal
  `OPEN_HOOK` warnings, while unreachable outcomes, cycles, orphans, and missing
  `skip_if_absent` guards fail as fatal `SOFTLOCK` / invariant errors.
- `release` mode (`--mode release`): enforces `data/completion_gates/*.json` and fails on
  any forbidden `OPEN_HOOK` or unsatisfied required outcome/district/signal.

Usage:
    python -m tools.validators.chaos_bot --data data --runs 2000 --seed 42 --mode dev
"""

from __future__ import annotations

import argparse
import collections
import json
import random
import sys
import time
from pathlib import Path
from typing import Any

VALID_FALLBACK_RULES = {"EMPTY", "FALLEN_BEACON", "RIVAL_SOLO"}
VALID_FOG_MOODS = {"calm_mist", "storm_amber", "echo_corrupt"}


def _eval_op(current: int, op: str, target: int) -> bool:
    if op == "==":
        return current == target
    if op == "!=":
        return current != target
    if op == ">=":
        return current >= target
    if op == "<=":
        return current <= target
    if op == ">":
        return current > target
    if op == "<":
        return current < target
    return False


def eval_district_fog_mood(ddoc: dict[str, Any], state: dict[str, int]) -> str:
    """Evaluate district fog mood using LAST-MATCH WINS precedence (matches C++ FogController)."""
    mood = str(ddoc.get("fog_mood", "calm_mist"))
    for ov in ddoc.get("fog_overrides", []):
        cond = ov.get("condition", {})
        vk = cond.get("var")
        if vk in state and _eval_op(state[vk], cond.get("op", "=="), int(cond.get("value", 0))):
            mood = str(ov.get("fog_mood", mood))
    return mood


def _load_bundle(data_dir: Path) -> dict[str, Any]:
    wv_raw = json.loads((data_dir / "world_vars.json").read_text(encoding="utf-8"))
    world_vars = dict(wv_raw["variables"])
    if isinstance(wv_raw.get("dynamic_variables"), dict):
        world_vars.update(wv_raw["dynamic_variables"])

    entities: dict[str, dict[str, Any]] = {}
    for p in sorted((data_dir / "entities").glob("*.json")):
        doc = json.loads(p.read_text(encoding="utf-8"))
        entities[doc["entity_id"]] = doc

    districts: dict[str, dict[str, Any]] = {}
    for p in sorted((data_dir / "districts").glob("*.json")):
        doc = json.loads(p.read_text(encoding="utf-8"))
        districts[doc["district_id"]] = doc

    missions: list[dict[str, Any]] = [
        json.loads(p.read_text(encoding="utf-8"))
        for p in sorted((data_dir / "missions").glob("*.json"))
    ]
    cutscenes: dict[str, dict[str, Any]] = {}
    for p in sorted((data_dir / "cutscenes").glob("*.json")):
        doc = json.loads(p.read_text(encoding="utf-8"))
        cutscenes[doc["cutscene_id"]] = doc

    signals: dict[str, dict[str, Any]] = {}
    signals_dir = data_dir / "signals"
    if signals_dir.exists():
        for p in sorted(signals_dir.glob("*.json")):
            doc = json.loads(p.read_text(encoding="utf-8"))
            for sig in doc.get("signals", []):
                signals[sig["signal_id"]] = sig

    completion_gates: list[dict[str, Any]] = []
    gates_dir = data_dir / "completion_gates"
    if gates_dir.exists():
        for p in sorted(gates_dir.glob("*.json")):
            completion_gates.append(json.loads(p.read_text(encoding="utf-8")))

    return {
        "world_vars": world_vars,
        "entities": entities,
        "districts": districts,
        "missions": missions,
        "cutscenes": cutscenes,
        "signals": signals,
        "completion_gates": completion_gates,
    }


def _bfs_reachable(start: str, adj: dict[str, list[str]]) -> set[str]:
    visited = {start}
    q = collections.deque([start])
    while q:
        curr = q.popleft()
        for nxt in adj.get(curr, []):
            if nxt not in visited:
                visited.add(nxt)
                q.append(nxt)
    return visited


def _collect_open_hooks(bundle: dict[str, Any]) -> list[str]:
    hooks: list[str] = []
    for sig_id, sig in sorted(bundle["signals"].items()):
        if sig.get("open_hook"):
            hooks.append(f"OPEN_HOOK: signal '{sig_id}' is marked open_hook=true")
    for mdoc in bundle["missions"]:
        mid = mdoc["mission_id"]
        if mdoc.get("open_hook"):
            hooks.append(f"OPEN_HOOK: mission '{mid}' is marked open_hook=true")
        for step in mdoc.get("steps", []):
            if step.get("open_hook"):
                hooks.append(f"OPEN_HOOK: mission '{mid}' step '{step.get('step_id')}' is marked open_hook=true")
        for sm in mdoc.get("sub_missions", []):
            if sm.get("open_hook"):
                hooks.append(f"OPEN_HOOK: mission '{mid}' sub_mission '{sm.get('sub_id')}' is marked open_hook=true")
            for step in sm.get("steps", []):
                if step.get("open_hook"):
                    hooks.append(
                        f"OPEN_HOOK: mission '{mid}' sub_mission '{sm.get('sub_id')}' "
                        f"step '{step.get('step_id')}' is marked open_hook=true"
                    )
    return hooks


def _check_static_invariants(bundle: dict[str, Any]) -> list[str]:
    errors: list[str] = []
    world_vars = bundle["world_vars"]
    entities = bundle["entities"]
    districts = bundle["districts"]
    cutscenes = bundle["cutscenes"]
    missions = bundle["missions"]

    fwd_adj: dict[str, list[str]] = {did: [] for did in districts}
    rev_adj: dict[str, list[str]] = {did: [] for did in districts}
    for did, ddoc in districts.items():
        if ddoc.get("fog_mood") not in VALID_FOG_MOODS:
            errors.append(f"INVALID_FOG_MOOD: district '{did}' has fog_mood '{ddoc.get('fog_mood')}'")
        for idx, ov in enumerate(ddoc.get("fog_overrides", [])):
            if ov.get("fog_mood") not in VALID_FOG_MOODS:
                errors.append(f"INVALID_FOG_MOOD: district '{did}' fog_overrides[{idx}] has '{ov.get('fog_mood')}'")
            cond = ov.get("condition", {})
            vk = cond.get("var")
            if vk not in world_vars:
                errors.append(f"ORPHAN_VAR: district '{did}' fog_overrides[{idx}] references '{vk}'")
        for eid in ddoc.get("entities", []):
            if eid not in entities:
                errors.append(f"ORPHAN_ENTITY: district '{did}' references missing entity '{eid}'")
        for cdid in ddoc.get("connected_districts", []):
            if cdid == did:
                errors.append(f"SELF_WARP_LINK: district '{did}' connects to itself")
            elif cdid not in districts:
                errors.append(f"ORPHAN_DISTRICT: district '{did}' connects to missing '{cdid}'")
            else:
                fwd_adj[did].append(cdid)
                rev_adj[cdid].append(did)

    if len(districts) > 1:
        root = "D01" if "D01" in districts else sorted(districts.keys())[0]
        reachable_fwd = _bfs_reachable(root, fwd_adj)
        reachable_rev = _bfs_reachable(root, rev_adj)
        for did in sorted(districts.keys()):
            if did not in reachable_fwd or did not in reachable_rev:
                errors.append(f"ISOLATED_DISTRICT: district '{did}' is unreachable or trapped relative to '{root}'")

    for cid, cdoc in cutscenes.items():
        if cdoc.get("district_id") not in districts:
            errors.append(f"ORPHAN_DISTRICT: cutscene '{cid}' references missing '{cdoc.get('district_id')}'")
        for cue in cdoc.get("dialogue_cues", []):
            req_ents = cue.get("required_entities", [])
            if req_ents and not cue.get("skip_if_absent", False):
                errors.append(
                    f"MISSING_SKIP_IF_ABSENT: cutscene '{cid}' cue '{cue.get('cue_id')}' "
                    f"requires entities {req_ents} without skip_if_absent=true"
                )
            for eid in req_ents:
                if eid not in entities:
                    errors.append(f"ORPHAN_ENTITY: cutscene '{cid}' cue '{cue.get('cue_id')}' references '{eid}'")
            cond = cue.get("condition")
            if cond:
                vk = cond.get("var")
                if vk not in world_vars:
                    errors.append(f"ORPHAN_VAR: cutscene '{cid}' cue '{cue.get('cue_id')}' references '{vk}'")
                elif str(cond.get("value")) not in world_vars[vk]["states"]:
                    errors.append(
                        f"UNREACHABLE_CONDITION: cutscene '{cid}' cue '{cue.get('cue_id')}' "
                        f"uses undeclared {vk}=={cond.get('value')}"
                    )

    for mdoc in missions:
        mid = mdoc["mission_id"]
        for field in ("source_district", "target_district"):
            if mdoc.get(field) not in districts:
                errors.append(f"ORPHAN_DISTRICT: mission '{mid}' {field}='{mdoc.get(field)}'")

        for step in mdoc.get("steps", []):
            sid = step.get("step_id")
            if step.get("district_id") not in districts:
                errors.append(f"ORPHAN_DISTRICT: mission '{mid}' step '{sid}' references '{step.get('district_id')}'")
            if "target_entity_id" in step and step["target_entity_id"] not in entities:
                errors.append(f"ORPHAN_ENTITY: mission '{mid}' step '{sid}' references '{step['target_entity_id']}'")
            if "cutscene_id" in step and step["cutscene_id"] not in cutscenes:
                errors.append(f"ORPHAN_CUTSCENE: mission '{mid}' step '{sid}' references '{step['cutscene_id']}'")
            for cond in step.get("requires", []):
                vk, op, val = cond["var"], cond["op"], cond["value"]
                if vk not in world_vars:
                    errors.append(f"ORPHAN_VAR: mission '{mid}' step '{sid}' requires unknown '{vk}'")
                elif not any(_eval_op(int(s), op, val) for s in world_vars[vk]["states"]):
                    errors.append(
                        f"UNREACHABLE_CONDITION: mission '{mid}' step '{sid}' condition {vk} {op} {val} never true"
                    )

        for dl in mdoc.get("deadlines", []):
            dlid = dl.get("deadline_id")
            if dl.get("fallback_rule") not in VALID_FALLBACK_RULES:
                errors.append(f"INVALID_FALLBACK_RULE: deadline '{dlid}' rule '{dl.get('fallback_rule')}'")
            fa = dl.get("fallback_action", {})
            if "cutscene_id" in fa and fa["cutscene_id"] not in cutscenes:
                errors.append(f"ORPHAN_CUTSCENE: deadline '{dlid}' fallback references '{fa['cutscene_id']}'")
            if "spawn_entity_id" in fa and fa["spawn_entity_id"] not in entities:
                errors.append(f"ORPHAN_ENTITY: deadline '{dlid}' fallback references '{fa['spawn_entity_id']}'")

        outcomes = mdoc.get("outcomes", [])
        if not outcomes:
            errors.append(f"SOFTLOCK: mission '{mid}' defines zero outcomes")
        for out in outcomes:
            oid = out.get("outcome_id")
            if "cutscene_id" in out and out["cutscene_id"] not in cutscenes:
                errors.append(f"ORPHAN_CUTSCENE: mission '{mid}' outcome '{oid}' references '{out['cutscene_id']}'")
            for cond in out.get("conditions", []):
                vk, op, val = cond["var"], cond["op"], cond["value"]
                if vk not in world_vars:
                    errors.append(f"ORPHAN_VAR: mission '{mid}' outcome '{oid}' references unknown '{vk}'")
                elif not any(_eval_op(int(s), op, val) for s in world_vars[vk]["states"]):
                    errors.append(
                        f"UNREACHABLE_CONDITION: mission '{mid}' outcome '{oid}' condition {vk} {op} {val} never true"
                    )

    return errors


def _can_reach_any_outcome(
    mission: dict[str, Any],
    world_vars: dict[str, dict[str, Any]],
    current_state: dict[str, int],
) -> bool:
    for outcome in mission.get("outcomes", []):
        possible = True
        for cond in outcome.get("conditions", []):
            vk, op, val = cond["var"], cond["op"], cond["value"]
            cur = current_state[vk]
            if _eval_op(cur, op, val):
                continue
            vdef = world_vars[vk]
            if vdef["persistence"] == "locked" and cur != vdef["default_value"]:
                possible = False
                break
            if not any(_eval_op(int(s), op, val) for s in vdef["states"]):
                possible = False
                break
        if possible:
            return True
    return False


def _set_var(
    world_vars: dict[str, dict[str, Any]],
    state: dict[str, int],
    key: str,
    new_val: int,
) -> str:
    if not (0 <= new_val <= 255):
        raise ValueError(f"uint8 overflow: {key}={new_val}")
    vdef = world_vars[key]
    cur = state[key]
    if new_val == cur:
        return "no_change"
    if vdef["persistence"] == "locked" and cur != vdef["default_value"]:
        return "locked_rejected"
    state[key] = new_val
    return "ok"


def _evaluate_release_gates(
    bundle: dict[str, Any],
    stats: dict[str, Any],
    open_hooks: list[str],
) -> list[str]:
    gate_errors: list[str] = []
    gates = bundle["completion_gates"]
    districts = bundle["districts"]
    signals = bundle["signals"]
    outcomes_hit = stats["outcomes_hit"]

    if not gates:
        # Default release rule: zero OPEN_HOOKs allowed.
        for h in open_hooks:
            gate_errors.append(f"RELEASE_GATE_BLOCKED: {h}")
        return gate_errors

    for gate in gates:
        gid = gate.get("gate_id", "?")
        if gate.get("forbid_open_hooks", True) and open_hooks:
            for h in open_hooks:
                gate_errors.append(f"RELEASE_GATE[{gid}]: forbidden {h}")
        for did in gate.get("required_districts", []):
            if did not in districts:
                gate_errors.append(f"RELEASE_GATE[{gid}]: missing required district '{did}'")
        for sig_id in gate.get("required_signals", []):
            if sig_id not in signals:
                gate_errors.append(f"RELEASE_GATE[{gid}]: missing required signal '{sig_id}'")
        for oid in gate.get("required_outcomes", []):
            if outcomes_hit.get(oid, 0) == 0:
                gate_errors.append(f"RELEASE_GATE[{gid}]: required outcome '{oid}' never reached")
    return gate_errors


def run_chaos_bot(
    data_dir: Path,
    runs: int = 1000,
    seed: int = 42,
    max_steps: int = 24,
    max_elapsed_sec: float | None = None,
    mode: str = "dev",
) -> tuple[bool, dict[str, Any], list[str]]:
    if mode not in ("dev", "release"):
        raise ValueError(f"Invalid mode '{mode}' (expected 'dev' or 'release')")

    t0 = time.perf_counter()
    bundle = _load_bundle(data_dir)
    open_hooks = _collect_open_hooks(bundle)
    static_errors = _check_static_invariants(bundle)
    if static_errors:
        return (
            False,
            {"seed": seed, "mode": mode, "runs_completed": 0, "open_hooks": open_hooks, "static_errors": static_errors},
            static_errors,
        )

    world_vars = bundle["world_vars"]
    districts = bundle["districts"]
    missions = bundle["missions"]
    cutscenes = bundle["cutscenes"]
    district_ids = sorted(districts.keys())
    var_keys = sorted(world_vars.keys())
    all_deadlines = [dl for m in missions for dl in m.get("deadlines", [])]
    rng = random.Random(seed)

    stats: dict[str, Any] = {
        "seed": seed,
        "mode": mode,
        "runs_completed": 0,
        "districts_count": len(district_ids),
        "missions_count": len(missions),
        "cutscenes_count": len(cutscenes),
        "signals_count": len(bundle["signals"]),
        "open_hooks_count": len(open_hooks),
        "open_hooks": open_hooks,
        "outcomes_hit": {},
        "locked_rejections": 0,
        "warps": 0,
        "saves_restored": 0,
        "cue_skips": 0,
        "deadlines_expired": 0,
        "fog_mood_transitions": 0,
        "elapsed_sec": 0.0,
    }

    for run_idx in range(runs):
        trace: list[str] = []
        state = {k: int(world_vars[k]["default_value"]) for k in var_keys}
        current_district = "D01" if "D01" in districts else district_ids[0]
        last_fog = eval_district_fog_mood(districts[current_district], state)
        active_timers: dict[str, dict[str, Any]] = {}
        saves: list[dict[str, Any]] = []
        in_cutscene = False

        for step_idx in range(max_steps):
            for mdoc in missions:
                if not _can_reach_any_outcome(mdoc, world_vars, state):
                    err = (
                        f"SOFTLOCK mission={mdoc['mission_id']} seed={seed} run={run_idx} "
                        f"step={step_idx} state={state} trace={trace}"
                    )
                    return False, stats, [err]

            action = rng.choice([
                "flip_var", "warp", "start_timer", "advance_timer",
                "toggle_cutscene", "quicksave", "quickload", "eval_cutscene",
            ])

            if action == "flip_var":
                if not var_keys:
                    continue
                vk = rng.choice(var_keys)
                target_val = rng.choice([int(s) for s in world_vars[vk]["states"]])
                res = _set_var(world_vars, state, vk, target_val)
                trace.append(f"set({vk}={target_val})->{res}")
                if res == "locked_rejected":
                    stats["locked_rejections"] += 1
                elif res == "ok":
                    new_fog = eval_district_fog_mood(districts[current_district], state)
                    if new_fog not in VALID_FOG_MOODS:
                        return False, stats, [f"INVALID_FOG_EVAL district={current_district} mood={new_fog}"]
                    if new_fog != last_fog:
                        stats["fog_mood_transitions"] += 1
                        last_fog = new_fog
                for dl in all_deadlines:
                    sc = dl.get("success_condition")
                    if sc and dl["deadline_id"] in active_timers:
                        if _eval_op(state[sc["var"]], sc["op"], sc["value"]):
                            del active_timers[dl["deadline_id"]]
                            trace.append(f"timer_canceled({dl['deadline_id']})")

            elif action == "warp":
                conns = districts[current_district].get("connected_districts") or district_ids
                target_d = rng.choice(conns)
                warp_dur = round(rng.uniform(0.5, 1.5), 2)
                current_district = target_d
                stats["warps"] += 1
                new_fog = eval_district_fog_mood(districts[current_district], state)
                if new_fog not in VALID_FOG_MOODS:
                    return False, stats, [f"INVALID_FOG_EVAL district={current_district} mood={new_fog}"]
                if new_fog != last_fog:
                    stats["fog_mood_transitions"] += 1
                    last_fog = new_fog
                trace.append(f"warp({target_d},{warp_dur}s,fog={new_fog})")
                for dl_id, tinfo in list(active_timers.items()):
                    if tinfo["include_teleport_travel"] and not (in_cutscene and tinfo["pause_in_cutscene"]):
                        tinfo["remaining_sec"] = max(0.0, tinfo["remaining_sec"] - warp_dur)

            elif action == "start_timer" and all_deadlines:
                for dl in all_deadlines:
                    dl_id = dl["deadline_id"]
                    sc = dl.get("success_condition")
                    already_won = bool(sc and _eval_op(state[sc["var"]], sc["op"], sc["value"]))
                    if dl_id not in active_timers and not already_won:
                        active_timers[dl_id] = {
                            "remaining_sec": float(dl["duration_sec"]),
                            "pause_in_cutscene": bool(dl["pause_in_cutscene"]),
                            "include_teleport_travel": bool(dl["include_teleport_travel"]),
                            "def": dl,
                        }
                        trace.append(f"start_timer({dl_id})")

            elif action == "advance_timer" and active_timers:
                dl_id = rng.choice(list(active_timers.keys()))
                tinfo = active_timers[dl_id]
                dt = round(rng.uniform(10.0, 220.0), 1)
                if in_cutscene and tinfo["pause_in_cutscene"]:
                    trace.append(f"timer_paused_cs({dl_id})")
                else:
                    tinfo["remaining_sec"] -= dt
                    trace.append(f"adv({dl_id},{dt}s->rem={round(tinfo['remaining_sec'],1)})")
                    if tinfo["remaining_sec"] <= 0.0:
                        dl_def = tinfo["def"]
                        sc = dl_def.get("success_condition")
                        if not (sc and _eval_op(state[sc["var"]], sc["op"], sc["value"])):
                            for eff in dl_def["fallback_action"]["effects"]:
                                _set_var(world_vars, state, eff["var"], int(eff["set_value"]))
                            stats["deadlines_expired"] += 1
                            trace.append(f"expired({dl_id},{dl_def['fallback_rule']})")
                        del active_timers[dl_id]

            elif action == "toggle_cutscene":
                in_cutscene = not in_cutscene
                trace.append(f"cutscene({in_cutscene})")

            elif action == "quicksave":
                delta = {k: v for k, v in state.items() if v != 0}
                if any(v == 0 for v in delta.values()):
                    return False, stats, [f"ZERO_IN_DELTA_SAVE seed={seed} run={run_idx} delta={delta}"]
                parent = saves[-1]["save_id"] if saves else None
                save_id = f"qs_{run_idx}_{step_idx}"
                if parent == save_id:
                    return False, stats, [f"SELF_PARENT_CYCLE seed={seed} run={run_idx} save_id={save_id}"]
                saves.append({
                    "save_id": save_id,
                    "parent_save_id": parent,
                    "district_id": current_district,
                    "delta": delta,
                    "timers": {
                        k: {
                            "remaining_sec": v["remaining_sec"],
                            "pause_in_cutscene": v["pause_in_cutscene"],
                            "include_teleport_travel": v["include_teleport_travel"],
                            "def": v["def"],
                        }
                        for k, v in active_timers.items()
                    },
                })
                if len(saves) > 5:
                    saves.pop(0)
                trace.append(f"quicksave({save_id})")

            elif action == "quickload" and saves:
                snap = rng.choice(saves)
                for k in var_keys:
                    state[k] = snap["delta"].get(k, int(world_vars[k]["default_value"]))
                current_district = snap["district_id"]
                last_fog = eval_district_fog_mood(districts[current_district], state)
                active_timers = {k: dict(v) for k, v in snap["timers"].items()}
                stats["saves_restored"] += 1
                trace.append(f"quickload({snap['save_id']})")

            elif action == "eval_cutscene" and cutscenes:
                cdoc = rng.choice(list(cutscenes.values()))
                for cue in cdoc.get("dialogue_cues", []):
                    req_ents = cue.get("required_entities", [])
                    if req_ents:
                        for eid in req_ents:
                            edoc = bundle["entities"].get(eid)
                            if edoc and edoc.get("world_var"):
                                if state[edoc["world_var"]] != 0 and cue.get("skip_if_absent"):
                                    stats["cue_skips"] += 1
                                    trace.append(f"cue_skip({cue['cue_id']})")

        for mdoc in missions:
            for out in mdoc.get("outcomes", []):
                if all(_eval_op(state[c["var"]], c["op"], c["value"]) for c in out.get("conditions", [])):
                    oid = out["outcome_id"]
                    stats["outcomes_hit"][oid] = stats["outcomes_hit"].get(oid, 0) + 1

        stats["runs_completed"] += 1

    if runs >= 200:
        for mdoc in missions:
            for out in mdoc.get("outcomes", []):
                oid = out["outcome_id"]
                if stats["outcomes_hit"].get(oid, 0) == 0:
                    return False, stats, [
                        f"UNREACHABLE_OUTCOME: mission '{mdoc['mission_id']}' outcome '{oid}' "
                        f"was never hit across {runs} runs (seed={seed})"
                    ]

    for did, ddoc in districts.items():
        default_state = {k: int(world_vars[k]["default_value"]) for k in var_keys}
        if eval_district_fog_mood(ddoc, default_state) not in VALID_FOG_MOODS:
            return False, stats, [f"INVALID_FOG_EVAL district={did} on default state"]

    if mode == "release":
        gate_errors = _evaluate_release_gates(bundle, stats, open_hooks)
        if gate_errors:
            stats["elapsed_sec"] = round(time.perf_counter() - t0, 3)
            return False, stats, gate_errors

    stats["elapsed_sec"] = round(time.perf_counter() - t0, 3)
    if max_elapsed_sec is not None and stats["elapsed_sec"] > max_elapsed_sec:
        return False, stats, [f"PERF_BUDGET_EXCEEDED: elapsed {stats['elapsed_sec']}s > max {max_elapsed_sec}s"]

    return True, stats, []


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Run deterministic Chaos Bot simulation over data/.")
    parser.add_argument("--data", default="data", help="Path to data directory (default: data).")
    parser.add_argument("--runs", type=int, default=1000)
    parser.add_argument("--seed", type=int, default=42)
    parser.add_argument("--max-steps", type=int, default=24)
    parser.add_argument("--max-elapsed-sec", type=float, default=None)
    parser.add_argument("--mode", choices=["dev", "release"], default="dev")
    args = parser.parse_args(argv)

    ok, stats, errors = run_chaos_bot(
        Path(args.data),
        runs=args.runs,
        seed=args.seed,
        max_steps=args.max_steps,
        max_elapsed_sec=args.max_elapsed_sec,
        mode=args.mode,
    )
    if not ok:
        print(f"CHAOS BOT FAILED (mode={args.mode}, seed={args.seed}, errors={len(errors)})")
        for err in errors:
            print(f"  - {err}")
        return 1

    print(f"CHAOS BOT OK {json.dumps(stats, sort_keys=True)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
