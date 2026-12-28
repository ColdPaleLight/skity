// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MODULE_CAPI_INCLUDE_SKITY_C_SKITY_WEBGPU_H
#define MODULE_CAPI_INCLUDE_SKITY_C_SKITY_WEBGPU_H

#include <skity/c/skity_context.h>
#include <skity/c/skity_presenter.h>
#include <skity/c/skity_surface.h>
#include <skity/c/skity_texture.h>
#include <webgpu/webgpu.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Resolve a WebGPU entry point from the same Dawn runtime as Skity. With
 * SKITY_DAWN_PRIVATE_RUNTIME (unified iOS SDK), use SKITY_WEBGPU_PROC(Name)
 * for every WebGPU call, e.g. SKITY_WEBGPU_PROC(CreateInstance)(&desc).
 * Cache frequently used functions. An unknown name returns a null pointer. */
SKITY_C_API WGPUProc skity_webgpu_get_proc_address(const char* name);
#define SKITY_WEBGPU_PROC(Name) \
  ((WGPUProc##Name)skity_webgpu_get_proc_address("wgpu" #Name))

/** Available with SKITY_DAWN_BACKEND. Supply the device's default queue.
 * The host processes instance events. Destroy surfaces
 * and textures before the context. All handles must use the same Dawn build. */
SKITY_C_API skity_result skity_context_create_webgpu(
    WGPUDevice device, WGPUQueue queue, skity_context* out_context);

/** Read a premultiplied CopySrc texture after flushing draws. A null rect
 * selects the full texture. A zero future rejects the request. Otherwise
 * pump instance events or wait for the future. Keep userdata valid until the
 * callback runs, including cancellation. Destroy the returned pixmap with
 * skity_pixmap_destroy. A null result indicates failure or cancellation. */
typedef void (*skity_webgpu_read_callback)(skity_pixmap pixels, void* userdata);
SKITY_C_API WGPUFuture skity_webgpu_read_pixels_async(
    WGPUDevice device, WGPUTexture texture, const skity_rect* rect,
    skity_webgpu_read_callback callback, void* userdata);

/** Chain to skity_presenter_create_info with
 * SKITY_STRUCTURE_TYPE_PRESENTER_CREATE_INFO_WEBGPU. The presenter retains
 * and exclusively configures the WGPUSurface. The native window or layer
 * must outlive the presenter. Flush each frame before presenting it. */
typedef struct skity_presenter_create_info_webgpu {
  skity_structure_type s_type;
  const void* p_next;
  WGPUSurface surface;
} skity_presenter_create_info_webgpu;

/** Chain to skity_surface_create_info with
 * SKITY_STRUCTURE_TYPE_SURFACE_CREATE_INFO_WEBGPU. Skity retains the
 * single-sample RGBA8Unorm or BGRA8Unorm render attachment. */
typedef struct skity_surface_create_info_webgpu {
  skity_structure_type s_type;
  const void* p_next;
  WGPUTexture texture;
} skity_surface_create_info_webgpu;

/** Chain to skity_backend_texture_info with
 * SKITY_STRUCTURE_TYPE_BACKEND_TEXTURE_INFO_WEBGPU. The texture must allow
 * TextureBinding. The release callback runs when Skity drops its reference. */
typedef struct skity_backend_texture_info_webgpu {
  skity_structure_type s_type;
  const void* p_next;
  WGPUTexture texture;
} skity_backend_texture_info_webgpu;

#ifdef __cplusplus
}
#endif

#endif  // MODULE_CAPI_INCLUDE_SKITY_C_SKITY_WEBGPU_H
