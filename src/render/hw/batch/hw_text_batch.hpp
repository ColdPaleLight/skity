// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SRC_RENDER_HW_BATCH_HW_TEXT_BATCH_HPP
#define SRC_RENDER_HW_BATCH_HW_TEXT_BATCH_HPP

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <skity/graphic/paint.hpp>
#include <vector>

#include "src/render/hw/batch/hw_batch.hpp"
#include "src/render/hw/draw/geometry/wgsl_text_geometry.hpp"

namespace skity {

class HWLayer;

struct TextBatchItem {
  Matrix draw_transform = Matrix{};
  Matrix quad_transform = Matrix{};
  const std::vector<GlyphRect>* quads = nullptr;
  const Paint* paint = nullptr;
  const TextGeometryData::BatchedTexture* textures = nullptr;
  const std::shared_ptr<GPUSampler>* sampler = nullptr;
  TextAtlasEffect effect = TextAtlasEffect::kA8Coverage;
  bool is_stroke = false;
  std::optional<Matrix> layer_to_local;
  uint32_t raw_depth = 0;
};

class HWTextBatch final : public HWBatch {
 public:
  HWTextBatch(const HWBatchKey& key, const TextBatchItem& item);

  ~HWTextBatch() override = default;

  static HWBatchTypeId TypeId();

  static void Submit(HWLayer* layer, const TextBatchItem& item,
                     const Rect& raw_layer_bounds, const HWBlendPlan& plan,
                     uint32_t sample_count, bool requires_non_overlapping);

  HWDrawType GetDrawType() const override { return HWDrawType::kText; }

  static Matrix ResolveNormalizedTransform(const Matrix& draw_transform,
                                           const Paint& paint);

  static uint64_t ComputeMaterialSubKey(
      const Matrix& normalized_transform, TextAtlasEffect effect,
      const std::shared_ptr<GPUSampler>& sampler,
      const std::optional<Matrix>& layer_to_local, const Paint& paint);

  bool TryAppend(const TextBatchItem& item);

  const TextGeometryData& GetGeometryData() const { return geometry_data_; }

 protected:
  void OnGenerateDrawStep(ArrayList<HWDrawStep*, 2>& steps,
                          HWDrawContext* context) override;

 private:
  bool CanAcceptPaintAndState(const TextBatchItem& item) const;

  TextGeometryData geometry_data_;
  Paint first_paint_;
  // Paint copies share a mutable Shader; preserve its matrix at draw recording.
  Matrix shader_local_matrix_;
  bool is_stroke_ = false;
};

}  // namespace skity

#endif  // SRC_RENDER_HW_BATCH_HW_TEXT_BATCH_HPP
