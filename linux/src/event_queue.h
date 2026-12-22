// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VIDEO_PLAYER_LINUX_EVENT_QUEUE_H_
#define VIDEO_PLAYER_LINUX_EVENT_QUEUE_H_

#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace video_player_linux {

struct InitializedEventData {
  int64_t duration_ms = 0;
  int32_t width = 0;
  int32_t height = 0;
  int32_t rotation_correction = 0;
  std::string renderer_type;
  std::optional<std::string> fallback_reason;
  bool is_live = false;
  std::optional<std::string> video_codec;
  std::optional<std::string> audio_codec;
  bool hardware_accelerated = false;
};

struct CompletedEventData {};
struct BufferingStartEventData {};
struct BufferingEndEventData {};

struct BufferingUpdateEventData {
  std::vector<std::pair<int64_t, int64_t>> ranges_ms;
};

struct IsPlayingStateUpdateEventData {
  bool is_playing = false;
};

struct RendererFallbackEventData {
  std::string from_renderer;
  std::string to_renderer;
  std::string reason;
};

struct ErrorEventDetails {
  std::optional<std::string> gstreamer_domain;
  std::optional<int32_t> gstreamer_code;
  std::optional<std::string> debug_info;
  std::vector<std::string> missing_plugins;
  std::vector<std::string> suggested_packages;
  std::optional<std::string> renderer_type;
  std::optional<std::string> source_uri;
};

struct ErrorEventData {
  std::string code;
  std::string message;
  std::optional<ErrorEventDetails> details;
};

struct EndOfStreamEventData {};

using PlayerEvent = std::variant<InitializedEventData,
                                 CompletedEventData,
                                 BufferingStartEventData,
                                 BufferingEndEventData,
                                 BufferingUpdateEventData,
                                 IsPlayingStateUpdateEventData,
                                 RendererFallbackEventData,
                                 ErrorEventData,
                                 EndOfStreamEventData>;

// Thread-safe FIFO queue buffering per-player EventChannel messages until
// Dart subscribes (`listen_cb`), then draining them in order without races.
class EventQueue {
 public:
  static constexpr size_t kDefaultMaxQueuedEvents = 256;

  explicit EventQueue(size_t max_queued_events = kDefaultMaxQueuedEvents);

  EventQueue(const EventQueue&) = delete;
  EventQueue& operator=(const EventQueue&) = delete;

  // Enqueues `event` in FIFO order.
  // - Drops duplicate InitializedEventData (at-most-once protocol invariant).
  // - Drops all events after Close().
  // - Enforces bounded capacity while prioritizing InitializedEventData and
  //   ErrorEventData over coalescable BufferingUpdateEventData.
  // Returns true if a listener is currently attached and the caller should
  // schedule a main-thread DrainIfListening().
  bool Enqueue(PlayerEvent event);

  // Marks whether Dart is currently subscribed to the EventChannel.
  void SetListening(bool listening);

  // Atomically drains all queued events in FIFO order iff listening && !closed.
  std::vector<PlayerEvent> DrainIfListening();

  // Marks the queue closed (disposed) and clears pending events.
  void Close();

  bool is_listening() const;
  bool is_closed() const;
  size_t pending_count() const;

 private:
  const size_t max_queued_events_;
  mutable std::mutex mutex_;
  std::deque<PlayerEvent> queue_;
  bool listening_ = false;
  bool closed_ = false;
  bool initialized_enqueued_ = false;
};

}  // namespace video_player_linux

#endif  // VIDEO_PLAYER_LINUX_EVENT_QUEUE_H_
