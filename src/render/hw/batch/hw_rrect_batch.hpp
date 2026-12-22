// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SRC_RENDER_HW_BATCH_HW_RRECT_BATCH_HPP
#define SRC_RENDER_HW_BATCH_HW_RRECT_BATCH_HPP

#include <skity/geometry/matrix.hpp>
#include <skity/graphic/paint.hpp>
#include <vector>

#include "src/render/hw/batch/hw_batch.hpp"
#include "src/render/hw/draw/geometry/wgsl_rrect_geometry.hpp"

namespace skity {

class HWLayer;

class HWRRectBatch final : public HWBatch {
 public:
  HWRRectBatch(const Matrix& transform, const HWBatchKey& key,
               const Paint& paint, const WGSLRRectGeometry::Instance& first);

  ~HWRRectBatch() override = default;

  static HWBatchTypeId TypeId();

  static void Submit(HWLayer* layer, const Matrix& transform,
                     const RRect& rrect, const Rect& raw_layer_bounds,
                     const Paint& paint, const HWBlendPlan& plan,
                     uint32_t sample_count);

  HWDrawType GetDrawType() const override { return HWDrawType::kRRect; }

  bool TryAppend(const WGSLRRectGeometry::Instance& instance);

  bool CanMergeWithPaint(const Paint& paint) const {
    return paint_.GetShader() == nullptr && paint.GetShader() == nullptr &&
           paint_.GetColorFilter() == paint.GetColorFilter();
  }

 protected:
  void OnGenerateDrawStep(ArrayList<HWDrawStep*, 2>& steps,
                          HWDrawContext* context) override;

 private:
  Paint paint_;
  std::vector<WGSLRRectGeometry::Instance> instances_;
};

}  // namespace skity

#endif  // SRC_RENDER_HW_BATCH_HW_RRECT_BATCH_HPP
