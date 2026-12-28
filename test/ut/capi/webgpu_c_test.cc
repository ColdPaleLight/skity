// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include <gtest/gtest.h>
#include <skity/c/skity_bitmap.h>
#include <skity/c/skity_canvas.h>
#include <skity/c/skity_webgpu.h>

#include <cstdlib>

#include "example/common/dawn/dawn_device.hpp"

TEST(DawnCAPI, RenderAndRelease) {
  skity::example::DawnDevice dawn;
  bool ready = dawn.Initialize(nullptr, [](WGPUDevice const*, WGPUErrorType,
                                           WGPUStringView msg, void*, void*) {
    ADD_FAILURE() << std::string(msg.data, msg.length);
  });
  if (!dawn.GetAdapter()) {
    ASSERT_EQ(std::getenv("SKITY_REQUIRE_DAWN_DEVICE"), nullptr);
    GTEST_SKIP() << "No native Dawn adapter";
  }
  ASSERT_TRUE(ready);
  skity_context ctx = nullptr;
  EXPECT_EQ(skity_context_create_webgpu(nullptr, nullptr, &ctx),
            SKITY_ERROR_INVALID_ARGUMENT);
  auto queue = wgpuDeviceGetQueue(dawn.GetDevice());
  auto result = skity_context_create_webgpu(dawn.GetDevice(), queue, &ctx);
  wgpuQueueRelease(queue);
  ASSERT_EQ(result, SKITY_SUCCESS);
  EXPECT_EQ(skity_context_get_backend_type(ctx), SKITY_GPU_BACKEND_TYPE_WEBGPU);

  WGPUTextureDescriptor desc = WGPU_TEXTURE_DESCRIPTOR_INIT;
  desc.format = WGPUTextureFormat_RGBA8Unorm;
  desc.size = {23, 9, 1};
  desc.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc |
               WGPUTextureUsage_TextureBinding;
  auto texture = wgpuDeviceCreateTexture(dawn.GetDevice(), &desc);
  skity_surface_create_info_webgpu web{
      SKITY_STRUCTURE_TYPE_SURFACE_CREATE_INFO_WEBGPU, nullptr, texture};
  skity_surface_create_info info{
      SKITY_STRUCTURE_TYPE_SURFACE_CREATE_INFO, &web, 23, 9, 4, 1.f};
  skity_surface surface = nullptr;
  ASSERT_EQ(skity_surface_create(ctx, &info, &surface), SKITY_SUCCESS);

  skity_backend_texture_info_webgpu ext{
      SKITY_STRUCTURE_TYPE_BACKEND_TEXTURE_INFO_WEBGPU, nullptr, texture};
  skity_backend_texture_info wrap{SKITY_STRUCTURE_TYPE_BACKEND_TEXTURE_INFO,
                                  &ext,
                                  SKITY_GPU_BACKEND_TYPE_WEBGPU,
                                  23,
                                  9,
                                  SKITY_TEXTURE_FORMAT_RGBA,
                                  SKITY_ALPHA_TYPE_PREMUL};
  int released = 0;
  auto image = skity_texture_create_from_backend(
      ctx, &wrap, [](void* count) { ++*static_cast<int*>(count); }, &released);
  ASSERT_NE(image, nullptr);
  auto canvas = skity_surface_lock_canvas(surface, 1);
  ASSERT_NE(canvas, nullptr);
  skity_canvas_draw_color(canvas, 0xff123456, SKITY_BLEND_MODE_SRC);
  skity_canvas_flush(canvas);
  skity_canvas_destroy(canvas);
  skity_surface_flush(surface);
  auto pixels = skity_surface_read_pixels(surface, nullptr);
  ASSERT_NE(pixels, nullptr);
  const auto* rgba =
      static_cast<const uint8_t*>(skity_pixmap_get_pixels(pixels));
  ASSERT_NE(rgba, nullptr);
  EXPECT_EQ(rgba[0], 0x12);
  EXPECT_EQ(rgba[1], 0x34);
  EXPECT_EQ(rgba[2], 0x56);
  EXPECT_EQ(rgba[3], 0xff);
  skity_pixmap_destroy(pixels);
  // The C ABI takes logical surface dimensions. A null read rectangle still
  // selects the full physical texture on a fractional-density display.
  info.width = 10;
  info.height = 4;
  info.content_scale = 2.5f;
  skity_surface scaled = nullptr;
  ASSERT_EQ(skity_surface_create(ctx, &info, &scaled), SKITY_SUCCESS);
  auto full = skity_surface_read_pixels(scaled, nullptr);
  ASSERT_NE(full, nullptr);
  EXPECT_EQ(skity_pixmap_get_width(full), 23u);
  EXPECT_EQ(skity_pixmap_get_height(full), 9u);
  skity_pixmap_destroy(full);
  skity_surface_destroy(scaled);
  WGPUFutureWaitInfo wait = WGPU_FUTURE_WAIT_INFO_INIT;
  wait.future = skity_webgpu_read_pixels_async(
      dawn.GetDevice(), texture, nullptr,
      [](skity_pixmap result, void*) {
        ASSERT_NE(result, nullptr);
        EXPECT_EQ(skity_pixmap_get_width(result), 23u);
        EXPECT_EQ(skity_pixmap_get_height(result), 9u);
        EXPECT_EQ(
            static_cast<const uint8_t*>(skity_pixmap_get_pixels(result))[1],
            0x34);
        skity_pixmap_destroy(result);
      },
      nullptr);
  EXPECT_NE(wait.future.id, 0u);
  wgpuTextureRelease(texture);
  EXPECT_EQ(released, 0);
  skity_texture_destroy(image);
  skity_surface_destroy(surface);
  skity_context_destroy(ctx);
  EXPECT_EQ(released, 1);
  EXPECT_EQ(wgpuInstanceWaitAny(dawn.GetInstance(), 1, &wait, 5000000000ull),
            WGPUWaitStatus_Success);
  EXPECT_TRUE(wait.completed);
}
