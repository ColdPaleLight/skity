// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SKITY_EXAMPLE_COMMON_DAWN_DAWN_DEVICE_HPP
#define SKITY_EXAMPLE_COMMON_DAWN_DAWN_DEVICE_HPP

#include <webgpu/webgpu.h>

#include <atomic>
#include <memory>
#ifndef SKITY_UNIFIED_LIB
#include <skity/gpu/gpu_context_web.hpp>
#endif

namespace skity::example {

// Native WebGPU setup shared by the GLFW examples and offscreen tests.
class DawnDevice {
 public:
  DawnDevice() {
    WGPUInstanceFeatureName feature = WGPUInstanceFeatureName_TimedWaitAny;
    WGPUInstanceDescriptor desc = WGPU_INSTANCE_DESCRIPTOR_INIT;
    desc.requiredFeatureCount = 1;
    desc.requiredFeatures = &feature;
    instance_ = wgpuCreateInstance(&desc);
  }

  DawnDevice(const DawnDevice&) = delete;
  DawnDevice& operator=(const DawnDevice&) = delete;

  ~DawnDevice() {
    Reset();
    if (instance_) wgpuInstanceRelease(instance_);
  }

  WGPUInstance GetInstance() const { return instance_; }
  WGPUAdapter GetAdapter() const { return adapter_; }
  WGPUDevice GetDevice() const { return device_; }

  bool IsLost() const { return lost_ && lost_->load(); }

  void Reset() {
    if (device_) wgpuDeviceRelease(device_);
    if (adapter_) wgpuAdapterRelease(adapter_);
    device_ = nullptr;
    adapter_ = nullptr;
    lost_.reset();
  }

  bool Initialize(WGPUSurface surface, WGPUUncapturedErrorCallback on_error,
                  void* error_data = nullptr) {
    if (!instance_ || adapter_) {
      return {};
    }

    WGPURequestAdapterOptions options = WGPU_REQUEST_ADAPTER_OPTIONS_INIT;
    options.compatibleSurface = surface;
    WGPURequestAdapterCallbackInfo callback =
        WGPU_REQUEST_ADAPTER_CALLBACK_INFO_INIT;
    callback.mode = WGPUCallbackMode_WaitAnyOnly;
    // The request can complete after the timeout, including during shutdown.
    struct Request {
      WGPUAdapter adapter = nullptr;
      ~Request() {
        if (adapter) wgpuAdapterRelease(adapter);
      }
    };
    auto pending = std::make_shared<Request>();
    callback.userdata1 = new std::shared_ptr<Request>(pending);
    callback.callback = [](WGPURequestAdapterStatus status, WGPUAdapter adapter,
                           WGPUStringView, void* data, void*) {
      std::unique_ptr<std::shared_ptr<Request>> result(
          static_cast<std::shared_ptr<Request>*>(data));
      if (status == WGPURequestAdapterStatus_Success) {
        (*result)->adapter = adapter;
      }
    };
    WGPUFutureWaitInfo info = WGPU_FUTURE_WAIT_INFO_INIT;
    info.future = wgpuInstanceRequestAdapter(instance_, &options, callback);
    if (wgpuInstanceWaitAny(instance_, 1, &info, 5000000000ull) !=
            WGPUWaitStatus_Success ||
        !pending->adapter) {
      return false;
    }
    adapter_ = pending->adapter;
    pending->adapter = nullptr;

    // Dawn can return its validation-only Null backend on a host without a GPU.
    WGPUAdapterInfo properties = WGPU_ADAPTER_INFO_INIT;
    if (wgpuAdapterGetInfo(adapter_, &properties) != WGPUStatus_Success) {
      return {};
    }
    bool is_null = properties.backendType == WGPUBackendType_Null ||
                   properties.adapterType == WGPUAdapterType_CPU;
    wgpuAdapterInfoFreeMembers(properties);
    if (is_null) {
      wgpuAdapterRelease(adapter_);
      adapter_ = nullptr;
      return {};
    }

    WGPUDeviceDescriptor desc = WGPU_DEVICE_DESCRIPTOR_INIT;
    lost_ = std::make_shared<std::atomic<bool>>(false);
    desc.deviceLostCallbackInfo.mode = WGPUCallbackMode_AllowSpontaneous;
    desc.deviceLostCallbackInfo.userdata1 = new LostFlag(lost_);
    desc.deviceLostCallbackInfo.callback =
        [](WGPUDevice const*, WGPUDeviceLostReason, WGPUStringView, void* data,
           void*) {
          std::unique_ptr<LostFlag> lost(static_cast<LostFlag*>(data));
          (*lost)->store(true);
        };
    desc.uncapturedErrorCallbackInfo.callback = on_error;
    desc.uncapturedErrorCallbackInfo.userdata1 = error_data;
    device_ = wgpuAdapterCreateDevice(adapter_, &desc);
    return device_ != nullptr;
  }

#ifndef SKITY_UNIFIED_LIB
  std::unique_ptr<GPUContext> CreateContext(
      WGPUSurface surface, WGPUUncapturedErrorCallback on_error,
      void* error_data = nullptr) {
    if (!Initialize(surface, on_error, error_data)) {
      return {};
    }
    auto queue = wgpuDeviceGetQueue(device_);
    auto context = WebContextCreate(device_, queue);
    wgpuQueueRelease(queue);
    return context;
  }

  std::unique_ptr<GPUSurface> CreateSurface(
      GPUContext* context, uint32_t width, uint32_t height, uint32_t samples,
      std::shared_ptr<const ColorSpace> color_space = {}) const {
    if (!device_ || !context || !width || !height) {
      return {};
    }
    WGPUTextureDescriptor texture = WGPU_TEXTURE_DESCRIPTOR_INIT;
    texture.size = {width, height, 1};
    texture.format = WGPUTextureFormat_RGBA8Unorm;
    texture.usage = WGPUTextureUsage_RenderAttachment |
                    WGPUTextureUsage_CopySrc | WGPUTextureUsage_TextureBinding;
    GPUSurfaceDescriptorWEB desc{};
    desc.backend = GPUBackendType::kWebGPU;
    desc.width = width;
    desc.height = height;
    desc.sample_count = samples;
    desc.render_options.color_space = std::move(color_space);
    desc.texture = wgpuDeviceCreateTexture(device_, &texture);
    if (!desc.texture) {
      return {};
    }
    auto surface = context->CreateSurface(&desc);
    wgpuTextureRelease(desc.texture);
    return surface;
  }

#endif

 private:
  using LostFlag = std::shared_ptr<std::atomic<bool>>;
  LostFlag lost_;
  WGPUInstance instance_ = nullptr;
  WGPUAdapter adapter_ = nullptr;
  WGPUDevice device_ = nullptr;
};

}  // namespace skity::example

#endif  // SKITY_EXAMPLE_COMMON_DAWN_DAWN_DEVICE_HPP
