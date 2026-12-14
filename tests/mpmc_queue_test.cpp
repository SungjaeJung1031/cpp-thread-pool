#include <tp/mpmc_queue.hpp>

#include <gtest/gtest.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>

namespace {

TEST(MpmcQueue, CapacityRoundsUpToPowerOfTwo) {
  EXPECT_EQ(tp::MpmcQueue<int>(5).capacity(), 8u);
  EXPECT_EQ(tp::MpmcQueue<int>(8).capacity(), 8u);
  EXPECT_EQ(tp::MpmcQueue<int>(0).capacity(), 2u);
}

TEST(MpmcQueue, FifoOrderSingleThread) {
  tp::MpmcQueue<int> q(8);
  for (int i = 0; i < 5; ++i) ASSERT_TRUE(q.try_push(i));
  for (int i = 0; i < 5; ++i) {
    int v = -1;
    ASSERT_TRUE(q.try_pop(v));
    EXPECT_EQ(v, i);
  }
}

TEST(MpmcQueue, ReportsFullAndEmpty) {
  tp::MpmcQueue<int> q(4);
  int v = 0;
  EXPECT_FALSE(q.try_pop(v));
  for (int i = 0; i < 4; ++i) EXPECT_TRUE(q.try_push(i));
  EXPECT_FALSE(q.try_push(99));
  EXPECT_TRUE(q.try_pop(v));
  EXPECT_TRUE(q.try_push(4));  // a freed slot is reusable on the next lap
}

TEST(MpmcQueue, WrapsAroundManyLaps) {
  tp::MpmcQueue<int> q(4);
  for (int i = 0; i < 1000; ++i) {
    ASSERT_TRUE(q.try_push(i));
    int v = -1;
    ASSERT_TRUE(q.try_pop(v));
    ASSERT_EQ(v, i);
  }
}

TEST(MpmcQueue, MoveOnlyAndDestroysLeftovers) {
  auto tracker = std::make_shared<int>(0);
  {
    tp::MpmcQueue<std::shared_ptr<int>> q(4);
    ASSERT_TRUE(q.try_push(tracker));
    ASSERT_TRUE(q.try_push(tracker));
    EXPECT_EQ(tracker.use_count(), 3);
  }  // the queue's destructor must destroy the two copies still inside
  EXPECT_EQ(tracker.use_count(), 1);

  tp::MpmcQueue<std::unique_ptr<int>> q(2);
  ASSERT_TRUE(q.try_push(std::make_unique<int>(7)));
  std::unique_ptr<int> out;
  ASSERT_TRUE(q.try_pop(out));
  EXPECT_EQ(*out, 7);
}

// Every value pushed by any producer is popped exactly once by some consumer.
TEST(MpmcQueue, StressManyProducersManyConsumers) {
  constexpr int kProducers = 4;
  constexpr int kConsumers = 4;
  constexpr int kPerProducer = 50'000;
  constexpr int kTotal = kProducers * kPerProducer;

  tp::MpmcQueue<int> q(64);  // small, so the full and empty paths are exercised a lot
  std::vector<std::atomic<int>> seen(kTotal);
  std::atomic<int> popped{0};

  {
    std::vector<std::jthread> threads;
    for (int p = 0; p < kProducers; ++p) {
      threads.emplace_back([&, p] {
        for (int i = 0; i < kPerProducer; ++i) {
          const int value = p * kPerProducer + i;
          while (!q.try_push(value)) std::this_thread::yield();
        }
      });
    }
    for (int c = 0; c < kConsumers; ++c) {
      threads.emplace_back([&] {
        int v = 0;
        while (popped.load(std::memory_order_relaxed) < kTotal) {
          if (q.try_pop(v)) {
            seen[static_cast<std::size_t>(v)].fetch_add(1, std::memory_order_relaxed);
            popped.fetch_add(1, std::memory_order_relaxed);
          } else {
            std::this_thread::yield();
          }
        }
      });
    }
  }

  for (int i = 0; i < kTotal; ++i) {
    ASSERT_EQ(seen[static_cast<std::size_t>(i)].load(), 1) << "value " << i;
  }
}

}  // namespace
