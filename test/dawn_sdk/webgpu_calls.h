// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef TEST_DAWN_SDK_WEBGPU_CALLS_H
#define TEST_DAWN_SDK_WEBGPU_CALLS_H

#include <skity/c/skity_webgpu.h>

#ifdef SKITY_DAWN_PRIVATE_RUNTIME
#define WEBGPU(Name) SKITY_WEBGPU_PROC(Name)
#else
#define WEBGPU(Name) wgpu##Name
#endif

int TestPresenter(skity_context context, WGPUSurface surface, uint32_t width,
                  uint32_t height, float scale);

#endif  // TEST_DAWN_SDK_WEBGPU_CALLS_H
