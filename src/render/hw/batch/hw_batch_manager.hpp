// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SRC_RENDER_HW_BATCH_HW_BATCH_MANAGER_HPP
#define SRC_RENDER_HW_BATCH_HW_BATCH_MANAGER_HPP

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "src/render/hw/batch/hw_batch.hpp"
#include "src/render/hw/batch/hw_batch_bounds.hpp"
#include "src/render/hw/batch/hw_batch_key.hpp"

namespace skity {

struct HWBatchStats {
  uint32_t logical_draw_count = 0;
  uint32_t created_batch_count = 0;
  uint32_t unbatched_draw_count = 0;
  uint32_t opaque_forward_absorptions = 0;
  uint32_t scissor_promotions = 0;
};

class HWBatchManager {
 public:
  static constexpr size_t kMaxOpaqueActiveBatches = 16;
  static constexpr size_t kMaxAlphaLookback = 32;
  static constexpr uint32_t kMaxInstancesPerBatch = 16384;

  HWBatchManager() = default;

  uint32_t ClipEpoch() const { return clip_epoch_; }
  size_t CurrentEpochStartIndex() const { return current_epoch_start_index_; }

  void AdvanceClipEpoch(size_t current_draw_ops_size);

  HWBatch* FindBatchForOpaque(const HWBatchKey& key) const;
  void RegisterOpaqueBatch(HWBatch* batch);

  template <typename Predicate>
  HWBatch* FindBatchForAlpha(const std::vector<HWDraw*>& draw_ops,
                             const HWBatchKey& key, const ItemBounds& bounds,
                             Predicate&& can_accept) const {
    if (draw_ops.size() <= current_epoch_start_index_) {
      return nullptr;
    }

    const size_t available = draw_ops.size() - current_epoch_start_index_;
    const size_t scan_count =
        available < kMaxAlphaLookback ? available : kMaxAlphaLookback;

    for (size_t step = 0; step < scan_count; ++step) {
      HWDraw* node = draw_ops[draw_ops.size() - 1 - step];
      if (node->IsBatch()) {
        auto* candidate = static_cast<HWBatch*>(node);
        if (!candidate->IsSealed() && candidate->GetBatchKey() == key &&
            candidate->GetBatchInstanceCount() < kMaxInstancesPerBatch &&
            (!key.requires_non_overlapping ||
             !candidate->GetBatchBounds().Intersects(bounds)) &&
            can_accept(candidate)) {
          return candidate;
        }
      }

      if (node->GetBatchBounds().Intersects(bounds)) {
        break;
      }
    }

    return nullptr;
  }

  template <typename BatchT, typename AppendFn, typename FactoryFn>
  bool Submit(std::vector<HWDraw*>& draw_ops, bool enable_merging,
              const HWBatchKey& key, const ItemBounds& bounds,
              AppendFn&& try_append, FactoryFn&& make_batch) {
    ++stats_.logical_draw_count;

    if (enable_merging) {
      if (key.write_depth) {
        for (uint32_t i = 0; i < active_opaque_count_; ++i) {
          HWBatch* candidate = active_opaque_batches_[i];
          if (!candidate->IsSealed() && candidate->GetBatchKey() == key &&
              candidate->GetBatchInstanceCount() < kMaxInstancesPerBatch &&
              try_append(static_cast<BatchT*>(candidate))) {
            candidate->MutableBatchBounds().Add(bounds);
            if (!draw_ops.empty() && draw_ops.back() != candidate) {
              ++stats_.opaque_forward_absorptions;
            }
            return true;
          }
        }
      } else {
        HWBatch* target = FindBatchForAlpha(
            draw_ops, key, bounds,
            [&](HWBatch* candidate) {
              return try_append(static_cast<BatchT*>(candidate));
            });
        if (target != nullptr) {
          target->MutableBatchBounds().Add(bounds);
          return true;
        }
      }
    }

    BatchT* created = make_batch();
    if (created == nullptr) {
      return false;
    }
    created->InitBatchBounds(bounds);
    draw_ops.emplace_back(created);
    ++stats_.created_batch_count;

    if (enable_merging) {
      if (key.write_depth) {
        RegisterOpaqueBatch(created);
      }
    } else {
      created->Seal();
    }
    return true;
  }

  void RecordUnbatchedDraw() { ++stats_.unbatched_draw_count; }
  void RecordScissorPromotion() { ++stats_.scissor_promotions; }
  const HWBatchStats& GetStats() const { return stats_; }

 private:
  uint32_t clip_epoch_ = 0;
  size_t current_epoch_start_index_ = 0;
  std::array<HWBatch*, kMaxOpaqueActiveBatches> active_opaque_batches_{};
  uint32_t active_opaque_count_ = 0;
  uint32_t opaque_replace_cursor_ = 0;
  HWBatchStats stats_;
};

}  // namespace skity

#endif  // SRC_RENDER_HW_BATCH_HW_BATCH_MANAGER_HPP
