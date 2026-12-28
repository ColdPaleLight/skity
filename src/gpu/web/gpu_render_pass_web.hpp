// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SRC_GPU_WEB_GPU_RENDER_PASS_WEB_HPP
#define SRC_GPU_WEB_GPU_RENDER_PASS_WEB_HPP

#include <webgpu/webgpu.h>

#include "src/gpu/gpu_render_pass.hpp"

namespace skity {

class GPUCommandBufferWEB;

class GPURenderPassWEB : public GPURenderPass {
 public:
  GPURenderPassWEB(const GPURenderPassDescriptor& desc, WGPUDevice device,
                   std::shared_ptr<GPUCommandBufferWEB> command);
  ~GPURenderPassWEB() override;

  void EncodeCommands(
      std::optional<GPUViewport> viewport = std::nullopt,
      std::optional<GPUScissorRect> scissor = std::nullopt) override;

 private:
  WGPURenderPassEncoder BeginRenderPass();

  WGPUDevice device_;
  std::shared_ptr<GPUCommandBufferWEB> command_;
};

}  // namespace skity

#endif  // SRC_GPU_WEB_GPU_RENDER_PASS_WEB_HPP
