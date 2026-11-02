// A small assembler for Xenos, the Xbox 360's GPU, for the early shaders class. There is no open compiler or assembler
// for Xenos programs, so the four programs of the set are written by hand in kXenos* (runtime_shaders.cpp) and this turns
// them into the files libxenon's Xe_LoadShaderFromMemory reads. It knows only what those four programs use.
//
// The microcode fields follow Xenia's ucode.h and Mesa's freedreno instr-a2xx.h, which agree on them. The file around the
// microcode is what libxenon reads: a header with magic 0x102a11xx, the program's size, SQ_PROGRAM_CNTL and SQ_CONTEXT_MISC,
// and one patch word for each vertex fetch, which libxenon rewrites to the vertex format at load. The rest of the file the
// Microsoft compiler writes, such as its constant table, nothing reads, so it isn't written. Where the hardware leaves a
// choice open, the choice is the one that compiler makes in libxenon's cube example (vs.vsu and ps.psu): an exec's
// predicate-clean bit, the vertex cache bit for each vertex fetch, the texture fetch's filter fields, and one empty
// instruction at the end.
//
// The syntax, one statement a line, `;` to the end of a line is a comment:
//   vs | ps                                   the program's kind; the first statement
//   exec | exece                              a clause, which runs the instructions after it; exece ends the program
//   alloc position | alloc interpolators N | alloc colors
//   vfetch rD.SWZ, r0.x, USAGE INDEX          USAGE is position, color or texcoord; SWZ takes xyzw01_ for each component
//   tfetch2d rD.SWZ, rS.xy, tfN
//   dp4 DST, SRC, SRC     mov DST, SRC
// A DST is rN, oPos, oN (an interpolator) or oC0, with an optional write mask. A SRC is rN or cN with an optional swizzle.
#include <cstdint>
#include <sstream>
#include <string>
#include <vector>

#include "early3d.hpp"

namespace molten {

namespace {

struct Operand {
  bool temp = true;
  bool exported = false;
  int reg = 0;
  uint32_t mask = 15;
  int swiz[4] = {0, 1, 2, 3};
};

struct Instr {
  bool fetch = false;
  uint32_t w[3] = {0, 0, 0};
};

struct Cf {
  int kind = 0;  // 0 nop, 1 exec, 2 exece, 12 alloc
  int alloc = 0;
  int size = 0;
  int first = 0;
  int count = 0;
};

std::string trim(const std::string& s) {
  size_t a = s.find_first_not_of(" \t\r");
  if (a == std::string::npos) return "";
  size_t b = s.find_last_not_of(" \t\r");
  return s.substr(a, b - a + 1);
}

std::vector<std::string> split_operands(const std::string& s) {
  std::vector<std::string> out;
  std::string cur;
  for (char c : s) {
    if (c == ',') {
      out.push_back(trim(cur));
      cur.clear();
    } else {
      cur += c;
    }
  }
  if (!trim(cur).empty()) out.push_back(trim(cur));
  return out;
}

int component(char c) {
  switch (c) {
    case 'x': return 0;
    case 'y': return 1;
    case 'z': return 2;
    case 'w': return 3;
    case '0': return 4;
    case '1': return 5;
    case '_': return 7;
    default: return -1;
  }
}

bool parse_number(const std::string& s, int& out) {
  if (s.empty()) return false;
  for (char c : s) {
    if (c < '0' || c > '9') return false;
  }
  out = std::stoi(s);
  return true;
}

// rN, cN, oPos, oN or oC0, then an optional .xyzw part: a mask for a destination, a swizzle for a source.
bool parse_operand(const std::string& text, bool dest, bool vs, Operand& op, std::string& error) {
  std::string name = text, tail;
  size_t dot = text.find('.');
  if (dot != std::string::npos) {
    name = text.substr(0, dot);
    tail = text.substr(dot + 1);
  }
  if (name == "oPos" && dest && vs) {
    op.exported = true;
    op.reg = 62;
  } else if (name == "oC0" && dest && !vs) {
    op.exported = true;
    op.reg = 0;
  } else if (name.size() > 1 && (name[0] == 'r' || name[0] == 'c' || (name[0] == 'o' && dest && vs))) {
    if (!parse_number(name.substr(1), op.reg)) {
      error = "not a register: " + text;
      return false;
    }
    op.temp = name[0] != 'c';
    op.exported = name[0] == 'o';
    if (op.temp && !op.exported && op.reg > 63) {
      error = "no such register: " + text;
      return false;
    }
    if (op.exported && op.reg > 15) {
      error = "no such interpolator: " + text;
      return false;
    }
    if (!op.temp && (dest || op.reg > 255)) {
      error = "a constant can't be written, and there are 256: " + text;
      return false;
    }
  } else {
    error = "not an operand here: " + text;
    return false;
  }
  if (tail.empty()) return true;
  if (tail.size() > 4) {
    error = "too many components: " + text;
    return false;
  }
  if (dest) {
    op.mask = 0;
    int last = -1;
    for (char c : tail) {
      int k = component(c);
      if (k < 0 || k > 3 || k <= last) {
        error = "a write mask is xyzw in order: " + text;
        return false;
      }
      op.mask |= 1u << k;
      last = k;
    }
    return true;
  }
  for (int i = 0; i < 4; i += 1) {
    int k = component(tail[i < (int)tail.size() ? i : tail.size() - 1]);
    if (k < 0 || k > 3) {
      error = "a swizzle is made of xyzw: " + text;
      return false;
    }
    op.swiz[i] = k;
  }
  return true;
}

// An ALU source swizzle is relative: each 2-bit field is how far that component's source is from it.
uint32_t alu_swizzle(const Operand& op) {
  uint32_t out = 0;
  for (int i = 0; i < 4; i += 1) out |= (uint32_t)((op.swiz[i] - i) & 3) << (2 * i);
  return out;
}

uint32_t source_reg(const Operand& op) { return (uint32_t)op.reg; }

// One ALU instruction: a vector operation with no scalar one (the scalar slot keeps its last value, RETAIN_PREV).
Instr alu(uint32_t opcode, const Operand& dst, const Operand& a, const Operand& b) {
  Instr in;
  in.w[0] = (uint32_t)dst.reg | (dst.exported ? 1u << 15 : 0) | (dst.mask << 16) | (50u << 26);
  in.w[1] = (alu_swizzle(b) << 8) | (alu_swizzle(a) << 16);
  // The unused third source is r0, as the Microsoft compiler leaves it.
  in.w[2] = (source_reg(b) << 8) | (source_reg(a) << 16) | (opcode << 24) | (1u << 29) | (b.temp ? 1u << 30 : 0) | (a.temp ? 1u << 31 : 0);
  return in;
}

uint32_t fetch_swizzle(const std::string& text, bool& ok) {
  ok = false;
  size_t dot = text.find('.');
  std::string tail = dot == std::string::npos ? "xyzw" : text.substr(dot + 1);
  if (tail.size() != 4) return 0;
  uint32_t out = 0;
  for (int i = 0; i < 4; i += 1) {
    int k = component(tail[i]);
    if (k < 0) return 0;
    out |= (uint32_t)k << (3 * i);
  }
  ok = true;
  return out;
}

void put32(std::string& out, uint32_t v) {
  out += (char)(v >> 24);
  out += (char)(v >> 16);
  out += (char)(v >> 8);
  out += (char)v;
}

}  // namespace

std::string xenos_assemble(const std::string& source, std::string& error) {
  std::istringstream lines(source);
  std::string line;
  int kind = -1;  // 1 vertex, 0 pixel
  std::vector<Cf> cfs;
  std::vector<Instr> code;
  std::vector<uint32_t> patches;
  int top_temp = 0, interpolators = 0, number = 0;
  auto fail = [&](const std::string& why) {
    error = "line " + std::to_string(number) + ": " + why;
    return std::string();
  };
  auto use_temp = [&](const Operand& op) {
    if (op.temp && !op.exported && op.reg > top_temp) top_temp = op.reg;
  };
  while (std::getline(lines, line)) {
    number += 1;
    size_t semi = line.find(';');
    if (semi != std::string::npos) line = line.substr(0, semi);
    line = trim(line);
    if (line.empty()) continue;
    std::string word = line.substr(0, line.find_first_of(" \t"));
    std::string rest = trim(line.substr(word.size()));
    if (kind < 0) {
      if (word != "vs" && word != "ps") return fail("a program starts with vs or ps");
      kind = word == "vs" ? 1 : 0;
      continue;
    }
    if (word == "exec" || word == "exece") {
      Cf cf;
      cf.kind = word == "exec" ? 1 : 2;
      cf.first = (int)code.size();
      cfs.push_back(cf);
      continue;
    }
    if (word == "alloc") {
      Cf cf;
      cf.kind = 12;
      if (rest == "position" && kind == 1) {
        cf.alloc = 1;
      } else if (rest == "colors" && kind == 0) {
        cf.alloc = 2;
      } else if (rest.rfind("interpolators ", 0) == 0 && kind == 1) {
        int n = 0;
        if (!parse_number(trim(rest.substr(14)), n) || n < 1 || n > 16) return fail("alloc interpolators takes 1 to 16");
        cf.alloc = 2;
        cf.size = n - 1;
        interpolators = n;
      } else {
        return fail("not an alloc for this kind of program: " + rest);
      }
      cfs.push_back(cf);
      continue;
    }
    if (cfs.empty() || cfs.back().kind == 12) return fail("an instruction has to follow exec or exece");
    std::vector<std::string> ops = split_operands(rest);
    Instr in;
    if (word == "vfetch") {
      if (kind != 1) return fail("vfetch is for a vertex program");
      if (ops.size() != 3) return fail("vfetch rD.swz, r0.x, usage index");
      Operand dst;
      bool ok = false;
      uint32_t swz = fetch_swizzle(ops[0], ok);
      if (!ok || !parse_operand(ops[0].substr(0, ops[0].find('.')), true, true, dst, error) || !dst.temp || dst.exported) return fail("vfetch writes a register, with four components: " + ops[0]);
      if (ops[1] != "r0.x") return fail("the vertex index is r0.x");
      std::istringstream u(ops[2]);
      std::string usage;
      int index_no = -1;
      u >> usage >> index_no;
      int type = usage == "position" ? 0 : usage == "texcoord" ? 5 : usage == "color" ? 10 : -1;
      if (type < 0 || index_no < 0 || index_no > 15) return fail("usage is position, texcoord or color, and an index");
      use_temp(dst);
      in.fetch = true;
      // Fetch constant 95 (31 * 3 + 2), which libxenon's Xe_SetStreamSource fills for stream 0. The format, stride and
      // offset are left 0, as libxenon writes them for the vertex format the program is used with.
      in.w[0] = ((uint32_t)dst.reg << 12) | (1u << 19) | (31u << 20) | (2u << 25);
      in.w[1] = swz;
      in.w[2] = 0;
      patches.push_back(((uint32_t)index_no << 16) | ((uint32_t)type << 12) | (uint32_t)code.size());
    } else if (word == "tfetch2d") {
      if (kind != 0) return fail("tfetch2d is for a pixel program");
      if (ops.size() != 3) return fail("tfetch2d rD.swz, rS.xy, tfN");
      Operand dst, src;
      bool ok = false;
      uint32_t swz = fetch_swizzle(ops[0], ok);
      if (!ok || !parse_operand(ops[0].substr(0, ops[0].find('.')), true, false, dst, error) || !dst.temp || dst.exported) return fail("tfetch2d writes a register: " + ops[0]);
      if (!parse_operand(ops[1], false, false, src, error) || !src.temp) return fail("tfetch2d reads a register: " + ops[1]);
      int unit = -1;
      if (ops[2].rfind("tf", 0) != 0 || !parse_number(ops[2].substr(2), unit) || unit > 31) return fail("a texture is tf0 to tf31");
      use_temp(dst);
      use_temp(src);
      uint32_t src_swz = (uint32_t)src.swiz[0] | ((uint32_t)src.swiz[1] << 2) | ((uint32_t)src.swiz[2] << 4);
      in.fetch = true;
      // Fetch only for pixels inside the primitive, the filters from the fetch constant, the computed LOD, 2D.
      in.w[0] = 1u | ((uint32_t)src.reg << 5) | ((uint32_t)dst.reg << 12) | (1u << 19) | ((uint32_t)unit << 20) | (src_swz << 26);
      in.w[1] = swz | (3u << 12) | (3u << 14) | (3u << 16) | (7u << 18) | (3u << 24) | (3u << 26) | (1u << 28);
      in.w[2] = 1u << 14;
    } else if (word == "dp4" || word == "mov") {
      size_t want = word == "dp4" ? 3 : 2;
      if (ops.size() != want) return fail(word + " takes " + std::to_string(want) + " operands");
      Operand dst, a, b;
      if (!parse_operand(ops[0], true, kind == 1, dst, error)) return fail(error);
      if (!parse_operand(ops[1], false, kind == 1, a, error)) return fail(error);
      if (word == "dp4" && !parse_operand(ops[2], false, kind == 1, b, error)) return fail(error);
      if (word == "mov") b = a;  // mov is max(a, a)
      if (dst.exported && dst.reg != 62 && kind == 1 && dst.reg >= interpolators) return fail("alloc interpolators doesn't cover " + ops[0]);
      if (!a.temp && !b.temp && a.reg != b.reg) return fail("two different constants in one instruction");
      use_temp(dst);
      use_temp(a);
      use_temp(b);
      in = alu(word == "dp4" ? 15u : 2u, dst, a, b);
    } else {
      return fail("unknown instruction: " + word);
    }
    if (cfs.back().count == 6) return fail("an exec holds at most 6 instructions");
    if (cfs.back().count > 0 && code.back().fetch != in.fetch) return fail("an exec holds only fetches or only ALU instructions");
    code.push_back(in);
    cfs.back().count += 1;
  }
  if (kind < 0) return fail("empty program");
  if (cfs.empty() || cfs.back().kind != 2) return fail("a program ends with an exece clause");
  for (const Cf& cf : cfs) {
    if (cf.kind != 12 && cf.count == 0) return fail("an empty exec");
  }
  if (cfs.size() % 2 == 1) cfs.push_back(Cf{});
  const uint32_t base = (uint32_t)cfs.size() / 2;

  // Two control flow instructions take three dwords, 48 bits each.
  std::vector<uint32_t> words;
  bool after_fetch = false;
  for (size_t i = 0; i < cfs.size(); i += 2) {
    uint64_t half[2];
    for (int j = 0; j < 2; j += 1) {
      const Cf& cf = cfs[i + j];
      uint64_t lo = 0, hi = 0;
      if (cf.kind == 1 || cf.kind == 2) {
        uint32_t sequence = 0, vc = 0;
        bool fetches = code[cf.first].fetch;
        for (int k = 0; k < cf.count; k += 1) {
          if (fetches) sequence |= 1u << (2 * k);
          if (fetches && (code[cf.first + k].w[0] & 31u) == 0) vc |= 1u << k;  // a vertex fetch
        }
        // The first ALU instruction after fetches waits for them.
        if (!fetches && after_fetch) sequence |= 2u;
        after_fetch = fetches;
        lo = (base + (uint32_t)cf.first) | ((uint32_t)cf.count << 12) | (sequence << 16) | ((vc & 15u) << 28);
        hi = (vc >> 4) | (1u << 9) | ((uint32_t)cf.kind << 12);
      } else if (cf.kind == 12) {
        lo = (uint32_t)cf.size;
        hi = ((uint32_t)cf.alloc << 9) | (12u << 12);
      }
      half[j] = lo | (hi << 32);
    }
    words.push_back((uint32_t)half[0]);
    words.push_back((uint32_t)(half[0] >> 32) | ((uint32_t)half[1] << 16));
    words.push_back((uint32_t)(half[1] >> 16));
  }
  for (const Instr& in : code) {
    words.push_back(in.w[0]);
    words.push_back(in.w[1]);
    words.push_back(in.w[2]);
  }
  for (int k = 0; k < 3; k += 1) words.push_back(0);
  for (uint32_t& p : patches) p += base;

  // SQ_PROGRAM_CNTL: registers used minus 1, and for a vertex program the fetch resource bit and interpolators minus 1.
  // A pixel program's export mode is 2 and SQ_CONTEXT_MISC samples at pixel centres, as in the cube example's ps.psu.
  uint32_t program_control = 0, context_misc = 0;
  if (kind == 1) {
    if (interpolators == 0) return fail("a vertex program exports at least one interpolator");
    program_control = (uint32_t)top_temp | (1u << 16) | ((uint32_t)(interpolators - 1) << 20);
  } else {
    program_control = ((uint32_t)top_temp << 8) | (2u << 27);
    context_misc = 4;
  }
  const uint32_t size = (uint32_t)words.size() * 4;
  const uint32_t header = 36, data_at = header, data = 32 + 4 * (uint32_t)patches.size();
  const uint32_t code_at = (data_at + data + 15u) & ~15u;
  std::string out;
  put32(out, kind == 1 ? 0x102a1101u : 0x102a1100u);
  put32(out, code_at);  // where the microcode starts
  put32(out, size);
  put32(out, 0);
  put32(out, 0);
  put32(out, 0);        // no literal constants
  put32(out, data_at);  // the program's block
  put32(out, 0);
  put32(out, 0);
  put32(out, 0);  // microcode offset from code_at
  put32(out, size);
  put32(out, program_control);
  put32(out, context_misc);
  put32(out, 0);
  put32(out, 0);
  put32(out, 0);  // nothing to skip before the patches
  put32(out, (uint32_t)patches.size());
  for (uint32_t p : patches) put32(out, p);
  while (out.size() < code_at) out += '\0';
  for (uint32_t w : words) put32(out, w);
  return out;
}

}  // namespace molten
