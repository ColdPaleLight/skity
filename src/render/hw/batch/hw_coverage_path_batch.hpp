// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SRC_RENDER_HW_BATCH_HW_COVERAGE_PATH_BATCH_HPP
#define SRC_RENDER_HW_BATCH_HW_COVERAGE_PATH_BATCH_HPP

#include <cstddef>
#include <cstdint>
#include <skity/graphic/paint.hpp>
#include <skity/graphic/path.hpp>
#include <vector>

#include "src/render/hw/batch/hw_batch.hpp"
#include "src/render/hw/coverage/coverage_aa_frame_data.hpp"
#include "src/render/hw/draw/geometry/wgsl_coverage_aa_tile_geometry.hpp"
#include "src/utils/batch_group.hpp"

namespace skity {

class CoverageAARenderer;
class HWLayer;

class HWCoveragePathBatch final : public HWBatch {
 public:
  HWCoveragePathBatch(const HWBatchKey& key, Matrix local_to_physical,
                      Matrix physical_to_layer, Path path, Paint paint,
                      bool enable_conflation_correction, uint32_t raw_depth);

  ~HWCoveragePathBatch() override = default;

  static HWBatchTypeId TypeId();

  static void Submit(HWLayer* layer, const Matrix& local_to_physical,
                     const Matrix& physical_to_layer, Path path,
                     const Paint& paint, const Rect& raw_layer_bounds,
                     const HWBlendPlan& plan, uint32_t sample_count,
                     bool enable_conflation_correction,
                     CoverageAARenderer* renderer);

  HWDrawType GetDrawType() const override { return HWDrawType::kPath; }

  const std::vector<BatchGroup<Path>>& GetPathGroups() const {
    return path_groups_;
  }

  bool TryAppend(Matrix local_to_physical, Path path, Paint paint,
                 uint32_t raw_depth);

  void SetTiledPathRange(size_t offset, size_t count);

  void SetCoverageAAFrameData(const CoverageAAFrameData* frame_data);

 protected:
  void OnGenerateDrawStep(ArrayList<HWDrawStep*, 2>& steps,
                          HWDrawContext* context) override;

 private:
  std::vector<BatchGroup<Path>> path_groups_;
  std::vector<CoverageAAPathMeta> path_metas_;
  Matrix physical_to_layer_;
  bool enable_conflation_correction_ = false;
  const CoverageAAFrameData* frame_data_ = nullptr;
  size_t tiled_path_offset_ = 0;
  size_t tiled_path_count_ = 0;
};

}  // namespace skity

#endif  // SRC_RENDER_HW_BATCH_HW_COVERAGE_PATH_BATCH_HPP
