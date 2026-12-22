// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SRC_RENDER_HW_BATCH_HW_BATCH_HPP
#define SRC_RENDER_HW_BATCH_HW_BATCH_HPP

#include <cstdint>

#include "src/render/hw/batch/hw_batch_key.hpp"
#include "src/render/hw/draw/hw_dynamic_draw.hpp"

namespace skity {

class HWBatch : public HWDynamicDraw {
 public:
  HWBatch(Matrix transform, const HWBatchKey& key)
      : HWDynamicDraw(transform), batch_key_(key) {}

  ~HWBatch() override = default;

  bool IsBatch() const override { return true; }

  bool IsSealed() const { return sealed_; }

  void Seal() { sealed_ = true; }

  const HWBatchKey& GetBatchKey() const { return batch_key_; }

  bool WritesDepth() const { return batch_key_.write_depth; }

  uint32_t GetBatchInstanceCount() const { return instance_count_; }

 protected:
  void AddBatchInstanceCount(uint32_t count) { instance_count_ += count; }

  void SetBatchInstanceCount(uint32_t count) { instance_count_ = count; }

 private:
  HWBatchKey batch_key_;
  uint32_t instance_count_ = 0;
  bool sealed_ = false;
};

}  // namespace skity

#endif  // SRC_RENDER_HW_BATCH_HW_BATCH_HPP
