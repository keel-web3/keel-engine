/** A render pass from a captured frame. GPU time is filled in when its query resolves. */
export interface PassTiming {
  readonly name: string;
  readonly cpuMs: number;
  readonly gpuMs: number | null;
  readonly calls: number;
  readonly tris: number;
}

export interface PassProfiler {
  readonly gpuSupported: boolean;
  /** Captures the following render calls. Also polls outstanding GPU queries. */
  beginFrame(): void;
  /** Finishes this capture. Retain these samples and call poll() for their GPU times. */
  endFrame(): readonly PassTiming[];
  /** Reads available queries without waiting. Returns the number still pending. */
  poll(): number;
}

interface GpuTimerExtension {
  readonly TIME_ELAPSED_EXT: number;
  readonly GPU_DISJOINT_EXT: number;
}

interface PassScope {
  name: string;
  start: number;
  calls: number;
  tris: number;
  query: WebGLQuery | null;
}

type Sample = { -readonly [Key in keyof PassTiming]: PassTiming[Key] };
const MAX_PENDING_QUERIES = 128;

export function createPassProfiler(gl: WebGL2RenderingContext) {
  const timer = gl.getExtension("EXT_disjoint_timer_query_webgl2") as GpuTimerExtension | null;
  const pending: { query: WebGLQuery; sample: Sample }[] = [];
  let frame: Sample[] | null = null;
  let activeQuery = false;
  let disposed = false;
  let calls = 0;
  let tris = 0;

  function discardPending(): void {
    for (const { query } of pending) gl.deleteQuery(query);
    pending.length = 0;
  }

  function poll(): number {
    if (!timer || disposed || activeQuery) return pending.length;
    if (gl.getParameter(timer.GPU_DISJOINT_EXT)) {
      discardPending();
      return 0;
    }
    let read = 0;
    for (const { query, sample } of pending) {
      if (!gl.getQueryParameter(query, gl.QUERY_RESULT_AVAILABLE)) break;
      sample.gpuMs = (gl.getQueryParameter(query, gl.QUERY_RESULT) as number) / 1e6;
      gl.deleteQuery(query);
      read++;
    }
    if (read > 0) pending.splice(0, read);
    return pending.length;
  }

  const api: PassProfiler = {
    gpuSupported: timer !== null,
    beginFrame() {
      if (disposed) return;
      if (frame) throw new Error("keel/lit: pass profiling frame already open");
      poll();
      calls = 0;
      tris = 0;
      frame = [];
    },
    endFrame() {
      const result = frame ?? [];
      frame = null;
      return result;
    },
    poll,
  };

  return {
    api,
    begin(name: string): PassScope | undefined {
      if (!frame) return;
      const pass: PassScope = { name, start: performance.now(), calls, tris, query: null };
      // An elapsed query includes nested draws. A nested pass can still report its CPU and draw counts.
      if (timer && !activeQuery && pending.length < MAX_PENDING_QUERIES) {
        // Other profilers can share this GL context.
        if (gl.getQuery(timer.TIME_ELAPSED_EXT, gl.CURRENT_QUERY) === null) {
          pass.query = gl.createQuery();
          if (pass.query !== null) {
            gl.beginQuery(timer.TIME_ELAPSED_EXT, pass.query);
            activeQuery = true;
          }
        }
      }
      return pass;
    },
    end(pass: PassScope): void {
      const sample: Sample = { name: pass.name, cpuMs: performance.now() - pass.start, gpuMs: null, calls: calls - pass.calls, tris: tris - pass.tris };
      if (disposed) return;
      if (pass.query !== null && timer) {
        gl.endQuery(timer.TIME_ELAPSED_EXT);
        activeQuery = false;
        pending.push({ query: pass.query, sample });
      }
      frame?.push(sample);
    },
    recordDraw(triangles: number): void {
      if (!frame) return;
      calls++;
      tris += triangles;
    },
    dispose(): void {
      frame = null;
      disposed = true;
      discardPending();
    },
  };
}
