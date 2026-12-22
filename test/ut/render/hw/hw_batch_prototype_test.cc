// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

#include <skity/effect/shader.hpp>
#include <skity/graphic/image.hpp>
#include <skity/graphic/paint.hpp>
#include <skity/graphic/path.hpp>
#include <skity/io/pixmap.hpp>
#include <skity/render/canvas.hpp>
#include <skity/text/font.hpp>
#include <skity/text/text_blob.hpp>
#include <skity/text/typeface.hpp>

#include "test/ut/gpu/fake_gpu_context.hpp"

namespace skity::test {

namespace {

std::shared_ptr<Image> MakeSolidOpaqueImage(uint32_t width, uint32_t height,
                                            uint8_t r, uint8_t g, uint8_t b) {
  auto pixmap = std::make_shared<Pixmap>(width, height, AlphaType::kOpaque_AlphaType,
                                         ColorType::kRGBA);
  auto* pixels = static_cast<uint8_t*>(pixmap->WritableAddr());
  for (uint32_t i = 0; i < width * height; ++i) {
    pixels[i * 4 + 0] = r;
    pixels[i * 4 + 1] = g;
    pixels[i * 4 + 2] = b;
    pixels[i * 4 + 3] = 255;
  }
  return Image::MakeImage(std::move(pixmap));
}

Path MakeFivePointStar(float cx, float cy, float outer_r, float inner_r) {
  Path path;
  constexpr float kPi = 3.14159265358979323846f;
  for (int i = 0; i < 10; ++i) {
    const float angle = -kPi / 2.f + static_cast<float>(i) * (kPi / 5.f);
    const float r = (i % 2 == 0) ? outer_r : inner_r;
    const float x = cx + std::cos(angle) * r;
    const float y = cy + std::sin(angle) * r;
    if (i == 0) {
      path.MoveTo(x, y);
    } else {
      path.LineTo(x, y);
    }
  }
  path.Close();
  return path;
}

std::unique_ptr<GPUSurface> CreateFakeSurface(FakeGPUContext& context,
                                              uint32_t width, uint32_t height) {
  GPUSurfaceDescriptor desc{};
  desc.width = width;
  desc.height = height;
  desc.content_scale = 1.f;
  desc.sample_count = 1;
  return context.CreateSurface(&desc);
}

}  // namespace

TEST(HWBatchPrototypeTest, CornerAntiBloatMergesAcrossCenterObstacle) {
  FakeGPUContext context;
  ASSERT_TRUE(context.Init());
  context.SetEnableSimpleShapePipeline(true);
  auto surface = CreateFakeSurface(context, 256, 256);
  ASSERT_TRUE(surface);

  auto* canvas = surface->LockCanvas(true);
  ASSERT_TRUE(canvas);

  Paint red_alpha;
  red_alpha.SetColor(ColorSetARGB(128, 255, 0, 0));
  red_alpha.SetAntiAlias(false);

  Paint blue_alpha;
  blue_alpha.SetColor(ColorSetARGB(128, 0, 0, 255));
  blue_alpha.SetAntiAlias(true);

  canvas->DrawRect(Rect::MakeLTRB(0, 0, 20, 20), red_alpha);
  canvas->DrawRect(Rect::MakeLTRB(180, 180, 200, 200), red_alpha);
  canvas->DrawRRect(RRect::MakeRectXY(Rect::MakeLTRB(90, 90, 110, 110), 4, 4),
                    blue_alpha);
  canvas->DrawRect(Rect::MakeLTRB(30, 0, 50, 20), red_alpha);

  canvas->Flush();
  surface->Flush();

  EXPECT_EQ(context.device()->last_instance_counts(),
            (std::vector<uint32_t>{3u, 1u}));
}

TEST(HWBatchPrototypeTest, TwentyCardUIListCollapsesDrawCalls) {
  auto face = Typeface::MakeFromFile(SKITY_FONT_DIR
                                     "fonts/resources/Roboto-Regular.ttf");
  ASSERT_TRUE(face);
  const GlyphID glyph_a = face->UnicharToGlyph('A');
  ASSERT_NE(glyph_a, 0);
  TextBlob blob({TextRun(Font(face, 14), {glyph_a, glyph_a}, {0.f, 10.f},
                         {0.f, 0.f})});

  FakeGPUContext context;
  ASSERT_TRUE(context.Init());
  auto surface = CreateFakeSurface(context, 512, 1280);
  ASSERT_TRUE(surface);

  std::shared_ptr<Image> images[4] = {
      MakeSolidOpaqueImage(32, 32, 255, 0, 0),
      MakeSolidOpaqueImage(32, 32, 0, 255, 0),
      MakeSolidOpaqueImage(32, 32, 0, 0, 255),
      MakeSolidOpaqueImage(32, 32, 255, 255, 0),
  };

  auto* canvas = surface->LockCanvas(true);
  ASSERT_TRUE(canvas);

  Paint bg_paint;
  bg_paint.SetColor(Color_WHITE);
  bg_paint.SetAntiAlias(false);

  Paint divider_paint;
  divider_paint.SetColor(Color_LTGRAY);
  divider_paint.SetAntiAlias(false);

  Paint text_paint;
  text_paint.SetColor(Color_BLACK);

  Paint image_paint;
  image_paint.SetAntiAlias(false);

  const Rect img_src = Rect::MakeWH(32, 32);
  for (int i = 0; i < 20; ++i) {
    const float y = static_cast<float>(i * 60);
    const Rect card_rect = Rect::MakeXYWH(10.f, y, 480.f, 50.f);
    canvas->Save();
    canvas->ClipRect(card_rect);
    canvas->DrawRect(card_rect, bg_paint);
    canvas->DrawImageRect(images[i % 4], img_src,
                          Rect::MakeXYWH(20.f, y + 8.f, 32.f, 32.f),
                          SamplingOptions{}, &image_paint);
    canvas->DrawTextBlob(&blob, 70.f, y + 30.f, text_paint);
    canvas->DrawRect(Rect::MakeXYWH(10.f, y + 49.f, 480.f, 1.f), divider_paint);
    canvas->Restore();
  }

  canvas->Flush();
  surface->Flush();

  const auto counts = context.device()->last_instance_counts();
  EXPECT_LE(counts.size(), 4u) << "Expected <= 4 GPU draw calls for 20 cards";
  ASSERT_GE(counts.size(), 3u);
  EXPECT_EQ(counts[0], 40u);  // 20 card backgrounds + 20 dividers
  EXPECT_EQ(counts[1], 20u);  // 20 image rects across 4 textures
  EXPECT_EQ(counts[2], 40u);  // 20 cards * 2 glyphs
}

TEST(HWBatchPrototypeTest, OpaqueDepthForwardAbsorbsAcrossShadowAndStencilPath) {
  FakeGPUContext context;
  ASSERT_TRUE(context.Init());
  context.SetEnableSimpleShapePipeline(true);
  auto surface = CreateFakeSurface(context, 256, 256);
  ASSERT_TRUE(surface);

  auto* canvas = surface->LockCanvas(true);
  ASSERT_TRUE(canvas);

  Paint white_opaque;
  white_opaque.SetColor(Color_WHITE);
  white_opaque.SetAntiAlias(false);

  Paint shadow_alpha;
  shadow_alpha.SetColor(ColorSetARGB(128, 0, 0, 0));
  shadow_alpha.SetAntiAlias(false);

  Paint green_star;
  green_star.SetColor(Color_GREEN);
  green_star.SetAntiAlias(false);

  Paint red_opaque;
  red_opaque.SetColor(Color_RED);
  red_opaque.SetAntiAlias(false);

  canvas->DrawRect(Rect::MakeLTRB(10, 10, 100, 100), white_opaque);
  canvas->DrawRect(Rect::MakeLTRB(20, 20, 120, 120), shadow_alpha);
  canvas->DrawPath(MakeFivePointStar(65.f, 65.f, 45.f, 18.f), green_star);
  canvas->DrawRect(Rect::MakeLTRB(30, 30, 110, 110), red_opaque);

  canvas->Flush();
  surface->Flush();

  const auto counts = context.device()->last_instance_counts();
  // Opaque white (z=1) absorbs opaque red (z=4) into the first batch (2),
  // followed by the translucent shadow (1) and the star path's stencil+cover
  // steps (2 commands).
  EXPECT_EQ(counts.size(), 4u);
  ASSERT_GE(counts.size(), 2u);
  EXPECT_EQ(counts[0], 2u);
  EXPECT_EQ(counts[1], 1u);
}

TEST(HWBatchPrototypeTest, ClipPathEpochAndDstTextureCopyIsolateBatches) {
  // Part A: ClipPath epoch isolates both opaque and alpha rect batches.
  {
    FakeGPUContext context;
    ASSERT_TRUE(context.Init());
    auto surface = CreateFakeSurface(context, 256, 256);
    ASSERT_TRUE(surface);

    auto* canvas = surface->LockCanvas(true);
    ASSERT_TRUE(canvas);

    Paint opaque_red;
    opaque_red.SetColor(Color_RED);
    opaque_red.SetAntiAlias(false);

    Paint alpha_blue;
    alpha_blue.SetColor(ColorSetARGB(128, 0, 0, 255));
    alpha_blue.SetAntiAlias(false);

    canvas->DrawRect(Rect::MakeLTRB(0, 0, 20, 20), opaque_red);
    canvas->DrawRect(Rect::MakeLTRB(30, 0, 50, 20), alpha_blue);

    canvas->Save();
    canvas->ClipPath(MakeFivePointStar(100.f, 100.f, 60.f, 25.f));
    canvas->DrawRect(Rect::MakeLTRB(80, 80, 100, 100), opaque_red);
    canvas->DrawRect(Rect::MakeLTRB(100, 80, 120, 100), alpha_blue);
    canvas->Restore();

    canvas->DrawRect(Rect::MakeLTRB(180, 0, 200, 20), opaque_red);
    canvas->DrawRect(Rect::MakeLTRB(210, 0, 230, 20), alpha_blue);

    canvas->Flush();
    surface->Flush();

    // Expect 6 isolated rect draw calls (3 pairs separated by the ClipPath
    // stencil + clip commands) — none merge across the clip epoch boundary.
    const auto counts = context.device()->last_instance_counts();
    ASSERT_EQ(counts.size(), 8u);
    EXPECT_EQ(counts[0], 1u);
    EXPECT_EQ(counts[1], 1u);
    EXPECT_EQ(counts[4], 1u);
    EXPECT_EQ(counts[5], 1u);
    EXPECT_EQ(counts[6], 1u);
    EXPECT_EQ(counts[7], 1u);
  }

  // Part B: DstTextureCopy pass split isolates both opaque and alpha batches.
  {
    FakeGPUContext context;
    ASSERT_TRUE(context.Init());
    auto surface = CreateFakeSurface(context, 256, 256);
    ASSERT_TRUE(surface);
    static_cast<FakeGPUSurface*>(surface.get())
        ->SetSupportsTextureCopyDstRead(true);

    auto* canvas = surface->LockCanvas(true);
    ASSERT_TRUE(canvas);

    Paint opaque_red;
    opaque_red.SetColor(Color_RED);
    opaque_red.SetAntiAlias(false);

    Paint alpha_blue;
    alpha_blue.SetColor(ColorSetARGB(128, 0, 0, 255));
    alpha_blue.SetAntiAlias(false);

    Paint multiply_paint;
    multiply_paint.SetColor(ColorSetARGB(200, 255, 200, 0));
    multiply_paint.SetBlendMode(BlendMode::kMultiply);
    multiply_paint.SetAntiAlias(false);

    canvas->DrawRect(Rect::MakeLTRB(0, 0, 20, 20), opaque_red);
    canvas->DrawRect(Rect::MakeLTRB(30, 0, 50, 20), alpha_blue);
    canvas->DrawRect(Rect::MakeLTRB(10, 10, 60, 60), multiply_paint);
    canvas->DrawRect(Rect::MakeLTRB(100, 0, 120, 20), opaque_red);
    canvas->DrawRect(Rect::MakeLTRB(130, 0, 150, 20), alpha_blue);

    canvas->Flush();
    surface->Flush();

    EXPECT_EQ(context.device()->last_render_pass_count(), 2u);
    EXPECT_EQ(context.device()->last_instance_counts(),
              (std::vector<uint32_t>{1u, 1u, 1u, 1u, 1u}));
  }
}

TEST(HWBatchPrototypeTest, NonMergeableShaderBatchStaysSealedAgainstSolidDraw) {
  const Point pts[2] = {{0.f, 0.f, 0.f, 1.f}, {40.f, 0.f, 0.f, 1.f}};
  const Color4f colors[2] = {Colors::kRed, Colors::kBlue};
  auto gradient = Shader::MakeLinear(pts, colors, nullptr, 2);
  ASSERT_TRUE(gradient);

  // Rect: linear-gradient rect followed by a disjoint translucent solid rect.
  {
    FakeGPUContext context;
    ASSERT_TRUE(context.Init());
    context.SetEnableSimpleShapePipeline(true);
    auto surface = CreateFakeSurface(context, 256, 256);
    ASSERT_TRUE(surface);

    auto* canvas = surface->LockCanvas(true);
    ASSERT_TRUE(canvas);

    Paint shader_paint;
    shader_paint.SetShader(gradient);
    shader_paint.SetAlphaF(0.5f);
    shader_paint.SetAntiAlias(false);

    Paint solid_paint;
    solid_paint.SetColor(ColorSetARGB(128, 0, 255, 0));
    solid_paint.SetAntiAlias(false);

    canvas->DrawRect(Rect::MakeLTRB(0, 0, 40, 40), shader_paint);
    canvas->DrawRect(Rect::MakeLTRB(80, 0, 120, 40), solid_paint);

    canvas->Flush();
    surface->Flush();

    EXPECT_EQ(context.device()->last_instance_counts(),
              (std::vector<uint32_t>{1u, 1u}));
  }

  // RRect: linear-gradient rrect followed by a disjoint translucent solid rrect.
  {
    FakeGPUContext context;
    ASSERT_TRUE(context.Init());
    context.SetEnableSimpleShapePipeline(true);
    auto surface = CreateFakeSurface(context, 256, 256);
    ASSERT_TRUE(surface);

    auto* canvas = surface->LockCanvas(true);
    ASSERT_TRUE(canvas);

    Paint shader_paint;
    shader_paint.SetShader(gradient);
    shader_paint.SetAlphaF(0.5f);
    shader_paint.SetAntiAlias(true);

    Paint solid_paint;
    solid_paint.SetColor(ColorSetARGB(128, 0, 255, 0));
    solid_paint.SetAntiAlias(true);

    canvas->DrawRRect(RRect::MakeRectXY(Rect::MakeLTRB(0, 0, 40, 40), 6, 6),
                      shader_paint);
    canvas->DrawRRect(RRect::MakeRectXY(Rect::MakeLTRB(80, 0, 120, 40), 6, 6),
                      solid_paint);

    canvas->Flush();
    surface->Flush();

    EXPECT_EQ(context.device()->last_instance_counts(),
              (std::vector<uint32_t>{1u, 1u}));
  }
}

}  // namespace skity::test
