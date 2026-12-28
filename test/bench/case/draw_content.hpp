// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef TEST_BENCH_CASE_DRAW_CONTENT_HPP
#define TEST_BENCH_CASE_DRAW_CONTENT_HPP

#include <skity/io/pixmap.hpp>
#include <skity/text/text_blob.hpp>
#include <skity/text/typeface.hpp>

#include "test/bench/case/benchmark.hpp"

namespace skity {

// Prepare the CPU payload before timing. The first frame still pays for GPU
// upload and pipeline creation. Each backend gets its own image and glyphs.
class ContentBenchmark final : public Benchmark {
 public:
  enum class Scene { kGlyphs, kImages, kLayers };

  explicit ContentBenchmark(Scene scene) : scene_(scene) {}

  static std::shared_ptr<Benchmark> Make(Scene scene) {
    auto result = std::make_shared<ContentBenchmark>(scene);
    if (scene == Scene::kGlyphs) {
      auto font = Typeface::MakeFromFile(SKITY_BENCH_FONT);
      if (!font) return {};
      Paint paint;
      paint.SetTypeface(font);
      paint.SetTextSize(24.f);
      TextBlobBuilder builder;
      result->blob_ = builder.BuildTextBlob("Skity 0123456789 Aa Bb Cc", paint);
      if (!result->blob_) return {};
    } else if (scene == Scene::kImages) {
      auto pixels = std::make_shared<Pixmap>(
          253, 131, AlphaType::kPremul_AlphaType, ColorType::kRGBA);
      for (uint32_t y = 0; y < pixels->Height(); ++y) {
        for (uint32_t x = 0; x < pixels->Width(); ++x) {
          auto* rgba = pixels->WritableAddr8(x, y);
          rgba[0] = x;
          rgba[1] = y;
          rgba[2] = (x ^ y) & 255;
          rgba[3] = 255;
        }
      }
      result->image_ = Image::MakeImage(pixels);
      if (!result->image_) return {};
    }
    return result;
  }

  Size GetSize() override { return {1080, 1920}; }

  std::string GetName() override {
    if (scene_ == Scene::kGlyphs) return "GlyphGrid";
    if (scene_ == Scene::kImages) return "ImageGrid";
    return "BlendLayers";
  }

  void OnDraw(Canvas* canvas, int) override {
    canvas->Clear(0xfff8f8f8);
    Paint paint;
    if (scene_ == Scene::kGlyphs) {
      paint.SetColor(0xff232a30);
      for (int i = 0; i < 60; ++i) {
        for (int j = 0; j < 3; ++j) {
          canvas->DrawTextBlob(blob_, 16 + 352 * j, 25 + i * 32, paint);
        }
      }
    } else if (scene_ == Scene::kImages) {
      for (int y = 0; y < 1920; y += 96) {
        for (int x = 0; x < 1080; x += 180) {
          canvas->DrawImage(
              image_, Rect::MakeXYWH(x, y, 176, 92),
              SamplingOptions(FilterMode::kLinear, MipmapMode::kNone));
        }
      }
    } else {
      for (int i = 0; i < 8; ++i) {
        const float x = 48 + (i % 2) * 192;
        const float y = 48 + i * 160;
        Paint blend;
        blend.SetBlendMode(i % 2 ? BlendMode::kMultiply : BlendMode::kOverlay);
        canvas->SaveLayer(Rect::MakeXYWH(x, y, 768, 640), blend);
        paint.SetColor(0xcf3273ac);
        canvas->DrawRect(Rect::MakeXYWH(x, y, 768, 640), paint);
        paint.SetColor(0x99dca646);
        canvas->DrawCircle(x + 384, y + 320, 300, paint);
        canvas->Restore();
      }
    }
  }

 private:
  Scene scene_;
  std::shared_ptr<TextBlob> blob_;
  std::shared_ptr<Image> image_;
};

}  // namespace skity

#endif  // TEST_BENCH_CASE_DRAW_CONTENT_HPP
