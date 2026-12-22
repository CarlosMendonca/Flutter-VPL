// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "pixel_buffer_texture.h"

#include <cstdint>
#include <utility>

struct _VplPixelBufferTexture {
  FlPixelBufferTexture parent_instance;
  std::shared_ptr<video_player_linux::FrameBuffer>* frame_buffer;
};

G_DEFINE_TYPE(VplPixelBufferTexture,
              vpl_pixel_buffer_texture,
              fl_pixel_buffer_texture_get_type())

namespace {

// Returned before the first decoded video frame arrives so Flutter never logs
// a texture copy error while prerolling.
alignas(4) constexpr uint8_t kPlaceholderPixel[4] = {0, 0, 0, 0};

gboolean vpl_pixel_buffer_texture_copy_pixels(FlPixelBufferTexture* texture,
                                              const uint8_t** out_buffer,
                                              uint32_t* width,
                                              uint32_t* height,
                                              GError** /*error*/) {
  auto* self = VPL_PIXEL_BUFFER_TEXTURE(texture);
  if (self->frame_buffer != nullptr && *self->frame_buffer != nullptr) {
    const auto view = (*self->frame_buffer)->AcquireReadBuffer();
    if (view.has_value()) {
      *out_buffer = view->data;
      *width = view->width;
      *height = view->height;
      return TRUE;
    }
  }

  *out_buffer = kPlaceholderPixel;
  *width = 1;
  *height = 1;
  return TRUE;
}

void vpl_pixel_buffer_texture_finalize(GObject* object) {
  auto* self = VPL_PIXEL_BUFFER_TEXTURE(object);
  delete self->frame_buffer;
  self->frame_buffer = nullptr;
  G_OBJECT_CLASS(vpl_pixel_buffer_texture_parent_class)->finalize(object);
}

}  // namespace

static void vpl_pixel_buffer_texture_class_init(
    VplPixelBufferTextureClass* klass) {
  G_OBJECT_CLASS(klass)->finalize = vpl_pixel_buffer_texture_finalize;
  FL_PIXEL_BUFFER_TEXTURE_CLASS(klass)->copy_pixels =
      vpl_pixel_buffer_texture_copy_pixels;
}

static void vpl_pixel_buffer_texture_init(VplPixelBufferTexture* self) {
  self->frame_buffer = nullptr;
}

VplPixelBufferTexture* vpl_pixel_buffer_texture_new(
    std::shared_ptr<video_player_linux::FrameBuffer> frame_buffer) {
  auto* self = VPL_PIXEL_BUFFER_TEXTURE(
      g_object_new(VPL_TYPE_PIXEL_BUFFER_TEXTURE, nullptr));
  self->frame_buffer =
      new std::shared_ptr<video_player_linux::FrameBuffer>(
          std::move(frame_buffer));
  return self;
}
