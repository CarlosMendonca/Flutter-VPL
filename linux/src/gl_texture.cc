// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "gl_texture.h"

#if defined(HAVE_GSTREAMER_GL) && HAVE_GSTREAMER_GL

#include <cstdint>
#include <mutex>
#include <utility>

#include <epoxy/gl.h>
#include <gdk/gdk.h>
#include <gst/gl/gstglconfig.h>
#include <gst/video/video.h>
#include <gtk/gtk.h>

#if defined(GST_GL_HAVE_PLATFORM_EGL) && GST_GL_HAVE_PLATFORM_EGL
#include <epoxy/egl.h>
#include <gst/gl/egl/gstgldisplay_egl.h>
#endif

#if defined(GDK_WINDOWING_WAYLAND)
#include <gdk/gdkwayland.h>
#endif

#if defined(GDK_WINDOWING_X11)
#include <gdk/gdkx.h>
#if defined(GST_GL_HAVE_PLATFORM_GLX) && GST_GL_HAVE_PLATFORM_GLX
#include <epoxy/glx.h>
#endif
#if defined(GST_GL_HAVE_WINDOW_X11) && GST_GL_HAVE_WINDOW_X11
#include <gst/gl/x11/gstgldisplay_x11.h>
#endif
#endif

namespace {

alignas(4) constexpr uint8_t kPlaceholderPixel[4] = {0, 0, 0, 0};

struct GlTextureState {
  std::mutex mutex;
  GstSample* pending_sample = nullptr;
  GstSample* active_sample = nullptr;
  GstVideoFrame active_frame{};
  bool has_mapped_frame = false;
  uint32_t current_tex_id = 0;
  uint32_t current_width = 0;
  uint32_t current_height = 0;
  bool use_software_upload = false;
  GLuint software_tex_id = 0;
  GLuint placeholder_tex_id = 0;
  std::shared_ptr<video_player_linux::FrameBuffer> fallback_frame_buffer;

  void UnmapActiveLocked() {
    if (has_mapped_frame) {
      gst_video_frame_unmap(&active_frame);
      has_mapped_frame = false;
    }
    if (active_sample != nullptr) {
      gst_sample_unref(active_sample);
      active_sample = nullptr;
    }
    current_tex_id = 0;
    current_width = 0;
    current_height = 0;
  }

  void ClearAllLocked() {
    UnmapActiveLocked();
    if (pending_sample != nullptr) {
      gst_sample_unref(pending_sample);
      pending_sample = nullptr;
    }
  }
};

GLuint EnsurePlaceholderTexture(GlTextureState* state) {
  if (state->placeholder_tex_id == 0) {
    glGenTextures(1, &state->placeholder_tex_id);
    glBindTexture(GL_TEXTURE_2D, state->placeholder_tex_id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 kPlaceholderPixel);
    glBindTexture(GL_TEXTURE_2D, 0);
  }
  return state->placeholder_tex_id;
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

  GlTextureState* st = self->state;
  std::lock_guard<std::mutex> lock(st->mutex);

  if (st->use_software_upload) {
    if (st->fallback_frame_buffer != nullptr) {
      const auto view = st->fallback_frame_buffer->AcquireReadBuffer();
      if (view.has_value()) {
        if (st->software_tex_id == 0) {
          glGenTextures(1, &st->software_tex_id);
        }
        glBindTexture(GL_TEXTURE_2D, st->software_tex_id);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8,
                     static_cast<GLsizei>(view->width),
                     static_cast<GLsizei>(view->height), 0, GL_RGBA,
                     GL_UNSIGNED_BYTE, view->data);
        glBindTexture(GL_TEXTURE_2D, 0);
        *target = GL_TEXTURE_2D;
        *name = st->software_tex_id;
        *width = view->width;
        *height = view->height;
        return TRUE;
      }
    }
    *target = GL_TEXTURE_2D;
    *name = EnsurePlaceholderTexture(st);
    *width = 1;
    *height = 1;
    return TRUE;
  }

  // Promote newly arrived GstGLMemory sample if available.
  if (st->pending_sample != nullptr) {
    GstSample* next_sample = st->pending_sample;
    st->pending_sample = nullptr;

    GstCaps* caps = gst_sample_get_caps(next_sample);
    GstBuffer* buffer = gst_sample_get_buffer(next_sample);
    GstVideoInfo vinfo;
    if (caps != nullptr && buffer != nullptr &&
        gst_video_info_from_caps(&vinfo, caps)) {
      GstVideoFrame mapped_frame{};
      if (gst_video_frame_map(
              &mapped_frame, &vinfo, buffer,
              static_cast<GstMapFlags>(GST_MAP_READ | GST_MAP_GL))) {
        st->UnmapActiveLocked();
        st->active_sample = next_sample;
        st->active_frame = mapped_frame;
        st->has_mapped_frame = true;
        st->current_tex_id =
            *static_cast<const guint*>(GST_VIDEO_FRAME_PLANE_DATA(&st->active_frame, 0));
        st->current_width =
            static_cast<uint32_t>(GST_VIDEO_INFO_WIDTH(&vinfo));
        st->current_height =
            static_cast<uint32_t>(GST_VIDEO_INFO_HEIGHT(&vinfo));
      } else {
        gst_sample_unref(next_sample);
      }
    } else {
      gst_sample_unref(next_sample);
    }
  }

  if (st->has_mapped_frame && st->current_tex_id != 0 &&
      st->current_width > 0 && st->current_height > 0) {
    *target = GL_TEXTURE_2D;
    *name = st->current_tex_id;
    *width = st->current_width;
    *height = st->current_height;
    return TRUE;
  }

  *target = GL_TEXTURE_2D;
  *name = EnsurePlaceholderTexture(st);
  *width = 1;
  *height = 1;
  return TRUE;
}

static void vpl_gl_texture_finalize(GObject* object) {
  auto* self = VPL_GL_TEXTURE(object);
  if (self->state != nullptr) {
    {
      std::lock_guard<std::mutex> lock(self->state->mutex);
      self->state->ClearAllLocked();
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

static void vpl_gl_texture_init(VplGlTexture* self) {
  self->state = nullptr;
}

VplGlTexture* vpl_gl_texture_new(
    std::shared_ptr<video_player_linux::FrameBuffer> fallback_frame_buffer) {
  auto* self = VPL_GL_TEXTURE(g_object_new(VPL_TYPE_GL_TEXTURE, nullptr));
  self->state = new GlTextureState();
  self->state->fallback_frame_buffer = std::move(fallback_frame_buffer);
  return self;
}

void vpl_gl_texture_set_sample(VplGlTexture* texture, GstSample* sample) {
  if (texture == nullptr || texture->state == nullptr || sample == nullptr) {
    return;
  }
  std::lock_guard<std::mutex> lock(texture->state->mutex);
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
  texture->state->use_software_upload = true;
  texture->state->ClearAllLocked();
}

void vpl_gl_texture_clear(VplGlTexture* texture) {
  if (texture == nullptr || texture->state == nullptr) {
    return;
  }
  std::lock_guard<std::mutex> lock(texture->state->mutex);
  texture->state->ClearAllLocked();
}

namespace video_player_linux {

SharedGstGlContext::~SharedGstGlContext() { Reset(); }

SharedGstGlContext::SharedGstGlContext(SharedGstGlContext&& other) noexcept
    : display(other.display),
      context(other.context),
      gdk_context(other.gdk_context) {
  other.display = nullptr;
  other.context = nullptr;
  other.gdk_context = nullptr;
}

SharedGstGlContext& SharedGstGlContext::operator=(
    SharedGstGlContext&& other) noexcept {
  if (this != &other) {
    Reset();
    display = other.display;
    context = other.context;
    gdk_context = other.gdk_context;
    other.display = nullptr;
    other.context = nullptr;
    other.gdk_context = nullptr;
  }
  return *this;
}

void SharedGstGlContext::Reset() {
  if (context != nullptr) {
    gst_object_unref(context);
    context = nullptr;
  }
  if (display != nullptr) {
    gst_object_unref(display);
    display = nullptr;
  }
  if (gdk_context != nullptr) {
    g_object_unref(gdk_context);
    gdk_context = nullptr;
  }
}

bool TryCreateSharedGstGlContext(FlView* view,
                                 SharedGstGlContext* out_context,
                                 std::string* out_reason) {
  if (out_context == nullptr) {
    return false;
  }
  out_context->Reset();

  if (view == nullptr) {
    if (out_reason != nullptr) {
      *out_reason = "Flutter FlView unavailable (headless engine mode)";
    }
    return false;
  }

  GtkWidget* widget = GTK_WIDGET(view);
  GdkWindow* gdk_window = gtk_widget_get_window(widget);
  GdkDisplay* gdk_display = gtk_widget_get_display(widget);
  if (gdk_window == nullptr || gdk_display == nullptr) {
    if (out_reason != nullptr) {
      *out_reason = "GDK window or display not realized yet";
    }
    return false;
  }

  g_autoptr(GError) gdk_error = nullptr;
  g_autoptr(GdkGLContext) gdk_gl_ctx =
      gdk_window_create_gl_context(gdk_window, &gdk_error);
  if (gdk_gl_ctx == nullptr) {
    if (out_reason != nullptr) {
      *out_reason = (gdk_error != nullptr && gdk_error->message != nullptr)
                        ? std::string("GDK OpenGL context creation failed: ") +
                              gdk_error->message
                        : "GDK OpenGL context creation failed";
    }
    return false;
  }

  if (!gdk_gl_context_realize(gdk_gl_ctx, &gdk_error)) {
    if (out_reason != nullptr) {
      *out_reason = (gdk_error != nullptr && gdk_error->message != nullptr)
                        ? std::string("GDK OpenGL context realize failed: ") +
                              gdk_error->message
                        : "GDK OpenGL context realize failed";
    }
    return false;
  }

  gdk_gl_context_make_current(gdk_gl_ctx);

  const GstGLAPI gl_api = gdk_gl_context_get_use_es(gdk_gl_ctx)
                              ? GST_GL_API_GLES2
                              : GST_GL_API_OPENGL3;
  GstGLDisplay* gst_display = nullptr;
  GstGLContext* gst_context = nullptr;
  std::string failure_reason = "Unsupported GDK/OpenGL platform";

#if defined(GST_GL_HAVE_PLATFORM_EGL) && GST_GL_HAVE_PLATFORM_EGL
  {
    EGLDisplay egl_display = eglGetCurrentDisplay();
    EGLContext egl_ctx = eglGetCurrentContext();
    if (egl_display != EGL_NO_DISPLAY && egl_ctx != EGL_NO_CONTEXT) {
      gst_display = GST_GL_DISPLAY(
          gst_gl_display_egl_new_with_egl_display(egl_display));
      if (gst_display != nullptr) {
        gst_context = gst_gl_context_new_wrapped(
            gst_display, reinterpret_cast<guintptr>(egl_ctx),
            GST_GL_PLATFORM_EGL, gl_api);
        if (gst_context == nullptr) {
          failure_reason = "gst_gl_context_new_wrapped(EGL) returned null";
        }
      } else {
        failure_reason = "gst_gl_display_egl_new_with_egl_display failed";
      }
    }
  }
#endif

#if defined(GDK_WINDOWING_X11) && defined(GST_GL_HAVE_PLATFORM_GLX) && \
    GST_GL_HAVE_PLATFORM_GLX && defined(GST_GL_HAVE_WINDOW_X11) &&     \
    GST_GL_HAVE_WINDOW_X11
  if (gst_context == nullptr && GDK_IS_X11_DISPLAY(gdk_display)) {
    if (gst_display != nullptr) {
      gst_object_unref(gst_display);
      gst_display = nullptr;
    }
    Display* xdisplay = glXGetCurrentDisplay();
    GLXContext glx_ctx = glXGetCurrentContext();
    if (xdisplay != nullptr && glx_ctx != nullptr) {
      gst_display =
          GST_GL_DISPLAY(gst_gl_display_x11_new_with_display(xdisplay));
      if (gst_display != nullptr) {
        gst_context = gst_gl_context_new_wrapped(
            gst_display, reinterpret_cast<guintptr>(glx_ctx),
            GST_GL_PLATFORM_GLX, gl_api);
        if (gst_context == nullptr) {
          failure_reason = "gst_gl_context_new_wrapped(GLX) returned null";
        }
      } else {
        failure_reason = "gst_gl_display_x11_new_with_display failed";
      }
    } else {
      failure_reason = "No active GLX or EGL context on X11 display";
    }
  }
#endif

  if (gst_context != nullptr) {
    g_autoptr(GError) fill_error = nullptr;
    gst_gl_context_activate(gst_context, TRUE);
    const gboolean filled = gst_gl_context_fill_info(gst_context, &fill_error);
    gst_gl_context_activate(gst_context, FALSE);
    if (!filled) {
      failure_reason =
          (fill_error != nullptr && fill_error->message != nullptr)
              ? std::string("gst_gl_context_fill_info failed: ") +
                    fill_error->message
              : "gst_gl_context_fill_info failed";
      gst_object_unref(gst_context);
      gst_context = nullptr;
    }
  }

  gdk_gl_context_clear_current();

  if (gst_display == nullptr || gst_context == nullptr) {
    if (gst_context != nullptr) {
      gst_object_unref(gst_context);
    }
    if (gst_display != nullptr) {
      gst_object_unref(gst_display);
    }
    if (out_reason != nullptr) {
      *out_reason = failure_reason;
    }
    return false;
  }

  out_context->display = gst_display;
  out_context->context = gst_context;
  out_context->gdk_context =
      static_cast<GdkGLContext*>(g_steal_pointer(&gdk_gl_ctx));
  return true;
}

}  // namespace video_player_linux

#endif  // HAVE_GSTREAMER_GL
