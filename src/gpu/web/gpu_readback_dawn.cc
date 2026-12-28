// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include <cstdlib>
#include <cstring>
#include <skity/gpu/gpu_context_web.hpp>
#include <skity/io/data.hpp>
#include <skity/io/pixmap.hpp>

#include "src/gpu/web/gpu_device_web.hpp"

namespace skity {
namespace {

// The application owns the instance and may not have enabled TimedWaitAny.
// Wait only for this mapping, without dispatching unrelated application events.
bool MapForRead(WGPUDevice device, WGPUBuffer buffer, size_t size) {
  WGPUAdapter adapter = wgpuDeviceGetAdapter(device);
  WGPUInstance instance = wgpuAdapterGetInstance(adapter);
  wgpuAdapterRelease(adapter);

  WGPUBufferMapCallbackInfo callback = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
  callback.mode = WGPUCallbackMode_WaitAnyOnly;
  callback.callback = [](WGPUMapAsyncStatus, WGPUStringView, void*, void*) {};
  WGPUFutureWaitInfo info = WGPU_FUTURE_WAIT_INFO_INIT;
  info.future = wgpuBufferMapAsync(buffer, WGPUMapMode_Read, 0, size, callback);
  bool success = WaitForDawnFuture(instance, info.future);
  if (!success) {
    wgpuBufferUnmap(buffer);
  }
  wgpuInstanceRelease(instance);
  return success && wgpuBufferGetMapState(buffer) == WGPUBufferMapState_Mapped;
}

struct Readback {
  std::unique_ptr<WGPUBufferImpl, decltype(&wgpuBufferRelease)> buffer{
      nullptr, wgpuBufferRelease};
  uint32_t row_bytes = 0;
  uint32_t pitch = 0;
  uint32_t height = 0;
  size_t size = 0;

  std::shared_ptr<Data> CopyPixels() {
    auto* mapped = static_cast<const uint8_t*>(
        wgpuBufferGetConstMappedRange(buffer.get(), 0, size));
    const size_t bytes = static_cast<size_t>(row_bytes) * height;
    auto* pixels = mapped ? static_cast<uint8_t*>(std::malloc(bytes)) : nullptr;
    if (pixels) {
      for (size_t y = 0; y < height; ++y) {
        std::memcpy(pixels + y * row_bytes, mapped + y * pitch, row_bytes);
      }
    }
    wgpuBufferUnmap(buffer.get());
    return pixels ? Data::MakeFromMalloc(pixels, bytes) : nullptr;
  }
};

std::unique_ptr<Readback> CopyToBuffer(WGPUDevice device, WGPUQueue queue,
                                       WGPUTexture texture,
                                       const GPURegion& region,
                                       uint64_t max_buffer_size) {
  if (!texture || !region.width || !region.height ||
      wgpuTextureGetDimension(texture) != WGPUTextureDimension_2D ||
      wgpuTextureGetDepthOrArrayLayers(texture) != 1 ||
      wgpuTextureGetSampleCount(texture) != 1 ||
      region.width > wgpuTextureGetWidth(texture) ||
      region.x > wgpuTextureGetWidth(texture) - region.width ||
      region.height > wgpuTextureGetHeight(texture) ||
      region.y > wgpuTextureGetHeight(texture) - region.height ||
      !(wgpuTextureGetUsage(texture) & WGPUTextureUsage_CopySrc)) {
    return {};
  }

  uint32_t bpp = 0;
  switch (wgpuTextureGetFormat(texture)) {
    case WGPUTextureFormat_R8Unorm:
      bpp = 1;
      break;
    case WGPUTextureFormat_RGBA8Unorm:
    case WGPUTextureFormat_BGRA8Unorm:
      bpp = 4;
      break;
    default:
      return {};
  }
  const uint32_t row_bytes = region.width * bpp;
  const uint32_t pitch = (row_bytes + 255u) & ~255u;
  const uint64_t size = static_cast<uint64_t>(pitch) * region.height;
  if (!size || size > max_buffer_size || size > SIZE_MAX) {
    return {};
  }

  WGPUBufferDescriptor desc = WGPU_BUFFER_DESCRIPTOR_INIT;
  desc.usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst;
  desc.size = size;
  std::unique_ptr<WGPUBufferImpl, decltype(&wgpuBufferRelease)> buffer(
      wgpuDeviceCreateBuffer(device, &desc), wgpuBufferRelease);
  if (!buffer) {
    return {};
  }
  auto encoder = wgpuDeviceCreateCommandEncoder(device, nullptr);
  if (!encoder) {
    return {};
  }
  WGPUTexelCopyTextureInfo src = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
  src.texture = texture;
  src.origin = {region.x, region.y, 0};
  WGPUTexelCopyBufferInfo dst = WGPU_TEXEL_COPY_BUFFER_INFO_INIT;
  dst.buffer = buffer.get();
  dst.layout.bytesPerRow = pitch;
  WGPUExtent3D extent{region.width, region.height, 1};
  wgpuCommandEncoderCopyTextureToBuffer(encoder, &src, &dst, &extent);
  auto command = wgpuCommandEncoderFinish(encoder, nullptr);
  wgpuCommandEncoderRelease(encoder);
  if (!command) {
    return {};
  }
  wgpuQueueSubmit(queue, 1, &command);
  wgpuCommandBufferRelease(command);

  auto readback = std::make_unique<Readback>();
  readback->buffer = std::move(buffer);
  readback->row_bytes = row_bytes;
  readback->pitch = pitch;
  readback->height = region.height;
  readback->size = static_cast<size_t>(size);
  return readback;
}

struct AsyncReadback {
  std::unique_ptr<Readback> readback;
  uint32_t width;
  ColorType format;
  std::function<void(std::shared_ptr<Pixmap>)> callback;
};

void OnMapped(WGPUMapAsyncStatus status, WGPUStringView, void* data, void*) {
  std::unique_ptr<AsyncReadback> request(static_cast<AsyncReadback*>(data));
  std::shared_ptr<Pixmap> result;
  if (status == WGPUMapAsyncStatus_Success) {
    auto bytes = request->readback->CopyPixels();
    if (bytes) {
      result = std::make_shared<Pixmap>(
          std::move(bytes), request->readback->row_bytes, request->width,
          request->readback->height, AlphaType::kPremul_AlphaType,
          request->format);
    }
  }
  request->callback(std::move(result));
}

}  // namespace

std::shared_ptr<Data> GPUDeviceWEB::ReadPixels(WGPUTexture texture,
                                               const GPURegion& region) const {
  if (!frame_queue_.IsHealthy()) return {};
  auto copy =
      CopyToBuffer(device_, queue_, texture, region, limits_.maxBufferSize);
  if (!copy || !MapForRead(device_, copy->buffer.get(), copy->size)) {
    return {};
  }
  return copy->CopyPixels();
}

WGPUFuture WebReadPixelsAsync(
    WGPUDevice device, WGPUTexture texture, const Rect& rect,
    std::function<void(std::shared_ptr<Pixmap>)> callback) {
  if (!device || !texture || !callback || rect.IsEmpty() || !rect.IsFinite() ||
      rect.Left() < 0 || rect.Top() < 0 ||
      rect.Right() > wgpuTextureGetWidth(texture) ||
      rect.Bottom() > wgpuTextureGetHeight(texture)) {
    return {};
  }
  // Avoid submitting to an already-lost device supplied by the host.
  if (!IsDawnDeviceAlive(device)) return {};
  WGPULimits limits{};
  if (wgpuDeviceGetLimits(device, &limits) != WGPUStatus_Success) {
    return {};
  }
  Rect bounds = rect;
  bounds.RoundOut();
  GPURegion region{static_cast<uint32_t>(bounds.Left()),
                   static_cast<uint32_t>(bounds.Top()),
                   static_cast<uint32_t>(bounds.Width()),
                   static_cast<uint32_t>(bounds.Height())};
  auto queue = wgpuDeviceGetQueue(device);
  if (!queue) return {};
  auto copy =
      CopyToBuffer(device, queue, texture, region, limits.maxBufferSize);
  wgpuQueueRelease(queue);
  if (!copy) return {};
  auto format = wgpuTextureGetFormat(texture);
  auto type = format == WGPUTextureFormat_R8Unorm      ? ColorType::kA8
              : format == WGPUTextureFormat_BGRA8Unorm ? ColorType::kBGRA
                                                       : ColorType::kRGBA;
  WGPUBufferMapCallbackInfo info = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
  info.mode = WGPUCallbackMode_AllowProcessEvents;
  info.callback = OnMapped;
  auto buffer = copy->buffer.get();
  auto size = copy->size;
  info.userdata1 = new AsyncReadback{std::move(copy), region.width, type,
                                     std::move(callback)};
  return wgpuBufferMapAsync(buffer, WGPUMapMode_Read, 0, size, info);
}

}  // namespace skity
