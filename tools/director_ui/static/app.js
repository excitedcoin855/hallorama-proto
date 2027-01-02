const state = {
  activeTab: "entities",
  entities: [],
  selectedId: null,
  selectedSlot: "Intact_0",
  districts: [],
  missions: [],
  selectedMissionId: null,
  cutscenes: [],
  selectedCutsceneId: null,
};

function logEl(id, msg, isError = false) {
  const el = document.getElementById(id);
  if (!el) return;
  el.textContent = msg;
  el.className = isError ? "status-log err" : "status-log ok";
}

function logStatus(msg, isError = false) {
  logEl("status-log", msg, isError);
}

// --- Top-level Tabs ---
document.querySelectorAll(".nav-tab").forEach((btn) => {
  btn.onclick = () => {
    state.activeTab = btn.dataset.tab;
    document.querySelectorAll(".nav-tab").forEach((b) => b.classList.toggle("active", b === btn));
    document.querySelectorAll(".tab-view").forEach((v) => v.classList.toggle("active", v.id === `tab-${state.activeTab}`));
  };
});

// --- TAB 1: Entity Shelf ---
function renderEntities() {
  const list = document.getElementById("entity-list");
  list.innerHTML = "";
  for (const ent of state.entities) {
    const li = document.createElement("li");
    li.className = ent.entity_id === state.selectedId ? "selected" : "";
    li.textContent = `${ent.entity_id}${ent.world_var ? " [" + ent.world_var + "]" : ""}`;
    li.onclick = () => {
      state.selectedId = ent.entity_id;
      renderEntities();
      renderSelectedEntity();
    };
    list.appendChild(li);
  }
}

function renderSelectedEntity() {
  const ent = state.entities.find((e) => e.entity_id === state.selectedId);
  if (!ent) return;

  document.getElementById("selected-title").textContent = `${ent.display_name} (${ent.entity_id})`;
  document.getElementById("edit-display-name").value = ent.display_name || "";
  document.getElementById("edit-tags").value = (ent.tags || []).join(", ");
  document.getElementById("edit-notes").value = ent.notes || "";

  const slot = (ent.states || {})[state.selectedSlot] || {};
  document.getElementById("edit-mat-params").value = JSON.stringify(slot.material_params || {}, null, 2);
  document.getElementById("edit-visible").checked = slot.visible !== false;
  document.getElementById("edit-collision").checked = slot.collision !== false;

  const texImg = document.getElementById("texture-preview");
  if (slot.texture_url && slot.texture_exists) {
    texImg.src = slot.texture_url;
    texImg.style.display = "block";
  } else {
    texImg.style.display = "none";
  }

  document.getElementById("mesh-meta").textContent =
    `Mesh: ${slot.mesh || "—"} (${slot.mesh_exists ? "ready" : "missing"})\n` +
    `Texture: ${slot.texture || "—"} (${slot.texture_exists ? "ready" : "missing"})\n` +
    `Master Material: ${ent.master_material}`;

  document.getElementById("entity-meta").innerHTML =
    `<div><strong>District:</strong> ${ent.district_id}</div>` +
    `<div><strong>World Var:</strong> ${ent.world_var || "(none)"}</div>` +
    `<div><strong>Category:</strong> ${ent.category}</div>` +
    `<div><strong>UE Path:</strong> <code>${ent.ue_asset_path || "(auto)"}</code></div>`;

  for (const btn of document.querySelectorAll("#state-tabs .tab")) {
    btn.classList.toggle("active", btn.dataset.state === state.selectedSlot);
  }
}

async function loadEntities() {
  const res = await fetch("/api/entities");
  const data = await res.json();
  state.entities = data.entities || [];
  const badge = document.getElementById("validation-badge");
  badge.textContent = data.validation_ok ? "SCHEMA OK" : "VALIDATION ERROR";
  badge.className = data.validation_ok ? "badge ok" : "badge err";
  if (!state.selectedId && state.entities.length > 0) {
    state.selectedId = state.entities[0].entity_id;
  }
  renderEntities();
  renderSelectedEntity();
}

async function loadInbox() {
  const res = await fetch("/api/inbox");
  const data = await res.json();
  const ul = document.getElementById("inbox-list");
  ul.innerHTML = "";
  if (!data.files || data.files.length === 0) {
    const li = document.createElement("li");
    li.className = "muted";
    li.textContent = "(inbox empty)";
    ul.appendChild(li);
    return;
  }
  for (const f of data.files) {
    const li = document.createElement("li");
    li.className = "inbox-item";
    const span = document.createElement("span");
    span.textContent = `${f.name} (${Math.round(f.bytes / 1024)} KB)`;
    const btn = document.createElement("button");
    btn.textContent = "Ingest";
    btn.onclick = async () => {
      logStatus(`Ingesting ${f.name}...`);
      const r = await fetch("/api/ingest", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ filename: f.name }),
      });
      const body = await r.json();
      logStatus(JSON.stringify(body, null, 2), !r.ok);
      await loadEntities();
    };
    li.appendChild(span);
    li.appendChild(btn);
    ul.appendChild(li);
  }
}

document.querySelectorAll("#state-tabs .tab").forEach((btn) => {
  btn.onclick = () => {
    state.selectedSlot = btn.dataset.state;
    renderSelectedEntity();
  };
});

document.getElementById("btn-save").onclick = async () => {
  if (!state.selectedId) return;
  let matParams;
  try {
    matParams = JSON.parse(document.getElementById("edit-mat-params").value || "{}");
  } catch (err) {
    logStatus(`Invalid material_params JSON: ${err.message}`, true);
    return;
  }
  const tagsRaw = document.getElementById("edit-tags").value.trim();
  const tags = tagsRaw ? tagsRaw.split(",").map((s) => s.trim()).filter(Boolean) : [];
  const payload = {
    display_name: document.getElementById("edit-display-name").value.trim(),
    tags,
    notes: document.getElementById("edit-notes").value,
    states: {
      [state.selectedSlot]: {
        visible: document.getElementById("edit-visible").checked,
        collision: document.getElementById("edit-collision").checked,
        material_params: matParams,
      },
    },
  };
  const res = await fetch(`/api/entities/${encodeURIComponent(state.selectedId)}`, {
    method: "PUT",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(payload),
  });
  const body = await res.json();
  logStatus(res.ok ? "Saved & validated." : JSON.stringify(body, null, 2), !res.ok);
  if (res.ok) await loadEntities();
};

// --- TAB 2: Mission Wire Board + Districts Strip ---
function renderDistricts() {
  const wrap = document.getElementById("districts-strip");
  wrap.innerHTML = "";
  for (const d of state.districts) {
    const card = document.createElement("div");
    card.className = "wire-card district-card";
    const overrides = (d.fog_overrides || [])
      .map((o) => `<span class="pill warn">${o.condition.var} ${o.condition.op} ${o.condition.value} &rarr; ${o.fog_mood}</span>`)
      .join(" ");
    card.innerHTML =
      `<div class="card-title">${d.district_id} — ${d.display_name}</div>` +
      `<div class="card-meta">Base Fog: <span class="pill">${d.fog_mood}</span> | Entities: ${(d.entities || []).length}</div>` +
      `<div class="pill-row">${overrides || '<span class="muted">No overrides</span>'}</div>`;
    wrap.appendChild(card);
  }
}

function renderMissionBoard() {
  const sel = document.getElementById("mission-select");
  sel.innerHTML = "";
  for (const m of state.missions) {
    const opt = document.createElement("option");
    opt.value = m.mission_id;
    opt.textContent = `${m.mission_id} — ${m.title}`;
    opt.selected = m.mission_id === state.selectedMissionId;
    sel.appendChild(opt);
  }
  const mission = state.missions.find((m) => m.mission_id === state.selectedMissionId);
  if (!mission) return;

  document.getElementById("mission-json-editor").value = JSON.stringify(mission, null, 2);

  const flow = document.getElementById("mission-flow");
  const stepsHtml = (mission.steps || []).map((s) => {
    const reqs = (s.requires || []).map((r) => `<span class="pill warn">req: ${r.var} ${r.op} ${r.value}</span>`).join(" ");
    const effs = (s.effects || []).map((e) => `<span class="pill ok">set: ${e.var}=${e.set_value}</span>`).join(" ");
    return `<div class="wire-card"><div class="card-title">${s.step_id} <span class="pill">${s.district_id}</span></div><div class="card-body">${s.summary}</div><div class="pill-row">${reqs} ${effs}</div></div>`;
  }).join("");

  const dlHtml = (mission.deadlines || []).map((d) =>
    `<div class="wire-card deadline-card"><div class="card-title">${d.deadline_id} (T_m: ${d.duration_sec}s)</div>` +
    `<div class="pill-row"><span class="pill warn">fallback: ${d.fallback_rule}</span>` +
    `<span class="pill">pause_in_cs=${d.pause_in_cutscene}</span>` +
    `<span class="pill">warp_counts=${d.include_teleport_travel}</span></div></div>`
  ).join("");

  const outHtml = (mission.outcomes || []).map((o) => {
    const conds = (o.conditions || []).map((c) => `<span class="pill">${c.var} ${c.op} ${c.value}</span>`).join(" ");
    return `<div class="wire-card outcome-card"><div class="card-title">Outcome: ${o.outcome_id}</div><div class="pill-row">${conds}</div></div>`;
  }).join("");

  flow.innerHTML =
    `<div class="wire-col"><h3>Steps</h3>${stepsHtml}</div>` +
    `<div class="wire-col"><h3>Deadlines (T_m)</h3>${dlHtml}</div>` +
    `<div class="wire-col"><h3>Outcomes</h3>${outHtml}</div>`;
}

document.getElementById("mission-select").onchange = (e) => {
  state.selectedMissionId = e.target.value;
  renderMissionBoard();
};

document.getElementById("btn-save-mission").onclick = async () => {
  if (!state.selectedMissionId) return;
  let doc;
  try {
    doc = JSON.parse(document.getElementById("mission-json-editor").value);
  } catch (err) {
    logEl("mission-status", `JSON parse error: ${err.message}`, true);
    return;
  }
  const res = await fetch(`/api/missions/${encodeURIComponent(state.selectedMissionId)}`, {
    method: "PUT",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(doc),
  });
  const body = await res.json();
  logEl("mission-status", res.ok ? "Mission saved & validated." : JSON.stringify(body, null, 2), !res.ok);
  if (res.ok) await loadMissions();
};

// --- TAB 3: Master-Clock Cutscene Studio ---
function renderCutsceneStudio() {
  const sel = document.getElementById("cutscene-select");
  sel.innerHTML = "";
  for (const c of state.cutscenes) {
    const opt = document.createElement("option");
    opt.value = c.cutscene_id;
    opt.textContent = `${c.cutscene_id} (${c.duration_sec}s)`;
    opt.selected = c.cutscene_id === state.selectedCutsceneId;
    sel.appendChild(opt);
  }
  const cs = state.cutscenes.find((c) => c.cutscene_id === state.selectedCutsceneId);
  if (!cs) return;

  document.getElementById("cutscene-json-editor").value = JSON.stringify(cs, null, 2);

  const dur = Math.max(0.1, Number(cs.duration_sec || 1));
  const fi = Number(cs.music?.fade_in_sec || 0);
  const fo = Number(cs.music?.fade_out_sec || 0);
  const fadeBadge = document.getElementById("fade-badge");
  const fadeOk = fi + fo <= dur;
  fadeBadge.textContent = fadeOk ? `Fade ${(fi + fo).toFixed(1)}s / ${dur}s OK` : `FADE OVERFLOW (${fi + fo}s > ${dur}s)`;
  fadeBadge.className = fadeOk ? "badge ok" : "badge err";

  const pct = (t) => `${Math.max(0, Math.min(100, (t / dur) * 100)).toFixed(2)}%`;

  const duckSpans = cs.music?.auto_duck
    ? (cs.dialogue_cues || []).map((q) =>
        `<div class="tl-bar duck" style="left:${pct(q.at_sec)};width:${pct(q.duration_sec)}" title="auto_duck: ${q.cue_id}">duck</div>`
      ).join("")
    : "";

  const dlgBars = (cs.dialogue_cues || []).map((q) =>
    `<div class="tl-bar dlg ${q.skip_if_absent ? "skippable" : ""}" style="left:${pct(q.at_sec)};width:${pct(q.duration_sec)}" title="${q.cue_id} (${q.speaker})">${q.speaker}${q.skip_if_absent ? " [skip]" : ""}</div>`
  ).join("");

  const faceBars = (cs.dialogue_cues || []).filter((q) => q.face_anim).map((q) => {
    const fAt = Math.max(0, Number(q.at_sec) + Number(q.face_offset_sec || 0));
    return `<div class="tl-marker face" style="left:${pct(fAt)}" title="${q.face_anim} @ ${fAt.toFixed(2)}s (offset ${q.face_offset_sec || 0}s)">${q.face_anim} (${fAt.toFixed(2)}s)</div>`;
  }).join("");

  const camPins = (cs.camera_cues || []).map((k) =>
    `<div class="tl-marker cam" style="left:${pct(k.at_sec)}" title="${k.cue_id}: ${k.shot_type}">${k.shot_type}</div>`
  ).join("");

  const trigPins = (cs.world_var_triggers || []).map((t) =>
    `<div class="tl-marker trig" style="left:${pct(t.at_sec)}" title="${t.effect.var}=${t.effect.set_value}">${t.effect.var}=${t.effect.set_value}</div>`
  ).join("");

  document.getElementById("cutscene-timeline").innerHTML =
    `<div class="tl-ruler"><span>0.0s</span><span>${(dur / 2).toFixed(1)}s</span><span>${dur.toFixed(1)}s (T_cs)</span></div>` +
    `<div class="tl-lane"><span class="lane-label">Music (${cs.music?.end_behavior})</span><div class="lane-track"><div class="tl-bar music" style="left:0;width:100%">${cs.music?.track || ""}</div>${duckSpans}</div></div>` +
    `<div class="tl-lane"><span class="lane-label">Dialogue</span><div class="lane-track">${dlgBars}</div></div>` +
    `<div class="tl-lane"><span class="lane-label">Face Layer</span><div class="lane-track">${faceBars || '<span class="muted">No face cues</span>'}</div></div>` +
    `<div class="tl-lane"><span class="lane-label">Camera</span><div class="lane-track">${camPins || '<span class="muted">No camera cues</span>'}</div></div>` +
    `<div class="tl-lane"><span class="lane-label">World Triggers</span><div class="lane-track">${trigPins || '<span class="muted">No triggers</span>'}</div></div>`;
}

document.getElementById("cutscene-select").onchange = (e) => {
  state.selectedCutsceneId = e.target.value;
  renderCutsceneStudio();
};

document.getElementById("btn-save-cutscene").onclick = async () => {
  if (!state.selectedCutsceneId) return;
  let doc;
  try {
    doc = JSON.parse(document.getElementById("cutscene-json-editor").value);
  } catch (err) {
    logEl("cutscene-status", `JSON parse error: ${err.message}`, true);
    return;
  }
  const res = await fetch(`/api/cutscenes/${encodeURIComponent(state.selectedCutsceneId)}`, {
    method: "PUT",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(doc),
  });
  const body = await res.json();
  logEl("cutscene-status", res.ok ? "Cutscene saved & validated." : JSON.stringify(body, null, 2), !res.ok);
  if (res.ok) await loadCutscenes();
};

async function runChaos(targetLogId) {
  logEl(targetLogId, "Running Chaos Bot (200 runs)...");
  const res = await fetch("/api/validate-chaos", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({ runs: 200, seed: 42 }),
  });
  const body = await res.json();
  logEl(targetLogId, JSON.stringify(body, null, 2), !body.ok);
}

document.getElementById("btn-run-chaos").onclick = () =>
  runChaos(state.activeTab === "missions" ? "mission-status" : state.activeTab === "cutscenes" ? "cutscene-status" : "status-log");
document.getElementById("btn-chaos-inline").onclick = () => runChaos("mission-status");

const btnScaffold = document.getElementById("btn-scaffold");
if (btnScaffold) {
  btnScaffold.onclick = async () => {
    const kind = document.getElementById("scaffold-kind").value;
    let params;
    try {
      params = JSON.parse(document.getElementById("scaffold-params").value || "{}");
    } catch (err) {
      logEl("scaffold-status", `Invalid JSON params: ${err.message}`, true);
      return;
    }
    const res = await fetch("/api/scaffold", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ kind, params }),
    });
    const body = await res.json();
    logEl("scaffold-status", JSON.stringify(body, null, 2), !res.ok);
    if (res.ok) {
      await Promise.all([loadEntities(), loadDistricts(), loadMissions(), loadCutscenes()]);
    }
  };
}

document.getElementById("btn-sync-ue").onclick = async () => {
  logStatus("Running headless UE entity sync...");
  const res = await fetch("/api/sync-ue", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({}),
  });
  const body = await res.json();
  logStatus(JSON.stringify(body, null, 2), !res.ok);
};

async function loadDistricts() {
  const res = await fetch("/api/districts");
  const data = await res.json();
  state.districts = data.districts || [];
  renderDistricts();
}

async function loadMissions() {
  const res = await fetch("/api/missions");
  const data = await res.json();
  state.missions = data.missions || [];
  if (!state.selectedMissionId && state.missions.length > 0) state.selectedMissionId = state.missions[0].mission_id;
  renderMissionBoard();
}

async function loadCutscenes() {
  const res = await fetch("/api/cutscenes");
  const data = await res.json();
  state.cutscenes = data.cutscenes || [];
  if (!state.selectedCutsceneId && state.cutscenes.length > 0) state.selectedCutsceneId = state.cutscenes[0].cutscene_id;
  renderCutsceneStudio();
}

loadEntities();
loadInbox();
loadDistricts();
loadMissions();
loadCutscenes();
