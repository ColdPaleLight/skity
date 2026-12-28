// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SRC_GPU_WEB_GPU_SURFACE_WEB_HPP
#define SRC_GPU_WEB_GPU_SURFACE_WEB_HPP

#include <webgpu/webgpu.h>

#include "src/gpu/gpu_surface_impl.hpp"

namespace skity {

class GPUSurfaceImplWEB : public GPUSurfaceImpl {
 public:
  GPUSurfaceImplWEB(const GPUSurfaceDescriptor& desc, GPUContextImpl* ctx,
                    WGPUTexture texture,
                    std::shared_ptr<GPUTexture> intermediate);

  ~GPUSurfaceImplWEB() override;

  GPUTextureFormat GetGPUFormat() const override;

  GPUBackendType GetBackendType() const override;

  std::shared_ptr<Pixmap> ReadPixels(const Rect& rect) override;

#ifdef SKITY_DAWN
  Canvas* LockCanvas(bool clear) override;

  // The presenter observes the one-shot frame without extending its lifetime.
  std::weak_ptr<GPUSurface> TrackAcquisition() {
    acquired_ = std::shared_ptr<GPUSurface>(this, [](GPUSurface*) {});
    return acquired_;
  }
#endif

 protected:
  HWRootLayer* OnBeginNextFrame(bool clear) override;

  void OnFlush() override;

 private:
#ifdef SKITY_DAWN
  std::shared_ptr<GPUSurface> acquired_;
#endif
  WGPUTexture texture_;
  std::shared_ptr<GPUTexture> intermediate_;
};

}  // namespace skity

#endif  // SRC_GPU_WEB_GPU_SURFACE_WEB_HPP
