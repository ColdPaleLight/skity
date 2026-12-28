// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "src/gpu/web/gpu_context_impl_web.hpp"

#include <cmath>
#include <skity/gpu/gpu_context_web.hpp>

#include "src/gpu/texture_impl.hpp"
#include "src/gpu/web/format_web.hpp"
#include "src/gpu/web/gpu_device_web.hpp"
#include "src/gpu/web/gpu_surface_web.hpp"
#include "src/gpu/web/gpu_texture_web.hpp"

namespace skity {

namespace {

// Integer logical bounds must include the final, potentially partial pixel
// column on displays whose physical extent is not divisible by their scale.
bool MatchesExtent(uint32_t logical, float scale, uint32_t pixels) {
  return scale > 0 && std::isfinite(scale) &&
         (std::round(logical * scale) == pixels ||
          std::ceil(static_cast<double>(pixels) / scale) == logical);
}

bool IsTexture2D(WGPUTexture texture, WGPUTextureUsage usage) {
  return texture && (wgpuTextureGetUsage(texture) & usage) &&
         wgpuTextureGetDimension(texture) == WGPUTextureDimension_2D &&
         wgpuTextureGetDepthOrArrayLayers(texture) == 1 &&
         wgpuTextureGetSampleCount(texture) == 1;
}

}  // namespace

std::unique_ptr<GPUContext> WebContextCreate(WGPUDevice device,
                                             WGPUQueue queue) {
  if (!device || !queue) {
    return nullptr;
  }

#ifdef SKITY_DAWN
  auto default_queue = wgpuDeviceGetQueue(device);
  if (default_queue) wgpuQueueRelease(default_queue);
  if (queue != default_queue) {
    return {};
  }
#endif
  auto ctx = std::make_unique<GPUContextImplWEB>(device, queue);

  if (!ctx->Init()) {
    return nullptr;
  }

  return ctx;
}

GPUContextImplWEB::GPUContextImplWEB(WGPUDevice device, WGPUQueue queue)
    : GPUContextImpl(GPUBackendType::kWebGPU), device_(device), queue_(queue) {
  wgpuDeviceAddRef(device_);
  wgpuQueueAddRef(queue_);
}

GPUContextImplWEB::~GPUContextImplWEB() {
  ResetOwnedResources();
  wgpuQueueRelease(queue_);
  wgpuDeviceRelease(device_);
}

std::unique_ptr<GPUSurface> GPUContextImplWEB::CreateSurface(
    GPUSurfaceDescriptor* desc) {
  if (desc == nullptr || desc->backend != GPUBackendType::kWebGPU) {
    return {};
  }

  auto desc_web = static_cast<GPUSurfaceDescriptorWEB*>(desc);

  if (!IsTexture2D(desc_web->texture, WGPUTextureUsage_RenderAttachment) ||
      (desc->sample_count != 1 && desc->sample_count != 4) ||
      desc->width == 0 || desc->height == 0 ||
      !MatchesExtent(desc->width, desc->content_scale,
                     wgpuTextureGetWidth(desc_web->texture)) ||
      !MatchesExtent(desc->height, desc->content_scale,
                     wgpuTextureGetHeight(desc_web->texture))) {
    return {};
  }

  auto format = wgpuTextureGetFormat(desc_web->texture);
  if (format != WGPUTextureFormat_RGBA8Unorm &&
      format != WGPUTextureFormat_BGRA8Unorm) {
    return {};
  }

  auto* device = static_cast<GPUDeviceWEB*>(GetGPUDevice());
#ifdef SKITY_DAWN
  if (!device->GetFrameQueue().IsHealthy()) {
    TriggerErrorCallback(GPUError::kGPUError, "Dawn device unavailable");
    return {};
  }
#endif
  std::shared_ptr<GPUTexture> intermediate;
  if (!(wgpuTextureGetUsage(desc_web->texture) & WGPUTextureUsage_CopySrc)) {
    // Some swapchains allow only RenderAttachment. Keep the previous frame
    // and destination reads in a private texture and present with one draw.
    GPUTextureDescriptor color{};
    color.width = wgpuTextureGetWidth(desc_web->texture);
    color.height = wgpuTextureGetHeight(desc_web->texture);
    color.format = format == WGPUTextureFormat_BGRA8Unorm
                       ? GPUTextureFormat::kBGRA8Unorm
                       : GPUTextureFormat::kRGBA8Unorm;
    color.usage =
        static_cast<GPUTextureUsageMask>(GPUTextureUsage::kRenderAttachment) |
        static_cast<GPUTextureUsageMask>(GPUTextureUsage::kTextureBinding);
    color.storage_mode = GPUTextureStorageMode::kPrivate;
    intermediate = device->CreateTexture(color);
    if (!intermediate) return {};
  }
  return std::make_unique<GPUSurfaceImplWEB>(*desc, this, desc_web->texture,
                                             std::move(intermediate));
}

std::unique_ptr<GPUDevice> GPUContextImplWEB::CreateGPUDevice() {
  auto device = std::make_unique<GPUDeviceWEB>(device_, queue_);
#ifdef SKITY_DAWN
  if (!device->GetFrameQueue().IsHealthy()) {
    return {};
  }
#endif
  if (!device->GetMaxTextureSize() || !device->GetBufferAlignment()) {
    return {};
  }
  return device;
}

#ifdef SKITY_DAWN
std::shared_ptr<Texture> GPUContextImplWEB::CreateTexture(
    TextureFormat format, uint32_t width, uint32_t height,
    AlphaType alpha_type) {
  TextureDescriptor desc{};
  desc.format = format;
  desc.width = width;
  desc.height = height;
  desc.alpha_type = alpha_type;
  return CreateTextureWithDesc(&desc);
}

std::shared_ptr<Texture> GPUContextImplWEB::CreateTextureWithDesc(
    const TextureDescriptor* desc) {
  // The base context registers textures lazily, before allocating GPU storage.
  auto* device = static_cast<GPUDeviceWEB*>(GetGPUDevice());
  if (!desc || !desc->width || !desc->height ||
      desc->width > device->GetMaxTextureSize() ||
      desc->height > device->GetMaxTextureSize() ||
      (desc->format != TextureFormat::kRGBA &&
       desc->format != TextureFormat::kBGRA &&
       desc->format != TextureFormat::kR) ||
      !device->GetFrameQueue().IsHealthy()) {
    return {};
  }
  return GPUContextImpl::CreateTextureWithDesc(desc);
}
#endif

std::shared_ptr<GPUTexture> GPUContextImplWEB::OnWrapTexture(
    GPUBackendTextureInfo* info, ReleaseCallback callback,
    ReleaseUserData user_data) {
  if (info == nullptr || info->backend != GPUBackendType::kWebGPU) {
    return {};
  }

#ifdef SKITY_DAWN
  auto* device = static_cast<GPUDeviceWEB*>(GetGPUDevice());
  if (!device->GetFrameQueue().IsHealthy()) return {};
#endif
  auto web_info = static_cast<GPUBackendTextureInfoWEB*>(info);

  if ((web_info->format != TextureFormat::kR &&
       web_info->format != TextureFormat::kRGBA &&
       web_info->format != TextureFormat::kBGRA) ||
      !IsTexture2D(web_info->texture, WGPUTextureUsage_TextureBinding) ||
      web_info->width != wgpuTextureGetWidth(web_info->texture) ||
      web_info->height != wgpuTextureGetHeight(web_info->texture) ||
      ToWGPUTextureFormat(ToGPUTextureFormat(web_info->format)) !=
          wgpuTextureGetFormat(web_info->texture)) {
    return {};
  }

  GPUTextureDescriptor descriptor{};
  descriptor.mip_level_count = wgpuTextureGetMipLevelCount(web_info->texture);
  descriptor.width = web_info->width;
  descriptor.height = web_info->height;
  descriptor.format = ToGPUTextureFormat(web_info->format);
  descriptor.usage =
      static_cast<GPUTextureUsageMask>(GPUTextureUsage::kTextureBinding);
  descriptor.storage_mode = GPUTextureStorageMode::kPrivate;

  // add ref for the texture
  wgpuTextureAddRef(web_info->texture);

  auto texture = std::make_shared<GPUTextureWEB>(
      descriptor, static_cast<GPUDeviceWEB*>(this->GetGPUDevice()),
      web_info->texture);

  texture->SetRelease(callback, user_data);

  return texture;
}

std::unique_ptr<GPURenderTarget> GPUContextImplWEB::OnCreateRenderTarget(
    const GPURenderTargetDescriptor& desc, std::shared_ptr<Texture> texture) {
  auto gpu_texture = texture ? texture->GetGPUTexture() : nullptr;
  if (!gpu_texture) {
    return {};
  }

  GPUSurfaceDescriptorWEB surface_desc{};
  surface_desc.backend = GetBackendType();
  surface_desc.width = desc.width;
  surface_desc.height = desc.height;
  surface_desc.sample_count = desc.sample_count;
  surface_desc.render_options = desc.render_options;
  surface_desc.texture =
      static_cast<GPUTextureWEB*>(gpu_texture.get())->GetTexture();
  auto surface = CreateSurface(&surface_desc);
  if (!surface) {
    return {};
  }
  return std::make_unique<GPURenderTarget>(std::move(surface),
                                           std::move(texture));
}

std::shared_ptr<Data> GPUContextImplWEB::OnReadPixels(
    const std::shared_ptr<GPUTexture>& texture) const {
#ifdef SKITY_DAWN
  auto* web = static_cast<GPUTextureWEB*>(texture.get());
  const auto& desc = texture->GetDescriptor();
  return static_cast<GPUDeviceWEB*>(GetGPUDevice())
      ->ReadPixels(web->GetTexture(), {0, 0, desc.width, desc.height});
#else
  return {};
#endif
}

}  // namespace skity
