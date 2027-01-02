// Tab 4: Destruction & VFX Rules + Live Impact Simulator.

import { api } from "./api.js";
import { store, toast } from "./state.js";

let simResults = {};

export function renderDestructionTab(reloadAll) {
  const host = document.getElementById("tab-destruction");
  if (!host) return;

  const cards = store.destructionRules.length
    ? store.destructionRules.map((r) => {
        const sim = simResults[r.rule_id];
        return (
          `<div class="card ${sim ? (sim.breaks ? "err" : "ok") : ""}">` +
            `<div class="row" style="justify-content:space-between"><strong>${r.rule_id}</strong><span class="badge">${r.trigger}</span></div>` +
            `<div class="muted">Target: ${r.target_entity_id} | Threshold: ${r.threshold ?? "n/a"} | Tag: ${r.trigger_tag ?? "n/a"} | Result state: ${r.result_state}</div>` +
            `<div class="row" style="margin-top:6px">` +
              `<button class="secondary" data-sim-hit="${r.rule_id}" data-power="20">Light (20)</button>` +
              `<button class="secondary" data-sim-hit="${r.rule_id}" data-power="120">Heavy (120)</button>` +
              `<button class="secondary" data-sim-tag="${r.rule_id}">Ability Tag</button>` +
              `<button class="danger" data-del-rule="${r.rule_id}">Delete</button>` +
              (sim ? `<span class="badge ${sim.breaks ? "err" : "ok"}">${sim.breaks ? `BREAKS → State ${r.result_state}` : "STAYS SAFE"}</span>` : "") +
            `</div>` +
          `</div>`
        );
      }).join("")
    : `<div class="muted">No destruction rules yet. Create one on the right.</div>`;

  const entOpts = store.entities.map((e) => `<option value="${e.entity_id}">${e.entity_id}</option>`).join("");

  host.innerHTML =
    `<section class="panel"><h2>Destruction &amp; VFX Rules</h2>${cards}</section>` +
    `<aside class="panel">` +
      `<h2>New Destruction Rule</h2>` +
      `<label>Rule ID <input id="dr-id" type="text" value="dr_core_break_01" /></label>` +
      `<label>Target Entity <select id="dr-ent">${entOpts}</select></label>` +
      `<div class="grid-2">` +
        `<label>Trigger <select id="dr-trig"><option value="damage">damage</option><option value="ability_tag">ability_tag</option><option value="signal">signal</option><option value="world_var">world_var</option></select></label>` +
        `<label>Threshold <input id="dr-thr" type="number" value="60" /></label>` +
      `</div>` +
      `<label>Trigger Tag <input id="dr-tag" type="text" value="Ability.Spell.ArcBurst" /></label>` +
      `<label>Result State <select id="dr-res"><option value="2">Broken_2 (2)</option><option value="1">Taken_1 (1)</option></select></label>` +
      `<button id="btn-dr-create" class="primary">Create Rule</button>` +
      `<pre id="dr-log" class="status-log">Ready.</pre>` +
    `</aside>`;

  host.querySelectorAll("[data-sim-hit]").forEach((b) => {
    b.onclick = () => {
      const r = store.destructionRules.find((x) => x.rule_id === b.dataset.simHit);
      const power = Number(b.dataset.power);
      simResults[r.rule_id] = { breaks: r.trigger === "damage" && power >= Number(r.threshold ?? 0) };
      renderDestructionTab(reloadAll);
    };
  });
  host.querySelectorAll("[data-sim-tag]").forEach((b) => {
    b.onclick = () => {
      const r = store.destructionRules.find((x) => x.rule_id === b.dataset.simTag);
      simResults[r.rule_id] = { breaks: r.trigger === "ability_tag" };
      renderDestructionTab(reloadAll);
    };
  });
  host.querySelectorAll("[data-del-rule]").forEach((b) => {
    b.onclick = async () => {
      try { await api.del(`/api/destruction-rules/${encodeURIComponent(b.dataset.delRule)}`); toast("Deleted rule"); await reloadAll(); }
      catch (err) { toast(err.message, true); }
    };
  });

  document.getElementById("btn-dr-create").onclick = async () => {
    const log = document.getElementById("dr-log");
    const doc = {
      schema_type: "destruction_rule",
      schema_version: "2.0.0",
      rule_id: document.getElementById("dr-id").value.trim(),
      target_entity_id: document.getElementById("dr-ent").value,
      trigger: document.getElementById("dr-trig").value,
      threshold: Number(document.getElementById("dr-thr").value),
      trigger_tag: document.getElementById("dr-tag").value.trim() || undefined,
      result_state: Number(document.getElementById("dr-res").value),
      persistence: "echo",
    };
    try {
      await api.post("/api/destruction-rules", doc);
      log.textContent = "Created & validated."; log.className = "status-log ok";
      toast("Destruction rule created");
      await reloadAll();
    } catch (err) {
      log.textContent = JSON.stringify(err.payload || err.message, null, 2); log.className = "status-log err";
    }
  };
}
