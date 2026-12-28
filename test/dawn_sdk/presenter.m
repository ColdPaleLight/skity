// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#import <QuartzCore/CAMetalLayer.h>

#include "webgpu_calls.h"

int TestMetalLayer(WGPUInstance instance, skity_context context) {
  @autoreleasepool {
    CAMetalLayer* layer = [CAMetalLayer layer];
    layer.frame = CGRectMake(0, 0, 64, 48);
    WGPUSurfaceSourceMetalLayer source = WGPU_SURFACE_SOURCE_METAL_LAYER_INIT;
    source.layer = (__bridge void*)layer;
    WGPUSurfaceDescriptor desc = WGPU_SURFACE_DESCRIPTOR_INIT;
    desc.nextInChain = &source.chain;
    WGPUSurface surface = WEBGPU(InstanceCreateSurface)(instance, &desc);
    if (!surface) return 10;
    int result = TestPresenter(context, surface, 64, 48, 2);
    WEBGPU(SurfaceRelease)(surface);
    return result;
  }
}
