// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "src/render/hw/batch/hw_rect_batch.hpp"

#include "src/render/hw/draw/step/color_step.hpp"
#include "src/render/hw/draw/wgx_utils.hpp"
#include "src/render/hw/hw_layer.hpp"

namespace skity {

HWBatchTypeId HWRectBatch::TypeId() {
  static const char kTag = 0;
  return &kTag;
}

void HWRectBatch::Submit(HWLayer* layer, const Matrix& transform,
                         const Rect& rect, const Rect& raw_layer_bounds,
                         const Paint& paint, const HWBlendPlan& plan,
                         uint32_t sample_count, bool is_pixel_aligned,
                         bool requires_non_overlapping) {
  if (layer == nullptr) {
    return;
  }

  const bool solid = paint.GetShader() == nullptr;
  HWBatchSubmitDesc desc{};
  desc.raw_layer_bounds = raw_layer_bounds;
  desc.scissor_check_bounds = (!is_pixel_aligned && paint.IsAntiAlias())
                                  ? raw_layer_bounds.MakeOutset(1.f, 1.f)
                                  : raw_layer_bounds;
  desc.blend_plan = plan;
  desc.sample_count = sample_count;
  desc.material_sub_key =
      solid ? HashPointerKey(paint.GetColorFilter().get()) : 0;
  desc.write_depth =
      CanRectWriteOpaqueDepth(paint, plan, is_pixel_aligned, sample_count);
  desc.requires_non_overlapping = requires_non_overlapping;
  desc.can_merge = solid;

  WGSLRectGeometry::Instance instance{
      rect,
      {transform.GetScaleX(), transform.GetSkewY(), transform.GetSkewX(),
       transform.GetScaleY()},
      {transform.GetTranslateX(), transform.GetTranslateY()},
      paint.GetFillColor(layer->GetColorSpace()),
      0,
  };

  layer->SubmitBatch<HWRectBatch>(
      desc,
      [&](HWRectBatch* batch, uint32_t raw_depth) {
        if (!batch->MatchesColorFilter(paint)) {
          return false;
        }
        instance.raw_depth = raw_depth;
        return batch->TryAppend(instance);
      },
      [&](ArenaAllocator* arena, const HWBatchKey& key, uint32_t raw_depth) {
        instance.raw_depth = raw_depth;
        return arena->Make<HWRectBatch>(transform, key, paint, instance);
      });
}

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
