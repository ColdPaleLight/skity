// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "src/gpu/web/gpu_blit_pass_web.hpp"

#include <cstring>
#include <limits>
#include <memory>
#include <new>

#include "src/gpu/web/gpu_buffer_web.hpp"
#include "src/gpu/web/gpu_command_buffer_web.hpp"
#include "src/gpu/web/gpu_texture_web.hpp"

namespace skity {

GPUBlitPassWEB::GPUBlitPassWEB(WGPUDevice device,
                               std::shared_ptr<GPUCommandBufferWEB> command)
    : device_(device),
      queue_(wgpuDeviceGetQueue(device)),
      command_(std::move(command)) {}

GPUBlitPassWEB::~GPUBlitPassWEB() { wgpuQueueRelease(queue_); }

bool GPUBlitPassWEB::UploadTextureData(std::shared_ptr<GPUTexture> texture,
                                       uint32_t offset_x, uint32_t offset_y,
                                       uint32_t width, uint32_t height,
                                       void* data) {
  if (!command_->IsRecording()) return false;
  auto texture_web = static_cast<GPUTextureWEB*>(texture.get());
  if (!IsValidTextureUpload(texture.get(), offset_x, offset_y, width, height,
                            data) ||
      !texture_web->GetTexture() || !queue_ || !command_->GetEncoder() ||
      !(wgpuTextureGetUsage(texture_web->GetTexture()) &
        WGPUTextureUsage_CopyDst)) {
    command_->Abort();
    return false;
  }
  const size_t row_bytes = size_t(width) * GetTextureFormatBytesPerPixel(
                                               texture->GetDescriptor().format);
  // CopyBufferToTexture requires a 256-byte row pitch.
  if (row_bytes > std::numeric_limits<uint32_t>::max() - 255u) {
    command_->Abort();
    return false;
  }
  const uint32_t pitch = (static_cast<uint32_t>(row_bytes) + 255u) & ~255u;
  if (pitch > std::numeric_limits<size_t>::max() / height) {
    command_->Abort();
    return false;
  }
  const size_t size = size_t(pitch) * height;

  // Build the (possibly padded) staging data in linear memory and upload it
  // with a queue write.
  //
  // mappedAtCreation + wgpuBufferGetMappedRange must be avoided here: the
  // emdawnwebgpu port (as shipped with emsdk 4.0.18) zero-fills out of
  // bounds in emwgpuBufferGetMappedRange (HEAPU8.fill(0, data, byteLength)
  // treats the length as an absolute end address), which corrupts the wasm
  // heap whenever the mapping is larger than the allocated address.
  std::unique_ptr<uint8_t[]> staging;
  if (pitch != row_bytes) {
    staging.reset(new (std::nothrow) uint8_t[size]());
    if (!staging) {
      command_->Abort();
      return false;
    }
    for (uint32_t y = 0; y < height; ++y) {
      std::memcpy(staging.get() + size_t(y) * pitch,
                  static_cast<const uint8_t*>(data) + y * row_bytes, row_bytes);
    }
    data = staging.get();
  }

  // create a stage buffer
  WGPUBufferDescriptor desc = {};
  desc.size = size;
  // CopyDst: written via wgpuQueueWriteBuffer below; CopySrc: read back out
  // by the CopyBufferToTexture. Missing CopyDst makes the queue write a
  // validation no-op, silently leaving the stage buffer zeroed.
  desc.usage = WGPUBufferUsage_CopySrc | WGPUBufferUsage_CopyDst;

  WGPUBuffer stage_buffer = wgpuDeviceCreateBuffer(device_, &desc);

  if (!stage_buffer) {
    command_->Abort();
    return false;
  }

  wgpuQueueWriteBuffer(queue_, stage_buffer, 0, data, size);

  WGPUTexelCopyBufferInfo src_info{};
  src_info.buffer = stage_buffer;
  src_info.layout.offset = 0;
  src_info.layout.bytesPerRow = pitch;
  src_info.layout.rowsPerImage = height;

  WGPUTexelCopyTextureInfo dst_info{};
  dst_info.texture = texture_web->GetTexture();
  dst_info.mipLevel = 0;
  dst_info.origin.x = offset_x;
  dst_info.origin.y = offset_y;
  dst_info.origin.z = 0;
  dst_info.aspect = WGPUTextureAspect_All;

  WGPUExtent3D copy_size = {width, height, 1};

  wgpuCommandEncoderCopyBufferToTexture(command_->GetEncoder(), &src_info,
                                        &dst_info, &copy_size);

  // The encoder retains storage until the copy has finished.
  wgpuBufferRelease(stage_buffer);
  return true;
}

void GPUBlitPassWEB::UploadBufferData(GPUBuffer* buffer, void* data,
                                      size_t size) {
  if (!command_->IsRecording() || !size) return;
  auto buffer_web = static_cast<GPUBufferWEB*>(buffer);

  if (!buffer_web || !data || size % 4 != 0) {
    command_->Abort();
    return;
  }

  buffer_web->ResizeIfNeeded(device_, size);
  if (!buffer_web->GetBuffer()) {
    command_->Abort();
    return;
  }

  // Upload with a queue write; it happens before any later submit, so the
  // encoded commands observe the new contents.
  wgpuQueueWriteBuffer(queue_, buffer_web->GetBuffer(), 0, data, size);
}

void GPUBlitPassWEB::GenerateMipmaps(
    const std::shared_ptr<GPUTexture>& texture) {
  if (!command_->IsRecording()) return;
  if (!texture || !static_cast<GPUTextureWEB*>(texture.get())
                       ->GenerateMipmaps(command_->GetEncoder())) {
    command_->Abort();
  }
}

void GPUBlitPassWEB::CopyTextureToTexture(std::shared_ptr<GPUTexture> src,
                                          std::shared_ptr<GPUTexture> dst,
                                          const TextureCopyRegion& region) {
  if (!command_->IsRecording()) return;
  const auto fits = [&region](const GPUTextureDescriptor& desc, uint32_t x,
                              uint32_t y) {
    return desc.sample_count == 1 && region.width <= desc.width &&
           region.height <= desc.height && x <= desc.width - region.width &&
           y <= desc.height - region.height;
  };
  if (!src || !dst || !region.width || !region.height ||
      !fits(src->GetDescriptor(), region.src_x, region.src_y) ||
      !fits(dst->GetDescriptor(), region.dst_x, region.dst_y)) {
    command_->Abort();
    return;
  }
  WGPUTexelCopyTextureInfo from{};
  from.texture = static_cast<GPUTextureWEB*>(src.get())->GetTexture();
  from.origin = {region.src_x, region.src_y, 0};
  from.aspect = WGPUTextureAspect_All;
  WGPUTexelCopyTextureInfo to{};
  to.texture = static_cast<GPUTextureWEB*>(dst.get())->GetTexture();
  to.origin = {region.dst_x, region.dst_y, 0};
  to.aspect = WGPUTextureAspect_All;
  WGPUExtent3D extent{region.width, region.height, 1};
  if (from.texture == to.texture ||
      wgpuTextureGetFormat(from.texture) != wgpuTextureGetFormat(to.texture) ||
      !(wgpuTextureGetUsage(from.texture) & WGPUTextureUsage_CopySrc) ||
      !(wgpuTextureGetUsage(to.texture) & WGPUTextureUsage_CopyDst)) {
    command_->Abort();
    return;
  }
  wgpuCommandEncoderCopyTextureToTexture(command_->GetEncoder(), &from, &to,
                                         &extent);
}

void GPUBlitPassWEB::End() {}

}  // namespace skity
