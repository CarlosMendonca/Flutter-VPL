// Copyright 2026 Carlos Mendonça
// SPDX-License-Identifier: BSD-3-Clause

#ifndef VIDEO_PLAYER_LINUX_PIXEL_BUFFER_TEXTURE_H_
#define VIDEO_PLAYER_LINUX_PIXEL_BUFFER_TEXTURE_H_

#include <flutter_linux/flutter_linux.h>

#include <memory>

#include "frame_buffer.h"

G_BEGIN_DECLS

#define VPL_TYPE_PIXEL_BUFFER_TEXTURE (vpl_pixel_buffer_texture_get_type())
G_DECLARE_FINAL_TYPE(VplPixelBufferTexture,
                     vpl_pixel_buffer_texture,
                     VPL,
                     PIXEL_BUFFER_TEXTURE,
                     FlPixelBufferTexture)

G_END_DECLS

// Creates a Flutter FlPixelBufferTexture backed by `frame_buffer`.
VplPixelBufferTexture* vpl_pixel_buffer_texture_new(
    std::shared_ptr<video_player_linux::FrameBuffer> frame_buffer);

#endif  // VIDEO_PLAYER_LINUX_PIXEL_BUFFER_TEXTURE_H_
