// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "src/render/hw/batch/hw_batch_manager.hpp"

namespace skity {

void HWBatchManager::AdvanceClipEpoch(size_t current_draw_ops_size) {
  ++clip_epoch_;
  current_epoch_start_index_ = current_draw_ops_size;
  active_opaque_count_ = 0;
  opaque_replace_cursor_ = 0;
}

HWBatch* HWBatchManager::FindBatchForOpaque(const HWBatchKey& key) const {
  for (uint32_t i = 0; i < active_opaque_count_; ++i) {
    HWBatch* candidate = active_opaque_batches_[i];
    if (candidate->GetBatchKey() == key &&
        candidate->GetBatchInstanceCount() < kMaxInstancesPerBatch) {
      return candidate;
    }
  }
  return nullptr;
}

void HWBatchManager::RegisterOpaqueBatch(HWBatch* batch) {
  if (batch == nullptr) {
    return;
  }
  if (active_opaque_count_ < kMaxOpaqueActiveBatches) {
    active_opaque_batches_[active_opaque_count_++] = batch;
    return;
  }
  active_opaque_batches_[opaque_replace_cursor_] = batch;
  opaque_replace_cursor_ =
      (opaque_replace_cursor_ + 1) % static_cast<uint32_t>(kMaxOpaqueActiveBatches);
}

}  // namespace skity
