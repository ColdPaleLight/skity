// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "common/dawn/window_dawn.hpp"

#include <iostream>

#if defined(SKITY_WIN)
#define GLFW_EXPOSE_NATIVE_WIN32
#endif
#include <GLFW/glfw3native.h>

namespace skity::example {

#if defined(SKITY_MACOS)
WGPUSurface CreateDawnSurface(WGPUInstance instance, GLFWwindow* window);
#else
static WGPUSurface CreateDawnSurface(WGPUInstance instance,
                                     GLFWwindow* window) {
  WGPUSurfaceDescriptor desc = WGPU_SURFACE_DESCRIPTOR_INIT;
#if defined(SKITY_WIN)
  WGPUSurfaceSourceWindowsHWND source = WGPU_SURFACE_SOURCE_WINDOWS_HWND_INIT;
  source.hinstance = GetModuleHandle(nullptr);
  source.hwnd = glfwGetWin32Window(window);
  desc.nextInChain = &source.chain;
#endif
#if defined(GLFW_EXPOSE_NATIVE_WAYLAND)
  WGPUSurfaceSourceWaylandSurface wayland =
      WGPU_SURFACE_SOURCE_WAYLAND_SURFACE_INIT;
  if (glfwGetPlatform() == GLFW_PLATFORM_WAYLAND) {
    wayland.display = glfwGetWaylandDisplay();
    wayland.surface = glfwGetWaylandWindow(window);
    desc.nextInChain = &wayland.chain;
  }
#endif
#if defined(GLFW_EXPOSE_NATIVE_X11)
  WGPUSurfaceSourceXlibWindow xlib = WGPU_SURFACE_SOURCE_XLIB_WINDOW_INIT;
  if (glfwGetPlatform() == GLFW_PLATFORM_X11) {
    xlib.display = glfwGetX11Display();
    xlib.window = glfwGetX11Window(window);
    desc.nextInChain = &xlib.chain;
  }
#endif
  return desc.nextInChain ? wgpuInstanceCreateSurface(instance, &desc)
                          : nullptr;
}
#endif

bool WindowDawn::OnInit() {
  glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
  return dawn_.GetInstance() != nullptr;
}

GLFWwindow* WindowDawn::CreateWindowHandler() {
  return glfwCreateWindow(GetWidth(), GetHeight(), GetTitle().c_str(), nullptr,
                          nullptr);
}

std::unique_ptr<GPUContext> WindowDawn::CreateGPUContext() {
  failed_ = false;
  retry_present_ = false;
  config_ = {};
  surface_.reset(CreateDawnSurface(dawn_.GetInstance(), GetNativeWindow()));
  if (!surface_) {
    return {};
  }
  auto context = dawn_.CreateContext(
      surface_.get(),
      [](WGPUDevice const*, WGPUErrorType, WGPUStringView message, void* data,
         void*) {
        *static_cast<std::atomic<bool>*>(data) = true;
        std::cerr << "Dawn: " << std::string(message.data, message.length)
                  << std::endl;
      },
      &failed_);
  if (!context) {
    return {};
  }

  context->SetErrorCallback(
      [](GPUError, const char* message, void* data) {
        *static_cast<std::atomic<bool>*>(data) = true;
        std::cerr << "Dawn: " << message << std::endl;
      },
      &failed_);
  config_.surface = surface_.get();
  config_.backend = GPUBackendType::kWebGPU;
  return context;
}

bool WindowDawn::DrawFrame(WindowClient& client) {
  for (int attempt = 0; attempt < 2; ++attempt) {
    wgpuInstanceProcessEvents(dawn_.GetInstance());
    if (!failed_ && !dawn_.IsLost() && Window::DrawFrame(client) && !failed_ &&
        !dawn_.IsLost()) {
      return true;
    }
    if (glfwWindowShouldClose(GetNativeWindow()) || attempt != 0) {
      return false;
    }
    // Recreate both device-dependent client resources and the presentation
    // surface on the render thread. A second failure returns to the host.
    if (!RestartGPUContext(client)) {
      return false;
    }
  }
  return false;
}

Canvas* WindowDawn::AquireCanvas() {
  auto* window = GetNativeWindow();
  unsigned retries = 0;
  while (!glfwWindowShouldClose(window) && !failed_ && !dawn_.IsLost()) {
    int width, height, pixels_w, pixels_h;
    glfwGetWindowSize(window, &width, &height);
    glfwGetFramebufferSize(window, &pixels_w, &pixels_h);
    if (width <= 0 || height <= 0 || pixels_w <= 0 || pixels_h <= 0 ||
        glfwGetWindowAttrib(window, GLFW_ICONIFIED)) {
      glfwWaitEventsTimeout(0.1);
      continue;
    }
    if (UseDebugAAPresent()) {
      pixels_w = width;
      pixels_h = height;
    }
    if (!presenter_ || config_.width != static_cast<uint32_t>(pixels_w) ||
        config_.height != static_cast<uint32_t>(pixels_h)) {
      config_.width = pixels_w;
      config_.height = pixels_h;
      presenter_ = GetGPUContext()->CreatePresenter(&config_);
      if (!presenter_) return nullptr;
    }

    GPUSurfaceAcquireDescriptor desc{};
    desc.content_scale = static_cast<float>(pixels_w) / width;
    desc.sample_count = GetAASampleCount();
    auto result = presenter_->AcquireNextSurface(desc);
    if (result.status != GPUPresenterStatus::kSuccess) {
      if (result.status == GPUPresenterStatus::kDeviceLost || ++retries >= 60) {
        return nullptr;
      }
      if (result.status == GPUPresenterStatus::kNeedRecreate) {
        presenter_.reset();
      }
      wgpuInstanceProcessEvents(dawn_.GetInstance());
      glfwWaitEventsTimeout(0.01);
      continue;
    }
    frame_ = std::move(result.surface);
    canvas_ = frame_ ? frame_->LockCanvas() : nullptr;
    return canvas_;
  }
  return nullptr;
}

void WindowDawn::OnPresent() {
  canvas_->Flush();
  frame_->Flush();
  canvas_ = nullptr;
  const auto status = presenter_->Present(std::move(frame_));
  if (status == GPUPresenterStatus::kSuccess) {
    retry_present_ = false;
  } else if (status == GPUPresenterStatus::kNeedRecreate && !retry_present_) {
    retry_present_ = true;
    presenter_.reset();
  } else {
    std::cerr << "Dawn presentation failed." << std::endl;
    failed_ = true;
  }
  wgpuInstanceProcessEvents(dawn_.GetInstance());
}

void WindowDawn::OnTerminate() {
  frame_.reset();
  presenter_.reset();
  surface_.reset();
  canvas_ = nullptr;
  ResetGPUContext();
  dawn_.Reset();
}

}  // namespace skity::example
