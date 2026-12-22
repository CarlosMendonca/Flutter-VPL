// Copyright 2026 Carlos Mendonça
// SPDX-License-Identifier: BSD-3-Clause

#include "gl_resource_tracker.h"

#include <cstdint>
#include <thread>
#include <vector>

#include "test_harness.h"

namespace video_player_linux {
namespace {

TEST(DeferredGlTextureDeleterTest, DrainsOnlyMatchingContextTextures) {
  DeferredGlTextureDeleter deleter;
  constexpr uintptr_t kDisplayA = 0x1000;
  constexpr uintptr_t kDisplayB = 0x2000;
  constexpr uintptr_t kContext1 = 0xAAA1;
  constexpr uintptr_t kContext2 = 0xBBB2;

  // Zero handles or zero texture IDs must be safely ignored.
  deleter.Enqueue(0, kContext1, 10);
  deleter.Enqueue(kDisplayA, 0, 11);
  deleter.Enqueue(kDisplayA, kContext1, 0);
  EXPECT_EQ(deleter.PendingCount(), 0u);

  deleter.Enqueue(kDisplayA, kContext1, 101);
  deleter.Enqueue(kDisplayA, kContext2, 202);
  deleter.Enqueue(kDisplayB, kContext1, 303);
  deleter.Enqueue(kDisplayA, kContext1, 104);
  EXPECT_EQ(deleter.PendingCount(), 4u);

  const auto drained_a1 = deleter.DrainForContext(kDisplayA, kContext1);
  ASSERT_EQ(drained_a1.size(), 2u);
  EXPECT_EQ(drained_a1[0], 101u);
  EXPECT_EQ(drained_a1[1], 104u);
  EXPECT_EQ(deleter.PendingCount(), 2u);

  // Second drain on same context is empty.
  EXPECT_TRUE(deleter.DrainForContext(kDisplayA, kContext1).empty());

  // Other contexts' textures remain intact until their owning context drains.
  const auto drained_a2 = deleter.DrainForContext(kDisplayA, kContext2);
  ASSERT_EQ(drained_a2.size(), 1u);
  EXPECT_EQ(drained_a2[0], 202u);

  const auto drained_b1 = deleter.DrainForContext(kDisplayB, kContext1);
  ASSERT_EQ(drained_b1.size(), 1u);
  EXPECT_EQ(drained_b1[0], 303u);
  EXPECT_EQ(deleter.PendingCount(), 0u);
}

TEST(DeferredGlTextureDeleterTest, HandlesConcurrentEnqueueAndDrain) {
  DeferredGlTextureDeleter deleter;
  constexpr uintptr_t kDisplay = 0x4200;
  constexpr uintptr_t kContext = 0x9900;
  constexpr uint32_t kTotalTextures = 200;

  std::thread producer([&]() {
    for (uint32_t i = 1; i <= kTotalTextures; ++i) {
      deleter.Enqueue(kDisplay, kContext, i);
    }
  });

  size_t drained_total = 0;
  while (drained_total < kTotalTextures) {
    const auto batch = deleter.DrainForContext(kDisplay, kContext);
    drained_total += batch.size();
  }
  producer.join();

  EXPECT_EQ(drained_total, kTotalTextures);
  EXPECT_EQ(deleter.PendingCount(), 0u);
}

TEST(GlProbeCacheTest, TransitionsAndKeepsUnavailableSticky) {
  GlProbeCache cache;
  EXPECT_EQ(cache.GetState(), GlProbeCache::State::kUnknown);
  EXPECT_FALSE(cache.GetUnavailableReason().has_value());
  EXPECT_FALSE(cache.GetRendererName().has_value());

  cache.RecordHardwareGl("Mesa Intel(R) Xe Graphics");
  EXPECT_EQ(cache.GetState(), GlProbeCache::State::kHardwareGl);
  ASSERT_TRUE(cache.GetRendererName().has_value());
  EXPECT_EQ(*cache.GetRendererName(), "Mesa Intel(R) Xe Graphics");
  EXPECT_FALSE(cache.GetUnavailableReason().has_value());

  // Runtime rejection (e.g. unshared texture) overrides kHardwareGl.
  cache.RecordUnavailable(
      "Unshared OpenGL texture ID rejected in Flutter context");
  EXPECT_EQ(cache.GetState(), GlProbeCache::State::kUnavailable);
  ASSERT_TRUE(cache.GetUnavailableReason().has_value());
  EXPECT_EQ(*cache.GetUnavailableReason(),
            "Unshared OpenGL texture ID rejected in Flutter context");

  // Once unavailable, hardware recording does not clear the failure.
  cache.RecordHardwareGl("NVIDIA GeForce RTX 4090");
  EXPECT_EQ(cache.GetState(), GlProbeCache::State::kUnavailable);

  cache.Reset();
  EXPECT_EQ(cache.GetState(), GlProbeCache::State::kUnknown);
  EXPECT_FALSE(cache.GetUnavailableReason().has_value());
  EXPECT_FALSE(cache.GetRendererName().has_value());
}

}  // namespace
}  // namespace video_player_linux
