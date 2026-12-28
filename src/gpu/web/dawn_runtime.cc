// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include <webgpu/webgpu.h>

// Pull the public WebGPU procedure table from the static Dawn distribution.
// The runtime exports only wgpu* symbols, including wgpuGetProcAddress.
namespace {
__attribute__((used)) const auto kDawnProcTable = &wgpuGetProcAddress;
}  // namespace
