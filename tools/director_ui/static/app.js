const state = {
  entities: [],
  selectedId: null,
  selectedSlot: "Intact_0",
};

function logStatus(msg, isError = false) {
  const el = document.getElementById("status-log");
  el.textContent = msg;
  el.className = isError ? "status-log err" : "status-log ok";
}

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
      renderSelected();
    };
    list.appendChild(li);
  }
}

function renderSelected() {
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
  renderSelected();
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
    renderSelected();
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
  logStatus(rOk(res) ? "Saved & validated." : JSON.stringify(body, null, 2), !res.ok);
  if (res.ok) await loadEntities();
};

function rOk(res) {
  return res.ok;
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

loadEntities();
loadInbox();
