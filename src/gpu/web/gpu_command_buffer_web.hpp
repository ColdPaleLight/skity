// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SRC_GPU_WEB_GPU_COMMAND_BUFFER_WEB_HPP
#define SRC_GPU_WEB_GPU_COMMAND_BUFFER_WEB_HPP

#include <webgpu/webgpu.h>

#include "src/gpu/gpu_command_buffer.hpp"

namespace skity {

class GPUCommandBufferWEB
    : public GPUCommandBuffer,
      public std::enable_shared_from_this<GPUCommandBufferWEB> {
 public:
  GPUCommandBufferWEB(WGPUDevice device, WGPUQueue queue,
                      WGPUCommandEncoder encoder);
  ~GPUCommandBufferWEB() override;

  std::shared_ptr<GPURenderPass> BeginRenderPass(
      const GPURenderPassDescriptor& desc) override;

  std::shared_ptr<GPUBlitPass> BeginBlitPass() override;

  bool Submit(const GPUSubmitInfo* submit_info = nullptr) override;

  // All passes share the encoder. If a pass cannot be encoded, discard the
  // whole frame rather than committing a partial image.
  void Abort() { recording_ = false; }
  bool IsRecording() const { return recording_; }
  WGPUCommandEncoder GetEncoder() const { return encoder_; }

 private:
  WGPUDevice device_;
  WGPUQueue queue_;
  WGPUCommandEncoder encoder_;
  bool recording_ = true;
};

}  // namespace skity

#endif  // SRC_GPU_WEB_GPU_COMMAND_BUFFER_WEB_HPP
