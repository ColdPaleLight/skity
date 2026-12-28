// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#define GLFW_INCLUDE_NONE
#define GLFW_EXPOSE_NATIVE_COCOA
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>
#include <QuartzCore/CAMetalLayer.h>
#include <webgpu/webgpu.h>

namespace skity::example {

WGPUSurface CreateDawnSurface(WGPUInstance instance, GLFWwindow* window) {
  NSWindow* native = glfwGetCocoaWindow(window);
  CAMetalLayer* layer = [CAMetalLayer layer];
  layer.contentsScale = native.backingScaleFactor;
  layer.frame = native.contentView.bounds;
  layer.autoresizingMask = kCALayerWidthSizable | kCALayerHeightSizable;
  native.contentView.layer = layer;
  native.contentView.wantsLayer = YES;
  WGPUSurfaceSourceMetalLayer source = WGPU_SURFACE_SOURCE_METAL_LAYER_INIT;
  source.layer = (__bridge void*)layer;
  WGPUSurfaceDescriptor desc = WGPU_SURFACE_DESCRIPTOR_INIT;
  desc.nextInChain = &source.chain;
  return wgpuInstanceCreateSurface(instance, &desc);
}

}  // namespace skity::example
