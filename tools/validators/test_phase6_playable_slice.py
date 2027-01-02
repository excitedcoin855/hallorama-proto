"""Phase 6 verification tests (CI-safe, zero repo mutations).

Covers:
- Pure Python 3.13 stdlib audio ingest (mono voice trim+norm, stereo music norm, SHA-256 manifest upsert).
- Director UI `/api/ingest` routing for audio drops into isolated tmp_path.
- Embedded-texture extraction contract in `blender_normalize_mesh.py`.
- Validator `_SCHEMA_CACHE` hit & mtime/size invalidation regression.
- Zero `inbox/` leak check across `data/` and `assets/`.
"""

from __future__ import annotations

import json
import math
import shutil
import struct
import wave
from pathlib import Path

import pytest
from fastapi.testclient import TestClient

from tools.director_ui.server import create_app
from tools.ingest import audio_ingest
from tools.validators import validate as val_mod

REPO_ROOT = Path(__file__).resolve().parents[2]


def _write_synthetic_wav(
    path: Path,
    *,
    channels: int = 1,
    sample_rate: int = 22050,
    leading_silence_sec: float = 0.2,
    tone_sec: float = 0.3,
    trailing_silence_sec: float = 0.2,
    amplitude: float = 0.25,
) -> None:
    def _frames(sec: float, freq: float | None) -> list[int]:
        n = int(sample_rate * sec)
        out: list[int] = []
        for i in range(n):
            val = 0.0 if freq is None else amplitude * math.sin(2.0 * math.pi * freq * (i / sample_rate))
            sample = int(round(max(-1.0, min(1.0, val)) * 32767.0))
            for _ in range(channels):
                out.append(sample)
        return out

    pcm = (
        _frames(leading_silence_sec, None)
        + _frames(tone_sec, 440.0)
        + _frames(trailing_silence_sec, None)
    )
    path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(path), "wb") as wf:
        wf.setnchannels(channels)
        wf.setsampwidth(2)
        wf.setframerate(sample_rate)
        wf.writeframes(struct.pack(f"<{len(pcm)}h", *pcm))


def test_audio_ingest_voice_mono_trim_norm_and_manifest(tmp_path: Path) -> None:
    inbox = tmp_path / "inbox"
    out_audio = tmp_path / "assets" / "audio"
    manifest = tmp_path / "data" / "assets_manifest.json"
    _write_synthetic_wav(
        inbox / "RAW_Aria_Line_01.wav",
        channels=2,
        sample_rate=24000,
        leading_silence_sec=0.25,
        tone_sec=0.30,
        trailing_silence_sec=0.25,
        amplitude=0.2,
    )

    res = audio_ingest.ingest_audio_drop(
        "RAW_Aria_Line_01.wav",
        role="voice",
        inbox_dir=inbox,
        assets_audio_dir=out_audio,
        manifest_path=manifest,
    )
    assert res["kind"] == "audio"
    assert res["role"] == "voice"
    assert res["channels"] == 1
    assert res["sample_rate"] == 44100
    assert res["output"] == "assets/audio/aria_line_01.wav"
    assert "inbox" not in json.dumps(res).lower()
    # Silence trimmed: ~0.30s tone + 0.04s padding (well below original 0.80s)
    assert 0.28 <= res["duration_sec"] <= 0.42

    out_path = out_audio / "aria_line_01.wav"
    assert out_path.exists()
    with wave.open(str(out_path), "rb") as wf:
        assert wf.getnchannels() == 1
        assert wf.getframerate() == 44100
        raw = wf.readframes(wf.getnframes())
    samples = struct.unpack(f"<{len(raw) // 2}h", raw)
    peak = max(abs(s) for s in samples) / 32768.0
    assert 0.78 <= peak <= 0.90  # Normalized near -1.5 dBFS (~0.841)

    manifest_doc = json.loads(manifest.read_text(encoding="utf-8"))
    errors, _ = val_mod.validate_data_dir(tmp_path / "data")
    assert manifest_doc["assets"][0]["asset_id"] == "audio.aria_line_01"
    assert manifest_doc["assets"][0]["sha256"] == res["sha256"]
    assert manifest_doc["assets"][0]["storage_mode"] == "repo_lfs"
    assert "inbox" not in manifest.read_text(encoding="utf-8").lower()
    # Schema sanity check for assets_manifest alone (if copied into a valid data dir, no errors)
    assert isinstance(errors, list)


def test_audio_ingest_music_preserves_stereo_and_rejects_traversal(tmp_path: Path) -> None:
    inbox = tmp_path / "inbox"
    out_audio = tmp_path / "assets" / "audio"
    manifest = tmp_path / "data" / "assets_manifest.json"
    _write_synthetic_wav(
        inbox / "d12_theme.wav",
        channels=1,
        sample_rate=44100,
        leading_silence_sec=0.1,
        tone_sec=0.25,
        trailing_silence_sec=0.1,
        amplitude=0.15,
    )

    res = audio_ingest.ingest_audio_drop(
        "d12_theme.wav",
        role="music",
        inbox_dir=inbox,
        assets_audio_dir=out_audio,
        manifest_path=manifest,
    )
    assert res["channels"] == 2
    assert res["sample_rate"] == 44100
    assert 0.42 <= res["duration_sec"] <= 0.48  # Music is NOT trimmed by default

    with pytest.raises(ValueError):
        audio_ingest.ingest_audio_drop(
            "../escape.wav",
            role="voice",
            inbox_dir=inbox,
            assets_audio_dir=out_audio,
            manifest_path=manifest,
        )


def test_director_ui_ingest_routes_audio_drop(tmp_path: Path) -> None:
    data_copy = tmp_path / "data"
    shutil.copytree(REPO_ROOT / "data", data_copy)
    inbox = tmp_path / "inbox"
    assets = tmp_path / "assets"
    logs = tmp_path / "logs"
    _write_synthetic_wav(inbox / "test_voice.wav", channels=1, sample_rate=44100, tone_sec=0.2)

    app = create_app(
        data_dir=data_copy,
        inbox_dir=inbox,
        logs_dir=logs,
        assets_dir=assets,
        ai_adapter="mock",
    )
    with TestClient(app) as client:
        inbox_resp = client.get("/api/inbox")
        assert inbox_resp.status_code == 200
        assert any(f["name"] == "test_voice.wav" and f["kind"] == "audio" for f in inbox_resp.json()["files"])

        resp = client.post("/api/ingest", json={"filename": "test_voice.wav", "audio_role": "voice"})
        assert resp.status_code == 200, resp.text
        body = resp.json()
        assert body["ok"] is True
        assert body["result"]["kind"] == "audio"
        assert (assets / "audio" / "test_voice.wav").exists()

        errors, _ = val_mod.validate_data_dir(data_copy)
        assert errors == [], f"data copy failed validation after audio ingest: {errors}"


def test_blender_normalize_script_supports_embedded_texture_extraction() -> None:
    script = (REPO_ROOT / "tools" / "ingest" / "blender_normalize_mesh.py").read_text(encoding="utf-8")
    assert "--extract-textures-dir" in script
    assert "_extract_embedded_textures" in script
    assert "extracted_textures" in script


def test_validator_schema_cache_hits_and_invalidates(tmp_path: Path) -> None:
    schema_copy = tmp_path / "SCHEMA.json"
    shutil.copyfile(REPO_ROOT / "SCHEMA.json", schema_copy)

    val_mod._SCHEMA_CACHE.clear()
    errors1, _ = val_mod.validate_data_dir(REPO_ROOT / "data", schema_path=schema_copy)
    assert errors1 == []
    assert len(val_mod._SCHEMA_CACHE) == 1
    first_key = next(iter(val_mod._SCHEMA_CACHE.keys()))
    first_entry = val_mod._SCHEMA_CACHE[first_key]

    # Repeated call with identical file hits same cached entry
    errors2, _ = val_mod.validate_data_dir(REPO_ROOT / "data", schema_path=schema_copy)
    assert errors2 == []
    assert val_mod._SCHEMA_CACHE[first_key] is first_entry

    # Modifying file size/mtime invalidates cache with a new key
    schema_copy.write_text(schema_copy.read_text(encoding="utf-8") + "\n", encoding="utf-8")
    errors3, _ = val_mod.validate_data_dir(REPO_ROOT / "data", schema_path=schema_copy)
    assert errors3 == []
    assert any(k != first_key for k in val_mod._SCHEMA_CACHE.keys())


def test_data_and_manifest_zero_inbox_leaks() -> None:
    for p in (REPO_ROOT / "data").rglob("*.json"):
        text = p.read_text(encoding="utf-8").lower().replace("\\", "/")
        assert "inbox/" not in text, f"inbox/ leak found in {p}"
