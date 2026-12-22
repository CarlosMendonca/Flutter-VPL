// Copyright 2026 Carlos Mendonça
// SPDX-License-Identifier: BSD-3-Clause

#include "gl_texture.h"

#if defined(HAVE_GSTREAMER_GL) && HAVE_GSTREAMER_GL

#include <cstdint>
#include <mutex>
#include <utility>
#include <vector>

#include <epoxy/gl.h>
#include <gst/gl/gstglconfig.h>
#include <gst/gl/gstglsyncmeta.h>
#include <gst/video/video.h>

#if defined(GST_GL_HAVE_PLATFORM_EGL) && GST_GL_HAVE_PLATFORM_EGL
#include <epoxy/egl.h>
#include <gst/gl/egl/gstgldisplay_egl.h>
#endif

#include "fallback_policy.h"
#include "gl_resource_tracker.h"

namespace {

alignas(4) constexpr uint8_t kPlaceholderPixel[4] = {0, 0, 0, 0};

// Saves and restores OpenGL pixel-store and 2D-texture binding state around
// glTexImage2D() uploads so Skia's raster-thread GL state is never dirtied.
class ScopedGlUploadState {
 public:
  ScopedGlUploadState() {
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_texture_2d_);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &prev_unpack_alignment_);

    has_unpack_subimage_ = epoxy_is_desktop_gl() || epoxy_gl_version() >= 30 ||
                           epoxy_has_gl_extension("GL_EXT_unpack_subimage");
    if (has_unpack_subimage_) {
      glGetIntegerv(GL_UNPACK_ROW_LENGTH, &prev_unpack_row_length_);
      glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &prev_unpack_skip_pixels_);
      glGetIntegerv(GL_UNPACK_SKIP_ROWS, &prev_unpack_skip_rows_);
    }

    has_pbo_ = epoxy_is_desktop_gl() || epoxy_gl_version() >= 30;
    if (has_pbo_) {
      glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &prev_unpack_pbo_);
      if (prev_unpack_pbo_ != 0) {
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
      }
    }

    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (has_unpack_subimage_) {
      if (prev_unpack_row_length_ != 0) {
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
      }
      if (prev_unpack_skip_pixels_ != 0) {
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
      }
      if (prev_unpack_skip_rows_ != 0) {
        glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
      }
    }
  }

  ~ScopedGlUploadState() {
    if (has_unpack_subimage_) {
      if (prev_unpack_row_length_ != 0) {
        glPixelStorei(GL_UNPACK_ROW_LENGTH, prev_unpack_row_length_);
      }
      if (prev_unpack_skip_pixels_ != 0) {
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, prev_unpack_skip_pixels_);
      }
      if (prev_unpack_skip_rows_ != 0) {
        glPixelStorei(GL_UNPACK_SKIP_ROWS, prev_unpack_skip_rows_);
      }
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, prev_unpack_alignment_);
    if (has_pbo_ && prev_unpack_pbo_ != 0) {
      glBindBuffer(GL_PIXEL_UNPACK_BUFFER,
                   static_cast<GLuint>(prev_unpack_pbo_));
    }
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(prev_texture_2d_));
  }

  ScopedGlUploadState(const ScopedGlUploadState&) = delete;
  ScopedGlUploadState& operator=(const ScopedGlUploadState&) = delete;

 private:
  GLint prev_texture_2d_ = 0;
  GLint prev_unpack_alignment_ = 4;
  GLint prev_unpack_row_length_ = 0;
  GLint prev_unpack_skip_pixels_ = 0;
  GLint prev_unpack_skip_rows_ = 0;
  GLint prev_unpack_pbo_ = 0;
  bool has_unpack_subimage_ = false;
  bool has_pbo_ = false;
};

struct CurrentEglHandles {
  uintptr_t display = 0;
  uintptr_t context = 0;
#if defined(GST_GL_HAVE_PLATFORM_EGL) && GST_GL_HAVE_PLATFORM_EGL
  EGLDisplay raw_display = EGL_NO_DISPLAY;
  EGLContext raw_context = EGL_NO_CONTEXT;
#endif

  bool IsValid() const { return display != 0 && context != 0; }
};

CurrentEglHandles QueryCurrentEglHandles() {
  CurrentEglHandles handles;
#if defined(GST_GL_HAVE_PLATFORM_EGL) && GST_GL_HAVE_PLATFORM_EGL
  EGLDisplay dpy = eglGetCurrentDisplay();
  EGLContext ctx = eglGetCurrentContext();
  if (dpy != EGL_NO_DISPLAY && ctx != EGL_NO_CONTEXT) {
    handles.raw_display = dpy;
    handles.raw_context = ctx;
    handles.display = reinterpret_cast<uintptr_t>(dpy);
    handles.context = reinterpret_cast<uintptr_t>(ctx);
  }
#endif
  return handles;
}

struct GlTextureState {
  std::mutex mutex;
  GstSample* pending_sample = nullptr;
  // Keeps the active GstGLMemory GstBuffer pinned so GStreamer's buffer pool
  // cannot recycle the texture while Flutter/Skia composites this frame.
  // We never keep a GST_MAP_GL GstVideoFrame mapped across frames or threads.
  GstSample* active_sample = nullptr;
  GstGLContext* wrapped_gl_context = nullptr;

  uint32_t current_tex_id = 0;
  uint32_t current_width = 0;
  uint32_t current_height = 0;

  bool probe_completed = false;
  bool gl_permanently_disabled = false;
  std::optional<std::string> fallback_reason;

  // Flutter-owned textures created exclusively on Flutter's raster thread.
  GLuint software_tex_id = 0;
  GLuint placeholder_tex_id = 0;
  uintptr_t owner_egl_display = 0;
  uintptr_t owner_egl_context = 0;

  std::shared_ptr<video_player_linux::FrameBuffer> fallback_frame_buffer;
  video_player_linux::GlProbeCallback on_probe_complete;
  video_player_linux::GlRuntimeErrorCallback on_gl_runtime_error;

  void ReleaseSamplesLocked() {
    if (active_sample != nullptr) {
      gst_sample_unref(active_sample);
      active_sample = nullptr;
    }
    if (pending_sample != nullptr) {
      gst_sample_unref(pending_sample);
      pending_sample = nullptr;
    }
    current_tex_id = 0;
    current_width = 0;
    current_height = 0;
  }

  void ReleaseWrappedContextLocked() {
    if (wrapped_gl_context != nullptr) {
      gst_object_unref(wrapped_gl_context);
      wrapped_gl_context = nullptr;
    }
  }
};

void DrainDeferredTextureDeletesOnCurrentContext(
    const CurrentEglHandles& handles) {
  if (!handles.IsValid()) {
    return;
  }
  const std::vector<uint32_t> stale =
      video_player_linux::GlobalDeferredGlTextureDeleter().DrainForContext(
          handles.display, handles.context);
  if (!stale.empty()) {
    std::vector<GLuint> gl_ids(stale.begin(), stale.end());
    glDeleteTextures(static_cast<GLsizei>(gl_ids.size()), gl_ids.data());
  }
}

void RecordOwnedTextureContext(GlTextureState* state,
                               const CurrentEglHandles& handles) {
  if (handles.IsValid()) {
    state->owner_egl_display = handles.display;
    state->owner_egl_context = handles.context;
  }
}

GLuint EnsurePlaceholderTexture(GlTextureState* state,
                                const CurrentEglHandles& handles) {
  if (state->placeholder_tex_id == 0) {
    ScopedGlUploadState guard;
    glGenTextures(1, &state->placeholder_tex_id);
    RecordOwnedTextureContext(state, handles);
    glBindTexture(GL_TEXTURE_2D, state->placeholder_tex_id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 kPlaceholderPixel);
  }
  return state->placeholder_tex_id;
}

bool TryUploadSoftwareFrame(GlTextureState* state,
                            const CurrentEglHandles& handles,
                            uint32_t* out_name,
                            uint32_t* out_width,
                            uint32_t* out_height) {
  if (state->fallback_frame_buffer == nullptr) {
    return false;
  }
  const auto view = state->fallback_frame_buffer->AcquireReadBuffer();
  if (!view.has_value()) {
    return false;
  }

  ScopedGlUploadState guard;
  if (state->software_tex_id == 0) {
    glGenTextures(1, &state->software_tex_id);
    RecordOwnedTextureContext(state, handles);
  }
  glBindTexture(GL_TEXTURE_2D, state->software_tex_id);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, static_cast<GLsizei>(view->width),
               static_cast<GLsizei>(view->height), 0, GL_RGBA, GL_UNSIGNED_BYTE,
               view->data);

  *out_name = state->software_tex_id;
  *out_width = view->width;
  *out_height = view->height;
  return true;
}

video_player_linux::FlutterGlProbeResult ProbeAndWrapFlutterEglContext(
    GlTextureState* state,
    const CurrentEglHandles& handles) {
  video_player_linux::FlutterGlProbeResult result;
  const auto* raw_renderer = glGetString(GL_RENDERER);
  if (raw_renderer != nullptr) {
    result.renderer_name = reinterpret_cast<const char*>(raw_renderer);
  }

  const video_player_linux::GlContextProbeDecision decision =
      video_player_linux::EvaluateGlContextProbe(handles.IsValid(),
                                                 result.renderer_name);
  if (!decision.usable_for_gl_texture) {
    result.usable_for_gl_texture = false;
    result.fallback_reason = decision.fallback_reason;
    state->gl_permanently_disabled = true;
    state->fallback_reason = decision.fallback_reason;
    video_player_linux::GlobalGlProbeCache().RecordUnavailable(
        decision.fallback_reason);
    return result;
  }

#if defined(GST_GL_HAVE_PLATFORM_EGL) && GST_GL_HAVE_PLATFORM_EGL
  std::string wrap_error;
  GstGLDisplay* gst_display = GST_GL_DISPLAY(
      gst_gl_display_egl_new_with_egl_display(handles.raw_display));
  GstGLContext* gst_context = nullptr;

  if (gst_display != nullptr) {
    GstGLAPI gl_api = gst_gl_context_get_current_gl_api(GST_GL_PLATFORM_EGL,
                                                        nullptr, nullptr);
    if (gl_api == GST_GL_API_NONE) {
      gl_api = epoxy_is_desktop_gl() ? GST_GL_API_OPENGL3 : GST_GL_API_GLES2;
    }
    gst_context = gst_gl_context_new_wrapped(
        gst_display, reinterpret_cast<guintptr>(handles.raw_context),
        GST_GL_PLATFORM_EGL, gl_api);
    if (gst_context != nullptr) {
      g_autoptr(GError) fill_error = nullptr;
      gst_gl_context_activate(gst_context, TRUE);
      const gboolean filled =
          gst_gl_context_fill_info(gst_context, &fill_error);
      gst_gl_context_activate(gst_context, FALSE);
      if (!filled) {
        wrap_error = (fill_error != nullptr && fill_error->message != nullptr)
                         ? std::string("gst_gl_context_fill_info failed: ") +
                               fill_error->message
                         : "gst_gl_context_fill_info failed";
        gst_object_unref(gst_context);
        gst_context = nullptr;
      }
    } else {
      wrap_error = "gst_gl_context_new_wrapped(EGL) returned null";
    }
  } else {
    wrap_error = "gst_gl_display_egl_new_with_egl_display failed";
  }

  if (gst_display != nullptr && gst_context != nullptr) {
    state->ReleaseWrappedContextLocked();
    state->wrapped_gl_context = GST_GL_CONTEXT(gst_object_ref(gst_context));
    result.shared_context.display = gst_display;
    result.shared_context.context = gst_context;
    result.usable_for_gl_texture = true;
    video_player_linux::GlobalGlProbeCache().RecordHardwareGl(
        result.renderer_name);
    return result;
  }

  if (gst_context != nullptr) {
    gst_object_unref(gst_context);
  }
  if (gst_display != nullptr) {
    gst_object_unref(gst_display);
  }

  result.usable_for_gl_texture = false;
  result.fallback_reason =
      wrap_error.empty()
          ? "Failed to wrap Flutter EGL context for GStreamer GL; "
            "using pixel buffer renderer"
          : wrap_error + "; using pixel buffer renderer";
  state->gl_permanently_disabled = true;
  state->fallback_reason = result.fallback_reason;
  video_player_linux::GlobalGlProbeCache().RecordUnavailable(
      result.fallback_reason);
  return result;
#else
  result.usable_for_gl_texture = false;
  result.fallback_reason =
      "GStreamer GL built without EGL platform support; "
      "using pixel buffer renderer";
  state->gl_permanently_disabled = true;
  state->fallback_reason = result.fallback_reason;
  video_player_linux::GlobalGlProbeCache().RecordUnavailable(
      result.fallback_reason);
  return result;
#endif
}

void DeleteOrDeferOwnedTexture(GLuint* tex_id,
                               uintptr_t owner_display,
                               uintptr_t owner_context,
                               const CurrentEglHandles& current) {
  if (*tex_id == 0) {
    return;
  }
  const GLuint id = *tex_id;
  *tex_id = 0;

  if (owner_display != 0 && owner_context != 0) {
    if (current.display == owner_display && current.context == owner_context) {
      glDeleteTextures(1, &id);
    } else {
      // Never invoke glDeleteTextures() without Flutter's owning EGLContext
      // current (e.g. during finalize() on the GTK main thread). Reclaim it
      // safely on the next populate() call for this exact EGLContext.
      video_player_linux::GlobalDeferredGlTextureDeleter().Enqueue(
          owner_display, owner_context, id);
    }
  }
}

}  // namespace

struct _VplGlTexture {
  FlTextureGL parent_instance;
  GlTextureState* state;
};

G_DEFINE_TYPE(VplGlTexture, vpl_gl_texture, fl_texture_gl_get_type())

static gboolean vpl_gl_texture_populate(FlTextureGL* texture,
                                        uint32_t* target,
                                        uint32_t* name,
                                        uint32_t* width,
                                        uint32_t* height,
                                        GError** /*error*/) {
  auto* self = VPL_GL_TEXTURE(texture);
  if (self->state == nullptr) {
    return FALSE;
  }

  const CurrentEglHandles current_egl = QueryCurrentEglHandles();
  DrainDeferredTextureDeletesOnCurrentContext(current_egl);

  video_player_linux::GlProbeCallback probe_cb;
  video_player_linux::FlutterGlProbeResult probe_result;
  bool fire_probe_cb = false;

  video_player_linux::GlRuntimeErrorCallback runtime_error_cb;
  std::string runtime_error_reason;

  {
    GlTextureState* st = self->state;
    std::lock_guard<std::mutex> lock(st->mutex);

    // 1. Lazily probe Flutter's real EGLContext on the raster thread once.
    if (!st->probe_completed) {
      st->probe_completed = true;
      if (!st->gl_permanently_disabled) {
        probe_result = ProbeAndWrapFlutterEglContext(st, current_egl);
        probe_cb = std::move(st->on_probe_complete);
        fire_probe_cb = static_cast<bool>(probe_cb);
      }
    }

    // 2. If GL texture sharing is active and a new GstGLMemory sample arrived,
    //    synchronize via GstGLSyncMeta, map+unmap immediately on the raster
    //    thread, and defensively validate glIsTexture(tex_id).
    if (!st->gl_permanently_disabled && st->pending_sample != nullptr) {
      GstSample* next_sample = st->pending_sample;
      st->pending_sample = nullptr;

      GstCaps* caps = gst_sample_get_caps(next_sample);
      GstBuffer* buffer = gst_sample_get_buffer(next_sample);
      GstVideoInfo vinfo;
      if (caps != nullptr && buffer != nullptr &&
          gst_video_info_from_caps(&vinfo, caps)) {
        if (GstGLSyncMeta* sync_meta = gst_buffer_get_gl_sync_meta(buffer)) {
          if (st->wrapped_gl_context != nullptr) {
            gst_gl_context_activate(st->wrapped_gl_context, TRUE);
            gst_gl_sync_meta_wait(sync_meta, st->wrapped_gl_context);
            gst_gl_context_activate(st->wrapped_gl_context, FALSE);
          }
        }

        GLuint mapped_tex_id = 0;
        GstVideoFrame mapped_frame{};
        if (gst_video_frame_map(
                &mapped_frame, &vinfo, buffer,
                static_cast<GstMapFlags>(GST_MAP_READ | GST_MAP_GL))) {
          mapped_tex_id = *static_cast<const guint*>(
              GST_VIDEO_FRAME_PLANE_DATA(&mapped_frame, 0));
          // Unmap immediately on Flutter's raster thread; keeping
          // `active_sample` pinned prevents the pool from recycling the
          // texture while Flutter composites this frame, and ensures
          // finalize() on the GTK main thread never unmaps a GST_MAP_GL frame.
          gst_video_frame_unmap(&mapped_frame);
        }

        if (mapped_tex_id != 0 && glIsTexture(mapped_tex_id) == GL_TRUE) {
          if (st->active_sample != nullptr) {
            gst_sample_unref(st->active_sample);
          }
          st->active_sample = next_sample;
          st->current_tex_id = mapped_tex_id;
          st->current_width =
              static_cast<uint32_t>(GST_VIDEO_INFO_WIDTH(&vinfo));
          st->current_height =
              static_cast<uint32_t>(GST_VIDEO_INFO_HEIGHT(&vinfo));

          // Reclaim any temporary software-upload texture now that zero-copy
          // GL frames are flowing.
          if (st->software_tex_id != 0) {
            glDeleteTextures(1, &st->software_tex_id);
            st->software_tex_id = 0;
          }
        } else {
          // NEVER hand an unrecognized/unshared texture ID to Flutter/Skia.
          gst_sample_unref(next_sample);
          st->ReleaseSamplesLocked();
          st->gl_permanently_disabled = true;
          const std::string reject_reason =
              "Unshared OpenGL texture ID rejected in Flutter context "
              "(glIsTexture returned GL_FALSE); using pixel buffer renderer";
          st->fallback_reason = reject_reason;
          video_player_linux::GlobalGlProbeCache().RecordUnavailable(
              reject_reason);
          runtime_error_reason = reject_reason;
          runtime_error_cb = std::move(st->on_gl_runtime_error);
        }
      } else {
        gst_sample_unref(next_sample);
      }
    }

    // 3. Return validated shared GstGLMemory texture if active.
    bool populated = false;
    if (!st->gl_permanently_disabled && st->active_sample != nullptr &&
        st->current_tex_id != 0 && st->current_width > 0 &&
        st->current_height > 0) {
      if (glIsTexture(st->current_tex_id) == GL_TRUE) {
        *target = GL_TEXTURE_2D;
        *name = st->current_tex_id;
        *width = st->current_width;
        *height = st->current_height;
        populated = true;
      } else {
        // Defensive guard: active texture became invalid in Flutter's context.
        st->ReleaseSamplesLocked();
        st->gl_permanently_disabled = true;
        const std::string reject_reason =
            "Active OpenGL texture ID no longer valid in Flutter context; "
            "using pixel buffer renderer";
        st->fallback_reason = reject_reason;
        video_player_linux::GlobalGlProbeCache().RecordUnavailable(
            reject_reason);
        runtime_error_reason = reject_reason;
        runtime_error_cb = std::move(st->on_gl_runtime_error);
      }
    }

    // 4. Safe Flutter-owned CPU-RGBA upload path (used during initial probe,
    //    on software GL renderers, or after any GL fallback).
    if (!populated) {
      uint32_t uploaded_name = 0;
      uint32_t uploaded_w = 0;
      uint32_t uploaded_h = 0;
      if (TryUploadSoftwareFrame(st, current_egl, &uploaded_name, &uploaded_w,
                                 &uploaded_h)) {
        *target = GL_TEXTURE_2D;
        *name = uploaded_name;
        *width = uploaded_w;
        *height = uploaded_h;
      } else {
        *target = GL_TEXTURE_2D;
        *name = EnsurePlaceholderTexture(st, current_egl);
        *width = 1;
        *height = 1;
      }
    }
  }

  // Invoke player callbacks strictly outside `st->mutex`.
  if (fire_probe_cb) {
    probe_cb(std::move(probe_result));
  }
  if (runtime_error_cb) {
    runtime_error_cb(std::move(runtime_error_reason));
  }
  return TRUE;
}

static void vpl_gl_texture_finalize(GObject* object) {
  auto* self = VPL_GL_TEXTURE(object);
  if (self->state != nullptr) {
    const CurrentEglHandles current_egl = QueryCurrentEglHandles();
    {
      std::lock_guard<std::mutex> lock(self->state->mutex);
      self->state->on_probe_complete = nullptr;
      self->state->on_gl_runtime_error = nullptr;
      // Only unrefs GstSamples (never unmaps GST_MAP_GL on the GTK main
      // thread) and unrefs wrapped GstGLContext.
      self->state->ReleaseSamplesLocked();
      self->state->ReleaseWrappedContextLocked();

      DeleteOrDeferOwnedTexture(&self->state->software_tex_id,
                                self->state->owner_egl_display,
                                self->state->owner_egl_context, current_egl);
      DeleteOrDeferOwnedTexture(&self->state->placeholder_tex_id,
                                self->state->owner_egl_display,
                                self->state->owner_egl_context, current_egl);
    }
    delete self->state;
    self->state = nullptr;
  }
  G_OBJECT_CLASS(vpl_gl_texture_parent_class)->finalize(object);
}

static void vpl_gl_texture_class_init(VplGlTextureClass* klass) {
  G_OBJECT_CLASS(klass)->finalize = vpl_gl_texture_finalize;
  FL_TEXTURE_GL_CLASS(klass)->populate = vpl_gl_texture_populate;
}

static void vpl_gl_texture_init(VplGlTexture* self) { self->state = nullptr; }

VplGlTexture* vpl_gl_texture_new(
    std::shared_ptr<video_player_linux::FrameBuffer> fallback_frame_buffer,
    video_player_linux::GlProbeCallback on_probe_complete,
    video_player_linux::GlRuntimeErrorCallback on_gl_runtime_error) {
  auto* self = VPL_GL_TEXTURE(g_object_new(VPL_TYPE_GL_TEXTURE, nullptr));
  self->state = new GlTextureState();
  self->state->fallback_frame_buffer = std::move(fallback_frame_buffer);
  self->state->on_probe_complete = std::move(on_probe_complete);
  self->state->on_gl_runtime_error = std::move(on_gl_runtime_error);
  return self;
}

void vpl_gl_texture_set_sample(VplGlTexture* texture, GstSample* sample) {
  if (texture == nullptr || texture->state == nullptr || sample == nullptr) {
    return;
  }
  std::lock_guard<std::mutex> lock(texture->state->mutex);
  if (texture->state->gl_permanently_disabled) {
    return;
  }
  if (texture->state->pending_sample != nullptr) {
    gst_sample_unref(texture->state->pending_sample);
  }
  texture->state->pending_sample = gst_sample_ref(sample);
}

void vpl_gl_texture_enable_software_upload(VplGlTexture* texture) {
  if (texture == nullptr || texture->state == nullptr) {
    return;
  }
  std::lock_guard<std::mutex> lock(texture->state->mutex);
  texture->state->gl_permanently_disabled = true;
  texture->state->on_probe_complete = nullptr;
  texture->state->on_gl_runtime_error = nullptr;
  texture->state->ReleaseSamplesLocked();
}

void vpl_gl_texture_clear(VplGlTexture* texture) {
  if (texture == nullptr || texture->state == nullptr) {
    return;
  }
  std::lock_guard<std::mutex> lock(texture->state->mutex);
  texture->state->on_probe_complete = nullptr;
  texture->state->on_gl_runtime_error = nullptr;
  texture->state->ReleaseSamplesLocked();
  texture->state->ReleaseWrappedContextLocked();
}

std::optional<std::string> vpl_gl_texture_get_fallback_reason(
    VplGlTexture* texture) {
  if (texture == nullptr || texture->state == nullptr) {
    return std::nullopt;
  }
  std::lock_guard<std::mutex> lock(texture->state->mutex);
  return texture->state->fallback_reason;
}

namespace video_player_linux {

FlutterGstGlContext::~FlutterGstGlContext() { Reset(); }

FlutterGstGlContext::FlutterGstGlContext(FlutterGstGlContext&& other) noexcept
    : display(other.display), context(other.context) {
  other.display = nullptr;
  other.context = nullptr;
}

FlutterGstGlContext& FlutterGstGlContext::operator=(
    FlutterGstGlContext&& other) noexcept {
  if (this != &other) {
    Reset();
    display = other.display;
    context = other.context;
    other.display = nullptr;
    other.context = nullptr;
  }
  return *this;
}

void FlutterGstGlContext::Reset() {
  if (context != nullptr) {
    gst_object_unref(context);
    context = nullptr;
  }
  if (display != nullptr) {
    gst_object_unref(display);
    display = nullptr;
  }
}

}  // namespace video_player_linux

#endif  // HAVE_GSTREAMER_GL
