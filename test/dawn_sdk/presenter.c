// Copyright 2021 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include <skity/c/skity_canvas.h>

#include "webgpu_calls.h"

static int PresentFrames(skity_presenter presenter, uint32_t width,
                         uint32_t height, float scale) {
  skity_surface frame = NULL;
  if (skity_presenter_acquire_next_surface(presenter, 2, 1, &frame) ==
      SKITY_SUCCESS) {
    skity_surface_destroy(frame);
    return 12;
  }
  for (int i = 0; i < 4; ++i) {
    if (i == 2) {
      if (skity_presenter_resize(presenter, 0, 0) == SKITY_SUCCESS ||
          skity_presenter_get_width(presenter) != width ||
          skity_presenter_resize(presenter, width + 32, height) !=
              SKITY_SUCCESS ||
          skity_presenter_get_width(presenter) != width + 32 ||
          skity_presenter_get_height(presenter) != height) {
        return 13;
      }
    }
    if (skity_presenter_acquire_next_surface(presenter, i < 2 ? 1 : 4, scale,
                                             &frame) != SKITY_SUCCESS) {
      return 14;
    }
    if (i == 0) {
      skity_surface second = NULL;
      skity_result status =
          skity_presenter_acquire_next_surface(presenter, 1, 1, &second);
      skity_surface_destroy(frame);
      if (status == SKITY_SUCCESS) {
        skity_surface_destroy(second);
        return 15;
      }
      continue;
    }
    skity_canvas canvas = skity_surface_lock_canvas(frame, 1);
    if (!canvas) {
      skity_surface_destroy(frame);
      return 16;
    }
    skity_canvas_draw_color(canvas, 0xff123456, SKITY_BLEND_MODE_SRC);
    skity_canvas_flush(canvas);
    skity_canvas_destroy(canvas);
    skity_surface_flush(frame);
    if (skity_presenter_present(presenter, &frame) != SKITY_SUCCESS || frame) {
      return 17;
    }
  }
  return 0;
}

int TestPresenter(skity_context context, WGPUSurface surface, uint32_t width,
                  uint32_t height, float scale) {
  skity_presenter_create_info_webgpu web = {
      SKITY_STRUCTURE_TYPE_PRESENTER_CREATE_INFO_WEBGPU, NULL, surface};
  skity_presenter_create_info info = {
      SKITY_STRUCTURE_TYPE_PRESENTER_CREATE_INFO, &web, width, height};
  skity_presenter presenter = NULL;
  skity_result status = skity_presenter_create(context, &info, &presenter);
  if (status != SKITY_SUCCESS) return 11;
  int result = PresentFrames(presenter, width, height, scale);
  skity_presenter_destroy(presenter);
  return result;
}
