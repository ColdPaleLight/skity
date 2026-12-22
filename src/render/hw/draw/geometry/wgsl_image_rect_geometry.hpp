// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SRC_RENDER_HW_DRAW_GEOMETRY_WGSL_IMAGE_RECT_GEOMETRY_HPP
#define SRC_RENDER_HW_DRAW_GEOMETRY_WGSL_IMAGE_RECT_GEOMETRY_HPP

#include <array>
#include <cstdint>
#include <memory>
#include <skity/geometry/rect.hpp>
#include <skity/geometry/vector.hpp>
#include <vector>

#include "src/gpu/gpu_sampler.hpp"
#include "src/gpu/gpu_texture.hpp"
#include "src/render/hw/draw/hw_wgsl_geometry.hpp"

namespace skity {

struct ImageRectGeometryData {
  using BatchedTexture = std::array<std::shared_ptr<GPUTexture>, 4>;

  struct Instance {
    Rect dst_rect = Rect::MakeEmpty();
    Rect uv_rect = Rect::MakeEmpty();
    Vec4 transform0{};
    Vec2 transform1{};
    uint32_t tex_slot = 0;
    float alpha = 1.f;
    float is_unpremul = 0.f;
    uint32_t raw_depth = 0;
  };

  BatchedTexture textures{};
  std::shared_ptr<GPUSampler> sampler;
  std::vector<Instance> instances{};
};

class WGSLImageRectGeometry : public HWWGSLGeometry {
 public:
  struct GPUInstance {
    Rect dst_rect;
    Rect uv_rect;
    Vec4 transform0;
    Vec3 transform1_and_z;
    Vec4 params;  // tex_slot, alpha, is_unpremul, reserved
  };

  // The owner must keep data alive and unchanged for this geometry's lifetime.
  explicit WGSLImageRectGeometry(const ImageRectGeometryData& data);
  explicit WGSLImageRectGeometry(const ImageRectGeometryData&&) = delete;

  ~WGSLImageRectGeometry() override = default;

  static std::vector<GPUVertexBufferLayout> GetBufferLayout();

  HWFunctionBaseKey GetMainKey() const override {
    return HWGeometryKeyType::kImageRect;
  }

  HWFunctionBaseKey GetFSSubKey() const override {
    return HWGeometryFSKeyType::kImageRect;
  }

  void WriteVSFunctionsAndStructs(std::stringstream& ss) const override;
  void WriteVSUniforms(std::stringstream& ss) const override;
  void WriteVSInput(std::stringstream& ss) const override;
  void WriteVSMain(std::stringstream& ss) const override;

  std::optional<std::vector<std::string>> GetVarings() const override;

  void WriteFSFunctionsAndStructs(std::stringstream& ss) const override;
  void WriteFSUniforms(std::stringstream& ss) const override;
  void WriteFSColor(std::stringstream& ss) const override;

  void PrepareCMD(Command* cmd, HWDrawContext* context, const Matrix& transform,
                  float clip_depth, Command* stencil_cmd) override;

 private:
  const ImageRectGeometryData& data_;
};

}  // namespace skity

#endif  // SRC_RENDER_HW_DRAW_GEOMETRY_WGSL_IMAGE_RECT_GEOMETRY_HPP
