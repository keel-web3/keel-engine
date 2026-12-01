// Device capability profiles and smart desktop-vs-mobile pipeline planning.
//
// Desktop GPUs have wide memory bandwidth and high fill rate; mobile / tablet GPUs are tile-based,
// thermally constrained, and pay heavily for high-resolution half-float render targets, multi-pass
// bloom pyramids, and auxiliary camera passes. This module classifies the runtime device once and
// returns a deterministic PipelineProfile that adapts resolution caps, crisp-layer ceilings, bloom
// depth, auxiliary-view rates, and shader precision without altering authored content.

export type DeviceClass = "desktop" | "tablet" | "mobile" | "low-power" | "export";
export type ShaderPrecision = "highp" | "mediump";

export interface DeviceEnvironment {
  readonly coarsePointer?: boolean | undefined;
  readonly viewportWidth?: number | undefined;
  readonly viewportHeight?: number | undefined;
  readonly devicePixelRatio?: number | undefined;
  readonly deviceMemoryGB?: number | undefined;
  readonly hardwareConcurrency?: number | undefined;
  readonly maxTextureSize?: number | undefined;
  readonly rendererString?: string | undefined;
  readonly userAgent?: string | undefined;
}

export interface PipelineProfile {
  readonly deviceClass: DeviceClass;
  readonly maxDpr: number;
  readonly maxPixels: number;
  readonly targetFps: number;
  /** Scene dynamic resolution multiplier (0.5 .. 1). */
  readonly initialScale: number;
  /** Crisp-layer height bounds (px). */
  readonly crispMinRows: number;
  readonly crispMaxRows: number;
  /** Bloom pyramid depth (3 .. 6). */
  readonly bloomLevels: number;
  /** Mirror / planar-reflection divisor (4 .. 8). */
  readonly mirrorDiv: number;
  /** Auxiliary view (mirror/LCD/PiP) refresh cadence (1 = every frame, 2 = every 2nd frame). */
  readonly auxViewInterval: number;
  /** Advisory density / LOD multipliers (1 = desktop full). */
  readonly lodScale: number;
  readonly hairDensity: number;
  readonly trafficDensity: number;
  readonly floraDensity: number;
  /** Preferred fragment shader precision hint. */
  readonly shaderPrecision: ShaderPrecision;
}

export const PIPELINE_PROFILES: Readonly<Record<DeviceClass, PipelineProfile>> = Object.freeze({
  export: Object.freeze({
    deviceClass: "export",
    maxDpr: 3,
    maxPixels: 3840 * 2160,
    targetFps: 60,
    initialScale: 1,
    crispMinRows: 1440,
    crispMaxRows: 2160,
    bloomLevels: 6,
    mirrorDiv: 4,
    auxViewInterval: 1,
    lodScale: 1,
    hairDensity: 1,
    trafficDensity: 1,
    floraDensity: 1,
    shaderPrecision: "highp",
  }),
  desktop: Object.freeze({
    deviceClass: "desktop",
    maxDpr: 2.5,
    maxPixels: 3840 * 2160,
    targetFps: 60,
    initialScale: 1,
    crispMinRows: 1440,
    crispMaxRows: 2160,
    bloomLevels: 6,
    mirrorDiv: 4,
    auxViewInterval: 1,
    lodScale: 1,
    hairDensity: 1,
    trafficDensity: 1,
    floraDensity: 1,
    shaderPrecision: "highp",
  }),
  tablet: Object.freeze({
    deviceClass: "tablet",
    maxDpr: 2,
    maxPixels: 2560 * 1440,
    targetFps: 60,
    initialScale: 0.85,
    crispMinRows: 1080,
    crispMaxRows: 1440,
    bloomLevels: 5,
    mirrorDiv: 6,
    auxViewInterval: 1,
    lodScale: 0.8,
    hairDensity: 0.8,
    trafficDensity: 0.8,
    floraDensity: 0.75,
    shaderPrecision: "highp",
  }),
  mobile: Object.freeze({
    deviceClass: "mobile",
    maxDpr: 2,
    maxPixels: 1920 * 1080,
    targetFps: 60,
    initialScale: 0.75,
    crispMinRows: 720,
    crispMaxRows: 1080,
    bloomLevels: 4,
    mirrorDiv: 8,
    auxViewInterval: 2,
    lodScale: 0.65,
    hairDensity: 0.6,
    trafficDensity: 0.65,
    floraDensity: 0.55,
    shaderPrecision: "mediump",
  }),
  "low-power": Object.freeze({
    deviceClass: "low-power",
    maxDpr: 1.5,
    maxPixels: 1280 * 720,
    targetFps: 30,
    initialScale: 0.6,
    crispMinRows: 540,
    crispMaxRows: 900,
    bloomLevels: 4,
    mirrorDiv: 8,
    auxViewInterval: 2,
    lodScale: 0.5,
    hairDensity: 0.45,
    trafficDensity: 0.5,
    floraDensity: 0.4,
    shaderPrecision: "mediump",
  }),
});

const MOBILE_UA = /Android|iPhone|iPod|Mobile|Opera Mini|IEMobile/i;
const TABLET_UA = /iPad|Tablet|PlayBook|Silk/i;
const SOFTWARE_GL = /SwiftShader|llvmpipe|Software|Basic Render/i;

/** Read browser/runtime hints when no explicit environment is supplied. */
export function readRuntimeEnvironment(gl?: WebGLRenderingContext | WebGL2RenderingContext | null): DeviceEnvironment {
  const g = globalThis as Record<string, any>;
  const nav = g.navigator ?? {};
  const win = g.window;
  let rendererString: string | undefined;
  let maxTextureSize: number | undefined;
  if (gl) {
    try {
      maxTextureSize = gl.getParameter(gl.MAX_TEXTURE_SIZE) as number;
      const dbg = gl.getExtension("WEBGL_debug_renderer_info");
      if (dbg) rendererString = String(gl.getParameter(dbg.UNMASKED_RENDERER_WEBGL) ?? "");
    } catch { /* ignore restricted GL contexts */ }
  }
  return {
    coarsePointer: typeof win?.matchMedia === "function" ? !!win.matchMedia("(pointer: coarse)").matches : false,
    viewportWidth: typeof win?.innerWidth === "number" ? win.innerWidth : undefined,
    viewportHeight: typeof win?.innerHeight === "number" ? win.innerHeight : undefined,
    devicePixelRatio: typeof win?.devicePixelRatio === "number" ? win.devicePixelRatio : 1,
    deviceMemoryGB: typeof nav.deviceMemory === "number" ? nav.deviceMemory : undefined,
    hardwareConcurrency: typeof nav.hardwareConcurrency === "number" ? nav.hardwareConcurrency : undefined,
    maxTextureSize,
    rendererString,
    userAgent: typeof nav.userAgent === "string" ? nav.userAgent : undefined,
  };
}

/** Classify a device environment into desktop, tablet, mobile, or low-power. Pure and deterministic. */
export function detectDeviceClass(env: DeviceEnvironment): Exclude<DeviceClass, "export"> {
  const ua = env.userAgent ?? "";
  const minSide = Math.min(env.viewportWidth ?? 1920, env.viewportHeight ?? 1080);
  const mem = env.deviceMemoryGB ?? 8;
  const cores = env.hardwareConcurrency ?? 8;
  const maxTex = env.maxTextureSize ?? 8192;
  const isSw = !!(env.rendererString && SOFTWARE_GL.test(env.rendererString));
  const isMobileUa = MOBILE_UA.test(ua) && !TABLET_UA.test(ua);
  const isTabletUa = TABLET_UA.test(ua);
  const isPhoneSize = !!env.coarsePointer && minSide < 600;
  const isTabletSize = !!env.coarsePointer && minSide >= 600;

  if (isSw || mem <= 2 || cores <= 2 || maxTex < 4096) return "low-power";
  if (isMobileUa || isPhoneSize) return mem <= 4 || cores <= 4 ? "low-power" : "mobile";
  if (isTabletUa || isTabletSize) return "tablet";
  return "desktop";
}

/** Resolve a smart pipeline profile from an environment (or explicit device class) with optional overrides. */
export function planDevicePipeline(
  input: DeviceClass | DeviceEnvironment = {},
  overrides: Partial<PipelineProfile> = {},
): PipelineProfile {
  const cls: DeviceClass = typeof input === "string" ? input : detectDeviceClass(input);
  return Object.freeze({ ...PIPELINE_PROFILES[cls], ...overrides });
}

export type GpuBackend = "webgpu" | "webgl2" | "webgl1" | "none";

export interface GpuCapabilities {
  readonly preferredBackend: GpuBackend;
  readonly webgpu: boolean;
  readonly webgl2: boolean;
  readonly parallelShaderCompile: boolean;
  readonly timerQuery: boolean;
  readonly multiDraw: boolean;
  readonly floatColorBuffer: boolean;
  readonly maxUniformBufferBindings: number;
  readonly maxTextureSize: number;
  readonly wasm: boolean;
}

/**
 * Inspect WebGL2 / WebGPU / WebAssembly runtime capabilities so renderers and pipelines can
 * pick the strongest GPU path (WebGPU, WebGL2 UBOs/VAOs/instancing, parallel shader compile)
 * while cleanly falling back on older hardware.
 */
export function detectGpuCapabilities(gl?: WebGLRenderingContext | WebGL2RenderingContext | null): GpuCapabilities {
  const g = globalThis as Record<string, any>;
  const webgpu = typeof g.navigator?.gpu === "object" && g.navigator.gpu !== null;
  const isGl2 = !!gl && (typeof (gl as WebGL2RenderingContext).createVertexArray === "function");
  const hasExt = (name: string): boolean => {
    if (!gl) return false;
    try { return gl.getExtension(name) !== null; } catch { return false; }
  };
  let maxUniformBufferBindings = 0;
  let maxTextureSize = 0;
  if (gl) {
    try {
      maxTextureSize = Number(gl.getParameter(gl.MAX_TEXTURE_SIZE)) || 0;
      if (isGl2) {
        const gl2 = gl as WebGL2RenderingContext;
        maxUniformBufferBindings = Number(gl2.getParameter(gl2.MAX_UNIFORM_BUFFER_BINDINGS)) || 0;
      }
    } catch { /* ignore restricted GL contexts */ }
  }
  const preferredBackend: GpuBackend = webgpu ? "webgpu" : isGl2 ? "webgl2" : gl ? "webgl1" : "none";
  return Object.freeze({
    preferredBackend,
    webgpu,
    webgl2: isGl2,
    parallelShaderCompile: hasExt("KHR_parallel_shader_compile"),
    timerQuery: hasExt("EXT_disjoint_timer_query_webgl2"),
    multiDraw: hasExt("WEBGL_multi_draw"),
    floatColorBuffer: hasExt("EXT_color_buffer_float") || hasExt("EXT_color_buffer_half_float"),
    maxUniformBufferBindings,
    maxTextureSize,
    wasm: typeof WebAssembly === "object" && typeof WebAssembly.Module === "function",
  });
}
