// Copyright 2026 Carlos Mendonça
// SPDX-License-Identifier: BSD-3-Clause

#include "gl_resource_tracker.h"

#include <utility>

namespace video_player_linux {

void DeferredGlTextureDeleter::Enqueue(uintptr_t display_handle,
                                       uintptr_t context_handle,
                                       uint32_t texture_id) {
  if (display_handle == 0 || context_handle == 0 || texture_id == 0) {
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  entries_.push_back(Entry{display_handle, context_handle, texture_id});
}

std::vector<uint32_t> DeferredGlTextureDeleter::DrainForContext(
    uintptr_t display_handle,
    uintptr_t context_handle) {
  std::vector<uint32_t> drained;
  if (display_handle == 0 || context_handle == 0) {
    return drained;
  }

  std::lock_guard<std::mutex> lock(mutex_);
  std::vector<Entry> remaining;
  remaining.reserve(entries_.size());
  for (const Entry& entry : entries_) {
    if (entry.display_handle == display_handle &&
        entry.context_handle == context_handle) {
      drained.push_back(entry.texture_id);
    } else {
      remaining.push_back(entry);
    }
  }
  entries_ = std::move(remaining);
  return drained;
}

size_t DeferredGlTextureDeleter::PendingCount() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return entries_.size();
}

void DeferredGlTextureDeleter::Clear() {
  std::lock_guard<std::mutex> lock(mutex_);
  entries_.clear();
}

DeferredGlTextureDeleter& GlobalDeferredGlTextureDeleter() {
  static DeferredGlTextureDeleter* instance = new DeferredGlTextureDeleter();
  return *instance;
}

GlProbeCache::State GlProbeCache::GetState() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return state_;
}

std::optional<std::string> GlProbeCache::GetUnavailableReason() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return unavailable_reason_;
}

std::optional<std::string> GlProbeCache::GetRendererName() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return renderer_name_;
}

void GlProbeCache::RecordHardwareGl(std::string renderer_name) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (state_ == State::kUnavailable) {
    return;
  }
  state_ = State::kHardwareGl;
  renderer_name_ = std::move(renderer_name);
}

void GlProbeCache::RecordUnavailable(std::string reason) {
  std::lock_guard<std::mutex> lock(mutex_);
  state_ = State::kUnavailable;
  unavailable_reason_ =
      reason.empty()
          ? "OpenGL texture sharing unavailable; using pixel buffer renderer"
          : std::move(reason);
}

void GlProbeCache::Reset() {
  std::lock_guard<std::mutex> lock(mutex_);
  state_ = State::kUnknown;
  renderer_name_.reset();
  unavailable_reason_.reset();
}

GlProbeCache& GlobalGlProbeCache() {
  static GlProbeCache* instance = new GlProbeCache();
  return *instance;
}

}  // namespace video_player_linux
