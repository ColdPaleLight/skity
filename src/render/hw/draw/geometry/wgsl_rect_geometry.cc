// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "src/render/hw/draw/geometry/wgsl_rect_geometry.hpp"

#include <cstddef>

#include "src/render/hw/draw/wgx_utils.hpp"
#include "src/render/hw/hw_draw.hpp"
#include "src/render/hw/hw_stage_buffer.hpp"
#include "src/tracing.hpp"

namespace skity {

static_assert(sizeof(Rect) == 4 * sizeof(float));
static_assert(sizeof(WGSLRectGeometry::GPUInstance) == 60);

WGSLRectGeometry::WGSLRectGeometry(const std::vector<Instance>& instances)
    : HWWGSLGeometry(Flags::kSnippet), instances_(instances) {}

std::vector<GPUVertexBufferLayout> WGSLRectGeometry::GetBufferLayout() {
  return {
      {sizeof(Vec4),
       GPUVertexStepMode::kVertex,
       {{GPUVertexFormat::kFloat32x4, 0, 0}}},
      {sizeof(GPUInstance),
       GPUVertexStepMode::kInstance,
       {{GPUVertexFormat::kFloat32x4, offsetof(GPUInstance, rect), 1},
        {GPUVertexFormat::kFloat32x4, offsetof(GPUInstance, transform0), 2},
        {GPUVertexFormat::kFloat32x3, offsetof(GPUInstance, transform1_and_z),
         3},
        {GPUVertexFormat::kFloat32x4, offsetof(GPUInstance, color), 4}}},
  };
}

void WGSLRectGeometry::WriteVSFunctionsAndStructs(std::stringstream& ss) const {
  ss << CommonVertexWGSL();
  ss << CommonVertexWithDepthWGSL();
}

void WGSLRectGeometry::WriteVSUniforms(std::stringstream& ss) const {
  ss << "@group(0) @binding(0) var<uniform> common_slot: CommonSlot;\n";
}

void WGSLRectGeometry::WriteVSInput(std::stringstream& ss) const {
  ss << R"(
struct VSInput {
  @location(0) corner: vec4<f32>,
  @location(1) rect: vec4<f32>,
  @location(2) transform0: vec4<f32>,
  @location(3) transform1_and_z: vec3<f32>,
  @location(4) color: vec4<f32>,
};
)";
}

void WGSLRectGeometry::WriteVSMain(std::stringstream& ss) const {
  ss << R"(
  local_pos = input.corner.xy * input.rect.xy +
              input.corner.zw * input.rect.zw;
  var rect_slot: CommonSlot = common_slot;
  rect_slot.userTransform = mat4x4<f32>(
      vec4<f32>(input.transform0.xy, 0.0, 0.0),
      vec4<f32>(input.transform0.zw, 0.0, 0.0),
      vec4<f32>(0.0, 0.0, 1.0, 0.0),
      vec4<f32>(input.transform1_and_z.xy, 0.0, 1.0));
  output.pos = get_vertex_position_with_depth(
      local_pos, input.transform1_and_z.z, rect_slot);
)";
}

void WGSLRectGeometry::PrepareCMD(Command* cmd, HWDrawContext* context,
                                  const Matrix& transform, float clip_depth,
                                  Command*) {
  SKITY_TRACE_EVENT(WGSLRectGeometry_PrepareCMD);

  if (instances_.empty() || !UploadCommonInfo(cmd, context, transform, clip_depth)) {
    return;
  }

  cmd->vertex_buffer = context->static_buffer->GetUnitQuadVertexBufferView();
  cmd->index_buffer = context->static_buffer->GetUnitQuadIndexBufferView();
  cmd->index_count = cmd->index_buffer.range / sizeof(uint32_t);

  auto* stage_buffer = context->stageBuffer;
  stage_buffer->BeginWritingInstance(instances_.size() * sizeof(GPUInstance),
                                     alignof(GPUInstance));
  for (const auto& instance : instances_) {
    const float z =
        instance.raw_depth > 0
            ? HWDraw::NormalizeDrawDepth(instance.raw_depth,
                                         context->total_clip_depth)
            : clip_depth;
    stage_buffer->AppendInstance<GPUInstance>(
        instance.rect, instance.transform0,
        Vec3{instance.transform1.x, instance.transform1.y, z}, instance.color);
  }
  cmd->instance_buffer = stage_buffer->EndWritingInstance();
  cmd->instance_count = cmd->instance_buffer.range / sizeof(GPUInstance);
}

}  // namespace skity
