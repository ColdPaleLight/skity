// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "src/render/hw/batch/hw_rect_batch.hpp"

#include "src/render/hw/draw/step/color_step.hpp"
#include "src/render/hw/draw/wgx_utils.hpp"

namespace skity {

bool CanRectWriteOpaqueDepth(const Paint& paint, const HWBlendPlan& blend_plan,
                             bool is_pixel_aligned, uint32_t sample_count) {
  if (blend_plan.dst_read_strategy != DstReadStrategy::kNonRequired) {
    return false;
  }
  if (!is_pixel_aligned && paint.IsAntiAlias() && sample_count <= 1) {
    return false;
  }
  if (paint.GetShader() != nullptr || paint.GetColorFilter() != nullptr) {
    return false;
  }
  if (blend_plan.blend_mode == BlendMode::kSrc ||
      blend_plan.blend_mode == BlendMode::kClear) {
    return true;
  }
  return blend_plan.blend_mode == BlendMode::kSrcOver &&
         paint.GetFillColor().w >= 1.f;
}

HWRectBatch::HWRectBatch(const Matrix& transform, const HWBatchKey& key,
                         const Paint& paint,
                         const WGSLRectGeometry::Instance& first)
    : HWBatch(transform, key), paint_(paint) {
  instances_.push_back(first);
  SetBatchInstanceCount(1);
}

bool HWRectBatch::TryAppend(const WGSLRectGeometry::Instance& instance) {
  instances_.push_back(instance);
  AddBatchInstanceCount(1);
  return true;
}

void HWRectBatch::OnGenerateDrawStep(ArrayList<HWDrawStep*, 2>& steps,
                                     HWDrawContext* context) {
  auto* geometry = context->arena_allocator->Make<WGSLRectGeometry>(instances_);
  auto* fragment = GenShadingFragment(context, paint_, /*is_stroke=*/false,
                                      /*has_color=*/false);
  ConfigureShadingFragment(context, paint_, GetBlendPlan(), fragment);
  steps.emplace_back(context->arena_allocator->Make<ColorStep>(
      geometry, fragment, CoverageType::kNone, WritesDepth()));
}

}  // namespace skity
