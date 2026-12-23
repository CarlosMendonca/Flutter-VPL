// Copyright 2026 Carlos Mendonça
// SPDX-License-Identifier: BSD-3-Clause

#ifndef VIDEO_PLAYER_LINUX_GST_VIDEO_PLAYER_H_
#define VIDEO_PLAYER_LINUX_GST_VIDEO_PLAYER_H_

#include <flutter_linux/flutter_linux.h>
#include <gst/app/gstappsink.h>
#include <gst/gst.h>

#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "event_queue.h"
#include "fallback_policy.h"
#include "frame_buffer.h"
#include "gl_texture.h"
#include "missing_plugin_parser.h"
#include "pixel_buffer_texture.h"

namespace video_player_linux {

// Parameters passed to GstVideoPlayer::Create().
struct PlayerCreateOptions {
  std::string uri;
  std::map<std::string, std::string> http_headers;
  std::optional<std::string> format_hint;
  std::optional<int64_t> back_buffer_duration_ms;
  bool allow_background_playback = false;
};

// Structured audio track info matching parseNativeAudioTracks() in Dart.
struct AudioTrackInfo {
  std::string id;
  std::optional<std::string> label;
  std::optional<std::string> language;
  bool is_selected = false;
  std::optional<int64_t> bitrate;
  std::optional<int32_t> sample_rate;
  std::optional<int32_t> channel_count;
  std::optional<std::string> codec;
};

// Structured video track info matching parseNativeVideoTracks() in Dart.
struct VideoTrackInfo {
  std::string id;
  bool is_selected = false;
  std::optional<std::string> label;
  std::optional<int64_t> bitrate;
  std::optional<int32_t> width;
  std::optional<int32_t> height;
  std::optional<double> frame_rate;
  std::optional<std::string> codec;
};

// Structured diagnostics snapshot matching VideoPlayerLinuxDiagnostics.
struct DiagnosticsSnapshot {
  int64_t player_id = 0;
  int64_t texture_id = 0;
  std::string renderer_type;
  std::optional<std::string> fallback_reason;
  std::string gstreamer_version;
  std::optional<std::string> video_codec;
  std::optional<std::string> audio_codec;
  bool is_live = false;
  bool hardware_accelerated = false;
};

// Manages a single GStreamer playback pipeline, Flutter texture registration,
// per-player EventChannel, tiered fallback degradation, and GLib main-thread
// marshaling.
class GstVideoPlayer {
 public:
  GstVideoPlayer(int64_t player_id,
                 FlBinaryMessenger* messenger,
                 FlTextureRegistrar* texture_registrar,
                 FlView* view);
  ~GstVideoPlayer();

  GstVideoPlayer(const GstVideoPlayer&) = delete;
  GstVideoPlayer& operator=(const GstVideoPlayer&) = delete;

  // Initializes the Flutter texture, registers the per-player EventChannel,
  // builds the GStreamer pipeline, and starts prerolling.
  // Returns true on success; on failure populates `out_error_code` and
  // `out_error_message`.
  bool Create(const PlayerCreateOptions& options,
              std::string* out_error_code,
              std::string* out_error_message);

  // Tears down the GStreamer pipeline, unregisters the texture, closes the
  // EventChannel, and releases all native resources. Safe to call multiple
  // times.
  void Dispose();

  int64_t player_id() const { return player_id_; }
  int64_t texture_id() const { return texture_id_; }

  bool Play(std::string* out_error_message);
  bool Pause(std::string* out_error_message);
  void SetLooping(bool looping);
  void SetVolume(double volume);
  bool SetPlaybackSpeed(double speed, std::string* out_error_message);
  bool SeekTo(int64_t position_ms, std::string* out_error_message);
  int64_t GetPositionMs() const;
  void SetPreventsDisplaySleep(bool prevents_display_sleep);

  std::vector<AudioTrackInfo> GetAudioTracks() const;
  bool SelectAudioTrack(int track_index, std::string* out_error_message);

  std::vector<VideoTrackInfo> GetVideoTracks() const;
  bool SelectVideoTrack(std::optional<int> track_index,
                        std::string* out_error_message);

  DiagnosticsSnapshot GetDiagnostics() const;

 private:
  struct MainThreadContext {
    GstVideoPlayer* player = nullptr;
    std::shared_ptr<std::atomic<bool>> alive;
  };

  // Pipeline construction & teardown helpers.
  bool BuildAndStartPipeline(std::string* out_error_code,
                             std::string* out_error_message);
  void TeardownPipeline();
  GstElement* BuildAudioSink();
  GstElement* BuildVideoSink(bool use_gl_sink);
  void AttachSourceAndDecoderSignals();
  bool RebuildPipelineForFallback(std::string* out_error_message);

  // Event queuing & GLib main-thread marshaling.
  void EnqueueEvent(PlayerEvent event);
  void ScheduleEventFlush();
  void FlushEventsOnMainThread();
  void SendEventToChannel(const PlayerEvent& event);
  void ScheduleTextureFrameAvailable();
  void MarkTextureFrameAvailableOnMainThread();

#if defined(HAVE_GSTREAMER_GL) && HAVE_GSTREAMER_GL
  void HandleGlProbeResultOnMainThread(FlutterGlProbeResult result);
  void HandleGlRuntimeErrorOnMainThread(const std::string& reason);
  static gboolean OnIdleGlProbeResult(gpointer user_data);
  static gboolean OnIdleGlRuntimeError(gpointer user_data);
#endif

  // GStreamer bus & pad/appsink handlers.
  GstBusSyncReply HandleSyncBusMessage(GstMessage* message);
  gboolean HandleBusMessage(GstMessage* message);
  void HandleAsyncDone();
  void HandleBufferingMessage(GstMessage* message);
  void HandleTagMessage(GstMessage* message);
  void HandleErrorMessage(GstMessage* message);
  void HandleEosMessage();
  void HandleStateChangedMessage(GstMessage* message);
  void HandleStreamCollectionMessage(GstMessage* message);
  void HandleStreamsSelectedMessage(GstMessage* message);

  GstFlowReturn HandleVideoSample(GstSample* sample);
  void OnSourceSetup(GstElement* source);
  void OnDeepElementAdded(GstElement* element);
  int OnAutoplugSelect(GstElementFactory* factory);

  void QueryVideoMetadata(int32_t* out_width, int32_t* out_height) const;
  void UpdateDisplaySleepInhibition(bool playing);
  bool ApplyPlaybackSpeed(double speed);

  // Static GLib / GStreamer trampolines.
  static FlMethodErrorResponse* OnEventListen(FlEventChannel* channel,
                                              FlValue* args,
                                              gpointer user_data);
  static FlMethodErrorResponse* OnEventCancel(FlEventChannel* channel,
                                              FlValue* args,
                                              gpointer user_data);
  static gboolean OnIdleFlushEvents(gpointer user_data);
  static gboolean OnIdleMarkTextureFrameAvailable(gpointer user_data);
  static GstBusSyncReply OnSyncBusMessage(GstBus* bus,
                                          GstMessage* message,
                                          gpointer user_data);
  static gboolean OnBusMessage(GstBus* bus,
                               GstMessage* message,
                               gpointer user_data);
  static GstFlowReturn OnAppSinkNewPreroll(GstAppSink* appsink,
                                           gpointer user_data);
  static GstFlowReturn OnAppSinkNewSample(GstAppSink* appsink,
                                          gpointer user_data);
  static void OnSourceSetupSignal(GstElement* playbin,
                                  GstElement* source,
                                  gpointer user_data);
  static void OnDeepElementAddedSignal(GstBin* bin,
                                       GstBin* sub_bin,
                                       GstElement* element,
                                       gpointer user_data);
  static gint OnAutoplugSelectSignal(GstElement* bin,
                                     GstPad* pad,
                                     GstCaps* caps,
                                     GstElementFactory* factory,
                                     gpointer user_data);

  int64_t player_id_ = 0;
  int64_t texture_id_ = 0;

  FlBinaryMessenger* messenger_ = nullptr;
  FlTextureRegistrar* texture_registrar_ = nullptr;
  FlView* view_ = nullptr;

  FlEventChannel* event_channel_ = nullptr;
  FlTexture* texture_ = nullptr;
  VplPixelBufferTexture* pixel_buffer_texture_ = nullptr;
#if defined(HAVE_GSTREAMER_GL) && HAVE_GSTREAMER_GL
  VplGlTexture* gl_texture_ = nullptr;
  FlutterGstGlContext shared_gl_context_;
#endif

  std::shared_ptr<FrameBuffer> frame_buffer_;
  std::shared_ptr<EventQueue> event_queue_;
  std::shared_ptr<std::atomic<bool>> alive_token_;

  PlayerCreateOptions options_;
  FallbackPolicy fallback_policy_;
  // Tracks whether the currently active GStreamer pipeline uses the GL sink
  // (`glupload ! glcolorconvert ! appsink(memory:GLMemory)`) versus the Tier 2
  // CPU RGBA sink (`videoconvert ! appsink(RGBA)`).
  bool pipeline_uses_gl_sink_ = false;
  // Lock-free atomic mirrors for GStreamer streaming threads so they never
  // race with main-thread fallback_policy_ or pipeline transitions.
  std::atomic<bool> pipeline_uses_gl_sink_atomic_{false};
  std::atomic<bool> software_decode_forced_atomic_{false};
  std::atomic<bool> frame_notify_pending_{false};

  GstElement* pipeline_ = nullptr;
  GstElement* appsink_ = nullptr;
  guint bus_watch_id_ = 0;
  bool is_playbin3_ = false;
  bool disposed_ = false;

  // Mutable playback/metadata state.
  mutable std::mutex state_mutex_;
  bool initialized_ = false;
  bool looping_ = false;
  bool desired_playing_ = false;
  bool last_emitted_playing_ = false;
  bool is_buffering_ = false;
  bool is_live_ = false;
  HardwareAccelerationState hardware_accel_state_;
  double volume_ = 1.0;
  double playback_speed_ = 1.0;
  std::optional<double> pending_speed_;
  std::optional<int64_t> pending_restore_position_ms_;
  int32_t rotation_correction_ = 0;
  std::optional<std::string> video_codec_;
  std::optional<std::string> audio_codec_;
  std::vector<MissingPluginInfo> missing_plugins_;

  // playbin3 stream collection state.
  GstStreamCollection* stream_collection_ = nullptr;
  std::string selected_audio_stream_id_;
  std::string selected_video_stream_id_;

  // Display sleep inhibition state (GTK main thread only).
  bool prevents_display_sleep_ = false;
  guint inhibit_cookie_ = 0;
};

}  // namespace video_player_linux

#endif  // VIDEO_PLAYER_LINUX_GST_VIDEO_PLAYER_H_
