"use strict";
// XEM Engine editor front-end. Talks to the engine only through /rpc tools
// (the same validated interface the CLI and external agents use).

const $ = (id) => document.getElementById(id);
let selectedEntity = null; // "entity_N"
let playing = false;
let frameTimer = null;
let telemetryTimer = null;

function setStatus(msg, isError) {
  const el = $("status");
  el.textContent = msg;
  el.style.color = isError ? "#ff9c9c" : "";
}

async function rpc(tool, params) {
  const res = await fetch("/rpc", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({ tool, params: params || {} }),
  });
  const data = await res.json();
  return data;
}

function showOutput(el, data) {
  el.textContent = JSON.stringify(data, null, 2);
  el.classList.toggle("err", data && data.success === false);
}

function refreshFrame() {
  $("frame").src = "/frame.png?t=" + Date.now();
}

async function loadProjectInfo() {
  const r = await rpc("project.inspect");
  if (r.success) {
    $("projectName").textContent = r.name || "XEM Engine";
    const lines = [
      "project: " + (r.name || "?"),
      "scene: " + (r.active_scene || "?"),
      "entities: " + (r.entity_count ?? "?"),
      "scenes: " + ((r.scenes || []).map((s) => s.name).join(", ") || "—"),
      "scripts: " + ((r.scripts || []).length),
      "assets: " + ((r.assets || []).length),
      "platform: " + (r.platform || "?"),
    ];
    $("projectInfo").textContent = lines.join("\n");
    document.title = "XEM Editor — " + (r.name || "XEM Engine");
  }
}

async function loadHierarchy() {
  const r = await rpc("scene.inspect");
  const box = $("hierarchy");
  box.innerHTML = "";
  if (!r.success) {
    box.textContent = r.message || "failed to load scene";
    return;
  }
  $("entityCount").textContent = (r.entities || []).length + " entities";
  const byId = new Map();
  for (const e of r.entities || []) byId.set(e.id, e);
  const depthOf = (e) => {
    let d = 0, cur = e, guard = 0;
    while (cur && cur.parent && guard++ < 64) { d++; cur = byId.get(cur.parent); }
    return d;
  };
  const sorted = [...(r.entities || [])].sort((a, b) => depthOf(a) - depthOf(b) || a.id - b.id);
  for (const e of sorted) {
    const row = document.createElement("div");
    row.className = "hier-row" + (selectedEntity === e.entity_id ? " selected" : "");
    row.style.paddingLeft = 6 + depthOf(e) * 14 + "px";
    row.innerHTML = "";
    const name = document.createElement("span");
    name.textContent = e.name || "(unnamed)";
    const id = document.createElement("span");
    id.className = "id";
    id.textContent = "  " + e.entity_id;
    row.append(name, id);
    row.title = Object.keys(e.components || {}).join(", ");
    row.onclick = () => selectEntity(e.entity_id);
    box.appendChild(row);
  }
}

function parseValue(raw) {
  const t = raw.trim();
  if (t === "true") return true;
  if (t === "false") return false;
  try {
    const v = JSON.parse(t);
    return v;
  } catch (_) {
    const n = Number(t);
    return Number.isFinite(n) && t !== "" ? n : t;
  }
}

async function selectEntity(entityId) {
  selectedEntity = entityId;
  loadHierarchy();
  const r = await rpc("entity.inspect", { entity_id: entityId });
  const box = $("inspector");
  box.innerHTML = "";
  if (!r.success) {
    box.textContent = r.message || "failed";
    return;
  }
  const head = document.createElement("div");
  head.innerHTML = "<b></b> <span style='color:var(--muted)'></span>";
  head.querySelector("b").textContent = r.name || "(unnamed)";
  head.querySelector("span").textContent = r.entity_id;
  box.appendChild(head);

  const comps = r.components || {};
  for (const [type, data] of Object.entries(comps)) {
    const card = document.createElement("div");
    card.className = "comp-card";
    const cHead = document.createElement("div");
    cHead.className = "comp-head";
    const title = document.createElement("span");
    title.textContent = type;
    const rm = document.createElement("button");
    rm.textContent = "remove";
    rm.onclick = async () => {
      const res = await rpc("component.remove", { entity_id: entityId, component: type });
      setStatus(res.success ? "Removed " + type : res.message, !res.success);
      if (res.success) { selectEntity(entityId); loadHierarchy(); }
    };
    cHead.append(title, rm);
    card.appendChild(cHead);

    const props = {};
    for (const [key, value] of Object.entries(data || {})) {
      const row = document.createElement("div");
      row.className = "prop-row";
      const lab = document.createElement("label");
      lab.textContent = key;
      const input = document.createElement("input");
      input.value = typeof value === "object" ? JSON.stringify(value) : String(value);
      input.dataset.key = key;
      input.title = "JSON value (arrays/objects as JSON)";
      row.append(lab, input);
      card.appendChild(row);
      props[key] = input;
    }
    const apply = document.createElement("button");
    apply.textContent = "Apply " + type;
    apply.style.margin = "6px 10px 10px";
    apply.className = "primary";
    apply.onclick = async () => {
      const updates = {};
      for (const [key, input] of Object.entries(props)) updates[key] = parseValue(input.value);
      const res = await rpc("component.update", {
        entity_id: entityId, component: type, properties: updates,
      });
      setStatus(res.success ? "Updated " + type + " on " + (r.name || entityId) : res.message, !res.success);
      if (res.success) { selectEntity(entityId); refreshFrame(); }
      else showOutput($("agentOutput"), res);
    };
    card.appendChild(apply);
    box.appendChild(card);
  }
}

async function loadComponentSelect() {
  const r = await rpc("component.registry");
  const sel = $("componentSelect");
  sel.innerHTML = "";
  if (r.success) {
    for (const c of r.components || []) {
      const opt = document.createElement("option");
      opt.value = c.name;
      opt.textContent = c.name;
      sel.appendChild(opt);
    }
  }
}

function setPlaying(on) {
  playing = on;
  $("btnPlay").disabled = on;
  $("btnStop").disabled = !on;
  $("playState").textContent = on ? "● playing" : "edit mode";
  $("playState").classList.toggle("playing", on);
  if (frameTimer) { clearInterval(frameTimer); frameTimer = null; }
  if (telemetryTimer) { clearInterval(telemetryTimer); telemetryTimer = null; }
  if (on) {
    frameTimer = setInterval(refreshFrame, 140);
    telemetryTimer = setInterval(updateTelemetry, 1000);
    updateTelemetry();
  }
  refreshFrame();
}

async function updateTelemetry() {
  const r = await rpc("game.telemetry");
  if (r.success) {
    $("telemetry").textContent = [
      "fps " + (r.fps || 0).toFixed(1),
      "frame " + r.frame + "  t=" + (r.time || 0).toFixed(1) + "s",
      "draw calls " + r.draw_calls + "  tris " + r.triangles,
      "entities " + r.entities + "  particles " + r.particles,
      "physics bodies " + r.physics_bodies + "  contacts " + r.contacts,
      "lua " + (r.lua_memory_kb || 0) + " KB  voices " + r.audio_voices,
      "frame ms avg " + (r.frame_ms_avg || 0).toFixed(2) + " max " + (r.frame_ms_max || 0).toFixed(2),
      "state " + r.state,
    ].join("\n");
    $("stats").textContent = "draw " + r.draw_calls + " · tris " + r.triangles + " · " + (r.fps || 0).toFixed(0) + " fps";
  }
}

// Tabs
document.querySelectorAll(".tab").forEach((tab) => {
  tab.onclick = () => {
    document.querySelectorAll(".tab").forEach((t) => t.classList.toggle("active", t === tab));
    document.querySelectorAll(".tabpage").forEach((p) => p.classList.add("hidden"));
    $("tab-" + tab.dataset.tab).classList.remove("hidden");
  };
});

$("btnPlay").onclick = async () => {
  const r = await rpc("game.run", {});
  setStatus(r.success ? "Play started" : r.message, !r.success);
  if (r.success) setPlaying(true);
};
$("btnStop").onclick = async () => {
  const r = await rpc("game.stop", {});
  setStatus(r.success ? "Play stopped — edit scene restored" : r.message, !r.success);
  setPlaying(false);
  loadHierarchy();
  if (selectedEntity) selectEntity(selectedEntity);
};
$("btnRefreshFrame").onclick = refreshFrame;
$("btnSave").onclick = async () => {
  const r = await rpc("scene.save", {});
  setStatus(r.success ? "Scene saved" : r.message, !r.success);
  loadProjectInfo();
};
$("btnCreateEntity").onclick = async () => {
  const name = $("newEntityName").value.trim() || "Entity";
  const r = await rpc("entity.create", { name });
  setStatus(r.success ? "Created " + r.entity_id : r.message, !r.success);
  if (r.success) { loadHierarchy(); selectEntity(r.entity_id); }
};
$("btnDeleteEntity").onclick = async () => {
  if (!selectedEntity) { setStatus("Select an entity first", true); return; }
  const r = await rpc("entity.delete", { entity_id: selectedEntity });
  setStatus(r.success ? "Deleted" : r.message, !r.success);
  selectedEntity = null;
  $("inspector").innerHTML = "<p class='hint'>Select an entity in the hierarchy.</p>";
  loadHierarchy();
};
$("btnAddComponent").onclick = async () => {
  if (!selectedEntity) { setStatus("Select an entity first", true); return; }
  const type = $("componentSelect").value;
  const r = await rpc("component.add", { entity_id: selectedEntity, component: type });
  setStatus(r.success ? "Added " + type : r.message, !r.success);
  if (r.success) selectEntity(selectedEntity);
};
$("btnAgentRun").onclick = async () => {
  let req;
  try { req = JSON.parse($("agentInput").value); }
  catch (e) { showOutput($("agentOutput"), { success: false, message: "Invalid JSON: " + e.message }); return; }
  const res = await fetch("/rpc", { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(req) });
  showOutput($("agentOutput"), await res.json());
};
$("btnAgentList").onclick = async () => { showOutput($("agentOutput"), await (await fetch("/api/tools")).json()); };
$("btnValidate").onclick = async () => {
  const r = await rpc("diagnostics.inspect", {});
  showOutput($("diagOutput"), r);
  $("diagSummary").textContent = r.success ? (r.error_count + " errors · " + r.warning_count + " warnings") : "";
};
$("btnAssets").onclick = async () => { showOutput($("assetOutput"), await rpc("asset.inspect", {})); };
$("btnRunTests").onclick = async () => {
  setStatus("Running tests…");
  showOutput($("testOutput"), await rpc("test.run", {}));
  setStatus("Tests finished");
};
$("btnExport").onclick = async () => {
  setStatus("Exporting…");
  showOutput($("testOutput"), await rpc("build.export", { target: "package" }));
  setStatus("Export finished");
};
$("btnTelemetry").onclick = updateTelemetry;

// Init
(async () => {
  await loadProjectInfo();
  await loadHierarchy();
  await loadComponentSelect();
  refreshFrame();
  setStatus("ready");
  // Deep links (used for docs/evidence): ?select=Player&run=<url-encoded JSON>&play=1
  const q = new URLSearchParams(location.search);
  if (q.get("play")) $("btnPlay").click();
  if (q.get("select")) selectEntity(q.get("select"));
  if (q.get("run")) {
    $("agentInput").value = q.get("run");
    $("btnAgentRun").click();
  }
})();
