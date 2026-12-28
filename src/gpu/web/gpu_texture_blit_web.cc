// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "src/gpu/web/gpu_device_web.hpp"

namespace skity {
namespace {

// Use a single triangle for both mip reduction and the final copy to a
// render-only surface. Each view is restricted to exactly one mip level.
constexpr char kBlitWGSL[] = R"(
struct Vertex {
  @builtin(position) position: vec4f,
  @location(0) uv: vec2f,
}
@vertex fn vs(@builtin(vertex_index) i: u32) -> Vertex {
  let uv = vec2f(f32((i << 1u) & 2u), f32(i & 2u));
  return Vertex(vec4f(uv * vec2f(2, -2) + vec2f(-1, 1), 0, 1), uv);
}
@group(0) @binding(0) var src: texture_2d<f32>;
@group(0) @binding(1) var linear_sampler: sampler;
@fragment fn fs(input: Vertex) -> @location(0) vec4f {
  return textureSampleLevel(src, linear_sampler, input.uv, 0.0);
}
)";

WGPURenderPipeline CreateBlitPipeline(WGPUDevice device,
                                      WGPUTextureFormat format) {
  WGPUShaderSourceWGSL shader = WGPU_SHADER_SOURCE_WGSL_INIT;
  shader.code = WGPUStringView{kBlitWGSL, sizeof(kBlitWGSL) - 1};
  WGPUShaderModuleDescriptor module_desc{};
  module_desc.nextInChain = &shader.chain;
  auto module = wgpuDeviceCreateShaderModule(device, &module_desc);
  if (!module) {
    return nullptr;
  }
  WGPUColorTargetState target{};
  target.format = format;
  target.writeMask = WGPUColorWriteMask_All;
  WGPUFragmentState fragment{};
  fragment.module = module;
  fragment.entryPoint = WGPUStringView{"fs", 2};
  fragment.targetCount = 1;
  fragment.targets = &target;
  WGPURenderPipelineDescriptor desc{};
  desc.vertex.module = module;
  desc.vertex.entryPoint = WGPUStringView{"vs", 2};
  desc.fragment = &fragment;
  desc.primitive.topology = WGPUPrimitiveTopology_TriangleList;
  desc.primitive.frontFace = WGPUFrontFace_CCW;
  desc.primitive.cullMode = WGPUCullMode_None;
  desc.multisample.count = 1;
  desc.multisample.mask = ~0u;
  auto pipeline = wgpuDeviceCreateRenderPipeline(device, &desc);
  wgpuShaderModuleRelease(module);
  return pipeline;
}

WGPUTextureView LevelView(WGPUTexture texture, uint32_t level,
                          WGPUTextureUsage usage) {
  WGPUTextureViewDescriptor desc{};
  desc.dimension = WGPUTextureViewDimension_2D;
  desc.format = wgpuTextureGetFormat(texture);
  desc.aspect = WGPUTextureAspect_All;
  desc.baseMipLevel = level;
  desc.mipLevelCount = 1;
  desc.arrayLayerCount = 1;
  desc.usage = usage;
  return wgpuTextureCreateView(texture, &desc);
}

}  // namespace

GPUDeviceWEB::~GPUDeviceWEB() {
  for (auto& item : blit_pipelines_) {
    if (item.second) wgpuRenderPipelineRelease(item.second);
  }
  if (blit_sampler_) wgpuSamplerRelease(blit_sampler_);
}

bool GPUDeviceWEB::BlitTexture(WGPUCommandEncoder encoder, WGPUTexture src,
                               uint32_t src_level, WGPUTexture dst,
                               uint32_t dst_level) {
  auto format = wgpuTextureGetFormat(dst);
  auto& pipeline = blit_pipelines_[format];
  if (!pipeline) {
    pipeline = CreateBlitPipeline(device_, format);
  }
  if (!blit_sampler_) {
    WGPUSamplerDescriptor desc = WGPU_SAMPLER_DESCRIPTOR_INIT;
    desc.minFilter = desc.magFilter = WGPUFilterMode_Linear;
    blit_sampler_ = wgpuDeviceCreateSampler(device_, &desc);
  }
  if (!pipeline || !blit_sampler_) {
    return false;
  }

  using View =
      std::unique_ptr<WGPUTextureViewImpl, decltype(&wgpuTextureViewRelease)>;
  View source(LevelView(src, src_level, WGPUTextureUsage_TextureBinding),
              wgpuTextureViewRelease);
  View target(LevelView(dst, dst_level, WGPUTextureUsage_RenderAttachment),
              wgpuTextureViewRelease);
  if (!source || !target) {
    return false;
  }
  WGPUBindGroupEntry entries[2]{};
  entries[0].textureView = source.get();
  entries[1].binding = 1;
  entries[1].sampler = blit_sampler_;
  WGPUBindGroupDescriptor group_desc{};
  group_desc.layout = wgpuRenderPipelineGetBindGroupLayout(pipeline, 0);
  if (!group_desc.layout) {
    return false;
  }
  group_desc.entryCount = 2;
  group_desc.entries = entries;
  auto group = wgpuDeviceCreateBindGroup(device_, &group_desc);
  wgpuBindGroupLayoutRelease(group_desc.layout);
  if (!group) {
    return false;
  }

  WGPURenderPassColorAttachment color{};
  color.depthSlice = WGPU_DEPTH_SLICE_UNDEFINED;
  color.view = target.get();
  color.loadOp = WGPULoadOp_Clear;
  color.storeOp = WGPUStoreOp_Store;
  WGPURenderPassDescriptor desc{};
  desc.colorAttachmentCount = 1;
  desc.colorAttachments = &color;
  auto pass = wgpuCommandEncoderBeginRenderPass(encoder, &desc);
  if (pass) {
    wgpuRenderPassEncoderSetPipeline(pass, pipeline);
    wgpuRenderPassEncoderSetBindGroup(pass, 0, group, 0, nullptr);
    wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
    wgpuRenderPassEncoderEnd(pass);
    wgpuRenderPassEncoderRelease(pass);
  }
  wgpuBindGroupRelease(group);
  return pass != nullptr;
}

}  // namespace skity
