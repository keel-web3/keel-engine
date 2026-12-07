/** Inspect every sampled frame in a captured KEEL attachment take. */
import { readFileSync, writeFileSync } from "node:fs";
import {
  auditAttachments, type AttachmentDeclaration, type AttachmentFrame, type AttachmentFrameIssue,
} from "../packages/entity/src/attachment-audit.ts";

interface CapturedTake {
  readonly label?: string;
  readonly videoFile?: string;
  readonly declarations: readonly AttachmentDeclaration[];
  readonly frames: readonly (AttachmentFrame & { readonly label?: string })[];
}

const [input, json, html] = process.argv.slice(2);
if (!input || !json || !html) {
  console.error("Usage: bun tools/audit_attachments.ts take.json report.json report.html");
  process.exit(2);
}

const take: CapturedTake = JSON.parse(readFileSync(input, "utf8"));
const issues = new Map<number, AttachmentFrameIssue[]>();
const report = auditAttachments(take.declarations, take.frames, issue => {
  const atTick = issues.get(issue.tick);
  if (atTick) atTick.push(issue);
  else issues.set(issue.tick, [issue]);
});
writeFileSync(json, JSON.stringify({ ...report, frameIssues: Array.from(issues.values()).flat() }, null, 2) + "\n");
const escape = (text: string) => text.replaceAll("&", "&amp;").replaceAll("<", "&lt;").replaceAll(">", "&gt;").replaceAll('"', "&quot;");
const clip = take.videoFile;
if (clip && (!/^[a-z0-9][a-z0-9 _.-]*\.(mp4|webm)$/i.test(clip) || clip.includes(".."))) {
  throw new Error("videoFile must be a local MP4 or WebM filename next to the report");
}
const replay = clip ? `<video id="replay" controls playsinline preload="metadata" src="${escape(clip)}"></video>` : "";
const jump = (tick: number, seconds?: number) => clip && seconds !== undefined
  ? `<a href="#replay" data-seek="${seconds}">${tick}</a>` : tick;
const summary = report.attachments.map(link =>
  `<tr class="${link.failed ? "red" : ""}"><th scope="row" title="${escape(link.child)} → ${escape(link.parent)}">${escape(link.id)}</th><td>${link.samples}</td><td>${link.skipped}</td><td>${link.failed}</td><td>${link.maxGapM === null ? "—" : (link.maxGapM * 1000).toFixed(2) + " mm"}</td><td>${link.firstErrorTick === null ? "—" : jump(link.firstErrorTick, take.frames.find(frame => frame.tick === link.firstErrorTick)?.seconds)}</td><td>${link.worst ? jump(link.worst.tick, link.worst.seconds) : "—"}</td></tr>`).join("");
const timeline = take.frames.map(frame => {
  const broken = issues.get(frame.tick);
  const label = [frame.seconds?.toFixed(3), frame.label].filter(Boolean).join(" · ");
  const detail = broken?.map(issue => {
    const gap = issue.measurement ? " · " + (issue.measurement.gapM * 1000).toFixed(2) + " mm" : "";
    const anchors = issue.anchors?.length ? " · " + issue.anchors.join(", ") : "";
    return escape(issue.id + " · " + issue.code + gap + anchors);
  }).join("<br>");
  return `<tr class="${broken ? "red" : "pass"}"><th scope="row">${jump(frame.tick, frame.seconds)}</th><td>${escape(label)}</td><td>${detail ?? "Pass"}</td></tr>`;
}).join("");
const title = escape(take.label ?? "KEEL attachment audit");
writeFileSync(html, `<!doctype html><html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width"><title>${title}</title>
<style>
:root{color-scheme:dark;background:#161817;color:#e6ebe8;font:16px/1.5 system-ui}body{max-width:70rem;margin:2rem auto;padding:0 1rem}h1,h2{line-height:1.15}.red{color:#ffb3b7;background:#542329}table{border-collapse:collapse;width:100%;margin:1rem 0 2rem}th,td{border-bottom:1px solid #414741;text-align:left;padding:.35rem .6rem;overflow-wrap:anywhere}th{font-weight:650}caption{text-align:left;margin-bottom:.5rem}.data{overflow-x:auto}#errors:checked~.data .pass{display:none}label{cursor:pointer}video{max-width:100%;width:32rem}a{color:#ace1ff}
</style><main><h1>${title}</h1><p>${report.frames} samples · ${issues.size} failing ticks · <strong class="${report.ok ? "" : "red"}">${report.ok ? "PASS" : "RED"}</strong></p>${replay}
<div class="data"><table><caption>Declared attachments</caption><thead><tr><th>Connection</th><th>Measured</th><th>Skipped</th><th>Failed</th><th>Peak gap</th><th>First failure</th><th>Peak tick</th></tr></thead><tbody>${summary}</tbody></table></div>
<h2>Every sampled tick</h2><input type="checkbox" id="errors"><label for="errors">Show failures only</label>
<div class="data"><table><thead><tr><th>Tick</th><th>Time and pose</th><th>Result</th></tr></thead><tbody>${timeline}</tbody></table></div></main>${clip ? `<script>
document.addEventListener("click", event => {
  const seek = event.target.closest("[data-seek]");
  if (!seek) return;
  const video = document.getElementById("replay");
  const seconds = Number(seek.dataset.seek);
  if (video.readyState) video.currentTime = seconds;
  else video.addEventListener("loadedmetadata", () => { video.currentTime = seconds; }, { once: true });
  video.pause();
});
</script>` : ""}</html>\n`);
console.log(`${report.status.toUpperCase()} — ${report.frames} samples, ${issues.size} failing ticks`);
if (!report.ok) process.exitCode = 1;
