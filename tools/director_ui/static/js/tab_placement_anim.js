// Tab 6: Placement & Animation Composer (formations + alpha/beta/gamma/delta clips).

import { api } from "./api.js";
import { store, toast } from "./state.js";

export function renderPlacementTab(reloadAll) {
  const host = document.getElementById("tab-placement");
  if (!host) return;

  const boxCards = store.placementBoxes.length
    ? store.placementBoxes.map((b) => {
        const dots = (b.placements || []).map((p) => {
          const x = 120 + (p.position[0] / 1200) * 100;
          const y = 70 + (p.position[1] / 1200) * 55;
          return `<circle cx="${x}" cy="${y}" r="5" fill="#22d3ee" />`;
        }).join("");
        return `<div class="card"><div class="row" style="justify-content:space-between"><strong>${b.box_id}</strong><span class="badge">${b.district_id}</span></div>` +
          `<div class="muted">Placements: ${(b.placements || []).length} | Rules: ${(b.rules || []).length}</div>` +
          `<svg width="240" height="140" style="background:#090e14;border:1px solid #223244;border-radius:4px;margin-top:4px">${dots}</svg></div>`;
      }).join("")
    : `<div class="muted">No placement boxes yet.</div>`;

  const animCards = store.animationSequences.length
    ? store.animationSequences.map((a) => {
        const dur = Math.max(0.1, Number(a.duration_sec || 1));
        const clipBars = (a.clips || []).map((c) => {
          const w = Math.min(100, (c.duration_sec / dur) * 100).toFixed(1);
          const cw = c.cancel_window_sec ? Math.min(100, (c.cancel_window_sec / dur) * 100).toFixed(1) : 0;
          return `<div class="tl-lane"><span>${c.clip_id}</span><div class="lane-track"><div class="tl-bar blend" style="left:0;width:${w}%">${c.duration_sec}s</div>${cw ? `<div class="tl-bar cancel" style="left:0;width:${cw}%">cancel</div>` : ""}</div></div>`;
        }).join("");
        return `<div class="card"><strong>${a.anim_seq_id}</strong> <span class="badge">${a.rig_profile} (${a.duration_sec}s)</span><div class="timeline-wrap" style="margin-top:6px">${clipBars || '<span class="muted">single asset_ref</span>'}</div></div>`;
      }).join("")
    : `<div class="muted">No animation sequences yet.</div>`;

  const distOpts = store.districts.map((d) => `<option value="${d.district_id}">${d.district_id}</option>`).join("");
  const entOpts = store.entities.map((e) => `<option value="${e.entity_id}">${e.entity_id}</option>`).join("");

  host.innerHTML =
    `<section class="panel">` +
      `<h2>Placement Boxes (2D Deck Preview)</h2>${boxCards}` +
      `<h2>Animation Sequences (α + β + γ + δ / <code>clips[]</code>)</h2>${animCards}` +
    `</section>` +
    `<aside class="panel">` +
      `<h2>New Placement Box</h2>` +
      `<label>Box ID <input id="pb-id" type="text" value="pb_d01_ring_01" /></label>` +
      `<div class="grid-2"><label>District <select id="pb-dist">${distOpts}</select></label>` +
        `<label>Formation <select id="pb-form"><option>single</option><option>line</option><option>circle</option><option>grid</option><option>arc</option></select></label></div>` +
      `<label>Entity <select id="pb-ent">${entOpts}</select></label>` +
      `<button id="btn-pb-create" class="primary">Create Placement Box</button>` +
      `<hr style="border-color:#243242;margin:12px 0" />` +
      `<h2>New Composite Animation Sequence</h2>` +
      `<label>Anim Seq ID <input id="an-id" type="text" value="anim_combo_01" /></label>` +
      `<div class="grid-2"><label>Rig Profile <input id="an-rig" type="text" value="GASP_Humanoid" /></label>` +
        `<label>Duration (s) <input id="an-dur" type="number" step="0.1" value="3.0" /></label></div>` +
      `<button id="btn-an-create" class="primary">Create Composite α+β Clip</button>` +
      `<pre id="pa-log" class="status-log">Ready.</pre>` +
    `</aside>`;

  document.getElementById("btn-pb-create").onclick = async () => {
    const log = document.getElementById("pa-log");
    const doc = {
      schema_type: "placement_box",
      schema_version: "2.0.0",
      box_id: document.getElementById("pb-id").value.trim(),
      district_id: document.getElementById("pb-dist").value,
      bounds_center: [0, 0, 0],
      bounds_extent: [800, 800, 200],
      placements: [{
        slot_id: "slot_01",
        entity_id: document.getElementById("pb-ent").value,
        position: [250, 120, 0],
        rotation: [0, 0, 0],
        scale: [1, 1, 1],
        formation: document.getElementById("pb-form").value,
      }],
    };
    try { await api.post("/api/placement-boxes", doc); log.textContent = "Placement box created."; log.className = "status-log ok"; toast("Placement box created"); await reloadAll(); }
    catch (err) { log.textContent = JSON.stringify(err.payload || err.message, null, 2); log.className = "status-log err"; }
  };

  document.getElementById("btn-an-create").onclick = async () => {
    const log = document.getElementById("pa-log");
    const dur = Number(document.getElementById("an-dur").value);
    const doc = {
      schema_type: "animation_sequence",
      schema_version: "2.0.0",
      anim_seq_id: document.getElementById("an-id").value.trim(),
      rig_profile: document.getElementById("an-rig").value.trim(),
      duration_sec: dur,
      clips: [
        { clip_id: "alpha", asset_ref: "vault://anims/alpha.fbx", duration_sec: dur * 0.5, blend_in_sec: 0.1, blend_out_sec: 0.1, cancel_window_sec: dur * 0.3 },
        { clip_id: "beta", asset_ref: "vault://anims/beta.fbx", duration_sec: dur * 0.5, blend_in_sec: 0.1, blend_out_sec: 0.1, cancel_window_sec: dur * 0.4 },
      ],
    };
    try { await api.post("/api/animation-sequences", doc); log.textContent = "Animation sequence created."; log.className = "status-log ok"; toast("Animation sequence created"); await reloadAll(); }
    catch (err) { log.textContent = JSON.stringify(err.payload || err.message, null, 2); log.className = "status-log err"; }
  };
}
