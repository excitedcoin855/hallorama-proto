// Tab 5: Entity Manager (Characters vs Props, v2 fields, True Browser Zero-Copy vault://, Inbox Ingest).

import { api } from "./api.js";
import { store, toast } from "./state.js";

let filterKind = "all";
let selectedEntityId = null;
let selectedSlot = "Intact_0";

async function sha256HexClientSide(file) {
  const buf = await file.arrayBuffer();
  const digest = await crypto.subtle.digest("SHA-256", buf);
  return [...new Uint8Array(digest)].map((b) => b.toString(16).padStart(2, "0")).join("");
}

export function renderEntitiesTab(reloadAll) {
  const host = document.getElementById("tab-entities");
  if (!host) return;

  const filtered = store.entities.filter((e) => {
    if (filterKind === "characters") return e.category === "npc" || e.category === "companion" || e.category === "enemy" || e.entity_kind === "character";
    if (filterKind === "models") return !(e.category === "npc" || e.category === "companion" || e.category === "enemy" || e.entity_kind === "character");
    return true;
  });
  if (!selectedEntityId && filtered.length) selectedEntityId = filtered[0].entity_id;
  const ent = store.entities.find((e) => e.entity_id === selectedEntityId) || filtered[0];
  const slot = ent ? (ent.states?.[selectedSlot] || {}) : {};

  const listHtml = filtered.map((e) => `<li data-eid="${e.entity_id}" class="${e.entity_id === ent?.entity_id ? "selected" : ""}"><span>${e.entity_id}</span><span class="badge muted-bg">${e.world_var || "prop"}</span></li>`).join("");
  const inboxHtml = store.inbox.length
    ? store.inbox.map((f) => `<li><span>${f.name} (${Math.round(f.bytes / 1024)}KB)</span><button class="secondary" style="padding:2px 6px;font-size:9px" data-ingest="${f.name}">Ingest</button></li>`).join("")
    : `<li class="muted">(inbox empty)</li>`;

  host.innerHTML =
    `<aside class="panel">` +
      `<div class="subtabs">` +
        `<button class="nav-tab ${filterKind === "all" ? "active" : ""}" data-efilt="all">All</button>` +
        `<button class="nav-tab ${filterKind === "characters" ? "active" : ""}" data-efilt="characters">Chars</button>` +
        `<button class="nav-tab ${filterKind === "models" ? "active" : ""}" data-efilt="models">Models</button>` +
      `</div>` +
      `<ul class="list">${listHtml}</ul>` +
      `<h3>Inbox Ingest (<code>inbox/</code>)</h3>` +
      `<ul class="list">${inboxHtml}</ul>` +
    `</aside>` +
    `<section class="panel">` +
      `<div class="row" style="justify-content:space-between;margin-bottom:8px">` +
        `<h2>${ent ? `${ent.display_name} (${ent.entity_id})` : "Select an entity"}</h2>` +
        `<div class="subtabs">` +
          ["Intact_0", "Taken_1", "Broken_2"].map((s) => `<button class="nav-tab ${selectedSlot === s ? "active" : ""}" data-eslot="${s}">${s}</button>`).join("") +
        `</div>` +
      `</div>` +
      `<div class="preview-box">` +
        (slot.texture_url && slot.texture_exists ? `<img id="texture-preview" src="${slot.texture_url}" alt="preview" />` : `<div class="muted">No PNG preview</div>`) +
        `<div style="font-size:11px;white-space:pre-wrap">Mesh: ${slot.mesh || "—"} (${slot.mesh_exists ? "ready" : "missing"})\nTexture: ${slot.texture || "—"}\nMaster Material: ${ent?.master_material || "—"}</div>` +
      `</div>` +
      `<h3>Zero-Copy External SSD Vault Register (<code>vault://</code>)</h3>` +
      `<div class="card">` +
        `<div class="grid-2">` +
          `<label>Asset ID <input id="vault-aid" type="text" placeholder="vault.hero_mech" /></label>` +
          `<label>Kind <select id="vault-kind"><option value="mesh">mesh</option><option value="texture">texture</option><option value="audio">audio</option><option value="anim">anim</option><option value="vfx">vfx</option></select></label>` +
        `</div>` +
        `<label>Logical Vault URI <input id="vault-uri" type="text" placeholder="vault://meshes/hero_mech.glb" /></label>` +
        `<label>Pick Local File (Client-Side SHA-256, NEVER uploaded) <input id="vault-file" type="file" /></label>` +
        `<div class="grid-2">` +
          `<label>SHA-256 <input id="vault-sha" type="text" placeholder="auto-computed on file pick" /></label>` +
          `<label>Bytes <input id="vault-bytes" type="number" placeholder="auto" /></label>` +
        `</div>` +
        `<button id="btn-vault-reg" class="primary">Register vault:// Pointer</button>` +
        `<pre id="vault-log" class="status-log">Registered assets: ${(store.assetsManifest.assets || []).length}</pre>` +
      `</div>` +
    `</section>` +
    `<aside class="panel">` +
      `<h2>Entity Metadata &amp; v2 Specs</h2>` +
      `<label>Display Name <input id="ent-dname" type="text" value="${ent?.display_name || ""}" /></label>` +
      `<label>entity_kind <select id="ent-kind">` +
        `<option value="">(unset)</option>` +
        ["character", "prop", "building", "vfx"].map((k) => `<option value="${k}" ${ent?.entity_kind === k ? "selected" : ""}>${k}</option>`).join("") +
      `</select></label>` +
      `<label>behavior_id <input id="ent-beh" type="text" value="${ent?.behavior_id || ""}" /></label>` +
      `<label>stats (JSON) <textarea id="ent-stats" rows="4">${JSON.stringify(ent?.stats || {}, null, 2)}</textarea></label>` +
      `<label>animation_refs (comma-sep) <input id="ent-anims" type="text" value="${(ent?.animation_refs || []).join(", ")}" /></label>` +
      `<label>destruction_rule_ids (comma-sep) <input id="ent-drules" type="text" value="${(ent?.destruction_rule_ids || []).join(", ")}" /></label>` +
      `<label>State material_params (JSON) <textarea id="ent-mat" rows="4">${JSON.stringify(slot.material_params || {}, null, 2)}</textarea></label>` +
      `<button id="btn-ent-save" class="primary">Save Entity JSON</button>` +
      `<pre id="ent-log" class="status-log">Ready.</pre>` +
    `</aside>`;

  host.querySelectorAll("[data-efilt]").forEach((b) => { b.onclick = () => { filterKind = b.dataset.efilt; renderEntitiesTab(reloadAll); }; });
  host.querySelectorAll("[data-eid]").forEach((li) => { li.onclick = () => { selectedEntityId = li.dataset.eid; renderEntitiesTab(reloadAll); }; });
  host.querySelectorAll("[data-eslot]").forEach((b) => { b.onclick = () => { selectedSlot = b.dataset.eslot; renderEntitiesTab(reloadAll); }; });

  host.querySelectorAll("[data-ingest]").forEach((b) => {
    b.onclick = async () => {
      try {
        const res = await api.post("/api/ingest", { filename: b.dataset.ingest });
        toast(`Ingested ${b.dataset.ingest}`);
        document.getElementById("ent-log").textContent = JSON.stringify(res, null, 2);
        await reloadAll();
      } catch (err) { toast(err.message, true); }
    };
  });

  document.getElementById("vault-file").onchange = async (e) => {
    const file = e.target.files?.[0];
    if (!file) return;
    document.getElementById("vault-bytes").value = file.size;
    document.getElementById("vault-sha").value = "hashing...";
    const hex = await sha256HexClientSide(file);
    document.getElementById("vault-sha").value = hex;
    if (!document.getElementById("vault-uri").value) {
      document.getElementById("vault-uri").value = `vault://${document.getElementById("vault-kind").value}s/${file.name}`;
    }
    toast(`Client-side SHA-256 computed (${file.size} bytes, zero upload)`);
  };

  document.getElementById("btn-vault-reg").onclick = async () => {
    const log = document.getElementById("vault-log");
    try {
      const res = await api.post("/api/studio/vault-register", {
        asset_id: document.getElementById("vault-aid").value.trim(),
        kind: document.getElementById("vault-kind").value,
        vault_uri: document.getElementById("vault-uri").value.trim(),
        sha256: document.getElementById("vault-sha").value.trim(),
        bytes: Number(document.getElementById("vault-bytes").value),
      });
      log.textContent = JSON.stringify(res, null, 2); log.className = "status-log ok";
      toast("Registered zero-copy vault:// pointer");
      await reloadAll();
    } catch (err) {
      log.textContent = JSON.stringify(err.payload || err.message, null, 2); log.className = "status-log err";
    }
  };

  document.getElementById("btn-ent-save").onclick = async () => {
    if (!ent) return;
    const log = document.getElementById("ent-log");
    try {
      const stats = JSON.parse(document.getElementById("ent-stats").value || "{}");
      const matParams = JSON.parse(document.getElementById("ent-mat").value || "{}");
      const anims = document.getElementById("ent-anims").value.split(",").map((s) => s.trim()).filter(Boolean);
      const drules = document.getElementById("ent-drules").value.split(",").map((s) => s.trim()).filter(Boolean);
      const payload = {
        display_name: document.getElementById("ent-dname").value.trim(),
        stats,
        animation_refs: anims,
        destruction_rule_ids: drules,
        states: { [selectedSlot]: { material_params: matParams } },
      };
      const kindVal = document.getElementById("ent-kind").value;
      if (kindVal) payload.entity_kind = kindVal;
      const behVal = document.getElementById("ent-beh").value.trim();
      if (behVal) payload.behavior_id = behVal;
      await api.put(`/api/entities/${encodeURIComponent(ent.entity_id)}`, payload);
      log.textContent = "Saved & validated."; log.className = "status-log ok";
      toast(`Saved ${ent.entity_id}`);
      await reloadAll();
    } catch (err) {
      log.textContent = JSON.stringify(err.payload || err.message, null, 2); log.className = "status-log err";
    }
  };
}
