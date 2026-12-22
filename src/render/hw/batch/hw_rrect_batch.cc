// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "src/render/hw/batch/hw_rrect_batch.hpp"

#include "src/render/hw/draw/step/color_step.hpp"
#include "src/render/hw/draw/wgx_utils.hpp"
#include "src/render/hw/hw_layer.hpp"

namespace skity {

HWBatchTypeId HWRRectBatch::TypeId() {
  static const char kTag = 0;
  return &kTag;
}

void HWRRectBatch::Submit(HWLayer* layer, const Matrix& transform,
                          const RRect& rrect, const Rect& raw_layer_bounds,
                          const Paint& paint, const HWBlendPlan& plan,
                          uint32_t sample_count) {
  if (layer == nullptr) {
    return;
  }

  const bool solid = paint.GetShader() == nullptr;
  HWBatchSubmitDesc desc{};
  desc.raw_layer_bounds = raw_layer_bounds;
  desc.scissor_check_bounds = raw_layer_bounds.MakeOutset(1.f, 1.f);
  desc.blend_plan = plan;
  desc.sample_count = sample_count;
  desc.material_sub_key =
      solid ? HashPointerKey(paint.GetColorFilter().get()) : 0;
  desc.write_depth = false;
  desc.requires_non_overlapping = false;
  desc.can_merge = solid;

  WGSLRRectGeometry::Instance instance = WGSLRRectGeometry::MakeInstance(
      transform, rrect, paint, layer->GetScale(), layer->GetColorSpace());

  layer->SubmitBatch<HWRRectBatch>(
      desc,
      [&](HWRRectBatch* batch, uint32_t raw_depth) {
        if (!batch->MatchesColorFilter(paint)) {
          return false;
        }
        instance.raw_depth = raw_depth;
        return batch->TryAppend(instance);
      },
      [&](ArenaAllocator* arena, const HWBatchKey& key, uint32_t raw_depth) {
        instance.raw_depth = raw_depth;
        return arena->Make<HWRRectBatch>(transform, key, paint, instance);
      });
}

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
