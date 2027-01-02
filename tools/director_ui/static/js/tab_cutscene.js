// Tab 3: Cutscene & Live Recorder Studio (Trigger Circles, time_sync_edges, 2D Take, Voice Take).

import { api } from "./api.js";
import { store, toast } from "./state.js";

let selectedCsId = null;
let scrubSec = 0;
let mediaRecorder = null;
let recordedChunks = [];

function toBase64(uint8) {
  let s = "";
  for (let i = 0; i < uint8.length; i++) s += String.fromCharCode(uint8[i]);
  return btoa(s);
}

export function renderCutsceneTab(reloadAll) {
  const host = document.getElementById("tab-cutscenes");
  if (!host) return;
  if (!selectedCsId && store.cutscenes.length) selectedCsId = store.cutscenes[0].cutscene_id;
  const cs = store.cutscenes.find((c) => c.cutscene_id === selectedCsId);

  const csOpts = store.cutscenes.map((c) => `<option value="${c.cutscene_id}" ${c.cutscene_id === selectedCsId ? "selected" : ""}>${c.cutscene_id} (${c.duration_sec}s)</option>`).join("");
  const msnOpts = store.missions.map((m) => `<option value="${m.mission_id}">${m.mission_id}</option>`).join("");
  const boxOpts = store.placementBoxes.map((b) => `<option value="${b.box_id}">${b.box_id}</option>`).join("");

  let timelineHtml = `<div class="muted">No cutscene selected.</div>`;
  let fadeBadge = "";
  if (cs) {
    const dur = Math.max(0.1, Number(cs.duration_sec || 1));
    const fi = Number(cs.music?.fade_in_sec || 0);
    const fo = Number(cs.music?.fade_out_sec || 0);
    fadeBadge = fi + fo <= dur
      ? `<span class="badge ok">Fade ${(fi + fo).toFixed(1)}/${dur}s OK</span>`
      : `<span class="badge err">FADE OVERFLOW</span>`;
    const pct = (t) => `${Math.max(0, Math.min(100, (t / dur) * 100)).toFixed(2)}%`;
    const dlgBars = (cs.dialogue_cues || []).map((q) => `<div class="tl-bar dlg" style="left:${pct(q.at_sec)};width:${pct(q.duration_sec)}" title="${q.cue_id}">${q.speaker}</div>`).join("");
    const duckBars = cs.music?.auto_duck ? (cs.dialogue_cues || []).map((q) => `<div class="tl-bar duck" style="left:${pct(q.at_sec)};width:${pct(q.duration_sec)}">duck</div>`).join("") : "";
    const facePins = (cs.dialogue_cues || []).filter((q) => q.face_anim).map((q) => `<div class="tl-marker face" style="left:${pct(Math.max(0, q.at_sec + (q.face_offset_sec || 0)))}">${q.face_anim}</div>`).join("");
    const camPins = (cs.camera_cues || []).map((k) => `<div class="tl-marker cam" style="left:${pct(k.at_sec)}">${k.shot_type}</div>`).join("");
    const playhead = `<div style="position:absolute;top:0;bottom:0;left:${pct(scrubSec)};width:2px;background:#ef4444;pointer-events:none"></div>`;

    timelineHtml =
      `<div class="tl-ruler"><span>0.0s</span><span>Scrub: ${scrubSec.toFixed(1)}s</span><span>${dur.toFixed(1)}s (T_cs)</span></div>` +
      `<div class="tl-lane"><span>Music (${cs.music?.end_behavior})</span><div class="lane-track"><div class="tl-bar music" style="left:0;width:100%">${cs.music?.track || ""}</div>${duckBars}${playhead}</div></div>` +
      `<div class="tl-lane"><span>Dialogue</span><div class="lane-track">${dlgBars}${playhead}</div></div>` +
      `<div class="tl-lane"><span>Face Layer</span><div class="lane-track">${facePins || '<span class="muted">none</span>'}${playhead}</div></div>` +
      `<div class="tl-lane"><span>Camera</span><div class="lane-track">${camPins || '<span class="muted">none</span>'}${playhead}</div></div>` +
      `<div class="row" style="margin-top:8px"><input id="cs-scrub" type="range" min="0" max="${dur}" step="0.1" value="${scrubSec}" style="flex:1" />` +
        `<button id="btn-cs-record-cam" class="secondary">Stamp Camera Cue @ ${scrubSec.toFixed(1)}s</button></div>`;
  }

  const circles = [];
  for (const g of store.studioGraphs) {
    for (const tc of g.trigger_circles || []) circles.push(tc);
  }
  const circlesHtml = circles.length
    ? circles.map((c) => `<span class="circle-chip">○ ${c.circle_id} → ${c.emits_signal}</span>`).join(" ")
    : `<span class="muted">No trigger circles packaged yet.</span>`;

  host.innerHTML =
    `<section class="panel">` +
      `<div class="row" style="justify-content:space-between;margin-bottom:8px">` +
        `<h2>Cutscene &amp; Live Recorder Studio</h2>` +
        `<div class="row"><select id="cs-sel">${csOpts}</select>${fadeBadge}</div>` +
      `</div>` +
      `<div class="card">` +
        `<div class="muted" style="margin-bottom:4px">Sectional Mapping: <strong>Placement Box → Mission Box → Entity Box → Animation Box</strong></div>` +
        `<div class="row">${circlesHtml}</div>` +
      `</div>` +
      `<div class="timeline-wrap">${timelineHtml}</div>` +
      `<h3>One-Click Cutscene Generator &amp; Packaging</h3>` +
      `<div class="card">` +
        `<div class="row">` +
          `<select id="gen-cs-mission">${msnOpts}</select>` +
          `<select id="gen-cs-pin"><option value="on_start">on_start</option><option value="on_complete" selected>on_complete</option><option value="on_fail">on_fail</option></select>` +
          `<button id="btn-gen-cs" class="primary">Generate Cutscene</button>` +
          (boxOpts ? `<select id="pkg-box-sel">${boxOpts}</select><button id="btn-pkg-cs" class="secondary">Package Node</button>` : `<span class="muted">(Create a Placement Box in Tab 6 to package)</span>`) +
        `</div>` +
      `</div>` +
      `<h3>Browser WebAudio Voice Take Recorder (→ <code>inbox/</code>)</h3>` +
      `<div class="card">` +
        `<div class="row">` +
          `<input id="voice-fname" type="text" value="aria_take_01.wav" style="width:190px" />` +
          `<button id="btn-rec-start" class="secondary">Start Mic</button>` +
          `<button id="btn-rec-stop" class="primary">Stop &amp; Save to inbox/</button>` +
          `<input id="voice-file-drop" type="file" accept=".wav,.webm,.ogg" />` +
        `</div>` +
        `<div id="rec-status" class="muted" style="margin-top:4px">Ready (graceful no-mic fallback supported via file picker).</div>` +
      `</div>` +
    `</section>` +
    `<aside class="panel">` +
      `<h2>Cutscene JSON Editor</h2>` +
      `<textarea id="cs-json" rows="24">${cs ? JSON.stringify(cs, null, 2) : ""}</textarea>` +
      `<button id="btn-cs-save" class="primary" style="margin-top:6px">Save Cutscene</button>` +
      `<pre id="cs-log" class="status-log">Ready.</pre>` +
    `</aside>`;

  const sel = document.getElementById("cs-sel");
  if (sel) sel.onchange = () => { selectedCsId = sel.value; scrubSec = 0; renderCutsceneTab(reloadAll); };
  const scrub = document.getElementById("cs-scrub");
  if (scrub) scrub.oninput = () => { scrubSec = Number(scrub.value); renderCutsceneTab(reloadAll); };

  const btnCam = document.getElementById("btn-cs-record-cam");
  if (btnCam && cs) {
    btnCam.onclick = () => {
      const updated = JSON.parse(JSON.stringify(cs));
      updated.camera_cues = updated.camera_cues || [];
      updated.camera_cues.push({ cue_id: `cam_take_${Date.now().toString().slice(-4)}`, at_sec: Number(scrubSec.toFixed(2)), shot_type: "live_take_pan" });
      document.getElementById("cs-json").value = JSON.stringify(updated, null, 2);
      toast(`Stamped camera cue @ ${scrubSec.toFixed(1)}s — click Save Cutscene`);
    };
  }

  document.getElementById("btn-cs-save").onclick = async () => {
    const log = document.getElementById("cs-log");
    try {
      const doc = JSON.parse(document.getElementById("cs-json").value);
      await api.put(`/api/cutscenes/${encodeURIComponent(selectedCsId)}`, doc);
      log.textContent = "Saved & validated."; log.className = "status-log ok";
      toast("Cutscene saved");
      await reloadAll();
    } catch (err) {
      log.textContent = JSON.stringify(err.payload || err.message, null, 2); log.className = "status-log err";
    }
  };

  document.getElementById("btn-gen-cs").onclick = async () => {
    try {
      const mission_id = document.getElementById("gen-cs-mission").value;
      const pin = document.getElementById("gen-cs-pin").value;
      const res = await api.post("/api/studio/generate-cutscene", { mission_id, pin });
      selectedCsId = res.cutscene.cutscene_id;
      toast(`Generated & wired ${selectedCsId}`);
      await reloadAll();
    } catch (err) { toast(err.message, true); }
  };

  const btnPkg = document.getElementById("btn-pkg-cs");
  if (btnPkg) {
    btnPkg.onclick = async () => {
      try {
        const res = await api.post("/api/studio/package-placement-cutscene", {
          graph_id: "graph_main_menu",
          box_id: document.getElementById("pkg-box-sel").value,
          mission_id: document.getElementById("gen-cs-mission").value,
          cutscene_id: selectedCsId || undefined,
          owner_dev: store.coopOwner,
        });
        toast(`Packaged node ${res.node_id} onto graph_main_menu`);
        await reloadAll();
      } catch (err) { toast(err.message, true); }
    };
  }

  const recStatus = document.getElementById("rec-status");
  document.getElementById("btn-rec-start").onclick = async () => {
    if (!navigator.mediaDevices?.getUserMedia || typeof MediaRecorder === "undefined") {
      recStatus.textContent = "No microphone / MediaRecorder available in this browser. Use the file picker fallback.";
      return;
    }
    try {
      const stream = await navigator.mediaDevices.getUserMedia({ audio: true });
      recordedChunks = [];
      mediaRecorder = new MediaRecorder(stream);
      mediaRecorder.ondataavailable = (ev) => { if (ev.data.size) recordedChunks.push(ev.data); };
      mediaRecorder.start();
      recStatus.textContent = "Recording...";
    } catch (err) {
      recStatus.textContent = `Mic fallback active (${err.name}): select a local .wav/.webm/.ogg file instead.`;
    }
  };

  document.getElementById("btn-rec-stop").onclick = async () => {
    if (!mediaRecorder) { recStatus.textContent = "No active recording."; return; }
    mediaRecorder.onstop = async () => {
      try {
        const blob = new Blob(recordedChunks, { type: "audio/webm" });
        const arr = new Uint8Array(await blob.arrayBuffer());
        const fname = document.getElementById("voice-fname").value.trim().replace(/\.(wav|ogg)$/i, ".webm");
        const res = await api.post("/api/studio/voice-take", { filename: fname, data_base64: toBase64(arr) });
        recStatus.textContent = `Saved ${res.output} (${res.bytes} bytes)`;
        await reloadAll();
      } catch (err) { recStatus.textContent = `Save failed: ${err.message}`; }
      mediaRecorder = null;
    };
    mediaRecorder.stop();
  };

  document.getElementById("voice-file-drop").onchange = async (e) => {
    const file = e.target.files?.[0];
    if (!file) return;
    try {
      const arr = new Uint8Array(await file.arrayBuffer());
      const res = await api.post("/api/studio/voice-take", { filename: file.name, data_base64: toBase64(arr) });
      recStatus.textContent = `Uploaded ${res.output} (${res.bytes} bytes)`;
      toast(`Saved ${res.output}`);
      await reloadAll();
    } catch (err) { recStatus.textContent = `Upload failed: ${err.message}`; }
  };
}
