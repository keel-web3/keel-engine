export function main(host: HTMLElement): void {
  host.textContent = "loaded";
  (globalThis as { __ALL__?: unknown }).__ALL__ = { startedEpoch: Date.now(), now: performance.now() };
}
