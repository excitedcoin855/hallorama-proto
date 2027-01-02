// Entry point for Hallorama Studio v3 (native offline ES modules, zero CDN dependencies).

import { api } from "./api.js";
import { emit, store, subscribe, toast } from "./state.js";
import { renderSimBar } from "./sim_bar.js";
import { renderAtlasTab } from "./tab_atlas.js";
import { renderCanvasTab } from "./tab_canvas.js";
import { renderCutsceneTab } from "./tab_cutscene.js";
import { renderDestructionTab } from "./tab_destruction.js";
import { renderEntitiesTab } from "./tab_entities.js";
import { renderPlacementTab } from "./tab_placement_anim.js";
import { renderAuthoringTab } from "./tab_authoring.js";

function syncSimDefaultsFromWorldVars(wv) {
  const next = {};
  for (const [k, def] of Object.entries(wv?.variables || {})) {
    next[k] = Number(def?.default_value ?? 0);
  }
  for (const [k, def] of Object.entries(wv?.dynamic_variables || {})) {
    next[k] = Number(def?.default_value ?? 0);
  }
  store.simState = next;
  store.simSubMissions = {};
}

async function reloadAll(resetSim = false) {
  const [
    carts,
    wv, ent, dist, msn, cs, inb,
    graphs, sigs, pboxes, anims, drules, codex, dtrees, abs, aib, gates, manifest,
    aiStat, aiJobs,
  ] = await Promise.all([
    api.get("/api/cartridges"),
    api.get("/api/world-vars"),
    api.get("/api/entities"),
    api.get("/api/districts"),
    api.get("/api/missions"),
    api.get("/api/cutscenes"),
    api.get("/api/inbox"),
    api.get("/api/studio-graphs"),
    api.get("/api/signals"),
    api.get("/api/placement-boxes"),
    api.get("/api/animation-sequences"),
    api.get("/api/destruction-rules"),
    api.get("/api/story-codex"),
    api.get("/api/dialogue-trees"),
    api.get("/api/abilities"),
    api.get("/api/ai-behaviors"),
    api.get("/api/completion-gates"),
    api.get("/api/assets-manifest"),
    api.get("/api/ai/status"),
    api.get("/api/ai/jobs"),
  ]);

  store.activeCartridge = carts.active_cartridge || "demo_vertical_slice";
  store.cartridges = carts.cartridges || [];
  const sel = document.getElementById("cartridge-select");
  if (sel) {
    sel.innerHTML = store.cartridges
      .map((c) => `<option value="${c.cartridge_id}" ${c.cartridge_id === store.activeCartridge ? "selected" : ""}>${c.display_name}</option>`)
      .join("");
  }

  store.worldVarsDef = wv;
  if (resetSim) syncSimDefaultsFromWorldVars(wv);
  store.entities = ent.entities || [];
  store.validationOk = !!ent.validation_ok;
  store.districts = dist.districts || [];
  store.missions = msn.missions || [];
  store.cutscenes = cs.cutscenes || [];
  store.inbox = inb.files || [];
  store.studioGraphs = graphs.studio_graphs || [];
  store.signals = sigs.signals || [];
  store.placementBoxes = pboxes.placement_boxes || [];
  store.animationSequences = anims.animation_sequences || [];
  store.destructionRules = drules.destruction_rules || [];
  store.storyCodex = codex.story_codex || [];
  store.dialogueTrees = dtrees.dialogue_trees || [];
  store.abilities = abs.abilities || [];
  store.aiBehaviors = aib.ai_behaviors || [];
  store.completionGates = gates.completion_gates || [];
  store.assetsManifest = manifest;
  store.aiStatus = aiStat;
  store.aiJobs = aiJobs.jobs || [];

  const badge = document.getElementById("validation-badge");
  if (badge) {
    badge.textContent = store.validationOk ? "SCHEMA v2 OK" : "VALIDATION ERROR";
    badge.className = store.validationOk ? "badge ok" : "badge err";
  }
  const aiPill = document.getElementById("ai-status-pill");
  if (aiPill) {
    aiPill.textContent = `VRAM ${aiStat.vram_budget_gb}GB | Q:${aiStat.queue_depth}${aiStat.unreal_running ? " [UE]" : ""}`;
    aiPill.className = aiStat.unreal_running ? "badge warn" : "badge muted-bg";
  }
  emit("data");
}

function renderActiveTab() {
  renderSimBar();
  switch (store.activeTab) {
    case "atlas": renderAtlasTab(reloadAll); break;
    case "canvas": renderCanvasTab(reloadAll); break;
    case "cutscenes": renderCutsceneTab(reloadAll); break;
    case "destruction": renderDestructionTab(reloadAll); break;
    case "entities": renderEntitiesTab(reloadAll); break;
    case "placement": renderPlacementTab(reloadAll); break;
    case "authoring": renderAuthoringTab(reloadAll); break;
  }
}

document.querySelectorAll(".nav-tab").forEach((btn) => {
  btn.onclick = () => {
    store.activeTab = btn.dataset.tab;
    document.querySelectorAll(".nav-tab").forEach((b) => b.classList.toggle("active", b === btn));
    document.querySelectorAll(".tab-view").forEach((v) => v.classList.toggle("active", v.id === `tab-${store.activeTab}`));
    renderActiveTab();
  };
});

const cartSelect = document.getElementById("cartridge-select");
if (cartSelect) {
  cartSelect.onchange = async () => {
    try {
      await api.post("/api/cartridges/select", { cartridge_id: cartSelect.value });
      toast(`Switched cartridge -> ${cartSelect.value}`);
      await reloadAll(true);
    } catch (err) {
      toast(err.message, true);
    }
  };
}

const btnNewCart = document.getElementById("btn-new-cartridge");
if (btnNewCart) {
  btnNewCart.onclick = async () => {
    const cid = window.prompt("New cartridge_id (lowercase snake_case, e.g. my_world):");
    if (!cid) return;
    const name = window.prompt("Display name:", cid.replace(/_/g, " ").replace(/\b\w/g, (m) => m.toUpperCase()));
    if (!name) return;
    const starter = window.prompt("Starter district ID (e.g. Q01, A01):", "A01") || "A01";
    try {
      await api.post("/api/cartridges", { cartridge_id: cid.trim(), display_name: name.trim(), starter_district: starter.trim().toUpperCase(), activate: true });
      toast(`Created & activated cartridge '${cid.trim()}'`);
      await reloadAll(true);
    } catch (err) {
      toast(err.message, true);
    }
  };
}

const btnBuildPlay = document.getElementById("btn-build-play");
if (btnBuildPlay) {
  btnBuildPlay.onclick = async () => {
    toast(`Running Build & Play preflight for '${store.activeCartridge}'...`);
    try {
      const res = await api.post("/api/studio/build-and-play", { dry_run: true });
      toast(`Build & Play (${res.mode}): ${res.stages.length} stage(s) ready for ${res.districts.join(", ")}`);
    } catch (err) {
      toast(err.message, true);
    }
  };
}

document.getElementById("btn-sync-ue").onclick = async () => {
  toast("Running headless UE entity sync...");
  try {
    const res = await api.post("/api/sync-ue", {});
    toast(`UE sync ok: ${res.report?.synced_count ?? 0} synced`);
  } catch (err) {
    toast(err.message, true);
  }
};

subscribe(() => renderActiveTab());
reloadAll().catch((err) => toast(`Bootstrap error: ${err.message}`, true));
setInterval(async () => {
  try {
    store.aiStatus = await api.get("/api/ai/status");
    const aiPill = document.getElementById("ai-status-pill");
    if (aiPill) {
      aiPill.textContent = `VRAM ${store.aiStatus.vram_budget_gb}GB | Q:${store.aiStatus.queue_depth}${store.aiStatus.unreal_running ? " [UE]" : ""}`;
      aiPill.className = store.aiStatus.unreal_running ? "badge warn" : "badge muted-bg";
    }
  } catch { /* ignore background poll errors */ }
}, 5000);
