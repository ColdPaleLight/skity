// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include <gtest/gtest.h>

#include <skity/gpu/gpu_context.hpp>

#ifdef SKITY_DAWN
#ifdef __APPLE__
#include <mach/mach.h>
#endif
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <skity/graphic/paint.hpp>
#include <skity/render/precompile_context.hpp>
#include <string>
#include <thread>
#include <vector>

#include "example/common/auto_release_pool.hpp"
#include "example/common/dawn/dawn_device.hpp"
#include "src/gpu/gpu_context_impl.hpp"
#include "src/gpu/gpu_device.hpp"
#include "src/gpu/web/gpu_texture_web.hpp"
#endif

namespace skity {
namespace {

TEST(WebGPU, BackendSupport) {
#if defined(SKITY_DAWN) || defined(__EMSCRIPTEN__)
  EXPECT_TRUE(IsGPUBackendSupported(GPUBackendType::kWebGPU));
#else
  EXPECT_FALSE(IsGPUBackendSupported(GPUBackendType::kWebGPU));
#endif
}

#ifdef SKITY_DAWN
TEST(WebGPU, InvalidContext) {
  EXPECT_EQ(WebContextCreate(nullptr, nullptr), nullptr);
}

class DawnTest : public ::testing::Test {
 protected:
  void SetUp() override {
    ASSERT_NE(dawn.GetInstance(), nullptr);
    context =
        dawn.CreateContext(nullptr, [](WGPUDevice const*, WGPUErrorType,
                                       WGPUStringView message, void*, void*) {
          ADD_FAILURE() << std::string(message.data, message.length);
        });
    if (!dawn.GetAdapter()) {
      ASSERT_EQ(std::getenv("SKITY_REQUIRE_DAWN_DEVICE"), nullptr)
          << "Dawn hardware was requested but no adapter is available";
      GTEST_SKIP() << "No native Dawn adapter available";
    }
    ASSERT_NE(context, nullptr);
    context->SetErrorCallback(
        [](GPUError, const char* error, void*) { ADD_FAILURE() << error; },
        nullptr);
    EXPECT_EQ(context->GetBackendType(), GPUBackendType::kWebGPU);
  }

  example::DawnDevice dawn;
  std::unique_ptr<GPUContext> context;
};

TEST_F(DawnTest, OffscreenSnapshot) {
  WGPUAdapterInfo adapter = WGPU_ADAPTER_INFO_INIT;
  ASSERT_EQ(wgpuAdapterGetInfo(dawn.GetAdapter(), &adapter),
            WGPUStatus_Success);
  auto string_of = [](WGPUStringView value) -> std::string {
    if (!value.data) return {};
    return value.length == WGPU_STRLEN ? std::string(value.data)
                                       : std::string(value.data, value.length);
  };
  RecordProperty("adapter", string_of(adapter.device));
  RecordProperty("driver", string_of(adapter.description));
  RecordProperty("vendor", string_of(adapter.vendor));
  RecordProperty("native_backend", static_cast<int>(adapter.backendType));
  wgpuAdapterInfoFreeMembers(adapter);

  for (uint32_t samples : {1u, 4u}) {
    GPURenderTargetDescriptor desc{};
    desc.width = 17;
    desc.height = 9;
    desc.sample_count = samples;
    auto target = context->CreateRenderTarget(desc);
    ASSERT_NE(target, nullptr);
    auto* canvas = target->GetCanvas();
    canvas->Clear(Color_BLUE);
    Paint paint;
    paint.SetColor(Color_RED);
    canvas->DrawRect(Rect::MakeWH(7, 4), paint);

    auto image = context->MakeSnapshot(std::move(target));
    ASSERT_NE(image, nullptr);
    auto pixels = image->ReadPixels(context.get());
    ASSERT_NE(pixels, nullptr);
    EXPECT_EQ(pixels->RowBytes(), 17u * 4);
    EXPECT_EQ(pixels->Addr8(2, 1)[0], 255);
    EXPECT_EQ(pixels->Addr8(2, 1)[2], 0);
    EXPECT_EQ(pixels->Addr8(16, 8)[2], 255);
    EXPECT_EQ(pixels->Addr8(2, 8)[2], 255);
  }
}

TEST_F(DawnTest, PrecompileAndDrawFractionalSurface) {
  auto precompile =
      context->CreatePrecompileContext(PrecompileColorType::kRGBA, true);
  ASSERT_TRUE(precompile);
  precompile->PrecompileDefaultShaders();
  precompile.reset();
  WGPUTextureDescriptor texture_desc = WGPU_TEXTURE_DESCRIPTOR_INIT;
  texture_desc.size = {23, 9, 1};
  texture_desc.format = WGPUTextureFormat_RGBA8Unorm;
  texture_desc.usage =
      WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc;
  auto texture = wgpuDeviceCreateTexture(dawn.GetDevice(), &texture_desc);
  GPUSurfaceDescriptorWEB desc{};
  desc.backend = GPUBackendType::kWebGPU;
  desc.width = 11;
  desc.height = 4;
  desc.content_scale = 2.5f;
  desc.sample_count = 4;
  desc.texture = texture;
  EXPECT_FALSE(context->CreateSurface(&desc));
  desc.width = 10;
  auto surface = context->CreateSurface(&desc);
  wgpuTextureRelease(texture);
  ASSERT_TRUE(surface);
  auto* canvas = surface->LockCanvas();
  canvas->Clear(Color_RED);
  Paint paint;
  paint.SetColor(Color_BLUE);
  canvas->DrawRect(Rect::MakeXYWH(8, 2, 2, 2), paint);
  canvas->Flush();
  surface->Flush();
  auto pixels = surface->ReadPixels(Rect::MakeWH(23, 9));
  ASSERT_TRUE(pixels);
  EXPECT_EQ(pixels->Addr8(0, 0)[0], 255);
  EXPECT_EQ(pixels->Addr8(22, 8)[2], 255);
}

TEST_F(DawnTest, ExternalTarget) {
  WGPUTextureDescriptor texture_desc = WGPU_TEXTURE_DESCRIPTOR_INIT;
  texture_desc.size = {13, 9, 1};
  texture_desc.format = WGPUTextureFormat_BGRA8Unorm;
  texture_desc.usage =
      WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc;
  auto texture = wgpuDeviceCreateTexture(dawn.GetDevice(), &texture_desc);
  ASSERT_NE(texture, nullptr);
  GPUSurfaceDescriptorWEB desc{};
  desc.width = 13;
  desc.height = 9;
  desc.texture = texture;
  EXPECT_EQ(context->CreateSurface(&desc), nullptr);
  desc.backend = GPUBackendType::kWebGPU;
  desc.sample_count = 2;
  EXPECT_EQ(context->CreateSurface(&desc), nullptr);
  desc.sample_count = 1;
  auto surface = context->CreateSurface(&desc);
  wgpuTextureRelease(texture);
  ASSERT_NE(surface, nullptr);
  auto* canvas = surface->LockCanvas();
  canvas->Clear(Color_RED);
  canvas->Flush();
  surface->Flush();
  canvas = surface->LockCanvas(false);
  Paint paint;
  paint.SetColor(Color_BLUE);
  canvas->DrawRect(Rect::MakeXYWH(2, 3, 3, 3), paint);
  canvas->Flush();
  surface->Flush();
  EXPECT_EQ(surface->ReadPixels(Rect::MakeWH(14, 9)), nullptr);
  auto pixels = surface->ReadPixels(Rect::MakeXYWH(3, 4, 7, 5));
  ASSERT_NE(pixels, nullptr);
  EXPECT_EQ(pixels->GetColorType(), ColorType::kBGRA);
  EXPECT_EQ(pixels->RowBytes(), 7u * 4);
  EXPECT_EQ(pixels->Addr8(0, 0)[0], 255);
  EXPECT_EQ(pixels->Addr8(0, 0)[2], 0);
  EXPECT_EQ(pixels->Addr8(6, 4)[0], 0);
  EXPECT_EQ(pixels->Addr8(6, 4)[2], 255);
}

TEST_F(DawnTest, AsyncReadSurvivesContext) {
  WGPUTextureDescriptor td = WGPU_TEXTURE_DESCRIPTOR_INIT;
  td.size = {13, 9, 1};
  td.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc;
  td.format = WGPUTextureFormat_BGRA8Unorm;
  auto texture = wgpuDeviceCreateTexture(dawn.GetDevice(), &td);
  GPUSurfaceDescriptorWEB desc{};
  desc.backend = GPUBackendType::kWebGPU;
  desc.width = 13;
  desc.height = 9;
  desc.texture = texture;
  auto surface = context->CreateSurface(&desc);
  ASSERT_TRUE(surface);
  auto* canvas = surface->LockCanvas();
  canvas->Clear(Color_BLUE);
  canvas->Flush();
  surface->Flush();
  auto calls = std::make_shared<int>(0);
  auto done = [calls](std::shared_ptr<Pixmap> pixels) {
    ++*calls;
    ASSERT_TRUE(pixels);
    EXPECT_EQ(pixels->RowBytes(), 20u);
    EXPECT_EQ(pixels->Height(), 3u);
    EXPECT_EQ(pixels->GetColorType(), ColorType::kBGRA);
    EXPECT_EQ(pixels->Addr8(4, 2)[0], 255);
    EXPECT_EQ(pixels->Addr8(4, 2)[2], 0);
  };
  auto device = dawn.GetDevice();
  EXPECT_EQ(WebReadPixelsAsync(device, texture, Rect::MakeWH(14, 1), done).id,
            0u);
  WGPUFutureWaitInfo wait = WGPU_FUTURE_WAIT_INFO_INIT;
  wait.future =
      WebReadPixelsAsync(device, texture, Rect::MakeXYWH(3, 1, 5, 3), done);
  EXPECT_NE(wait.future.id, 0u);
  surface.reset();
  context.reset();
  wgpuTextureRelease(texture);
  EXPECT_EQ(wgpuInstanceWaitAny(dawn.GetInstance(), 1, &wait, 5000000000ull),
            WGPUWaitStatus_Success);
  EXPECT_EQ(*calls, 1);
}

TEST_F(DawnTest, AsyncReadDuringDeviceLoss) {
  WGPUTextureDescriptor desc = WGPU_TEXTURE_DESCRIPTOR_INIT;
  desc.format = WGPUTextureFormat_RGBA8Unorm;
  desc.usage = WGPUTextureUsage_CopySrc;
  desc.size = {11, 9, 1};
  auto device = dawn.GetDevice();
  auto texture = wgpuDeviceCreateTexture(device, &desc);
  ASSERT_TRUE(texture);
  const Rect rect = Rect::MakeWH(11, 9);
  auto calls = std::make_shared<int>(0);
  auto callback = [calls](std::shared_ptr<Pixmap> pixels) {
    ++*calls;
    // The copy may have completed before the loss was dispatched.
    if (pixels) {
      EXPECT_EQ(pixels->Width(), 11u);
      EXPECT_EQ(pixels->Height(), 9u);
    }
  };
  WGPUFutureWaitInfo wait = WGPU_FUTURE_WAIT_INFO_INIT;
  wait.future = WebReadPixelsAsync(device, texture, rect, callback);
  EXPECT_NE(wait.future.id, 0u);
  wgpuDeviceDestroy(device);
  EXPECT_EQ(WebReadPixelsAsync(device, texture, rect, callback).id, 0u);
  wgpuTextureRelease(texture);
  context.reset();
  EXPECT_EQ(wgpuInstanceWaitAny(dawn.GetInstance(), 1, &wait, 5000000000ull),
            WGPUWaitStatus_Success);
  wgpuInstanceProcessEvents(dawn.GetInstance());
  EXPECT_EQ(*calls, 1);
}

TEST_F(DawnTest, WrappedTexture) {
  WGPUTextureDescriptor desc = WGPU_TEXTURE_DESCRIPTOR_INIT;
  desc.size = {7, 3, 1};
  desc.format = WGPUTextureFormat_RGBA8Unorm;
  desc.usage = WGPUTextureUsage_TextureBinding;
  auto texture = wgpuDeviceCreateTexture(dawn.GetDevice(), &desc);
  ASSERT_NE(texture, nullptr);
  GPUSurfaceDescriptorWEB surface{};
  surface.backend = GPUBackendType::kWebGPU;
  surface.width = 7;
  surface.height = 3;
  surface.texture = texture;
  EXPECT_EQ(context->CreateSurface(&surface), nullptr);

  GPUBackendTextureInfoWEB info{};
  info.backend = GPUBackendType::kWebGPU;
  info.texture = texture;
  info.width = 7;
  info.height = 3;
  info.format = TextureFormat::kBGRA;
  EXPECT_EQ(context->WrapTexture(&info), nullptr);
  info.format = TextureFormat::kRGBA;
  auto wrapped = context->WrapTexture(&info);
  wgpuTextureRelease(texture);
  ASSERT_NE(wrapped, nullptr);
  auto image = Image::MakeHWImage(wrapped);
  ASSERT_NE(image, nullptr);
  // The supplied texture is sampleable but has no copy source usage.
  EXPECT_EQ(image->ReadPixels(context.get()), nullptr);
}

TEST_F(DawnTest, ResizeAndSubmit) {
  using Clock = std::chrono::steady_clock;
  const auto* duration = std::getenv("SKITY_DAWN_SOAK_SECONDS");
  const auto seconds = duration ? std::atoi(duration) : 0;
  const auto start = Clock::now();
  std::unique_ptr<GPUSurface> surface;
  std::vector<double> times;
  uint32_t frames = 0;
  uint64_t warm_bytes = 0, peak_bytes = 0, last_bytes = 0;
  do {
    example::AutoReleasePool pool;
    auto frame_start = Clock::now();
    if (frames % 30 == 0) {
      surface = dawn.CreateSurface(context.get(), 257 + (frames / 30) % 4 * 64,
                                   193, (frames / 30) % 2 ? 4 : 1);
      ASSERT_TRUE(surface);
    }
    auto* canvas = surface->LockCanvas();
    ASSERT_TRUE(canvas);
    canvas->Clear(Color_RED);
    Paint paint;
    paint.SetColor(Color_BLUE);
    paint.SetBlendMode(BlendMode::kMultiply);
    canvas->DrawCircle(60 + frames % 80, 64, 35, paint);
    canvas->Flush();
    surface->Flush();
    wgpuInstanceProcessEvents(dawn.GetInstance());
    ASSERT_FALSE(dawn.IsLost());
    ASSERT_FALSE(HasFailure());
    times.push_back(
        std::chrono::duration<double, std::milli>(Clock::now() - frame_start)
            .count());
    if (frames % 30 == 29) {
      auto pixels =
          surface->ReadPixels(Rect::MakeXYWH(60 + frames % 80, 64, 1, 1));
      ASSERT_NE(pixels, nullptr);
      EXPECT_EQ(pixels->Addr8(0, 0)[0], 0);
      EXPECT_EQ(pixels->Addr8(0, 0)[2], 0);
      EXPECT_EQ(pixels->Addr8(0, 0)[3], 255);
#ifdef __APPLE__
      task_vm_info_data_t info{};
      mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
      if (task_info(mach_task_self(), TASK_VM_INFO,
                    reinterpret_cast<task_info_t>(&info),
                    &count) == KERN_SUCCESS) {
        last_bytes = info.phys_footprint;
        peak_bytes = std::max(peak_bytes, last_bytes);
        if (frames == 119) warm_bytes = last_bytes;
      }
#endif
    }
    ++frames;
    if (seconds > 0) {
      std::this_thread::sleep_until(frame_start +
                                    std::chrono::microseconds(16667));
    }
  } while (frames < 120 ||
           Clock::now() - start < std::chrono::seconds(seconds));
  std::sort(times.begin(), times.end());
  RecordProperty("frames", std::to_string(frames));
  RecordProperty("submit_p50_ms", std::to_string(times[frames / 2]));
  RecordProperty("submit_p95_ms", std::to_string(times[frames * 95 / 100]));
  RecordProperty("submit_p99_ms", std::to_string(times[frames * 99 / 100]));
  if (warm_bytes) {
    RecordProperty("warm_bytes", std::to_string(warm_bytes));
    RecordProperty("peak_bytes", std::to_string(peak_bytes));
    RecordProperty("last_bytes", std::to_string(last_bytes));
  }
}

TEST_F(DawnTest, RetainedMultisampleSurface) {
  auto surface = dawn.CreateSurface(context.get(), 37, 19, 4);
  ASSERT_NE(surface, nullptr);
  for (int frame = 0; frame < 5; ++frame) {
    auto* canvas = surface->LockCanvas(frame == 0);
    if (!frame) canvas->Clear(Color_RED);
    Paint paint;
    paint.SetColor(Color_BLUE);
    canvas->DrawRect(Rect::MakeXYWH(frame * 3, 4, 3, 5), paint);
    canvas->Flush();
    surface->Flush();
  }
  auto pixels = surface->ReadPixels(Rect::MakeWH(37, 19));
  ASSERT_NE(pixels, nullptr);
  for (int x = 0; x < 37; ++x) {
    EXPECT_EQ(pixels->Addr8(x, 5)[x < 15 ? 2 : 0], 255) << x;
    EXPECT_EQ(pixels->Addr8(x, 10)[0], 255) << x;
  }
}

TEST_F(DawnTest, PresentationWithoutCopySource) {
  WGPUTextureDescriptor texture_desc = WGPU_TEXTURE_DESCRIPTOR_INIT;
  texture_desc.size = {20, 10, 1};
  texture_desc.format = WGPUTextureFormat_BGRA8Unorm;
  texture_desc.usage =
      WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding;
  auto texture = wgpuDeviceCreateTexture(dawn.GetDevice(), &texture_desc);
  GPUSurfaceDescriptorWEB desc{};
  desc.backend = GPUBackendType::kWebGPU;
  desc.width = 20;
  desc.height = 10;
  desc.sample_count = 4;
  desc.texture = texture;
  auto surface = context->CreateSurface(&desc);
  GPUBackendTextureInfoWEB info{};
  info.backend = GPUBackendType::kWebGPU;
  info.texture = texture;
  info.width = 20;
  info.height = 10;
  info.format = TextureFormat::kBGRA;
  auto wrapped = context->WrapTexture(&info);
  wgpuTextureRelease(texture);
  ASSERT_NE(surface, nullptr);
  ASSERT_NE(wrapped, nullptr);
  auto* canvas = surface->LockCanvas();
  canvas->Clear(Color_RED);
  canvas->Flush();
  surface->Flush();
  canvas = surface->LockCanvas(false);
  Paint paint;
  paint.SetBlendMode(BlendMode::kMultiply);
  paint.SetColor(Color_BLUE);
  canvas->DrawRect(Rect::MakeWH(10, 10), paint);
  canvas->Flush();
  surface->Flush();
  auto target = dawn.CreateSurface(context.get(), 20, 10, 1);
  ASSERT_TRUE(target);
  canvas = target->LockCanvas();
  canvas->DrawImage(Image::MakeHWImage(wrapped), 0, 0);
  canvas->Flush();
  target->Flush();
  auto pixels = target->ReadPixels(Rect::MakeWH(20, 10));
  ASSERT_TRUE(pixels);
  EXPECT_EQ(pixels->Addr8(3, 4)[0], 0);
  EXPECT_EQ(pixels->Addr8(3, 4)[2], 0);
  EXPECT_EQ(pixels->Addr8(3, 4)[3], 255);
  EXPECT_EQ(pixels->Addr8(16, 4)[0], 255);
  EXPECT_EQ(pixels->Addr8(16, 4)[2], 0);
}

TEST_F(DawnTest, RejectIncompleteAndDuplicateSubmission) {
  auto* device = static_cast<GPUContextImpl*>(context.get())->GetGPUDevice();
  auto missing_target = device->CreateCommandBuffer();
  ASSERT_TRUE(missing_target);
  auto render = missing_target->BeginRenderPass({});
  render->EncodeCommands();
  EXPECT_FALSE(missing_target->Submit());

  auto image = context->CreateTexture(TextureFormat::kRGBA, 2, 2,
                                      AlphaType::kPremul_AlphaType);
  ASSERT_TRUE(image);
  image->UploadImage(std::make_shared<Pixmap>(
      2, 2, AlphaType::kPremul_AlphaType, ColorType::kRGBA));
  auto texture = image->GetGPUTexture();
  ASSERT_TRUE(texture);
  uint8_t black[] = {0, 0, 0, 255};
  uint8_t red[] = {255, 0, 0, 255};
  auto upload = device->CreateCommandBuffer();
  ASSERT_TRUE(upload);
  auto pass = upload->BeginBlitPass();
  ASSERT_TRUE(pass->UploadTextureData(texture, 0, 0, 1, 1, black));
  pass->End();
  ASSERT_TRUE(upload->Submit());
  EXPECT_FALSE(upload->Submit());

  // A later invalid operation cancels the earlier copy in the same encoder.
  auto incomplete = device->CreateCommandBuffer();
  ASSERT_TRUE(incomplete);
  pass = incomplete->BeginBlitPass();
  ASSERT_TRUE(pass->UploadTextureData(texture, 0, 0, 1, 1, red));
  EXPECT_FALSE(pass->UploadTextureData(texture, 2, 0, 1, 1, red));
  pass->End();
  EXPECT_FALSE(incomplete->Submit());
  auto pixels = Image::MakeHWImage(image)->ReadPixels(context.get());
  ASSERT_TRUE(pixels);
  EXPECT_EQ(pixels->Addr8(0, 0)[0], 0);
  EXPECT_EQ(pixels->Addr8(0, 0)[3], 255);
}

TEST_F(DawnTest, DeviceLossAndRecreation) {
  auto surface = dawn.CreateSurface(context.get(), 9, 5, 1);
  ASSERT_TRUE(surface);
  bool failed = false;
  context->SetErrorCallback(
      [](GPUError error, const char*, void* data) {
        *static_cast<bool*>(data) = error == GPUError::kGPUError;
      },
      &failed);
  auto* recording = surface->LockCanvas();
  ASSERT_TRUE(recording);
  recording->Clear(Color_RED);
  wgpuDeviceDestroy(dawn.GetDevice());
  auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
  while (!dawn.IsLost() && std::chrono::steady_clock::now() < deadline) {
    wgpuInstanceProcessEvents(dawn.GetInstance());
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  EXPECT_TRUE(dawn.IsLost());
  recording->Flush();
  surface->Flush();
  EXPECT_TRUE(failed);
  failed = false;
  EXPECT_EQ(surface->LockCanvas(), nullptr);
  EXPECT_TRUE(failed);
  EXPECT_FALSE(surface->ReadPixels(Rect::MakeWH(9, 5)));
  EXPECT_FALSE(context->CreateTexture(TextureFormat::kRGBA, 9, 5,
                                      AlphaType::kPremul_AlphaType));
  surface.reset();
  context.reset();
  dawn.Reset();
  context = dawn.CreateContext(nullptr, nullptr);
  ASSERT_TRUE(context);
  EXPECT_FALSE(dawn.IsLost());
  surface = dawn.CreateSurface(context.get(), 9, 5, 4);
  ASSERT_TRUE(surface);
  auto* canvas = surface->LockCanvas();
  canvas->Clear(Color_BLUE);
  canvas->Flush();
  surface->Flush();
  auto pixels = surface->ReadPixels(Rect::MakeWH(9, 5));
  ASSERT_TRUE(pixels);
  EXPECT_EQ(pixels->Addr8(5, 2)[2], 255);
}

TEST_F(DawnTest, MipmapChain) {
  for (uint32_t width : {16u, 17u}) {
    TextureDescriptor desc{};
    desc.width = width;
    desc.height = 8;
    desc.mipmapped = true;
    desc.mipmap_level_count = 32;  // Clamped to the largest supported chain.
    auto texture = context->CreateTextureWithDesc(&desc);
    ASSERT_NE(texture, nullptr);
    auto source = std::make_shared<Pixmap>(
        width, desc.height, AlphaType::kPremul_AlphaType, ColorType::kRGBA);
    for (uint32_t y = 0; y < desc.height; ++y) {
      for (uint32_t x = 0; x < width; ++x) {
        auto* pixel = source->WritableAddr8(x, y);
        pixel[0] = x < 4 ? 255 : 0;
        pixel[1] = 0;
        pixel[2] = x < 4 ? 0 : 255;
        pixel[3] = 255;
      }
    }
    texture->UploadImage(source);
    auto gpu =
        std::static_pointer_cast<GPUTextureWEB>(texture->GetGPUTexture());
    ASSERT_NE(gpu, nullptr);
    EXPECT_EQ(wgpuTextureGetMipLevelCount(gpu->GetTexture()), 5u);
    auto surface = dawn.CreateSurface(context.get(), 2, 2, 1);
    ASSERT_NE(surface, nullptr);
    auto* canvas = surface->LockCanvas();
    canvas->DrawImage(
        Image::MakeHWImage(texture), Rect::MakeWH(1, 1),
        SamplingOptions(FilterMode::kLinear, MipmapMode::kLinear));
    canvas->Flush();
    surface->Flush();
    auto pixels = surface->ReadPixels(Rect::MakeWH(1, 1));
    ASSERT_NE(pixels, nullptr);
    EXPECT_NEAR(pixels->Addr8(0, 0)[0], 64, 6);
    EXPECT_NEAR(pixels->Addr8(0, 0)[2], 191, 6);
    EXPECT_EQ(pixels->Addr8(0, 0)[3], 255);
  }
}

TEST_F(DawnTest, InvalidDeviceAndTarget) {
  example::DawnDevice other;
  auto second = other.CreateContext(nullptr, nullptr);
  ASSERT_NE(second, nullptr);
  auto queue = wgpuDeviceGetQueue(other.GetDevice());
  EXPECT_EQ(WebContextCreate(dawn.GetDevice(), queue), nullptr);
  wgpuQueueRelease(queue);
  TextureDescriptor request{};
  EXPECT_FALSE(context->CreateTextureWithDesc(&request));
  request.width = UINT32_MAX;
  request.height = 1;
  EXPECT_FALSE(context->CreateTextureWithDesc(&request));
  request.width = 8;
  request.format = TextureFormat::kRGB;
  EXPECT_FALSE(context->CreateTextureWithDesc(&request));
  GPURenderTargetDescriptor desc{};
  desc.width = UINT32_MAX;
  desc.height = 1;
  EXPECT_EQ(context->CreateRenderTarget(desc), nullptr);
  desc.width = 1;
  desc.sample_count = 2;
  EXPECT_EQ(context->CreateRenderTarget(desc), nullptr);
}

TEST_F(DawnTest, ImageUploadAndSampling) {
  auto source = std::make_shared<Pixmap>(3, 2, AlphaType::kPremul_AlphaType,
                                         ColorType::kRGBA);
  for (uint32_t y = 0; y < 2; ++y) {
    for (uint32_t x = 0; x < 3; ++x) {
      auto* pixel = source->WritableAddr8(x, y);
      pixel[0] = x * 50;
      pixel[1] = y * 200;
      pixel[2] = 0;
      pixel[3] = 255;
    }
  }
  GPURenderTargetDescriptor desc{};
  desc.width = 7;
  desc.height = 5;
  auto target = context->CreateRenderTarget(desc);
  ASSERT_NE(target, nullptr);
  target->GetCanvas()->DrawImage(Image::MakeImage(source), 1, 2);
  auto image = context->MakeSnapshot(std::move(target));
  ASSERT_NE(image, nullptr);
  auto pixels = image->ReadPixels(context.get());
  ASSERT_NE(pixels, nullptr);
  EXPECT_EQ(pixels->Addr8(3, 3)[0], 100);
  EXPECT_EQ(pixels->Addr8(3, 3)[1], 200);
  EXPECT_EQ(pixels->Addr8(3, 3)[3], 255);
  EXPECT_EQ(pixels->Addr8(1, 2)[1], 0);
  EXPECT_EQ(pixels->Addr8(6, 4)[3], 0);
}
#endif

}  // namespace
}  // namespace skity
