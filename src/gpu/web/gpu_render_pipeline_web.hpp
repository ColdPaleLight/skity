// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SRC_GPU_WEB_GPU_RENDER_PIPELINE_WEB_HPP
#define SRC_GPU_WEB_GPU_RENDER_PIPELINE_WEB_HPP

#include <webgpu/webgpu.h>

#include <vector>

#include "src/gpu/gpu_render_pipeline.hpp"

namespace skity {

class GPURenderPipelineWeb : public GPURenderPipeline {
 public:
  GPURenderPipelineWeb(const GPURenderPipelineDescriptor& desc,
                       WGPURenderPipeline pipeline);
  ~GPURenderPipelineWeb() override;

  WGPUBindGroupLayout GetBindGroupLayout(uint32_t group);

  bool UsesDynamicOffsets() const { return dynamic_offsets_; }

  WGPURenderPipeline GetRenderPipeline() const { return pipeline_; }

  static std::unique_ptr<GPURenderPipeline> Create(
      WGPUDevice device, const GPURenderPipelineDescriptor& desc,
      const WGPULimits& limits);

 private:
  WGPURenderPipeline pipeline_;
  bool dynamic_offsets_ = false;
  std::vector<WGPUBindGroupLayout> layouts_;
};

}  // namespace skity

#endif  // SRC_GPU_WEB_GPU_RENDER_PIPELINE_WEB_HPP
