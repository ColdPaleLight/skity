// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "src/render/hw/batch/hw_image_rect_batch.hpp"

#include "src/render/hw/draw/fragment/wgsl_solid_color.hpp"
#include "src/render/hw/draw/step/color_step.hpp"
#include "src/render/hw/draw/wgx_utils.hpp"

namespace skity {

uint64_t HWImageRectBatch::ComputeMaterialSubKey(
    const GPUSamplerDescriptor& sampler_desc, const Paint& paint) {
  uint64_t h = 0;
  const uint64_t sbits =
      static_cast<uint64_t>(sampler_desc.mag_filter) |
      (static_cast<uint64_t>(sampler_desc.min_filter) << 8) |
      (static_cast<uint64_t>(sampler_desc.mipmap_filter) << 16);
  h = HWBatchKey::MixHash(h, sbits);
  h = HWBatchKey::MixHash(h, HashPointerKey(paint.GetColorFilter().get()));
  return h;
}

HWImageRectBatch::HWImageRectBatch(const HWBatchKey& key, const Paint& paint,
                                   const ImageRectBatchItem& first)
    : HWBatch(Matrix{}, key), sampler_desc_(first.sampler_desc), paint_(paint) {
  data_.textures[0] = first.texture;
  data_.sampler = first.sampler;
  data_.instances.push_back(ImageRectGeometryData::Instance{
      first.dst_rect,
      first.uv_rect,
      {first.transform.GetScaleX(), first.transform.GetSkewY(),
       first.transform.GetSkewX(), first.transform.GetScaleY()},
      {first.transform.GetTranslateX(), first.transform.GetTranslateY()},
      0,
      first.alpha,
      first.is_unpremul ? 1.f : 0.f,
      first.raw_depth,
  });
  SetBatchInstanceCount(1);
}

bool HWImageRectBatch::TryAppend(const ImageRectBatchItem& item) {
  if (!item.texture) {
    return false;
  }
  if (sampler_desc_.mag_filter != item.sampler_desc.mag_filter ||
      sampler_desc_.min_filter != item.sampler_desc.min_filter ||
      sampler_desc_.mipmap_filter != item.sampler_desc.mipmap_filter) {
    return false;
  }

  int matched_slot = -1;
  for (int i = 0; i < 4; ++i) {
    if (data_.textures[i] == item.texture) {
      matched_slot = i;
      break;
    }
  }
  if (matched_slot < 0) {
    for (int i = 0; i < 4; ++i) {
      if (data_.textures[i] == nullptr) {
        data_.textures[i] = item.texture;
        matched_slot = i;
        break;
      }
    }
  }
  if (matched_slot < 0) {
    return false;
  }

  data_.instances.push_back(ImageRectGeometryData::Instance{
      item.dst_rect,
      item.uv_rect,
      {item.transform.GetScaleX(), item.transform.GetSkewY(),
       item.transform.GetSkewX(), item.transform.GetScaleY()},
      {item.transform.GetTranslateX(), item.transform.GetTranslateY()},
      static_cast<uint32_t>(matched_slot),
      item.alpha,
      item.is_unpremul ? 1.f : 0.f,
      item.raw_depth,
  });
  AddBatchInstanceCount(1);
  return true;
}

void HWImageRectBatch::OnGenerateDrawStep(ArrayList<HWDrawStep*, 2>& steps,
                                          HWDrawContext* context) {
  auto* geometry = context->arena_allocator->Make<WGSLImageRectGeometry>(data_);
  auto* fragment = context->arena_allocator->Make<WGSLSolidColor>(Colors::kWhite);
  ConfigureShadingFragment(context, paint_, GetBlendPlan(), fragment);
  steps.emplace_back(context->arena_allocator->Make<ColorStep>(
      geometry, fragment, CoverageType::kNone, WritesDepth()));
}

}  // namespace skity
