export const reviewScript = String.raw`
const inspect = JSON.parse(document.getElementById("inspection-data").textContent);
const range = document.getElementById("frame");
const canvas = document.getElementById("rig");
const ctx = canvas.getContext("2d");
const view = document.getElementById("view");
const video = document.getElementById("replay");
const output = document.getElementById("frame-info");
const detail = document.getElementById("frame-detail");
const headings = { side: Math.PI / 2, front: 0, rear: Math.PI, elevated: 2.2 };
const finite = p => p?.length === 3 && p.every(Number.isFinite);
function line(a, b, col, width) {
  ctx.strokeStyle = col; ctx.lineWidth = width;
  ctx.beginPath(); ctx.moveTo(...a); ctx.lineTo(...b); ctx.stroke();
}
function point(q, color, size, square) {
  ctx.fillStyle = color; ctx.strokeStyle = color;
  if (square) ctx.strokeRect(q[0] - size, q[1] - size, size * 2, size * 2);
  else { ctx.beginPath(); ctx.arc(...q, size, 0, Math.PI * 2); ctx.fill(); }
}
function render() {
  const frame = inspect.frames[Number(range.value)];
  const p = name => frame.anchors[name]?.p;
  const results = inspect.samples[frame.tick] ?? [];
  const issues = inspect.issues[frame.tick] ?? [];
  const angles = inspect.angles[frame.tick] ?? [];
  const yaw = (frame.yaw ?? 0) + headings[view.value];
  const height = view.value === "elevated" ? .58 : 0;
  const project = ([x, y, z]) => [Math.cos(yaw) * x - Math.sin(yaw) * z,
    -Math.cos(height) * y + Math.sin(height) * (Math.sin(yaw) * x + Math.cos(yaw) * z)];
  const joints = new Set(inspect.skeleton.flat());
  const footprint = new Set([...joints, ...results.flatMap(result => [result.parent, result.child])]);
  const projected = Array.from(footprint, p).filter(finite).map(project);
  const W = canvas.width, H = canvas.height;
  ctx.fillStyle = "#171e24"; ctx.fillRect(0, 0, W, H);
  if (projected.length) {
    const xs = projected.map(q => q[0]), ys = projected.map(q => q[1]);
    const minX = Math.min(...xs), maxX = Math.max(...xs), minY = Math.min(...ys), maxY = Math.max(...ys);
    const zoom = Math.min((W - 80) / Math.max(.1, maxX - minX), (H - 70) / Math.max(.2, maxY - minY));
    const draw = v => {
      const [x, y] = project(v);
      return [W / 2 + (x - (minX + maxX) / 2) * zoom, H / 2 + (y - (minY + maxY) / 2) * zoom];
    };
    for (const [from, to] of inspect.skeleton) {
      if (finite(p(from)) && finite(p(to))) line(draw(p(from)), draw(p(to)), "#78bfed", 3);
    }
    for (const name of joints) if (finite(p(name))) point(draw(p(name)), "#bddef4", 3.5, false);
    for (const joint of angles) {
      if (joint.status !== "ok" && finite(p(joint.pivot))) point(draw(p(joint.pivot)), "#ff9774", 8, true);
    }
    for (const result of results) {
      if (inspect.hiddenConnections.includes(result.id)) continue;
      const pass = result.gapM <= result.toleranceM, color = pass ? "#6fddb2" : "#ff636d";
      const angularFailure = result.rotationDeg > result.rotationToleranceDeg;
      const expected = draw(result.expected), actual = draw(result.actual);
      line(expected, actual, color, 3); point(expected, color, 5, true); point(actual, color, 4, false);
      if (finite(result.actualForward) && finite(result.expectedForward)) {
        const ray = (origin, axis, length = .085) => origin.map((v,i) => v + length * axis[i]);
        const hasUp = finite(result.actualUp) && finite(result.expectedUp);
        ctx.setLineDash([5,4]);
        line(expected,draw(ray(result.expected,result.expectedForward)),"#78bfed",2);
        if (hasUp) line(expected,draw(ray(result.expected,result.expectedUp,.05)),"#78bfed",2);
        ctx.setLineDash([]);
        line(actual,draw(ray(result.actual,result.actualForward)),angularFailure ? "#ff636d" : "#6fddb2",2);
        if (hasUp) line(actual,draw(ray(result.actual,result.actualUp,.05)),angularFailure ? "#ff636d" : "#6fddb2",2);
      }
    }
    ctx.font = "13px system-ui";
    for (const [name, label] of Object.entries(inspect.diagramLabels ?? {})) {
      if (!finite(p(name))) continue;
      const [x, y] = draw(p(name));
      ctx.fillStyle = "#e0edf5"; ctx.fillText(label, x + 8, y - 6);
    }
  }
  output.textContent = "Tick " + frame.tick + (frame.seconds === undefined ? "" : " · " + frame.seconds.toFixed(3) + " s") + (frame.label ? " · " + frame.label : "");
  const lines = [
    ...results.map(link => [link.id, (1000 * link.gapM).toFixed(2) + " mm / " + (1000 * link.toleranceM).toFixed(1) + " mm"
      + (link.rotationDeg === undefined ? "" : " · " + link.rotationDeg.toFixed(2) + "° / " + link.rotationToleranceDeg.toFixed(1) + "°"),
      link.gapM > link.toleranceM || link.rotationDeg > link.rotationToleranceDeg]),
    ...issues.filter(issue => !issue.measurement).map(issue => [issue.id, issue.code + " · " + (issue.anchors ?? []).join(", "), true]),
    ...angles.map(angle => [angle.id, (angle.deg === null ? "—" : angle.deg.toFixed(1) + "°") + " · " + angle.minDeg + "° to " + angle.maxDeg + "°", angle.status !== "ok"]),
  ];
  detail.replaceChildren(...lines.map(([name, value, bad]) => {
    const row = document.createElement("li");
    if (bad) row.className = "red";
    row.textContent = name + " · " + value; return row;
  }));
}
function select(index, seek = true) {
  range.value = String(Math.max(0, Math.min(index, inspect.frames.length - 1)));
  const frame = inspect.frames[Number(range.value)];
  if (seek && video && frame.seconds !== undefined) {
    if (video.readyState) video.currentTime = frame.seconds;
    else video.addEventListener("loadedmetadata", () => { video.currentTime = Number(inspect.frames[Number(range.value)].seconds ?? 0); }, { once: true });
    video.pause();
  }
  render();
}
range.addEventListener("input", () => select(Number(range.value)));
view.addEventListener("change", render);
document.addEventListener("click", event => {
  const jump = event.target.closest("[data-tick]");
  if (jump) select(inspect.frames.findIndex(frame => frame.tick === Number(jump.dataset.tick)));
});
for (const [id, delta] of [["prev", -1], ["next", 1]]) {
  document.getElementById(id).addEventListener("click", () => select(Number(range.value) + delta));
}
document.getElementById("first-error").addEventListener("click", () => {
  const first = inspect.frames.findIndex(frame => inspect.redTicks.includes(frame.tick));
  if (first >= 0) select(first);
});
if (video) video.addEventListener("timeupdate", () => {
  if (video.paused) return;
  const look = inspect.frames.findLastIndex(frame => (frame.seconds ?? Infinity) <= video.currentTime);
  if (look >= 0 && Number(range.value) !== look) select(look, false);
});
select(Number(range.value));
`;
