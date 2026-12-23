// Copyright 2026 Carlos Mendonça
// SPDX-License-Identifier: BSD-3-Clause

#include "gst_video_player.h"

#include <gst/app/gstappsink.h>
#include <gst/pbutils/pbutils.h>
#include <gst/video/video.h>
#include <gtk/gtk.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <utility>

#include "gl_resource_tracker.h"
#include "uri_validator.h"

#if defined(HAVE_GSTREAMER_GL) && HAVE_GSTREAMER_GL
#include <gst/gl/gl.h>
#endif

namespace video_player_linux {
namespace {

#if defined(HAVE_GSTREAMER_GL) && HAVE_GSTREAMER_GL
struct GlProbeIdleContext {
  GstVideoPlayer* player = nullptr;
  std::shared_ptr<std::atomic<bool>> alive;
  FlutterGlProbeResult result;
};

struct GlRuntimeErrorIdleContext {
  GstVideoPlayer* player = nullptr;
  std::shared_ptr<std::atomic<bool>> alive;
  std::string reason;
};
#endif

constexpr char kEventChannelPrefix[] =
    "plugins.flutter.io/video_player_linux/videoEvents";

std::string ToLowerAscii(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return s;
}

std::optional<std::string> ReadEnvOptional(const char* name) {
  const char* val = std::getenv(name);
  if (val == nullptr || val[0] == '\0') {
    return std::nullopt;
  }
  return std::string(val);
}

std::string GetGStreamerVersionString() {
  guint major = 0;
  guint minor = 0;
  guint micro = 0;
  guint nano = 0;
  gst_version(&major, &minor, &micro, &nano);
  std::ostringstream oss;
  oss << major << "." << minor << "." << micro;
  if (nano == 1) {
    oss << " (GIT)";
  } else if (nano == 2) {
    oss << " (Prerelease)";
  }
  return oss.str();
}

int32_t ParseImageOrientationDegrees(const std::string& orientation) {
  const std::string lower = ToLowerAscii(orientation);
  if (lower == "rotate-90" || lower == "flip-rotate-90") {
    return 90;
  }
  if (lower == "rotate-180" || lower == "flip-rotate-180") {
    return 180;
  }
  if (lower == "rotate-270" || lower == "flip-rotate-270") {
    return 270;
  }
  return 0;
}

bool IsAudioSinkElement(GstObject* src) {
  if (src == nullptr || !GST_IS_ELEMENT(src)) {
    return false;
  }
  GstElementFactory* factory = gst_element_get_factory(GST_ELEMENT(src));
  if (factory == nullptr) {
    return false;
  }
  const gchar* klass =
      gst_element_factory_get_metadata(factory, GST_ELEMENT_METADATA_KLASS);
  const gchar* name = gst_plugin_feature_get_name(GST_PLUGIN_FEATURE(factory));
  const std::string lower_klass =
      klass != nullptr ? ToLowerAscii(klass) : std::string();
  const std::string lower_name =
      name != nullptr ? ToLowerAscii(name) : std::string();

  return (lower_klass.find("sink") != std::string::npos &&
          lower_klass.find("audio") != std::string::npos) ||
         lower_name.find("audiosink") != std::string::npos ||
         lower_name.find("pulsesink") != std::string::npos ||
         lower_name.find("pipewiresink") != std::string::npos ||
         lower_name.find("alsasink") != std::string::npos ||
         lower_name.find("osssink") != std::string::npos ||
         lower_name.find("oss4sink") != std::string::npos;
}

bool IsGlElement(GstObject* src) {
  if (src == nullptr || !GST_IS_ELEMENT(src)) {
    return false;
  }
  GstElementFactory* factory = gst_element_get_factory(GST_ELEMENT(src));
  if (factory == nullptr) {
    return false;
  }
  const gchar* name = gst_plugin_feature_get_name(GST_PLUGIN_FEATURE(factory));
  if (name == nullptr) {
    return false;
  }
  const std::string lower_name = ToLowerAscii(name);
  return lower_name.rfind("gl", 0) == 0;
}

FlValue* OptionalStringToFlValue(const std::optional<std::string>& value) {
  if (!value.has_value()) {
    return fl_value_new_null();
  }
  return fl_value_new_string(value->c_str());
}

FlValue* BuildErrorDetailsFlValue(const ErrorEventDetails& details) {
  FlValue* map = fl_value_new_map();
  if (details.gstreamer_domain.has_value()) {
    fl_value_set_string_take(
        map, "gstreamerDomain",
        fl_value_new_string(details.gstreamer_domain->c_str()));
  }
  if (details.gstreamer_code.has_value()) {
    fl_value_set_string_take(map, "gstreamerCode",
                             fl_value_new_int(*details.gstreamer_code));
  }
  if (details.debug_info.has_value()) {
    fl_value_set_string_take(map, "debugInfo",
                             fl_value_new_string(details.debug_info->c_str()));
  }
  if (!details.missing_plugins.empty()) {
    FlValue* list = fl_value_new_list();
    for (const auto& item : details.missing_plugins) {
      fl_value_append_take(list, fl_value_new_string(item.c_str()));
    }
    fl_value_set_string_take(map, "missingPlugins", list);
  }
  if (!details.suggested_packages.empty()) {
    FlValue* list = fl_value_new_list();
    for (const auto& item : details.suggested_packages) {
      fl_value_append_take(list, fl_value_new_string(item.c_str()));
    }
    fl_value_set_string_take(map, "suggestedPackages", list);
  }
  if (details.renderer_type.has_value()) {
    fl_value_set_string_take(
        map, "rendererType",
        fl_value_new_string(details.renderer_type->c_str()));
  }
  if (details.source_uri.has_value()) {
    fl_value_set_string_take(map, "sourceUri",
                             fl_value_new_string(details.source_uri->c_str()));
  }
  return map;
}

void PopulateAudioTrackFromTagsAndCaps(GstTagList* tags,
                                       GstCaps* caps,
                                       AudioTrackInfo* track) {
  if (tags != nullptr) {
    gchar* str_val = nullptr;
    if (gst_tag_list_get_string(tags, GST_TAG_TITLE, &str_val) &&
        str_val != nullptr) {
      track->label = std::string(str_val);
      g_free(str_val);
      str_val = nullptr;
    }
    if (gst_tag_list_get_string(tags, GST_TAG_LANGUAGE_CODE, &str_val) &&
        str_val != nullptr) {
      track->language = std::string(str_val);
      g_free(str_val);
      str_val = nullptr;
    }
    if (gst_tag_list_get_string(tags, GST_TAG_AUDIO_CODEC, &str_val) &&
        str_val != nullptr) {
      track->codec = std::string(str_val);
      g_free(str_val);
      str_val = nullptr;
    }
    guint bitrate = 0;
    if (gst_tag_list_get_uint(tags, GST_TAG_BITRATE, &bitrate) && bitrate > 0) {
      track->bitrate = static_cast<int64_t>(bitrate);
    }
  }
  if (caps != nullptr && gst_caps_get_size(caps) > 0) {
    const GstStructure* s = gst_caps_get_structure(caps, 0);
    if (s != nullptr) {
      gint rate = 0;
      if (gst_structure_get_int(s, "rate", &rate) && rate > 0) {
        track->sample_rate = rate;
      }
      gint channels = 0;
      if (gst_structure_get_int(s, "channels", &channels) && channels > 0) {
        track->channel_count = channels;
      }
      if (!track->codec.has_value()) {
        const gchar* mime = gst_structure_get_name(s);
        if (mime != nullptr && mime[0] != '\0') {
          track->codec = std::string(mime);
        }
      }
    }
  }
}

void PopulateVideoTrackFromTagsAndCaps(GstTagList* tags,
                                       GstCaps* caps,
                                       VideoTrackInfo* track) {
  if (tags != nullptr) {
    gchar* str_val = nullptr;
    if (gst_tag_list_get_string(tags, GST_TAG_TITLE, &str_val) &&
        str_val != nullptr) {
      track->label = std::string(str_val);
      g_free(str_val);
      str_val = nullptr;
    }
    if (gst_tag_list_get_string(tags, GST_TAG_VIDEO_CODEC, &str_val) &&
        str_val != nullptr) {
      track->codec = std::string(str_val);
      g_free(str_val);
      str_val = nullptr;
    }
    guint bitrate = 0;
    if (gst_tag_list_get_uint(tags, GST_TAG_BITRATE, &bitrate) && bitrate > 0) {
      track->bitrate = static_cast<int64_t>(bitrate);
    }
  }
  if (caps != nullptr && gst_caps_get_size(caps) > 0) {
    const GstStructure* s = gst_caps_get_structure(caps, 0);
    if (s != nullptr) {
      gint width = 0;
      gint height = 0;
      if (gst_structure_get_int(s, "width", &width) && width > 0) {
        track->width = width;
      }
      if (gst_structure_get_int(s, "height", &height) && height > 0) {
        track->height = height;
      }
      gint fps_n = 0;
      gint fps_d = 1;
      if (gst_structure_get_fraction(s, "framerate", &fps_n, &fps_d) &&
          fps_d > 0 && fps_n > 0) {
        track->frame_rate =
            static_cast<double>(fps_n) / static_cast<double>(fps_d);
      }
      if (!track->codec.has_value()) {
        const gchar* mime = gst_structure_get_name(s);
        if (mime != nullptr && mime[0] != '\0') {
          track->codec = std::string(mime);
        }
      }
    }
  }
}

}  // namespace

GstVideoPlayer::GstVideoPlayer(int64_t player_id,
                               FlBinaryMessenger* messenger,
                               FlTextureRegistrar* texture_registrar,
                               FlView* view)
    : player_id_(player_id),
      messenger_(FL_BINARY_MESSENGER(g_object_ref(messenger))),
      texture_registrar_(FL_TEXTURE_REGISTRAR(g_object_ref(texture_registrar))),
      view_(view != nullptr ? FL_VIEW(g_object_ref(view)) : nullptr),
      frame_buffer_(std::make_shared<FrameBuffer>()),
      event_queue_(std::make_shared<EventQueue>()),
      alive_token_(std::make_shared<std::atomic<bool>>(true)) {}

GstVideoPlayer::~GstVideoPlayer() { Dispose(); }

bool GstVideoPlayer::Create(const PlayerCreateOptions& options,
                            std::string* out_error_code,
                            std::string* out_error_message) {
  options_ = options;

  // 1. Register the per-player EventChannel BEFORE create resolves so Dart
  //    can never miss early preroll events or errors.
  const std::string channel_name =
      std::string(kEventChannelPrefix) + std::to_string(player_id_);
  g_autoptr(FlStandardMethodCodec) codec = fl_standard_method_codec_new();
  event_channel_ = fl_event_channel_new(messenger_, channel_name.c_str(),
                                        FL_METHOD_CODEC(codec));
  fl_event_channel_set_stream_handlers(event_channel_, OnEventListen,
                                       OnEventCancel, this, nullptr);

  // 2. Select Tier 1 (GL texture) vs Tier 2 (pixel buffer) via FallbackPolicy.
  //    We NEVER create or share a GDK OpenGL context (Flutter's FlOpenGLManager
  //    uses its own independent EGLContext share group). Instead, unless a
  //    headless view, environment hint, or cached raster-thread probe already
  //    ruled out hardware GL, we register VplGlTexture in safe CPU-upload mode
  //    and probe Flutter's real EGLContext lazily inside populate().
  const RendererPreference pref =
      ParseRendererPreference(ReadEnvOptional("VIDEO_PLAYER_LINUX_RENDERER"));

  bool compile_time_gl = false;
  bool runtime_gl = false;
  std::string gl_unavailable_reason;

#if defined(HAVE_GSTREAMER_GL) && HAVE_GSTREAMER_GL
  compile_time_gl = true;
  if (pref != RendererPreference::kSoftware) {
    if (view_ == nullptr) {
      runtime_gl = false;
      gl_unavailable_reason =
          "Flutter FlView unavailable (headless engine mode)";
    } else if (const auto env_sw_reason = DetectSoftwareGlFromEnv(
                   ReadEnvOptional("LIBGL_ALWAYS_SOFTWARE"),
                   ReadEnvOptional("GALLIUM_DRIVER"),
                   ReadEnvOptional("MESA_LOADER_DRIVER_OVERRIDE"));
               env_sw_reason.has_value()) {
      runtime_gl = false;
      gl_unavailable_reason = *env_sw_reason;
    } else if (GlobalGlProbeCache().GetState() ==
               GlProbeCache::State::kUnavailable) {
      runtime_gl = false;
      gl_unavailable_reason =
          GlobalGlProbeCache().GetUnavailableReason().value_or(
              "OpenGL texture sharing unavailable; using pixel buffer renderer");
    } else {
      // Eligible for lazy Flutter EGLContext probe on the raster thread.
      runtime_gl = true;
    }
  }
#endif

  const RendererType selected_renderer = fallback_policy_.Initialize(
      compile_time_gl, pref, runtime_gl, gl_unavailable_reason);
  // Always start the pipeline with the safe Tier 2 CPU RGBA sink until
  // VplGlTexture::populate() verifies Flutter's real hardware EGLContext on
  // the raster thread. This prevents blocking initialize() before the widget
  // mounts and guarantees GStreamer never creates an unshared GL context.
  pipeline_uses_gl_sink_ = false;
  pipeline_uses_gl_sink_atomic_.store(false, std::memory_order_release);
  software_decode_forced_atomic_.store(fallback_policy_.software_decode_forced(),
                                       std::memory_order_release);

  // 3. Create & register the Flutter texture.
#if defined(HAVE_GSTREAMER_GL) && HAVE_GSTREAMER_GL
  if (selected_renderer == RendererType::kGlTexture) {
    auto alive = alive_token_;
    auto probe_cb = [this, alive](FlutterGlProbeResult result) {
      if (!alive->load(std::memory_order_acquire)) {
        return;
      }
      auto* ctx = new GlProbeIdleContext{this, alive, std::move(result)};
      g_idle_add(OnIdleGlProbeResult, ctx);
    };
    auto runtime_err_cb = [this, alive](std::string reason) {
      if (!alive->load(std::memory_order_acquire)) {
        return;
      }
      auto* ctx = new GlRuntimeErrorIdleContext{this, alive, std::move(reason)};
      g_idle_add(OnIdleGlRuntimeError, ctx);
    };
    gl_texture_ = vpl_gl_texture_new(frame_buffer_, std::move(probe_cb),
                                     std::move(runtime_err_cb));
    texture_ = FL_TEXTURE(g_object_ref(gl_texture_));
  } else {
    pixel_buffer_texture_ = vpl_pixel_buffer_texture_new(frame_buffer_);
    texture_ = FL_TEXTURE(g_object_ref(pixel_buffer_texture_));
  }
#else
  (void)selected_renderer;
  pixel_buffer_texture_ = vpl_pixel_buffer_texture_new(frame_buffer_);
  texture_ = FL_TEXTURE(g_object_ref(pixel_buffer_texture_));
#endif

  if (!fl_texture_registrar_register_texture(texture_registrar_, texture_)) {
    if (out_error_code != nullptr) {
      *out_error_code = error_code::kRendererFallbackFailed;
    }
    if (out_error_message != nullptr) {
      *out_error_message = "Failed to register Flutter video texture.";
    }
    Dispose();
    return false;
  }
  texture_id_ = fl_texture_get_id(texture_);

  // 4. Construct and preroll the GStreamer pipeline.
  if (!BuildAndStartPipeline(out_error_code, out_error_message)) {
    Dispose();
    return false;
  }

  return true;
}

void GstVideoPlayer::Dispose() {
  if (disposed_) {
    return;
  }
  disposed_ = true;
  alive_token_->store(false, std::memory_order_release);

  UpdateDisplaySleepInhibition(false);
  event_queue_->Close();

  if (event_channel_ != nullptr) {
    fl_event_channel_set_stream_handlers(event_channel_, nullptr, nullptr,
                                         nullptr, nullptr);
  }

  TeardownPipeline();

#if defined(HAVE_GSTREAMER_GL) && HAVE_GSTREAMER_GL
  if (gl_texture_ != nullptr) {
    vpl_gl_texture_clear(gl_texture_);
  }
#endif

  if (texture_registrar_ != nullptr && texture_ != nullptr) {
    fl_texture_registrar_unregister_texture(texture_registrar_, texture_);
  }
  frame_buffer_->Reset();

  if (texture_ != nullptr) {
    g_object_unref(texture_);
    texture_ = nullptr;
  }
  if (pixel_buffer_texture_ != nullptr) {
    g_object_unref(pixel_buffer_texture_);
    pixel_buffer_texture_ = nullptr;
  }
#if defined(HAVE_GSTREAMER_GL) && HAVE_GSTREAMER_GL
  if (gl_texture_ != nullptr) {
    g_object_unref(gl_texture_);
    gl_texture_ = nullptr;
  }
  shared_gl_context_.Reset();
#endif

  if (event_channel_ != nullptr) {
    g_object_unref(event_channel_);
    event_channel_ = nullptr;
  }
  if (stream_collection_ != nullptr) {
    gst_object_unref(stream_collection_);
    stream_collection_ = nullptr;
  }
  if (view_ != nullptr) {
    g_object_unref(view_);
    view_ = nullptr;
  }
  if (texture_registrar_ != nullptr) {
    g_object_unref(texture_registrar_);
    texture_registrar_ = nullptr;
  }
  if (messenger_ != nullptr) {
    g_object_unref(messenger_);
    messenger_ = nullptr;
  }
}

bool GstVideoPlayer::BuildAndStartPipeline(std::string* out_error_code,
                                           std::string* out_error_message) {
  TeardownPipeline();

  pipeline_ = gst_element_factory_make("playbin3", nullptr);
  if (pipeline_ != nullptr) {
    is_playbin3_ = true;
  } else {
    pipeline_ = gst_element_factory_make("playbin", nullptr);
    is_playbin3_ = false;
  }
  if (pipeline_ == nullptr) {
    if (out_error_code != nullptr) {
      *out_error_code = error_code::kGstreamerInitFailed;
    }
    if (out_error_message != nullptr) {
      *out_error_message =
          "Failed to construct GStreamer playbin3/playbin element. Ensure "
          "gstreamer1.0-plugins-base is installed.";
    }
    return false;
  }

  const bool use_gl_sink = pipeline_uses_gl_sink_;
  pipeline_uses_gl_sink_atomic_.store(use_gl_sink, std::memory_order_release);
  GstElement* video_sink = BuildVideoSink(use_gl_sink);
  if (video_sink == nullptr) {
    if (out_error_code != nullptr) {
      *out_error_code = use_gl_sink ? error_code::kRendererFallbackFailed
                                    : error_code::kGstreamerInitFailed;
    }
    if (out_error_message != nullptr) {
      *out_error_message =
          use_gl_sink ? "Failed to create GStreamer OpenGL video sink bin."
                      : "Failed to create GStreamer RGBA appsink video bin.";
    }
    TeardownPipeline();
    return false;
  }

  g_object_set(pipeline_, "uri", options_.uri.c_str(), "video-sink", video_sink,
               nullptr);

  if (GstElement* audio_sink = BuildAudioSink(); audio_sink != nullptr) {
    g_object_set(pipeline_, "audio-sink", audio_sink, nullptr);
  }

  double initial_volume = 1.0;
  {
    std::lock_guard<std::mutex> lock(state_mutex_);
    initial_volume = volume_;
    hardware_accel_state_.OnPipelineBuildStarted(
        initialized_, fallback_policy_.software_decode_forced());
    missing_plugins_.clear();
  }
  g_object_set(pipeline_, "volume", initial_volume, nullptr);

  if (options_.back_buffer_duration_ms.has_value() &&
      *options_.back_buffer_duration_ms > 0) {
    const auto valid_buf =
        ValidatePositionMs(*options_.back_buffer_duration_ms);
    if (valid_buf.ok) {
      const gint64 buffer_duration_ns = valid_buf.value * GST_MSECOND;
      if (g_object_class_find_property(G_OBJECT_GET_CLASS(pipeline_),
                                       "buffer-duration") != nullptr) {
        g_object_set(pipeline_, "buffer-duration", buffer_duration_ns, nullptr);
      }
    }
  }

  AttachSourceAndDecoderSignals();

  GstBus* bus = gst_element_get_bus(pipeline_);
  if (bus != nullptr) {
    gst_bus_set_sync_handler(bus, OnSyncBusMessage, this, nullptr);
    bus_watch_id_ = gst_bus_add_watch(bus, OnBusMessage, this);
    gst_object_unref(bus);
  }

  const GstStateChangeReturn ret =
      gst_element_set_state(pipeline_, GST_STATE_PAUSED);
  if (ret == GST_STATE_CHANGE_FAILURE) {
    if (out_error_code != nullptr) {
      *out_error_code = error_code::kPlaybackError;
    }
    if (out_error_message != nullptr) {
      *out_error_message =
          "Failed to transition GStreamer pipeline to PAUSED state.";
    }
    TeardownPipeline();
    return false;
  }
  if (ret == GST_STATE_CHANGE_NO_PREROLL) {
    std::lock_guard<std::mutex> lock(state_mutex_);
    is_live_ = true;
  }

  return true;
}

void GstVideoPlayer::TeardownPipeline() {
  if (appsink_ != nullptr) {
    GstAppSinkCallbacks empty_callbacks{};
    gst_app_sink_set_callbacks(GST_APP_SINK(appsink_), &empty_callbacks,
                               nullptr, nullptr);
    gst_object_unref(appsink_);
    appsink_ = nullptr;
  }

  if (bus_watch_id_ != 0) {
    g_source_remove(bus_watch_id_);
    bus_watch_id_ = 0;
  }

  if (pipeline_ != nullptr) {
    GstBus* bus = gst_element_get_bus(pipeline_);
    if (bus != nullptr) {
      gst_bus_set_sync_handler(bus, nullptr, nullptr, nullptr);
      gst_object_unref(bus);
    }
    gst_element_set_state(pipeline_, GST_STATE_NULL);
    gst_object_unref(pipeline_);
    pipeline_ = nullptr;
  }
}

GstElement* GstVideoPlayer::BuildAudioSink() {
  if (!fallback_policy_.audio_muted_to_fakesink()) {
    // Probe pure-C Linux audio sinks directly rather than letting playbin3's
    // autoaudiosink fall through to `openalsink` (libopenal.so.1), whose C++
    // exceptions on headless systems abort via libflutter_linux_gtk.so's
    // exported unwinder.
    for (const std::string_view candidate : SafeLinuxAudioSinkCandidates()) {
      const std::string factory_name(candidate);
      GstElement* sink =
          gst_element_factory_make(factory_name.c_str(), nullptr);
      if (sink == nullptr) {
        continue;
      }
      const GstStateChangeReturn ret =
          gst_element_set_state(sink, GST_STATE_READY);
      gst_element_set_state(sink, GST_STATE_NULL);
      if (ret != GST_STATE_CHANGE_FAILURE) {
        return sink;
      }
      gst_object_ref_sink(sink);
      gst_object_unref(sink);
    }
    fallback_policy_.OnAudioSinkFailure(
        "No usable Linux audio sink available; continuing with silent "
        "fakesink");
  }

  GstElement* fake_audio = gst_element_factory_make("fakesink", nullptr);
  if (fake_audio != nullptr) {
    g_object_set(fake_audio, "sync", TRUE, nullptr);
  }
  return fake_audio;
}

GstElement* GstVideoPlayer::BuildVideoSink(bool use_gl_sink) {
  GstElement* bin = gst_bin_new("vpl_video_sink_bin");
  if (bin == nullptr) {
    return nullptr;
  }

  GstElement* appsink = gst_element_factory_make("appsink", "vpl_appsink");
  if (appsink == nullptr) {
    gst_object_unref(bin);
    return nullptr;
  }

  g_object_set(appsink, "emit-signals", FALSE, "sync", TRUE, "drop", TRUE,
               "max-buffers", 2, "enable-last-sample", FALSE, nullptr);

  GstCaps* caps = nullptr;
  GstElement* first_elem = nullptr;

#if defined(HAVE_GSTREAMER_GL) && HAVE_GSTREAMER_GL
  if (use_gl_sink) {
    GstElement* glupload = gst_element_factory_make("glupload", nullptr);
    GstElement* glconvert = gst_element_factory_make("glcolorconvert", nullptr);
    if (glupload == nullptr || glconvert == nullptr) {
      if (glupload != nullptr) gst_object_unref(glupload);
      if (glconvert != nullptr) gst_object_unref(glconvert);
      gst_object_unref(appsink);
      gst_object_unref(bin);
      return nullptr;
    }
    caps = gst_caps_from_string(
        "video/x-raw(memory:GLMemory), format=RGBA, texture-target=2D");
    g_object_set(appsink, "caps", caps, nullptr);
    gst_caps_unref(caps);

    gst_bin_add_many(GST_BIN(bin), glupload, glconvert, appsink, nullptr);
    if (!gst_element_link_many(glupload, glconvert, appsink, nullptr)) {
      gst_object_unref(bin);
      return nullptr;
    }
    first_elem = glupload;
  } else
#endif
  {
    (void)use_gl_sink;
    GstElement* convert = gst_element_factory_make("videoconvert", nullptr);
    if (convert == nullptr) {
      gst_object_unref(appsink);
      gst_object_unref(bin);
      return nullptr;
    }
    caps = gst_caps_from_string("video/x-raw, format=RGBA");
    g_object_set(appsink, "caps", caps, nullptr);
    gst_caps_unref(caps);

    gst_bin_add_many(GST_BIN(bin), convert, appsink, nullptr);
    if (!gst_element_link(convert, appsink)) {
      gst_object_unref(bin);
      return nullptr;
    }
    first_elem = convert;
  }

  GstPad* sink_pad = gst_element_get_static_pad(first_elem, "sink");
  if (sink_pad == nullptr) {
    gst_object_unref(bin);
    return nullptr;
  }
  GstPad* ghost_pad = gst_ghost_pad_new("sink", sink_pad);
  gst_object_unref(sink_pad);
  if (ghost_pad == nullptr || !gst_element_add_pad(bin, ghost_pad)) {
    if (ghost_pad != nullptr) gst_object_unref(ghost_pad);
    gst_object_unref(bin);
    return nullptr;
  }

  appsink_ = GST_ELEMENT(gst_object_ref(appsink));
  GstAppSinkCallbacks callbacks{};
  callbacks.new_preroll = OnAppSinkNewPreroll;
  callbacks.new_sample = OnAppSinkNewSample;
  gst_app_sink_set_callbacks(GST_APP_SINK(appsink_), &callbacks, this, nullptr);

  return bin;
}

void GstVideoPlayer::AttachSourceAndDecoderSignals() {
  if (pipeline_ == nullptr) {
    return;
  }
  g_signal_connect(pipeline_, "source-setup",
                   G_CALLBACK(OnSourceSetupSignal), this);
  g_signal_connect(pipeline_, "deep-element-added",
                   G_CALLBACK(OnDeepElementAddedSignal), this);
}

bool GstVideoPlayer::RebuildPipelineForFallback(
    std::string* out_error_message) {
  std::string err_code;
  if (!BuildAndStartPipeline(&err_code, out_error_message)) {
    return false;
  }
  bool should_play = false;
  {
    std::lock_guard<std::mutex> lock(state_mutex_);
    should_play = desired_playing_;
  }
  if (should_play && pipeline_ != nullptr) {
    gst_element_set_state(pipeline_, GST_STATE_PLAYING);
  }
  return true;
}

bool GstVideoPlayer::Play(std::string* out_error_message) {
  if (pipeline_ == nullptr) {
    if (out_error_message != nullptr) {
      *out_error_message = "Player pipeline is not initialized.";
    }
    return false;
  }
  {
    std::lock_guard<std::mutex> lock(state_mutex_);
    desired_playing_ = true;
  }
  const GstStateChangeReturn ret =
      gst_element_set_state(pipeline_, GST_STATE_PLAYING);
  if (ret == GST_STATE_CHANGE_FAILURE) {
    {
      std::lock_guard<std::mutex> lock(state_mutex_);
      desired_playing_ = false;
    }
    if (out_error_message != nullptr) {
      *out_error_message = "Failed to start GStreamer playback.";
    }
    return false;
  }
  UpdateDisplaySleepInhibition(true);
  return true;
}

bool GstVideoPlayer::Pause(std::string* out_error_message) {
  if (pipeline_ == nullptr) {
    if (out_error_message != nullptr) {
      *out_error_message = "Player pipeline is not initialized.";
    }
    return false;
  }
  {
    std::lock_guard<std::mutex> lock(state_mutex_);
    desired_playing_ = false;
  }
  const GstStateChangeReturn ret =
      gst_element_set_state(pipeline_, GST_STATE_PAUSED);
  if (ret == GST_STATE_CHANGE_FAILURE) {
    if (out_error_message != nullptr) {
      *out_error_message = "Failed to pause GStreamer playback.";
    }
    return false;
  }
  UpdateDisplaySleepInhibition(false);
  return true;
}

void GstVideoPlayer::SetLooping(bool looping) {
  std::lock_guard<std::mutex> lock(state_mutex_);
  looping_ = looping;
}

void GstVideoPlayer::SetVolume(double volume) {
  {
    std::lock_guard<std::mutex> lock(state_mutex_);
    volume_ = volume;
  }
  if (pipeline_ != nullptr) {
    g_object_set(pipeline_, "volume", volume, nullptr);
  }
}

bool GstVideoPlayer::ApplyPlaybackSpeed(double speed) {
  if (pipeline_ == nullptr) {
    return false;
  }
  gint64 current_ns = 0;
  if (!gst_element_query_position(pipeline_, GST_FORMAT_TIME, &current_ns) ||
      current_ns < 0) {
    current_ns = 0;
  }
  const gboolean ok = gst_element_seek(
      pipeline_, speed, GST_FORMAT_TIME,
      static_cast<GstSeekFlags>(GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_ACCURATE),
      GST_SEEK_TYPE_SET, current_ns, GST_SEEK_TYPE_NONE, GST_CLOCK_TIME_NONE);
  return ok != FALSE;
}

bool GstVideoPlayer::SetPlaybackSpeed(double speed,
                                      std::string* out_error_message) {
  bool should_apply_now = false;
  {
    std::lock_guard<std::mutex> lock(state_mutex_);
    playback_speed_ = speed;
    if (!initialized_) {
      pending_speed_ = speed;
      return true;
    }
    should_apply_now = true;
  }
  if (should_apply_now && !ApplyPlaybackSpeed(speed)) {
    if (out_error_message != nullptr) {
      *out_error_message = "Failed to apply playback speed on stream.";
    }
    return false;
  }
  return true;
}

bool GstVideoPlayer::SeekTo(int64_t position_ms,
                            std::string* out_error_message) {
  if (pipeline_ == nullptr) {
    if (out_error_message != nullptr) {
      *out_error_message = "Player pipeline is not initialized.";
    }
    return false;
  }
  double speed = 1.0;
  {
    std::lock_guard<std::mutex> lock(state_mutex_);
    speed = playback_speed_;
  }
  const gint64 target_ns = position_ms * GST_MSECOND;
  const gboolean ok = gst_element_seek(
      pipeline_, speed, GST_FORMAT_TIME,
      static_cast<GstSeekFlags>(GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_ACCURATE),
      GST_SEEK_TYPE_SET, target_ns, GST_SEEK_TYPE_NONE, GST_CLOCK_TIME_NONE);
  if (!ok) {
    if (out_error_message != nullptr) {
      *out_error_message = "Failed to seek media pipeline.";
    }
    return false;
  }
  return true;
}

int64_t GstVideoPlayer::GetPositionMs() const {
  if (pipeline_ == nullptr) {
    return 0;
  }
  gint64 pos_ns = 0;
  if (!gst_element_query_position(pipeline_, GST_FORMAT_TIME, &pos_ns) ||
      pos_ns < 0) {
    return 0;
  }
  return pos_ns / GST_MSECOND;
}

void GstVideoPlayer::SetPreventsDisplaySleep(bool prevents_display_sleep) {
  prevents_display_sleep_ = prevents_display_sleep;
  bool playing = false;
  {
    std::lock_guard<std::mutex> lock(state_mutex_);
    playing = desired_playing_;
  }
  UpdateDisplaySleepInhibition(playing);
}

void GstVideoPlayer::UpdateDisplaySleepInhibition(bool playing) {
  if (view_ == nullptr) {
    return;
  }
  GtkWidget* toplevel = gtk_widget_get_toplevel(GTK_WIDGET(view_));
  if (toplevel == nullptr || !GTK_IS_WINDOW(toplevel)) {
    return;
  }
  GtkWindow* window = GTK_WINDOW(toplevel);
  GtkApplication* app = gtk_window_get_application(window);
  if (app == nullptr) {
    return;
  }

  const bool should_inhibit = prevents_display_sleep_ && playing;
  if (should_inhibit && inhibit_cookie_ == 0) {
    inhibit_cookie_ = gtk_application_inhibit(
        app, window, GTK_APPLICATION_INHIBIT_IDLE, "Playing video");
  } else if (!should_inhibit && inhibit_cookie_ != 0) {
    gtk_application_uninhibit(app, inhibit_cookie_);
    inhibit_cookie_ = 0;
  }
}

std::vector<AudioTrackInfo> GstVideoPlayer::GetAudioTracks() const {
  std::vector<AudioTrackInfo> tracks;
  if (pipeline_ == nullptr) {
    return tracks;
  }

  if (is_playbin3_) {
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (stream_collection_ == nullptr) {
      return tracks;
    }
    const guint total = gst_stream_collection_get_size(stream_collection_);
    int audio_idx = 0;
    for (guint i = 0; i < total; ++i) {
      GstStream* stream =
          gst_stream_collection_get_stream(stream_collection_, i);
      if (stream == nullptr ||
          (gst_stream_get_stream_type(stream) & GST_STREAM_TYPE_AUDIO) == 0) {
        continue;
      }
      AudioTrackInfo info;
      info.id = std::to_string(audio_idx++);
      const gchar* sid = gst_stream_get_stream_id(stream);
      info.is_selected =
          (sid != nullptr && selected_audio_stream_id_ == sid);
      GstTagList* tags = gst_stream_get_tags(stream);
      GstCaps* caps = gst_stream_get_caps(stream);
      PopulateAudioTrackFromTagsAndCaps(tags, caps, &info);
      if (tags != nullptr) gst_tag_list_unref(tags);
      if (caps != nullptr) gst_caps_unref(caps);
      tracks.push_back(std::move(info));
    }
    return tracks;
  }

  gint n_audio = 0;
  gint current_audio = -1;
  g_object_get(pipeline_, "n-audio", &n_audio, "current-audio", &current_audio,
               nullptr);
  for (gint i = 0; i < n_audio; ++i) {
    AudioTrackInfo info;
    info.id = std::to_string(i);
    info.is_selected = (i == current_audio);
    GstTagList* tags = nullptr;
    g_signal_emit_by_name(pipeline_, "get-audio-tags", i, &tags);
    GstPad* pad = nullptr;
    g_signal_emit_by_name(pipeline_, "get-audio-pad", i, &pad);
    GstCaps* caps = pad != nullptr ? gst_pad_get_current_caps(pad) : nullptr;
    PopulateAudioTrackFromTagsAndCaps(tags, caps, &info);
    if (tags != nullptr) gst_tag_list_unref(tags);
    if (caps != nullptr) gst_caps_unref(caps);
    if (pad != nullptr) gst_object_unref(pad);
    tracks.push_back(std::move(info));
  }
  return tracks;
}

bool GstVideoPlayer::SelectAudioTrack(int track_index,
                                      std::string* out_error_message) {
  if (pipeline_ == nullptr) {
    if (out_error_message != nullptr) {
      *out_error_message = "Player pipeline is not initialized.";
    }
    return false;
  }

  if (is_playbin3_) {
    std::string target_audio_id;
    std::string keep_video_id;
    {
      std::lock_guard<std::mutex> lock(state_mutex_);
      if (stream_collection_ == nullptr) {
        if (out_error_message != nullptr) {
          *out_error_message = "No stream collection available yet.";
        }
        return false;
      }
      const guint total = gst_stream_collection_get_size(stream_collection_);
      int audio_idx = 0;
      for (guint i = 0; i < total; ++i) {
        GstStream* stream =
            gst_stream_collection_get_stream(stream_collection_, i);
        if (stream == nullptr ||
            (gst_stream_get_stream_type(stream) & GST_STREAM_TYPE_AUDIO) == 0) {
          continue;
        }
        if (audio_idx == track_index) {
          const gchar* sid = gst_stream_get_stream_id(stream);
          if (sid != nullptr) {
            target_audio_id = sid;
          }
          break;
        }
        ++audio_idx;
      }
      keep_video_id = selected_video_stream_id_;
    }

    if (target_audio_id.empty()) {
      if (out_error_message != nullptr) {
        *out_error_message = "Audio track index out of range.";
      }
      return false;
    }

    GList* streams = nullptr;
    streams = g_list_append(streams, g_strdup(target_audio_id.c_str()));
    if (!keep_video_id.empty()) {
      streams = g_list_append(streams, g_strdup(keep_video_id.c_str()));
    }
    GstEvent* ev = gst_event_new_select_streams(streams);
    g_list_free_full(streams, g_free);
    const gboolean ok = gst_element_send_event(pipeline_, ev);
    if (!ok) {
      if (out_error_message != nullptr) {
        *out_error_message = "Failed to select audio stream on playbin3.";
      }
      return false;
    }
    return true;
  }

  gint n_audio = 0;
  g_object_get(pipeline_, "n-audio", &n_audio, nullptr);
  if (track_index < 0 || track_index >= n_audio) {
    if (out_error_message != nullptr) {
      *out_error_message = "Audio track index out of range.";
    }
    return false;
  }
  g_object_set(pipeline_, "current-audio", track_index, nullptr);
  return true;
}

std::vector<VideoTrackInfo> GstVideoPlayer::GetVideoTracks() const {
  std::vector<VideoTrackInfo> tracks;
  if (pipeline_ == nullptr) {
    return tracks;
  }

  if (is_playbin3_) {
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (stream_collection_ == nullptr) {
      return tracks;
    }
    const guint total = gst_stream_collection_get_size(stream_collection_);
    int video_idx = 0;
    for (guint i = 0; i < total; ++i) {
      GstStream* stream =
          gst_stream_collection_get_stream(stream_collection_, i);
      if (stream == nullptr ||
          (gst_stream_get_stream_type(stream) & GST_STREAM_TYPE_VIDEO) == 0) {
        continue;
      }
      VideoTrackInfo info;
      info.id = std::to_string(video_idx++);
      const gchar* sid = gst_stream_get_stream_id(stream);
      info.is_selected =
          (sid != nullptr && selected_video_stream_id_ == sid);
      GstTagList* tags = gst_stream_get_tags(stream);
      GstCaps* caps = gst_stream_get_caps(stream);
      PopulateVideoTrackFromTagsAndCaps(tags, caps, &info);
      if (tags != nullptr) gst_tag_list_unref(tags);
      if (caps != nullptr) gst_caps_unref(caps);
      tracks.push_back(std::move(info));
    }
    return tracks;
  }

  gint n_video = 0;
  gint current_video = -1;
  g_object_get(pipeline_, "n-video", &n_video, "current-video", &current_video,
               nullptr);
  for (gint i = 0; i < n_video; ++i) {
    VideoTrackInfo info;
    info.id = std::to_string(i);
    info.is_selected = (i == current_video);
    GstTagList* tags = nullptr;
    g_signal_emit_by_name(pipeline_, "get-video-tags", i, &tags);
    GstPad* pad = nullptr;
    g_signal_emit_by_name(pipeline_, "get-video-pad", i, &pad);
    GstCaps* caps = pad != nullptr ? gst_pad_get_current_caps(pad) : nullptr;
    PopulateVideoTrackFromTagsAndCaps(tags, caps, &info);
    if (tags != nullptr) gst_tag_list_unref(tags);
    if (caps != nullptr) gst_caps_unref(caps);
    if (pad != nullptr) gst_object_unref(pad);
    tracks.push_back(std::move(info));
  }
  return tracks;
}

bool GstVideoPlayer::SelectVideoTrack(std::optional<int> track_index,
                                      std::string* out_error_message) {
  if (pipeline_ == nullptr) {
    if (out_error_message != nullptr) {
      *out_error_message = "Player pipeline is not initialized.";
    }
    return false;
  }

  if (is_playbin3_) {
    std::string target_video_id;
    std::string keep_audio_id;
    {
      std::lock_guard<std::mutex> lock(state_mutex_);
      if (stream_collection_ == nullptr) {
        if (out_error_message != nullptr) {
          *out_error_message = "No stream collection available yet.";
        }
        return false;
      }
      const guint total = gst_stream_collection_get_size(stream_collection_);
      int video_idx = 0;
      const int wanted = track_index.value_or(0);
      for (guint i = 0; i < total; ++i) {
        GstStream* stream =
            gst_stream_collection_get_stream(stream_collection_, i);
        if (stream == nullptr ||
            (gst_stream_get_stream_type(stream) & GST_STREAM_TYPE_VIDEO) == 0) {
          continue;
        }
        if (video_idx == wanted) {
          const gchar* sid = gst_stream_get_stream_id(stream);
          if (sid != nullptr) {
            target_video_id = sid;
          }
          break;
        }
        ++video_idx;
      }
      keep_audio_id = selected_audio_stream_id_;
    }

    if (target_video_id.empty()) {
      if (out_error_message != nullptr) {
        *out_error_message = "Video track index out of range.";
      }
      return false;
    }

    GList* streams = nullptr;
    streams = g_list_append(streams, g_strdup(target_video_id.c_str()));
    if (!keep_audio_id.empty()) {
      streams = g_list_append(streams, g_strdup(keep_audio_id.c_str()));
    }
    GstEvent* ev = gst_event_new_select_streams(streams);
    g_list_free_full(streams, g_free);
    const gboolean ok = gst_element_send_event(pipeline_, ev);
    if (!ok) {
      if (out_error_message != nullptr) {
        *out_error_message = "Failed to select video stream on playbin3.";
      }
      return false;
    }
    return true;
  }

  if (!track_index.has_value()) {
    g_object_set(pipeline_, "current-video", -1, nullptr);
    return true;
  }
  gint n_video = 0;
  g_object_get(pipeline_, "n-video", &n_video, nullptr);
  if (*track_index < 0 || *track_index >= n_video) {
    if (out_error_message != nullptr) {
      *out_error_message = "Video track index out of range.";
    }
    return false;
  }
  g_object_set(pipeline_, "current-video", *track_index, nullptr);
  return true;
}

DiagnosticsSnapshot GstVideoPlayer::GetDiagnostics() const {
  DiagnosticsSnapshot snap;
  snap.player_id = player_id_;
  snap.texture_id = texture_id_;
  snap.renderer_type =
      RendererTypeToWireString(fallback_policy_.active_renderer());
  snap.fallback_reason = fallback_policy_.fallback_reason();
  snap.gstreamer_version = GetGStreamerVersionString();

#if defined(HAVE_GSTREAMER_GL) && HAVE_GSTREAMER_GL
  // Reflect a raster-thread probe rejection immediately even if the main-thread
  // idle callback has not drained yet.
  if (fallback_policy_.active_renderer() == RendererType::kGlTexture &&
      gl_texture_ != nullptr) {
    if (const auto probe_fallback =
            vpl_gl_texture_get_fallback_reason(gl_texture_);
        probe_fallback.has_value()) {
      snap.renderer_type =
          RendererTypeToWireString(RendererType::kPixelBuffer);
      snap.fallback_reason = probe_fallback;
    }
  }
#endif

  std::lock_guard<std::mutex> lock(state_mutex_);
  snap.video_codec = video_codec_;
  snap.audio_codec = audio_codec_;
  snap.is_live = is_live_;
  snap.hardware_accelerated = hardware_accel_state_.is_hardware_accelerated();
  return snap;
}

void GstVideoPlayer::EnqueueEvent(PlayerEvent event) {
  if (event_queue_->Enqueue(std::move(event))) {
    ScheduleEventFlush();
  }
}

void GstVideoPlayer::ScheduleEventFlush() {
  auto* ctx = new MainThreadContext{this, alive_token_};
  g_idle_add(OnIdleFlushEvents, ctx);
}

void GstVideoPlayer::ScheduleTextureFrameAvailable() {
  if (!alive_token_->load(std::memory_order_acquire)) {
    return;
  }
  bool expected = false;
  if (!frame_notify_pending_.compare_exchange_strong(
          expected, true, std::memory_order_acq_rel)) {
    return;
  }
  auto* ctx = new MainThreadContext{this, alive_token_};
  g_idle_add(OnIdleMarkTextureFrameAvailable, ctx);
}

void GstVideoPlayer::MarkTextureFrameAvailableOnMainThread() {
  // Clear pending flag before notifying Flutter so any frame arriving
  // concurrently on GStreamer's streaming thread schedules a follow-up notify.
  frame_notify_pending_.store(false, std::memory_order_release);
  if (!disposed_ && texture_registrar_ != nullptr && texture_ != nullptr) {
    fl_texture_registrar_mark_texture_frame_available(texture_registrar_,
                                                      texture_);
  }
}

void GstVideoPlayer::FlushEventsOnMainThread() {
  if (disposed_ || event_channel_ == nullptr) {
    return;
  }
  const auto events = event_queue_->DrainIfListening();
  for (const auto& event : events) {
    SendEventToChannel(event);
  }
}

void GstVideoPlayer::SendEventToChannel(const PlayerEvent& event) {
  if (disposed_ || event_channel_ == nullptr) {
    return;
  }

  if (const auto* init = std::get_if<InitializedEventData>(&event)) {
    g_autoptr(FlValue) map = fl_value_new_map();
    fl_value_set_string_take(map, "event", fl_value_new_string("initialized"));
    fl_value_set_string_take(map, "duration",
                             fl_value_new_int(init->duration_ms));
    fl_value_set_string_take(map, "width", fl_value_new_int(init->width));
    fl_value_set_string_take(map, "height", fl_value_new_int(init->height));
    fl_value_set_string_take(map, "rotationCorrection",
                             fl_value_new_int(init->rotation_correction));
    fl_value_set_string_take(map, "rendererType",
                             fl_value_new_string(init->renderer_type.c_str()));
    fl_value_set_string_take(map, "fallbackReason",
                             OptionalStringToFlValue(init->fallback_reason));
    fl_value_set_string_take(map, "isLive", fl_value_new_bool(init->is_live));
    fl_value_set_string_take(map, "videoCodec",
                             OptionalStringToFlValue(init->video_codec));
    fl_value_set_string_take(map, "audioCodec",
                             OptionalStringToFlValue(init->audio_codec));
    fl_value_set_string_take(map, "hardwareAccelerated",
                             fl_value_new_bool(init->hardware_accelerated));
    fl_event_channel_send(event_channel_, map, nullptr, nullptr);
    return;
  }

  if (std::holds_alternative<CompletedEventData>(event)) {
    g_autoptr(FlValue) map = fl_value_new_map();
    fl_value_set_string_take(map, "event", fl_value_new_string("completed"));
    fl_event_channel_send(event_channel_, map, nullptr, nullptr);
    return;
  }

  if (std::holds_alternative<BufferingStartEventData>(event)) {
    g_autoptr(FlValue) map = fl_value_new_map();
    fl_value_set_string_take(map, "event",
                             fl_value_new_string("bufferingStart"));
    fl_event_channel_send(event_channel_, map, nullptr, nullptr);
    return;
  }

  if (std::holds_alternative<BufferingEndEventData>(event)) {
    g_autoptr(FlValue) map = fl_value_new_map();
    fl_value_set_string_take(map, "event", fl_value_new_string("bufferingEnd"));
    fl_event_channel_send(event_channel_, map, nullptr, nullptr);
    return;
  }

  if (const auto* buf = std::get_if<BufferingUpdateEventData>(&event)) {
    g_autoptr(FlValue) map = fl_value_new_map();
    fl_value_set_string_take(map, "event",
                             fl_value_new_string("bufferingUpdate"));
    FlValue* values = fl_value_new_list();
    for (const auto& [start_ms, end_ms] : buf->ranges_ms) {
      FlValue* pair = fl_value_new_list();
      fl_value_append_take(pair, fl_value_new_int(start_ms));
      fl_value_append_take(pair, fl_value_new_int(end_ms));
      fl_value_append_take(values, pair);
    }
    fl_value_set_string_take(map, "values", values);
    fl_event_channel_send(event_channel_, map, nullptr, nullptr);
    return;
  }

  if (const auto* playing = std::get_if<IsPlayingStateUpdateEventData>(&event)) {
    g_autoptr(FlValue) map = fl_value_new_map();
    fl_value_set_string_take(map, "event",
                             fl_value_new_string("isPlayingStateUpdate"));
    fl_value_set_string_take(map, "isPlaying",
                             fl_value_new_bool(playing->is_playing));
    fl_event_channel_send(event_channel_, map, nullptr, nullptr);
    return;
  }

  if (const auto* fb = std::get_if<RendererFallbackEventData>(&event)) {
    g_autoptr(FlValue) map = fl_value_new_map();
    fl_value_set_string_take(map, "event",
                             fl_value_new_string("rendererFallback"));
    fl_value_set_string_take(map, "fromRenderer",
                             fl_value_new_string(fb->from_renderer.c_str()));
    fl_value_set_string_take(map, "toRenderer",
                             fl_value_new_string(fb->to_renderer.c_str()));
    fl_value_set_string_take(map, "reason",
                             fl_value_new_string(fb->reason.c_str()));
    fl_event_channel_send(event_channel_, map, nullptr, nullptr);
    return;
  }

  if (const auto* err = std::get_if<ErrorEventData>(&event)) {
    g_autoptr(FlValue) details =
        err->details.has_value() ? BuildErrorDetailsFlValue(*err->details)
                                 : nullptr;
    const std::string non_empty_msg =
        err->message.empty() ? "GStreamer playback error." : err->message;
    fl_event_channel_send_error(event_channel_, err->code.c_str(),
                                non_empty_msg.c_str(), details, nullptr,
                                nullptr);
    return;
  }

  if (std::holds_alternative<EndOfStreamEventData>(event)) {
    fl_event_channel_send_end_of_stream(event_channel_, nullptr, nullptr);
  }
}

GstBusSyncReply GstVideoPlayer::HandleSyncBusMessage(GstMessage* message) {
#if defined(HAVE_GSTREAMER_GL) && HAVE_GSTREAMER_GL
  if (GST_MESSAGE_TYPE(message) == GST_MESSAGE_NEED_CONTEXT &&
      shared_gl_context_.display != nullptr &&
      shared_gl_context_.context != nullptr) {
    const gchar* context_type = nullptr;
    gst_message_parse_context_type(message, &context_type);
    if (context_type != nullptr) {
      if (std::strcmp(context_type, GST_GL_DISPLAY_CONTEXT_TYPE) == 0) {
        GstContext* ctx = gst_context_new(GST_GL_DISPLAY_CONTEXT_TYPE, TRUE);
        gst_context_set_gl_display(ctx, shared_gl_context_.display);
        gst_element_set_context(GST_ELEMENT(GST_MESSAGE_SRC(message)), ctx);
        gst_context_unref(ctx);
        return GST_BUS_DROP;
      }
      if (std::strcmp(context_type, "gst.gl.app_context") == 0) {
        GstContext* ctx = gst_context_new("gst.gl.app_context", TRUE);
        GstStructure* s = gst_context_writable_structure(ctx);
        gst_structure_set(s, "context", GST_TYPE_GL_CONTEXT,
                          shared_gl_context_.context, nullptr);
        gst_element_set_context(GST_ELEMENT(GST_MESSAGE_SRC(message)), ctx);
        gst_context_unref(ctx);
        return GST_BUS_DROP;
      }
    }
  }
#else
  (void)message;
#endif
  return GST_BUS_PASS;
}

gboolean GstVideoPlayer::HandleBusMessage(GstMessage* message) {
  if (disposed_) {
    return FALSE;
  }

  switch (GST_MESSAGE_TYPE(message)) {
    case GST_MESSAGE_ELEMENT:
      if (gst_is_missing_plugin_message(message)) {
        gchar* desc = gst_missing_plugin_message_get_description(message);
        gchar* detail =
            gst_missing_plugin_message_get_installer_detail(message);
        {
          std::lock_guard<std::mutex> lock(state_mutex_);
          missing_plugins_.push_back(MissingPluginInfo{
              desc != nullptr ? std::string(desc) : std::string(),
              detail != nullptr ? std::string(detail) : std::string(),
          });
        }
        g_free(desc);
        g_free(detail);
      }
      break;
    case GST_MESSAGE_TAG:
      HandleTagMessage(message);
      break;
    case GST_MESSAGE_ASYNC_DONE:
      if (GST_MESSAGE_SRC(message) == GST_OBJECT(pipeline_)) {
        HandleAsyncDone();
      }
      break;
    case GST_MESSAGE_BUFFERING:
      HandleBufferingMessage(message);
      break;
    case GST_MESSAGE_STATE_CHANGED:
      HandleStateChangedMessage(message);
      break;
    case GST_MESSAGE_EOS:
      HandleEosMessage();
      break;
    case GST_MESSAGE_ERROR:
      HandleErrorMessage(message);
      break;
    case GST_MESSAGE_STREAM_COLLECTION:
      HandleStreamCollectionMessage(message);
      break;
    case GST_MESSAGE_STREAMS_SELECTED:
      HandleStreamsSelectedMessage(message);
      break;
    default:
      break;
  }
  return TRUE;
}

void GstVideoPlayer::QueryVideoMetadata(int32_t* out_width,
                                        int32_t* out_height) const {
  *out_width = 0;
  *out_height = 0;
  if (appsink_ == nullptr) {
    return;
  }
  GstPad* pad = gst_element_get_static_pad(appsink_, "sink");
  if (pad == nullptr) {
    return;
  }
  GstCaps* caps = gst_pad_get_current_caps(pad);
  if (caps != nullptr) {
    GstVideoInfo vinfo;
    if (gst_video_info_from_caps(&vinfo, caps)) {
      *out_width = static_cast<int32_t>(GST_VIDEO_INFO_WIDTH(&vinfo));
      *out_height = static_cast<int32_t>(GST_VIDEO_INFO_HEIGHT(&vinfo));
    }
    gst_caps_unref(caps);
  }
  gst_object_unref(pad);
}

void GstVideoPlayer::HandleAsyncDone() {
  if (pipeline_ == nullptr) {
    return;
  }

  gint64 duration_ns = 0;
  int64_t duration_ms = 0;
  const bool has_finite_duration =
      gst_element_query_duration(pipeline_, GST_FORMAT_TIME, &duration_ns) &&
      duration_ns > 0 && duration_ns != static_cast<gint64>(GST_CLOCK_TIME_NONE);
  if (has_finite_duration) {
    duration_ms = duration_ns / GST_MSECOND;
  }

  GstQuery* latency_query = gst_query_new_latency();
  bool live_from_query = false;
  if (gst_element_query(pipeline_, latency_query)) {
    gboolean live = FALSE;
    gst_query_parse_latency(latency_query, &live, nullptr, nullptr);
    live_from_query = (live != FALSE);
  }
  gst_query_unref(latency_query);

  int32_t width = 0;
  int32_t height = 0;
  QueryVideoMetadata(&width, &height);

  InitializedEventData init_event;
  std::optional<double> pending_speed_to_apply;
  std::optional<int64_t> restore_position_ms;
  bool emit_init = false;

  {
    std::lock_guard<std::mutex> lock(state_mutex_);
    // Some GStreamer 1.28+ playbin3/PipeWire sinks report live=TRUE on
    // latency queries even for finite on-demand/file sources. Only treat the
    // latency query as live when no finite duration was reported (while still
    // preserving is_live_ set from GST_STATE_CHANGE_NO_PREROLL).
    if (!has_finite_duration && live_from_query) {
      is_live_ = true;
    }
    hardware_accel_state_.OnPipelinePrerolled();
    if (!initialized_) {
      initialized_ = true;
      emit_init = true;
      init_event.duration_ms = is_live_ ? 0 : duration_ms;
      init_event.width = width;
      init_event.height = height;
      init_event.rotation_correction = rotation_correction_;
      init_event.renderer_type =
          RendererTypeToWireString(fallback_policy_.active_renderer());
      init_event.fallback_reason = fallback_policy_.fallback_reason();
      init_event.is_live = is_live_;
      init_event.video_codec = video_codec_;
      init_event.audio_codec = audio_codec_;
      init_event.hardware_accelerated =
          hardware_accel_state_.is_hardware_accelerated();
    }
    if (pending_speed_.has_value()) {
      pending_speed_to_apply = pending_speed_;
      pending_speed_.reset();
    }
    if (pending_restore_position_ms_.has_value()) {
      restore_position_ms = pending_restore_position_ms_;
      pending_restore_position_ms_.reset();
    }
  }

  if (emit_init) {
    EnqueueEvent(std::move(init_event));
  }
  if (restore_position_ms.has_value() && *restore_position_ms > 0) {
    SeekTo(*restore_position_ms, nullptr);
  }
  if (pending_speed_to_apply.has_value()) {
    ApplyPlaybackSpeed(*pending_speed_to_apply);
  }
}

void GstVideoPlayer::HandleBufferingMessage(GstMessage* message) {
  gint percent = 100;
  gst_message_parse_buffering(message, &percent);
  percent = std::clamp(percent, 0, 100);

  bool emit_start = false;
  bool emit_end = false;
  bool should_pause = false;
  bool should_resume = false;

  {
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (percent < 100) {
      if (!is_buffering_) {
        is_buffering_ = true;
        emit_start = true;
      }
      if (!is_live_ && desired_playing_) {
        should_pause = true;
      }
    } else {
      if (is_buffering_) {
        is_buffering_ = false;
        emit_end = true;
      }
      if (!is_live_ && desired_playing_) {
        should_resume = true;
      }
    }
  }

  if (should_pause && pipeline_ != nullptr) {
    gst_element_set_state(pipeline_, GST_STATE_PAUSED);
  } else if (should_resume && pipeline_ != nullptr) {
    gst_element_set_state(pipeline_, GST_STATE_PLAYING);
  }

  if (emit_start) {
    EnqueueEvent(BufferingStartEventData{});
  }

  BufferingUpdateEventData update;
  if (pipeline_ != nullptr) {
    GstQuery* query = gst_query_new_buffering(GST_FORMAT_TIME);
    if (gst_element_query(pipeline_, query)) {
      const guint n_ranges = gst_query_get_n_buffering_ranges(query);
      for (guint i = 0; i < n_ranges; ++i) {
        gint64 start_ns = 0;
        gint64 stop_ns = 0;
        if (gst_query_parse_nth_buffering_range(query, i, &start_ns,
                                                &stop_ns) &&
            start_ns >= 0 && stop_ns >= start_ns) {
          update.ranges_ms.emplace_back(start_ns / GST_MSECOND,
                                        stop_ns / GST_MSECOND);
        }
      }
    }
    gst_query_unref(query);

    if (update.ranges_ms.empty()) {
      gint64 duration_ns = 0;
      if (gst_element_query_duration(pipeline_, GST_FORMAT_TIME,
                                     &duration_ns) &&
          duration_ns > 0) {
        const int64_t duration_ms = duration_ns / GST_MSECOND;
        const int64_t buffered_end_ms =
            (duration_ms * static_cast<int64_t>(percent)) / 100;
        update.ranges_ms.emplace_back(0, buffered_end_ms);
      }
    }
  }
  if (!update.ranges_ms.empty()) {
    EnqueueEvent(std::move(update));
  }

  if (emit_end) {
    EnqueueEvent(BufferingEndEventData{});
  }
}

void GstVideoPlayer::HandleTagMessage(GstMessage* message) {
  GstTagList* tags = nullptr;
  gst_message_parse_tag(message, &tags);
  if (tags == nullptr) {
    return;
  }

  std::lock_guard<std::mutex> lock(state_mutex_);
  gchar* str_val = nullptr;
  if (gst_tag_list_get_string(tags, GST_TAG_VIDEO_CODEC, &str_val) &&
      str_val != nullptr) {
    video_codec_ = std::string(str_val);
    g_free(str_val);
    str_val = nullptr;
  }
  if (gst_tag_list_get_string(tags, GST_TAG_AUDIO_CODEC, &str_val) &&
      str_val != nullptr) {
    audio_codec_ = std::string(str_val);
    g_free(str_val);
    str_val = nullptr;
  }
  if (gst_tag_list_get_string(tags, GST_TAG_IMAGE_ORIENTATION, &str_val) &&
      str_val != nullptr) {
    rotation_correction_ = ParseImageOrientationDegrees(str_val);
    g_free(str_val);
    str_val = nullptr;
  }

  gst_tag_list_unref(tags);
}

void GstVideoPlayer::HandleStateChangedMessage(GstMessage* message) {
  if (GST_MESSAGE_SRC(message) != GST_OBJECT(pipeline_)) {
    return;
  }
  GstState old_state = GST_STATE_NULL;
  GstState new_state = GST_STATE_NULL;
  GstState pending_state = GST_STATE_VOID_PENDING;
  gst_message_parse_state_changed(message, &old_state, &new_state,
                                  &pending_state);

  const bool is_playing = (new_state == GST_STATE_PLAYING);
  bool should_emit = false;
  {
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (is_playing != last_emitted_playing_) {
      last_emitted_playing_ = is_playing;
      should_emit = true;
    }
  }
  if (should_emit) {
    EnqueueEvent(IsPlayingStateUpdateEventData{is_playing});
  }
}

void GstVideoPlayer::HandleEosMessage() {
  bool should_loop = false;
  double speed = 1.0;
  {
    std::lock_guard<std::mutex> lock(state_mutex_);
    should_loop = looping_;
    speed = playback_speed_;
  }

  if (should_loop && pipeline_ != nullptr) {
    gst_element_seek(
        pipeline_, speed, GST_FORMAT_TIME,
        static_cast<GstSeekFlags>(GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_KEY_UNIT),
        GST_SEEK_TYPE_SET, 0, GST_SEEK_TYPE_NONE, GST_CLOCK_TIME_NONE);
    gst_element_set_state(pipeline_, GST_STATE_PLAYING);
    return;
  }

  bool emit_not_playing = false;
  {
    std::lock_guard<std::mutex> lock(state_mutex_);
    desired_playing_ = false;
    if (last_emitted_playing_) {
      last_emitted_playing_ = false;
      emit_not_playing = true;
    }
  }
  UpdateDisplaySleepInhibition(false);
  if (pipeline_ != nullptr) {
    gst_element_set_state(pipeline_, GST_STATE_PAUSED);
  }
  if (emit_not_playing) {
    EnqueueEvent(IsPlayingStateUpdateEventData{false});
  }
  EnqueueEvent(CompletedEventData{});
}

void GstVideoPlayer::HandleErrorMessage(GstMessage* message) {
  GError* err = nullptr;
  gchar* debug = nullptr;
  gst_message_parse_error(message, &err, &debug);

  const std::string domain_str =
      (err != nullptr && g_quark_to_string(err->domain) != nullptr)
          ? std::string(g_quark_to_string(err->domain))
          : std::string();
  const int err_code = err != nullptr ? err->code : 0;
  const std::string err_msg =
      (err != nullptr && err->message != nullptr)
          ? std::string(err->message)
          : std::string("GStreamer pipeline error.");
  const std::string debug_str =
      debug != nullptr ? std::string(debug) : std::string();

  if (err != nullptr) g_error_free(err);
  if (debug != nullptr) g_free(debug);

  // Tiered Fallback 1: Audio sink failure -> silent playback via fakesink.
  if (IsAudioSinkElement(GST_MESSAGE_SRC(message)) &&
      fallback_policy_.OnAudioSinkFailure(err_msg)) {
    TeardownPipeline();
    std::string rebuild_err;
    if (RebuildPipelineForFallback(&rebuild_err)) {
      return;
    }
  }

  // Tiered Fallback 2: Runtime GL sink failure -> software pixel_buffer.
  if (fallback_policy_.active_renderer() == RendererType::kGlTexture &&
      pipeline_uses_gl_sink_ &&
      (IsGlElement(GST_MESSAGE_SRC(message)) ||
       GST_MESSAGE_SRC(message) == GST_OBJECT(appsink_))) {
    // Stop streaming threads before mutating renderer state or switching
    // VplGlTexture to software upload.
    TeardownPipeline();
    pipeline_uses_gl_sink_ = false;
    pipeline_uses_gl_sink_atomic_.store(false, std::memory_order_release);
#if defined(HAVE_GSTREAMER_GL) && HAVE_GSTREAMER_GL
    shared_gl_context_.Reset();
    GlobalGlProbeCache().RecordUnavailable(err_msg);
#endif
    const auto transition = fallback_policy_.OnGlRendererFailure(err_msg);
    if (transition.has_value()) {
#if defined(HAVE_GSTREAMER_GL) && HAVE_GSTREAMER_GL
      if (gl_texture_ != nullptr) {
        vpl_gl_texture_enable_software_upload(gl_texture_);
      }
#endif
      EnqueueEvent(RendererFallbackEventData{
          RendererTypeToWireString(transition->from_renderer),
          RendererTypeToWireString(transition->to_renderer),
          transition->reason,
      });
      std::string rebuild_err;
      if (RebuildPipelineForFallback(&rebuild_err)) {
        return;
      }
      ErrorEventDetails details;
      details.gstreamer_domain = domain_str;
      details.gstreamer_code = err_code;
      details.debug_info = debug_str;
      details.renderer_type =
          RendererTypeToWireString(fallback_policy_.active_renderer());
      details.source_uri = options_.uri;
      EnqueueEvent(ErrorEventData{
          error_code::kRendererFallbackFailed,
          rebuild_err.empty() ? "Renderer fallback to software failed."
                              : rebuild_err,
          std::move(details),
      });
      return;
    }
  }

  // Tiered Fallback 3: Hardware decoder preroll/decode failure -> single
  // automatic retry with software decoding forced.
  bool hw_active = false;
  bool not_initialized = false;
  std::vector<MissingPluginInfo> missing_copy;
  {
    std::lock_guard<std::mutex> lock(state_mutex_);
    hw_active = hardware_accel_state_.is_hardware_accelerated();
    not_initialized = !initialized_;
    missing_copy = missing_plugins_;
  }

  const bool is_decode_or_preroll =
      not_initialized ||
      (domain_str == gst_error::kStreamDomain &&
       (err_code == gst_error::kStreamDecode ||
        err_code == gst_error::kStreamFailed ||
        err_code == gst_error::kStreamFormat));
  if (missing_copy.empty() &&
      fallback_policy_.ShouldRetryWithSoftwareDecode(is_decode_or_preroll,
                                                     hw_active)) {
    TeardownPipeline();
    software_decode_forced_atomic_.store(
        fallback_policy_.software_decode_forced(), std::memory_order_release);
    std::string rebuild_err;
    if (RebuildPipelineForFallback(&rebuild_err)) {
      return;
    }
  }

  // Unrecoverable error: classify into structured protocol error code.
  const ClassifiedError classified =
      ClassifyGStreamerError(domain_str, err_code, err_msg, debug_str,
                             options_.uri, missing_copy);

  ErrorEventDetails details;
  if (!classified.gstreamer_domain.empty()) {
    details.gstreamer_domain = classified.gstreamer_domain;
  }
  details.gstreamer_code = classified.gstreamer_code;
  if (!classified.debug_info.empty()) {
    details.debug_info = classified.debug_info;
  }
  details.missing_plugins = classified.missing_plugins;
  details.suggested_packages = classified.suggested_packages;
  details.renderer_type =
      RendererTypeToWireString(fallback_policy_.active_renderer());
  details.source_uri = options_.uri;

  EnqueueEvent(ErrorEventData{classified.code, classified.message,
                              std::move(details)});
}

void GstVideoPlayer::HandleStreamCollectionMessage(GstMessage* message) {
  GstStreamCollection* collection = nullptr;
  gst_message_parse_stream_collection(message, &collection);
  if (collection == nullptr) {
    return;
  }
  std::lock_guard<std::mutex> lock(state_mutex_);
  if (stream_collection_ != nullptr) {
    gst_object_unref(stream_collection_);
  }
  stream_collection_ = collection;  // Transfers ref from parse.
}

void GstVideoPlayer::HandleStreamsSelectedMessage(GstMessage* message) {
  const guint count = gst_message_streams_selected_get_size(message);
  std::lock_guard<std::mutex> lock(state_mutex_);
  for (guint i = 0; i < count; ++i) {
    GstStream* stream = gst_message_streams_selected_get_stream(message, i);
    if (stream == nullptr) {
      continue;
    }
    const gchar* sid = gst_stream_get_stream_id(stream);
    const GstStreamType stype = gst_stream_get_stream_type(stream);
    if (sid != nullptr) {
      if ((stype & GST_STREAM_TYPE_AUDIO) != 0) {
        selected_audio_stream_id_ = sid;
      } else if ((stype & GST_STREAM_TYPE_VIDEO) != 0) {
        selected_video_stream_id_ = sid;
      }
    }
    gst_object_unref(stream);
  }
}

GstFlowReturn GstVideoPlayer::HandleVideoSample(GstSample* sample) {
  if (sample == nullptr) {
    return GST_FLOW_OK;
  }
  if (!alive_token_->load(std::memory_order_acquire)) {
    gst_sample_unref(sample);
    return GST_FLOW_FLUSHING;
  }

#if defined(HAVE_GSTREAMER_GL) && HAVE_GSTREAMER_GL
  if (pipeline_uses_gl_sink_atomic_.load(std::memory_order_acquire) &&
      gl_texture_ != nullptr) {
    vpl_gl_texture_set_sample(gl_texture_, sample);
    gst_sample_unref(sample);
    ScheduleTextureFrameAvailable();
    return GST_FLOW_OK;
  }
#endif

  GstCaps* caps = gst_sample_get_caps(sample);
  GstBuffer* buffer = gst_sample_get_buffer(sample);
  GstVideoInfo vinfo;
  if (caps != nullptr && buffer != nullptr &&
      gst_video_info_from_caps(&vinfo, caps)) {
    GstVideoFrame frame{};
    if (gst_video_frame_map(&frame, &vinfo, buffer, GST_MAP_READ)) {
      const auto* data =
          static_cast<const uint8_t*>(GST_VIDEO_FRAME_PLANE_DATA(&frame, 0));
      const uint32_t width =
          static_cast<uint32_t>(GST_VIDEO_INFO_WIDTH(&vinfo));
      const uint32_t height =
          static_cast<uint32_t>(GST_VIDEO_INFO_HEIGHT(&vinfo));
      const size_t stride =
          static_cast<size_t>(GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 0));
      const bool wrote = frame_buffer_->WriteFrame(data, width, height, stride);
      gst_video_frame_unmap(&frame);
      if (wrote) {
        ScheduleTextureFrameAvailable();
      }
    }
  }
  gst_sample_unref(sample);
  return GST_FLOW_OK;
}

void GstVideoPlayer::OnSourceSetup(GstElement* source) {
  if (source == nullptr || options_.http_headers.empty()) {
    return;
  }

  GObjectClass* klass = G_OBJECT_GET_CLASS(source);
  if (g_object_class_find_property(klass, "extra-headers") == nullptr) {
    return;
  }

  GstStructure* extra_headers = gst_structure_new_empty("extra-headers");
  for (const auto& [name, value] : options_.http_headers) {
    if (ToLowerAscii(name) == "user-agent" &&
        g_object_class_find_property(klass, "user-agent") != nullptr) {
      g_object_set(source, "user-agent", value.c_str(), nullptr);
    }
    gst_structure_set(extra_headers, name.c_str(), G_TYPE_STRING, value.c_str(),
                      nullptr);
  }
  g_object_set(source, "extra-headers", extra_headers, nullptr);
  gst_structure_free(extra_headers);
}

void GstVideoPlayer::OnDeepElementAdded(GstElement* element) {
  if (element == nullptr) {
    return;
  }
  GstElementFactory* factory = gst_element_get_factory(element);
  if (factory != nullptr) {
    const gchar* name =
        gst_plugin_feature_get_name(GST_PLUGIN_FEATURE(factory));
    const gchar* klass =
        gst_element_factory_get_metadata(factory, GST_ELEMENT_METADATA_KLASS);
    const std::string name_str = name != nullptr ? name : "";
    const std::string klass_str = klass != nullptr ? klass : "";
    if (klass_str.find("Decoder") != std::string::npos &&
        klass_str.find("Video") != std::string::npos &&
        IsHardwareDecoderFactory(name_str, klass_str)) {
      std::lock_guard<std::mutex> lock(state_mutex_);
      hardware_accel_state_.OnHardwareDecoderPlugged();
    }
  }

  // If software decoding is forced after a hardware preroll failure, skip
  // hardware decoders per-player via autoplug-select without mutating global
  // GStreamer registry ranks.
  if (software_decode_forced_atomic_.load(std::memory_order_acquire) &&
      g_signal_lookup("autoplug-select", G_OBJECT_TYPE(element)) != 0) {
    g_signal_connect(element, "autoplug-select",
                     G_CALLBACK(OnAutoplugSelectSignal), this);
  }
}

int GstVideoPlayer::OnAutoplugSelect(GstElementFactory* factory) {
  // GstAutoplugSelectResult: 0 = TRY, 1 = EXPOSE, 2 = SKIP.
  if (factory != nullptr &&
      software_decode_forced_atomic_.load(std::memory_order_acquire)) {
    const gchar* name =
        gst_plugin_feature_get_name(GST_PLUGIN_FEATURE(factory));
    const gchar* klass =
        gst_element_factory_get_metadata(factory, GST_ELEMENT_METADATA_KLASS);
    if (IsHardwareDecoderFactory(name != nullptr ? name : "",
                                 klass != nullptr ? klass : "")) {
      return 2;  // GST_AUTOPLUG_SELECT_SKIP
    }
  }
  return 0;  // GST_AUTOPLUG_SELECT_TRY
}

// Static trampolines.

FlMethodErrorResponse* GstVideoPlayer::OnEventListen(FlEventChannel* /*channel*/,
                                                     FlValue* /*args*/,
                                                     gpointer user_data) {
  auto* self = static_cast<GstVideoPlayer*>(user_data);
  self->event_queue_->SetListening(true);
  self->FlushEventsOnMainThread();
  return nullptr;
}

FlMethodErrorResponse* GstVideoPlayer::OnEventCancel(FlEventChannel* /*channel*/,
                                                     FlValue* /*args*/,
                                                     gpointer user_data) {
  auto* self = static_cast<GstVideoPlayer*>(user_data);
  self->event_queue_->SetListening(false);
  return nullptr;
}

gboolean GstVideoPlayer::OnIdleFlushEvents(gpointer user_data) {
  std::unique_ptr<MainThreadContext> ctx(
      static_cast<MainThreadContext*>(user_data));
  if (ctx->alive->load(std::memory_order_acquire) && ctx->player != nullptr) {
    ctx->player->FlushEventsOnMainThread();
  }
  return G_SOURCE_REMOVE;
}

gboolean GstVideoPlayer::OnIdleMarkTextureFrameAvailable(gpointer user_data) {
  std::unique_ptr<MainThreadContext> ctx(
      static_cast<MainThreadContext*>(user_data));
  if (ctx->alive->load(std::memory_order_acquire) && ctx->player != nullptr) {
    ctx->player->MarkTextureFrameAvailableOnMainThread();
  }
  return G_SOURCE_REMOVE;
}

#if defined(HAVE_GSTREAMER_GL) && HAVE_GSTREAMER_GL
void GstVideoPlayer::HandleGlProbeResultOnMainThread(
    FlutterGlProbeResult result) {
  if (disposed_) {
    return;
  }

  if (!result.usable_for_gl_texture || !result.shared_context.IsValid()) {
    pipeline_uses_gl_sink_ = false;
    pipeline_uses_gl_sink_atomic_.store(false, std::memory_order_release);
    if (gl_texture_ != nullptr) {
      vpl_gl_texture_enable_software_upload(gl_texture_);
    }
    const auto transition =
        fallback_policy_.OnGlRendererFailure(result.fallback_reason);
    if (transition.has_value()) {
      EnqueueEvent(RendererFallbackEventData{
          RendererTypeToWireString(transition->from_renderer),
          RendererTypeToWireString(transition->to_renderer),
          transition->reason,
      });
    }
    // Pipeline is already running the safe Tier 2 CPU RGBA sink — no rebuild
    // required!
    return;
  }

  if (fallback_policy_.active_renderer() != RendererType::kGlTexture) {
    return;
  }

  bool is_live = false;
  bool should_play = false;
  {
    std::lock_guard<std::mutex> lock(state_mutex_);
    is_live = is_live_;
    should_play = desired_playing_;
  }
  const int64_t current_pos_ms = (!is_live) ? GetPositionMs() : 0;
  if (current_pos_ms > 0) {
    std::lock_guard<std::mutex> lock(state_mutex_);
    pending_restore_position_ms_ = current_pos_ms;
  }

  // Tear down the temporary CPU RGBA pipeline before installing Flutter's
  // wrapped GstGLContext so HandleSyncBusMessage never races with mutation.
  TeardownPipeline();
  shared_gl_context_ = std::move(result.shared_context);
  pipeline_uses_gl_sink_ = true;
  pipeline_uses_gl_sink_atomic_.store(true, std::memory_order_release);

  std::string err_code;
  std::string err_msg;
  if (BuildAndStartPipeline(&err_code, &err_msg)) {
    if (should_play && pipeline_ != nullptr) {
      gst_element_set_state(pipeline_, GST_STATE_PLAYING);
    }
    return;
  }

  // Upgrade to GL sink failed synchronously: revert cleanly to Tier 2 CPU RGBA.
  TeardownPipeline();
  shared_gl_context_.Reset();
  pipeline_uses_gl_sink_ = false;
  pipeline_uses_gl_sink_atomic_.store(false, std::memory_order_release);
  {
    std::lock_guard<std::mutex> lock(state_mutex_);
    pending_restore_position_ms_.reset();
  }
  const std::string fail_reason =
      err_msg.empty()
          ? "Failed to construct GStreamer OpenGL video sink; "
            "using pixel buffer renderer"
          : err_msg;
  GlobalGlProbeCache().RecordUnavailable(fail_reason);
  if (gl_texture_ != nullptr) {
    vpl_gl_texture_enable_software_upload(gl_texture_);
  }
  const auto transition = fallback_policy_.OnGlRendererFailure(fail_reason);
  if (transition.has_value()) {
    EnqueueEvent(RendererFallbackEventData{
        RendererTypeToWireString(transition->from_renderer),
        RendererTypeToWireString(transition->to_renderer),
        transition->reason,
    });
  }
  std::string rebuild_err;
  RebuildPipelineForFallback(&rebuild_err);
}

void GstVideoPlayer::HandleGlRuntimeErrorOnMainThread(
    const std::string& reason) {
  if (disposed_) {
    return;
  }
  TeardownPipeline();
  shared_gl_context_.Reset();
  pipeline_uses_gl_sink_ = false;
  pipeline_uses_gl_sink_atomic_.store(false, std::memory_order_release);
  if (gl_texture_ != nullptr) {
    vpl_gl_texture_enable_software_upload(gl_texture_);
  }
  const auto transition = fallback_policy_.OnUnsharedGlTextureRejected(reason);
  if (transition.has_value()) {
    EnqueueEvent(RendererFallbackEventData{
        RendererTypeToWireString(transition->from_renderer),
        RendererTypeToWireString(transition->to_renderer),
        transition->reason,
    });
    std::string rebuild_err;
    RebuildPipelineForFallback(&rebuild_err);
  }
}

gboolean GstVideoPlayer::OnIdleGlProbeResult(gpointer user_data) {
  std::unique_ptr<GlProbeIdleContext> ctx(
      static_cast<GlProbeIdleContext*>(user_data));
  if (ctx->alive->load(std::memory_order_acquire) && ctx->player != nullptr) {
    ctx->player->HandleGlProbeResultOnMainThread(std::move(ctx->result));
  }
  return G_SOURCE_REMOVE;
}

gboolean GstVideoPlayer::OnIdleGlRuntimeError(gpointer user_data) {
  std::unique_ptr<GlRuntimeErrorIdleContext> ctx(
      static_cast<GlRuntimeErrorIdleContext*>(user_data));
  if (ctx->alive->load(std::memory_order_acquire) && ctx->player != nullptr) {
    ctx->player->HandleGlRuntimeErrorOnMainThread(ctx->reason);
  }
  return G_SOURCE_REMOVE;
}
#endif

GstBusSyncReply GstVideoPlayer::OnSyncBusMessage(GstBus* /*bus*/,
                                                 GstMessage* message,
                                                 gpointer user_data) {
  auto* self = static_cast<GstVideoPlayer*>(user_data);
  return self->HandleSyncBusMessage(message);
}

gboolean GstVideoPlayer::OnBusMessage(GstBus* /*bus*/,
                                      GstMessage* message,
                                      gpointer user_data) {
  auto* self = static_cast<GstVideoPlayer*>(user_data);
  return self->HandleBusMessage(message);
}

GstFlowReturn GstVideoPlayer::OnAppSinkNewPreroll(GstAppSink* appsink,
                                                  gpointer user_data) {
  auto* self = static_cast<GstVideoPlayer*>(user_data);
  if (!self->alive_token_->load(std::memory_order_acquire)) {
    return GST_FLOW_FLUSHING;
  }
  return self->HandleVideoSample(gst_app_sink_pull_preroll(appsink));
}

GstFlowReturn GstVideoPlayer::OnAppSinkNewSample(GstAppSink* appsink,
                                                 gpointer user_data) {
  auto* self = static_cast<GstVideoPlayer*>(user_data);
  if (!self->alive_token_->load(std::memory_order_acquire)) {
    return GST_FLOW_FLUSHING;
  }
  return self->HandleVideoSample(gst_app_sink_pull_sample(appsink));
}

void GstVideoPlayer::OnSourceSetupSignal(GstElement* /*playbin*/,
                                         GstElement* source,
                                         gpointer user_data) {
  auto* self = static_cast<GstVideoPlayer*>(user_data);
  self->OnSourceSetup(source);
}

void GstVideoPlayer::OnDeepElementAddedSignal(GstBin* /*bin*/,
                                              GstBin* /*sub_bin*/,
                                              GstElement* element,
                                              gpointer user_data) {
  auto* self = static_cast<GstVideoPlayer*>(user_data);
  self->OnDeepElementAdded(element);
}

gint GstVideoPlayer::OnAutoplugSelectSignal(GstElement* /*bin*/,
                                            GstPad* /*pad*/,
                                            GstCaps* /*caps*/,
                                            GstElementFactory* factory,
                                            gpointer user_data) {
  auto* self = static_cast<GstVideoPlayer*>(user_data);
  return self->OnAutoplugSelect(factory);
}

}  // namespace video_player_linux
