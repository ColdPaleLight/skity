// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "src/render/text/text_transform.hpp"

#include "src/logging.hpp"

namespace skity {

void Matrix22::QRDecompose(Matrix22* q, Matrix22* r) const {
  const float& a = scale_x_;
  const float& b = skew_y_;
  float alpha = sqrt(a * a + b * b);
  if (FloatNearlyZero(alpha)) {
    q->scale_x_ = 1.f;
    q->skew_x_ = 0.f;
    q->skew_y_ = 0.f;
    q->scale_y_ = 1.f;
  } else {
    if (a >= 0) alpha = -alpha;
    float rr = 0.5 * (1 - a / alpha);
    float sr = (b / (2 * alpha));

    // Matrix H
    q->scale_x_ = 2 * rr - 1;
    q->skew_x_ = -2 * sr;
    q->skew_y_ = -q->skew_x_;
    q->scale_y_ = q->scale_x_;
  }

  *r = *q * (*this);
}

void Matrix22::MapPoints(Vec2* dst, const Vec2* src, int count) const {
  for (int i = 0; i < count; ++i) {
    dst[i] = (*this) * src[i];
  }
}

Matrix CalcTextTransform(const Matrix& canvas_transform,
                         const Matrix& text_transform) {
  // Only support linear text transforms for now
  if (canvas_transform.GetScaleX() == text_transform.GetScaleX() &&
      canvas_transform.GetScaleY() == text_transform.GetScaleY() &&
      canvas_transform.GetSkewX() == text_transform.GetSkewX() &&
      canvas_transform.GetSkewY() == text_transform.GetSkewY()) {
    const Vec2 origin{0, 0};
    Vec2 dst_canvas{0, 0};
    Vec2 dst_text{0, 0};
    canvas_transform.MapPoints(&dst_canvas, &origin, 1);
    text_transform.MapPoints(&dst_text, &origin, 1);
    return Matrix::Translate(dst_text.x - dst_canvas.x,
                             dst_text.y - dst_canvas.y);
  }

  // TODO(jingle) Add debug check to detect general transforms
  DEBUG_CHECK(false);
  return Matrix{};
}

Matrix CalcTextSDFTransform(const Matrix& transform, float scale) {
  return transform * Matrix::Scale(1.f / scale, 1.f / scale);
}

}  // namespace skity
