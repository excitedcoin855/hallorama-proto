"""Shared storage, containment, and staging-validation helpers for Hallorama Studio v3."""

from __future__ import annotations

import dataclasses
import json
import os
import re
import shutil
import tempfile
import threading
from pathlib import Path
from typing import Any

from fastapi import HTTPException

from tools.ai_broker.broker import VramJobBroker
from tools.validators.validate import validate_data_dir

SAFE_FILE_SLUG_RE = re.compile(r"[^a-z0-9_]+")
BARE_VOICE_FILENAME_RE = re.compile(r"^[A-Za-z0-9._-]+\.(wav|webm|ogg)$")
ABS_OS_PATH_RE = re.compile(r"^(?:[A-Za-z]:[/\\]|\\\\|/)")
VAULT_URI_RE = re.compile(r"^vault://[A-Za-z0-9._/-]+$")


@dataclasses.dataclass
class StudioContext:
    repo_root: Path
    data_dir: Path
    inbox_dir: Path
    assets_dir: Path
    logs_dir: Path
    broker: VramJobBroker
    cartridge_id: str = "demo_vertical_slice"
    cartridges_root: Path = dataclasses.field(default_factory=lambda: Path("games"))
    persist_active_cartridge: bool = True
    switch_lock: threading.RLock = dataclasses.field(default_factory=threading.RLock)

    @property
    def entities_dir(self) -> Path:
        return self.data_dir / "entities"

    @property
    def districts_dir(self) -> Path:
        return self.data_dir / "districts"

    @property
    def missions_dir(self) -> Path:
        return self.data_dir / "missions"

    @property
    def cutscenes_dir(self) -> Path:
        return self.data_dir / "cutscenes"

    @property
    def assets_manifest_path(self) -> Path:
        return self.data_dir / "assets_manifest.json"


def slugify_filename(item_id: str) -> str:
    return SAFE_FILE_SLUG_RE.sub("_", item_id.lower()).strip("_") or "doc"


def safe_resolve_under(base: Path, rel: str) -> Path:
    if not rel or "\x00" in rel:
        raise HTTPException(status_code=400, detail="Invalid path")
    candidate = (base / rel).resolve()
    base_resolved = base.resolve()
    try:
        candidate.relative_to(base_resolved)
    except ValueError as exc:
        raise HTTPException(status_code=400, detail="Path escapes allowed directory") from exc
    return candidate


def validate_safe_id(item_id: str) -> None:
    if not item_id or "/" in item_id or "\\" in item_id or ".." in item_id or "\x00" in item_id:
        raise HTTPException(status_code=400, detail=f"Invalid identifier: {item_id!r}")


def load_json_map(subdir: Path, id_field: str) -> dict[str, tuple[Path, dict[str, Any]]]:
    mapping: dict[str, tuple[Path, dict[str, Any]]] = {}
    if not subdir.exists():
        return mapping
    for json_path in sorted(subdir.glob("*.json")):
        doc = json.loads(json_path.read_text(encoding="utf-8"))
        item_id = doc.get(id_field)
        if isinstance(item_id, str):
            mapping[item_id] = (json_path, doc)
    return mapping


def _check_doc_hygiene(doc: Any) -> None:
    raw_check = json.dumps(doc).lower().replace("\\", "/")
    if "inbox/" in raw_check or "vault://inbox/" in raw_check:
        raise HTTPException(status_code=422, detail="inbox/ references are forbidden in data/")


def stage_validate_and_write(
    ctx: StudioContext,
    target_path: Path,
    updated_doc: dict[str, Any],
) -> None:
    """Validate candidate doc in a temp copy of data_dir BEFORE touching real files.

    Creates missing optional v2 parent directories lazily only when writing succeeds.
    """
    _check_doc_hygiene(updated_doc)
    resolved_data = ctx.data_dir.resolve()
    resolved_target = target_path.resolve()
    try:
        rel_to_data = resolved_target.relative_to(resolved_data)
    except ValueError as exc:
        raise HTTPException(status_code=400, detail="Target path escapes data directory") from exc

    with tempfile.TemporaryDirectory() as tmp_root:
        staged_data = Path(tmp_root) / "data"
        shutil.copytree(ctx.data_dir, staged_data)
        staged_target = staged_data / rel_to_data
        staged_target.parent.mkdir(parents=True, exist_ok=True)
        staged_target.write_text(json.dumps(updated_doc, indent=2) + "\n", encoding="utf-8")

        errors, _ = validate_data_dir(staged_data)
        if errors:
            raise HTTPException(
                status_code=422,
                detail={"message": "Schema/cross-file validation failed", "errors": errors},
            )

    resolved_target.parent.mkdir(parents=True, exist_ok=True)
    tmp_path = resolved_target.with_suffix(".json.tmp")
    tmp_path.write_text(json.dumps(updated_doc, indent=2) + "\n", encoding="utf-8")
    os.replace(tmp_path, resolved_target)


def stage_validate_and_write_many(
    ctx: StudioContext,
    writes: list[tuple[Path, dict[str, Any]]],
) -> None:
    """Atomically validate multiple JSON writes together in one staged copy of data_dir."""
    resolved_data = ctx.data_dir.resolve()
    rels: list[tuple[Path, Path, dict[str, Any]]] = []
    for target_path, doc in writes:
        _check_doc_hygiene(doc)
        resolved_target = target_path.resolve()
        try:
            rel = resolved_target.relative_to(resolved_data)
        except ValueError as exc:
            raise HTTPException(status_code=400, detail="Target path escapes data directory") from exc
        rels.append((resolved_target, rel, doc))

    with tempfile.TemporaryDirectory() as tmp_root:
        staged_data = Path(tmp_root) / "data"
        shutil.copytree(ctx.data_dir, staged_data)
        for _, rel, doc in rels:
            st = staged_data / rel
            st.parent.mkdir(parents=True, exist_ok=True)
            st.write_text(json.dumps(doc, indent=2) + "\n", encoding="utf-8")

        errors, _ = validate_data_dir(staged_data)
        if errors:
            raise HTTPException(
                status_code=422,
                detail={"message": "Composite schema/cross-file validation failed", "errors": errors},
            )

    for resolved_target, _, doc in rels:
        resolved_target.parent.mkdir(parents=True, exist_ok=True)
        tmp_path = resolved_target.with_suffix(".json.tmp")
        tmp_path.write_text(json.dumps(doc, indent=2) + "\n", encoding="utf-8")
        os.replace(tmp_path, resolved_target)


def stage_validate_and_delete(ctx: StudioContext, target_path: Path) -> None:
    """Refuse deletion with 422 if removing the document breaks any cross-file reference."""
    resolved_data = ctx.data_dir.resolve()
    resolved_target = target_path.resolve()
    rel_to_data = resolved_target.relative_to(resolved_data)

    with tempfile.TemporaryDirectory() as tmp_root:
        staged_data = Path(tmp_root) / "data"
        shutil.copytree(ctx.data_dir, staged_data)
        staged_target = staged_data / rel_to_data
        if staged_target.exists():
            staged_target.unlink()
        errors, _ = validate_data_dir(staged_data)
        if errors:
            raise HTTPException(
                status_code=422,
                detail={"message": "Cannot delete referenced document", "errors": errors},
            )

    resolved_target.unlink(missing_ok=True)


def validate_vault_uri(vault_uri: str) -> None:
    if not isinstance(vault_uri, str) or not vault_uri:
        raise HTTPException(status_code=422, detail="vault_uri is required")
    if ABS_OS_PATH_RE.match(vault_uri):
        raise HTTPException(status_code=422, detail="OS absolute paths are forbidden in vault_uri")
    lower = vault_uri.lower().replace("\\", "/")
    if "inbox/" in lower or "/inbox" in lower or lower.endswith("inbox"):
        raise HTTPException(status_code=422, detail="inbox/ references are forbidden in vault_uri")
    if ".." in lower.split("/"):
        raise HTTPException(status_code=422, detail="Path traversal '..' is forbidden in vault_uri")
    if not VAULT_URI_RE.match(vault_uri):
        raise HTTPException(status_code=422, detail="vault_uri must match ^vault://[A-Za-z0-9._/-]+$")
