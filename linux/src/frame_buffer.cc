// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "frame_buffer.h"

#include <cstring>
#include <utility>

namespace video_player_linux {

FrameBuffer::FrameBuffer(size_t max_buffer_bytes)
    : max_buffer_bytes_(max_buffer_bytes) {}

std::optional<size_t> FrameBuffer::ComputeByteSize(uint32_t width,
                                                   uint32_t height,
                                                   size_t max_buffer_bytes) {
  if (width == 0 || height == 0) {
    return std::nullopt;
  }
  if (width > kMaxDimension || height > kMaxDimension) {
    return std::nullopt;
  }
  const uint64_t pixel_count =
      static_cast<uint64_t>(width) * static_cast<uint64_t>(height);
  const uint64_t total_bytes = pixel_count * kBytesPerPixel;
  if (total_bytes == 0 || total_bytes > max_buffer_bytes) {
    return std::nullopt;
  }
  return static_cast<size_t>(total_bytes);
}

bool FrameBuffer::WriteFrame(const uint8_t* src,
                             uint32_t width,
                             uint32_t height,
                             size_t src_stride) {
  if (src == nullptr) {
    return false;
  }
  const auto byte_size = ComputeByteSize(width, height, max_buffer_bytes_);
  if (!byte_size.has_value()) {
    return false;
  }
  const size_t dst_row_bytes = static_cast<size_t>(width) * kBytesPerPixel;
  if (src_stride < dst_row_bytes) {
    return false;
  }

  std::lock_guard<std::mutex> write_lock(write_mutex_);
  Slot& slot = slots_[write_index_];
  slot.pixels.resize(*byte_size);
  slot.width = width;
  slot.height = height;

  if (src_stride == dst_row_bytes) {
    std::memcpy(slot.pixels.data(), src, *byte_size);
  } else {
    for (uint32_t row = 0; row < height; ++row) {
      std::memcpy(slot.pixels.data() + static_cast<size_t>(row) * dst_row_bytes,
                  src + static_cast<size_t>(row) * src_stride, dst_row_bytes);
    }
  }

  {
    std::lock_guard<std::mutex> swap_lock(swap_mutex_);
    std::swap(write_index_, ready_index_);
    has_ready_frame_ = true;
  }
  return true;
}

bool FrameBuffer::WriteFrame(const uint8_t* src,
                             uint32_t width,
                             uint32_t height) {
  const auto byte_size = ComputeByteSize(width, height, max_buffer_bytes_);
  if (!byte_size.has_value()) {
    return false;
  }
  return WriteFrame(src, width, height,
                    static_cast<size_t>(width) * kBytesPerPixel);
}

std::optional<FrameView> FrameBuffer::AcquireReadBuffer() {
  std::lock_guard<std::mutex> swap_lock(swap_mutex_);
  if (has_ready_frame_) {
    std::swap(read_index_, ready_index_);
    has_ready_frame_ = false;
    has_read_frame_ = true;
  }
  if (!has_read_frame_) {
    return std::nullopt;
  }
  const Slot& slot = slots_[read_index_];
  if (slot.pixels.empty() || slot.width == 0 || slot.height == 0) {
    return std::nullopt;
  }
  return FrameView{slot.pixels.data(), slot.width, slot.height};
}

bool FrameBuffer::HasFrame() const {
  std::lock_guard<std::mutex> swap_lock(swap_mutex_);
  return has_ready_frame_ || has_read_frame_;
}

void FrameBuffer::Reset() {
  std::lock_guard<std::mutex> write_lock(write_mutex_);
  std::lock_guard<std::mutex> swap_lock(swap_mutex_);
  for (auto& slot : slots_) {
    slot.pixels.clear();
    slot.width = 0;
    slot.height = 0;
  }
  has_ready_frame_ = false;
  has_read_frame_ = false;
}

}  // namespace video_player_linux
