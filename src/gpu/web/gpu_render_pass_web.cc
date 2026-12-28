// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "src/gpu/web/gpu_render_pass_web.hpp"

#include <algorithm>

#include "src/gpu/web/format_web.hpp"
#include "src/gpu/web/gpu_buffer_web.hpp"
#include "src/gpu/web/gpu_command_buffer_web.hpp"
#include "src/gpu/web/gpu_render_pipeline_web.hpp"
#include "src/gpu/web/gpu_sampler_web.hpp"
#include "src/gpu/web/gpu_texture_web.hpp"

namespace skity {

namespace {

struct BindGroupInfo {
  std::vector<WGPUBindGroupEntry> entries;
  std::vector<WGPUBindGroupEntry> cached_entries;
  std::vector<uint32_t> offsets;
  WGPUBindGroupLayout cached_layout = nullptr;
  std::unique_ptr<WGPUBindGroupImpl, decltype(&wgpuBindGroupRelease)> cached{
      nullptr, wgpuBindGroupRelease};

  void AddBuffer(uint32_t binding, const GPUBufferView& view) {
    WGPUBindGroupEntry entry = {};

    entry.binding = binding;
    entry.buffer = static_cast<GPUBufferWEB*>(view.buffer)->GetBuffer();
    entry.offset = view.offset;
    entry.size = view.range;

    entries.emplace_back(entry);
  }

  void AddBindGroup(const UniformBinding& binding) {
    AddBuffer(binding.binding, binding.buffer);
  }

  void AddBindGroup(const StorageBinding& binding) {
    AddBuffer(binding.binding, binding.buffer);
  }

  void AddBindGroup(const TextureBinding& binding) {
    WGPUBindGroupEntry entry = {};

    entry.binding = binding.binding;
    entry.textureView =
        static_cast<GPUTextureWEB*>(binding.texture.get())->GetTextureView();

    entries.emplace_back(entry);
  }

  void AddBindGroup(const SamplerBinding& binding) {
    WGPUBindGroupEntry entry = {};

    entry.binding = binding.binding;
    entry.sampler =
        static_cast<GPUSamplerWEB*>(binding.sampler.get())->GetSampler();

    entries.emplace_back(entry);
  }

  bool Bind(WGPUDevice device, WGPURenderPassEncoder pass,
            GPURenderPipelineWeb* pipeline, uint32_t group) {
    if (entries.empty()) return true;
    auto layout = pipeline->GetBindGroupLayout(group);
    if (!layout) return false;
    const bool dynamic = pipeline->UsesDynamicOffsets();
    offsets.clear();
    if (dynamic) {
      // WebGPU consumes offsets in ascending binding order.
      std::sort(
          entries.begin(), entries.end(),
          [](const auto& a, const auto& b) { return a.binding < b.binding; });
      for (auto& entry : entries) {
        if (entry.offset > UINT32_MAX) return false;
        offsets.push_back(static_cast<uint32_t>(entry.offset));
        entry.offset = 0;
      }
    }

    const bool reuse =
        dynamic && cached && layout == cached_layout &&
        std::equal(entries.begin(), entries.end(), cached_entries.begin(),
                   cached_entries.end(), [](const auto& a, const auto& b) {
                     return a.binding == b.binding && a.buffer == b.buffer &&
                            a.size == b.size;
                   });
    if (!reuse) {
      WGPUBindGroupDescriptor desc = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
      desc.layout = layout;
      desc.entryCount = entries.size();
      desc.entries = entries.data();
      cached.reset(wgpuDeviceCreateBindGroup(device, &desc));
      if (!cached) return false;
      cached_layout = dynamic ? layout : nullptr;
      if (dynamic) cached_entries = entries;
    }
    wgpuRenderPassEncoderSetBindGroup(pass, group, cached.get(), offsets.size(),
                                      offsets.data());
    return true;
  }
};

// Only retain the last group per index in this pass. The group owns the
// referenced buffers, so a recycled handle cannot produce a false cache hit.
struct BindGroupContext {
  std::vector<BindGroupInfo> groups;

  bool Bind(WGPUDevice device, WGPURenderPassEncoder pass,
            const Command* command) {
    for (auto& group : groups) group.entries.clear();
    for (const auto& binding : command->uniform_bindings) Add(binding);
    for (const auto& binding : command->storage_bindings) Add(binding);
    for (const auto& binding : command->texture_bindings) Add(binding);
    for (const auto& binding : command->sampler_bindings) Add(binding);
    auto* pipeline = static_cast<GPURenderPipelineWeb*>(command->pipeline);
    for (uint32_t i = 0; i < groups.size(); ++i) {
      if (!groups[i].Bind(device, pass, pipeline, i)) return false;
    }
    return true;
  }

 private:
  template <typename Binding>
  void Add(const Binding& binding) {
    if (groups.size() <= binding.group) groups.resize(binding.group + 1);
    groups[binding.group].AddBindGroup(binding);
  }
};

}  // namespace

GPURenderPassWEB::GPURenderPassWEB(const GPURenderPassDescriptor& desc,
                                   WGPUDevice device,
                                   std::shared_ptr<GPUCommandBufferWEB> command)
    : GPURenderPass(desc), device_(device), command_(std::move(command)) {}

GPURenderPassWEB::~GPURenderPassWEB() = default;

void GPURenderPassWEB::EncodeCommands(std::optional<GPUViewport> viewport,
                                      std::optional<GPUScissorRect> scissor) {
  if (!command_->IsRecording()) return;
  WGPURenderPassEncoder render_pass = BeginRenderPass();

  if (render_pass == nullptr) {
    command_->Abort();
    return;
  }

  auto target_width = GetDescriptor().GetTargetWidth();
  auto target_height = GetDescriptor().GetTargetHeight();

  GPUViewport v = viewport.value_or(GPUViewport{
      0,
      0,
      static_cast<float>(target_width),
      static_cast<float>(target_height),
      0,
      1,
  });
  GPUScissorRect s = scissor.value_or(GPUScissorRect{
      0,
      0,
      target_width,
      target_height,
  });

  wgpuRenderPassEncoderSetViewport(render_pass, v.x, v.y, v.width, v.height,
                                   v.min_depth, v.max_depth);
  wgpuRenderPassEncoderSetScissorRect(render_pass, s.x, s.y, s.width, s.height);

  BindGroupContext bindings;
  WGPURenderPipeline current_pipeline = nullptr;
  uint32_t stencil = 0;
  for (auto& command : GetCommands()) {
    if (!command->IsValid()) {
      continue;
    }

    const auto& rect = command->scissor_rect;
    if (s.x != rect.x || s.y != rect.y || s.width != rect.width ||
        s.height != rect.height) {
      s = rect;
      wgpuRenderPassEncoderSetScissorRect(render_pass, s.x, s.y, s.width,
                                          s.height);
    }

    auto pipeline = static_cast<GPURenderPipelineWeb*>(command->pipeline)
                        ->GetRenderPipeline();

    if (pipeline != current_pipeline) {
      current_pipeline = pipeline;
      wgpuRenderPassEncoderSetPipeline(render_pass, pipeline);
    }

    // setup vertex buffer
    wgpuRenderPassEncoderSetVertexBuffer(
        render_pass, 0,
        static_cast<GPUBufferWEB*>(command->vertex_buffer.buffer)->GetBuffer(),
        command->vertex_buffer.offset, command->vertex_buffer.range);

    if (command->IsInstanced()) {
      wgpuRenderPassEncoderSetVertexBuffer(
          render_pass, 1,
          static_cast<GPUBufferWEB*>(command->instance_buffer.buffer)
              ->GetBuffer(),
          command->instance_buffer.offset, command->instance_buffer.range);
    }

    // setup index buffer
    wgpuRenderPassEncoderSetIndexBuffer(
        render_pass,
        static_cast<GPUBufferWEB*>(command->index_buffer.buffer)->GetBuffer(),
        WGPUIndexFormat_Uint32, command->index_buffer.offset,
        command->index_buffer.range);

    // setup bind group
    if (!bindings.Bind(device_, render_pass, command)) {
      command_->Abort();
      break;
    }

    if (stencil != command->stencil_reference) {
      stencil = command->stencil_reference;
      wgpuRenderPassEncoderSetStencilReference(render_pass, stencil);
    }
    // draw
    wgpuRenderPassEncoderDrawIndexed(
        render_pass, command->index_count,
        command->instance_count == 0 ? 1 : command->instance_count, 0, 0, 0);
  }

  wgpuRenderPassEncoderEnd(render_pass);
  wgpuRenderPassEncoderRelease(render_pass);
}

WGPURenderPassEncoder GPURenderPassWEB::BeginRenderPass() {
  const auto& desc = GetDescriptor();
  if (!desc.color_attachment.texture) return nullptr;

  WGPURenderPassDescriptor desc_web = {};

  WGPURenderPassColorAttachment color_attachment = {};
  color_attachment.loadOp = ToWGPULoadOp(desc.color_attachment.load_op);
  color_attachment.storeOp = ToWGPUStoreOp(desc.color_attachment.store_op);
  color_attachment.depthSlice = WGPU_DEPTH_SLICE_UNDEFINED;
  color_attachment.clearValue = ToWGPUColor(desc.color_attachment.clear_value);

  color_attachment.view =
      static_cast<GPUTextureWEB*>(desc.color_attachment.texture.get())
          ->GetTextureView();

  if (desc.color_attachment.resolve_texture != nullptr) {
    color_attachment.resolveTarget =
        static_cast<GPUTextureWEB*>(desc.color_attachment.resolve_texture.get())
            ->GetTextureView();
  }

  desc_web.colorAttachmentCount = 1;
  desc_web.colorAttachments = &color_attachment;

  WGPURenderPassDepthStencilAttachment depth_stencil_attachment =
      WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;

  if (desc.depth_attachment.texture == nullptr &&
      desc.stencil_attachment.texture == nullptr) {
    desc_web.depthStencilAttachment = nullptr;
  } else {
    desc_web.depthStencilAttachment = &depth_stencil_attachment;

    if (desc.stencil_attachment.texture != nullptr) {
      depth_stencil_attachment.stencilLoadOp =
          ToWGPULoadOp(desc.stencil_attachment.load_op);
      depth_stencil_attachment.stencilStoreOp =
          ToWGPUStoreOp(desc.stencil_attachment.store_op);
      depth_stencil_attachment.stencilReadOnly = WGPU_FALSE;
      depth_stencil_attachment.stencilClearValue =
          desc.stencil_attachment.clear_value;
      depth_stencil_attachment.view =
          static_cast<GPUTextureWEB*>(desc.stencil_attachment.texture.get())
              ->GetTextureView();
    } else {
      depth_stencil_attachment.stencilLoadOp = WGPULoadOp_Undefined;
      depth_stencil_attachment.stencilStoreOp = WGPUStoreOp_Undefined;
    }

    if (desc.depth_attachment.texture != nullptr) {
      depth_stencil_attachment.depthLoadOp =
          ToWGPULoadOp(desc.depth_attachment.load_op);
      depth_stencil_attachment.depthStoreOp =
          ToWGPUStoreOp(desc.depth_attachment.store_op);
      depth_stencil_attachment.depthReadOnly = false;
      depth_stencil_attachment.depthClearValue =
          desc.depth_attachment.clear_value;
      depth_stencil_attachment.view =
          static_cast<GPUTextureWEB*>(desc.depth_attachment.texture.get())
              ->GetTextureView();
    } else {
      depth_stencil_attachment.depthClearValue = 0.0f;
      depth_stencil_attachment.depthLoadOp = WGPULoadOp_Undefined;
      depth_stencil_attachment.depthStoreOp = WGPUStoreOp_Undefined;
    }
  }

  if (!color_attachment.view ||
      (desc.color_attachment.resolve_texture &&
       !color_attachment.resolveTarget) ||
      (desc_web.depthStencilAttachment && !depth_stencil_attachment.view)) {
    return nullptr;
  }
  auto render_pass =
      wgpuCommandEncoderBeginRenderPass(command_->GetEncoder(), &desc_web);

  if (render_pass && !desc.label.empty()) {
    wgpuRenderPassEncoderSetLabel(render_pass, WGPUStringView{
                                                   desc.label.c_str(),
                                                   desc.label.size(),
                                               });
  }

  return render_pass;
}

}  // namespace skity
