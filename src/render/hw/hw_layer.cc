// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "src/render/hw/hw_layer.hpp"

#include <algorithm>
#include <cassert>
#include <glm/gtc/matrix_transform.hpp>
#include <memory>
#include <skity/effect/shader.hpp>
#include <utility>

#include "src/geometry/glm_helper.hpp"
#include "src/gpu/gpu_blit_pass.hpp"
#include "src/gpu/gpu_context_impl.hpp"
#include "src/gpu/gpu_render_pass.hpp"
#include "src/gpu/gpu_sampler.hpp"
#include "src/gpu/gpu_texture.hpp"
#include "src/gpu/texture_impl.hpp"
#include "src/logging.hpp"
#include "src/render/hw/batch/hw_coverage_path_batch.hpp"
#include "src/render/hw/batch/hw_image_rect_batch.hpp"
#include "src/render/hw/batch/hw_rect_batch.hpp"
#include "src/render/hw/batch/hw_rrect_batch.hpp"
#include "src/render/hw/batch/hw_text_batch.hpp"
#include "src/render/hw/coverage/coverage_aa_renderer.hpp"
#include "src/render/hw/draw/hw_dynamic_path_draw.hpp"
#include "src/render/hw/hw_blend_plan.hpp"
#include "src/render/hw/hw_draw.hpp"
#include "src/render/hw/hw_draw_pass.hpp"
#include "src/render/hw/hw_texture_copy_utils.hpp"
#include "src/render/text/atlas_glyph_run.hpp"
#include "src/tracing.hpp"

namespace skity {

HWLayer::HWLayer(Matrix matrix, int32_t depth, Rect bounds, uint32_t width,
                 uint32_t height)
    : HWDraw(matrix),
      state_(depth),
      bounds_(bounds),
      width_(width),
      height_(height),
      world_matrix_(Matrix{}),
      bounds_to_physical_matrix_(
          Matrix::Scale(width_ / bounds_.Width(), height_ / bounds_.Height()) *
          Matrix::Translate(-bounds_.Left(), -bounds_.Top())),
      inv_tile_w_(8.f / static_cast<float>(std::max(1u, width_))),
      inv_tile_h_(8.f / static_cast<float>(std::max(1u, height_))) {
  state_.SaveClipBounds(Rect::MakeWH(width_, height_), true);
}

bool HWLayer::CopyRegionToDstTexture(GPUCommandBuffer* cmd,
                                     std::shared_ptr<GPUTexture> src_texture,
                                     std::shared_ptr<GPUTexture> dst_texture,
                                     GPURegion copy_region) const {
  auto blit_pass = cmd->BeginBlitPass();
  GPUBlitPass::TextureCopyRegion region;
  region.src_x = copy_region.x;
  region.src_y = copy_region.y;
  region.dst_x = 0;
  region.dst_y = 0;
  region.width = copy_region.width;
  region.height = copy_region.height;
  blit_pass->CopyTextureToTexture(std::move(src_texture),
                                  std::move(dst_texture), region);
  blit_pass->End();
  return true;
}

void HWLayer::Draw(GPURenderPass* render_pass, GPUCommandBuffer* cmd) {
  SKITY_TRACE_EVENT(HWLayer_Draw);

  bool force_load = false;
  for (auto pass : draw_passes_) {
    auto self_pass = OnBeginRenderPass(cmd, force_load);

    self_pass->SetArenaAllocator(arena_allocator_);
    const HWDraw* emulated_load_draw =
        pass->emulated_load_info ? pass->emulated_load_info->draw : nullptr;
    if (emulated_load_draw) {
      pass->emulated_load_info->draw->Draw(self_pass.get(), cmd);
    }
    for (auto draw : pass->clip_replay_draws) {
      draw->Draw(self_pass.get(), cmd);
    }
    for (auto draw : pass->draw_ops) {
      draw->Draw(self_pass.get(), cmd);
    }

    self_pass->EncodeCommands(GetViewport());

    /**
     * FIXME: avoid crash on VIVO Y77
     *
     * Didn't know why, but it seems that if delete framebuffer before draw to
     * scrren, will avoid crash on VIVO Y77
     */
    self_pass = nullptr;

    if (pass->dst_texture_copy_info) {
      const auto& copy_info = pass->dst_texture_copy_info.value();
      OnCopyToDstTexture(cmd, copy_info.texture, copy_info.copy_region);
    }

    force_load = true;
  }

  OnPostDraw(render_pass, cmd);

  draw_passes_.clear();
}

HWLayerState* HWLayer::GetState() { return &state_; }

Rect HWLayer::ClampDrawBounds(Rect bounds) const {
  if (!bounds.Intersect(Rect::MakeWH(width_, height_))) {
    bounds.SetEmpty();
  }
  return bounds;
}

ItemBounds HWLayer::MakeItemBounds(const Rect& clamped_bounds) const {
  return {clamped_bounds,
          ComputeTileMask(clamped_bounds, inv_tile_w_, inv_tile_h_)};
}

Rect HWLayer::ResolveEffectiveScissor(const Rect& raw_layer_bounds,
                                      bool* promoted) const {
  const Rect& clip = state_.CurrentClipBounds();
  if (!raw_layer_bounds.IsEmpty() && clip.Contains(raw_layer_bounds)) {
    if (promoted) {
      *promoted = true;
    }
    return Rect::MakeWH(width_, height_);
  }
  if (promoted) {
    *promoted = false;
  }
  return clip;
}

const HWBatchStats& HWLayer::GetBatchStats() const {
  static const HWBatchStats kEmpty{};
  if (draw_passes_.empty()) {
    return kEmpty;
  }
  return draw_passes_.back()->batch_manager.GetStats();
}

void HWLayer::SubmitText(const TextBatchItem& item,
                         const Rect& raw_layer_bounds, const HWBlendPlan& plan,
                         uint32_t sample_count, bool requires_non_overlapping) {
  if (!item.quads || item.quads->empty() || !item.paint) {
    return;
  }
  Rect effective_scissor;
  ItemBounds bounds;
  uint32_t raw_depth = 0;
  if (!PrepareSubmission(raw_layer_bounds, raw_layer_bounds,
                         plan.dst_read_strategy, &effective_scissor, &bounds,
                         &raw_depth)) {
    return;
  }

  const bool needs_dst_copy =
      plan.dst_read_strategy == DstReadStrategy::kTextureCopy;
  auto* pass = draw_passes_.back();
  const Matrix normalized_transform =
      HWTextBatch::ResolveNormalizedTransform(item.draw_transform, *item.paint);
  const std::shared_ptr<GPUSampler> incoming_sampler =
      item.sampler ? *item.sampler : nullptr;
  const bool color_atlas = item.effect == TextAtlasEffect::kColor ||
                           item.effect == TextAtlasEffect::kColorSwizzleRB;
  const bool can_merge = enable_merging_draw_call_ && !needs_dst_copy &&
                         (color_atlas || !item.paint->GetShader());

  HWBatchKey key{};
  key.type = HWBatchType::kText;
  key.write_depth = false;
  key.requires_non_overlapping = requires_non_overlapping;
  key.clip_epoch = pass->batch_manager.ClipEpoch();
  key.sample_count = sample_count;
  key.scissor = effective_scissor;
  key.blend_plan = plan;
  key.material_sub_key = HWTextBatch::ComputeMaterialSubKey(
      normalized_transform, item.effect, incoming_sampler, item.layer_to_local,
      *item.paint);
  key.ComputeHash();

  TextBatchItem depth_item = item;
  depth_item.raw_depth = raw_depth;

  pass->batch_manager.Submit<HWTextBatch>(
      pass->draw_ops, can_merge, key, bounds,
      [&](HWTextBatch* batch) { return batch->TryAppend(depth_item); },
      [&]() {
        auto* batch = arena_allocator_->Make<HWTextBatch>(key, depth_item);
        InitNewBatch(batch, effective_scissor, plan, sample_count, raw_depth,
                     requires_non_overlapping);
        return batch;
      });
}

void HWLayer::SubmitCoveragePath(const Matrix& local_to_physical,
                                 const Matrix& physical_to_layer, Path path,
                                 const Paint& paint,
                                 const Rect& raw_layer_bounds,
                                 const HWBlendPlan& plan, uint32_t sample_count,
                                 bool enable_conflation_correction,
                                 CoverageAARenderer* renderer) {
  Rect effective_scissor;
  ItemBounds bounds;
  uint32_t raw_depth = 0;
  if (!PrepareSubmission(raw_layer_bounds, raw_layer_bounds,
                         plan.dst_read_strategy, &effective_scissor, &bounds,
                         &raw_depth)) {
    return;
  }

  const bool solid = paint.GetShader() == nullptr;
  const bool needs_dst_copy =
      plan.dst_read_strategy == DstReadStrategy::kTextureCopy;
  auto* pass = draw_passes_.back();

  uint64_t sub_key = HashPointerKey(paint.GetColorFilter().get());
  sub_key = HWBatchKey::MixHash(sub_key,
                                enable_conflation_correction ? 1ULL : 0ULL);
  sub_key = HWBatchKey::MixHash(sub_key, solid ? 1ULL : 0ULL);

  HWBatchKey key{};
  key.type = HWBatchType::kCoveragePath;
  key.write_depth = false;
  key.requires_non_overlapping = true;
  key.clip_epoch = pass->batch_manager.ClipEpoch();
  key.sample_count = sample_count;
  key.scissor = effective_scissor;
  key.blend_plan = plan;
  key.material_sub_key = sub_key;
  key.ComputeHash();

  pass->batch_manager.Submit<HWCoveragePathBatch>(
      pass->draw_ops, enable_merging_draw_call_ && !needs_dst_copy && solid,
      key, bounds,
      [&](HWCoveragePathBatch* batch) {
        return batch->TryAppend(local_to_physical, path, paint, raw_depth);
      },
      [&]() {
        auto* batch = arena_allocator_->Make<HWCoveragePathBatch>(
            key, local_to_physical, physical_to_layer, std::move(path), paint,
            enable_conflation_correction, raw_depth);
        InitNewBatch(batch, effective_scissor, plan, sample_count, raw_depth,
                     /*requires_non_overlapping=*/true);
        if (renderer != nullptr) {
          renderer->AddBatch(batch);
        }
        return batch;
      });
}

bool HWLayer::PrepareSubmission(const Rect& raw_layer_bounds,
                                const Rect& scissor_check_bounds,
                                DstReadStrategy dst_read_strategy,
                                Rect* out_scissor, ItemBounds* out_bounds,
                                uint32_t* out_raw_depth) {
  FlushPendingClip();

  bool scissor_promoted = false;
  const Rect effective_scissor =
      ResolveEffectiveScissor(scissor_check_bounds, &scissor_promoted);
  if (scissor_promoted) {
    draw_passes_.back()->batch_manager.RecordScissorPromotion();
  }

  const Rect clamped_rect = ClampDrawBounds(raw_layer_bounds);
  const bool needs_dst_copy =
      dst_read_strategy == DstReadStrategy::kTextureCopy;
  if (needs_dst_copy) {
    auto dst_texture_copy_info = BuildDstTextureCopyInfo(clamped_rect);
    if (!dst_texture_copy_info) {
      return false;
    }

    auto copy_source_pass = draw_passes_.back();
    auto& copy_info = copy_source_pass->dst_texture_copy_info.emplace(
        std::move(dst_texture_copy_info.value()));
    auto new_draw_pass = arena_allocator_->Make<HWDrawPass>();
    new_draw_pass->dst_read_texture_copy_info = &copy_info;
    new_draw_pass->clip_replay_count = state_.GetRecordedClipCount();
    draw_passes_.push_back(new_draw_pass);
    if (GetSampleCount() > 1) {
      auto load_info = CreateEmulatedLoadInfo();
      HWDraw* load_draw = load_info.draw;
      new_draw_pass->emulated_load_info = std::move(load_info);
      load_draw->SetClipDepth(state_.GetNextDrawDepth());
      // Emulated load must restore the full layer color contents before clip
      // replay runs, otherwise clip-outside pixels remain transparent.
      load_draw->SetScissorBox(Rect::MakeWH(width_, height_));
      const Rect full_rect = Rect::MakeSize(Vec2{width_, height_});
      load_draw->InitBatchBounds(MakeItemBounds(full_rect));
    }
  }

  const uint32_t raw_depth = state_.GetNextDrawDepth();
  auto* current_pass = draw_passes_.back();
  if (current_pass->first_draw_depth == 0) {
    current_pass->first_draw_depth = raw_depth;
  }

  *out_scissor = effective_scissor;
  *out_bounds = MakeItemBounds(clamped_rect);
  *out_raw_depth = raw_depth;
  return true;
}

void HWLayer::InitNewBatch(HWBatch* batch, const Rect& effective_scissor,
                           const HWBlendPlan& plan, uint32_t sample_count,
                           uint32_t raw_depth, bool requires_non_overlapping) {
  batch->SetColorFormat(GetColorFormat());
  batch->SetColorSpace(GetColorSpace());
  batch->SetScissorBox(effective_scissor);
  batch->SetClipDraw(state_.LastClipDraw());
  batch->SetSampleCount(sample_count);
  batch->SetBlendPlan(plan);
  batch->SetClipDepth(raw_depth);
  batch->SetRequiresNonOverlappingDraws(requires_non_overlapping);
}

void HWLayer::SubmitRect(const Matrix& transform, const Rect& rect,
                         const Rect& raw_layer_bounds, const Paint& paint,
                         const HWBlendPlan& plan, uint32_t sample_count,
                         bool is_pixel_aligned, bool requires_non_overlapping) {
  const Rect scissor_check_bounds =
      (!is_pixel_aligned && paint.IsAntiAlias())
          ? raw_layer_bounds.MakeOutset(1.f, 1.f)
          : raw_layer_bounds;
  Rect effective_scissor;
  ItemBounds bounds;
  uint32_t raw_depth = 0;
  if (!PrepareSubmission(raw_layer_bounds, scissor_check_bounds,
                         plan.dst_read_strategy, &effective_scissor, &bounds,
                         &raw_depth)) {
    return;
  }

  const bool solid = paint.GetShader() == nullptr;
  const bool write_depth =
      CanRectWriteOpaqueDepth(paint, plan, is_pixel_aligned, sample_count);
  const bool needs_dst_copy =
      plan.dst_read_strategy == DstReadStrategy::kTextureCopy;
  auto* pass = draw_passes_.back();

  HWBatchKey key{};
  key.type = HWBatchType::kRect;
  key.write_depth = write_depth;
  key.requires_non_overlapping = requires_non_overlapping;
  key.clip_epoch = pass->batch_manager.ClipEpoch();
  key.sample_count = sample_count;
  key.scissor = effective_scissor;
  key.blend_plan = plan;
  key.material_sub_key =
      solid ? HashPointerKey(paint.GetColorFilter().get()) : 0;
  key.ComputeHash();

  WGSLRectGeometry::Instance instance{
      rect,
      {transform.GetScaleX(), transform.GetSkewY(), transform.GetSkewX(),
       transform.GetScaleY()},
      {transform.GetTranslateX(), transform.GetTranslateY()},
      paint.GetFillColor(GetColorSpace()),
      raw_depth,
  };

  pass->batch_manager.Submit<HWRectBatch>(
      pass->draw_ops, enable_merging_draw_call_ && !needs_dst_copy && solid,
      key, bounds,
      [&](HWRectBatch* batch) { return batch->TryAppend(instance); },
      [&]() {
        auto* batch =
            arena_allocator_->Make<HWRectBatch>(transform, key, paint, instance);
        InitNewBatch(batch, effective_scissor, plan, sample_count, raw_depth,
                     requires_non_overlapping);
        return batch;
      });
}

void HWLayer::SubmitRRect(const Matrix& transform, const RRect& rrect,
                          const Rect& raw_layer_bounds, const Paint& paint,
                          const HWBlendPlan& plan, uint32_t sample_count) {
  const Rect scissor_check_bounds = raw_layer_bounds.MakeOutset(1.f, 1.f);
  Rect effective_scissor;
  ItemBounds bounds;
  uint32_t raw_depth = 0;
  if (!PrepareSubmission(raw_layer_bounds, scissor_check_bounds,
                         plan.dst_read_strategy, &effective_scissor, &bounds,
                         &raw_depth)) {
    return;
  }

  const bool solid = paint.GetShader() == nullptr;
  const bool needs_dst_copy =
      plan.dst_read_strategy == DstReadStrategy::kTextureCopy;
  auto* pass = draw_passes_.back();

  HWBatchKey key{};
  key.type = HWBatchType::kRRect;
  key.write_depth = false;
  key.requires_non_overlapping = false;
  key.clip_epoch = pass->batch_manager.ClipEpoch();
  key.sample_count = sample_count;
  key.scissor = effective_scissor;
  key.blend_plan = plan;
  key.material_sub_key =
      solid ? HashPointerKey(paint.GetColorFilter().get()) : 0;
  key.ComputeHash();

  WGSLRRectGeometry::Instance instance = WGSLRRectGeometry::MakeInstance(
      transform, rrect, paint, scale_, GetColorSpace());
  instance.raw_depth = raw_depth;

  pass->batch_manager.Submit<HWRRectBatch>(
      pass->draw_ops, enable_merging_draw_call_ && !needs_dst_copy && solid,
      key, bounds,
      [&](HWRRectBatch* batch) { return batch->TryAppend(instance); },
      [&]() {
        auto* batch = arena_allocator_->Make<HWRRectBatch>(transform, key,
                                                           paint, instance);
        InitNewBatch(batch, effective_scissor, plan, sample_count, raw_depth,
                     /*requires_non_overlapping=*/false);
        return batch;
      });
}

void HWLayer::SubmitImageRect(const ImageRectBatchItem& item,
                              const Rect& raw_layer_bounds, const Paint& paint,
                              const HWBlendPlan& plan, uint32_t sample_count,
                              bool write_depth, bool requires_non_overlapping) {
  if (!item.texture || !item.sampler) {
    return;
  }
  Rect effective_scissor;
  ItemBounds bounds;
  uint32_t raw_depth = 0;
  if (!PrepareSubmission(raw_layer_bounds, raw_layer_bounds,
                         plan.dst_read_strategy, &effective_scissor, &bounds,
                         &raw_depth)) {
    return;
  }

  const bool needs_dst_copy =
      plan.dst_read_strategy == DstReadStrategy::kTextureCopy;
  auto* pass = draw_passes_.back();

  HWBatchKey key{};
  key.type = HWBatchType::kImageRect;
  key.write_depth = write_depth;
  key.requires_non_overlapping = requires_non_overlapping;
  key.clip_epoch = pass->batch_manager.ClipEpoch();
  key.sample_count = sample_count;
  key.scissor = effective_scissor;
  key.blend_plan = plan;
  key.material_sub_key =
      HWImageRectBatch::ComputeMaterialSubKey(item.sampler_desc, paint);
  key.ComputeHash();

  ImageRectBatchItem depth_item = item;
  depth_item.raw_depth = raw_depth;

  pass->batch_manager.Submit<HWImageRectBatch>(
      pass->draw_ops, enable_merging_draw_call_ && !needs_dst_copy, key, bounds,
      [&](HWImageRectBatch* batch) { return batch->TryAppend(depth_item); },
      [&]() {
        auto* batch =
            arena_allocator_->Make<HWImageRectBatch>(key, paint, depth_item);
        InitNewBatch(batch, effective_scissor, plan, sample_count, raw_depth,
                     requires_non_overlapping);
        return batch;
      });
}

void HWLayer::AddDraw(HWDraw* draw) {
  FlushPendingClip();

  draw->SetColorFormat(GetColorFormat());
  draw->SetColorSpace(GetColorSpace());

  const Rect raw_rect = draw->GetLayerSpaceBounds();
  bool scissor_promoted = false;
  const Rect effective_scissor =
      ResolveEffectiveScissor(raw_rect, &scissor_promoted);
  if (scissor_promoted) {
    draw_passes_.back()->batch_manager.RecordScissorPromotion();
  }
  draw->SetScissorBox(effective_scissor);

  draw->SetClipDraw(state_.LastClipDraw());

  const Rect rect = ClampDrawBounds(raw_rect);
  draw->InitBatchBounds(MakeItemBounds(rect));

  const bool needs_dst_copy =
      draw->GetDstReadStrategy() == DstReadStrategy::kTextureCopy;
  if (needs_dst_copy) {
    auto dst_texture_copy_info = BuildDstTextureCopyInfo(rect);
    if (!dst_texture_copy_info) {
      return;
    }

    auto copy_source_pass = draw_passes_.back();
    auto& copy_info = copy_source_pass->dst_texture_copy_info.emplace(
        std::move(dst_texture_copy_info.value()));
    auto new_draw_pass = arena_allocator_->Make<HWDrawPass>();
    new_draw_pass->dst_read_texture_copy_info = &copy_info;
    new_draw_pass->clip_replay_count = state_.GetRecordedClipCount();
    draw_passes_.push_back(new_draw_pass);
    if (GetSampleCount() > 1) {
      auto load_info = CreateEmulatedLoadInfo();
      HWDraw* load_draw = load_info.draw;
      new_draw_pass->emulated_load_info = std::move(load_info);
      load_draw->SetClipDepth(state_.GetNextDrawDepth());
      // Emulated load must restore the full layer color contents before clip
      // replay runs, otherwise clip-outside pixels remain transparent.
      load_draw->SetScissorBox(Rect::MakeWH(width_, height_));
      const Rect full_rect = Rect::MakeSize(Vec2{width_, height_});
      load_draw->InitBatchBounds(MakeItemBounds(full_rect));
    }
  }

  // Give each logical draw its own depth.
  draw->SetClipDepth(state_.GetNextDrawDepth());

  auto* current_pass = draw_passes_.back();
  if (current_pass->first_draw_depth == 0) {
    current_pass->first_draw_depth = draw->GetClipDepth();
  }
  current_pass->draw_ops.emplace_back(draw);
  current_pass->batch_manager.RecordUnbatchedDraw();
}

std::optional<DstTextureCopyInfo> HWLayer::BuildDstTextureCopyInfo(
    const Rect& layer_space_bounds) const {
  return hw_texture_copy_utils::BuildDstTextureCopyInfo(
      layer_space_bounds, width_, height_,
      rt_origin_ == LayerRTOrigin::kBottomLeft);
}

Vec4 HWLayer::BuildDstUVMapping(const Rect& copy_rect) const {
  return hw_texture_copy_utils::BuildDstUVMapping(
      copy_rect, height_, rt_origin_ == LayerRTOrigin::kBottomLeft);
}

void HWLayer::AddClip(HWDraw* draw) {
  const auto& clip_bounds = state_.CurrentClipBounds();

  draw->SetScissorBox(clip_bounds);
  draw->SetColorFormat(GetColorFormat());
  draw->SetColorSpace(GetColorSpace());
  pending_clip_.emplace_back(draw);
  state_.SaveClipOp(draw);
}

void HWLayer::AddRectClip(const skity::Rect& local_rect, const Matrix& matrix) {
  Rect transformed_rect;
  GetLayerPhysicalMatrix(matrix).MapRect(&transformed_rect, local_rect);
  state_.SaveClipBounds(transformed_rect);
}

void HWLayer::Restore() {
  const HWDraw* prev_clip = state_.LastClipDraw();
  state_.Restore();
  if (state_.LastClipDraw() != prev_clip && !draw_passes_.empty()) {
    auto* pass = draw_passes_.back();
    pass->batch_manager.AdvanceClipEpoch(pass->draw_ops.size());
  }
}

void HWLayer::RestoreToCount(int32_t count) {
  const HWDraw* prev_clip = state_.LastClipDraw();
  state_.RestoreToCount(count);
  if (state_.LastClipDraw() != prev_clip && !draw_passes_.empty()) {
    auto* pass = draw_passes_.back();
    pass->batch_manager.AdvanceClipEpoch(pass->draw_ops.size());
  }
}

void HWLayer::FlushPendingClip() {
  if (pending_clip_.empty()) {
    return;
  }
  auto* pass = draw_passes_.back();
  pass->draw_ops.insert(pass->draw_ops.end(), pending_clip_.begin(),
                        pending_clip_.end());
  pending_clip_.clear();
  pass->batch_manager.AdvanceClipEpoch(pass->draw_ops.size());
}

HWDrawState HWLayer::OnPrepare(HWDrawContext* context) {
  state_.FlushClipDepth();

  gpu_device_ = context->gpuContext->GetGPUDevice();

  HWRenderTargetCache::Pool pool(context->gpuContext->GetRenderTargetCache());

  HWDrawContext sub_context;
  sub_context.ctx_scale = context->ctx_scale;
  sub_context.stageBuffer = context->stageBuffer;
  sub_context.static_buffer = context->static_buffer;
  sub_context.pipelineLib = context->pipelineLib;
  sub_context.gpuContext = context->gpuContext;
  sub_context.mvp = FromGLM(glm::ortho(bounds_.Left(), bounds_.Right(),
                                       bounds_.Bottom(), bounds_.Top()));
  sub_context.pool = &pool;
  sub_context.vertex_vector_cache = context->vertex_vector_cache;
  sub_context.index_vector_cache = context->index_vector_cache;
  sub_context.total_clip_depth = state_.GetDrawDepth() + 1;
  sub_context.arena_allocator = context->arena_allocator;
  sub_context.scale = scale_;
  sub_context.target_space = context->target_space;

  for (auto pass : draw_passes_) {
    CollectClipReplayDraws(pass);

    if (pass->emulated_load_info) {
      auto resolve_color_texture = GetResolveColorTexture();
      DEBUG_CHECK(resolve_color_texture != nullptr);
      pass->emulated_load_info->resolve_image->SetTexture(
          std::make_shared<InternalTexture>(resolve_color_texture,
                                            AlphaType::kPremul_AlphaType));
    }

    const HWDraw* emulated_load_draw =
        pass->emulated_load_info ? pass->emulated_load_info->draw : nullptr;
    if (emulated_load_draw) {
      layer_state_ |= pass->emulated_load_info->draw->Prepare(&sub_context);
    }
    for (auto draw : pass->draw_ops) {
      layer_state_ |= draw->Prepare(&sub_context);
    }

    if (pass->dst_texture_copy_info) {
      auto& copy_info = pass->dst_texture_copy_info.value();
      GPUTextureDescriptor desc;
      desc.width = copy_info.copy_region.width;
      desc.height = copy_info.copy_region.height;
      desc.format = GetColorFormat();
      desc.sample_count = 1;
      desc.usage =
          static_cast<GPUTextureUsageMask>(GPUTextureUsage::kCopyDst) |
          static_cast<GPUTextureUsageMask>(GPUTextureUsage::kTextureBinding);
      desc.storage_mode = GPUTextureStorageMode::kPrivate;
      copy_info.texture = gpu_device_->CreateTexture(desc);
      if (!copy_info.texture) {
        LOGE(
            "HWLayer::OnPrepare: failed to allocate dst read copy texture "
            "({}x{}), discarding frame",
            desc.width, desc.height);
        layer_state_ |= HWDrawState::kDrawStateError;
        continue;
      }
      GPUSamplerDescriptor sampler_desc;
      copy_info.sampler = gpu_device_->CreateSampler(sampler_desc);
    }
  }

  if (context->gpuContext->IsForceDepthStencilPipelineState()) {
    layer_state_ |= kDrawStateDepth | kDrawStateStencil;
  }

  // abstract layer no need stencil test and depth for itself, but propagate
  // an error from any child draw/layer to the root layer.
  return layer_state_ & HWDrawState::kDrawStateError;
}

void HWLayer::OnGenerateCommand(HWDrawContext* context, HWDrawState state) {
  HWRenderTargetCache::Pool pool(context->gpuContext->GetRenderTargetCache());

  HWDrawContext sub_context;
  sub_context.ctx_scale = context->ctx_scale;
  sub_context.stageBuffer = context->stageBuffer;
  sub_context.static_buffer = context->static_buffer;
  sub_context.pipelineLib = context->pipelineLib;
  sub_context.gpuContext = context->gpuContext;
  sub_context.mvp = FromGLM(glm::ortho(bounds_.Left(), bounds_.Right(),
                                       bounds_.Bottom(), bounds_.Top()));
  sub_context.pool = &pool;
  sub_context.vertex_vector_cache = context->vertex_vector_cache;
  sub_context.index_vector_cache = context->index_vector_cache;
  sub_context.total_clip_depth = state_.GetDrawDepth() + 1;
  sub_context.arena_allocator = context->arena_allocator;
  sub_context.scale = scale_;
  sub_context.target_space = context->target_space;

  for (auto pass : draw_passes_) {
    const HWDraw* emulated_load_draw =
        pass->emulated_load_info ? pass->emulated_load_info->draw : nullptr;
    if (emulated_load_draw) {
      sub_context.dst_read_texture_copy_info = nullptr;
      pass->emulated_load_info->draw->GenerateCommand(&sub_context,
                                                      layer_state_);
    }
    for (auto draw : pass->draw_ops) {
      sub_context.dst_read_texture_copy_info =
          draw->GetDstReadStrategy() == DstReadStrategy::kTextureCopy
              ? pass->dst_read_texture_copy_info
              : nullptr;
      draw->GenerateCommand(&sub_context, layer_state_);
    }
  }
  sub_context.dst_read_texture_copy_info = nullptr;
}

void HWLayer::CollectClipReplayDraws(HWDrawPass* pass) {
  if (pass->clip_replay_count == 0) {
    return;
  }

  const auto& replay_records = state_.GetClipReplayRecords();
  DEBUG_CHECK(replay_records.size() >= pass->clip_replay_count);

  pass->clip_replay_draws.reserve(pass->clip_replay_count);
  for (size_t i = 0; i < pass->clip_replay_count; ++i) {
    auto* source_draw = replay_records[i].source_draw;
    DEBUG_CHECK(source_draw != nullptr);

    // A clip restored before this split pass gets a smaller depth than any
    // real draw recorded into the new pass. Replaying it is unnecessary
    // because it cannot affect later draws, so we can skip it here.
    if (pass->first_draw_depth != 0 &&
        source_draw->GetClipDepth() < pass->first_draw_depth) {
      continue;
    }

    pass->clip_replay_draws.push_back(source_draw);
  }
}

Matrix HWLayer::GetLayerPhysicalMatrix(const Matrix& matrix) const {
  return bounds_to_physical_matrix_ * matrix;
}

Rect HWLayer::CalculateLayerSpaceBounds(const Rect& local_rect,
                                        const Matrix& matrix) const {
  Rect layer_space_bounds;
  GetLayerPhysicalMatrix(matrix).MapRect(&layer_space_bounds, local_rect);
  return layer_space_bounds;
}

std::shared_ptr<Shader> HWLayer::CreateDrawLayerShader(
    GPUContext* gpu_context, std::shared_ptr<GPUTexture> gpu_texture,
    const Rect& bounds, const SamplingOptions& sampling) const {
  (void)gpu_context;
  if (!gpu_texture) {
    LOGE(
        "HWLayer::CreateDrawLayerShader: gpu_texture is null, skip layer back "
        "draw");
    return {};
  }
  auto texture = std::make_shared<InternalTexture>(
      gpu_texture, AlphaType::kPremul_AlphaType);

  auto image = Image::MakeHWImage(texture, GetColorSpace());
  return CreateDrawLayerShader(image, bounds, sampling);
}

std::shared_ptr<Shader> HWLayer::CreateDrawLayerShader(
    std::shared_ptr<Image> image, const Rect& bounds,
    const SamplingOptions& sampling) const {
  Matrix local_matrix;
  if (rt_origin_ == LayerRTOrigin::kBottomLeft) {
    local_matrix =
        Matrix::Translate(bounds.Left(), bounds.Height() + bounds.Top()) *
        Matrix::Scale(bounds.Width() / image->Width(),
                      -(bounds.Height() / image->Height()));
  } else {
    local_matrix = Matrix::Translate(bounds.Left(), bounds.Top()) *
                   Matrix::Scale(bounds.Width() / image->Width(),
                                 bounds.Height() / image->Height());
  }

  return Shader::MakeShader(image, sampling, TileMode::kDecal, TileMode::kDecal,
                            local_matrix);
}

EmulatedLoadInfo HWLayer::CreateEmulatedLoadInfo() {
  const auto& bounds = GetBounds();
  Path path;
  path.AddRect(bounds);

  Paint paint;
  paint.SetStyle(Paint::kFill_Style);
  std::shared_ptr<DeferredTextureImage> image =
      DeferredTextureImage::MakeDeferredTextureImage(
          FromGPUTextureFormat(GetColorFormat()), width_, height_,
          AlphaType::kPremul_AlphaType);
  // The resolve texture holds target-space encoded pixels.
  image->SetColorSpace(GetColorSpace());
  paint.SetShader(CreateDrawLayerShader(image, bounds));
  paint.SetBlendMode(BlendMode::kSrc);
  // Restore the resolved color in this layer's local coordinate system.
  auto draw = arena_allocator_->Make<HWDynamicPathDraw>(
      Matrix{}, std::move(path), std::move(paint), false, false);

  // Emulated load copies the resolved texture back into the MSAA attachment
  // with device-independent Src blending.
  draw->SetBlendPlan(ResolveCoefficientBlendPlan(BlendMode::kSrc));

  draw->SetSampleCount(GetSampleCount());
  draw->SetColorFormat(GetColorFormat());
  draw->SetColorSpace(GetColorSpace());

  EmulatedLoadInfo load_info;
  load_info.draw = draw;
  load_info.resolve_image = image;
  return load_info;
}

}  // namespace skity
