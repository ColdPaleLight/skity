// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SRC_GPU_WEB_GPU_DEVICE_WEB_HPP
#define SRC_GPU_WEB_GPU_DEVICE_WEB_HPP

#include <webgpu/webgpu.h>

#include <map>

#include "src/gpu/gpu_device.hpp"
#ifdef SKITY_DAWN
#include "src/gpu/web/gpu_queue_dawn.hpp"
#endif

namespace skity {

class GPUDeviceWEB : public GPUDevice {
 public:
  GPUDeviceWEB(WGPUDevice device, WGPUQueue queue);

  ~GPUDeviceWEB() override;

  bool BlitTexture(WGPUCommandEncoder encoder, WGPUTexture src,
                   uint32_t src_level, WGPUTexture dst, uint32_t dst_level);

  WGPUQueue GetQueue() const { return queue_; }

  bool CanUseMSAA() override { return true; }

  uint32_t GetBufferAlignment() override {
    return limits_.minUniformBufferOffsetAlignment;
  }

  uint32_t GetMaxTextureSize() override {
    return limits_.maxTextureDimension2D;
  }

  std::unique_ptr<GPUBuffer> CreateBuffer(
      const GPUBufferDescriptor& desc) override;

  std::shared_ptr<GPUShaderFunction> CreateShaderFunction(
      const GPUShaderFunctionDescriptor& desc) override;

  std::unique_ptr<GPURenderPipeline> CreateRenderPipeline(
      const GPURenderPipelineDescriptor& desc) override;

  std::unique_ptr<GPURenderPipeline> ClonePipeline(
      GPURenderPipeline* base,
      const GPURenderPipelineDescriptor& desc) override;

  std::shared_ptr<GPUCommandBuffer> CreateCommandBuffer() override;

  std::shared_ptr<GPUSampler> CreateSampler(
      const GPUSamplerDescriptor& desc) override;

  std::shared_ptr<GPUTexture> CreateTexture(
      const GPUTextureDescriptor& desc) override;

  std::shared_ptr<GPUShaderModule> CreateShaderModule(
      const GPUShaderModuleDescriptor& desc) override;

  WGPUDevice GetDevice() const { return device_; }

#ifdef SKITY_DAWN
  DawnFrameQueue& GetFrameQueue() { return frame_queue_; }

  std::shared_ptr<Data> ReadPixels(WGPUTexture texture,
                                   const GPURegion& region) const;
#endif

 private:
  WGPUDevice device_;
  WGPUQueue queue_;
  WGPULimits limits_ = {};
  std::map<WGPUTextureFormat, WGPURenderPipeline> blit_pipelines_;
  WGPUSampler blit_sampler_ = nullptr;
#ifdef SKITY_DAWN
  DawnFrameQueue frame_queue_{device_};
#endif
};

}  // namespace skity

#endif  // SRC_GPU_WEB_GPU_DEVICE_WEB_HPP
