// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "src/render/hw/batch/hw_coverage_path_batch.hpp"

#include <utility>

#include "src/logging.hpp"
#include "src/render/hw/coverage/coverage_aa_renderer.hpp"
#include "src/render/hw/draw/step/color_step.hpp"
#include "src/render/hw/draw/wgx_utils.hpp"
#include "src/render/hw/hw_layer.hpp"

namespace skity {

HWBatchTypeId HWCoveragePathBatch::TypeId() {
  static const char kTag = 0;
  return &kTag;
}

void HWCoveragePathBatch::Submit(HWLayer* layer,
                                 const Matrix& local_to_physical,
                                 const Matrix& physical_to_layer, Path path,
                                 const Paint& paint,
                                 const Rect& raw_layer_bounds,
                                 const HWBlendPlan& plan, uint32_t sample_count,
                                 bool enable_conflation_correction,
                                 CoverageAARenderer* renderer) {
  if (layer == nullptr) {
    return;
  }

  const bool solid = paint.GetShader() == nullptr;
  uint64_t sub_key = HashPointerKey(paint.GetColorFilter().get());
  sub_key = HWBatchKey::MixHash(sub_key,
                                enable_conflation_correction ? 1ULL : 0ULL);
  sub_key = HWBatchKey::MixHash(sub_key, solid ? 1ULL : 0ULL);

  HWBatchSubmitDesc desc{};
  desc.raw_layer_bounds = raw_layer_bounds;
  desc.scissor_check_bounds = raw_layer_bounds;
  desc.blend_plan = plan;
  desc.sample_count = sample_count;
  desc.material_sub_key = sub_key;
  desc.write_depth = false;
  desc.requires_non_overlapping = true;
  desc.can_merge = solid;

  layer->SubmitBatch<HWCoveragePathBatch>(
      desc,
      [&](HWCoveragePathBatch* batch, uint32_t raw_depth) {
        return batch->TryAppend(local_to_physical, path, paint, raw_depth);
      },
      [&](ArenaAllocator* arena, const HWBatchKey& key, uint32_t raw_depth) {
        auto* batch = arena->Make<HWCoveragePathBatch>(
            key, local_to_physical, physical_to_layer, std::move(path), paint,
            enable_conflation_correction, raw_depth);
        if (renderer != nullptr) {
          renderer->AddBatch(batch);
        }
        return batch;
      });
}

HWCoveragePathBatch::HWCoveragePathBatch(const HWBatchKey& key,
                                         Matrix local_to_physical,
                                         Matrix physical_to_layer, Path path,
                                         Paint paint,
                                         bool enable_conflation_correction,
                                         uint32_t raw_depth)
    : HWBatch(local_to_physical, key),
      physical_to_layer_(physical_to_layer),
      enable_conflation_correction_(enable_conflation_correction) {
  path_metas_.push_back(
      {raw_depth, paint.GetFillColor(), paint.GetColorSpace()});
  path_groups_.emplace_back(BatchGroup<Path>{
      std::move(path),
      std::move(paint),
      std::move(local_to_physical),
  });
  SetBatchInstanceCount(1);
}

bool HWCoveragePathBatch::TryAppend(Matrix local_to_physical, Path path,
                                    Paint paint, uint32_t raw_depth) {
  if (path_groups_.empty()) {
    return false;
  }
  const auto& first_paint = path_groups_.front().paint;
  if (first_paint.GetShader() != nullptr || paint.GetShader() != nullptr ||
      first_paint.GetColorFilter() != paint.GetColorFilter()) {
    return false;
  }
  path_metas_.push_back(
      {raw_depth, paint.GetFillColor(), paint.GetColorSpace()});
  path_groups_.emplace_back(BatchGroup<Path>{
      std::move(path),
      std::move(paint),
      std::move(local_to_physical),
  });
  AddBatchInstanceCount(1);
  return true;
}

void HWCoveragePathBatch::SetTiledPathRange(size_t offset, size_t count) {
  DEBUG_CHECK(tiled_path_count_ == 0);
  tiled_path_offset_ = offset;
  tiled_path_count_ = count;
}

void HWCoveragePathBatch::SetCoverageAAFrameData(
    const CoverageAAFrameData* frame_data) {
  frame_data_ = frame_data;
}

void HWCoveragePathBatch::OnGenerateDrawStep(ArrayList<HWDrawStep*, 2>& steps,
                                             HWDrawContext* context) {
  if (frame_data_ == nullptr || tiled_path_count_ == 0 ||
      frame_data_->line_texture == nullptr || path_groups_.empty()) {
    return;
  }

  auto* geometry = context->arena_allocator->Make<WGSLCoverageAATileGeometry>(
      frame_data_, tiled_path_offset_, tiled_path_count_, physical_to_layer_,
      enable_conflation_correction_, &path_metas_);
  const auto& paint = path_groups_.front().paint;
  const bool has_color = paint.GetShader() != nullptr;
  auto* fragment = GenShadingFragment(context, paint, false, has_color);
  ConfigureShadingFragment(context, paint, GetBlendPlan(), fragment);

  steps.emplace_back(context->arena_allocator->Make<ColorStep>(
      geometry, fragment, CoverageType::kNone));
}

}  // namespace skity
