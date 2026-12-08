/** Inspect every sampled frame in a captured KEEL attachment take. */
import { readFileSync, writeFileSync } from "node:fs";
import {
  auditAttachments, type AttachmentDeclaration, type AttachmentFrame, type AttachmentFrameIssue, type AttachmentIdentity, type AttachmentSample,
} from "../packages/entity/src/attachment-audit.ts";

import { auditJointLimits, type JointLimitDeclaration, type JointSample } from "../packages/entity/src/joint-audit.ts";
import { reviewScript } from "./attachment_review_ui.ts";

interface CapturedTake {
  readonly label?: string;
  readonly videoFile?: string;
  readonly focusTick?: number;
  readonly diagramLabels?: Readonly<Record<string, string>>;
  readonly hiddenConnections?: readonly string[];
  readonly declarations: readonly AttachmentDeclaration[];
  readonly frames: readonly (AttachmentFrame & { readonly label?: string; readonly yaw?: number })[];
  readonly skeleton?: readonly (readonly [from: string, to: string])[];
  readonly joints?: readonly JointLimitDeclaration[];
}

const [input, json, html] = process.argv.slice(2);
if (!input || !json || !html) {
  console.error("Usage: bun tools/audit_attachments.ts take.json report.json report.html");
  process.exit(2);
}

const take: CapturedTake = JSON.parse(readFileSync(input, "utf8"));
const issues = new Map<number, AttachmentFrameIssue[]>();
const samples = new Map<number, (AttachmentIdentity & AttachmentSample)[]>();
const angles = new Map<number, (JointSample & { pivot: string })[]>();
const joints = new Map((take.joints ?? []).map(joint => [joint.id, joint]));
const jointAudit = auditJointLimits(take.joints ?? [], take.frames);
for (const angle of jointAudit.samples) {
  const entry = { ...angle, pivot: joints.get(angle.id)!.pivot };
  const list = angles.get(angle.tick);
  if (list) list.push(entry);
  else angles.set(angle.tick, [entry]);
}
const report = auditAttachments(take.declarations, take.frames, issue => {
  const atTick = issues.get(issue.tick);
  if (atTick) atTick.push(issue);
  else issues.set(issue.tick, [issue]);
}, sample => {
  const list = samples.get(sample.tick);
  if (list) list.push(sample);
  else samples.set(sample.tick, [sample]);
});
const redTicks = [...new Set([...issues.keys(), ...jointAudit.errors.map(error => error.tick)])].sort((a, b) => a - b);
const ok = report.ok && jointAudit.ok;
writeFileSync(json, JSON.stringify({ ...report, status: ok ? "ok" : "red", ok, frameIssues: Array.from(issues.values()).flat(), jointAudit }, null, 2) + "\n");
const escape = (text: string) => text.replaceAll("&", "&amp;").replaceAll("<", "&lt;").replaceAll(">", "&gt;").replaceAll('"', "&quot;");
const clip = take.videoFile;
if (clip && (!/^[a-z0-9][a-z0-9 _.-]*\.(mp4|webm)$/i.test(clip) || clip.includes(".."))) {
  throw new Error("videoFile must be a local MP4 or WebM filename next to the report");
}
const replay = clip ? `<video id="replay" controls playsinline preload="metadata" src="${escape(clip)}"></video>` : "";
const jump = (tick: number) => `<a href="#inspection" data-tick="${tick}">${tick}</a>`;
const inspectionData = JSON.stringify({ frames: take.frames, skeleton: take.skeleton ?? [], samples: Object.fromEntries(samples),
  issues: Object.fromEntries(issues), angles: Object.fromEntries(angles), redTicks,
  diagramLabels: take.diagramLabels, hiddenConnections: take.hiddenConnections ?? [] }).replaceAll("<", "\\u003c");
const summary = report.attachments.map(link =>
  `<tr class="${link.failed ? "red" : ""}"><th scope="row" title="${escape(link.child)} → ${escape(link.parent)}">${escape(link.id)}</th><td>${link.samples}</td><td>${link.skipped}</td><td>${link.failed}</td><td>${link.maxGapM === null ? "—" : (link.maxGapM * 1000).toFixed(2) + " mm"}</td><td>${link.maxRotationDeg == null ? "—" : link.maxRotationDeg.toFixed(2) + "°"}</td><td>${link.worstRotation ? jump(link.worstRotation.tick) : "—"}</td><td>${link.firstErrorTick === null ? "—" : jump(link.firstErrorTick)}</td><td>${link.worst ? jump(link.worst.tick) : "—"}</td></tr>`).join("");
const timeline = take.frames.map(frame => {
  const broken = issues.get(frame.tick) ?? [];
  const outside = (angles.get(frame.tick) ?? []).filter(angle => angle.status !== "ok");
  const label = [frame.seconds?.toFixed(3), frame.label].filter(Boolean).join(" · ");
  const detail = broken.map(issue => {
    const gap = issue.code === "attachment-rotation" ? " · " + issue.measurement!.rotationDeg!.toFixed(2) + "°"
      : issue.measurement ? " · " + (issue.measurement.gapM * 1000).toFixed(2) + " mm" : "";
    const anchors = issue.anchors?.length ? " · " + issue.anchors.join(", ") : "";
    return escape(issue.id + " · " + issue.code + gap + anchors);
  }).concat(outside.map(angle => escape(angle.id + " · " + angle.status
      + (angle.deg === null ? "" : " · " + angle.deg.toFixed(1) + "°")))).join("<br>");
  return `<tr class="${detail ? "red" : "pass"}"><th scope="row">${jump(frame.tick)}</th><td>${escape(label)}</td><td>${detail || "Pass"}</td></tr>`;
}).join("");
const title = escape(take.label ?? "KEEL attachment audit");
writeFileSync(html, `<!doctype html><html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width"><title>${title}</title>
<style>
:root{color-scheme:dark;background:#161817;color:#e6ebe8;font:16px/1.5 system-ui}body{max-width:70rem;margin:2rem auto;padding:0 1rem}h1,h2{line-height:1.15}.red{color:#ffb3b7;background:#542329}table{border-collapse:collapse;width:100%;margin:1rem 0 2rem}th,td{border-bottom:1px solid #414741;text-align:left;padding:.35rem .6rem;overflow-wrap:anywhere}th{font-weight:650}caption{text-align:left;margin-bottom:.5rem}.data{overflow-x:auto}.inspect-grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(min(100%,24rem),1fr));gap:1rem;align-items:start}canvas{width:100%;display:block}video{display:block}#frame{width:100%}#frame-detail{padding-left:1.2rem}button,select,input{font:inherit}#errors:checked~.data .pass{display:none}label{cursor:pointer}video{max-width:100%;width:32rem}a{color:#ace1ff}
</style><main><h1>${title}</h1><p>${report.frames} samples · ${redTicks.length} flagged ticks · <strong class="${ok ? "" : "red"}">${ok ? "PASS" : "RED"}</strong></p>
<section id="inspection"><h2>Inspect a tick</h2><p>Blue skeleton · square expected point · dot actual point · red exceeds recipe tolerance · dashed expected axis · solid drawn axis · orange joint limit</p>
<label for="view">View</label> <select id="view"><option value="side">Side</option><option value="front">Front</option><option value="rear">Rear</option><option value="elevated">Elevated</option></select>
<button id="prev">Previous tick</button> <button id="next">Next tick</button> <button id="first-error" ${redTicks.length ? "" : "disabled"}>First flagged tick</button>
<label for="frame" id="frame-info">Frame</label><input type="range" id="frame" min="0" max="${take.frames.length - 1}" value="${Math.max(0, take.frames.findIndex(frame => frame.tick === (take.focusTick ?? redTicks[0])))}">
<div class="inspect-grid"><canvas id="rig" width="560" height="440" aria-label="Projected skeleton and attachment gaps"></canvas>${replay}</div>
<ul id="frame-detail"></ul></section>
<div class="data"><table><caption>Declared attachments</caption><thead><tr><th>Connection</th><th>Measured</th><th>Skipped</th><th>Failed</th><th>Peak gap</th><th>Peak rotation</th><th>Rotation peak tick</th><th>First failure</th><th>Peak tick</th></tr></thead><tbody>${summary}</tbody></table></div>
<h2>Every sampled tick</h2><input type="checkbox" id="errors"><label for="errors">Show failures only</label>
<div class="data"><table><thead><tr><th>Tick</th><th>Time and pose</th><th>Result</th></tr></thead><tbody>${timeline}</tbody></table></div></main><script type="application/json" id="inspection-data">${inspectionData}</script><script>${reviewScript}</script></html>\n`);
console.log(`${ok ? "PASS" : "RED"} — ${report.frames} samples, ${redTicks.length} flagged ticks`);
if (!ok) process.exitCode = 1;
