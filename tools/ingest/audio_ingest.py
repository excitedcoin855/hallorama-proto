"""Pure Python 3.13 stdlib audio ingest pipeline: inbox/ -> assets/audio/ + assets_manifest.json.

- Supports PCM `.wav` (16-bit, 24-bit, 32-bit int) with zero external deps (no removed `audioop`).
- Voice / SFX: downmix to mono, resample to 44.1 kHz, trim leading/trailing silence, normalize peak.
- Music / BGM: preserve stereo (or duplicate mono -> stereo), resample to 44.1 kHz, normalize peak.
- Compressed inputs (`.mp3`, `.ogg`, `.webm`, `.flac`) use optional `ffmpeg` (`FFMPEG_EXE` or PATH)
  via `shell=False` subprocess; raises actionable error if absent (keeps ubuntu-latest CI green).
"""

from __future__ import annotations

import hashlib
import json
import math
import os
import re
import shutil
import struct
import subprocess
import tempfile
import wave
from pathlib import Path
from typing import Any

from tools.ingest.config import (
    ASSETS_AUDIO_DIR,
    AUDIO_EXTS,
    BGM_SAMPLE_RATE,
    DATA_ASSETS_MANIFEST_PATH,
    DEFAULT_MUSIC_TARGET_PEAK_DB,
    DEFAULT_SILENCE_THRESHOLD_DB,
    DEFAULT_VOICE_TARGET_PEAK_DB,
    INBOX_DIR,
    VOICE_SAMPLE_RATE,
)

SAFE_SLUG_RE = re.compile(r"[^a-z0-9_]+")


def _db_to_linear(db: float) -> float:
    return 10.0 ** (db / 20.0)


def _assert_inside(path: Path, root: Path) -> Path:
    resolved = path.resolve()
    root_resolved = root.resolve()
    try:
        resolved.relative_to(root_resolved)
    except ValueError as exc:
        raise ValueError(f"Path '{path}' escapes allowed root '{root}'") from exc
    return resolved


def _read_wav_float(src_path: Path) -> tuple[list[list[float]], int]:
    """Read PCM .wav into per-channel float samples in [-1.0, 1.0]."""
    with wave.open(str(src_path), "rb") as wf:
        n_channels = wf.getnchannels()
        sampwidth = wf.getsampwidth()
        framerate = wf.getframerate()
        n_frames = wf.getnframes()
        raw = wf.readframes(n_frames)

    if n_channels <= 0 or framerate <= 0:
        raise ValueError(f"Invalid WAV header in {src_path.name}")
    if sampwidth not in (1, 2, 3, 4):
        raise ValueError(f"Unsupported WAV sample width: {sampwidth} bytes")

    channels: list[list[float]] = [[] for _ in range(n_channels)]
    if sampwidth == 1:
        for i in range(0, len(raw), n_channels):
            for ch in range(n_channels):
                channels[ch].append((raw[i + ch] - 128) / 128.0)
    elif sampwidth == 2:
        total = len(raw) // 2
        vals = struct.unpack(f"<{total}h", raw)
        for i in range(0, total, n_channels):
            for ch in range(n_channels):
                channels[ch].append(vals[i + ch] / 32768.0)
    elif sampwidth == 3:
        frame_bytes = 3 * n_channels
        for i in range(0, len(raw) - (len(raw) % frame_bytes), frame_bytes):
            for ch in range(n_channels):
                off = i + ch * 3
                b0, b1, b2 = raw[off], raw[off + 1], raw[off + 2]
                v = b0 | (b1 << 8) | (b2 << 16)
                if v & 0x800000:
                    v -= 0x1000000
                channels[ch].append(v / 8388608.0)
    else:
        total = len(raw) // 4
        vals = struct.unpack(f"<{total}i", raw)
        for i in range(0, total, n_channels):
            for ch in range(n_channels):
                channels[ch].append(vals[i + ch] / 2147483648.0)

    return channels, framerate


def _write_wav_16bit(dst_path: Path, channels: list[list[float]], sample_rate: int) -> None:
    n_channels = len(channels)
    n_frames = min(len(c) for c in channels) if channels else 0
    interleaved: list[int] = []
    for i in range(n_frames):
        for ch in range(n_channels):
            s = max(-1.0, min(1.0, channels[ch][i]))
            interleaved.append(int(round(s * 32767.0)))
    raw = struct.pack(f"<{len(interleaved)}h", *interleaved) if interleaved else b""
    dst_path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(dst_path), "wb") as wf:
        wf.setnchannels(n_channels)
        wf.setsampwidth(2)
        wf.setframerate(sample_rate)
        wf.writeframes(raw)


def _resample_linear(samples: list[float], src_rate: int, dst_rate: int) -> list[float]:
    if src_rate == dst_rate or not samples:
        return list(samples)
    ratio = src_rate / float(dst_rate)
    out_len = max(1, int(round(len(samples) * (dst_rate / float(src_rate)))))
    last_idx = len(samples) - 1
    out: list[float] = []
    for i in range(out_len):
        pos = i * ratio
        idx = int(pos)
        if idx >= last_idx:
            out.append(samples[last_idx])
        else:
            frac = pos - idx
            out.append(samples[idx] * (1.0 - frac) + samples[idx + 1] * frac)
    return out


def _trim_silence(
    channels: list[list[float]],
    sample_rate: int,
    threshold_db: float = DEFAULT_SILENCE_THRESHOLD_DB,
    pad_ms: float = 20.0,
) -> list[list[float]]:
    if not channels or not channels[0]:
        return channels
    thresh = _db_to_linear(threshold_db)
    n_frames = len(channels[0])
    start = 0
    while start < n_frames and max(abs(ch[start]) for ch in channels) < thresh:
        start += 1
    if start >= n_frames:
        # All silence: keep tiny 10ms silent tail so file stays valid
        keep = max(1, min(n_frames, int(sample_rate * 0.01)))
        return [ch[:keep] for ch in channels]
    end = n_frames - 1
    while end > start and max(abs(ch[end]) for ch in channels) < thresh:
        end -= 1
    pad = int(sample_rate * (pad_ms / 1000.0))
    s_idx = max(0, start - pad)
    e_idx = min(n_frames, end + 1 + pad)
    return [ch[s_idx:e_idx] for ch in channels]


def _normalize_peak(channels: list[list[float]], target_peak_db: float) -> list[list[float]]:
    peak = 0.0
    for ch in channels:
        if ch:
            ch_peak = max(abs(s) for s in ch)
            if ch_peak > peak:
                peak = ch_peak
    if peak < 1e-6:
        return channels
    gain = _db_to_linear(target_peak_db) / peak
    return [[max(-1.0, min(1.0, s * gain)) for s in ch] for ch in channels]


def _convert_to_wav_with_ffmpeg(src_path: Path, dst_wav: Path, channels: int, sample_rate: int) -> None:
    ffmpeg_exe = os.environ.get("FFMPEG_EXE") or shutil.which("ffmpeg")
    if not ffmpeg_exe:
        raise RuntimeError(
            f"ffmpeg is required to ingest '{src_path.name}' ({src_path.suffix}). "
            "Install ffmpeg on PATH (or set FFMPEG_EXE) or drop a PCM .wav file into inbox/."
        )
    subprocess.run(
        [
            ffmpeg_exe,
            "-y",
            "-i",
            str(src_path),
            "-ac",
            str(channels),
            "-ar",
            str(sample_rate),
            "-c:a",
            "pcm_s16le",
            str(dst_wav),
        ],
        check=True,
        capture_output=True,
        text=True,
        shell=False,
    )


def upsert_assets_manifest(
    manifest_path: Path,
    entry: dict[str, Any],
) -> None:
    if manifest_path.exists():
        manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    else:
        manifest = {
            "schema_type": "assets_manifest",
            "schema_version": "2.0.0",
            "registry_version": "1.0.0",
            "assets": [],
        }
    assets = [a for a in manifest.get("assets", []) if a.get("asset_id") != entry["asset_id"]]
    assets.append(entry)
    assets.sort(key=lambda a: str(a.get("asset_id", "")))
    manifest["assets"] = assets

    manifest_path.parent.mkdir(parents=True, exist_ok=True)
    tmp = manifest_path.with_suffix(".json.tmp")
    tmp.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    os.replace(tmp, manifest_path)


def ingest_audio_drop(
    filename: str,
    role: str = "voice",
    *,
    inbox_dir: Path | None = None,
    assets_audio_dir: Path | None = None,
    manifest_path: Path | None = None,
    trim_silence: bool | None = None,
    register_manifest: bool = True,
) -> dict[str, Any]:
    """Normalize a raw audio file from inbox/ into assets/audio/*.wav and register SHA-256."""
    if role not in ("voice", "sfx", "music"):
        raise ValueError(f"Unsupported audio role '{role}' (expected 'voice', 'sfx', or 'music')")
    if Path(filename).name != filename:
        raise ValueError("Invalid filename (must be a bare filename inside inbox/)")

    in_root = inbox_dir or INBOX_DIR
    out_root = assets_audio_dir or ASSETS_AUDIO_DIR
    m_path = manifest_path or DATA_ASSETS_MANIFEST_PATH

    src = _assert_inside(in_root / filename, in_root)
    if not src.exists():
        raise FileNotFoundError(f"Audio file not found in inbox/: {filename}")
    ext = src.suffix.lower()
    if ext not in AUDIO_EXTS:
        raise ValueError(f"Unsupported audio format: {ext}")

    stem = SAFE_SLUG_RE.sub("_", src.stem.lower()).strip("_")
    if stem.startswith("raw_"):
        stem = stem[4:]
    if not stem:
        stem = "audio_clip"

    target_ch = 2 if role == "music" else 1
    target_rate = BGM_SAMPLE_RATE if role == "music" else VOICE_SAMPLE_RATE
    target_peak = DEFAULT_MUSIC_TARGET_PEAK_DB if role == "music" else DEFAULT_VOICE_TARGET_PEAK_DB
    do_trim = (role in ("voice", "sfx")) if trim_silence is None else bool(trim_silence)

    dst = _assert_inside(out_root / f"{stem}.wav", out_root)

    if ext == ".wav":
        channels, src_rate = _read_wav_float(src)
    else:
        with tempfile.TemporaryDirectory() as tmp:
            tmp_wav = Path(tmp) / "converted.wav"
            _convert_to_wav_with_ffmpeg(src, tmp_wav, target_ch, target_rate)
            channels, src_rate = _read_wav_float(tmp_wav)

    # Channel formatting: mono for voice/sfx, stereo for music
    if target_ch == 1 and len(channels) > 1:
        n_frames = min(len(c) for c in channels)
        mono = [sum(ch[i] for ch in channels) / float(len(channels)) for i in range(n_frames)]
        channels = [mono]
    elif target_ch == 2 and len(channels) == 1:
        channels = [list(channels[0]), list(channels[0])]
    elif target_ch == 2 and len(channels) > 2:
        channels = channels[:2]

    channels = [_resample_linear(ch, src_rate, target_rate) for ch in channels]
    if do_trim:
        channels = _trim_silence(channels, target_rate, DEFAULT_SILENCE_THRESHOLD_DB, pad_ms=20.0)
    channels = _normalize_peak(channels, target_peak)

    _write_wav_16bit(dst, channels, target_rate)

    raw_out = dst.read_bytes()
    sha256_hex = hashlib.sha256(raw_out).hexdigest()
    n_frames_out = len(channels[0]) if channels else 0
    duration_sec = round(n_frames_out / float(target_rate), 4)
    repo_rel = f"assets/audio/{dst.name}"

    manifest_entry: dict[str, Any] = {
        "asset_id": f"audio.{dst.stem}",
        "kind": "audio",
        "storage_mode": "repo_lfs",
        "repo_path": repo_rel,
        "sha256": sha256_hex,
        "bytes": len(raw_out),
        "ue_asset_path": f"/Game/Audio/{dst.stem}",
        "tags": [role, "audio_ingest"],
    }
    if register_manifest:
        upsert_assets_manifest(m_path, manifest_entry)

    return {
        "kind": "audio",
        "role": role,
        "output": repo_rel,
        "duration_sec": duration_sec,
        "sample_rate": target_rate,
        "channels": target_ch,
        "bytes": len(raw_out),
        "sha256": sha256_hex,
        "asset_id": manifest_entry["asset_id"],
    }
