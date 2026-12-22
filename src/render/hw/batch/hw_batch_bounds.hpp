// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SRC_RENDER_HW_BATCH_HW_BATCH_BOUNDS_HPP
#define SRC_RENDER_HW_BATCH_HW_BATCH_BOUNDS_HPP

#include <cstddef>
#include <cstdint>
#include <skity/geometry/rect.hpp>

namespace skity {

struct ItemBounds {
  Rect rect = Rect::MakeEmpty();
  uint64_t tile_mask = 0;

  static ItemBounds MakeEmpty() { return {}; }
};

// Computes an 8x8 tile bitmask over [0, width] x [0, height].
// Uses closed-interval truncation for both min and max edges to guarantee
// zero false negatives under IEEE-754 float multiplication monotonicity.
uint64_t ComputeTileMask(const Rect& rect, float inv_tile_w, float inv_tile_h);

class BatchBounds {
 public:
  static constexpr size_t kMaxClusterRects = 4;

  BatchBounds();

  void Reset(const ItemBounds& first);
  void Add(const ItemBounds& item);

  // Returns true if item may intersect any rect in this bounds cluster.
  // Follows Rect::Intersect's strict open-interval semantics (touching edges
  // do not intersect).
  bool Intersects(const ItemBounds& item) const;

  bool IntersectsScalarForTest(const ItemBounds& item) const;

  const Rect& TotalBounds() const { return total_bounds_; }
  uint64_t TileMask() const { return tile_mask_; }
  uint32_t ClusterCount() const { return count_; }
  bool IsEmpty() const { return count_ == 0; }

  Rect GetClusterRect(size_t index) const {
    return Rect::MakeLTRB(left_[index], top_[index], right_[index],
                          bottom_[index]);
  }

 private:
  void SetEmptySentinel(size_t index);
  void SetClusterRect(size_t index, const Rect& rect);
  bool IntersectsAnyClusterScalar(const Rect& rect) const;

  Rect total_bounds_ = Rect::MakeEmpty();
  uint64_t tile_mask_ = 0;
  alignas(16) float left_[kMaxClusterRects] = {};
  alignas(16) float top_[kMaxClusterRects] = {};
  alignas(16) float right_[kMaxClusterRects] = {};
  alignas(16) float bottom_[kMaxClusterRects] = {};
  uint32_t count_ = 0;
};

}  // namespace skity

#endif  // SRC_RENDER_HW_BATCH_HW_BATCH_BOUNDS_HPP
