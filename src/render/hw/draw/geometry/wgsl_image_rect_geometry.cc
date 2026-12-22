// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "src/render/hw/draw/geometry/wgsl_image_rect_geometry.hpp"

#include <cstddef>

#include "src/render/hw/draw/wgx_utils.hpp"
#include "src/render/hw/hw_draw.hpp"
#include "src/render/hw/hw_stage_buffer.hpp"
#include "src/tracing.hpp"

namespace skity {

static_assert(sizeof(Rect) == 4 * sizeof(float));
static_assert(sizeof(WGSLImageRectGeometry::GPUInstance) == 76);

WGSLImageRectGeometry::WGSLImageRectGeometry(const ImageRectGeometryData& data)
    : HWWGSLGeometry(Flags::kSnippet | Flags::kAffectsFragment |
                     Flags::kAffectsFragmentColor),
      data_(data) {}

std::vector<GPUVertexBufferLayout> WGSLImageRectGeometry::GetBufferLayout() {
  return {
      {sizeof(Vec4),
       GPUVertexStepMode::kVertex,
       {{GPUVertexFormat::kFloat32x4, 0, 0}}},
      {sizeof(GPUInstance),
       GPUVertexStepMode::kInstance,
       {{GPUVertexFormat::kFloat32x4, offsetof(GPUInstance, dst_rect), 1},
        {GPUVertexFormat::kFloat32x4, offsetof(GPUInstance, uv_rect), 2},
        {GPUVertexFormat::kFloat32x4, offsetof(GPUInstance, transform0), 3},
        {GPUVertexFormat::kFloat32x3, offsetof(GPUInstance, transform1_and_z),
         4},
        {GPUVertexFormat::kFloat32x4, offsetof(GPUInstance, params), 5}}},
  };
}

void WGSLImageRectGeometry::WriteVSFunctionsAndStructs(
    std::stringstream& ss) const {
  ss << CommonVertexWGSL();
  ss << CommonVertexWithDepthWGSL();
}

void WGSLImageRectGeometry::WriteVSUniforms(std::stringstream& ss) const {
  ss << "@group(0) @binding(0) var<uniform> common_slot: CommonSlot;\n";
}

void WGSLImageRectGeometry::WriteVSInput(std::stringstream& ss) const {
  ss << R"(
struct VSInput {
  @location(0) corner: vec4<f32>,
  @location(1) dst_rect: vec4<f32>,
  @location(2) uv_rect: vec4<f32>,
  @location(3) transform0: vec4<f32>,
  @location(4) transform1_and_z: vec3<f32>,
  @location(5) params: vec4<f32>,
};
)";
}

void WGSLImageRectGeometry::WriteVSMain(std::stringstream& ss) const {
  ss << R"(
  local_pos = input.corner.xy * input.dst_rect.xy +
              input.corner.zw * input.dst_rect.zw;
  let uv: vec2<f32> = input.corner.xy * input.uv_rect.xy +
                      input.corner.zw * input.uv_rect.zw;
  var rect_slot: CommonSlot = common_slot;
  rect_slot.userTransform = mat4x4<f32>(
      vec4<f32>(input.transform0.xy, 0.0, 0.0),
      vec4<f32>(input.transform0.zw, 0.0, 0.0),
      vec4<f32>(0.0, 0.0, 1.0, 0.0),
      vec4<f32>(input.transform1_and_z.xy, 0.0, 1.0));
  output.pos = get_vertex_position_with_depth(
      local_pos, input.transform1_and_z.z, rect_slot);
  output.v_tex_index = i32(round(input.params.x));
  output.v_uv = uv;
  output.v_alpha = input.params.y;
  output.v_is_unpremul = input.params.z;
)";
}

std::optional<std::vector<std::string>> WGSLImageRectGeometry::GetVarings()
    const {
  return std::vector<std::string>{
      "@interpolate(flat) v_tex_index: i32",
      "v_uv: vec2<f32>",
      "@interpolate(flat) v_alpha: f32",
      "@interpolate(flat) v_is_unpremul: f32",
  };
}

void WGSLImageRectGeometry::WriteFSFunctionsAndStructs(
    std::stringstream& ss) const {
  ss << R"(
fn sample_image_rect_tex(tex_index: i32, uv: vec2<f32>) -> vec4<f32> {
  if tex_index == 0 {
    return textureSampleLevel(uImageTex0, uImageSampler, uv, 0.0);
  } else if tex_index == 1 {
    return textureSampleLevel(uImageTex1, uImageSampler, uv, 0.0);
  } else if tex_index == 2 {
    return textureSampleLevel(uImageTex2, uImageSampler, uv, 0.0);
  } else if tex_index == 3 {
    return textureSampleLevel(uImageTex3, uImageSampler, uv, 0.0);
  } else {
    return textureSampleLevel(uImageTex0, uImageSampler, uv, 0.0);
  }
}
)";
}

void WGSLImageRectGeometry::WriteFSUniforms(std::stringstream& ss) const {
  ss << R"(
@group(3) @binding(0) var uImageSampler: sampler;
@group(3) @binding(1) var uImageTex0: texture_2d<f32>;
@group(3) @binding(2) var uImageTex1: texture_2d<f32>;
@group(3) @binding(3) var uImageTex2: texture_2d<f32>;
@group(3) @binding(4) var uImageTex3: texture_2d<f32>;
)";
}

void WGSLImageRectGeometry::WriteFSColor(std::stringstream& ss) const {
  ss << R"(
  color = sample_image_rect_tex(input.v_tex_index, input.v_uv);
  if input.v_is_unpremul > 0.5 {
    color = vec4<f32>(color.rgb * color.a, color.a);
  }
  color *= input.v_alpha;
)";
}

void WGSLImageRectGeometry::PrepareCMD(Command* cmd, HWDrawContext* context,
                                       const Matrix& transform,
                                       float clip_depth, Command*) {
  SKITY_TRACE_EVENT(WGSLImageRectGeometry_PrepareCMD);

  if (cmd == nullptr || cmd->pipeline == nullptr || data_.instances.empty() ||
      data_.textures[0] == nullptr || data_.sampler == nullptr) {
    return;
  }

  if (!UploadCommonInfo(cmd, context, transform, clip_depth)) {
    return;
  }

  cmd->vertex_buffer = context->static_buffer->GetUnitQuadVertexBufferView();
  cmd->index_buffer = context->static_buffer->GetUnitQuadIndexBufferView();
  cmd->index_count = cmd->index_buffer.range / sizeof(uint32_t);

  auto* stage_buffer = context->stageBuffer;
  stage_buffer->BeginWritingInstance(
      data_.instances.size() * sizeof(GPUInstance), alignof(GPUInstance));
  for (const auto& inst : data_.instances) {
    const float z = inst.raw_depth > 0
                        ? HWDraw::NormalizeDrawDepth(inst.raw_depth,
                                                     context->total_clip_depth)
                        : clip_depth;
    stage_buffer->AppendInstance<GPUInstance>(
        inst.dst_rect, inst.uv_rect, inst.transform0,
        Vec3{inst.transform1.x, inst.transform1.y, z},
        Vec4{static_cast<float>(inst.tex_slot), inst.alpha, inst.is_unpremul,
             0.f});
  }
  cmd->instance_buffer = stage_buffer->EndWritingInstance();
  cmd->instance_count = cmd->instance_buffer.range / sizeof(GPUInstance);

  auto* geometry_group = cmd->pipeline->GetBindingGroup(3);
  if (geometry_group == nullptr) {
    return;
  }

  auto* sampler_entry = geometry_group->GetEntry(0);
  if (sampler_entry == nullptr ||
      sampler_entry->type != wgx::BindingType::kSampler) {
    return;
  }
  UploadBindGroup(geometry_group->group, sampler_entry, cmd, data_.sampler);

  std::shared_ptr<GPUTexture> last_texture;
  for (size_t i = 0; i < data_.textures.size(); ++i) {
    auto* texture_entry = geometry_group->GetEntry(i + 1);
    if (texture_entry == nullptr ||
        texture_entry->type != wgx::BindingType::kTexture) {
      return;
    }
    if (data_.textures[i] != nullptr) {
      last_texture = data_.textures[i];
    }
    if (last_texture == nullptr) {
      return;
    }
    UploadBindGroup(geometry_group->group, texture_entry, cmd, last_texture);
  }
}

}  // namespace skity
