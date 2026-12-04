/** Pace a steps generator without changing which work it performs. */
export function stepDue(ms = 3, every = 32): () => boolean {
  const now = (): number => (typeof performance !== "undefined" ? performance.now() : Date.now());
  let calls = 0;
  let last = now();
  return () => {
    if (++calls < every) return false;
    calls = 0;
    const current = now();
    if (current - last < ms) return false;
    last = current;
    return true;
  };
}
