// Copyright 2026 Carlos Mendonça
// SPDX-License-Identifier: BSD-3-Clause

#ifndef VIDEO_PLAYER_LINUX_GL_RESOURCE_TRACKER_H_
#define VIDEO_PLAYER_LINUX_GL_RESOURCE_TRACKER_H_

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace video_player_linux {

// Thread-safe deferred deletion queue for OpenGL texture IDs created on
// Flutter's raster thread (inside FlTextureGL::populate) when the owning
// VplGlTexture is finalized on the GTK main thread where Flutter's EGLContext
// is not current.
//
// Textures are keyed by the opaque (EGLDisplay, EGLContext) handles that
// created them so glDeleteTextures() is only ever invoked on the exact owning
// context.
class DeferredGlTextureDeleter {
 public:
  DeferredGlTextureDeleter() = default;

  DeferredGlTextureDeleter(const DeferredGlTextureDeleter&) = delete;
  DeferredGlTextureDeleter& operator=(const DeferredGlTextureDeleter&) = delete;

  // Enqueues `texture_id` for deletion the next time `(display_handle,
  // context_handle)` is current on Flutter's raster thread. No-op if any
  // argument is zero.
  void Enqueue(uintptr_t display_handle,
               uintptr_t context_handle,
               uint32_t texture_id);

  // Extracts and removes all pending texture IDs belonging to
  // `(display_handle, context_handle)`, leaving entries for other contexts
  // untouched.
  std::vector<uint32_t> DrainForContext(uintptr_t display_handle,
                                        uintptr_t context_handle);

  // Returns total queued texture IDs across all contexts.
  size_t PendingCount() const;

  // Clears all pending entries (used in unit tests).
  void Clear();

 private:
  struct Entry {
    uintptr_t display_handle = 0;
    uintptr_t context_handle = 0;
    uint32_t texture_id = 0;
  };

  mutable std::mutex mutex_;
  std::vector<Entry> entries_;
};

// Process-wide deferred texture deletion queue shared across VplGlTexture
// instances.
DeferredGlTextureDeleter& GlobalDeferredGlTextureDeleter();

// Process-wide cache of the Flutter raster-thread EGL/OpenGL capability probe.
//
// Once software GL (e.g. llvmpipe/softpipe/swrast/lavapipe/SwiftShader) or a
// context-sharing mismatch is detected, subsequent players skip GL probing and
// immediately register Tier 2 FlPixelBufferTexture from Create().
class GlProbeCache {
 public:
  enum class State {
    kUnknown,
    kHardwareGl,
    kUnavailable,
  };

  GlProbeCache() = default;

  GlProbeCache(const GlProbeCache&) = delete;
  GlProbeCache& operator=(const GlProbeCache&) = delete;

  State GetState() const;
  std::optional<std::string> GetUnavailableReason() const;
  std::optional<std::string> GetRendererName() const;

  // Records that Flutter's raster thread exposed a hardware-accelerated EGL
  // renderer. Ignored if kUnavailable has already been recorded.
  void RecordHardwareGl(std::string renderer_name);

  // Permanently marks GL texture sharing unavailable for the process with a
  // diagnostic reason (overrides kUnknown or kHardwareGl).
  void RecordUnavailable(std::string reason);

  // Resets cached state back to kUnknown (used in unit tests).
  void Reset();

 private:
  mutable std::mutex mutex_;
  State state_ = State::kUnknown;
  std::optional<std::string> renderer_name_;
  std::optional<std::string> unavailable_reason_;
};

// Process-wide GL capability probe cache.
GlProbeCache& GlobalGlProbeCache();

}  // namespace video_player_linux

#endif  // VIDEO_PLAYER_LINUX_GL_RESOURCE_TRACKER_H_
