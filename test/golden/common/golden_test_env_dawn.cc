// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "common/golden_test_env.hpp"
#include "example/common/dawn/dawn_device.hpp"

namespace skity::testing {
namespace {

class GoldenTestEnvDawn final : public GoldenTestEnv {
 public:
  Backend GetBackend() const override { return Backend::kDawn; }

  void SetUp() override {
    GoldenTestEnv::SetUp();
    ASSERT_NE(GetGPUContext(), nullptr) << "No native Dawn device";
    GetGPUContext()->SetErrorCallback(
        [](GPUError, const char* message, void*) { ADD_FAILURE() << message; },
        nullptr);
  }

  std::shared_ptr<GoldenTexture> RenderToSurface(
      uint32_t width, uint32_t height,
      const std::function<void(GPUSurface*)>& render) override {
    auto surface = dawn_.CreateSurface(GetGPUContext(), width, height,
                                       GetSampleCount(), GetTargetColorSpace());
    if (!surface) {
      return {};
    }
    render(surface.get());
    auto pixels = surface->ReadPixels(Rect::MakeWH(width, height));
    if (!pixels) {
      return {};
    }
    return std::make_shared<GoldenTexture>(Image::MakeImage(pixels));
  }

 protected:
  std::unique_ptr<GPUContext> CreateGPUContext() override {
    return dawn_.CreateContext(
        nullptr, [](WGPUDevice const*, WGPUErrorType, WGPUStringView message,
                    void*, void*) {
          ADD_FAILURE() << std::string(message.data, message.length);
        });
  }

 private:
  example::DawnDevice dawn_;
};

}  // namespace

GoldenTestEnv* CreateGoldenTestEnvDawn() { return new GoldenTestEnvDawn; }

}  // namespace skity::testing
