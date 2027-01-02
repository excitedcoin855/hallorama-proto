// Central reactive pub/sub store for Hallorama Studio v3.

const listeners = new Set();

export const store = {
  activeTab: "atlas",
  coopOwner: "Dev A",
  activeCartridge: "demo_vertical_slice",
  cartridges: [],
  swavasistaSpawnResult: null,
  worldVarsDef: { variables: {}, dynamic_variables: {} },
  simState: { AB: 0, AC: 0, LA: 0, SV: 0 },
  simSubMissions: {},
  anchors: JSON.parse(localStorage.getItem("hallorama_studio_anchors") || "[]"),

  validationOk: true,
  entities: [],
  districts: [],
  missions: [],
  cutscenes: [],
  inbox: [],
  studioGraphs: [],
  signals: [],
  placementBoxes: [],
  animationSequences: [],
  destructionRules: [],
  storyCodex: [],
  dialogueTrees: [],
  abilities: [],
  aiBehaviors: [],
  completionGates: [],
  assetsManifest: { assets: [] },

  aiStatus: { vram_budget_gb: 12, queue_depth: 0, unreal_running: false },
  aiJobs: [],

  blastRadius: null, // { ref_id, hits: Set<string>, raw }
  chaosBadges: {},   // { [ref_id]: [{severity, message}] }
  lastChaos: null,
};

export function emit(topic = "all") {
  for (const fn of listeners) {
    try { fn(topic); } catch (err) { console.error("store listener error:", err); }
  }
}

export function subscribe(fn) {
  listeners.add(fn);
  return () => listeners.delete(fn);
}

export function toast(msg, isError = false) {
  const el = document.getElementById("global-toast");
  if (!el) return;
  el.textContent = msg;
  el.className = isError ? "toast err" : "toast";
  el.hidden = false;
  clearTimeout(toast._t);
  toast._t = setTimeout(() => { el.hidden = true; }, 3200);
}

export function evalCond(cond, simState = store.simState) {
  if (!cond) return true;
  const cur = Number(simState[cond.var] ?? 0);
  const val = Number(cond.value ?? 0);
  switch (cond.op) {
    case "==": return cur === val;
    case "!=": return cur !== val;
    case ">=": return cur >= val;
    case "<=": return cur <= val;
    case ">": return cur > val;
    case "<": return cur < val;
    default: return false;
  }
}

export function evalDistrictFog(district, simState = store.simState) {
  let mood = district.fog_mood || "calm_mist";
  for (const ov of district.fog_overrides || []) {
    if (evalCond(ov.condition, simState)) mood = ov.fog_mood;
  }
  return mood;
}

export function saveSimAnchor(label) {
  const snap = {
    id: `anc_${Date.now()}`,
    label: label || `Anchor ${store.anchors.length + 1}`,
    simState: { ...store.simState },
    simSubMissions: { ...store.simSubMissions },
  };
  store.anchors.push(snap);
  localStorage.setItem("hallorama_studio_anchors", JSON.stringify(store.anchors.slice(-8)));
  emit("sim");
  toast(`Saved Decision Anchor: ${snap.label}`);
}

export function restoreSimAnchor(id) {
  const snap = store.anchors.find((a) => a.id === id);
  if (!snap) return;
  store.simState = { ...snap.simState };
  store.simSubMissions = { ...snap.simSubMissions };
  emit("sim");
  toast(`Restored Anchor: ${snap.label}`);
}
