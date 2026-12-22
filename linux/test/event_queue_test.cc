// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "event_queue.h"

#include <string>
#include <thread>
#include <variant>
#include <vector>

#include "test_harness.h"

namespace video_player_linux {
namespace {

TEST(EventQueueTest, BuffersPreSubscriptionEventsAndFlushesFifo) {
  EventQueue queue;
  EXPECT_FALSE(queue.is_listening());

  InitializedEventData init;
  init.duration_ms = 5000;
  init.width = 1280;
  init.height = 720;
  init.renderer_type = "gl_texture";

  EXPECT_FALSE(queue.Enqueue(init));
  EXPECT_FALSE(queue.Enqueue(BufferingStartEventData{}));
  EXPECT_FALSE(queue.Enqueue(IsPlayingStateUpdateEventData{true}));
  EXPECT_FALSE(queue.Enqueue(ErrorEventData{"decode_error", "bad frame", {}}));
  EXPECT_EQ(queue.pending_count(), 4u);

  // Not listening yet -> DrainIfListening returns empty.
  EXPECT_TRUE(queue.DrainIfListening().empty());
  EXPECT_EQ(queue.pending_count(), 4u);

  // Dart subscribes -> drains in exact FIFO order.
  queue.SetListening(true);
  const auto drained = queue.DrainIfListening();
  ASSERT_EQ(drained.size(), 4u);
  EXPECT_TRUE(std::holds_alternative<InitializedEventData>(drained[0]));
  EXPECT_EQ(std::get<InitializedEventData>(drained[0]).duration_ms, 5000);
  EXPECT_TRUE(std::holds_alternative<BufferingStartEventData>(drained[1]));
  EXPECT_TRUE(
      std::holds_alternative<IsPlayingStateUpdateEventData>(drained[2]));
  EXPECT_TRUE(std::get<IsPlayingStateUpdateEventData>(drained[2]).is_playing);
  EXPECT_TRUE(std::holds_alternative<ErrorEventData>(drained[3]));
  EXPECT_EQ(std::get<ErrorEventData>(drained[3]).code, "decode_error");
  EXPECT_EQ(queue.pending_count(), 0u);
}

TEST(EventQueueTest, EnforcesAtMostOnceInitializedEvent) {
  EventQueue queue;
  InitializedEventData init1;
  init1.duration_ms = 1000;
  InitializedEventData init2;
  init2.duration_ms = 2000;

  queue.Enqueue(init1);
  queue.Enqueue(init2);
  queue.SetListening(true);
  const auto first_batch = queue.DrainIfListening();
  ASSERT_EQ(first_batch.size(), 1u);
  EXPECT_EQ(std::get<InitializedEventData>(first_batch[0]).duration_ms, 1000);

  // Even after draining, a subsequent initialized event is suppressed.
  queue.Enqueue(init2);
  EXPECT_TRUE(queue.DrainIfListening().empty());
}

TEST(EventQueueTest, CancelRebuffersAndCloseDropsEverything) {
  EventQueue queue;
  queue.SetListening(true);
  EXPECT_TRUE(queue.Enqueue(CompletedEventData{}));
  EXPECT_EQ(queue.DrainIfListening().size(), 1u);

  // Cancel subscription -> subsequent events buffer until re-listen.
  queue.SetListening(false);
  EXPECT_FALSE(queue.Enqueue(BufferingEndEventData{}));
  EXPECT_TRUE(queue.DrainIfListening().empty());
  EXPECT_EQ(queue.pending_count(), 1u);

  // Close clears pending events and ignores future enqueues.
  queue.Close();
  EXPECT_TRUE(queue.is_closed());
  EXPECT_EQ(queue.pending_count(), 0u);
  queue.SetListening(true);
  EXPECT_FALSE(queue.Enqueue(CompletedEventData{}));
  EXPECT_TRUE(queue.DrainIfListening().empty());
}

TEST(EventQueueTest, BoundedCapacityPreservesInitializedAndErrors) {
  EventQueue queue(/*max_queued_events=*/3);

  InitializedEventData init;
  init.duration_ms = 4200;
  queue.Enqueue(init);
  queue.Enqueue(BufferingUpdateEventData{{{0, 100}}});
  queue.Enqueue(BufferingUpdateEventData{{{0, 200}}});
  // Capacity reached (3). Enqueueing an error should drop an older buffering
  // update, NOT the InitializedEventData.
  queue.Enqueue(ErrorEventData{"network_error", "timeout", {}});

  queue.SetListening(true);
  const auto drained = queue.DrainIfListening();
  ASSERT_EQ(drained.size(), 3u);
  EXPECT_TRUE(std::holds_alternative<InitializedEventData>(drained[0]));
  EXPECT_TRUE(std::holds_alternative<BufferingUpdateEventData>(drained[1]));
  EXPECT_EQ(std::get<BufferingUpdateEventData>(drained[1]).ranges_ms[0].second,
            200);
  EXPECT_TRUE(std::holds_alternative<ErrorEventData>(drained[2]));
}

TEST(EventQueueTest, MultiThreadedEnqueueAndDrainOrderPreserved) {
  EventQueue queue(1024);
  std::thread producer([&]() {
    for (int i = 0; i < 200; ++i) {
      queue.Enqueue(BufferingUpdateEventData{{{0, i}}});
    }
  });

  producer.join();
  queue.SetListening(true);
  const auto drained = queue.DrainIfListening();
  ASSERT_EQ(drained.size(), 200u);
  for (int i = 0; i < 200; ++i) {
    EXPECT_EQ(std::get<BufferingUpdateEventData>(drained[i]).ranges_ms[0].second,
              i);
  }
}

}  // namespace
}  // namespace video_player_linux
