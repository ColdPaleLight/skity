// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "src/gpu/web/gpu_surface_web.hpp"

#include "src/gpu/web/gpu_context_impl_web.hpp"
#include "src/gpu/web/gpu_device_web.hpp"
#include "src/gpu/web/gpu_texture_web.hpp"
#include "src/render/hw/web/web_root_layer.hpp"

namespace skity {

GPUSurfaceImplWEB::GPUSurfaceImplWEB(const GPUSurfaceDescriptor& desc,
                                     GPUContextImpl* ctx, WGPUTexture texture,
                                     std::shared_ptr<GPUTexture> intermediate)
    : GPUSurfaceImpl(desc, ctx),
      texture_(texture),
      intermediate_(std::move(intermediate)) {
  wgpuTextureAddRef(texture_);
}

GPUSurfaceImplWEB::~GPUSurfaceImplWEB() { wgpuTextureRelease(texture_); }

GPUTextureFormat GPUSurfaceImplWEB::GetGPUFormat() const {
  auto format = wgpuTextureGetFormat(texture_);

  switch (format) {
    case WGPUTextureFormat_BGRA8Unorm:
      return GPUTextureFormat::kBGRA8Unorm;
    case WGPUTextureFormat_RGBA8Unorm:
      return GPUTextureFormat::kRGBA8Unorm;
    default:
      return GPUTextureFormat::kBGRA8Unorm;
  }
}

GPUBackendType GPUSurfaceImplWEB::GetBackendType() const {
  return GPUBackendType::kWebGPU;
}

std::shared_ptr<Pixmap> GPUSurfaceImplWEB::ReadPixels(const Rect& rect) {
#ifdef SKITY_DAWN
  if (rect.IsEmpty() || !rect.IsFinite() || rect.Left() < 0 || rect.Top() < 0 ||
      rect.Right() > wgpuTextureGetWidth(texture_) ||
      rect.Bottom() > wgpuTextureGetHeight(texture_)) {
    return {};
  }
  Rect bounds = rect;
  bounds.RoundOut();
  GPURegion region{static_cast<uint32_t>(bounds.Left()),
                   static_cast<uint32_t>(bounds.Top()),
                   static_cast<uint32_t>(bounds.Width()),
                   static_cast<uint32_t>(bounds.Height())};
  auto* device = static_cast<GPUDeviceWEB*>(GetGPUContext()->GetGPUDevice());
  auto data = device->ReadPixels(texture_, region);
  if (!data) {
    return {};
  }
  auto type = GetGPUFormat() == GPUTextureFormat::kBGRA8Unorm
                  ? ColorType::kBGRA
                  : ColorType::kRGBA;
  auto pixels =
      std::make_shared<Pixmap>(std::move(data), region.width, region.height,
                               AlphaType::kPremul_AlphaType, type);
  pixels->SetColorInfo(AlphaType::kPremul_AlphaType, type, GetColorSpace());
  return pixels;
#else
  return {};
#endif
}

#ifdef SKITY_DAWN
Canvas* GPUSurfaceImplWEB::LockCanvas(bool clear) {
  auto* device = static_cast<GPUDeviceWEB*>(GetGPUContext()->GetGPUDevice());
  if (!device->GetFrameQueue().IsHealthy()) {
    GetGPUContext()->TriggerErrorCallback(GPUError::kGPUError,
                                          "Dawn device unavailable");
    return nullptr;
  }
  return GPUSurfaceImpl::LockCanvas(clear);
}
#endif

HWRootLayer* GPUSurfaceImplWEB::OnBeginNextFrame(bool clear) {
  auto color =
      intermediate_
          ? static_cast<GPUTextureWEB*>(intermediate_.get())->GetTexture()
          : texture_;
  auto root_layer = GetArenaAllocator()->Make<WebRootLayer>(
      wgpuTextureGetWidth(texture_), wgpuTextureGetHeight(texture_),
      Rect::MakeWH(GetWidth(), GetHeight()), GetGPUFormat(), color,
      intermediate_ ? texture_ : nullptr);

  root_layer->SetClearSurface(clear || GetSampleCount() > 1);
  root_layer->SetSampleCount(GetSampleCount());
  root_layer->SetArenaAllocator(GetArenaAllocator());

  if (!clear && GetSampleCount() > 1 &&
      root_layer->SupportsTextureCopyDstRead()) {
    root_layer->SetColorSpace(GetColorSpace());
    root_layer->LoadPreviousFrame();
  }
  return root_layer;
}

void GPUSurfaceImplWEB::OnFlush() {
#ifdef SKITY_DAWN
  auto* device = static_cast<GPUDeviceWEB*>(GetGPUContext()->GetGPUDevice());
  if (!device->GetFrameQueue().EndFrame(device->GetQueue())) {
    GetGPUContext()->TriggerErrorCallback(
        GPUError::kGPUError, "Dawn queue failed, timed out or device lost");
  }
#endif
}

}  // namespace skity
