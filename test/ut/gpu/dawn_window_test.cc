// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include <gtest/gtest.h>

#include <cstdlib>

#include "common/app.hpp"
#include "common/auto_release_pool.hpp"
#include "common/dawn/window_dawn.hpp"

namespace skity::example {
namespace {

class TestDawnWindow final : public WindowDawn {
 public:
  using WindowDawn::DrawFrame;
  using WindowDawn::GetDevice;
  using WindowDawn::GetGPUContext;
  using WindowDawn::GetNativeWindow;
  using WindowDawn::GetSurface;
  using WindowDawn::Init;
  using WindowDawn::OnTerminate;
  using WindowDawn::WindowDawn;
};

class DrawClient final : public WindowClient {
 public:
  void OnStart(GPUContext* context) override {
    EXPECT_EQ(context->GetBackendType(), GPUBackendType::kWebGPU);
    ++starts;
  }
  void OnDraw(GPUContext*, Canvas* canvas) override {
    canvas->Clear(Color_RED);
    ++draws;
  }
  void OnTerminate() override { ++stops; }
  int starts = 0;
  int draws = 0;
  int stops = 0;
};

TEST(DawnWindow, PresenterOwnershipAndLoss) {
  if (!std::getenv("SKITY_REQUIRE_DAWN_DEVICE")) {
    GTEST_SKIP() << "Select --backend=dawn for the native window test";
  }
  AutoReleasePool pool;
  ASSERT_TRUE(glfwInit());
  glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
  TestDawnWindow window(128, 96, "Presenter", Window::AAMode::kDefault);
  ASSERT_TRUE(window.Init());
  auto* context = window.GetGPUContext();
  GPUPresenterDescriptorWEB desc{};
  desc.backend = GPUBackendType::kWebGPU;
  desc.surface = window.GetSurface();
  EXPECT_FALSE(context->CreatePresenter(&desc));
  desc.width = 128;
  desc.height = 96;
  auto presenter = context->CreatePresenter(&desc);
  ASSERT_TRUE(presenter);
  GPUSurfaceAcquireDescriptor acquire{};
  acquire.content_scale = 0;
  EXPECT_EQ(presenter->AcquireNextSurface(acquire).status,
            GPUPresenterStatus::kError);
  acquire.content_scale = 2.625f;
  auto fractional = presenter->AcquireNextSurface(acquire);
  ASSERT_TRUE(fractional.surface);
  EXPECT_EQ(fractional.surface->GetWidth(), 49u);
  EXPECT_EQ(fractional.surface->GetHeight(), 37u);
  fractional.surface.reset();
  acquire.content_scale = 2;
  auto stale = presenter->AcquireNextSurface(acquire);
  ASSERT_EQ(stale.status, GPUPresenterStatus::kSuccess);
  ASSERT_TRUE(stale.surface);
  EXPECT_EQ(stale.surface->GetWidth(), 64u);
  EXPECT_EQ(stale.surface->GetHeight(), 48u);
  EXPECT_EQ(presenter->AcquireNextSurface(acquire).status,
            GPUPresenterStatus::kError);
  // A stale frame may be released after a resize, but never presented by
  // the new presenter, even when the allocator reuses the old address.
  presenter.reset();
  desc.width = 160;
  presenter = context->CreatePresenter(&desc);
  ASSERT_TRUE(presenter);
  auto current = presenter->AcquireNextSurface(acquire);
  ASSERT_EQ(current.status, GPUPresenterStatus::kSuccess);
  EXPECT_EQ(presenter->Present(std::move(stale.surface)),
            GPUPresenterStatus::kError);
  wgpuDeviceDestroy(window.GetDevice());
  EXPECT_EQ(presenter->Present(std::move(current.surface)),
            GPUPresenterStatus::kDeviceLost);
  EXPECT_EQ(presenter->AcquireNextSurface(acquire).status,
            GPUPresenterStatus::kDeviceLost);
  EXPECT_FALSE(context->CreatePresenter(&desc));
  presenter.reset();
  window.OnTerminate();
  glfwDestroyWindow(window.GetNativeWindow());
  glfwTerminate();
}

#ifdef SKITY_EXAMPLE_MTL_BACKEND
TEST(DawnWindow, PersistentLossFallsBackToMetal) {
  if (!std::getenv("SKITY_REQUIRE_DAWN_DEVICE")) {
    GTEST_SKIP() << "Select --backend=dawn for the native window test";
  }
  AutoReleasePool pool;
  class Client final : public WindowClient {
   public:
    void OnStart(GPUContext* context) override {
      ASSERT_TRUE(context);
      if (context->GetBackendType() == GPUBackendType::kWebGPU) {
        ++dawn_starts;
        auto* window = static_cast<const WindowDawn*>(GetWindow());
        wgpuDeviceDestroy(window->GetDevice());
      } else {
        EXPECT_EQ(context->GetBackendType(), GPUBackendType::kMetal);
        ++metal_starts;
      }
    }
    void OnDraw(GPUContext* context, Canvas* canvas) override {
      EXPECT_EQ(context->GetBackendType(), GPUBackendType::kMetal);
      canvas->Clear(Color_BLUE);
      ++draws;
      GetWindow()->RequestClose();
    }
    void OnTerminate() override { ++stops; }
    int dawn_starts = 0;
    int metal_starts = 0;
    int draws = 0;
    int stops = 0;
  } client;
  const char* argv[] = {"test", "dawn-auto"};
  EXPECT_EQ(StartExampleApp(2, argv, client, 160, 96, "Dawn fallback"), 0);
  EXPECT_EQ(client.dawn_starts, 2);
  EXPECT_EQ(client.metal_starts, 1);
  EXPECT_EQ(client.stops, 3);
  EXPECT_EQ(client.draws, 1);
}
#endif

TEST(DawnWindow, ResizeAndRecover) {
  AutoReleasePool pool;
  if (!std::getenv("SKITY_REQUIRE_DAWN_DEVICE")) {
    GTEST_SKIP() << "Select --backend=dawn for the native window test";
  }
  ASSERT_TRUE(glfwInit());
  glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
  for (auto aa : {Window::AAMode::kDefault, Window::AAMode::kMSAA}) {
    TestDawnWindow window(320, 240, "Dawn", aa);
    ASSERT_TRUE(window.Init());
    DrawClient client;
    client.OnStart(window.GetGPUContext());
    for (int i = 0; i < 6; ++i) {
      AutoReleasePool frame;
      if (i == 1) glfwSetWindowSize(window.GetNativeWindow(), 358, 274);
      if (i == 3) wgpuDeviceDestroy(window.GetDevice());
      glfwPollEvents();
      ASSERT_TRUE(window.DrawFrame(client));
    }
    client.OnTerminate();
    EXPECT_EQ(client.draws, 6);
    EXPECT_EQ(client.starts, 2);
    EXPECT_EQ(client.stops, 2);
    window.OnTerminate();
    glfwDestroyWindow(window.GetNativeWindow());
  }
  glfwTerminate();
}

}  // namespace
}  // namespace skity::example
