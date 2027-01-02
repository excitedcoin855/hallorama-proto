// Tab 7: Story Bible, Dialogue Trees, GAS Abilities, StateTree AI & Queue-of-One AI VRAM Broker Drawer.

import { api } from "./api.js";
import { store, toast } from "./state.js";

let subTab = "codex";

function sampleFor(kind) {
  if (kind === "codex") return { schema_type: "story_codex", schema_version: "2.0.0", codex_id: "codex_01", title: "Foundry Lore", category: "lore", entries: [{ entry_id: "e1", text: "## Basin Mist\nPowerCores stabilize the fog." }] };
  if (kind === "dialogue") return { schema_type: "dialogue_tree", schema_version: "2.0.0", tree_id: "dt_sample_01", start_node_id: "n1", nodes: [{ node_id: "n1", speaker: "Aria", text: "Ready to warp?", choices: [{ choice_id: "c1", label: "Yes", next_node_id: null }] }] };
  if (kind === "ability") return { schema_type: "ability", schema_version: "2.0.0", ability_id: "ab_arc_01", kind: "spell", display_name: "Arc Pulse", granted_tags: ["Ability.Spell.ArcBurst"], cost: { resource: "charge", amount: 15, cooldown_sec: 1.5 } };
  return { schema_type: "ai_behavior", schema_version: "2.0.0", behavior_id: "ai_patrol_01", archetype: "npc", initial_state: "patrol", states: [{ state_id: "patrol", transitions: [{ target_state: "suspicious", listen_signal: "SIG_D01_Noise" }] }, { state_id: "suspicious" }] };
}

const ROUTE_MAP = {
  codex: { path: "/api/story-codex", list: () => store.storyCodex, id: "codex_id" },
  dialogue: { path: "/api/dialogue-trees", list: () => store.dialogueTrees, id: "tree_id" },
  ability: { path: "/api/abilities", list: () => store.abilities, id: "ability_id" },
  ai: { path: "/api/ai-behaviors", list: () => store.aiBehaviors, id: "behavior_id" },
};

export function renderAuthoringTab(reloadAll) {
  const host = document.getElementById("tab-authoring");
  if (!host) return;
  const meta = ROUTE_MAP[subTab];
  const items = meta.list();

  const listHtml = items.length
    ? items.map((x) => `<div class="card"><strong>${x[meta.id]}</strong><pre class="muted" style="white-space:pre-wrap;margin:4px 0 0">${JSON.stringify(x, null, 2).slice(0, 260)}</pre></div>`).join("")
    : `<div class="muted">No ${subTab} documents yet — create one below.</div>`;

  const jobsHtml = store.aiJobs.length
    ? store.aiJobs.map((j) =>
        `<div class="card ${j.status === "failed" ? "err" : j.status === "completed" ? "ok" : j.status === "queued_waiting_for_ue_close" ? "warn" : ""}">` +
          `<div class="row" style="justify-content:space-between"><strong>${j.job_id} (${j.kind})</strong><span class="badge">${j.status}</span></div>` +
          `<div class="muted">${j.output_file || j.summary || j.warnings?.[0] || j.prompt}</div>` +
          (j.status === "queued" || j.status === "queued_waiting_for_ue_close" || j.status === "running"
            ? `<button class="danger" style="margin-top:4px" data-ai-cancel="${j.job_id}">Cancel</button>` : "") +
        `</div>`
      ).join("")
    : `<div class="muted">No AI jobs queued yet.</div>`;

  host.innerHTML =
    `<section class="panel">` +
      `<div class="subtabs">` +
        `<button class="nav-tab ${subTab === "codex" ? "active" : ""}" data-asub="codex">Story Codex</button>` +
        `<button class="nav-tab ${subTab === "dialogue" ? "active" : ""}" data-asub="dialogue">Dialogue Trees</button>` +
        `<button class="nav-tab ${subTab === "ability" ? "active" : ""}" data-asub="ability">GAS Abilities</button>` +
        `<button class="nav-tab ${subTab === "ai" ? "active" : ""}" data-asub="ai">StateTree AI</button>` +
      `</div>` +
      listHtml +
      `<h3>Create New ${subTab} JSON</h3>` +
      `<textarea id="auth-json" rows="12">${JSON.stringify(sampleFor(subTab), null, 2)}</textarea>` +
      `<button id="btn-auth-create" class="primary" style="margin-top:6px">Create &amp; Validate</button>` +
      `<pre id="auth-log" class="status-log">Ready.</pre>` +
    `</section>` +
    `<aside class="panel">` +
      `<h2>Local AI VRAM Job Broker (Queue-of-One)</h2>` +
      `<div class="card">` +
        `<div class="row" style="justify-content:space-between">` +
          `<span class="badge ${store.aiStatus.unreal_running ? "warn" : "ok"}">${store.aiStatus.unreal_running ? "UE RUNNING (GUARD ON)" : "GPU READY"}</span>` +
          `<span class="badge muted-bg">VRAM ${store.aiStatus.vram_budget_gb}GB | Queue ${store.aiStatus.queue_depth}</span>` +
        `</div>` +
        `<div class="grid-2" style="margin-top:6px">` +
          `<select id="ai-kind"><option value="story_json">story_json</option><option value="mesh_3d">mesh_3d</option><option value="texture">texture</option><option value="voice_tts">voice_tts</option><option value="music">music</option><option value="sfx">sfx</option></select>` +
          `<select id="ai-adapter"><option value="mock">mock (offline)</option><option value="llama_server">llama_server</option><option value="comfyui">comfyui</option><option value="qwen3_tts">qwen3_tts</option></select>` +
        `</div>` +
        `<input id="ai-prompt" type="text" placeholder="Describe asset or story beat..." style="margin-top:6px" />` +
        `<div class="row" style="margin-top:6px">` +
          `<button id="btn-ai-submit" class="primary">Queue Job → inbox/</button>` +
          `<button id="btn-ai-resume" class="secondary">Resume Waiting</button>` +
        `</div>` +
      `</div>` +
      `<h3>Job Queue</h3>` +
      jobsHtml +
    `</aside>`;

  host.querySelectorAll("[data-asub]").forEach((b) => { b.onclick = () => { subTab = b.dataset.asub; renderAuthoringTab(reloadAll); }; });

  document.getElementById("btn-auth-create").onclick = async () => {
    const log = document.getElementById("auth-log");
    try {
      const doc = JSON.parse(document.getElementById("auth-json").value);
      await api.post(meta.path, doc);
      log.textContent = "Created & validated."; log.className = "status-log ok";
      toast(`Created ${doc[meta.id]}`);
      await reloadAll();
    } catch (err) {
      log.textContent = JSON.stringify(err.payload || err.message, null, 2); log.className = "status-log err";
    }
  };

  document.getElementById("btn-ai-submit").onclick = async () => {
    try {
      const res = await api.post("/api/ai/jobs", {
        kind: document.getElementById("ai-kind").value,
        adapter: document.getElementById("ai-adapter").value,
        prompt: document.getElementById("ai-prompt").value.trim() || "Draft Hallorama beat",
        vram_heavy: true,
      });
      toast(`Queued ${res.job.job_id} (${res.job.status})`);
      await reloadAll();
    } catch (err) { toast(err.message, true); }
  };

  document.getElementById("btn-ai-resume").onclick = async () => {
    try { const r = await api.post("/api/ai/resume", {}); toast(`Resumed ${r.resumed_count} waiting job(s)`); await reloadAll(); }
    catch (err) { toast(err.message, true); }
  };

  host.querySelectorAll("[data-ai-cancel]").forEach((b) => {
    b.onclick = async () => {
      try { await api.post(`/api/ai/jobs/${encodeURIComponent(b.dataset.aiCancel)}/cancel`, {}); await reloadAll(); }
      catch (err) { toast(err.message, true); }
    };
  });
}
