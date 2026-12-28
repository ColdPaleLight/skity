// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifdef __ANDROID__
#include <android/native_window.h>
#endif
#include <skity/c/skity_bitmap.h>
#include <skity/c/skity_canvas.h>
#include <stdio.h>
#include <stdlib.h>

#include "webgpu_calls.h"

#ifndef SKITY_DAWN
#error The installed package must propagate SKITY_DAWN to consumers.
#endif

static void OnError(WGPUDevice const* device, WGPUErrorType type,
                    WGPUStringView message, void* data, void* unused) {
  fprintf(stderr, "Dawn error %d: %.*s\n", (int)type, (int)message.length,
          message.data);
  abort();
}

static void OnAdapter(WGPURequestAdapterStatus status, WGPUAdapter adapter,
                      WGPUStringView message, void* result, void* unused) {
  if (status == WGPURequestAdapterStatus_Success) {
    *(WGPUAdapter*)result = adapter;
  }
}

#if defined(__APPLE__)
int TestMetalLayer(WGPUInstance instance, skity_context context);
#endif

static int Draw(WGPUInstance instance, WGPUDevice device, WGPUSurface window,
                uint32_t width, uint32_t height) {
  skity_context context = NULL;
  skity_surface surface = NULL;
  WGPUQueue queue = WEBGPU(DeviceGetQueue)(device);
  skity_result status = skity_context_create_webgpu(device, queue, &context);
  WEBGPU(QueueRelease)(queue);
  if (status != SKITY_SUCCESS) return 6;

  WGPUTextureDescriptor desc = WGPU_TEXTURE_DESCRIPTOR_INIT;
  desc.size = (WGPUExtent3D){23, 9, 1};
  desc.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc;
  desc.format = WGPUTextureFormat_RGBA8Unorm;
  WGPUTexture texture = WEBGPU(DeviceCreateTexture)(device, &desc);
  skity_surface_create_info_webgpu web = {
      SKITY_STRUCTURE_TYPE_SURFACE_CREATE_INFO_WEBGPU, NULL, texture};
  skity_surface_create_info info = {
      SKITY_STRUCTURE_TYPE_SURFACE_CREATE_INFO, &web, 23, 9, 4, 1.f};
  int result = 7;
  if (skity_surface_create(context, &info, &surface) == SKITY_SUCCESS) {
    skity_canvas canvas = skity_surface_lock_canvas(surface, 1);
    if (canvas) {
      skity_canvas_draw_color(canvas, 0xff123456, SKITY_BLEND_MODE_SRC);
      skity_canvas_flush(canvas);
      skity_canvas_destroy(canvas);
      skity_surface_flush(surface);
      skity_pixmap pixels = skity_surface_read_pixels(surface, NULL);
      if (pixels) {
        const uint8_t* rgba = skity_pixmap_get_pixels(pixels);
        result = rgba && rgba[0] == 0x12 && rgba[1] == 0x34 &&
                         rgba[2] == 0x56 && rgba[3] == 0xff
                     ? 0
                     : 9;
        skity_pixmap_destroy(pixels);
      } else {
        result = 8;
      }
    }
    skity_surface_destroy(surface);
  }
  if (texture) WEBGPU(TextureRelease)(texture);
#if defined(__APPLE__)
  if (!result) result = TestMetalLayer(instance, context);
#elif defined(__ANDROID__)
  if (!result && window)
    result = TestPresenter(context, window, width, height, 1);
#endif
  skity_context_destroy(context);
  return result;
}

static int Run(const WGPUSurfaceDescriptor* surface_desc, uint32_t width,
               uint32_t height) {
  if (!SKITY_WEBGPU_PROC(CreateInstance) ||
      skity_webgpu_get_proc_address("nonexistent"))
    return 18;
  if (!skity_is_gpu_backend_supported(SKITY_GPU_BACKEND_TYPE_WEBGPU)) return 1;
  skity_context context = NULL;
  if (skity_context_create_webgpu(NULL, NULL, &context) !=
      SKITY_ERROR_INVALID_ARGUMENT)
    return 2;

  WGPUInstanceFeatureName feature = WGPUInstanceFeatureName_TimedWaitAny;
  WGPUInstanceDescriptor desc = WGPU_INSTANCE_DESCRIPTOR_INIT;
  desc.requiredFeatureCount = 1;
  desc.requiredFeatures = &feature;
  WGPUInstance instance = WEBGPU(CreateInstance)(&desc);
  if (!instance) return 3;
  WGPUSurface window = NULL;
  if (surface_desc) {
    window = WEBGPU(InstanceCreateSurface)(instance, surface_desc);
    if (!window) {
      WEBGPU(InstanceRelease)(instance);
      return 10;
    }
  }
  WGPURequestAdapterOptions options = WGPU_REQUEST_ADAPTER_OPTIONS_INIT;
  options.compatibleSurface = window;
  WGPUAdapter adapter = NULL;
  WGPURequestAdapterCallbackInfo cb = WGPU_REQUEST_ADAPTER_CALLBACK_INFO_INIT;
  cb.mode = WGPUCallbackMode_WaitAnyOnly;
  cb.callback = OnAdapter;
  cb.userdata1 = &adapter;
  WGPUFutureWaitInfo wait = WGPU_FUTURE_WAIT_INFO_INIT;
  wait.future = WEBGPU(InstanceRequestAdapter)(instance, &options, cb);
  int result = 4;
  if (WEBGPU(InstanceWaitAny)(instance, 1, &wait, 5000000000ull) ==
          WGPUWaitStatus_Success &&
      adapter) {
    WGPUAdapterInfo props = WGPU_ADAPTER_INFO_INIT;
    if (WEBGPU(AdapterGetInfo)(adapter, &props) == WGPUStatus_Success) {
      if (props.backendType != WGPUBackendType_Null &&
          props.adapterType != WGPUAdapterType_CPU) {
        WGPUDeviceDescriptor device_desc = WGPU_DEVICE_DESCRIPTOR_INIT;
        device_desc.uncapturedErrorCallbackInfo.callback = OnError;
        WGPUDevice device = WEBGPU(AdapterCreateDevice)(adapter, &device_desc);
        result = device ? Draw(instance, device, window, width, height) : 5;
        if (device) WEBGPU(DeviceRelease)(device);
      }
      WEBGPU(AdapterInfoFreeMembers)(props);
    }
    WEBGPU(AdapterRelease)(adapter);
  }
  if (window) WEBGPU(SurfaceRelease)(window);
  WEBGPU(InstanceRelease)(instance);
  return result;
}

int main(void) { return Run(NULL, 0, 0); }

#ifdef __ANDROID__
// A native Android host can run the same SDK check on its render thread.
int TestAndroidWindow(ANativeWindow* window) {
  if (!window) return 10;
  const int width = ANativeWindow_getWidth(window);
  const int height = ANativeWindow_getHeight(window);
  if (width <= 0 || height <= 0) return 10;
  WGPUSurfaceSourceAndroidNativeWindow source =
      WGPU_SURFACE_SOURCE_ANDROID_NATIVE_WINDOW_INIT;
  source.window = window;
  WGPUSurfaceDescriptor desc = WGPU_SURFACE_DESCRIPTOR_INIT;
  desc.nextInChain = &source.chain;
  return Run(&desc, width, height);
}
#endif
