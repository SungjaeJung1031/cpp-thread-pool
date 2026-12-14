#include <tp/lock_free_thread_pool.hpp>
#include <tp/thread_pool.hpp>

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <latch>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

// Every pool implementation must pass the same behavioral tests.
template <class Pool>
class ThreadPoolTest : public ::testing::Test {};
using PoolTypes = ::testing::Types<tp::ThreadPool, tp::LockFreeThreadPool>;
TYPED_TEST_SUITE(ThreadPoolTest, PoolTypes);

TYPED_TEST(ThreadPoolTest, ReturnsTaskResult) {
  TypeParam pool(2);
  auto f = pool.submit([](int a, int b) { return a + b; }, 2, 3);
  EXPECT_EQ(f.get(), 5);
}

TYPED_TEST(ThreadPoolTest, ZeroThreadsMeansOne) {
  TypeParam pool(0);
  EXPECT_EQ(pool.size(), 1u);
  EXPECT_EQ(pool.submit([] { return 42; }).get(), 42);
}

TYPED_TEST(ThreadPoolTest, SupportsMoveOnlyArguments) {
  TypeParam pool(1);
  auto f = pool.submit([](std::unique_ptr<int> p) { return *p * 2; },
                       std::make_unique<int>(21));
  EXPECT_EQ(f.get(), 42);
}

TYPED_TEST(ThreadPoolTest, PropagatesExceptionsThroughFuture) {
  TypeParam pool(1);
  auto f = pool.submit([]() -> int { throw std::runtime_error("boom"); });
  EXPECT_THROW(f.get(), std::runtime_error);
}

TYPED_TEST(ThreadPoolTest, RunsManyTasks) {
  constexpr int kTasks = 10'000;
  std::atomic<int> counter{0};
  {
    TypeParam pool(4);
    std::vector<std::future<void>> futures;
    futures.reserve(kTasks);
    for (int i = 0; i < kTasks; ++i) {
      futures.push_back(pool.submit([&counter] { counter.fetch_add(1, std::memory_order_relaxed); }));
    }
    for (auto& f : futures) f.get();
  }
  EXPECT_EQ(counter.load(), kTasks);
}

TYPED_TEST(ThreadPoolTest, DestructorDrainsQueuedTasks) {
  constexpr int kTasks = 1'000;
  std::atomic<int> counter{0};
  {
    TypeParam pool(2);
    for (int i = 0; i < kTasks; ++i) {
      (void)pool.submit([&counter] { counter.fetch_add(1, std::memory_order_relaxed); });
    }
  }  // no futures waited on: destruction must still run every task
  EXPECT_EQ(counter.load(), kTasks);
}

TYPED_TEST(ThreadPoolTest, RunsTasksConcurrently) {
  // Each task blocks until all kThreads tasks have started. This only
  // completes if the pool really runs them on kThreads different threads.
  constexpr std::size_t kThreads = 4;
  TypeParam pool(kThreads);
  std::latch all_started(static_cast<std::ptrdiff_t>(kThreads));
  std::mutex m;
  std::set<std::thread::id> ids;

  std::vector<std::future<void>> futures;
  for (std::size_t i = 0; i < kThreads; ++i) {
    futures.push_back(pool.submit([&] {
      {
        std::lock_guard lock(m);
        ids.insert(std::this_thread::get_id());
      }
      all_started.arrive_and_wait();
    }));
  }
  for (auto& f : futures) {
    ASSERT_EQ(f.wait_for(std::chrono::seconds(10)), std::future_status::ready);
  }
  EXPECT_EQ(ids.size(), kThreads);
}

TYPED_TEST(ThreadPoolTest, SubmitFromManyThreads) {
  constexpr int kProducers = 8;
  constexpr int kPerProducer = 1'000;
  std::atomic<int> counter{0};
  {
    TypeParam pool(4);
    std::vector<std::jthread> producers;
    for (int p = 0; p < kProducers; ++p) {
      producers.emplace_back([&] {
        for (int i = 0; i < kPerProducer; ++i) {
          (void)pool.submit([&counter] { counter.fetch_add(1, std::memory_order_relaxed); });
        }
      });
    }
  }  // producers join first (declared later), then the pool drains
  EXPECT_EQ(counter.load(), kProducers * kPerProducer);
}

}  // namespace
