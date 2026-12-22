// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "src/render/hw/batch/hw_rrect_batch.hpp"

#include "src/render/hw/draw/step/color_step.hpp"
#include "src/render/hw/draw/wgx_utils.hpp"

namespace skity {

HWRRectBatch::HWRRectBatch(const Matrix& transform, const HWBatchKey& key,
                           const Paint& paint,
                           const WGSLRRectGeometry::Instance& first)
    : HWBatch(transform, key), paint_(paint) {
  instances_.push_back(first);
  SetBatchInstanceCount(1);
}

bool HWRRectBatch::TryAppend(const WGSLRRectGeometry::Instance& instance) {
  instances_.push_back(instance);
  AddBatchInstanceCount(1);
  return true;
}

void HWRRectBatch::OnGenerateDrawStep(ArrayList<HWDrawStep*, 2>& steps,
                                      HWDrawContext* context) {
  auto* geometry =
      context->arena_allocator->Make<WGSLRRectGeometry>(instances_);
  // For solid-color RRects, instance color already resolves fill vs stroke.
  // Passing is_stroke=false unifies Fill and Stroke into one batch/pipeline.
  const bool is_stroke =
      paint_.GetShader() != nullptr && paint_.GetStyle() == Paint::kStroke_Style;
  auto* fragment = GenShadingFragment(context, paint_, is_stroke,
                                      /*has_color=*/false);
  ConfigureShadingFragment(context, paint_, GetBlendPlan(), fragment);
  steps.emplace_back(context->arena_allocator->Make<ColorStep>(
      geometry, fragment, CoverageType::kNone, /*write_depth=*/false));
}

}  // namespace skity
