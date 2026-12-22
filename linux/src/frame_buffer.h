// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VIDEO_PLAYER_LINUX_FRAME_BUFFER_H_
#define VIDEO_PLAYER_LINUX_FRAME_BUFFER_H_

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <vector>

namespace video_player_linux {

// Snapshot returned to the Flutter render thread by AcquireReadBuffer().
// The `data` pointer remains valid and unmodified until the next call to
// AcquireReadBuffer() or destruction of FrameBuffer.
struct FrameView {
  const uint8_t* data = nullptr;
  uint32_t width = 0;
  uint32_t height = 0;
};

// Thread-safe triple-buffered RGBA8888 pixel store for FlPixelBufferTexture.
// Triple buffering guarantees that the writer (GStreamer streaming thread)
// never overwrites the buffer currently held by the Flutter render thread
// between copy_pixels() calls.
class FrameBuffer {
 public:
  static constexpr size_t kBytesPerPixel = 4;
  static constexpr uint32_t kMaxDimension = 16384;
  // 256 MiB hard cap comfortably fits 8K RGBA (~132 MiB) while blocking OOM
  // allocations from malformed streams.
  static constexpr size_t kDefaultMaxBufferBytes = 256u * 1024u * 1024u;

  explicit FrameBuffer(size_t max_buffer_bytes = kDefaultMaxBufferBytes);

  FrameBuffer(const FrameBuffer&) = delete;
  FrameBuffer& operator=(const FrameBuffer&) = delete;

  // Overflow-checked computation of `width * height * 4`. Returns std::nullopt
  // if dimensions are zero, exceed kMaxDimension, overflow, or exceed
  // `max_buffer_bytes`.
  static std::optional<size_t> ComputeByteSize(
      uint32_t width,
      uint32_t height,
      size_t max_buffer_bytes = kDefaultMaxBufferBytes);

  // Copies an RGBA frame from `src` (with row stride `src_stride` >= width*4)
  // into the writer slot and atomically publishes it as the latest ready frame.
  // Returns false without modifying published state if inputs are invalid or
  // exceed allocation bounds.
  bool WriteFrame(const uint8_t* src,
                  uint32_t width,
                  uint32_t height,
                  size_t src_stride);

  // Convenience overload for tightly packed RGBA buffers (`stride == width*4`).
  bool WriteFrame(const uint8_t* src, uint32_t width, uint32_t height);

  // Acquires the latest published frame for the Flutter render thread.
  // Returns std::nullopt if no frame has been written yet.
  std::optional<FrameView> AcquireReadBuffer();

  // Returns true if at least one valid frame is available to read.
  bool HasFrame() const;

  // Clears all stored frame state. Only call after the Flutter texture has
  // been unregistered so the render thread no longer holds a FrameView pointer.
  void Reset();

 private:
  struct Slot {
    std::vector<uint8_t> pixels;
    uint32_t width = 0;
    uint32_t height = 0;
  };

  const size_t max_buffer_bytes_;
  Slot slots_[3];

  // Writer-only index (accessed exclusively by WriteFrame under write_mutex_).
  mutable std::mutex write_mutex_;
  int write_index_ = 0;

  // Shared handoff state protected by swap_mutex_.
  mutable std::mutex swap_mutex_;
  int ready_index_ = 1;
  int read_index_ = 2;
  bool has_ready_frame_ = false;
  bool has_read_frame_ = false;
};

}  // namespace video_player_linux

#endif  // VIDEO_PLAYER_LINUX_FRAME_BUFFER_H_
