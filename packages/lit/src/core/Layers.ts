// Ported from Three.js r180's core/Layers.js (MIT, see packages/lit/NOTICE).

let _layersRev = 1;
/** Monotonic revision bumped whenever any Layers mask mutates through its methods. */
export function layersRevision(): number {
  return _layersRev;
}

/** Which of 32 layers a node is on (a camera sees a node when they share one). */
export class Layers {
  mask: number;

  constructor() {
    this.mask = 1 | 0;
  }

  set(layer: number): void {
    const next = ((1 << layer) | 0) >>> 0;
    if (this.mask !== next) {
      this.mask = next;
      _layersRev++;
    }
  }

  enable(layer: number): void {
    const next = this.mask | ((1 << layer) | 0);
    if (this.mask !== next) {
      this.mask = next;
      _layersRev++;
    }
  }

  enableAll(): void {
    const next = 0xffffffff | 0;
    if (this.mask !== next) {
      this.mask = next;
      _layersRev++;
    }
  }

  toggle(layer: number): void {
    this.mask ^= (1 << layer) | 0;
    _layersRev++;
  }

  disable(layer: number): void {
    const next = this.mask & ~((1 << layer) | 0);
    if (this.mask !== next) {
      this.mask = next;
      _layersRev++;
    }
  }

  disableAll(): void {
    if (this.mask !== 0) {
      this.mask = 0;
      _layersRev++;
    }
  }

  test(layers: Layers): boolean {
    return (this.mask & layers.mask) !== 0;
  }

  isEnabled(layer: number): boolean {
    return (this.mask & ((1 << layer) | 0)) !== 0;
  }
}
