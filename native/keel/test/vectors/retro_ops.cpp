// The ops behind the byte layouts and cartridge codecs: vectors/tools/retro-ops.ts, op for op.
#include <cmath>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "keel/codec.hpp"
#include "keel/retro.hpp"
#include "keel/schema.hpp"
#include "keel/sha256.hpp"
#include "vectors/maths_draw.hpp"
#include "vectors/vectors.hpp"

namespace keel::vectors {
namespace {

template <class T>
std::string sha(const std::vector<T>& a) {
  return s(sha256_hex(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(a.data()), a.size() * sizeof(T))));
}
std::uint8_t byte(double r) { return static_cast<std::uint8_t>(std::floor(r * 256)); }

Bytes bytes_of(Draw& r, std::size_t n) {
  Bytes out(n);
  std::uint8_t held = 0;
  for (std::size_t i = 0; i < n; ++i) {
    const double x = r();
    if (x < 0.15) held = byte(r());
    else if (x < 0.3) held = 0;
    if (r() < 0.08) out[i] = byte(r());
    else out[i] = held;
  }
  return out;
}
std::vector<Bytes> frame_run(Draw& r, std::size_t n) {
  std::vector<Bytes> out{bytes_of(r, 256)};
  while (out.size() < n) {
    Bytes f = out.back();
    for (int k = static_cast<int>(std::floor(r() * 40)); k > 0; --k) {
      const auto at = static_cast<std::size_t>(std::floor(r() * 256));
      f[at] = byte(r());
    }
    out.push_back(std::move(f));
  }
  return out;
}
Bytes floats(Draw& r, std::size_t stride, std::size_t rows) {
  const std::size_t words = stride / 4;
  std::vector<float> out(rows * words), step(words), base(words);
  std::size_t row = 0;
  while (row < rows) {
    const double kind = r();
    const auto span = static_cast<std::size_t>(1 + std::floor(r() * 12));
    for (std::size_t w = 0; w < words; ++w) {
      base[w] = static_cast<float>((r() - 0.5) * 64);
      step[w] = kind < 0.4 ? static_cast<float>((std::floor(r() * 9) - 4) / 8) : 0.f;
    }
    for (std::size_t i = 0; i < span && row < rows; ++i, ++row) {
      for (std::size_t w = 0; w < words; ++w) {
        out[row * words + w] = kind < 0.75 ? static_cast<float>(static_cast<double>(base[w]) + static_cast<double>(step[w]) * static_cast<double>(i)) : static_cast<float>((r() - 0.5) * 8);
      }
    }
  }
  const auto* p = reinterpret_cast<const std::uint8_t*>(out.data());
  return Bytes(p, p + out.size() * 4);
}
Bytes joined(const std::vector<Bytes>& list) {
  Bytes out;
  for (const Bytes& x : list) out.insert(out.end(), x.begin(), x.end());
  return out;
}

}  // namespace

void add_retro_ops(Table& t) {
  t["codec.base64"] = [](const Tokens& in) {
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
    const std::string text = to_base64(bytes_of(r, u(in.at(1))));
    return Tokens{s(text), sha(from_base64(text))};
  };
  // The answer carries both schemas: the writer's and reader's bytes are outputs to the TS and inputs here, so the op replays them.
  t["codec.compat-of"] = [](const Tokens& in) {
    const auto type = [](const std::string& text) { return schema::decode_schema(from_base64(text)); };
    const schema::Compatibility c = schema::compatibility(type(s_of(in.at(0))), type(s_of(in.at(1))));
    std::string problems, warnings;
    for (const std::string& x : c.problems) problems += (problems.empty() ? "" : "\n") + x;
    for (const std::string& x : c.warnings) warnings += (warnings.empty() ? "" : "\n") + x;
    return Tokens{u(c.ok ? 1 : 0), s(problems), s(warnings)};
  };
  t["codec.columns"] = [](const Tokens& in) {
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
    const int stride = static_cast<int>(u(in.at(1)));
    const bool is_signed = u(in.at(3)) == 1;
    const Bytes raw = bytes_of(r, static_cast<std::size_t>(stride) * u(in.at(2)));
    const Bytes e = encode_byte_columns(raw, stride, is_signed);
    return Tokens{sha(raw), sha(e), sha(decode_byte_columns(e, stride, is_signed))};
  };
  t["codec.float-runs"] = [](const Tokens& in) {
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
    const Bytes raw = floats(r, u(in.at(1)), u(in.at(2)));
    const int stride = static_cast<int>(u(in.at(1)));
    const auto e = encode_float32_runs(raw, stride);
    if (!e) return Tokens{u(0)};
    return Tokens{u(e->size()), sha(*e), sha(decode_float32_runs(*e, raw.size(), stride))};
  };
  t["codec.banks"] = [](const Tokens& in) {
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
    const auto bank = static_cast<int>(u(in.at(2)));
    std::vector<Bytes> records;
    for (unsigned long long i = 0; i < u(in.at(1)); ++i) {
      const auto n = static_cast<std::size_t>(1 + std::floor(r() * bank));
      records.push_back(bytes_of(r, n));
    }
    const PackedBankRecords p = pack_bank_records(records, bank);
    std::string where;
    for (const BankRecordLocation& l : p.locations) where += (where.empty() ? "" : ",") + std::to_string(l.bank) + ":" + std::to_string(l.offset);
    return Tokens{u(p.banks.size()), s(where), u(p.payload_bytes), u(p.padding_bytes), sha(joined(p.banks))};
  };
  t["retro.frame"] = [](const Tokens& in) {
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
    const Bytes p = encode_retro_frame(bytes_of(r, 256));
    return Tokens{u(p[0]), u(p.size()), sha(p), sha(decode_retro_frame(p))};
  };
  t["retro.clip"] = [](const Tokens& in) {
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
    const std::vector<Bytes> list = frame_run(r, u(in.at(1)));
    const int views = static_cast<int>(u(in.at(2)));
    const RetroClip c = views ? encode_retro_clip(list, views, static_cast<int>(u(in.at(3)))) : encode_retro_clip_adaptive(list);
    std::vector<Bytes> back;
    for (int i = 0; i < c.frames; ++i) back.push_back(decode_retro_clip_frame(c, i));
    return Tokens{sha(c.data), sha(c.offsets), sha(c.bases), sha(joined(back))};
  };
  t["retro.asset"] = [](const Tokens& in) {
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
    RetroAsset asset;
    asset.frames = frame_run(r, u(in.at(1)));
    for (int& p : asset.palette) p = static_cast<int>(std::floor(r() * 32768));
    for (std::size_t i = 0; i < asset.frames.size(); ++i) asset.shade_masks.push_back(static_cast<std::uint16_t>(std::floor(r() * 65536)));
    const Bytes a = encode_retro_asset(asset);
    const RetroAssetFrame v = decode_retro_asset_frame(a, static_cast<int>(u(in.at(1))) - 1);
    return Tokens{u(a.size()), sha(a), s(std::to_string(v.palette[0]) + "," + std::to_string(v.palette[1]) + "," + std::to_string(v.palette[2]) + "," + std::to_string(v.palette[3])), u(static_cast<unsigned long long>(v.shade_mask)), sha(v.tiles)};
  };
  t["retro.ctx"] = [](const Tokens& in) {
    Draw r = drawer(static_cast<std::uint32_t>(u(in.at(0))));
    const std::size_t rest = u(in.at(1)), turn = u(in.at(2));
    std::vector<CtxFrame> list;
    for (Bytes& tiles : frame_run(r, 1 + rest + turn)) {
      int mask = 21;
      if (r() < 0.3) mask = static_cast<int>(std::floor(r() * 65536));
      list.push_back({std::move(tiles), mask});
    }
    CtxClip clip;
    clip.key = list[0];
    clip.rest.assign(list.begin() + 1, list.begin() + 1 + static_cast<std::ptrdiff_t>(rest));
    clip.turn.assign(list.begin() + 1 + static_cast<std::ptrdiff_t>(rest), list.end());
    const std::vector<CtxChain> chains = {{clip.key, clip.rest}, {clip.key, clip.turn}};
    const CtxModel trained = train_ctx_model(chains), model = decode_ctx_model(encode_ctx_model(trained));
    const CtxClipCode code = encode_ctx_clip(clip, model);
    const CtxClip back = decode_ctx_clip(code, clip.key.mask, static_cast<int>(rest), static_cast<int>(turn), model);
    Sha256 h;
    std::string masks;
    const auto add = [&](const CtxFrame& f) {
      h.update(f.tiles);
      masks += (masks.empty() ? "" : ",") + std::to_string(f.mask);
    };
    add(back.key);
    for (const CtxFrame& f : back.rest) add(f);
    for (const CtxFrame& f : back.turn) add(f);
    h.update(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(masks.data()), masks.size()));
    return Tokens{sha(encode_ctx_model(trained)), u(ctx_model_id(model)), u(code.rest.size()), u(code.turn.size()), sha(code.key), sha(code.rest), sha(code.turn), s(to_hex(h.finish()))};
  };
}

}  // namespace keel::vectors
