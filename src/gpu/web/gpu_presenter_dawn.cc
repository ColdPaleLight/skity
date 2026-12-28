// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include <cmath>
#include <limits>
#include <skity/gpu/gpu_context_web.hpp>

#include "src/gpu/web/gpu_context_impl_web.hpp"
#include "src/gpu/web/gpu_device_web.hpp"
#include "src/gpu/web/gpu_surface_web.hpp"

namespace skity {
namespace {

using Status = GPUPresenterStatus;

class DawnPresenter final : public GPUPresenter {
 public:
  DawnPresenter(GPUContextImplWEB* context, WGPUSurface surface,
                const WGPUSurfaceConfiguration& config, DawnFrameQueue& queue)
      : context_(context), surface_(surface), config_(config), queue_(queue) {
    wgpuSurfaceAddRef(surface_);
  }

  ~DawnPresenter() override {
    if (configured_) wgpuSurfaceUnconfigure(surface_);
    wgpuSurfaceRelease(surface_);
  }

  int32_t GetPresentMode() const override { return config_.presentMode; }

  GPUSurfaceAcquireResult AcquireNextSurface(
      const GPUSurfaceAcquireDescriptor& desc) override {
    if (!queue_.IsHealthy()) return {Status::kDeviceLost};
    const double scale = desc.content_scale;
    if (!acquired_.expired() || !(scale > 0) || !std::isfinite(scale) ||
        (desc.sample_count != 1 && desc.sample_count != 4)) {
      return {};
    }
    const auto logical_extent = [scale](uint32_t pixels) {
      const double size = pixels / scale;
      const double nearest = std::round(size);
      return std::round(nearest * scale) == pixels ? nearest : std::ceil(size);
    };
    const auto width = logical_extent(config_.width);
    const auto height = logical_extent(config_.height);
    if (width < 1 || height < 1 ||
        width > std::numeric_limits<uint32_t>::max() ||
        height > std::numeric_limits<uint32_t>::max()) {
      return {};
    }
    // Configure lazily so resize can construct a replacement before retiring
    // the old presenter. Reconfigure also discards an unpresented texture.
    if (!configured_ || reconfigure_) {
      wgpuSurfaceConfigure(surface_, &config_);
      configured_ = true;
      reconfigure_ = false;
    }

    WGPUSurfaceTexture current = WGPU_SURFACE_TEXTURE_INIT;
    wgpuSurfaceGetCurrentTexture(surface_, &current);
    std::unique_ptr<WGPUTextureImpl, decltype(&wgpuTextureRelease)> texture(
        current.texture, wgpuTextureRelease);
    switch (current.status) {
      case WGPUSurfaceGetCurrentTextureStatus_SuccessOptimal:
      case WGPUSurfaceGetCurrentTextureStatus_SuccessSuboptimal:
        break;
      case WGPUSurfaceGetCurrentTextureStatus_Outdated:
      case WGPUSurfaceGetCurrentTextureStatus_Lost:
        return {queue_.IsHealthy() ? Status::kNeedRecreate
                                   : Status::kDeviceLost};
      default:
        return {queue_.IsHealthy() ? Status::kError : Status::kDeviceLost};
    }

    reconfigure_ = true;
    suboptimal_ =
        current.status == WGPUSurfaceGetCurrentTextureStatus_SuccessSuboptimal;
    GPUSurfaceDescriptorWEB target{};
    target.backend = GPUBackendType::kWebGPU;
    target.width = static_cast<uint32_t>(width);
    target.height = static_cast<uint32_t>(height);
    target.sample_count = desc.sample_count;
    target.content_scale = desc.content_scale;
    target.render_options = desc.render_options;
    target.texture = texture.get();
    auto frame = context_->CreateSurface(&target);
    if (!frame)
      return {queue_.IsHealthy() ? Status::kError : Status::kDeviceLost};
    acquired_ =
        static_cast<GPUSurfaceImplWEB*>(frame.get())->TrackAcquisition();
    return {Status::kSuccess, std::move(frame)};
  }

  Status Present(std::unique_ptr<GPUSurface> surface) override {
    if (!queue_.IsHealthy()) return Status::kDeviceLost;
    if (!surface || acquired_.lock().get() != surface.get())
      return Status::kError;
    acquired_.reset();
    if (wgpuSurfacePresent(surface_) != WGPUStatus_Success) {
      return queue_.IsHealthy() ? Status::kNeedRecreate : Status::kDeviceLost;
    }
    reconfigure_ = suboptimal_;
    return Status::kSuccess;
  }

 private:
  GPUContextImplWEB* context_;
  WGPUSurface surface_;
  WGPUSurfaceConfiguration config_;
  DawnFrameQueue& queue_;
  std::weak_ptr<GPUSurface> acquired_;
  bool configured_ = false;
  bool reconfigure_ = false;
  bool suboptimal_ = false;
};

}  // namespace

std::unique_ptr<GPUPresenter> GPUContextImplWEB::CreatePresenter(
    GPUPresenterDescriptor* desc) {
  if (!desc || desc->backend != GPUBackendType::kWebGPU) return {};
  auto surface = static_cast<GPUPresenterDescriptorWEB*>(desc)->surface;
  auto device = static_cast<GPUDeviceWEB*>(GetGPUDevice());
  auto limit = device->GetMaxTextureSize();
  if (!surface || !desc->width || !desc->height || desc->width > limit ||
      desc->height > limit || !device->GetFrameQueue().IsHealthy()) {
    return {};
  }
  auto adapter = wgpuDeviceGetAdapter(device_);
  WGPUSurfaceCapabilities caps = WGPU_SURFACE_CAPABILITIES_INIT;
  auto status = wgpuSurfaceGetCapabilities(surface, adapter, &caps);
  wgpuAdapterRelease(adapter);
  if (status != WGPUStatus_Success) return {};

  WGPUSurfaceConfiguration config = WGPU_SURFACE_CONFIGURATION_INIT;
  config.width = desc->width;
  config.height = desc->height;
  config.device = device_;
  config.presentMode = WGPUPresentMode_Fifo;
  for (size_t i = 0; i < caps.formatCount; ++i) {
    if (caps.formats[i] == WGPUTextureFormat_BGRA8Unorm ||
        caps.formats[i] == WGPUTextureFormat_RGBA8Unorm) {
      config.format = caps.formats[i];
      break;
    }
  }
  config.usage = caps.usages &
                 (WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
  wgpuSurfaceCapabilitiesFreeMembers(caps);
  if (config.format == WGPUTextureFormat_Undefined ||
      !(config.usage & WGPUTextureUsage_RenderAttachment)) {
    return {};
  }
  return std::make_unique<DawnPresenter>(this, surface, config,
                                         device->GetFrameQueue());
}

}  // namespace skity
