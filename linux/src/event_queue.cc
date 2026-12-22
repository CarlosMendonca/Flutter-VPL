// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "event_queue.h"

#include <utility>

namespace video_player_linux {
namespace {

bool IsHighPriorityEvent(const PlayerEvent& event) {
  return std::holds_alternative<InitializedEventData>(event) ||
         std::holds_alternative<ErrorEventData>(event) ||
         std::holds_alternative<EndOfStreamEventData>(event);
}

}  // namespace

EventQueue::EventQueue(size_t max_queued_events)
    : max_queued_events_(max_queued_events == 0 ? 1 : max_queued_events) {}

bool EventQueue::Enqueue(PlayerEvent event) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (closed_) {
    return false;
  }

  if (std::holds_alternative<InitializedEventData>(event)) {
    if (initialized_enqueued_) {
      return false;
    }
    initialized_enqueued_ = true;
  }

  if (queue_.size() >= max_queued_events_) {
    // Prefer evicting the oldest coalescable BufferingUpdateEventData.
    bool evicted = false;
    for (auto it = queue_.begin(); it != queue_.end(); ++it) {
      if (std::holds_alternative<BufferingUpdateEventData>(*it)) {
        queue_.erase(it);
        evicted = true;
        break;
      }
    }
    // Next, evict the oldest non-critical event (preserving initialized/errors).
    if (!evicted) {
      for (auto it = queue_.begin(); it != queue_.end(); ++it) {
        if (!IsHighPriorityEvent(*it)) {
          queue_.erase(it);
          evicted = true;
          break;
        }
      }
    }
    // Last resort: if every slot holds a critical event and incoming is low
    // priority, drop incoming; otherwise drop oldest.
    if (!evicted) {
      if (!IsHighPriorityEvent(event)) {
        return listening_;
      }
      queue_.pop_front();
    }
  }

  queue_.push_back(std::move(event));
  return listening_;
}

void EventQueue::SetListening(bool listening) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (closed_) {
    listening_ = false;
    return;
  }
  listening_ = listening;
}

std::vector<PlayerEvent> EventQueue::DrainIfListening() {
  std::vector<PlayerEvent> out;
  std::lock_guard<std::mutex> lock(mutex_);
  if (!listening_ || closed_ || queue_.empty()) {
    return out;
  }
  out.reserve(queue_.size());
  while (!queue_.empty()) {
    out.push_back(std::move(queue_.front()));
    queue_.pop_front();
  }
  return out;
}

void EventQueue::Close() {
  std::lock_guard<std::mutex> lock(mutex_);
  closed_ = true;
  listening_ = false;
  queue_.clear();
}

bool EventQueue::is_listening() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return listening_;
}

bool EventQueue::is_closed() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return closed_;
}

size_t EventQueue::pending_count() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return queue_.size();
}

}  // namespace video_player_linux
