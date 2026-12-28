// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "common/window.hpp"

#include <cstdlib>
#include <iostream>
#include <skity/skity.hpp>

#ifdef SKITY_DAWN
#include "common/dawn/window_dawn.hpp"
#endif

#ifdef SKITY_EXAMPLE_GL_BACKEND
#include "common/gl/window_gl.hpp"
#endif

#ifdef SKITY_EXAMPLE_MTL_BACKEND
#include "common/mtl/window_mtl.hpp"
#endif

#ifdef SKITY_EXAMPLE_VK_BACKEND
#include "common/vk/window_vk.hpp"
#endif

#ifdef SKITY_EXAMPLE_SW_BACKEND
#include "common/sw/window_sw.hpp"
#endif

#include "common/auto_release_pool.hpp"

namespace skity {
namespace example {

std::unique_ptr<Window> Window::CreateWindow(Backend backend, uint32_t width,
                                             uint32_t height, std::string title,
                                             AAMode aa_mode) {
  std::unique_ptr<Window> window;

  if (backend == Backend::kOpenGL) {
#ifdef SKITY_EXAMPLE_GL_BACKEND
    window =
        std::make_unique<WindowGL>(width, height, std::move(title), aa_mode);
#else
    std::cerr << "OpenGL backend is not supported." << std::endl;
#endif
#ifdef SKITY_DAWN
  } else if (backend == Backend::kDawn) {
    window =
        std::make_unique<WindowDawn>(width, height, std::move(title), aa_mode);
#endif
  } else if (backend == Backend::kMetal) {
#ifdef SKITY_EXAMPLE_MTL_BACKEND
    window =
        std::make_unique<WindowMTL>(width, height, std::move(title), aa_mode);
#else
    std::cerr << "Metal backend is not supported." << std::endl;
#endif
  } else if (backend == Backend::kVulkan) {
#ifdef SKITY_EXAMPLE_VK_BACKEND
    window =
        std::make_unique<WindowVK>(width, height, std::move(title), aa_mode);
#else
    std::cerr << "Vulkan backend is not supported." << std::endl;
#endif
  } else if (backend == Backend::kSoftware) {
#ifdef SKITY_EXAMPLE_SW_BACKEND
    window =
        std::make_unique<WindowSW>(width, height, std::move(title), aa_mode);
#else
    std::cerr << "Software backend is not supported." << std::endl;
#endif
  }

  if (window == nullptr) {
    std::cerr << "Failed to create window." << std::endl;
    return std::unique_ptr<Window>();
  }

  if (!window->Init()) {
    std::cerr << "Failed to initialize window." << std::endl;

    return std::unique_ptr<Window>();
  }

  return window;
}

bool Window::Init() {
  if (!glfwInit()) {
    std::cerr << "Failed to initialize GLFW." << std::endl;
    return false;
  }

  if (!OnInit()) {
    std::cerr << "Failed to initialize window." << std::endl;
    return false;
  }

#ifdef SKITY_DAWN
  if (std::getenv("SKITY_EXAMPLE_HIDDEN")) {
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
  }
#endif
  native_window_ = CreateWindowHandler();

  if (native_window_ == nullptr) {
    std::cerr << "Failed to create native window." << std::endl;
    return false;
  }

  if (!InitGPUContext()) {
    glfwDestroyWindow(native_window_);
    native_window_ = nullptr;
    glfwTerminate();
    return false;
  }
  return true;
}

bool Window::InitGPUContext() {
  gpu_context_ = CreateGPUContext();

#ifdef SKITY_DAWN
  if (GetBackend() == Backend::kDawn && !gpu_context_) {
    std::cerr << "Failed to create Dawn context." << std::endl;
    return false;
  }
#endif

  if (gpu_context_ != nullptr && GetAAMode() == AAMode::kContour) {
    gpu_context_->SetEnableContourAA(true);
  }
  if (gpu_context_ != nullptr && GetAAMode() == AAMode::kCoverage) {
    gpu_context_->SetEnableCoverageAA(true);
  }

  return true;
}

bool Window::RestartGPUContext(WindowClient& client) {
  client.OnTerminate();
  client.window_ = nullptr;
  OnTerminate();
  if (!InitGPUContext()) {
    return false;
  }
  client.window_ = this;
  client.OnStart(gpu_context_.get());
  return true;
}

bool Window::DrawFrame(WindowClient& client) {
  auto* canvas = AquireCanvas();
  if (!canvas) return false;
  client.OnDraw(gpu_context_.get(), canvas);
  OnPresent();
  return true;
}

bool Window::Show(WindowClient& client) {
  skity::FontManager::RefDefault()->SetDefaultTypeface(
      skity::Typeface::MakeFromFile(EXAMPLE_DEFAULT_FONT));

  client.window_ = this;

  OnShow();

  client.OnStart(gpu_context_.get());

  bool success = true;
  while (!glfwWindowShouldClose(native_window_)) {
    AutoReleasePool pool;
    if (!DrawFrame(client)) {
      success = glfwWindowShouldClose(native_window_);
      break;
    }

    glfwPollEvents();
  }

  if (client.window_) {
    client.OnTerminate();
    client.window_ = nullptr;
  }

  OnTerminate();

  glfwTerminate();
  return success;
}

void Window::GetCursorPos(double& x, double& y) const {
  double mx, my;

  glfwGetCursorPos(native_window_, &mx, &my);

  x = mx;
  y = my;
}

}  // namespace example
}  // namespace skity
