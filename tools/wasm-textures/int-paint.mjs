// native/parts/src/textures-int.cpp in JavaScript, line for line, so integer maths can be timed in JS as well as in WASM.
// A Q16 product is an exact double below 2 ** 53, so Math.floor(a * b / 65536) is the C++'s arithmetic shift, and Math.trunc(a * 65536 / b) is its division.
const ONE = 65536;
const kPow24 = [0,16,84,223,446,761,1179,1707,2353,3121,4019,5052,6225,7544,9012,10635,12417,14361,16473,18755,21213,23848,26665,29667,32857,36239,39816,43591,47566,51746,56132,60728,65536,70559,75800,81261,86945,92855,98992,105360,111960,118796,125869,133182,140736,148535,156581,164875,173420,182218,191270,200580,210149,219979,230073,240431,251056,261951,273116,284554,296267,308256,320524,333071,345901];
const kPow85 = [0,3444,6208,8763,11191,13528,15795,18007,20171,22295,24384,26442,28471,30476,32457,34418,36358,38281,40187,42077,43952,45813,47661,49496,51319,53131,54933,56723,58504,60275,62038,63791,65536];
const kRamps = [[[[13,12,13],[23,20,18],[29,24,21],[34,28,24],[39,31,26],[44,35,29],[50,39,32],[57,44,35],[65,50,39],[75,57,44],[88,66,51],[108,81,62]],[[13,12,13],[23,20,18],[29,24,21],[34,28,24],[39,31,26],[44,35,29],[50,39,32],[57,44,35],[65,50,39],[75,57,44],[88,66,51],[108,81,62]]],[[[14,34,11],[27,49,13],[36,59,14],[44,68,16],[52,78,18],[61,88,21],[71,99,25],[81,111,29],[93,123,32],[107,137,35],[123,151,39],[146,171,49]],[[8,26,12],[16,38,16],[21,45,19],[25,51,21],[30,58,24],[36,65,28],[43,74,32],[50,84,37],[59,94,43],[68,105,48],[83,120,46],[123,152,45]]],[[[48,20,6],[72,29,7],[87,36,6],[100,42,8],[113,47,8],[125,54,9],[140,62,11],[156,72,13],[174,83,16],[190,95,18],[208,108,20],[226,130,28]],[[43,16,9],[59,20,12],[70,23,14],[80,25,15],[91,27,17],[102,30,19],[115,35,21],[129,38,25],[143,42,27],[159,47,29],[172,53,33],[192,66,38]]],[[[42,15,26],[61,22,38],[78,30,49],[95,40,61],[112,51,74],[130,63,88],[148,76,103],[166,91,119],[184,108,136],[201,127,154],[217,149,173],[232,176,196]],[[44,20,36],[64,29,51],[82,39,65],[99,50,79],[116,62,94],[134,75,109],[152,89,125],[170,105,142],[187,122,159],[203,142,177],[219,164,195],[235,192,215]]],[[[31,49,64],[58,81,101],[84,108,130],[110,135,158],[138,159,181],[162,179,197],[182,195,209],[199,208,220],[212,218,227],[222,226,232],[229,231,236],[237,237,240]],[[31,49,64],[58,81,101],[84,108,130],[110,135,158],[138,159,181],[162,179,197],[182,195,209],[199,208,220],[212,218,227],[222,226,232],[229,231,236],[237,237,240]]]];

const mul = (a, b) => Math.floor((a * b) / 65536);
const div = (a, b) => Math.trunc((a * 65536) / b);
const clamp01 = (t) => (t < 0 ? 0 : t > ONE ? ONE : t);
const idiv = (a, b) => Math.trunc(a / b);
const smooth = (a, b, t) => {
  const x = clamp01(div(t - a, b - a));
  return mul(mul(x, x), 3 * ONE - 2 * x);
};
const isin = (turn) => {
  const t = turn & 0xffff, q = t >> 14;
  let x = (t & 0x3fff) << 2;
  if (q & 1) x = ONE - x;
  const x2 = mul(x, x), s = mul(x, 102874 - mul(x2, 41906 - mul(x2, 4568)));
  return q & 2 ? -s : s;
};
export { isin };
const icos = (turn) => isin(turn + 16384);
const iatan2 = (y, x) => {
  const ax = Math.abs(x), ay = Math.abs(y);
  if (ax === 0 && ay === 0) return 0;
  const steep = ay > ax, z = steep ? div(ax, ay) : div(ay, ax);
  let a = mul(z, 8192 + mul(ONE - z, 2552 + mul(z, 691)));
  if (steep) a = 16384 - a;
  if (x < 0) a = 32768 - a;
  return y < 0 ? -a : a;
};
const pow24 = (x) => {
  const v = Math.min(x, 2 * ONE - 1), i = v >> 11, f = (v & 2047) << 5;
  return kPow24[i] + mul(kPow24[i + 1] - kPow24[i], f);
};
const pow85 = (x) => {
  const v = Math.min(x, ONE - 1), i = v >> 11, f = (v & 2047) << 5;
  return kPow85[i] + mul(kPow85[i + 1] - kPow85[i], f);
};

const random = (seed) => {
  let s = seed >>> 0 || 1;
  return () => {
    s = (s + 0x6d2b79f5) >>> 0;
    let t = Math.imul(s ^ (s >>> 15), 1 | s);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) >>> 16;
  };
};
const noise = (rand, size) => {
  const stride = size + 1, grid = new Int32Array(stride * stride);
  for (let i = 0; i < grid.length; i += 1) grid[i] = rand();
  return (x, y) => {
    const gx = clamp01(x) * size, gy = clamp01(y) * size, ix = Math.min(size - 1, gx >> 16), iy = Math.min(size - 1, gy >> 16);
    const fx = gx - (ix << 16), fy = gy - (iy << 16), sx = mul(mul(fx, fx), 3 * ONE - 2 * fx), sy = mul(mul(fy, fy), 3 * ONE - 2 * fy);
    const g = iy * stride + ix, upper = grid[g] + mul(grid[g + 1] - grid[g], sx), lower = grid[g + stride] + mul(grid[g + stride + 1] - grid[g + stride], sx);
    return upper + mul(lower - upper, sy);
  };
};
const knots = (table, t) => {
  let i = 1;
  while (i < table.length - 1 && t > table[i][0]) i += 1;
  const a = table[i - 1][0], va = table[i - 1][1], b = table[i][0], vb = table[i][1];
  return va + mul(vb - va, clamp01(div(t - a, b - a)));
};
const shadeRows = (block, table) => {
  for (let y = 0; y < block.side; y += 1) {
    const f = knots(table, idiv((2 * y + 1) << 15, block.side));
    for (let x = 0; x < block.side; x += 1) block.field[y * block.side + x] = mul(block.field[y * block.side + x], f);
  }
};
const PLATE = [[0, 22282], [4588, 39322], [18350, 56361], [39322, 48497], [47186, 34079], [60293, 26214], [65536, 3932]];
const BARK_ROWS = [[0, 76022], [11141, 65536], [52429, 65536], [65536, 52429]];
const SNOW_ROWS = [[0, 65536], [19661, 64225], [39322, 58982], [47186, 40632], [65536, 31457]];

function bark(b, rand, variance) {
  const { n, side, field } = b, grain = noise(rand, 24);
  for (let c = 0; c < b.columns; c += 1) {
    const x0 = c * n;
    let y0 = -(mul(rand(), n * 91750) >> 16);
    while (y0 < side) {
      const length = (n * (ONE + mul(rand(), ONE + variance)) + 32768) >> 16, y1 = y0 + length;
      const gain = ONE + mul(mul(rand() - 32768, 15729), 32768 + variance);
      const furrows = [], count = 2 + (mul(rand(), 144179) >> 16);
      for (let k = 0; k < count; k += 1) {
        const t = (k << 16) + 32768 + mul(rand() - 32768, 39322);
        const x = 2 + ((idiv(t, count) * (n - 5) + 32768) >> 16);
        const reach = (length * (29491 + mul(rand(), 36045)) + 32768) >> 16;
        furrows.push(rand() < 39322 ? { x, from: y0 + 1, to: y0 + 1 + reach } : { x, from: y1 - 1 - reach, to: y1 - 1 });
      }
      for (let y = Math.max(0, y0); y < Math.min(side, y1); y += 1) {
        const along = idiv((y - y0) << 16, length), walls = [0];
        let open = 1;
        for (let k = 0; k < count; k += 1) {
          if (y < furrows[k].from || y >= furrows[k].to) continue;
          let at = open;
          while (at > 1 && walls[at - 1] > furrows[k].x) { walls[at] = walls[at - 1]; at -= 1; }
          walls[at] = furrows[k].x;
          open += 1;
        }
        walls[open] = n - 1;
        for (let x = 0; x < n; x += 1) {
          let t = mul(knots(PLATE, idiv(x << 16, n - 1)), gain), inFurrow = false;
          for (let k = 1; k < open; k += 1) inFurrow = inFurrow || walls[k] === x;
          if (inFurrow) t = mul(t, 27525);
          else {
            let w = 0;
            while (x > walls[w + 1]) w += 1;
            const a = walls[w], e = walls[w + 1], r = idiv((x - a) << 16, Math.max(1, e - a));
            t = mul(t, 53740 + mul(mul(23593, isin(Math.min(ONE, mul(r, 81920)) >> 1)), ONE - mul(22938, r)));
          }
          if (y === y0) t = mul(t, 9830);
          else if (y === y0 + 1) t = mul(t, x > 0 && x < n - 1 ? 73402 : 39322);
          else if (y === y1 - 1) t = mul(t, 47186);
          t = mul(t, ONE - mul(7864, along));
          t += mul(grain(idiv((x0 + x) << 16, side), mul(idiv(y << 16, side), 22938)) - 32768, 9175);
          field[y * side + x0 + x] = t;
        }
      }
      y0 = y1;
    }
  }
  shadeRows(b, BARK_ROWS);
}

const leanOf = (rand, share) => (rand() < share ? 45875 + mul(rand(), 19661) : mul(rand(), 19661));

function leaves(b, rand, variance, size, share) {
  const { n, side, field, columns } = b, cells = columns * columns, cover = new Uint8Array(side * side), ground = noise(rand, columns * 3), cellLean = new Int32Array(cells);
  for (let cell = 0; cell < cells; cell += 1) cellLean[cell] = leanOf(rand, share);
  for (let y = 0; y < side; y += 1) {
    for (let x = 0; x < side; x += 1) {
      const v = idiv((2 * (y % n) + 1) << 15, n), edge = Math.min(x % n, y % n, n - 1 - (x % n), n - 1 - (y % n));
      const rim = 16384 + mul(49152, smooth(-32768, 163840, edge << 16));
      field[y * side + x] = mul(rim, 26214 + mul(5243, ONE - v) + mul(ground(idiv(x << 16, side), idiv(y << 16, side)) - 32768, 10486));
      b.lean[y * side + x] = cellLean[idiv(y, n) * columns + idiv(x, n)];
    }
  }
  const rosettes = [];
  for (let cell = 0; cell < cells; cell += 1) {
    const cx = (cell % columns) * n, cy = idiv(cell, columns) * n;
    const r = mul(n * size, ONE + mul(mul(rand() - 32768, 19661), 32768 + variance));
    const px = (cx << 16) + n * (32768 + mul(rand() - 32768, 13107));
    const py = (cy << 16) + n * (30147 + mul(rand() - 32768, 9175));
    rosettes.push({ x: px, y: py, r, lean: cellLean[cell] });
    if (rand() < 7864 + mul(variance, 13107)) {
      const right = rand() < 32768;
      const qx = (cx << 16) + (right ? n << 16 : n * (19661 + mul(rand(), 26214)));
      const qy = (cy << 16) + (right ? n * (19661 + mul(rand(), 32768)) : n << 16);
      rosettes.push({ x: qx, y: qy, r: mul(r, 40632), lean: cellLean[cell] });
    }
  }
  for (const rosette of rosettes) {
    const leavesIn = 5 + (mul(rand(), 3 * ONE) >> 16), turn = rand(), list = [];
    for (let i = 0; i < leavesIn; i += 1) {
      const angle = turn + idiv(i << 16, leavesIn) + mul(rand() - 32768, 5215);
      const reach = mul(rosette.r, 34079 + mul(rand(), 7864));
      const l = { x: rosette.x + mul(icos(angle), reach), y: rosette.y + mul(isin(angle), reach), along: mul(rosette.r, 34079 + mul(rand(), 6554)), across: mul(rosette.r, 27525 + mul(rand(), 5243)), angle, lobes: 5 + (mul(rand(), 2 * ONE) >> 16), tone: 55050 + mul(rand(), 10486) };
      let at = i;
      while (at > 0 && list[at - 1].y > l.y) { list[at] = list[at - 1]; at -= 1; }
      list[at] = l;
    }
    const heart = mul(rosette.r, 20972);
    list[leavesIn] = { x: rosette.x, y: rosette.y, along: heart, across: heart, angle: 0, lobes: 5, tone: 62259 };
    const reachMax = mul(rosette.r, 85197), yFrom = (rosette.y - reachMax) >> 16, yTo = rosette.y + reachMax, xFrom = (rosette.x - reachMax) >> 16, xTo = rosette.x + reachMax;
    for (let li = 0; li <= leavesIn; li += 1) {
      const l = list[li];
      for (let y = yFrom; (y << 16) <= yTo; y += 1) {
        for (let x = xFrom; (x << 16) <= xTo; x += 1) {
          if (x < 0 || y < 0 || x >= side || y >= side) continue;
          const dx = (x << 16) + 32768 - l.x, dy = (y << 16) + 32768 - l.y, c = icos(l.angle), s = isin(l.angle);
          const a = div(mul(dx, c) + mul(dy, s), l.along), e = div(mul(dy, c) - mul(dx, s), l.across);
          const outline = ONE + mul(6554, icos(iatan2(e, a) * l.lobes)) - mul(7864, Math.max(0, -a)), r2 = a * a + e * e;
          if (outline <= 0 || r2 > outline * outline) continue;
          const lit = clamp01(32768 - mul(div(dx + dy, l.along + l.across), 58982)), rib = Math.abs(mul(e, l.across)) < 36045 && a < 45875;
          const inner = outline - 13107, i = y * side + x, rim = r2 > inner * inner ? 45875 : ONE;
          field[i] = mul(mul(mul(39322 + mul(26214, lit), l.tone), rim), rib ? 57672 : ONE) + 16384;
          b.lean[i] = rosette.lean;
          cover[i] = 1;
        }
      }
    }
  }
  for (let y = side - 1; y > 0; y -= 1) {
    for (let x = side - 1; x > 0; x -= 1) {
      const i = y * side + x;
      if (cover[i] === 0 && cover[i - side - 1] === 1) field[i] = mul(field[i], 45875);
    }
  }
}

function snow(b, rand, variance) {
  const { n, side, field, columns } = b, cells = columns * columns, drift = noise(rand, columns * 2);
  for (let cell = 0; cell < cells; cell += 1) {
    const cx = (cell % columns) * n, cy = idiv(cell, columns) * n;
    const hx = 32768 + mul(mul(rand() - 32768, 6554), 32768 + variance), hy = 27525 + mul(rand() - 32768, 6554);
    const gain = ONE + mul(mul(rand() - 32768, 6554), 32768 + variance), phase = rand() * 6, spacing = 294912 + mul(rand(), 98304);
    const lumps = [];
    for (let k = 0; k < 4; k += 1) lumps.push([rand(), 1638 + mul(mul(rand(), 2294), 32768 + variance)]);
    for (let y = 0; y < n; y += 1) {
      for (let x = 0; x < n; x += 1) {
        const u = idiv((2 * x + 1) << 15, n), v = idiv((2 * y + 1) << 15, n), angle = iatan2(v - hy, u - hx);
        let lump = 0;
        for (let k = 0; k < 4; k += 1) lump += mul(lumps[k][1], isin(angle * (k + 2) + lumps[k][0]));
        const d = pow24(div(Math.abs(u - hx), 39322)) + pow24(div(Math.abs(v - hy), v < hy ? 36045 : 60293)) + lump;
        const pillow = mul(mul(23593 + mul(41943, pow85(smooth(0, ONE, ONE - d))), 56361 + mul(9175, smooth(0, 19661, v))), ONE - mul(13107, smooth(22938, ONE, v)));
        const crease = div(x * 39322 - ((n - y) << 16) + phase, spacing) & 0xffff, wind = crease < 13107 ? -3277 : crease < 26214 ? 1311 : 0;
        const X = cx + x, Y = cy + y;
        field[Y * side + X] = mul(pillow + mul(wind, smooth(19661, 45875, pillow)), gain) + mul(drift(idiv(X << 16, side), idiv(Y << 16, side)) - 32768, 3932);
      }
    }
  }
  shadeRows(b, SNOW_ROWS);
}

function colour(b, ramps, cellGain, out, width, ox, oy) {
  const { side, n, columns, field, lean } = b, count = side * side;
  const key = new Uint32Array(count), tally = new Uint32Array(2048);
  let order = new Uint32Array(count), spare = new Uint32Array(count);
  for (let i = 0; i < count; i += 1) {
    order[i] = i;
    key[i] = (mul(field[i], cellGain[idiv(idiv(i, side), n) * columns + idiv(i % side, n)]) ^ 0x80000000) >>> 0;
  }
  for (let pass = 0; pass < 3; pass += 1) {
    const shift = pass * 11;
    tally.fill(0);
    for (let i = 0; i < count; i += 1) tally[(key[i] >>> shift) & 2047] += 1;
    let sum = 0;
    for (let i = 0; i < 2048; i += 1) { const c = tally[i]; tally[i] = sum; sum += c; }
    for (let i = 0; i < count; i += 1) { const v = order[i], d = (key[v] >>> shift) & 2047; spare[tally[d]] = v; tally[d] += 1; }
    const swap = order; order = spare; spare = swap;
  }
  for (let rank = 0; rank < count; rank += 1) {
    const i = order[rank], w = lean[i], p = Math.trunc(((2 * rank + 1) * 12 * 32768) / count) - 32768;
    const s = Math.max(0, Math.min(10, p >> 16)), f = clamp01(p - (s << 16)), o = ((oy + idiv(i, side)) * width + ox + i % side) * 3;
    for (let k = 0; k < 3; k += 1) {
      const r = ramps[0][s][k] * 65536 + (ramps[0][s + 1][k] - ramps[0][s][k]) * f, a = ramps[1][s][k] * 65536 + (ramps[1][s + 1][k] - ramps[1][s][k]) * f;
      out[o + k] = Math.floor((r * (ONE - w) + a * w + 2147483648) / 4294967296);
    }
  }
}

/** Same arguments as the part's kt_paint. Families are a list of 0..4 here. */
export function intPaint(families, columns, pixels, size, seed, variance) {
  const count = families.length, blocks = count === 1 ? 1 : count <= 4 ? 2 : 3, rows = idiv(count + blocks - 1, blocks), side = columns * pixels;
  const artW = blocks * side, artH = rows * side, width = size, height = idiv(size * artH * 2 + artW, artW * 2), art = new Uint8Array(artW * artH * 3), rgba = new Uint8Array(width * height * 4);
  families.forEach((family, f) => {
    const rand = random(Math.imul(seed >>> 0, 0x9e3779b1) ^ Math.imul(f + 1, 0x85ebca6b));
    const b = { n: pixels, columns, side, field: new Int32Array(side * side), lean: new Int32Array(side * side) };
    if (family === 0) bark(b, rand, variance);
    else if (family === 1) leaves(b, rand, variance, 28836, 26214);
    else if (family === 2) leaves(b, rand, variance, 30802, 16384 + mul(variance, 6554));
    else if (family === 3) leaves(b, rand, variance, 27525, 22938);
    else snow(b, rand, variance);
    const cellGain = new Int32Array(columns * columns);
    for (let c = 0; c < cellGain.length; c += 1) cellGain[c] = ONE + mul(mul(rand() - 32768, 10486), variance);
    colour(b, kRamps[family], cellGain, art, artW, (f % blocks) * side, idiv(f, blocks) * side);
  });
  for (let y = 0; y < height; y += 1) {
    const ay = Math.min(artH - 1, idiv(y * artH, height));
    for (let x = 0; x < width; x += 1) {
      const ax = Math.min(artW - 1, idiv(x * artW, width)), a = (ay * artW + ax) * 3, o = (y * width + x) * 4;
      rgba[o] = art[a]; rgba[o + 1] = art[a + 1]; rgba[o + 2] = art[a + 2]; rgba[o + 3] = 255;
    }
  }
  return { width, height, rgba };
}
