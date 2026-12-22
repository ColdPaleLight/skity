// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SRC_RENDER_HW_BATCH_HW_IMAGE_RECT_BATCH_HPP
#define SRC_RENDER_HW_BATCH_HW_IMAGE_RECT_BATCH_HPP

#include <cstdint>
#include <memory>
#include <skity/geometry/matrix.hpp>
#include <skity/geometry/rect.hpp>
#include <skity/graphic/paint.hpp>

#include "src/gpu/gpu_sampler.hpp"
#include "src/gpu/gpu_texture.hpp"
#include "src/render/hw/batch/hw_batch.hpp"
#include "src/render/hw/draw/geometry/wgsl_image_rect_geometry.hpp"

namespace skity {

class HWLayer;

struct ImageRectBatchItem {
  Matrix transform = Matrix{};
  Rect dst_rect = Rect::MakeEmpty();
  Rect uv_rect = Rect::MakeEmpty();
  std::shared_ptr<GPUTexture> texture;
  std::shared_ptr<GPUSampler> sampler;
  GPUSamplerDescriptor sampler_desc{};
  float alpha = 1.f;
  bool is_unpremul = false;
  uint32_t raw_depth = 0;
};

class HWImageRectBatch final : public HWBatch {
 public:
  HWImageRectBatch(const HWBatchKey& key, const Paint& paint,
                   const ImageRectBatchItem& first);

  ~HWImageRectBatch() override = default;

  static HWBatchTypeId TypeId();

  static void Submit(HWLayer* layer, const ImageRectBatchItem& item,
                     const Rect& raw_layer_bounds, const Paint& paint,
                     const HWBlendPlan& plan, uint32_t sample_count,
                     bool write_depth, bool requires_non_overlapping);

  HWDrawType GetDrawType() const override { return HWDrawType::kRect; }

  static uint64_t ComputeMaterialSubKey(const GPUSamplerDescriptor& sampler_desc,
                                        const Paint& paint);

  bool TryAppend(const ImageRectBatchItem& item, const Paint& paint);

  const ImageRectGeometryData& GetGeometryData() const { return data_; }

 protected:
  void OnGenerateDrawStep(ArrayList<HWDrawStep*, 2>& steps,
                          HWDrawContext* context) override;

 private:
  ImageRectGeometryData data_;
  GPUSamplerDescriptor sampler_desc_{};
  Paint paint_;
};

}  // namespace skity

#endif  // SRC_RENDER_HW_BATCH_HW_IMAGE_RECT_BATCH_HPP
