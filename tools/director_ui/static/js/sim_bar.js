// Persistent top Live WorldState & Decision Anchor Simulator Bar.

import { api } from "./api.js";
import { emit, restoreSimAnchor, saveSimAnchor, store, toast } from "./state.js";

export function renderSimBar() {
  const bar = document.getElementById("sim-bar");
  if (!bar) return;

  const allVars = {
    ...(store.worldVarsDef.variables || {}),
    ...(store.worldVarsDef.dynamic_variables || {}),
  };
  const varKeys = Object.keys(allVars);

  const varControls = varKeys.map((k) => {
    const def = allVars[k];
    const cur = store.simState[k] ?? def.default_value ?? 0;
    const opts = Object.entries(def.states || {})
      .map(([v, lbl]) => `<option value="${v}" ${Number(v) === Number(cur) ? "selected" : ""}>${v}:${lbl}</option>`)
      .join("");
    return `<label style="margin:0;display:flex;align-items:center;gap:3px"><span class="badge">${k}</span><select data-sim-var="${k}">${opts}</select></label>`;
  }).join("");

  const subIds = [];
  for (const m of store.missions) {
    for (const sm of m.sub_missions || []) {
      subIds.push({ id: sm.sub_id, title: sm.title });
    }
  }
  const subHtml = subIds.length
    ? subIds.map((s) => `<label style="margin:0;display:flex;align-items:center;gap:3px"><input type="checkbox" data-sim-sub="${s.id}" ${store.simSubMissions[s.id] ? "checked" : ""}/>${s.id}</label>`).join("")
    : `<span class="muted">No sub-missions</span>`;

  const anchorOpts = store.anchors.map((a) => `<option value="${a.id}">${a.label}</option>`).join("");

  bar.innerHTML =
    `<div class="sim-group"><span class="sim-label">WorldState</span>${varControls || '<span class="muted">loading...</span>'}</div>` +
    `<div class="sim-group"><span class="sim-label">Sub-Missions</span>${subHtml}</div>` +
    `<div class="sim-group"><span class="sim-label">Co-Op</span>` +
      `<select id="sim-coop-owner">` +
        `<option value="Dev A" ${store.coopOwner === "Dev A" ? "selected" : ""}>Dev A</option>` +
        `<option value="Dev B" ${store.coopOwner === "Dev B" ? "selected" : ""}>Dev B</option>` +
        `<option value="Solo" ${store.coopOwner === "Solo" ? "selected" : ""}>Solo</option>` +
      `</select></div>` +
    `<div class="sim-group"><span class="sim-label">Anchors</span>` +
      `<button id="btn-sim-anchor" class="secondary">Snapshot</button>` +
      (anchorOpts ? `<select id="sel-sim-anchor"><option value="">Restore...</option>${anchorOpts}</select>` : "") +
    `</div>` +
    `<div class="sim-group">` +
      `<select id="sim-chaos-mode"><option value="dev">dev</option><option value="release">release</option></select>` +
      `<button id="btn-sim-chaos" class="secondary">Chaos Bot</button>` +
    `</div>`;

  bar.querySelectorAll("[data-sim-var]").forEach((el) => {
    el.onchange = () => {
      store.simState[el.dataset.simVar] = Number(el.value);
      emit("sim");
    };
  });
  bar.querySelectorAll("[data-sim-sub]").forEach((el) => {
    el.onchange = () => {
      store.simSubMissions[el.dataset.simSub] = el.checked;
      emit("sim");
    };
  });
  const coopSel = document.getElementById("sim-coop-owner");
  if (coopSel) coopSel.onchange = () => { store.coopOwner = coopSel.value; emit("coop"); };

  document.getElementById("btn-sim-anchor").onclick = () => {
    const label = `AB=${store.simState.AB ?? 0} AC=${store.simState.AC ?? 0} SV=${store.simState.SV ?? 0}`;
    saveSimAnchor(label);
  };
  const restSel = document.getElementById("sel-sim-anchor");
  if (restSel) restSel.onchange = () => { if (restSel.value) restoreSimAnchor(restSel.value); };

  document.getElementById("btn-sim-chaos").onclick = async () => {
    const mode = document.getElementById("sim-chaos-mode").value;
    try {
      const res = await api.post("/api/studio/chaos", { runs: 200, seed: 42, mode });
      store.lastChaos = res;
      store.chaosBadges = res.node_badges || {};
      emit("chaos");
      toast(`Chaos (${mode}): ${res.ok ? "OK" : "ISSUES"} | hooks=${res.open_hooks.length} | errs=${res.errors.length}`, !res.ok);
    } catch (err) {
      toast(err.message, true);
    }
  };
}
