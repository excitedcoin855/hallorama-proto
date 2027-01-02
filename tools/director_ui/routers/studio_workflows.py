"""Composite workflow endpoints for Hallorama Studio v3."""

from __future__ import annotations

import base64
import binascii
import hashlib
import json
import os
import re
import subprocess
from pathlib import Path
from typing import Any, Literal

from fastapi import APIRouter, HTTPException
from pydantic import BaseModel, Field

from tools.director_ui.storage import (
    BARE_VOICE_FILENAME_RE,
    StudioContext,
    load_json_map,
    safe_resolve_under,
    slugify_filename,
    stage_validate_and_write,
    stage_validate_and_write_many,
    validate_safe_id,
    validate_vault_uri,
)
from tools.validators.chaos_bot import run_chaos_bot
from tools.validators.validate import validate_data_dir

MAX_VOICE_TAKE_BYTES = 20 * 1024 * 1024  # 20 MB cap
SHA256_RE = re.compile(r"^[0-9a-f]{64}$")
ENTITY_ID_LIKE_RE = re.compile(r"\b[A-Z](?:0[1-9]|[1-9][0-9])\.[A-Za-z][A-Za-z0-9_]*(?:\.[0-9]{2})?\b")
SIGNAL_ID_LIKE_RE = re.compile(r"\bSIG_[A-Za-z0-9_]+\b")
MISSION_ID_LIKE_RE = re.compile(r"\bM[0-9]{2}_[A-Za-z0-9_]+\b")
DISTRICT_ID_LIKE_RE = re.compile(r"\b[A-Z](?:0[1-9]|[1-9][0-9])\b")
UE_CMD_DEFAULT = Path(r"C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe")


class GenerateCutsceneRequest(BaseModel):
    mission_id: str
    sub_id: str | None = None
    pin: Literal["on_start", "on_complete", "on_fail"] = "on_complete"
    cutscene_id: str | None = None
    district_id: str | None = None
    duration_sec: float = Field(default=12.0, gt=0.5, le=600.0)
    music_track: str = "assets/audio/d12_spire_resolve.ogg"


class PackagePlacementCutsceneRequest(BaseModel):
    graph_id: str
    box_id: str
    mission_id: str
    entity_id: str | None = None
    anim_seq_id: str | None = None
    tree_id: str | None = None
    cutscene_id: str | None = None
    district_id: str | None = None
    trigger_circles: list[dict[str, Any]] = Field(default_factory=list)
    time_sync_edges: list[dict[str, Any]] = Field(default_factory=list)
    x: float = 240.0
    y: float = 180.0
    owner_dev: str | None = None
    group_id: str | None = None


class StudioChaosRequest(BaseModel):
    runs: int = Field(default=200, ge=1, le=2000)
    seed: int = Field(default=42)
    mode: Literal["dev", "release"] = "dev"


class VaultRegisterRequest(BaseModel):
    asset_id: str
    kind: Literal["mesh", "texture", "audio", "anim", "vfx"]
    vault_uri: str
    local_source_path: str | None = None
    sha256: str | None = None
    bytes: int | None = Field(default=None, ge=0)
    ue_asset_path: str | None = None
    vram_budget_mb: float | None = Field(default=None, ge=0)
    license_source: str | None = None
    tags: list[str] = Field(default_factory=list)


class VoiceTakeRequest(BaseModel):
    filename: str
    data_base64: str


class SwavasistaSpawnBoxRequest(BaseModel):
    codex_id: str
    entry_id: str
    target_kind: Literal["mission", "entity", "dialogue_tree"]
    target_id: str
    district_id: str
    graph_id: str | None = None
    title: str | None = None
    x: float = 280.0
    y: float = 240.0


class BuildAndPlayRequest(BaseModel):
    dry_run: bool = True
    districts: list[str] = Field(default_factory=list)
    sync_entities: bool = True
    sync_audio: bool = True
    launch_pie: bool = False


def _collect_cartridge_gameplay_tags(data_dir: Path) -> list[str]:
    tags: set[str] = set()
    tag_list_keys = {
        "gameplay_tags",
        "granted_tags",
        "required_tags",
        "blocked_tags",
        "blocked_by_tags",
        "grants_tags",
        "removes_tags",
        "locomotion_tags",
    }
    def _walk(obj: Any) -> None:
        if isinstance(obj, dict):
            for k, v in obj.items():
                if k in tag_list_keys and isinstance(v, list):
                    for item in v:
                        if isinstance(item, str) and item.strip():
                            tags.add(item.strip())
                elif k in ("faction_tag", "trigger_tag") and isinstance(v, str) and v.strip():
                    tags.add(v.strip())
                else:
                    _walk(v)
        elif isinstance(obj, list):
            for item in obj:
                _walk(item)

    if data_dir.exists():
        for jf in sorted(data_dir.rglob("*.json")):
            try:
                _walk(json.loads(jf.read_text(encoding="utf-8")))
            except (OSError, json.JSONDecodeError):
                continue
    return sorted(tags)


def _sync_default_gameplay_tags_ini(ini_path: Path, tags: list[str]) -> dict[str, Any]:
    existing_lines: list[str] = []
    if ini_path.exists():
        existing_lines = ini_path.read_text(encoding="utf-8").splitlines()
    existing_set = set(line.strip() for line in existing_lines)
    header = "[/Script/GameplayTags.GameplayTagsSettings]"
    has_header = any(line.strip() == header for line in existing_lines)
    added: list[str] = []
    if not has_header:
        if existing_lines and existing_lines[-1].strip():
            existing_lines.append("")
        existing_lines.append(header)
    for tag in tags:
        entry = f'+GameplayTagList=(Tag="{tag}",DevComment="Synced by Hallorama Studio")'
        if not any(f'Tag="{tag}"' in line for line in existing_lines) and entry not in existing_set:
            existing_lines.append(entry)
            added.append(tag)
    if added or not ini_path.exists():
        ini_path.parent.mkdir(parents=True, exist_ok=True)
        tmp = ini_path.with_suffix(".ini.tmp")
        tmp.write_text("\n".join(existing_lines) + "\n", encoding="utf-8")
        os.replace(tmp, ini_path)
    return {"ini_path": str(ini_path), "total_tags": len(tags), "added_tags": added}


def _walk_ref_hits(
    value: Any,
    target: str,
    trail: str,
    doc_meta: dict[str, str],
    hits: list[dict[str, str]],
) -> None:
    if isinstance(value, str):
        if value == target:
            hits.append({
                "schema_type": doc_meta["schema_type"],
                "doc_id": doc_meta["doc_id"],
                "file": doc_meta["file"],
                "field_path": trail,
                "summary": f"{doc_meta['doc_id']} references '{target}' at {trail}",
            })
    elif isinstance(value, dict):
        for k, v in value.items():
            # Also match world_state delta keys (e.g. "AB": 2)
            if k == target and trail.endswith(".world_state"):
                hits.append({
                    "schema_type": doc_meta["schema_type"],
                    "doc_id": doc_meta["doc_id"],
                    "file": doc_meta["file"],
                    "field_path": f"{trail}.{k}",
                    "summary": f"{doc_meta['doc_id']} stores delta key '{target}'",
                })
            _walk_ref_hits(v, target, f"{trail}.{k}", doc_meta, hits)
    elif isinstance(value, list):
        for idx, item in enumerate(value):
            _walk_ref_hits(item, target, f"{trail}[{idx}]", doc_meta, hits)


def _extract_doc_id(doc: dict[str, Any], fallback: str) -> str:
    for field in (
        "entity_id", "district_id", "mission_id", "cutscene_id", "save_id",
        "codex_id", "tree_id", "ability_id", "behavior_id", "rule_id",
        "box_id", "anim_seq_id", "signal_bus_id", "graph_id", "gate_id",
        "registry_version",
    ):
        val = doc.get(field)
        if isinstance(val, str):
            return val
    return fallback


def _badges_from_messages(messages: list[str], severity: str) -> dict[str, list[dict[str, str]]]:
    badges: dict[str, list[dict[str, str]]] = {}
    for msg in messages:
        matched_ids: set[str] = set()
        for rx in (ENTITY_ID_LIKE_RE, SIGNAL_ID_LIKE_RE, MISSION_ID_LIKE_RE):
            matched_ids.update(rx.findall(msg))
        if not matched_ids:
            matched_ids.update(DISTRICT_ID_LIKE_RE.findall(msg))
        if not matched_ids:
            matched_ids.add("GLOBAL")
        for mid in sorted(matched_ids):
            badges.setdefault(mid, []).append({"severity": severity, "message": msg})
    return badges


def build_studio_workflows_router(ctx: StudioContext) -> APIRouter:
    router = APIRouter(prefix="/api/studio", tags=["studio_workflows"])

    @router.post("/generate-cutscene", status_code=201)
    def generate_cutscene(req: GenerateCutsceneRequest) -> dict[str, Any]:
        missions_map = load_json_map(ctx.missions_dir, "mission_id")
        if req.mission_id not in missions_map:
            raise HTTPException(status_code=404, detail=f"Unknown mission_id: {req.mission_id}")
        mission_path, mission_doc = missions_map[req.mission_id]
        updated_mission = json.loads(json.dumps(mission_doc))

        # Derive schema-valid cutscene_id (^CS_[A-Za-z0-9_]+$)
        raw_suffix = req.sub_id or req.pin
        safe_suffix = re.sub(r"[^A-Za-z0-9_]+", "_", f"{req.mission_id}_{raw_suffix}").strip("_")
        cs_id = req.cutscene_id or f"CS_{safe_suffix}"
        if not re.match(r"^CS_[A-Za-z0-9_]+$", cs_id):
            raise HTTPException(status_code=422, detail=f"cutscene_id '{cs_id}' must match ^CS_[A-Za-z0-9_]+$")

        existing_cs = load_json_map(ctx.cutscenes_dir, "cutscene_id")
        if cs_id in existing_cs:
            raise HTTPException(status_code=409, detail=f"Duplicate cutscene_id: {cs_id}")

        district_id = req.district_id or updated_mission.get("target_district", "D01")
        fade_in = round(min(1.0, req.duration_sec * 0.15), 2)
        fade_out = round(min(1.5, req.duration_sec * 0.2), 2)

        cutscene_doc: dict[str, Any] = {
            "schema_type": "cutscene",
            "schema_version": "2.0.0",
            "cutscene_id": cs_id,
            "clock": "T_cs",
            "duration_sec": req.duration_sec,
            "district_id": district_id,
            "music": {
                "track": req.music_track,
                "fade_in_sec": fade_in,
                "fade_out_sec": fade_out,
                "end_behavior": "Fade_Out",
                "auto_duck": True,
                "volume": 0.85,
                "loop": False,
            },
            "dialogue_cues": [
                {
                    "cue_id": f"{cs_id.lower()}_cue_01",
                    "speaker": "Narrator",
                    "text": f"Generated cutscene beat for {req.mission_id} ({req.pin}).",
                    "at_sec": round(min(1.0, req.duration_sec * 0.1), 2),
                    "duration_sec": round(min(3.5, req.duration_sec * 0.4), 2),
                    "skip_if_absent": True,
                }
            ],
            "camera_cues": [
                {
                    "cue_id": f"{cs_id.lower()}_cam_01",
                    "at_sec": 0.0,
                    "shot_type": "establish_generated",
                }
            ],
        }

        refs = list(updated_mission.get("placement_cutscene_refs") or [])
        if refs and req.pin not in refs[0]:
            refs[0][req.pin] = cs_id
        else:
            refs.append({req.pin: cs_id})
        updated_mission["placement_cutscene_refs"] = refs

        cs_path = ctx.cutscenes_dir / f"{slugify_filename(cs_id)}.json"
        stage_validate_and_write_many(ctx, [(cs_path, cutscene_doc), (mission_path, updated_mission)])
        return {"ok": True, "cutscene": cutscene_doc, "mission": updated_mission}

    @router.post("/package-placement-cutscene", status_code=201)
    def package_placement_cutscene(req: PackagePlacementCutsceneRequest) -> dict[str, Any]:
        validate_safe_id(req.graph_id)
        boxes = load_json_map(ctx.data_dir / "placement_boxes", "box_id")
        missions = load_json_map(ctx.missions_dir, "mission_id")
        entities = load_json_map(ctx.entities_dir, "entity_id")
        anims = load_json_map(ctx.data_dir / "animation_sequences", "anim_seq_id")
        trees = load_json_map(ctx.data_dir / "dialogue_trees", "tree_id")
        cutscenes = load_json_map(ctx.cutscenes_dir, "cutscene_id")

        if req.box_id not in boxes:
            raise HTTPException(status_code=422, detail=f"Unknown placement_box box_id: {req.box_id}")
        if req.mission_id not in missions:
            raise HTTPException(status_code=422, detail=f"Unknown mission_id: {req.mission_id}")
        if req.entity_id and req.entity_id not in entities:
            raise HTTPException(status_code=422, detail=f"Unknown entity_id: {req.entity_id}")
        if req.anim_seq_id and req.anim_seq_id not in anims:
            raise HTTPException(status_code=422, detail=f"Unknown anim_seq_id: {req.anim_seq_id}")
        if req.tree_id and req.tree_id not in trees:
            raise HTTPException(status_code=422, detail=f"Unknown tree_id: {req.tree_id}")
        if req.cutscene_id and req.cutscene_id not in cutscenes:
            raise HTTPException(status_code=422, detail=f"Unknown cutscene_id: {req.cutscene_id}")

        graphs_dir = ctx.data_dir / "studio_graphs"
        graphs_map = load_json_map(graphs_dir, "graph_id")
        if req.graph_id in graphs_map:
            graph_path, graph_doc = graphs_map[req.graph_id]
            graph = json.loads(json.dumps(graph_doc))
        else:
            graph_path = graphs_dir / f"{slugify_filename(req.graph_id)}.json"
            graph = {
                "schema_type": "studio_graph",
                "schema_version": "2.0.0",
                "graph_id": req.graph_id,
                "graph_kind": "mission_wires",
                "nodes": [],
                "edges": [],
                "trigger_circles": [],
                "time_sync_edges": [],
            }
        if req.district_id:
            graph["district_id"] = req.district_id

        group_id = req.group_id or f"grp_{slugify_filename(req.box_id)}_{slugify_filename(req.mission_id)}"
        existing_node_ids = {n["node_id"] for n in graph.get("nodes", [])}

        def _uniq(base: str) -> str:
            cand = base
            idx = 1
            while cand in existing_node_ids:
                idx += 1
                cand = f"{base}_{idx}"
            existing_node_ids.add(cand)
            return cand

        n_pkg = _uniq(f"pkg_{slugify_filename(req.box_id)}")
        n_box = _uniq(f"box_{slugify_filename(req.box_id)}")
        n_msn = _uniq(f"msn_{slugify_filename(req.mission_id)}")

        def _mk_node(nid: str, rtype: str, rid: str, dx: float, dy: float, label: str) -> dict[str, Any]:
            node: dict[str, Any] = {
                "node_id": nid,
                "ref_type": rtype,
                "ref_id": rid,
                "x": req.x + dx,
                "y": req.y + dy,
                "label": label,
                "group_id": group_id,
            }
            if req.owner_dev:
                node["owner_dev"] = req.owner_dev
            return node

        new_nodes = [
            _mk_node(n_pkg, "placement_cutscene", req.box_id, 0, -90, f"Package: {req.box_id}"),
            _mk_node(n_box, "placement_box", req.box_id, 0, 0, req.box_id),
            _mk_node(n_msn, "mission", req.mission_id, 240, 0, req.mission_id),
        ]
        new_edges = [
            {"from_node": n_box, "from_port": "placed", "to_node": n_msn, "to_port": "start", "label": "activates"}
        ]
        prev_id = n_msn
        offset_x = 480.0
        for rtype, rid in (
            ("entity", req.entity_id),
            ("animation_sequence", req.anim_seq_id),
            ("dialogue_tree", req.tree_id),
            ("cutscene", req.cutscene_id),
        ):
            if rid:
                nid = _uniq(f"{rtype[:3]}_{slugify_filename(rid)}")
                new_nodes.append(_mk_node(nid, rtype, rid, offset_x, 0, rid))
                new_edges.append({"from_node": prev_id, "from_port": "out", "to_node": nid, "to_port": "in"})
                prev_id = nid
                offset_x += 240.0

        graph.setdefault("nodes", []).extend(new_nodes)
        graph.setdefault("edges", []).extend(new_edges)
        if req.trigger_circles:
            graph.setdefault("trigger_circles", []).extend(req.trigger_circles)
        if req.time_sync_edges:
            graph.setdefault("time_sync_edges", []).extend(req.time_sync_edges)

        stage_validate_and_write(ctx, graph_path, graph)
        return {"ok": True, "graph": graph, "node_id": n_pkg, "group_id": group_id}

    @router.get("/impact/{ref_type}/{ref_id}")
    def inspect_impact(ref_type: str, ref_id: str) -> dict[str, Any]:
        allowed_types = {
            "world_var", "entity", "district", "mission", "cutscene", "signal",
            "ability", "ai_behavior", "destruction_rule", "animation_sequence",
            "placement_box", "dialogue_tree", "asset",
        }
        if ref_type not in allowed_types:
            raise HTTPException(status_code=422, detail=f"Unsupported ref_type '{ref_type}'")

        hits: list[dict[str, str]] = []
        for json_path in sorted(ctx.data_dir.rglob("*.json")):
            try:
                doc = json.loads(json_path.read_text(encoding="utf-8"))
            except (OSError, json.JSONDecodeError):
                continue
            rel_file = json_path.relative_to(ctx.data_dir).as_posix()
            doc_meta = {
                "schema_type": str(doc.get("schema_type", "unknown")),
                "doc_id": _extract_doc_id(doc, json_path.stem),
                "file": rel_file,
            }
            _walk_ref_hits(doc, ref_id, "$", doc_meta, hits)

        return {
            "ref_type": ref_type,
            "ref_id": ref_id,
            "total_refs": len(hits),
            "references": hits,
        }

    @router.post("/chaos")
    def studio_chaos(req: StudioChaosRequest) -> dict[str, Any]:
        ok, stats, errors = run_chaos_bot(
            ctx.data_dir,
            runs=req.runs,
            seed=req.seed,
            mode=req.mode,
        )
        node_badges: dict[str, list[dict[str, str]]] = {}
        for msg in stats.get("open_hooks", []):
            for k, vals in _badges_from_messages([msg], "OPEN_HOOK").items():
                node_badges.setdefault(k, []).extend(vals)
        for msg in errors:
            sev = "SOFTLOCK" if "SOFTLOCK" in msg else "ERROR"
            for k, vals in _badges_from_messages([msg], sev).items():
                node_badges.setdefault(k, []).extend(vals)

        return {
            "ok": ok,
            "mode": req.mode,
            "stats": stats,
            "errors": errors,
            "open_hooks": stats.get("open_hooks", []),
            "node_badges": node_badges,
        }

    @router.post("/vault-register", status_code=201)
    def vault_register(req: VaultRegisterRequest) -> dict[str, Any]:
        validate_vault_uri(req.vault_uri)
        validate_safe_id(req.asset_id)

        sha256_val = req.sha256.lower().strip() if req.sha256 else None
        byte_count = req.bytes

        if req.local_source_path:
            src = Path(req.local_source_path)
            if not src.exists() or not src.is_file():
                raise HTTPException(status_code=422, detail=f"local_source_path does not exist: {req.local_source_path}")
            raw_bytes = src.read_bytes()
            sha256_val = hashlib.sha256(raw_bytes).hexdigest()
            byte_count = len(raw_bytes)
        else:
            if not sha256_val or not SHA256_RE.match(sha256_val):
                raise HTTPException(status_code=422, detail="Provide either local_source_path or valid 64-hex sha256")
            if byte_count is None:
                raise HTTPException(status_code=422, detail="Provide either local_source_path or bytes")

        if ctx.assets_manifest_path.exists():
            manifest = json.loads(ctx.assets_manifest_path.read_text(encoding="utf-8"))
        else:
            manifest = {
                "schema_type": "assets_manifest",
                "schema_version": "2.0.0",
                "registry_version": "1.0.0",
                "assets": [],
            }

        entry: dict[str, Any] = {
            "asset_id": req.asset_id,
            "kind": req.kind,
            "storage_mode": "external_vault_pointer",
            "vault_uri": req.vault_uri,
            "sha256": sha256_val,
            "bytes": byte_count,
        }
        if req.ue_asset_path:
            entry["ue_asset_path"] = req.ue_asset_path
        if req.vram_budget_mb is not None:
            entry["vram_budget_mb"] = req.vram_budget_mb
        if req.license_source:
            entry["license_source"] = req.license_source
        if req.tags:
            entry["tags"] = req.tags

        # Never persist local_source_path into JSON.
        assets_list = list(manifest.get("assets", []))
        if any(a.get("asset_id") == req.asset_id for a in assets_list):
            raise HTTPException(status_code=409, detail=f"Duplicate asset_id: {req.asset_id}")
        assets_list.append(entry)
        manifest["assets"] = assets_list

        stage_validate_and_write(ctx, ctx.assets_manifest_path, manifest)
        return {"ok": True, "asset": entry, "manifest_count": len(assets_list)}

    @router.post("/voice-take", status_code=201)
    def save_voice_take(req: VoiceTakeRequest) -> dict[str, Any]:
        if not BARE_VOICE_FILENAME_RE.match(req.filename):
            raise HTTPException(
                status_code=422,
                detail="filename must match ^[A-Za-z0-9._-]+\\.(wav|webm|ogg)$ (bare filename only)",
            )
        target = safe_resolve_under(ctx.inbox_dir, req.filename)
        try:
            raw = base64.b64decode(req.data_base64, validate=True)
        except (binascii.Error, ValueError) as exc:
            raise HTTPException(status_code=422, detail=f"Invalid base64 payload: {exc}") from exc

        if len(raw) == 0:
            raise HTTPException(status_code=422, detail="Empty audio payload")
        if len(raw) > MAX_VOICE_TAKE_BYTES:
            raise HTTPException(status_code=413, detail=f"Voice take exceeds 20 MB limit ({len(raw)} bytes)")

        ctx.inbox_dir.mkdir(parents=True, exist_ok=True)
        target.write_bytes(raw)
        return {"ok": True, "output": f"inbox/{req.filename}", "bytes": len(raw)}

    @router.post("/swavasista/spawn-box", status_code=201)
    def swavasista_spawn_box(req: SwavasistaSpawnBoxRequest) -> dict[str, Any]:
        codex_map = load_json_map(ctx.data_dir / "story_codex", "codex_id")
        if req.codex_id not in codex_map:
            raise HTTPException(status_code=404, detail=f"Unknown codex_id: {req.codex_id}")
        codex_path, codex_doc = codex_map[req.codex_id]
        entry = next((e for e in codex_doc.get("entries", []) if e.get("entry_id") == req.entry_id), None)
        if not entry:
            raise HTTPException(status_code=404, detail=f"Unknown entry_id '{req.entry_id}' in '{req.codex_id}'")

        districts_map = load_json_map(ctx.districts_dir, "district_id")
        if req.district_id not in districts_map:
            raise HTTPException(status_code=404, detail=f"Unknown district_id: {req.district_id}")

        validate_safe_id(req.target_id)
        updated_codex = json.loads(json.dumps(codex_doc))
        label = req.title or entry.get("heading") or req.target_id
        writes: list[tuple[Path, dict[str, Any]]] = []

        if req.target_kind == "mission":
            if not re.match(r"^M[0-9]{2}_[A-Za-z0-9_]+$", req.target_id):
                raise HTTPException(status_code=422, detail="Mission target_id must match ^M[0-9]{2}_[A-Za-z0-9_]+$")
            doc: dict[str, Any] = {
                "schema_type": "mission",
                "schema_version": "2.0.0",
                "mission_id": req.target_id,
                "title": label,
                "mission_type": "story",
                "source_district": req.district_id,
                "target_district": req.district_id,
                "steps": [
                    {
                        "step_id": "step_01",
                        "district_id": req.district_id,
                        "summary": f"Follow Swavasista beat '{req.entry_id}'",
                    }
                ],
                "deadlines": [],
                "outcomes": [
                    {"outcome_id": f"{slugify_filename(req.target_id)}_done", "conditions": [], "effects": []}
                ],
                "notes": f"Spawned from The Swavasista ({req.codex_id}.{req.entry_id})",
            }
            doc_path = ctx.missions_dir / f"{slugify_filename(req.target_id)}.json"
            ref_type = "mission"
        elif req.target_kind == "entity":
            if not re.match(r"^[A-Z](?:0[1-9]|[1-9][0-9])\.[A-Za-z][A-Za-z0-9_]*(\.[0-9]{2})?$", req.target_id):
                raise HTTPException(status_code=422, detail="Entity target_id must match <District>.<Name>[.NN]")
            safe_slug = slugify_filename(req.target_id)
            doc = {
                "schema_type": "entity",
                "schema_version": "2.0.0",
                "entity_id": req.target_id,
                "display_name": label,
                "district_id": req.district_id,
                "category": "interactable",
                "entity_kind": "prop",
                "master_material": "/Game/Materials/M_Hallorama_Shared",
                "states": {
                    "Intact_0": {"state_value": 0, "label": "Intact", "mesh": f"assets/meshes/{safe_slug}_intact_0.glb"},
                    "Taken_1": {"state_value": 1, "label": "Taken", "mesh": f"assets/meshes/{safe_slug}_taken_1.glb"},
                    "Broken_2": {"state_value": 2, "label": "Broken", "mesh": f"assets/meshes/{safe_slug}_broken_2.glb"},
                },
                "interaction": {
                    "action_type": "signal",
                    "label": f"Inspect {label}",
                    "emit_signal_id": f"SIG_{req.district_id}_{re.sub(r'[^A-Za-z0-9_]', '', req.target_id.split('.')[-1])}",
                },
                "gameplay_tags": list(entry.get("gameplay_tags") or []),
                "notes": f"Spawned from The Swavasista ({req.codex_id}.{req.entry_id})",
            }
            doc_path = ctx.entities_dir / f"{safe_slug}.json"
            ref_type = "entity"
            rel_ents = list(updated_codex.get("related_entities") or [])
            if req.target_id not in rel_ents:
                rel_ents.append(req.target_id)
            updated_codex["related_entities"] = rel_ents
        else:
            doc = {
                "schema_type": "dialogue_tree",
                "schema_version": "2.0.0",
                "tree_id": req.target_id,
                "start_node_id": "n1",
                "nodes": [
                    {
                        "node_id": "n1",
                        "speaker": "Swavasista",
                        "text": entry.get("text", label),
                        "choices": [{"choice_id": "c1", "label": "Continue", "next_node_id": None}],
                    }
                ],
                "notes": f"Spawned from The Swavasista ({req.codex_id}.{req.entry_id})",
            }
            doc_path = ctx.data_dir / "dialogue_trees" / f"{slugify_filename(req.target_id)}.json"
            ref_type = "dialogue_tree"

        if doc_path.exists():
            raise HTTPException(status_code=409, detail=f"Target already exists: {doc_path.name}")

        rel_dists = list(updated_codex.get("related_districts") or [])
        if req.district_id not in rel_dists:
            rel_dists.append(req.district_id)
        updated_codex["related_districts"] = rel_dists
        writes.append((doc_path, doc))
        writes.append((codex_path, updated_codex))

        # Attach node onto active cartridge's studio graph
        graphs_map = load_json_map(ctx.data_dir / "studio_graphs", "graph_id")
        chosen_graph_id = req.graph_id if (req.graph_id and req.graph_id in graphs_map) else (next(iter(graphs_map.keys()), None))
        graph_node_id = None
        if chosen_graph_id:
            g_path, g_doc = graphs_map[chosen_graph_id]
            updated_graph = json.loads(json.dumps(g_doc))
            graph_node_id = f"node_{slugify_filename(req.target_id)}"
            updated_graph.setdefault("nodes", []).append({
                "node_id": graph_node_id,
                "ref_type": ref_type,
                "ref_id": req.target_id,
                "label": label,
                "x": req.x,
                "y": req.y,
            })
            codex_node = next((n for n in updated_graph["nodes"] if n.get("ref_id") == req.codex_id), None)
            if codex_node:
                updated_graph.setdefault("edges", []).append({
                    "from_node": codex_node["node_id"],
                    "from_port": "spawn",
                    "to_node": graph_node_id,
                    "to_port": ref_type,
                })
            writes.append((g_path, updated_graph))

        stage_validate_and_write_many(ctx, writes)
        return {
            "ok": True,
            "target_kind": req.target_kind,
            "target_id": req.target_id,
            "graph_id": chosen_graph_id,
            "graph_node_id": graph_node_id,
            "document": doc,
        }

    @router.post("/build-and-play")
    def build_and_play(req: BuildAndPlayRequest | None = None) -> dict[str, Any]:
        opts = req or BuildAndPlayRequest()
        errors, counts = validate_data_dir(ctx.data_dir)
        if errors:
            raise HTTPException(
                status_code=422,
                detail={"message": "Build aborted: validation failed", "errors": errors},
            )

        districts_map = load_json_map(ctx.districts_dir, "district_id")
        target_districts = [d.upper() for d in opts.districts] if opts.districts else sorted(districts_map.keys())
        gameplay_tags = _collect_cartridge_gameplay_tags(ctx.data_dir)
        ini_path = ctx.repo_root / "game" / "Config" / "DefaultGameplayTags.ini"
        ue_exe = Path(os.environ.get("UE_CMD_EXE", str(UE_CMD_DEFAULT)))
        uproject = ctx.repo_root / "game" / "HalloramaProto.uproject"
        data_arg = str(ctx.data_dir).replace("\\", "/")
        sync_ent_script = str(ctx.repo_root / "tools" / "ue_scripts" / "sync_entities.py").replace("\\", "/")
        sync_aud_script = str(ctx.repo_root / "tools" / "ue_scripts" / "sync_audio.py").replace("\\", "/")
        map_script = str(ctx.repo_root / "tools" / "ue_scripts" / "build_district_maps.py").replace("\\", "/")

        planned_stages: list[dict[str, Any]] = [
            {"stage": "validate", "status": "ok", "counts": counts},
            {"stage": "sync_gameplay_tags", "ini_path": str(ini_path), "tags_count": len(gameplay_tags)},
        ]
        if opts.sync_entities:
            planned_stages.append({
                "stage": "sync_entities",
                "command": f"{sync_ent_script} --data-dir {data_arg}",
            })
        if opts.sync_audio:
            planned_stages.append({
                "stage": "sync_audio",
                "command": sync_aud_script,
            })
        dist_flags = f"--districts {' '.join(target_districts)}" if target_districts else "--all"
        planned_stages.append({
            "stage": "build_district_maps",
            "command": f"{map_script} --data-dir {data_arg} {dist_flags}",
        })

        if opts.dry_run or not ue_exe.exists() or not uproject.exists():
            return {
                "ok": True,
                "mode": "dry_run",
                "cartridge_id": ctx.cartridge_id,
                "data_dir": str(ctx.data_dir),
                "districts": target_districts,
                "gameplay_tags": gameplay_tags,
                "stages": planned_stages,
                "ue_available": ue_exe.exists() and uproject.exists(),
            }

        # Refuse live UE headless rebuild while UnrealEditor.exe is running (prevents file lock crashes).
        if ctx.broker.is_unreal_running():
            raise HTTPException(
                status_code=409,
                detail="UnrealEditor.exe is currently running. Close the Editor before running live Build & Play so maps and packages are not locked.",
            )

        tag_sync = _sync_default_gameplay_tags_ini(ini_path, gameplay_tags)
        results: list[dict[str, Any]] = [
            {"stage": "validate", "status": "ok", "counts": counts},
            {"stage": "sync_gameplay_tags", "status": "ok", **tag_sync},
        ]

        def _run_ue_py(stage_name: str, script_arg: str) -> None:
            proc = subprocess.run(
                [
                    str(ue_exe),
                    str(uproject),
                    f"-ExecutePythonScript={script_arg}",
                    "-DisablePlugins=ModelContextProtocol",
                    "-NullRHI",
                    "-unattended",
                    "-nop4",
                    "-nosplash",
                    "-stdout",
                ],
                check=False,
                capture_output=True,
                text=True,
                shell=False,
            )
            results.append({
                "stage": stage_name,
                "status": "ok" if proc.returncode == 0 else "failed",
                "returncode": proc.returncode,
            })
            if proc.returncode != 0:
                raise HTTPException(
                    status_code=500,
                    detail={"message": f"Stage '{stage_name}' failed", "returncode": proc.returncode, "stderr": proc.stderr[-1000:]},
                )

        if opts.sync_entities:
            _run_ue_py("sync_entities", f"{sync_ent_script} --data-dir {data_arg}")
        if opts.sync_audio:
            _run_ue_py("sync_audio", sync_aud_script)
        _run_ue_py("build_district_maps", f"{map_script} --data-dir {data_arg} {dist_flags}")

        return {
            "ok": True,
            "mode": "live",
            "cartridge_id": ctx.cartridge_id,
            "data_dir": str(ctx.data_dir),
            "districts": target_districts,
            "stages": results,
            "launch_pie_hint": f'"{ue_exe}" "{uproject}"' if opts.launch_pie else None,
        }

    return router
