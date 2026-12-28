// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SRC_GPU_WEB_GPU_CONTEXT_IMPL_WEB_HPP
#define SRC_GPU_WEB_GPU_CONTEXT_IMPL_WEB_HPP

#include <webgpu/webgpu.h>

#include "src/gpu/gpu_context_impl.hpp"

namespace skity {

class GPUContextImplWEB : public GPUContextImpl {
 public:
  GPUContextImplWEB(WGPUDevice device, WGPUQueue queue);
  ~GPUContextImplWEB() override;

  std::unique_ptr<GPUSurface> CreateSurface(
      GPUSurfaceDescriptor* desc) override;

#ifdef SKITY_DAWN
  std::shared_ptr<Texture> CreateTexture(TextureFormat format, uint32_t width,
                                         uint32_t height,
                                         AlphaType alpha_type) override;
  std::shared_ptr<Texture> CreateTextureWithDesc(
      const TextureDescriptor* desc) override;

  std::unique_ptr<GPUPresenter> CreatePresenter(
      GPUPresenterDescriptor* desc) override;
#endif

 protected:
  std::unique_ptr<GPUDevice> CreateGPUDevice() override;

  std::shared_ptr<GPUTexture> OnWrapTexture(GPUBackendTextureInfo* info,
                                            ReleaseCallback callback,
                                            ReleaseUserData user_data) override;

  std::unique_ptr<GPURenderTarget> OnCreateRenderTarget(
      const GPURenderTargetDescriptor& desc,
      std::shared_ptr<Texture> texture) override;

  std::shared_ptr<Data> OnReadPixels(
      const std::shared_ptr<GPUTexture>& texture) const override;

 private:
  WGPUDevice device_ = {};
  WGPUQueue queue_ = {};
};

}  // namespace skity

#endif  // SRC_GPU_WEB_GPU_CONTEXT_IMPL_WEB_HPP
