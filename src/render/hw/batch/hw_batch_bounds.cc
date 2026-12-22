// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "src/render/hw/batch/hw_batch_bounds.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#define SKITY_BATCH_BOUNDS_NEON 1
#elif defined(__SSE2__)
#include <emmintrin.h>
#define SKITY_BATCH_BOUNDS_SSE2 1
#endif

namespace skity {
namespace {

constexpr float kEmptyMin = 1e30f;
constexpr float kEmptyMax = -1e30f;

inline float RectArea(const Rect& r) {
  return r.IsEmpty() ? 0.f : r.Width() * r.Height();
}

inline Rect JoinRects(const Rect& a, const Rect& b) {
  Rect joined = a;
  joined.Join(b);
  return joined;
}

inline bool RectsIntersectStrict(const Rect& a, const Rect& b) {
  const float l = std::max(a.Left(), b.Left());
  const float r = std::min(a.Right(), b.Right());
  const float t = std::max(a.Top(), b.Top());
  const float bt = std::min(a.Bottom(), b.Bottom());
  return l < r && t < bt;
}

inline bool SimdIntersectsAny4(const float* left, const float* top,
                               const float* right, const float* bottom,
                               const Rect& rect) {
#if defined(SKITY_BATCH_BOUNDS_NEON)
  const float32x4_t r_left = vdupq_n_f32(rect.Left());
  const float32x4_t r_top = vdupq_n_f32(rect.Top());
  const float32x4_t r_right = vdupq_n_f32(rect.Right());
  const float32x4_t r_bottom = vdupq_n_f32(rect.Bottom());

  const float32x4_t max_l = vmaxq_f32(vld1q_f32(left), r_left);
  const float32x4_t min_r = vminq_f32(vld1q_f32(right), r_right);
  const float32x4_t max_t = vmaxq_f32(vld1q_f32(top), r_top);
  const float32x4_t min_b = vminq_f32(vld1q_f32(bottom), r_bottom);

  const uint32x4_t x_ok = vcltq_f32(max_l, min_r);
  const uint32x4_t y_ok = vcltq_f32(max_t, min_b);
  const uint32x4_t hit = vandq_u32(x_ok, y_ok);
#if defined(__aarch64__)
  return vmaxvq_u32(hit) != 0;
#else
  const uint32x2_t pair = vorr_u32(vget_low_u32(hit), vget_high_u32(hit));
  return vget_lane_u32(vpmax_u32(pair, pair), 0) != 0;
#endif
#elif defined(SKITY_BATCH_BOUNDS_SSE2)
  const __m128 r_left = _mm_set1_ps(rect.Left());
  const __m128 r_top = _mm_set1_ps(rect.Top());
  const __m128 r_right = _mm_set1_ps(rect.Right());
  const __m128 r_bottom = _mm_set1_ps(rect.Bottom());

  const __m128 max_l = _mm_max_ps(_mm_load_ps(left), r_left);
  const __m128 min_r = _mm_min_ps(_mm_load_ps(right), r_right);
  const __m128 max_t = _mm_max_ps(_mm_load_ps(top), r_top);
  const __m128 min_b = _mm_min_ps(_mm_load_ps(bottom), r_bottom);

  const __m128 x_ok = _mm_cmplt_ps(max_l, min_r);
  const __m128 y_ok = _mm_cmplt_ps(max_t, min_b);
  return _mm_movemask_ps(_mm_and_ps(x_ok, y_ok)) != 0;
#else
  for (size_t i = 0; i < BatchBounds::kMaxClusterRects; ++i) {
    const Rect candidate =
        Rect::MakeLTRB(left[i], top[i], right[i], bottom[i]);
    if (RectsIntersectStrict(candidate, rect)) {
      return true;
    }
  }
  return false;
#endif
}

}  // namespace

uint64_t ComputeTileMask(const Rect& rect, float inv_tile_w, float inv_tile_h) {
  if (rect.IsEmpty() || !rect.IsFinite()) {
    return 0ULL;
  }

  const int x0_raw = static_cast<int>(std::floor(rect.Left() * inv_tile_w));
  const int y0_raw = static_cast<int>(std::floor(rect.Top() * inv_tile_h));
  const int x1_raw = static_cast<int>(std::floor(rect.Right() * inv_tile_w));
  const int y1_raw = static_cast<int>(std::floor(rect.Bottom() * inv_tile_h));

  // Clamp using closed-interval truncation for both min and max edges so a
  // 1-ULP overlap across a tile boundary can never produce disjoint masks.
  const int x0 = std::clamp(x0_raw, 0, 7);
  const int y0 = std::clamp(y0_raw, 0, 7);
  const int x1 = std::clamp(x1_raw, x0, 7);
  const int y1 = std::clamp(y1_raw, y0, 7);

  const uint64_t x_bits =
      ((uint64_t{1} << static_cast<uint32_t>(x1 - x0 + 1)) - 1ULL)
      << static_cast<uint32_t>(x0);
  const uint64_t all_rows = x_bits * 0x0101010101010101ULL;
  const uint64_t y_hi =
      y1 == 7 ? ~uint64_t{0}
              : ((uint64_t{1} << static_cast<uint32_t>((y1 + 1) * 8)) - 1ULL);
  const uint64_t y_lo =
      ~((uint64_t{1} << static_cast<uint32_t>(y0 * 8)) - 1ULL);
  return all_rows & y_hi & y_lo;
}

BatchBounds::BatchBounds() {
  for (size_t i = 0; i < kMaxClusterRects; ++i) {
    SetEmptySentinel(i);
  }
}

void BatchBounds::SetEmptySentinel(size_t index) {
  left_[index] = kEmptyMin;
  top_[index] = kEmptyMin;
  right_[index] = kEmptyMax;
  bottom_[index] = kEmptyMax;
}

void BatchBounds::SetClusterRect(size_t index, const Rect& rect) {
  left_[index] = rect.Left();
  top_[index] = rect.Top();
  right_[index] = rect.Right();
  bottom_[index] = rect.Bottom();
}

void BatchBounds::Reset(const ItemBounds& first) {
  for (size_t i = 0; i < kMaxClusterRects; ++i) {
    SetEmptySentinel(i);
  }
  if (first.rect.IsEmpty()) {
    total_bounds_ = Rect::MakeEmpty();
    tile_mask_ = 0;
    count_ = 0;
    return;
  }
  total_bounds_ = first.rect;
  tile_mask_ = first.tile_mask;
  SetClusterRect(0, first.rect);
  count_ = 1;
}

void BatchBounds::Add(const ItemBounds& item) {
  if (item.rect.IsEmpty()) {
    return;
  }

  if (count_ == 0) {
    Reset(item);
    return;
  }

  total_bounds_.Join(item.rect);
  tile_mask_ |= item.tile_mask;

  for (uint32_t i = 0; i < count_; ++i) {
    if (GetClusterRect(i).Contains(item.rect)) {
      return;
    }
  }

  if (count_ < kMaxClusterRects) {
    SetClusterRect(count_, item.rect);
    ++count_;
    return;
  }

  Rect candidates[kMaxClusterRects + 1];
  float areas[kMaxClusterRects + 1];
  for (size_t i = 0; i < kMaxClusterRects; ++i) {
    candidates[i] = GetClusterRect(i);
    areas[i] = RectArea(candidates[i]);
  }
  candidates[kMaxClusterRects] = item.rect;
  areas[kMaxClusterRects] = RectArea(item.rect);

  size_t best_i = 0;
  size_t best_j = 1;
  Rect best_joined = JoinRects(candidates[0], candidates[1]);
  float best_cost = std::numeric_limits<float>::infinity();

  for (size_t i = 0; i < kMaxClusterRects + 1; ++i) {
    for (size_t j = i + 1; j < kMaxClusterRects + 1; ++j) {
      const Rect joined = JoinRects(candidates[i], candidates[j]);
      const float cost = RectArea(joined) - areas[i] - areas[j];
      if (cost < best_cost) {
        best_cost = cost;
        best_i = i;
        best_j = j;
        best_joined = joined;
      }
    }
  }

  candidates[best_i] = best_joined;
  size_t write_index = 0;
  for (size_t i = 0; i < kMaxClusterRects + 1; ++i) {
    if (i == best_j) {
      continue;
    }
    SetClusterRect(write_index++, candidates[i]);
  }
}

bool BatchBounds::IntersectsAnyClusterScalar(const Rect& rect) const {
  for (uint32_t i = 0; i < count_; ++i) {
    if (RectsIntersectStrict(GetClusterRect(i), rect)) {
      return true;
    }
  }
  return false;
}

bool BatchBounds::Intersects(const ItemBounds& item) const {
  if (count_ == 0 || item.rect.IsEmpty()) {
    return false;
  }
  if ((tile_mask_ & item.tile_mask) == 0ULL) {
    return false;
  }
  if (!Rect::Intersect(total_bounds_, item.rect)) {
    return false;
  }
  return SimdIntersectsAny4(left_, top_, right_, bottom_, item.rect);
}

bool BatchBounds::IntersectsScalarForTest(const ItemBounds& item) const {
  if (count_ == 0 || item.rect.IsEmpty()) {
    return false;
  }
  if ((tile_mask_ & item.tile_mask) == 0ULL) {
    return false;
  }
  if (!Rect::Intersect(total_bounds_, item.rect)) {
    return false;
  }
  return IntersectsAnyClusterScalar(item.rect);
}

}  // namespace skity
