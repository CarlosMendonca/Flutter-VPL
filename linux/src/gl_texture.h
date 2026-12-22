// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VIDEO_PLAYER_LINUX_GL_TEXTURE_H_
#define VIDEO_PLAYER_LINUX_GL_TEXTURE_H_

#include <flutter_linux/flutter_linux.h>

#include <memory>
#include <string>

#include "frame_buffer.h"

#if defined(HAVE_GSTREAMER_GL) && HAVE_GSTREAMER_GL

#include <gst/gl/gl.h>
#include <gst/gst.h>

G_BEGIN_DECLS

#define VPL_TYPE_GL_TEXTURE (vpl_gl_texture_get_type())
G_DECLARE_FINAL_TYPE(VplGlTexture, vpl_gl_texture, VPL, GL_TEXTURE, FlTextureGL)

G_END_DECLS

// Creates a Flutter FlTextureGL capable of zero-copy GstGLMemory texture
// sharing as well as seamless mid-flight upload from a fallback FrameBuffer if
// GStreamer GL fails at runtime without invalidating the Flutter textureId.
VplGlTexture* vpl_gl_texture_new(
    std::shared_ptr<video_player_linux::FrameBuffer> fallback_frame_buffer);

// Publishes a new GstGLMemory RGBA sample from GStreamer's streaming thread.
void vpl_gl_texture_set_sample(VplGlTexture* texture, GstSample* sample);

// Switches this texture to upload CPU RGBA frames from its FrameBuffer via
// glTexImage2D (used if runtime GL->pixel_buffer fallback occurs after create).
void vpl_gl_texture_enable_software_upload(VplGlTexture* texture);

// Releases pinned GStreamer samples prior to pipeline teardown.
void vpl_gl_texture_clear(VplGlTexture* texture);

namespace video_player_linux {

// Encapsulates a GstGLDisplay and wrapped GstGLContext shared with Flutter's
// OpenGL context (Wayland/EGL or X11/GLX/EGL).
struct SharedGstGlContext {
  GstGLDisplay* display = nullptr;
  GstGLContext* context = nullptr;
  // Keeps the underlying EGLContext/GLXContext alive for the entire lifetime
  // of the wrapped GstGLContext.
  GdkGLContext* gdk_context = nullptr;

  SharedGstGlContext() = default;
  ~SharedGstGlContext();

  SharedGstGlContext(const SharedGstGlContext&) = delete;
  SharedGstGlContext& operator=(const SharedGstGlContext&) = delete;
  SharedGstGlContext(SharedGstGlContext&& other) noexcept;
  SharedGstGlContext& operator=(SharedGstGlContext&& other) noexcept;

  void Reset();
};

// Probes the Flutter FlView's GDK window/display and attempts to wrap a shared
// GstGLContext (Wayland/EGL or X11/GLX/EGL). On any failure (headless mode,
// Xvfb without GL, unsupported display backend), populates `out_reason` and
// returns false cleanly so FallbackPolicy degrades to pixel_buffer rendering.
bool TryCreateSharedGstGlContext(FlView* view,
                                 SharedGstGlContext* out_context,
                                 std::string* out_reason);

}  // namespace video_player_linux

#endif  // HAVE_GSTREAMER_GL

#endif  // VIDEO_PLAYER_LINUX_GL_TEXTURE_H_
