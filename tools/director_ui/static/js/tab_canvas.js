// Tab 2: Main Gameplay Menu — LED Box & Wire Canvas (pan/zoom/drag/save).

import { api } from "./api.js";
import { emit, evalCond, store, toast } from "./state.js";

let activeGraphId = null;
let view = { x: 20, y: 20, scale: 1 };
let localGraph = null;
let collapsedGroups = new Set();

function buildVirtualDefaultGraph() {
  const nodes = [];
  const edges = [];
  let x = 40;
  for (const m of store.missions) {
    nodes.push({ node_id: m.mission_id, ref_type: "mission", ref_id: m.mission_id, x, y: 80, label: m.title, owner_dev: "Dev A" });
    for (const [i, sm] of (m.sub_missions || []).entries()) {
      const sid = sm.sub_id || `sub_${i}`;
      nodes.push({ node_id: sid, ref_type: "sub_mission", ref_id: sid, x: x + 20, y: 190 + i * 90, label: sm.title, group_id: `grp_${m.mission_id}`, owner_dev: "Dev B" });
      edges.push({ from_node: m.mission_id, from_port: "sub", to_node: sid, to_port: "in", label: "optional" });
    }
    x += 260;
  }
  for (const [i, bus] of store.signals.entries()) {
    for (const [j, sig] of (bus.signals || []).entries()) {
      nodes.push({ node_id: sig.signal_id, ref_type: "signal", ref_id: sig.signal_id, x: 40 + (i + j) * 230, y: 310, label: sig.open_hook ? `${sig.signal_id} [OPEN_HOOK]` : sig.signal_id, owner_dev: store.coopOwner });
    }
  }
  for (const g of store.completionGates) {
    nodes.push({ node_id: g.gate_id, ref_type: "completion_gate", ref_id: g.gate_id, x: 560, y: 80, label: `GATE: ${g.title}`, owner_dev: "Solo" });
  }
  if (!nodes.length) {
    nodes.push({ node_id: "n_d01_core", ref_type: "entity", ref_id: "D01.PowerCore.01", x: 60, y: 100, label: "D01 PowerCore", owner_dev: "Dev A" });
    nodes.push({ node_id: "n_d12_aria", ref_type: "entity", ref_id: "D12.AriaRescue", x: 340, y: 100, label: "D12 AriaRescue", owner_dev: "Dev B" });
    edges.push({ from_node: "n_d01_core", from_port: "AB=2", to_node: "n_d12_aria", to_port: "start_Tm", label: "starts T_m" });
  }
  return {
    schema_type: "studio_graph",
    schema_version: "2.0.0",
    graph_id: "graph_main_menu",
    graph_kind: "mission_wires",
    nodes,
    edges,
    trigger_circles: [],
    time_sync_edges: [],
  };
}

function ledForNode(n) {
  const badges = store.chaosBadges[n.ref_id] || [];
  if (badges.some((b) => b.severity === "SOFTLOCK" || b.severity === "ERROR")) return "red";
  if (badges.some((b) => b.severity === "OPEN_HOOK")) return "amber";
  if (n.ref_type === "signal") return "cyan";
  if (n.ref_type === "sub_mission") return store.simSubMissions[n.ref_id] ? "green" : "grey";
  if (n.ref_type === "mission") {
    const m = store.missions.find((mm) => mm.mission_id === n.ref_id);
    if (m && (m.outcomes || []).some((o) => (o.conditions || []).every((c) => evalCond(c)))) return "green";
  }
  if (n.ref_type === "entity") {
    const e = store.entities.find((ee) => ee.entity_id === n.ref_id);
    if (e && e.world_var) return (store.simState[e.world_var] ?? 0) === 0 ? "grey" : "green";
  }
  return "cyan";
}

export function renderCanvasTab(reloadAll) {
  const host = document.getElementById("tab-canvas");
  if (!host) return;

  if (!localGraph) {
    if (store.studioGraphs.length) {
      activeGraphId = activeGraphId || store.studioGraphs[0].graph_id;
      localGraph = JSON.parse(JSON.stringify(store.studioGraphs.find((g) => g.graph_id === activeGraphId) || store.studioGraphs[0]));
    } else {
      localGraph = buildVirtualDefaultGraph();
      activeGraphId = localGraph.graph_id;
    }
  }

  const graphOpts = store.studioGraphs.map((g) => `<option value="${g.graph_id}" ${g.graph_id === activeGraphId ? "selected" : ""}>${g.graph_id} (${g.graph_kind})</option>`).join("");
  const visibleNodes = (localGraph.nodes || []).filter((n) => !(n.group_id && collapsedGroups.has(n.group_id)));
  const nodeMap = Object.fromEntries(visibleNodes.map((n) => [n.node_id, n]));

  const edgesSvg = (localGraph.edges || []).map((e) => {
    const a = nodeMap[e.from_node], b = nodeMap[e.to_node];
    if (!a || !b) return "";
    const x1 = a.x + 170, y1 = a.y + 28, x2 = b.x, y2 = b.y + 28;
    const mx = (x1 + x2) / 2;
    const color = e.signal_id ? "#22d3ee" : "#4b749f";
    return `<path d="M${x1},${y1} C${mx},${y1} ${mx},${y2} ${x2},${y2}" fill="none" stroke="${color}" stroke-width="2" />` +
      (e.label ? `<text x="${mx}" y="${(y1 + y2) / 2 - 4}" fill="#9db4cc" font-size="9" text-anchor="middle">${e.label}</text>` : "");
  }).join("");

  const nodesHtml = visibleNodes.map((n) => {
    const led = ledForNode(n);
    const isBlast = store.blastRadius && (store.blastRadius.hits.has(n.ref_id) || store.blastRadius.ref_id === n.ref_id);
    const badges = store.chaosBadges[n.ref_id] || [];
    const cls = [
      "canvas-node",
      isBlast ? "blast" : "",
      badges.some((b) => b.severity === "SOFTLOCK") ? "has-softlock" : "",
      badges.some((b) => b.severity === "OPEN_HOOK") ? "has-hook" : "",
    ].join(" ");
    return (
      `<div class="${cls}" data-node-id="${n.node_id}" style="left:${n.x}px;top:${n.y}px">` +
        `<div class="canvas-node-head"><span><span class="led ${led}"></span> ${n.label || n.ref_id}</span><span class="badge muted-bg">${n.ref_type}</span></div>` +
        `<div class="canvas-node-sub">${n.ref_id} | ${n.owner_dev || store.coopOwner}</div>` +
        `<div class="row" style="margin-top:4px">` +
          `<button class="secondary" style="padding:2px 6px;font-size:9px" data-node-blast="${n.ref_id}" data-node-type="${n.ref_type}">Blast</button>` +
          (n.group_id ? `<button class="secondary" style="padding:2px 6px;font-size:9px" data-toggle-grp="${n.group_id}">Collapse</button>` : "") +
        `</div>` +
      `</div>`
    );
  }).join("");

  const groups = [...new Set((localGraph.nodes || []).map((n) => n.group_id).filter(Boolean))];
  const groupBtns = groups.map((g) => `<button class="secondary" data-uncollapse="${g}">${collapsedGroups.has(g) ? `Expand ${g}` : `Collapse ${g}`}</button>`).join("");

  host.innerHTML =
    `<section class="panel" style="display:flex;flex-direction:column;gap:8px">` +
      `<div class="row" style="justify-content:space-between">` +
        `<div class="row">` +
          `<h2>LED Box &amp; Wire Canvas</h2>` +
          `<select id="canvas-graph-sel">${graphOpts || `<option value="${localGraph.graph_id}">${localGraph.graph_id} (draft)</option>`}</select>` +
          groupBtns +
          (store.blastRadius ? `<button id="btn-clear-blast" class="secondary">Clear Blast (${store.blastRadius.ref_id})</button>` : "") +
        `</div>` +
        `<div class="row">` +
          `<button id="btn-canvas-zoom-out" class="secondary">-</button>` +
          `<button id="btn-canvas-zoom-in" class="secondary">+</button>` +
          `<button id="btn-canvas-add-node" class="secondary">+ Portal Node</button>` +
          `<button id="btn-canvas-save" class="primary">Save Graph</button>` +
        `</div>` +
      `</div>` +
      `<div id="canvas-wrap" class="canvas-wrap">` +
        `<div id="canvas-stage" style="position:absolute;left:0;top:0;width:2400px;height:1400px;transform:translate(${view.x}px,${view.y}px) scale(${view.scale});transform-origin:0 0">` +
          `<svg width="2400" height="1400" style="position:absolute;left:0;top:0;pointer-events:none">${edgesSvg}</svg>` +
          nodesHtml +
        `</div>` +
      `</div>` +
    `</section>`;

  const wrap = document.getElementById("canvas-wrap");
  let dragNode = null, dragPan = null;
  wrap.onmousedown = (e) => {
    if (e.target.closest("button") || e.target.closest("select")) return;
    const nodeEl = e.target.closest(".canvas-node");
    if (nodeEl) {
      const n = localGraph.nodes.find((nn) => nn.node_id === nodeEl.dataset.nodeId);
      if (n) dragNode = { n, sx: e.clientX, sy: e.clientY, ox: n.x, oy: n.y, el: nodeEl };
    } else {
      dragPan = { sx: e.clientX, sy: e.clientY, ox: view.x, oy: view.y };
    }
  };
  window.onmousemove = (e) => {
    if (dragNode) {
      dragNode.n.x = Math.round(dragNode.ox + (e.clientX - dragNode.sx) / view.scale);
      dragNode.n.y = Math.round(dragNode.oy + (e.clientY - dragNode.sy) / view.scale);
      dragNode.el.style.left = `${dragNode.n.x}px`;
      dragNode.el.style.top = `${dragNode.n.y}px`;
    } else if (dragPan) {
      view.x = dragPan.ox + (e.clientX - dragPan.sx);
      view.y = dragPan.oy + (e.clientY - dragPan.sy);
      const st = document.getElementById("canvas-stage");
      if (st) st.style.transform = `translate(${view.x}px,${view.y}px) scale(${view.scale})`;
    }
  };
  window.onmouseup = () => { if (dragNode) { dragNode = null; renderCanvasTab(reloadAll); } dragPan = null; };

  document.getElementById("btn-canvas-zoom-in").onclick = () => { view.scale = Math.min(2, view.scale + 0.15); renderCanvasTab(reloadAll); };
  document.getElementById("btn-canvas-zoom-out").onclick = () => { view.scale = Math.max(0.45, view.scale - 0.15); renderCanvasTab(reloadAll); };
  document.getElementById("btn-canvas-add-node").onclick = () => {
    const id = `sig_portal_${Date.now().toString().slice(-4)}`;
    localGraph.nodes.push({ node_id: id, ref_type: "signal", ref_id: `SIG_Custom_${id.slice(-4)}`, x: 180, y: 180, label: `Portal ${id.slice(-4)}`, owner_dev: store.coopOwner });
    renderCanvasTab(reloadAll);
  };
  const clr = document.getElementById("btn-clear-blast");
  if (clr) clr.onclick = () => { store.blastRadius = null; emit("blast"); };

  document.getElementById("canvas-graph-sel").onchange = (e) => {
    activeGraphId = e.target.value;
    const found = store.studioGraphs.find((g) => g.graph_id === activeGraphId);
    if (found) localGraph = JSON.parse(JSON.stringify(found));
    renderCanvasTab(reloadAll);
  };

  host.querySelectorAll("[data-toggle-grp], [data-uncollapse]").forEach((b) => {
    b.onclick = () => {
      const g = b.dataset.toggleGrp || b.dataset.uncollapse;
      if (collapsedGroups.has(g)) collapsedGroups.delete(g); else collapsedGroups.add(g);
      renderCanvasTab(reloadAll);
    };
  });

  host.querySelectorAll("[data-node-blast]").forEach((b) => {
    b.onclick = async () => {
      const t = ["entity", "district", "mission", "cutscene", "signal", "ability", "ai_behavior", "destruction_rule", "animation_sequence", "placement_box", "dialogue_tree", "asset"].includes(b.dataset.nodeType)
        ? b.dataset.nodeType : "entity";
      try {
        const res = await api.get(`/api/studio/impact/${t}/${encodeURIComponent(b.dataset.nodeBlast)}`);
        store.blastRadius = { ref_id: b.dataset.nodeBlast, hits: new Set(res.references.map((r) => r.doc_id)), raw: res };
        emit("blast");
        toast(`Blast Radius (${b.dataset.nodeBlast}): ${res.total_refs} hit(s)`);
      } catch (err) { toast(err.message, true); }
    };
  });

  document.getElementById("btn-canvas-save").onclick = async () => {
    try {
      const exists = store.studioGraphs.some((g) => g.graph_id === localGraph.graph_id);
      if (exists) await api.put(`/api/studio-graphs/${encodeURIComponent(localGraph.graph_id)}`, localGraph);
      else await api.post("/api/studio-graphs", localGraph);
      toast(`Saved graph ${localGraph.graph_id}`);
      await reloadAll();
    } catch (err) { toast(err.message, true); }
  };
}
