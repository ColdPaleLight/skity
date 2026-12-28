// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "src/gpu/web/gpu_command_buffer_web.hpp"

#include "src/gpu/web/gpu_blit_pass_web.hpp"
#include "src/gpu/web/gpu_render_pass_web.hpp"

namespace skity {

GPUCommandBufferWEB::GPUCommandBufferWEB(WGPUDevice device, WGPUQueue queue,
                                         WGPUCommandEncoder encoder)
    : device_(device), queue_(queue), encoder_(encoder) {}

GPUCommandBufferWEB::~GPUCommandBufferWEB() {
  wgpuCommandEncoderRelease(encoder_);
}

std::shared_ptr<GPUBlitPass> GPUCommandBufferWEB::BeginBlitPass() {
  return std::make_shared<GPUBlitPassWEB>(device_, shared_from_this());
}

std::shared_ptr<GPURenderPass> GPUCommandBufferWEB::BeginRenderPass(
    const GPURenderPassDescriptor& desc) {
  return std::make_shared<GPURenderPassWEB>(desc, device_, shared_from_this());
}

bool GPUCommandBufferWEB::Submit(const GPUSubmitInfo* submit_info) {
  (void)submit_info;
  if (!recording_) return false;
  recording_ = false;
  WGPUCommandBufferDescriptor desc = {};

  WGPUCommandBuffer command_buffer = wgpuCommandEncoderFinish(encoder_, &desc);

  if (!command_buffer) {
    return false;
  }

  wgpuQueueSubmit(queue_, 1, &command_buffer);

  wgpuCommandBufferRelease(command_buffer);

  return true;
}

}  // namespace skity
