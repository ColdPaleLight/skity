// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <random>

#include "src/render/hw/batch/hw_batch_bounds.hpp"

namespace skity::test {
namespace {

ItemBounds MakeItem(const Rect& rect, float width, float height) {
  const float inv_w = 8.f / width;
  const float inv_h = 8.f / height;
  return {rect, ComputeTileMask(rect, inv_w, inv_h)};
}

}  // namespace

TEST(HWBatchBounds, EmptyAndDegenerateRects) {
  const Rect empty = Rect::MakeEmpty();
  EXPECT_EQ(ComputeTileMask(empty, 8.f / 200.f, 8.f / 200.f), 0ULL);

  BatchBounds bounds;
  EXPECT_TRUE(bounds.IsEmpty());
  EXPECT_FALSE(bounds.Intersects(MakeItem(Rect::MakeXYWH(0, 0, 10, 10), 200, 200)));

  bounds.Add(MakeItem(empty, 200, 200));
  EXPECT_TRUE(bounds.IsEmpty());

  Rect nan_rect = Rect::MakeLTRB(0.f, 0.f, std::numeric_limits<float>::quiet_NaN(), 10.f);
  EXPECT_EQ(ComputeTileMask(nan_rect, 8.f / 200.f, 8.f / 200.f), 0ULL);
}

TEST(HWBatchBounds, DiagonalCornersDoNotBlockCenter) {
  constexpr float kSize = 200.f;
  BatchBounds bounds;
  bounds.Add(MakeItem(Rect::MakeLTRB(0, 0, 20, 20), kSize, kSize));
  bounds.Add(MakeItem(Rect::MakeLTRB(180, 180, 200, 200), kSize, kSize));

  // Total AABB spans the entire 200x200 layer, but center must remain disjoint.
  EXPECT_EQ(bounds.TotalBounds(), Rect::MakeLTRB(0, 0, 200, 200));
  EXPECT_EQ(bounds.ClusterCount(), 2u);

  const ItemBounds center = MakeItem(Rect::MakeLTRB(90, 90, 110, 110), kSize, kSize);
  EXPECT_FALSE(bounds.Intersects(center));
  EXPECT_FALSE(bounds.IntersectsScalarForTest(center));

  const ItemBounds tl_hit = MakeItem(Rect::MakeLTRB(10, 10, 30, 30), kSize, kSize);
  EXPECT_TRUE(bounds.Intersects(tl_hit));
  EXPECT_TRUE(bounds.IntersectsScalarForTest(tl_hit));

  const ItemBounds br_hit = MakeItem(Rect::MakeLTRB(170, 170, 190, 190), kSize, kSize);
  EXPECT_TRUE(bounds.Intersects(br_hit));
  EXPECT_TRUE(bounds.IntersectsScalarForTest(br_hit));
}

TEST(HWBatchBounds, FourCornerClusteringPreservesCenter) {
  constexpr float kSize = 200.f;
  BatchBounds bounds;
  bounds.Add(MakeItem(Rect::MakeLTRB(0, 0, 15, 15), kSize, kSize));
  bounds.Add(MakeItem(Rect::MakeLTRB(185, 0, 200, 15), kSize, kSize));
  bounds.Add(MakeItem(Rect::MakeLTRB(0, 185, 15, 200), kSize, kSize));
  bounds.Add(MakeItem(Rect::MakeLTRB(185, 185, 200, 200), kSize, kSize));
  EXPECT_EQ(bounds.ClusterCount(), 4u);

  // Adding a 5th rect near top-left must merge with top-left, keeping center open.
  bounds.Add(MakeItem(Rect::MakeLTRB(16, 0, 28, 15), kSize, kSize));
  EXPECT_EQ(bounds.ClusterCount(), 4u);

  const ItemBounds center = MakeItem(Rect::MakeLTRB(70, 70, 130, 130), kSize, kSize);
  EXPECT_FALSE(bounds.Intersects(center));
  EXPECT_FALSE(bounds.IntersectsScalarForTest(center));
}

TEST(HWBatchBounds, ContainmentFastPathDoesNotGrowCluster) {
  constexpr float kSize = 200.f;
  BatchBounds bounds;
  bounds.Add(MakeItem(Rect::MakeLTRB(10, 10, 50, 50), kSize, kSize));
  bounds.Add(MakeItem(Rect::MakeLTRB(20, 20, 30, 30), kSize, kSize));
  EXPECT_EQ(bounds.ClusterCount(), 1u);
}

TEST(HWBatchBounds, TouchingEdgesDoNotIntersect) {
  constexpr float kSize = 200.f;
  BatchBounds bounds;
  bounds.Add(MakeItem(Rect::MakeLTRB(0, 0, 100, 100), kSize, kSize));

  EXPECT_FALSE(bounds.Intersects(MakeItem(Rect::MakeLTRB(100, 0, 200, 100), kSize, kSize)));
  EXPECT_FALSE(bounds.Intersects(MakeItem(Rect::MakeLTRB(0, 100, 100, 200), kSize, kSize)));
  EXPECT_FALSE(bounds.Intersects(MakeItem(Rect::MakeLTRB(100, 100, 200, 200), kSize, kSize)));
}

TEST(HWBatchBounds, OneUlpOverlapAcrossTileSeamNeverFalseNegatives) {
  constexpr float kSize = 200.f;
  const float seam = 25.f;  // Exact boundary between tile 0 and tile 1 (200 / 8 = 25)
  const float before_seam = std::nextafter(seam, 0.f);
  const float after_seam = std::nextafter(seam, 100.f);

  const Rect a = Rect::MakeLTRB(0.f, 0.f, after_seam, 20.f);
  const Rect b = Rect::MakeLTRB(before_seam, 0.f, 50.f, 20.f);
  ASSERT_TRUE(Rect::Intersect(a, b));

  BatchBounds bounds;
  bounds.Add(MakeItem(a, kSize, kSize));
  const ItemBounds b_item = MakeItem(b, kSize, kSize);
  EXPECT_TRUE(bounds.Intersects(b_item));
  EXPECT_TRUE(bounds.IntersectsScalarForTest(b_item));

  // Also test right on the non-exact fractional width boundary.
  constexpr float kOddSize = 197.f;
  const float odd_seam = kOddSize / 8.f;
  const float odd_before = std::nextafter(odd_seam, 0.f);
  const float odd_after = std::nextafter(odd_seam, 100.f);
  BatchBounds odd_bounds;
  odd_bounds.Add(MakeItem(Rect::MakeLTRB(0.f, 0.f, odd_after, 20.f), kOddSize, kOddSize));
  EXPECT_TRUE(odd_bounds.Intersects(
      MakeItem(Rect::MakeLTRB(odd_before, 0.f, 60.f, 20.f), kOddSize, kOddSize)));
}

TEST(HWBatchBounds, SimdMatchesScalarAcrossRandomRects) {
  constexpr float kWidth = 373.f;
  constexpr float kHeight = 521.f;
  std::mt19937 rng(42);
  std::uniform_real_distribution<float> dist_x(0.f, kWidth);
  std::uniform_real_distribution<float> dist_y(0.f, kHeight);
  std::uniform_real_distribution<float> dist_sz(1.f, 40.f);

  BatchBounds bounds;
  for (int i = 0; i < 6; ++i) {
    const float x = dist_x(rng);
    const float y = dist_y(rng);
    bounds.Add(MakeItem(Rect::MakeXYWH(x, y, dist_sz(rng), dist_sz(rng)),
                        kWidth, kHeight));
  }

  for (int i = 0; i < 500; ++i) {
    const float x = dist_x(rng);
    const float y = dist_y(rng);
    const ItemBounds query =
        MakeItem(Rect::MakeXYWH(x, y, dist_sz(rng), dist_sz(rng)), kWidth, kHeight);
    EXPECT_EQ(bounds.Intersects(query), bounds.IntersectsScalarForTest(query));
  }
}

}  // namespace skity::test
