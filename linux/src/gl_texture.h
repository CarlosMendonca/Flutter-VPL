// Copyright 2026 Carlos Mendonça
// SPDX-License-Identifier: BSD-3-Clause

#ifndef VIDEO_PLAYER_LINUX_GL_TEXTURE_H_
#define VIDEO_PLAYER_LINUX_GL_TEXTURE_H_

#include <flutter_linux/flutter_linux.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "frame_buffer.h"

#if defined(HAVE_GSTREAMER_GL) && HAVE_GSTREAMER_GL

#include <gst/gl/gl.h>
#include <gst/gst.h>

namespace video_player_linux {

// Encapsulates a GstGLDisplay and wrapped GstGLContext created from Flutter's
// real EGLDisplay/EGLContext on the raster thread (inside
// FlTextureGL::populate). Never wraps GTK/GDK contexts, which do not belong
// to Flutter's EGL share group.
struct FlutterGstGlContext {
  GstGLDisplay* display = nullptr;
  GstGLContext* context = nullptr;

  FlutterGstGlContext() = default;
  ~FlutterGstGlContext();

  FlutterGstGlContext(const FlutterGstGlContext&) = delete;
  FlutterGstGlContext& operator=(const FlutterGstGlContext&) = delete;
  FlutterGstGlContext(FlutterGstGlContext&& other) noexcept;
  FlutterGstGlContext& operator=(FlutterGstGlContext&& other) noexcept;

  void Reset();
  bool IsValid() const { return display != nullptr && context != nullptr; }
};

// Result produced once on Flutter's raster thread during the first
// FlTextureGL::populate() invocation.
struct FlutterGlProbeResult {
  bool usable_for_gl_texture = false;
  std::string renderer_name;
  std::string fallback_reason;
  FlutterGstGlContext shared_context;
};

using GlProbeCallback = std::function<void(FlutterGlProbeResult)>;
using GlRuntimeErrorCallback = std::function<void(std::string)>;

}  // namespace video_player_linux

G_BEGIN_DECLS

#define VPL_TYPE_GL_TEXTURE (vpl_gl_texture_get_type())
G_DECLARE_FINAL_TYPE(VplGlTexture, vpl_gl_texture, VPL, GL_TEXTURE, FlTextureGL)

G_END_DECLS

// Creates a Flutter FlTextureGL that lazily probes Flutter's real EGLContext on
// the raster thread before enabling GstGLMemory zero-copy sharing. Starts in
// safe Flutter-owned CPU-upload mode (reading from `fallback_frame_buffer`) so
// it can never return a texture ID from an unshared OpenGL context.
VplGlTexture* vpl_gl_texture_new(
    std::shared_ptr<video_player_linux::FrameBuffer> fallback_frame_buffer,
    video_player_linux::GlProbeCallback on_probe_complete = nullptr,
    video_player_linux::GlRuntimeErrorCallback on_gl_runtime_error = nullptr);

// Publishes a new GstGLMemory RGBA sample from GStreamer's streaming thread.
// Ignored if GL mode has been permanently disabled on this texture.
void vpl_gl_texture_set_sample(VplGlTexture* texture, GstSample* sample);

// Permanently switches this texture to upload CPU RGBA frames from its
// FrameBuffer into a Flutter-owned GL_TEXTURE_2D inside populate().
void vpl_gl_texture_enable_software_upload(VplGlTexture* texture);

// Releases pinned GStreamer samples and detaches callbacks prior to teardown.
void vpl_gl_texture_clear(VplGlTexture* texture);

// Returns the fallback diagnostic reason if the raster-thread probe or
// glIsTexture() safety guard rejected GL texture sharing on this instance.
std::optional<std::string> vpl_gl_texture_get_fallback_reason(
    VplGlTexture* texture);

#endif  // HAVE_GSTREAMER_GL

#endif  // VIDEO_PLAYER_LINUX_GL_TEXTURE_H_
