// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "src/gpu/web/gpu_texture_web.hpp"

#include <algorithm>

#include "src/gpu/web/format_web.hpp"
#include "src/gpu/web/gpu_device_web.hpp"

namespace skity {

namespace {

WGPUTextureUsage ConvertToWGPUTextureUsage(GPUTextureUsageMask usage) {
  WGPUTextureUsage wgpu_usage = WGPUTextureUsage_None;
  if (usage & static_cast<uint32_t>(GPUTextureUsage::kCopySrc)) {
    wgpu_usage |= WGPUTextureUsage_CopySrc;
  }

  if (usage & static_cast<uint32_t>(GPUTextureUsage::kCopyDst)) {
    wgpu_usage |= WGPUTextureUsage_CopyDst;
  }

  if (usage & static_cast<uint32_t>(GPUTextureUsage::kTextureBinding)) {
    wgpu_usage |= WGPUTextureUsage_TextureBinding;
    wgpu_usage |= WGPUTextureUsage_CopySrc;
  }

  if (usage & static_cast<uint32_t>(GPUTextureUsage::kStorageBinding)) {
    wgpu_usage |= WGPUTextureUsage_StorageBinding;
  }

  if (usage & static_cast<uint32_t>(GPUTextureUsage::kRenderAttachment)) {
    wgpu_usage |= WGPUTextureUsage_RenderAttachment;
  }

  return wgpu_usage;
}

WGPUTextureDescriptor ConvertToWGPUTextureDescriptor(
    const GPUTextureDescriptor& desc) {
  WGPUTextureDescriptor wgpu_desc = {};

  wgpu_desc.usage = ConvertToWGPUTextureUsage(desc.usage);

  wgpu_desc.dimension = WGPUTextureDimension_2D;
  wgpu_desc.size.width = desc.width;
  wgpu_desc.size.height = desc.height;
  wgpu_desc.size.depthOrArrayLayers = 1;

  wgpu_desc.format = ToWGPUTextureFormat(desc.format);
  wgpu_desc.mipLevelCount = desc.mip_level_count;
  if (desc.mip_level_count > 1) {
    wgpu_desc.usage |=
        WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding;
  }
  wgpu_desc.sampleCount = desc.sample_count;

  return wgpu_desc;
}

}  // namespace

GPUTextureWEB::GPUTextureWEB(const GPUTextureDescriptor& descriptor,
                             GPUDeviceWEB* device, WGPUTexture texture)
    : GPUTexture(descriptor), device_(device), texture_(texture) {}

GPUTextureWEB::~GPUTextureWEB() {
  if (texture_view_) {
    wgpuTextureViewRelease(texture_view_);
  }
  wgpuTextureRelease(texture_);
}

size_t GPUTextureWEB::GetBytes() const {
  const auto& desc = GetDescriptor();

  // WebGPU allocates physical attachments even for memoryless requests.
  size_t pixels = 0;
  for (uint32_t level = 0; level < desc.mip_level_count; ++level) {
    pixels += static_cast<size_t>(std::max(1u, desc.width >> level)) *
              std::max(1u, desc.height >> level);
  }
  return pixels * GetTextureFormatBytesPerPixel(desc.format) *
         desc.sample_count;
}

WGPUTextureView GPUTextureWEB::GetTextureView() {
  if (texture_view_ == nullptr) {
    WGPUTextureViewDescriptor desc = {};
    desc.format = wgpuTextureGetFormat(texture_);
    desc.dimension = WGPUTextureViewDimension_2D;
    desc.baseMipLevel = 0;
    desc.mipLevelCount = GetDescriptor().mip_level_count;
    desc.baseArrayLayer = 0;
    desc.arrayLayerCount = 1;
    desc.aspect = WGPUTextureAspect_All;
    desc.usage = wgpuTextureGetUsage(texture_);

    texture_view_ = wgpuTextureCreateView(texture_, &desc);
  }

  return texture_view_;
}

void GPUTextureWEB::UploadData(uint32_t offset_x, uint32_t offset_y,
                               uint32_t width, uint32_t height, void* data) {
  if (device_ == nullptr || data == nullptr || width == 0 || height == 0) {
    return;
  }

  // Standalone uploads precede the next submit and need no staging copy.
  const auto& desc = GetDescriptor();
  if (width > desc.width || height > desc.height ||
      offset_x > desc.width - width || offset_y > desc.height - height ||
      !(wgpuTextureGetUsage(texture_) & WGPUTextureUsage_CopyDst)) {
    return;
  }
  WGPUTexelCopyTextureInfo dst{};
  dst.texture = texture_;
  dst.origin = {offset_x, offset_y, 0};
  dst.aspect = WGPUTextureAspect_All;
  WGPUTexelCopyBufferLayout layout{};
  layout.bytesPerRow = width * GetTextureFormatBytesPerPixel(desc.format);
  layout.rowsPerImage = height;
  WGPUExtent3D extent{width, height, 1};
  wgpuQueueWriteTexture(device_->GetQueue(), &dst, data,
                        static_cast<size_t>(layout.bytesPerRow) * height,
                        &layout, &extent);
}

bool GPUTextureWEB::GenerateMipmaps(WGPUCommandEncoder encoder) {
  if (!device_) {
    return false;
  }
  for (uint32_t level = 1; level < GetDescriptor().mip_level_count; ++level) {
    if (!device_->BlitTexture(encoder, texture_, level - 1, texture_, level)) {
      LOGE("WebGPU failed to generate mip level {}", level);
      return false;
    }
  }
  return true;
}

std::shared_ptr<GPUTexture> GPUTextureWEB::Create(
    GPUDeviceWEB* device, const GPUTextureDescriptor& desc) {
  if (!desc.width || !desc.height || desc.width > device->GetMaxTextureSize() ||
      desc.height > device->GetMaxTextureSize() ||
      (desc.sample_count != 1 && desc.sample_count != 4) ||
      !desc.mip_level_count || desc.mip_level_count > 32 ||
      !(std::max(desc.width, desc.height) >> (desc.mip_level_count - 1)) ||
      desc.format == GPUTextureFormat::kInvalid ||
      desc.format == GPUTextureFormat::kRGB565Unorm) {
    return {};
  }
  auto wgpu_desc = ConvertToWGPUTextureDescriptor(desc);
  if (desc.mip_level_count > 1 &&
      (desc.sample_count != 1 ||
       (wgpu_desc.format != WGPUTextureFormat_RGBA8Unorm &&
        wgpu_desc.format != WGPUTextureFormat_BGRA8Unorm &&
        wgpu_desc.format != WGPUTextureFormat_R8Unorm))) {
    return {};
  }
  WGPUTexture texture =
      wgpuDeviceCreateTexture(device->GetDevice(), &wgpu_desc);

  if (!texture) {
    return nullptr;
  }

  return std::make_shared<GPUTextureWEB>(desc, device, texture);
}

}  // namespace skity
