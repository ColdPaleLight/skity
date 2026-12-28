// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SKITY_EXAMPLE_COMMON_DAWN_WINDOW_DAWN_HPP
#define SKITY_EXAMPLE_COMMON_DAWN_WINDOW_DAWN_HPP

#include "common/dawn/dawn_device.hpp"
#include "common/window.hpp"

namespace skity::example {

class WindowDawn : public Window {
 public:
  using Window::Window;

  Backend GetBackend() const override { return Backend::kDawn; }

  WGPUDevice GetDevice() const { return dawn_.GetDevice(); }

 protected:
  WGPUSurface GetSurface() const { return surface_.get(); }
  bool OnInit() override;
  GLFWwindow* CreateWindowHandler() override;
  std::unique_ptr<GPUContext> CreateGPUContext() override;
  void OnShow() override {}
  bool DrawFrame(WindowClient& client) override;
  Canvas* AquireCanvas() override;
  void OnPresent() override;
  void OnTerminate() override;

 private:
  std::atomic<bool> failed_{false};
  DawnDevice dawn_;
  std::unique_ptr<WGPUSurfaceImpl, decltype(&wgpuSurfaceRelease)> surface_{
      nullptr, wgpuSurfaceRelease};
  GPUPresenterDescriptorWEB config_{};
  std::unique_ptr<GPUPresenter> presenter_;
  bool retry_present_ = false;
  std::unique_ptr<GPUSurface> frame_;
  Canvas* canvas_ = nullptr;
};

}  // namespace skity::example

#endif  // SKITY_EXAMPLE_COMMON_DAWN_WINDOW_DAWN_HPP
