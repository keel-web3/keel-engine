/** A coordinate or direction in a right-handed frame. Positions are expressed in metres. */
export type AttachmentPoint = readonly [number, number, number];

/** Live world-space attachment point and optional columns of its local-to-world linear transform. */
export interface PosedAttachmentAnchor {
  readonly p: AttachmentPoint;
  readonly axes?: readonly [AttachmentPoint, AttachmentPoint, AttachmentPoint];
}

export interface AttachmentDeclaration {
  readonly id: string;
  readonly child: string;
  readonly parent: string;
  /** Child anchor relative to the parent anchor, expressed in parent-local axes. */
  readonly offset?: AttachmentPoint;
  readonly toleranceM: number;
  /** Defaults to true. An absent optional anchor skips that tick. */
  readonly required?: boolean;
}

export interface AttachmentFrame {
  readonly tick: number;
  readonly seconds?: number;
  readonly anchors: Readonly<Record<string, PosedAttachmentAnchor | undefined>>;
}

interface FrameSite {
  readonly tick: number;
  readonly seconds?: number;
}

export interface AttachmentSample extends FrameSite {
  readonly actual: AttachmentPoint;
  readonly expected: AttachmentPoint;
  readonly gapM: number;
}

export type AttachmentErrorCode = "missing-anchor" | "bad-anchor" | "attachment-gap";

export interface AttachmentIdentity {
  readonly id: string;
  readonly child: string;
  readonly parent: string;
  readonly toleranceM: number;
}

export interface AttachmentFrameIssue extends AttachmentIdentity, FrameSite {
  readonly code: AttachmentErrorCode;
  readonly anchors?: readonly string[];
  readonly measurement?: AttachmentSample;
}

export interface AttachmentAuditError extends AttachmentIdentity {
  readonly code: AttachmentErrorCode;
  readonly count: number;
  readonly first: FrameSite & {
    /** The absent or invalid names on the first failing tick. */
    readonly anchors?: readonly string[];
    readonly measurement?: AttachmentSample;
  };
  /** The greatest measured gap for this error, where applicable. */
  readonly worst?: AttachmentSample;
}

export interface AttachmentAuditEntry extends AttachmentIdentity {
  readonly samples: number;
  readonly skipped: number;
  readonly failed: number;
  readonly maxGapM: number | null;
  readonly firstErrorTick: number | null;
  readonly worst: AttachmentSample | null;
}

export interface AttachmentAuditReport {
  readonly schema: "keel.attachment-audit@1";
  readonly status: "ok" | "red";
  readonly ok: boolean;
  readonly frames: number;
  readonly errors: readonly AttachmentAuditError[];
  readonly attachments: readonly AttachmentAuditEntry[];
}

const finitePoint = (p: AttachmentPoint | undefined): p is AttachmentPoint =>
  Array.isArray(p) && p.length === 3 && Number.isFinite(p[0]) && Number.isFinite(p[1]) && Number.isFinite(p[2]);

function parentBasis(axes: PosedAttachmentAnchor["axes"]): axes is NonNullable<PosedAttachmentAnchor["axes"]> {
  if (!Array.isArray(axes) || axes.length !== 3 || !axes.every(finitePoint)) return false;
  const [x, y, z] = axes;
  const det = x[0] * (y[1] * z[2] - y[2] * z[1])
    - y[0] * (x[1] * z[2] - x[2] * z[1]) + z[0] * (x[1] * y[2] - x[2] * y[1]);
  return Number.isFinite(det) && det !== 0;
}

type AuditState = {
  readonly declaration: AttachmentDeclaration;
  readonly identity: AttachmentIdentity;
  readonly offset: AttachmentPoint;
  readonly hasOffset: boolean;
  readonly errors: Map<AttachmentErrorCode, AttachmentAuditError>;
  samples: number;
  skipped: number;
  failed: number;
  firstErrorTick: number | null;
  worst: AttachmentSample | null;
};

function addError(state: AuditState, code: AttachmentErrorCode, first: AttachmentAuditError["first"],
  onIssue?: (issue: AttachmentFrameIssue) => void) {
  onIssue?.({ ...state.identity, ...first, code });
  const previous = state.errors.get(code);
  const measurement = first.measurement;
  const worst = measurement && (!previous?.worst || measurement.gapM > previous.worst.gapM)
    ? measurement : previous?.worst;
  state.errors.set(code, {
    ...state.identity, code, count: (previous?.count ?? 0) + 1,
    first: previous?.first ?? first, ...(worst ? { worst } : {}),
  });
  state.failed += 1;
  state.firstErrorTick ??= first.tick;
}

/** Audit the geometry or sockets the renderer actually used. Required missing anchors,
 * invalid transforms, and separations above tolerance make a red report. Recipe or
 * timeline structure errors throw, so an empty or malformed take cannot pass. */
export function auditAttachments(
  declarations: readonly AttachmentDeclaration[],
  frames: Iterable<AttachmentFrame>,
  onIssue?: (issue: AttachmentFrameIssue) => void,
  onMeasurement?: (sample: AttachmentSample & AttachmentIdentity) => void,
): AttachmentAuditReport {
  if (!declarations.length) throw new RangeError("An attachment audit needs at least one declaration");
  const seen = new Set<string>();
  const state: AuditState[] = declarations.map(declaration => {
    const { id, child, parent, toleranceM, offset = [0, 0, 0] } = declaration;
    if (!id.trim() || !child.trim() || !parent.trim() || seen.has(id) || child === parent
      || !Number.isFinite(toleranceM) || toleranceM < 0 || !finitePoint(offset)) {
      throw new RangeError(`Invalid or duplicate attachment declaration: ${id}`);
    }
    seen.add(id);
    return {
      declaration, identity: { id, child, parent, toleranceM }, offset,
      hasOffset: offset.some(component => component !== 0), errors: new Map(),
      samples: 0, skipped: 0, failed: 0, firstErrorTick: null, worst: null,
    };
  });

  let count = 0, previousTick = -1, previousSeconds = -Infinity;
  for (const frame of frames) {
    const { tick, seconds, anchors } = frame;
    if (!Number.isSafeInteger(tick) || tick <= previousTick
      || (seconds !== undefined && (!Number.isFinite(seconds) || seconds < 0 || seconds <= previousSeconds))) {
      throw new RangeError("Attachment samples need increasing nonnegative integer ticks and increasing finite timestamps");
    }
    previousTick = tick;
    if (seconds !== undefined) previousSeconds = seconds;
    count += 1;
    const site = seconds === undefined ? { tick } : { tick, seconds };

    for (const entry of state) {
      const { child, parent, toleranceM, required = true } = entry.declaration;
      const childAnchor = Object.hasOwn(anchors, child) ? anchors[child] : undefined;
      const parentAnchor = Object.hasOwn(anchors, parent) ? anchors[parent] : undefined;
      if (!childAnchor || !parentAnchor) {
        if (required) {
          const absent = [!childAnchor ? child : undefined, !parentAnchor ? parent : undefined]
            .filter((name): name is string => name !== undefined);
          addError(entry, "missing-anchor", { ...site, anchors: absent }, onIssue);
        } else {
          entry.skipped += 1;
        }
        continue;
      }

      const axes = parentAnchor.axes;
      const invalid: string[] = [];
      if (!finitePoint(childAnchor.p)) invalid.push(child);
      if (!finitePoint(parentAnchor.p) || (entry.hasOffset && !parentBasis(axes))) invalid.push(parent);
      if (invalid.length) {
        addError(entry, "bad-anchor", { ...site, anchors: invalid }, onIssue);
        continue;
      }

      const expected: [number, number, number] = [...parentAnchor.p];
      if (entry.hasOffset && axes) {
        for (const axis of [0, 1, 2] as const) {
          expected[axis] += axes[0][axis] * entry.offset[0] + axes[1][axis] * entry.offset[1] + axes[2][axis] * entry.offset[2];
        }
      }
      const actual: AttachmentPoint = [...childAnchor.p];
      const gapM = Math.hypot(actual[0] - expected[0], actual[1] - expected[1], actual[2] - expected[2]);
      if (!Number.isFinite(gapM)) {
        addError(entry, "bad-anchor", { ...site, anchors: [child, parent] }, onIssue);
        continue;
      }

      const measurement = { ...site, actual, expected, gapM };
      onMeasurement?.({ ...entry.identity, ...measurement });
      entry.samples += 1;
      if (!entry.worst || gapM > entry.worst.gapM) entry.worst = measurement;
      if (gapM > toleranceM) addError(entry, "attachment-gap", { ...site, measurement }, onIssue);
    }
  }

  if (!count) throw new RangeError("An attachment audit needs at least one posed frame");
  const errors = state.flatMap(entry => [...entry.errors.values()]);
  const ok = errors.length === 0;
  return {
    schema: "keel.attachment-audit@1", status: ok ? "ok" : "red", ok, frames: count, errors,
    attachments: state.map(entry => ({
      ...entry.identity, samples: entry.samples, skipped: entry.skipped, failed: entry.failed,
      maxGapM: entry.worst?.gapM ?? null, firstErrorTick: entry.firstErrorTick, worst: entry.worst,
    })),
  };
}
