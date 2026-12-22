// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SRC_RENDER_HW_DRAW_GEOMETRY_WGSL_RECT_GEOMETRY_HPP
#define SRC_RENDER_HW_DRAW_GEOMETRY_WGSL_RECT_GEOMETRY_HPP

#include <cstdint>
#include <skity/geometry/rect.hpp>
#include <skity/geometry/vector.hpp>
#include <vector>

#include "src/render/hw/draw/hw_wgsl_geometry.hpp"

namespace skity {

class WGSLRectGeometry : public HWWGSLGeometry {
 public:
  struct Instance {
    Rect rect;  // Read by the vertex shader as four floats in LTRB order.
    Vec4 transform0;
    Vec2 transform1;
    Vec4 color;
    uint32_t raw_depth = 0;
  };

  struct GPUInstance {
    Rect rect;
    Vec4 transform0;
    Vec3 transform1_and_z;
    Vec4 color;
  };

  explicit WGSLRectGeometry(const std::vector<Instance>& instances);

  static std::vector<GPUVertexBufferLayout> GetBufferLayout();

  HWFunctionBaseKey GetMainKey() const override {
    return HWGeometryKeyType::kRect;
  }

  void WriteVSFunctionsAndStructs(std::stringstream& ss) const override;
  void WriteVSUniforms(std::stringstream& ss) const override;
  void WriteVSInput(std::stringstream& ss) const override;
  void WriteVSMain(std::stringstream& ss) const override;

  void PrepareCMD(Command* cmd, HWDrawContext* context, const Matrix& transform,
                  float clip_depth, Command* stencil_cmd) override;

 private:
  const std::vector<Instance>& instances_;
};

}  // namespace skity

#endif  // SRC_RENDER_HW_DRAW_GEOMETRY_WGSL_RECT_GEOMETRY_HPP
