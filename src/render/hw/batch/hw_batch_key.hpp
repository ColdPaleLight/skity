// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SRC_RENDER_HW_BATCH_HW_BATCH_KEY_HPP
#define SRC_RENDER_HW_BATCH_HW_BATCH_KEY_HPP

#include <cstdint>
#include <cstring>
#include <skity/geometry/rect.hpp>

#include "src/base/hash.hpp"
#include "src/render/hw/hw_blend_plan.hpp"

namespace skity {

using HWBatchTypeId = const void*;

inline uint64_t HashPointerKey(const void* ptr) {
  return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(ptr));
}

struct HWBatchSubmitDesc {
  Rect raw_layer_bounds = Rect::MakeEmpty();
  Rect scissor_check_bounds = Rect::MakeEmpty();
  HWBlendPlan blend_plan = {};
  uint32_t sample_count = 1;
  uint64_t material_sub_key = 0;
  bool write_depth = false;
  bool requires_non_overlapping = false;
  bool can_merge = true;
};

struct HWBatchKey {
  HWBatchTypeId type_id = nullptr;
  bool write_depth = false;
  bool requires_non_overlapping = false;
  uint16_t reserved = 0;
  uint32_t clip_epoch = 0;
  uint32_t sample_count = 1;
  Rect scissor = Rect::MakeEmpty();
  HWBlendPlan blend_plan = {};
  uint64_t material_sub_key = 0;
  uint64_t fast_hash = 0;

  static uint64_t MixHash(uint64_t seed, uint64_t value) {
    value += 0x9e3779b97f4a7c15ULL;
    value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ULL;
    value = (value ^ (value >> 27)) * 0x94d049bb133111ebULL;
    value = value ^ (value >> 31);
    return seed ^ (value + 0x9e3779b97f4a7c15ULL + (seed << 6) + (seed >> 2));
  }

  static uint64_t FloatBits(float v) {
    uint32_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    return static_cast<uint64_t>(bits);
  }

  void ComputeHash() {
    uint64_t h = 0;
    h = MixHash(h, HashPointerKey(type_id));
    const uint64_t flags_and_epoch =
        static_cast<uint64_t>(write_depth ? 1u : 0u) |
        (static_cast<uint64_t>(requires_non_overlapping ? 1u : 0u) << 1) |
        (static_cast<uint64_t>(clip_epoch) << 32);
    h = MixHash(h, flags_and_epoch);
    h = MixHash(h, static_cast<uint64_t>(sample_count));
    h = MixHash(h, FloatBits(scissor.Left()) | (FloatBits(scissor.Top()) << 32));
    h = MixHash(h,
                FloatBits(scissor.Right()) | (FloatBits(scissor.Bottom()) << 32));
    const uint64_t blend_bits =
        static_cast<uint64_t>(blend_plan.blend_mode) |
        (static_cast<uint64_t>(blend_plan.dst_read_strategy) << 8) |
        (static_cast<uint64_t>(blend_plan.formula.primary_output) << 16) |
        (static_cast<uint64_t>(blend_plan.formula.secondary_output) << 24) |
        (static_cast<uint64_t>(blend_plan.formula.src_factor) << 32) |
        (static_cast<uint64_t>(blend_plan.formula.dst_factor) << 40) |
        (static_cast<uint64_t>(blend_plan.formula.operation) << 48);
    h = MixHash(h, blend_bits);
    h = MixHash(h, material_sub_key);
    fast_hash = h;
  }

  bool operator==(const HWBatchKey& other) const {
    return fast_hash == other.fast_hash && type_id == other.type_id &&
           write_depth == other.write_depth &&
           requires_non_overlapping == other.requires_non_overlapping &&
           clip_epoch == other.clip_epoch &&
           sample_count == other.sample_count && scissor == other.scissor &&
           blend_plan == other.blend_plan &&
           material_sub_key == other.material_sub_key;
  }

  bool operator!=(const HWBatchKey& other) const { return !(*this == other); }
};

}  // namespace skity

#endif  // SRC_RENDER_HW_BATCH_HW_BATCH_KEY_HPP
