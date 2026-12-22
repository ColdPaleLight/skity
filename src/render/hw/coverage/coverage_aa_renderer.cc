// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "src/render/hw/coverage/coverage_aa_renderer.hpp"

#include "src/gpu/gpu_command_buffer.hpp"
#include "src/gpu/gpu_context_impl.hpp"
#include "src/gpu/gpu_device.hpp"
#include "src/gpu/gpu_texture.hpp"
#include "src/logging.hpp"
#include "src/render/hw/batch/hw_coverage_path_batch.hpp"
#include "src/render/hw/coverage/coverage_aa_line_encoder.hpp"

namespace skity {

CoverageAARenderer::CoverageAARenderer()
    : path_tiler_(std::make_unique<CoverageAAPathTiler>(
          frame_data_.tiles, lines_, line_range_counts_)) {}

void CoverageAARenderer::AddBatch(HWCoveragePathBatch* batch) {
  batches_.push_back(batch);
  batch->SetCoverageAAFrameData(&frame_data_);
}

void CoverageAARenderer::BeginFrame() {
  batches_.clear();
  frame_data_.Reset();
  lines_.clear();
  line_range_counts_.clear();
}

void CoverageAARenderer::PrepareFrame(HWDrawContext* context,
                                      GPUCommandBuffer* command_buffer) {
  if (context == nullptr || command_buffer == nullptr ||
      context->gpuContext == nullptr || batches_.empty() ||
      context->gpuContext->GetGPUDevice() == nullptr) {
    return;
  }

  DEBUG_CHECK(frame_data_.tiled_paths.empty());
  size_t total_path_count = 0;
  for (const auto* batch : batches_) {
    total_path_count += batch->GetPathGroups().size();
  }
  frame_data_.tiled_paths.reserve(total_path_count);
  for (auto* batch : batches_) {
    // Keep each batch's tiled paths and tiles contiguous. The geometry uses the
    // first and last tiled paths to derive the batch's complete tile span.
    size_t offset = frame_data_.tiled_paths.size();
    for (const auto& group : batch->GetPathGroups()) {
      frame_data_.tiled_paths.push_back(path_tiler_->Tile(
          group.item, group.transform, &batch->GetScissorBox()));
    }
    batch->SetTiledPathRange(offset, frame_data_.tiled_paths.size() - offset);
  }

  auto* device = context->gpuContext->GetGPUDevice();
  EncodeCoverageAALines(lines_, line_range_counts_, device->GetMaxTextureSize(),
                        frame_data_.encoded_lines);

  GPUTextureDescriptor line_desc{};
  line_desc.width = frame_data_.encoded_lines.texture_width;
  line_desc.height = frame_data_.encoded_lines.texture_height;
  line_desc.mip_level_count = 1;
  line_desc.sample_count = 1;
  line_desc.format = GPUTextureFormat::kRGBA16Uint;
  line_desc.storage_mode = GPUTextureStorageMode::kHostVisible;
  line_desc.usage =
      static_cast<GPUTextureUsageMask>(GPUTextureUsage::kCopyDst) |
      static_cast<GPUTextureUsageMask>(GPUTextureUsage::kTextureBinding);
  frame_data_.line_texture = device->CreateTexture(line_desc);
  if (frame_data_.line_texture == nullptr) {
    return;
  }
  frame_data_.line_texture->UploadData(
      0, 0, frame_data_.encoded_lines.texture_width,
      frame_data_.encoded_lines.texture_height,
      frame_data_.encoded_lines.texture_data.data());

  command_buffer->HoldResource(frame_data_.line_texture);
}

}  // namespace skity
