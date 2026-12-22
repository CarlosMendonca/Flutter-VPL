// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "frame_buffer.h"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <limits>
#include <thread>
#include <vector>

#include "test_harness.h"

namespace video_player_linux {
namespace {

TEST(FrameBufferTest, ComputeByteSizeRejectsZeroOverflowAndOversized) {
  const auto ok = FrameBuffer::ComputeByteSize(1920, 1080);
  ASSERT_TRUE(ok.has_value());
  EXPECT_EQ(*ok, size_t{1920} * 1080 * 4);

  EXPECT_FALSE(FrameBuffer::ComputeByteSize(0, 100).has_value());
  EXPECT_FALSE(FrameBuffer::ComputeByteSize(100, 0).has_value());
  EXPECT_FALSE(
      FrameBuffer::ComputeByteSize(FrameBuffer::kMaxDimension + 1, 16)
          .has_value());
  EXPECT_FALSE(
      FrameBuffer::ComputeByteSize(16, FrameBuffer::kMaxDimension + 1)
          .has_value());
  EXPECT_FALSE(FrameBuffer::ComputeByteSize(
                   std::numeric_limits<uint32_t>::max(),
                   std::numeric_limits<uint32_t>::max())
                   .has_value());
  // 16384 * 16384 * 4 = 1 GiB > 256 MiB cap.
  EXPECT_FALSE(FrameBuffer::ComputeByteSize(16384, 16384).has_value());
  // Custom cap enforcement.
  EXPECT_FALSE(FrameBuffer::ComputeByteSize(64, 64, 1024).has_value());
}

TEST(FrameBufferTest, EmptyBufferReturnsNullopt) {
  FrameBuffer fb;
  EXPECT_FALSE(fb.HasFrame());
  EXPECT_FALSE(fb.AcquireReadBuffer().has_value());
}

TEST(FrameBufferTest, WritesAndReadsTightAndStridedFrames) {
  FrameBuffer fb;

  // Tightly packed 2x2 RGBA.
  const std::vector<uint8_t> tight = {
      1, 2, 3, 255,   4, 5, 6, 255,
      7, 8, 9, 255,   10, 11, 12, 255,
  };
  ASSERT_TRUE(fb.WriteFrame(tight.data(), 2, 2));
  EXPECT_TRUE(fb.HasFrame());

  const auto view = fb.AcquireReadBuffer();
  ASSERT_TRUE(view.has_value());
  EXPECT_EQ(view->width, 2u);
  EXPECT_EQ(view->height, 2u);
  ASSERT_NE(view->data, nullptr);
  EXPECT_EQ(std::memcmp(view->data, tight.data(), tight.size()), 0);

  // Strided 2x2 RGBA (row stride = 12 bytes, 4 bytes padding per row).
  const std::vector<uint8_t> strided = {
      20, 21, 22, 255,  23, 24, 25, 255,  0xDE, 0xAD, 0xBE, 0xEF,
      30, 31, 32, 255,  33, 34, 35, 255,  0xCA, 0xFE, 0xBA, 0xBE,
  };
  ASSERT_TRUE(fb.WriteFrame(strided.data(), 2, 2, 12));
  const auto view2 = fb.AcquireReadBuffer();
  ASSERT_TRUE(view2.has_value());
  const std::vector<uint8_t> expected_packed = {
      20, 21, 22, 255,  23, 24, 25, 255,
      30, 31, 32, 255,  33, 34, 35, 255,
  };
  EXPECT_EQ(std::memcmp(view2->data, expected_packed.data(),
                        expected_packed.size()),
            0);
}

TEST(FrameBufferTest, RejectsInvalidWriteArguments) {
  FrameBuffer fb(64);
  const std::vector<uint8_t> buf(32, 0xAA);
  EXPECT_FALSE(fb.WriteFrame(nullptr, 2, 2, 8));
  EXPECT_FALSE(fb.WriteFrame(buf.data(), 0, 2, 8));
  // Stride smaller than width * 4.
  EXPECT_FALSE(fb.WriteFrame(buf.data(), 2, 2, 4));
  // Exceeds 64-byte cap (8 * 8 * 4 = 256 bytes).
  EXPECT_FALSE(fb.WriteFrame(buf.data(), 8, 8, 32));
  EXPECT_FALSE(fb.HasFrame());
}

TEST(FrameBufferTest, TripleBufferProtectsAcquiredReadSlotDuringWrites) {
  FrameBuffer fb;
  const std::vector<uint8_t> frame1(16, 0x11);
  const std::vector<uint8_t> frame2(16, 0x22);
  const std::vector<uint8_t> frame3(16, 0x33);

  ASSERT_TRUE(fb.WriteFrame(frame1.data(), 2, 2));
  const auto read1 = fb.AcquireReadBuffer();
  ASSERT_TRUE(read1.has_value());

  // Overwrite multiple newer frames while render thread holds `read1`.
  ASSERT_TRUE(fb.WriteFrame(frame2.data(), 2, 2));
  ASSERT_TRUE(fb.WriteFrame(frame3.data(), 2, 2));

  // `read1->data` must remain intact (0x11) until the next AcquireReadBuffer!
  EXPECT_EQ(std::memcmp(read1->data, frame1.data(), frame1.size()), 0);

  // Next acquire receives latest frame (frame3).
  const auto read2 = fb.AcquireReadBuffer();
  ASSERT_TRUE(read2.has_value());
  EXPECT_EQ(std::memcmp(read2->data, frame3.data(), frame3.size()), 0);
}

TEST(FrameBufferTest, ConcurrentWriterAndReaderSafety) {
  FrameBuffer fb;
  std::atomic<bool> done{false};

  std::thread writer([&]() {
    for (uint32_t i = 1; i <= 500; ++i) {
      const uint32_t dim = (i % 2 == 0) ? 16 : 8;
      std::vector<uint8_t> pixels(dim * dim * 4,
                                  static_cast<uint8_t>(i & 0xFF));
      EXPECT_TRUE(fb.WriteFrame(pixels.data(), dim, dim));
    }
    done.store(true, std::memory_order_release);
  });

  size_t reads = 0;
  while (!done.load(std::memory_order_acquire) || reads == 0) {
    const auto view = fb.AcquireReadBuffer();
    if (view.has_value()) {
      const uint8_t first = view->data[0];
      const size_t total =
          static_cast<size_t>(view->width) * view->height * 4;
      // Every byte in the acquired frame must be consistent (no tearing).
      EXPECT_EQ(view->data[total - 1], first);
      ++reads;
    }
  }

  writer.join();
  EXPECT_GT(reads, 0u);
}

}  // namespace
}  // namespace video_player_linux
