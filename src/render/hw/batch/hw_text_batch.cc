// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "src/render/hw/batch/hw_text_batch.hpp"

#include <algorithm>
#include <cstring>
#include <utility>

#include "src/logging.hpp"
#include "src/render/hw/draw/step/color_step.hpp"
#include "src/render/hw/draw/wgx_utils.hpp"
#include "src/render/hw/hw_layer.hpp"

namespace skity {
namespace {

bool CanBakeTransformIntoQuads(const Matrix& draw_transform,
                               const Paint& paint) {
  return draw_transform.OnlyScaleAndTranslate() && !paint.GetShader();
}

bool IsColorAtlas(TextAtlasEffect effect) {
  return effect == TextAtlasEffect::kColor ||
         effect == TextAtlasEffect::kColorSwizzleRB;
}

float RemapAtlasU(float u, uint32_t new_slot) {
  const int32_t raw = static_cast<int32_t>(u);
  return static_cast<float>((raw & 0x3FFF) |
                            static_cast<int32_t>(new_slot << 14));
}

void AppendColorSpan(TextGeometryData& data,
                     TextGeometryData::ColorSpan span) {
  if (span.count == 0) {
    return;
  }
  auto& last = data.additional_spans.empty() ? data.first_span
                                             : data.additional_spans.back();
  // A no-op transform preserves the exact RGBA bits, including signed zero.
  if (last.count == 0) {
    last = std::move(span);
  } else if (std::memcmp(&last.color, &span.color, sizeof(Color4f)) == 0 &&
             ColorSpaceEquals(last.space, span.space)) {
    last.count += span.count;
  } else {
    data.additional_spans.push_back(std::move(span));
  }
}

void AppendDepthSpan(TextGeometryData& data,
                     TextGeometryData::DepthSpan span) {
  if (span.count == 0) {
    return;
  }
  auto& last = data.additional_depth_spans.empty()
                   ? data.first_depth_span
                   : data.additional_depth_spans.back();
  if (last.count == 0) {
    last = span;
  } else if (last.raw_depth == span.raw_depth) {
    last.count += span.count;
  } else {
    data.additional_depth_spans.push_back(span);
  }
}

void AppendQuadsWithRemap(TextGeometryData& data,
                          const std::vector<GlyphRect>& glyph_rects,
                          const Matrix& glyph_transform,
                          const std::array<uint32_t, 4>& slot_remap,
                          bool needs_remap, const Paint& paint,
                          uint32_t raw_depth) {
  auto& quads = data.quads;
  const auto required = quads.size() + glyph_rects.size();
  if (required > quads.capacity()) {
    quads.reserve(std::max(required, 2 * quads.capacity()));
  }

  if (glyph_transform.IsIdentity() && !needs_remap) {
    quads.insert(quads.end(), glyph_rects.begin(), glyph_rects.end());
  } else {
    for (const auto& glyph_rect : glyph_rects) {
      const Rect rect = glyph_transform.IsIdentity()
                            ? glyph_rect.GetBounds()
                            : glyph_transform.MapRect(glyph_rect.GetBounds());
      Vec2 tl = glyph_rect.texture_coord_tl;
      Vec2 br = glyph_rect.texture_coord_br;
      if (needs_remap) {
        const uint32_t old_slot =
            static_cast<uint32_t>(static_cast<int32_t>(tl.x) >> 14) & 0x3u;
        const uint32_t new_slot = slot_remap[old_slot];
        if (new_slot != old_slot) {
          tl.x = RemapAtlasU(tl.x, new_slot);
          br.x = RemapAtlasU(br.x, new_slot);
        }
      }
      quads.emplace_back(
          Vec4{rect.Left(), rect.Top(), rect.Right(), rect.Bottom()}, tl, br);
    }
  }

  AppendColorSpan(
      data, {glyph_rects.size(), paint.GetColor4f(), paint.GetColorSpace()});
  AppendDepthSpan(data, {glyph_rects.size(), raw_depth});
}

void HashMatrix(uint64_t& h, const Matrix& m) {
  for (int row = 0; row < 4; ++row) {
    for (int col = 0; col < 4; ++col) {
      h = HWBatchKey::MixHash(h, HWBatchKey::FloatBits(m.Get(row, col)));
    }
  }
}

}  // namespace

HWBatchTypeId HWTextBatch::TypeId() {
  static const char kTag = 0;
  return &kTag;
}

void HWTextBatch::Submit(HWLayer* layer, const TextBatchItem& item,
                         const Rect& raw_layer_bounds, const HWBlendPlan& plan,
                         uint32_t sample_count, bool requires_non_overlapping) {
  if (layer == nullptr || !item.quads || item.quads->empty() || !item.paint) {
    return;
  }

  const Matrix normalized_transform =
      ResolveNormalizedTransform(item.draw_transform, *item.paint);
  const std::shared_ptr<GPUSampler> incoming_sampler =
      item.sampler ? *item.sampler : nullptr;
  const bool color_atlas = IsColorAtlas(item.effect);

  HWBatchSubmitDesc desc{};
  desc.raw_layer_bounds = raw_layer_bounds;
  desc.scissor_check_bounds = raw_layer_bounds;
  desc.blend_plan = plan;
  desc.sample_count = sample_count;
  desc.material_sub_key =
      ComputeMaterialSubKey(normalized_transform, item.effect, incoming_sampler,
                            item.layer_to_local, *item.paint);
  desc.write_depth = false;
  desc.requires_non_overlapping = requires_non_overlapping;
  desc.can_merge = color_atlas || !item.paint->GetShader();

  TextBatchItem depth_item = item;
  layer->SubmitBatch<HWTextBatch>(
      desc,
      [&](HWTextBatch* batch, uint32_t raw_depth) {
        depth_item.raw_depth = raw_depth;
        return batch->TryAppend(depth_item);
      },
      [&](ArenaAllocator* arena, const HWBatchKey& key, uint32_t raw_depth) {
        depth_item.raw_depth = raw_depth;
        return arena->Make<HWTextBatch>(key, depth_item);
      });
}

Matrix HWTextBatch::ResolveNormalizedTransform(const Matrix& draw_transform,
                                               const Paint& paint) {
  if (CanBakeTransformIntoQuads(draw_transform, paint)) {
    return Matrix{};
  }
  return draw_transform;
}

uint64_t HWTextBatch::ComputeMaterialSubKey(
    const Matrix& normalized_transform, TextAtlasEffect effect,
    const std::shared_ptr<GPUSampler>& sampler,
    const std::optional<Matrix>& layer_to_local, const Paint& paint) {
  uint64_t h = 0;
  h = HWBatchKey::MixHash(h, static_cast<uint64_t>(effect));
  h = HWBatchKey::MixHash(h, HashPointerKey(sampler.get()));
  h = HWBatchKey::MixHash(h, HashPointerKey(paint.GetColorFilter().get()));
  const bool has_shader_key = !IsColorAtlas(effect) && paint.GetShader() != nullptr;
  h = HWBatchKey::MixHash(h, has_shader_key ? 1u : 0u);
  HashMatrix(h, normalized_transform);
  h = HWBatchKey::MixHash(h, layer_to_local.has_value() ? 1u : 0u);
  if (layer_to_local.has_value()) {
    HashMatrix(h, *layer_to_local);
  }
  return h;
}

HWTextBatch::HWTextBatch(const HWBatchKey& key, const TextBatchItem& item)
    : HWBatch(ResolveNormalizedTransform(item.draw_transform, *item.paint), key),
      geometry_data_{item.textures ? *item.textures
                                   : TextGeometryData::BatchedTexture{},
                     item.sampler ? *item.sampler : nullptr, item.effect,
                     item.layer_to_local},
      first_paint_(*item.paint),
      shader_local_matrix_(item.paint->GetShader()
                               ? item.paint->GetShader()->GetLocalMatrix()
                               : Matrix{}),
      is_stroke_(item.is_stroke) {
  const bool bake =
      CanBakeTransformIntoQuads(item.draw_transform, *item.paint);
  const Matrix total_quad_transform =
      bake ? (item.draw_transform * item.quad_transform) : item.quad_transform;
  const std::array<uint32_t, 4> identity_remap{0, 1, 2, 3};
  if (item.quads && !item.quads->empty()) {
    AppendQuadsWithRemap(geometry_data_, *item.quads, total_quad_transform,
                         identity_remap, /*needs_remap=*/false, *item.paint,
                         item.raw_depth);
    SetBatchInstanceCount(static_cast<uint32_t>(geometry_data_.quads.size()));
  }
}

bool HWTextBatch::CanAcceptPaintAndState(const TextBatchItem& item) const {
  if (!item.quads || item.quads->empty() || !item.paint) {
    return false;
  }
  const Matrix normalized =
      ResolveNormalizedTransform(item.draw_transform, *item.paint);
  const std::shared_ptr<GPUSampler> incoming_sampler =
      item.sampler ? *item.sampler : nullptr;
  if (GetTransform() != normalized || geometry_data_.effect != item.effect ||
      geometry_data_.sampler != incoming_sampler ||
      geometry_data_.layer_to_local != item.layer_to_local) {
    return false;
  }
  const bool color_atlas = IsColorAtlas(item.effect);
  return (color_atlas ||
          (!first_paint_.GetShader() && !item.paint->GetShader())) &&
         first_paint_.GetColorFilter() == item.paint->GetColorFilter();
}

bool HWTextBatch::TryAppend(const TextBatchItem& item) {
  if (!CanAcceptPaintAndState(item)) {
    return false;
  }

  const auto& incoming_textures =
      item.textures ? *item.textures : TextGeometryData::BatchedTexture{};

  // Determine which texture slots the incoming quads actually reference.
  uint8_t used_mask = 0;
  for (const auto& q : *item.quads) {
    const uint32_t slot =
        static_cast<uint32_t>(static_cast<int32_t>(q.texture_coord_tl.x) >> 14) &
        0x3u;
    used_mask |= static_cast<uint8_t>(1u << slot);
  }

  TextGeometryData::BatchedTexture candidate_textures = geometry_data_.textures;
  std::array<uint32_t, 4> slot_remap{0, 1, 2, 3};
  bool needs_remap = false;

  for (uint32_t old_slot = 0; old_slot < 4; ++old_slot) {
    if ((used_mask & (1u << old_slot)) == 0) {
      continue;
    }
    const auto& tex = incoming_textures[old_slot];
    if (tex == nullptr) {
      if (candidate_textures[old_slot] != nullptr) {
        return false;
      }
      slot_remap[old_slot] = old_slot;
      continue;
    }

    int matched_slot = -1;
    for (int dst = 0; dst < 4; ++dst) {
      if (candidate_textures[dst] == tex) {
        matched_slot = dst;
        break;
      }
    }

    if (matched_slot < 0) {
      // WGSLTextGeometry computes UVs using textureDimensions(uTextAtlas0).
      // Only pack textures whose dimensions match slot 0.
      if (candidate_textures[0] != nullptr) {
        const auto& base_desc = candidate_textures[0]->GetDescriptor();
        const auto& new_desc = tex->GetDescriptor();
        if (base_desc.width != new_desc.width ||
            base_desc.height != new_desc.height) {
          return false;
        }
      }
      for (int dst = 0; dst < 4; ++dst) {
        if (candidate_textures[dst] == nullptr) {
          candidate_textures[dst] = tex;
          matched_slot = dst;
          break;
        }
      }
      if (matched_slot < 0) {
        return false;
      }
    }

    slot_remap[old_slot] = static_cast<uint32_t>(matched_slot);
    if (slot_remap[old_slot] != old_slot) {
      needs_remap = true;
    }
  }

  geometry_data_.textures = std::move(candidate_textures);
  const bool bake =
      CanBakeTransformIntoQuads(item.draw_transform, *item.paint);
  const Matrix total_quad_transform =
      bake ? (item.draw_transform * item.quad_transform) : item.quad_transform;
  AppendQuadsWithRemap(geometry_data_, *item.quads, total_quad_transform,
                       slot_remap, needs_remap, *item.paint, item.raw_depth);
  AddBatchInstanceCount(static_cast<uint32_t>(item.quads->size()));
  return true;
}

void HWTextBatch::OnGenerateDrawStep(ArrayList<HWDrawStep*, 2>& steps,
                                     HWDrawContext* context) {
  if (geometry_data_.quads.empty()) {
    return;
  }

  auto* arena = context->arena_allocator;
  Paint paint = first_paint_;
  if (IsColorAtlas(geometry_data_.effect)) {
    // Color glyphs provide their own source color, ignoring the paint shader.
    paint.SetShader(nullptr);
  }
  auto* fragment =
      GenShadingFragment(context, paint, is_stroke_,
                         /*has_color=*/false, &shader_local_matrix_);
  ConfigureShadingFragment(context, paint, GetBlendPlan(), fragment);

  auto* geometry = arena->Make<WGSLTextGeometry>(geometry_data_);
  steps.emplace_back(
      arena->Make<ColorStep>(geometry, fragment, CoverageType::kNone));
}

}  // namespace skity
