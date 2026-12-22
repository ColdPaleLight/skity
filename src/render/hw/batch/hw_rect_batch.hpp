// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SRC_RENDER_HW_BATCH_HW_RECT_BATCH_HPP
#define SRC_RENDER_HW_BATCH_HW_RECT_BATCH_HPP

#include <memory>
#include <skity/geometry/matrix.hpp>
#include <skity/geometry/rect.hpp>
#include <skity/graphic/color_space.hpp>
#include <skity/graphic/paint.hpp>
#include <vector>

#include "src/render/hw/batch/hw_batch.hpp"
#include "src/render/hw/draw/geometry/wgsl_rect_geometry.hpp"

namespace skity {

class HWLayer;

bool CanRectWriteOpaqueDepth(const Paint& paint, const HWBlendPlan& blend_plan,
                             bool is_pixel_aligned, uint32_t sample_count);

class HWRectBatch final : public HWBatch {
 public:
  HWRectBatch(const Matrix& transform, const HWBatchKey& key,
              const Paint& paint, const WGSLRectGeometry::Instance& first);

  ~HWRectBatch() override = default;

  static HWBatchTypeId TypeId();

  static void Submit(HWLayer* layer, const Matrix& transform, const Rect& rect,
                     const Rect& raw_layer_bounds, const Paint& paint,
                     const HWBlendPlan& plan, uint32_t sample_count,
                     bool is_pixel_aligned, bool requires_non_overlapping);

  HWDrawType GetDrawType() const override { return HWDrawType::kRect; }

  bool TryAppend(const WGSLRectGeometry::Instance& instance);

  bool CanMergeWithPaint(const Paint& paint) const {
    return paint_.GetShader() == nullptr && paint.GetShader() == nullptr &&
           paint_.GetColorFilter() == paint.GetColorFilter();
  }

 protected:
  void OnGenerateDrawStep(ArrayList<HWDrawStep*, 2>& steps,
                          HWDrawContext* context) override;

 private:
  Paint paint_;
  std::vector<WGSLRectGeometry::Instance> instances_;
};

}  // namespace skity

#endif  // SRC_RENDER_HW_BATCH_HW_RECT_BATCH_HPP
