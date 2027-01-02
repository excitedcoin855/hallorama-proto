// Tab 1: World Atlas & Butterfly Inspector + Quick Scaffold (/api/scaffold).

import { api } from "./api.js";
import { emit, evalDistrictFog, store, toast } from "./state.js";

const FOG_COLORS = {
  calm_mist: { fill: "#17324a", stroke: "#38bdf8", text: "#bae6fd" },
  storm_amber: { fill: "#422c0d", stroke: "#f59e0b", text: "#fde68a" },
  echo_corrupt: { fill: "#36184a", stroke: "#c084fc", text: "#f3e8ff" },
};

export function renderAtlasTab(reloadAll) {
  const host = document.getElementById("tab-atlas");
  if (!host) return;

  const dists = store.districts;
  const cx = 340, cy = 220, rx = 250, ry = 165;
  const pos = {};
  dists.forEach((d, i) => {
    const a = (2 * Math.PI * i) / Math.max(1, dists.length) - Math.PI / 2;
    pos[d.district_id] = { x: cx + Math.cos(a) * rx, y: cy + Math.sin(a) * ry };
  });

  const edgesSvg = [];
  const seen = new Set();
  for (const d of dists) {
    for (const c of d.connected_districts || []) {
      const key = [d.district_id, c].sort().join("-");
      if (seen.has(key) || !pos[d.district_id] || !pos[c]) continue;
      seen.add(key);
      const p1 = pos[d.district_id], p2 = pos[c];
      edgesSvg.push(`<line x1="${p1.x}" y1="${p1.y}" x2="${p2.x}" y2="${p2.y}" stroke="#2b4259" stroke-width="1.5" />`);
    }
  }

  // Signal Bus arcs across districts
  for (const bus of store.signals) {
    for (const sig of bus.signals || []) {
      if ((sig.emitters || []).length && (sig.listeners || []).length) {
        const fromD = dists.find((d) => sig.emitters.some((e) => e.includes(d.district_id)));
        const toD = dists.find((d) => sig.listeners.some((l) => l.includes(d.district_id)));
        if (fromD && toD && fromD.district_id !== toD.district_id && pos[fromD.district_id] && pos[toD.district_id]) {
          const p1 = pos[fromD.district_id], p2 = pos[toD.district_id];
          edgesSvg.push(`<path d="M${p1.x},${p1.y} Q${cx},${cy} ${p2.x},${p2.y}" fill="none" stroke="${sig.open_hook ? "#f59e0b" : "#22d3ee"}" stroke-width="1.5" stroke-dasharray="5,4" />`);
        }
      }
    }
  }

  const nodesSvg = dists.map((d) => {
    const p = pos[d.district_id];
    const mood = evalDistrictFog(d);
    const col = FOG_COLORS[mood] || FOG_COLORS.calm_mist;
    const lockTag = d.cartridge_id ? `🔒` : "";
    const hasHook = (store.chaosBadges[d.district_id] || []).some((b) => b.severity === "OPEN_HOOK");
    return (
      `<g data-district="${d.district_id}" style="cursor:pointer">` +
        `<circle cx="${p.x}" cy="${p.y}" r="24" fill="${col.fill}" stroke="${hasHook ? "#f59e0b" : col.stroke}" stroke-width="2" />` +
        `<text x="${p.x}" y="${p.y - 2}" text-anchor="middle" fill="${col.text}" font-size="11" font-weight="bold">${d.district_id}${lockTag}</text>` +
        `<text x="${p.x}" y="${p.y + 11}" text-anchor="middle" fill="#cbd5e1" font-size="8">${mood.split("_")[0]}</text>` +
      `</g>`
    );
  }).join("");

  const listHtml = dists.map((d) => {
    const mood = evalDistrictFog(d);
    const led = mood === "calm_mist" ? "cyan" : (mood === "storm_amber" ? "amber" : "red");
    const ov = (d.fog_overrides || []).length;
    return `<div class="card">` +
      `<div class="row" style="justify-content:space-between"><strong><span class="led ${led}"></span> ${d.district_id} — ${d.display_name}</strong><span class="badge">${mood}</span></div>` +
      `<div class="muted">Entities: ${(d.entities || []).length} | Fog rules: ${ov} | Links: ${(d.connected_districts || []).join(", ")}</div>` +
      `<div class="row" style="margin-top:4px"><span class="badge muted-bg">Co-Op: ${store.coopOwner}</span>` +
        `<button class="secondary" data-blast-dist="${d.district_id}">Blast Radius</button></div>` +
    `</div>`;
  }).join("");

  host.innerHTML =
    `<section class="panel">` +
      `<div class="row" style="justify-content:space-between;margin-bottom:8px">` +
        `<h2>World Atlas &amp; Butterfly Inspector (${dists.length} Districts)</h2>` +
        `<span class="muted">Flip WorldState above to preview fog cascades live</span>` +
      `</div>` +
      `<svg class="svg-stage" viewBox="0 0 680 440">${edgesSvg.join("")}${nodesSvg}</svg>` +
      `<h3>Quick Scaffold (<code>POST /api/scaffold</code>)</h3>` +
      `<div class="card">` +
        `<div class="row">` +
          `<select id="atlas-scaffold-kind">` +
            `<option value="entity">entity</option>` +
            `<option value="mission">mission</option>` +
            `<option value="cutscene">cutscene</option>` +
            `<option value="district">district</option>` +
          `</select>` +
          `<input id="atlas-scaffold-params" type="text" style="flex:1" placeholder='{"id":"D04.Beacon.01","name":"Beacon","district":"D04"}' />` +
          `<button id="btn-atlas-scaffold" class="primary">Validate &amp; Create</button>` +
        `</div>` +
        `<pre id="atlas-scaffold-log" class="status-log">Ready.</pre>` +
      `</div>` +
      `<h3>+ Blank District (<code>POST /api/cartridges/districts</code>)</h3>` +
      `<div class="card">` +
        `<div class="row">` +
          `<input id="blank-dist-id" type="text" placeholder="e.g. Q02" style="width:90px" />` +
          `<input id="blank-dist-name" type="text" placeholder="District Display Name" style="flex:1" />` +
          `<select id="blank-dist-mood"><option value="calm_mist">calm_mist</option><option value="storm_amber">storm_amber</option><option value="echo_corrupt">echo_corrupt</option></select>` +
          `<button id="btn-blank-dist" class="secondary">Add Blank District</button>` +
        `</div>` +
      `</div>` +
    `</section>` +
    `<aside class="panel"><h2>District Fog Cascades</h2>${listHtml}</aside>`;

  host.querySelectorAll("[data-blast-dist]").forEach((btn) => {
    btn.onclick = async () => {
      try {
        const res = await api.get(`/api/studio/impact/district/${encodeURIComponent(btn.dataset.blastDist)}`);
        store.blastRadius = { ref_id: btn.dataset.blastDist, hits: new Set(res.references.map((r) => r.doc_id)), raw: res };
        emit("blast");
        toast(`Blast Radius (${btn.dataset.blastDist}): ${res.total_refs} references found`);
      } catch (err) {
        toast(err.message, true);
      }
    };
  });

  const btnScaf = document.getElementById("btn-atlas-scaffold");
  const btnBlankDist = document.getElementById("btn-blank-dist");
  if (btnBlankDist) {
    btnBlankDist.onclick = async () => {
      const did = document.getElementById("blank-dist-id").value.trim().toUpperCase();
      const dname = document.getElementById("blank-dist-name").value.trim() || `District ${did}`;
      const mood = document.getElementById("blank-dist-mood").value;
      try {
        await api.post("/api/cartridges/districts", { district_id: did, display_name: dname, fog_mood: mood });
        toast(`Created blank district ${did}`);
        await reloadAll();
      } catch (err) {
        toast(err.message, true);
      }
    };
  }
  if (btnScaf) {
    btnScaf.onclick = async () => {
      const log = document.getElementById("atlas-scaffold-log");
      let params;
      try { params = JSON.parse(document.getElementById("atlas-scaffold-params").value || "{}"); }
      catch (e) { log.textContent = `JSON error: ${e.message}`; log.className = "status-log err"; return; }
      try {
        const res = await api.post("/api/scaffold", { kind: document.getElementById("atlas-scaffold-kind").value, params });
        log.textContent = JSON.stringify(res, null, 2);
        log.className = "status-log ok";
        toast("Scaffold created & validated");
        await reloadAll();
      } catch (err) {
        log.textContent = JSON.stringify(err.payload || err.message, null, 2);
        log.className = "status-log err";
      }
    };
  }
}
