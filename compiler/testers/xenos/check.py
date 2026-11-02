#!/usr/bin/env python3
"""Checks the Xbox 360 shader set without a console or an emulator.

For each program file it does what libxenon does at load (Xe_LoadShaderFromMemory, Xe_InstantiateShader and
Xe_ShaderApplyVFetchPatches, step for step, with the vertex format plat.c gives it), checks the file's sizes and fields,
writes the patched microcode for Mesa's freedreno disassembler, and then runs the microcode on test inputs with a small
Xenos interpreter and compares what it exports with what the Cg program computes.

The interpreter is only as right as its reading of the instruction fields, so it first runs libxenon's cube example,
whose vs.vsu and ps.psu the Microsoft compiler made from HLSL, and compares those with their HLSL. If the interpreter read
a field wrongly, the Microsoft programs would fail too.

check.py BUILD_DIR CUBE_FILES_DIR OUT_DIR. Exits 1 on any failure.
"""
import math
import os
import random
import struct
import sys

FAIL = []


def check(cond, what):
    print(("ok    " if cond else "FAIL  ") + what)
    if not cond:
        FAIL.append(what)


def u32(b, at):
    return struct.unpack_from(">I", b, at)[0]


# libxenon's xe.h
XE_TYPE = {"float2": 37, "float3": 57, "float4": 38, "ubyte4": 6}
SIZE = {6: 4, 37: 8, 38: 16, 57: 12}
COMPS = {6: 4, 37: 2, 38: 4, 57: 3}
USAGE = {"position": 0, "normal": 3, "texcoord": 5, "tangent": 6, "color": 10}


def load(blob, name, length_must_match=True):
    """Xe_LoadShaderFromMemory, Xe_InstantiateShader and Xe_GetShaderLength. Gives the program's fields and code."""
    magic, offset = u32(blob, 0), u32(blob, 4)
    off_constants, off_shader = u32(blob, 20), u32(blob, 24)
    check((magic >> 16) == 0x102A, f"{name}: magic {magic:08x} has 102a, as Xe_LoadShaderFromMemory wants")
    sh_off, sh_size = u32(blob, off_shader), u32(blob, off_shader + 4)
    program_control, context_misc = u32(blob, off_shader + 8), u32(blob, off_shader + 12)
    start = sh_off + offset
    length = sh_off + offset + sh_size  # Xe_GetShaderLength
    if length_must_match:
        check(length == len(blob), f"{name}: Xe_GetShaderLength {length} is the file's {len(blob)} bytes")
    check(sh_size % 12 == 0 and sh_size > 0, f"{name}: the microcode is {sh_size} bytes, whole 96-bit instructions")
    check(off_constants == 0, f"{name}: no literal constants for Xe_pUploadShaderConstants")
    code = bytearray(blob[start:start + sh_size])
    return {"magic": magic, "pc": program_control, "misc": context_misc, "code": code, "off_shader": off_shader,
            "is_vs": (magic & 0xFFFF) == 0x1101}


def patch(blob, prog, fmt, name):
    """Xe_ShaderApplyVFetchPatches, line for line. fmt is a list of (usage, index, type)."""
    data = prog["off_shader"]
    c = data + 8 * 4 - 8  # &data->unk1[2]
    skip = u32(blob, c)
    c += 4
    num = u32(blob, c)
    c += 4
    c += skip * 2 * 4
    stride = sum(SIZE[t] for _, _, t in fmt)
    check(stride % 4 == 0, f"{name}: the vertex format is {stride} bytes, whole dwords")
    stride //= 4
    code = prog["code"]
    fetched_to = 0
    patched = []
    for _ in range(num):
        p = u32(blob, c)
        c += 4
        typ, stream, insn = (p >> 12) & 0xF, (p >> 16) & 0xF, p & 0xFFF
        at = insn * 12
        check(at + 12 <= len(code) and (u32(code, at) & 31) == 0, f"{name}: patch {p:08x} points at a vertex fetch, instruction {insn}")
        v = [u32(code, at), u32(code, at + 4), u32(code, at + 8)]
        offset = 0
        j = 0
        while j < len(fmt):
            if fmt[j][0] == typ and fmt[j][1] == stream:
                break
            offset += SIZE[fmt[j][2]]
            j += 1
        check(j < len(fmt), f"{name}: the vertex format has usage {typ} index {stream}")
        if j == len(fmt):
            continue
        offset //= 4
        data_format = fmt[j][2]
        num_format = 0 if data_format == 6 else 1
        to_fetch = 1  # libxenon: "FIXME: prefetching doesn't always work."
        prefetch = to_fetch - 1
        fetched_to += to_fetch
        v[0] &= ~0x38000000
        v[1] &= ~(0x003F0000 | 0x00001000 | 0x00002000 | 0x40000000)
        v[2] &= ~(0x7FFFFF00 | 0x000000FF)
        v[2] |= offset << 8
        v[1] |= data_format << 16
        v[2] |= stride
        v[1] |= num_format << 13
        v[0] |= prefetch << 27
        nrcomp = COMPS[data_format]
        for comp in range(4):
            shift = comp * 3
            sw = (v[1] >> shift) & 7
            if sw < 4 and sw >= nrcomp:
                sw = 5 if sw == 3 else 4
            v[1] &= ~(7 << shift)
            v[1] |= sw << shift
        struct.pack_into(">III", code, at, v[0] & 0xFFFFFFFF, v[1] & 0xFFFFFFFF, v[2] & 0xFFFFFFFF)
        patched.append(insn)
    return patched


def to_le_words(code):
    return b"".join(struct.pack("<I", u32(code, i)) for i in range(0, len(code), 4))


# The interpreter. Fields follow Xenia's ucode.h.

def f32(x):
    return struct.unpack(">f", struct.pack(">f", x))[0]


def run(prog, temps, consts, vertex=None, texture=None):
    """Runs one invocation. temps: initial registers. vertex: (memory bytes, base, index, endian) for vfetch.
    Gives the exports: {'pos': [..], 'o0': [..], 'oC0': [..]}."""
    code = prog["code"]
    words = [u32(code, i) for i in range(0, len(code), 4)]
    regs = [list(temps.get(i, [0.0] * 4)) for i in range(64)]
    exports = {}
    cfs = []
    i = 0
    first_exec = None
    while True:
        d0, d1, d2 = words[i * 3: i * 3 + 3]
        a = (d0, d1 & 0xFFFF)
        b = ((d1 >> 16) | ((d2 << 16) & 0xFFFFFFFF), d2 >> 16)
        for w0, w1 in (a, b):
            op = (w1 >> 12) & 0xF
            cfs.append((op, w0, w1))
            if op in (1, 2) and first_exec is None:
                first_exec = w0 & 0xFFF
        i += 1
        if first_exec is not None and i >= first_exec:
            break
    ended = False
    allocs = []
    for op, w0, w1 in cfs:
        if op == 12:
            allocs.append(((w1 >> 9) & 3, w0 & 7))
            continue
        if op not in (0, 1, 2):
            raise ValueError(f"control flow opcode {op} isn't handled")
        if op == 0:
            continue
        address, count, sequence = w0 & 0xFFF, (w0 >> 12) & 7, (w0 >> 16) & 0xFFF
        for k in range(count):
            at = (address + k) * 3
            ins = words[at:at + 3]
            if (sequence >> (2 * k)) & 1:
                fetch(ins, regs, vertex, texture)
            else:
                alu(ins, regs, consts, exports, prog["is_vs"])
        if op == 2:
            ended = True
            break
    exports["_ended"] = ended
    exports["_allocs"] = allocs
    return exports


def swizzled(value, swz, rel=True):
    out = []
    for i in range(4):
        f = (swz >> (2 * i)) & 3
        out.append(value[(f + i) & 3] if rel else value[f])
    return out


def fetch(ins, regs, vertex, texture):
    w0, w1, w2 = ins
    opc = w0 & 31
    src, dst = (w0 >> 5) & 63, (w0 >> 12) & 63
    dst_swz = w1 & 0xFFF
    if opc == 0:
        const = ((w0 >> 20) & 31) * 3 + ((w0 >> 25) & 3)
        src_swz = (w0 >> 30) & 3
        fmt = (w1 >> 16) & 63
        num_format = (w1 >> 13) & 1
        stride, offset = w2 & 0xFF, (w2 >> 8) & 0x7FFFFF
        memory, base, consts_fetch = vertex
        fc = consts_fetch[const]
        endian = fc[1] & 3
        index = int(regs[src][src_swz])
        addr = (fc[0] & ~3) - base + (index * stride + offset) * 4

        def word(k):
            raw = memory[addr + 4 * k: addr + 4 * k + 4]
            if endian == 2:  # 8in32: the GPU reads the dword as big-endian
                return struct.unpack(">I", raw)[0]
            if endian == 0:
                return struct.unpack("<I", raw)[0]
            raise ValueError(f"endian mode {endian} isn't handled")
        if fmt in (57, 37, 38, 36):
            n = {36: 1, 37: 2, 57: 3, 38: 4}[fmt]
            comps = [struct.unpack(">f", struct.pack(">I", word(k)))[0] for k in range(n)]
        elif fmt == 6:
            v = word(0)
            comps = [((v >> (8 * k)) & 0xFF) / (255.0 if num_format == 0 else 1.0) for k in range(4)]
        else:
            raise ValueError(f"vertex format {fmt} isn't handled")
        comps = comps + [0.0] * (4 - len(comps))
    elif opc == 1:
        src_swz = (w0 >> 26) & 63
        coord = [regs[src][(src_swz >> (2 * k)) & 3] for k in range(3)]
        dim = (w2 >> 14) & 3
        if dim != 1:
            raise ValueError("only 2D texture fetches are handled")
        comps = list(texture(coord[0], coord[1]))
    else:
        raise ValueError(f"fetch opcode {opc} isn't handled")
    for k in range(4):
        s = (dst_swz >> (3 * k)) & 7
        if s == 7:
            continue
        regs[dst][k] = comps[s] if s < 4 else (0.0 if s == 4 else 1.0)


def alu(ins, regs, consts, exports, is_vs):
    w0, w1, w2 = ins
    vdst, sdst = w0 & 63, (w0 >> 8) & 63
    export = (w0 >> 15) & 1
    vmask, smask = (w0 >> 16) & 15, (w0 >> 20) & 15
    sopc = (w0 >> 26) & 63
    swz = [(w1 >> 16) & 0xFF, (w1 >> 8) & 0xFF, w1 & 0xFF]
    neg = [(w1 >> 26) & 1, (w1 >> 25) & 1, (w1 >> 24) & 1]
    if (w1 >> 27) & 3 or (w1 >> 29) & 1 or (w0 >> 6) & 1 or (w0 >> 14) & 1:
        raise ValueError("predication and relative addressing aren't handled")
    reg = [(w2 >> 16) & 0xFF, (w2 >> 8) & 0xFF, w2 & 0xFF]
    sel = [(w2 >> 31) & 1, (w2 >> 30) & 1, (w2 >> 29) & 1]
    vopc = (w2 >> 24) & 31

    def source(n):
        if sel[n]:
            v = list(regs[reg[n] & 63])
            if reg[n] & 0x80:
                v = [abs(x) for x in v]
        else:
            v = list(consts[reg[n]])
        v = swizzled(v, swz[n])
        return [-x for x in v] if neg[n] else v
    s1, s2, s3 = source(0), source(1), source(2)
    if vopc == 0:
        vres = [s1[k] + s2[k] for k in range(4)]
    elif vopc == 1:
        vres = [s1[k] * s2[k] for k in range(4)]
    elif vopc == 2:
        vres = [max(s1[k], s2[k]) for k in range(4)]
    elif vopc == 15:
        vres = [sum(s1[k] * s2[k] for k in range(4))] * 4
    elif vopc == 16:
        vres = [sum(s1[k] * s2[k] for k in range(3))] * 4
    else:
        raise ValueError(f"vector opcode {vopc} isn't handled")
    # Scalar ops read src3's first two swizzled components.
    if sopc == 5:
        sres = max(s3[0], s3[1])
    elif sopc == 50:
        sres = None  # RETAIN_PREV
    else:
        raise ValueError(f"scalar opcode {sopc} isn't handled")
    if export:
        if is_vs:
            name = "pos" if vdst == 62 else f"o{vdst}"
        else:
            name = f"oC{vdst}"
        out = exports.setdefault(name, [None] * 4)
        for k in range(4):
            vm, sm = (vmask >> k) & 1, (smask >> k) & 1
            if vm and sm:
                out[k] = 1.0
            elif vm:
                out[k] = vres[k]
            elif sm:
                out[k] = sres
        return
    for k in range(4):
        if (vmask >> k) & 1:
            regs[vdst][k] = vres[k]
    if sres is not None:
        for k in range(4):
            if (smask >> k) & 1:
                regs[sdst][k] = sres


def close(a, b, tol=1e-4):
    return all(x is not None and abs(x - y) <= tol * max(1.0, abs(y)) for x, y in zip(a, b))


def vertex_memory(fmt, vertices):
    """Packs vertices as plat.c does: big-endian floats, bytes as given."""
    out = bytearray()
    for v in vertices:
        for (_, _, t), value in zip(fmt, v):
            if t == 6:
                out += bytes(value)
            else:
                out += struct.pack(">" + "f" * len(value), *value)
    return out


def fetch_constants(base, length):
    # libxenon's VERTEX_FETCH for stream 0, which Xe_SetStreamSource puts at fetch constant 95.
    consts = {95: (base | 3, 0x10000002 | (length << 2))}
    return consts


def test_vs(prog, fmt, make_vertex, expect, name, consts_for=None, rounds=40):
    rng = random.Random(7)
    ok = True
    for r in range(rounds):
        verts = [make_vertex(rng) for _ in range(5)]
        memory = vertex_memory(fmt, verts)
        base = 0x10000
        fc = fetch_constants(base, len(memory))
        consts = consts_for(rng) if consts_for else {}
        consts = {k: consts.get(k, [0.0] * 4) for k in range(256)}
        for i, v in enumerate(verts):
            out = run(prog, {0: [float(i), 0.0, 0.0, 0.0]}, consts, (memory, base, fc))
            want = expect(v, consts)
            for key, value in want.items():
                if not close(out.get(key, [None] * 4), value):
                    ok = False
                    print(f"      {name} round {r} vertex {i} {key}: got {out.get(key)}, want {value}")
            if not out["_ended"]:
                ok = False
    check(ok, f"{name}: exports match on {rounds * 5} vertices")


def matrix_consts(rng):
    rows = [[rng.uniform(-3, 3) for _ in range(4)] for _ in range(4)]
    return {i: rows[i] for i in range(4)}


def main():
    build, cube_dir, out_dir = sys.argv[1], sys.argv[2], sys.argv[3]
    os.makedirs(out_dir, exist_ok=True)

    # The control: libxenon's cube example, compiled from HLSL by the Microsoft compiler.
    print("-- the cube example's vs.vsu and ps.psu, from the Microsoft compiler")
    cube_fmt = [(0, 0, 57), (3, 0, 57), (6, 0, 57), (10, 0, 6), (5, 0, 37)]  # its main.c
    blob = open(os.path.join(cube_dir, "vs.vsu"), "rb").read()
    vs = load(blob, "cube vs.vsu")
    patch(blob, vs, cube_fmt, "cube vs.vsu")
    open(os.path.join(out_dir, "cube_vs.le"), "wb").write(to_le_words(vs["code"]))

    def cube_vertex(rng):
        return ([rng.uniform(-5, 5) for _ in range(3)], [rng.uniform(-1, 1) for _ in range(3)], [0.0, 0.0, 0.0],
                [rng.randrange(256) for _ in range(4)], [rng.uniform(0, 1) for _ in range(2)])

    def cube_consts(rng):
        return {i: [rng.uniform(-3, 3) for _ in range(4)] for i in range(7)}

    def cube_expect(v, c):
        # modelView is c0..c3 and modelWorld c4..c6, each a column (HLSL's default packing), so
        # mul(transpose(modelView), vPos) is one dot product with each register, and the same for the normal.
        p = v[0] + [1.0]
        return {"pos": [sum(c[j][k] * p[k] for k in range(4)) for j in range(4)],
                "o0": [sum(c[4 + j][k] * v[1][k] for k in range(3)) for j in range(3)] + [None],
                "o1": [v[4][0], v[4][1], 0.0, 1.0]}
    # o0.w isn't written by the program; compare xyz only.
    def cube_expect3(v, c):
        e = cube_expect(v, c)
        return {"pos": e["pos"], "o1": e["o1"], "o0": e["o0"][:3]}
    test_vs(vs, cube_fmt, cube_vertex, cube_expect3, "cube vs.vsu", cube_consts)

    blob = open(os.path.join(cube_dir, "ps.psu"), "rb").read()
    ps = load(blob, "cube ps.psu")
    open(os.path.join(out_dir, "cube_ps.le"), "wb").write(to_le_words(ps["code"]))
    rng = random.Random(9)
    ok = True
    for r in range(200):
        n = [rng.uniform(-1, 1) for _ in range(3)] + [0.0]
        uv = [rng.uniform(0, 1), rng.uniform(0, 1), 0.0, 1.0]
        light = [rng.uniform(-1, 1) for _ in range(4)]
        tex = lambda u, v: (u * 0.5, v * 0.25, u + v, 0.75 - u * 0.1)
        consts = {k: [0.0] * 4 for k in range(256)}
        consts[0] = light
        out = run(ps, {0: n, 1: uv}, consts, None, tex)
        t = tex(uv[0], uv[1])
        d = sum(n[k] * light[k] for k in range(3))
        want = [d * t[0], d * t[1], d * t[2], t[3]]
        if not close(out.get("oC0", [None] * 4), want):
            ok = False
            print(f"      cube ps.psu round {r}: got {out.get('oC0')}, want {want}")
    check(ok, "cube ps.psu: res.rgb = dot(normal, light) * tex, res.a = tex.a, on 200 pixels")

    # Ours.
    print("-- the early shaders set, from xenos_asm.cpp")
    solid_fmt = [(USAGE["position"], 0, XE_TYPE["float3"]), (USAGE["color"], 0, XE_TYPE["ubyte4"])]
    sprite_fmt = [(USAGE["position"], 0, XE_TYPE["float3"]), (USAGE["texcoord"], 0, XE_TYPE["float2"])]
    progs = {}
    for name, fmt in (("solid_v.vsu", solid_fmt), ("solid_p.psu", None), ("sprite_v.vsu", sprite_fmt), ("sprite_p.psu", None)):
        blob = open(os.path.join(build, name), "rb").read()
        p = load(blob, name)
        if fmt:
            n = patch(blob, p, fmt, name)
            check(len(n) == len(fmt), f"{name}: {len(n)} vertex fetches patched, one for each input of the Cg program")
        progs[name] = p
        open(os.path.join(out_dir, name.replace(".", "_") + ".le"), "wb").write(to_le_words(p["code"]))
        pc = p["pc"]
        if p["is_vs"]:
            check((pc & 63) + 1 == 3, f"{name}: SQ_PROGRAM_CNTL says 3 registers, r0 to r2")
            check(((pc >> 20) & 15) + 1 == 1, f"{name}: SQ_PROGRAM_CNTL says 1 interpolator, the Cg program's one output")
            check(((pc >> 16) & 1) == 1, f"{name}: SQ_PROGRAM_CNTL has the vertex fetch resource bit")
            check(((pc >> 8) & 63) == 0 and (pc >> 27) == 0 and p["misc"] == 0, f"{name}: no pixel program fields set")
        else:
            check(((pc >> 8) & 63) + 1 == 1, f"{name}: SQ_PROGRAM_CNTL says 1 register, r0")
            check((pc & 0xFFFF00FF) == (2 << 27) and p["misc"] == 4, f"{name}: export mode and pixel centres as the cube's ps.psu")

    # solid_v: oPosition = mul(uMatrix, aPosition), oColour = aColour, with plat.c's bytes A, R, G, B.
    def solid_vertex(rng):
        return ([rng.uniform(-2000, 2000) for _ in range(3)], [255, rng.randrange(256), rng.randrange(256), rng.randrange(256)])

    def solid_expect(v, c):
        p = v[0] + [1.0]
        argb = v[1]
        return {"pos": [sum(c[j][k] * p[k] for k in range(4)) for j in range(4)],
                "o0": [argb[1] / 255, argb[2] / 255, argb[3] / 255, argb[0] / 255]}
    test_vs(progs["solid_v.vsu"], solid_fmt, solid_vertex, solid_expect, "solid_v.vsu", matrix_consts)

    def sprite_vertex(rng):
        return ([rng.uniform(0, 854) for _ in range(2)] + [0.0], [rng.uniform(0, 1), rng.uniform(0, 1)])

    def sprite_expect(v, c):
        p = v[0] + [1.0]
        return {"pos": [sum(c[j][k] * p[k] for k in range(4)) for j in range(4)], "o0": [v[1][0], v[1][1], 0.0, 1.0]}
    test_vs(progs["sprite_v.vsu"], sprite_fmt, sprite_vertex, sprite_expect, "sprite_v.vsu", matrix_consts)

    rng = random.Random(11)
    ok_s = ok_t = True
    consts = {k: [0.0] * 4 for k in range(256)}
    for r in range(200):
        colour = [rng.uniform(0, 1) for _ in range(4)]
        out = run(progs["solid_p.psu"], {0: colour}, consts)
        ok_s &= close(out.get("oC0", [None] * 4), colour) and out["_ended"]
        uv = [rng.uniform(0, 1), rng.uniform(0, 1), 0.0, 1.0]
        tex = lambda u, v: (u, v * 0.5, 0.25 + u * v, 1.0 - v)
        out = run(progs["sprite_p.psu"], {0: uv}, consts, None, tex)
        ok_t &= close(out.get("oC0", [None] * 4), list(tex(uv[0], uv[1]))) and out["_ended"]
    check(ok_s, "solid_p.psu: return colour, on 200 pixels")
    check(ok_t, "sprite_p.psu: return tex2D(sTexture, texCoord), on 200 pixels")

    # The flat matrix plat.c uses for rectangles and sprites takes pixel corners to the screen's corners.
    W, H = 854.0, 480.0
    flat = {0: [2 / W, 0, 0, -1], 1: [0, -2 / H, 0, 1], 2: [0, 0, 0, 0], 3: [0, 0, 0, 1]}
    flat = {k: flat.get(k, [0.0] * 4) for k in range(256)}
    corners = [([0.0, 0.0, 0.0], [0.0, 0.0]), ([W, H, 0.0], [1.0, 1.0])]
    memory = vertex_memory(sprite_fmt, corners)
    fc = fetch_constants(0x10000, len(memory))
    a = run(progs["sprite_v.vsu"], {0: [0.0] * 4}, flat, (memory, 0x10000, fc))["pos"]
    b = run(progs["sprite_v.vsu"], {0: [1.0, 0, 0, 0]}, flat, (memory, 0x10000, fc))["pos"]
    check(close(a, [-1, 1, 0, 1]) and close(b, [1, -1, 0, 1]), f"sprite_v.vsu: pixel (0,0) goes to {a[:2]} and (854,480) to {b[:2]}")

    if FAIL:
        print(f"{len(FAIL)} failed")
        sys.exit(1)
    print("all passed")


if __name__ == "__main__":
    main()
