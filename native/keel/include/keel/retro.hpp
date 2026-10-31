// Byte layouts and cartridge sprite codecs from packages/codec: byte-columns.ts, procedural-buffer.ts, rom-banks.ts, retro.ts and
// retro-ctx.ts. Results are plain bytes and hold nothing live. Every encoder here gives the TypeScript's bytes.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace keel {

using Bytes = std::vector<std::uint8_t>;
using ByteView = std::span<const std::uint8_t>;

/** Byte columns stored contiguously with modulo-256 deltas; signed mode zigzags small negative steps. */
Bytes encode_byte_columns(ByteView bytes, int stride, bool is_signed = false);
Bytes decode_byte_columns(ByteView bytes, int stride, bool is_signed = false);

/** Repeated and affine float32 rows, exact to the bit; nothing when no row repeats. */
std::optional<Bytes> encode_float32_runs(ByteView source, int stride);
Bytes decode_float32_runs(ByteView data, std::size_t length, int stride);

struct BankRecordLocation {
  int bank = 0, offset = 0;
};
struct PackedBankRecords {
  std::vector<Bytes> banks;
  /** By input id, though storage is sorted by size. */
  std::vector<BankRecordLocation> locations;
  std::size_t payload_bytes = 0, padding_bytes = 0;
};
/** Immutable records that must not straddle a ROM bank. */
PackedBankRecords pack_bank_records(std::span<const Bytes> records, int bank_bytes);

inline constexpr int kRetroCodecVersion = 1;
/** Lossless 256-byte frames: mode 0 raw, 1 PackBits, 2 literal, fill, copy and zero commands. */
Bytes encode_retro_frame(ByteView frame);
Bytes decode_retro_frame(ByteView packet);

struct RetroClip {
  Bytes data;
  std::vector<std::uint16_t> offsets, bases;
  int frames = 0, views = 0;
};
RetroClip encode_retro_clip(std::span<const Bytes> frames, int views, int anchor_phases = 4);
RetroClip encode_retro_clip_adaptive(std::span<const Bytes> frames);
Bytes decode_retro_clip_frame(const RetroClip& clip, int frame);

struct RetroAsset {
  std::array<int, 4> palette{};
  std::vector<std::uint16_t> shade_masks;
  std::vector<Bytes> frames;
};
struct RetroAssetFrame {
  std::array<int, 4> palette{};
  int shade_mask = 0;
  Bytes tiles;
};
Bytes encode_retro_asset(const RetroAsset& asset);
RetroAssetFrame decode_retro_asset_frame(ByteView bytes, int view);

inline constexpr int kRetroCtxVersion = 2;
inline constexpr int kCtxSize = 8192;
inline constexpr int kCtxClasses = 16;
inline constexpr int kCtxModelBytes = kCtxSize + 1 + 2 + 4 + 1;

/** keel-retro-ctx's static model. Fixed arrays apart from the table, so it saves as its bytes. */
struct CtxModel {
  Bytes ctx;
  int d2 = 0;
  std::array<std::uint8_t, 2> tile{};
  std::array<std::uint8_t, 4> row{};
  int mask = 0;
};
struct CtxFrame {
  Bytes tiles;
  int mask = 0;
};
struct CtxChain {
  CtxFrame key;
  std::vector<CtxFrame> frames;
};
struct CtxClip {
  CtxFrame key;
  std::vector<CtxFrame> rest, turn;
};
struct CtxClipCode {
  Bytes key, rest, turn;
};

int ctx_class_of(double p);
Bytes encode_ctx_model(const CtxModel& model);
CtxModel decode_ctx_model(ByteView bytes);
std::uint32_t ctx_model_id(const CtxModel& model);
Bytes ctx_pixels(ByteView tiles);
Bytes ctx_tiles(ByteView pixels);
Bytes encode_ctx_chain(const CtxFrame& key, std::span<const CtxFrame> frames, const CtxModel& model);
std::vector<CtxFrame> decode_ctx_chain(ByteView bytes, const CtxFrame& key, int count, const CtxModel& model);
CtxModel train_ctx_model(std::span<const CtxChain> chains);
/** Every coded clip is decoded and compared before it's returned: a codec must never change artwork. */
CtxClipCode encode_ctx_clip(const CtxClip& clip, const CtxModel& model);
CtxClip decode_ctx_clip(const CtxClipCode& code, int key_mask, int rest_count, int turn_count, const CtxModel& model);

}  // namespace keel
