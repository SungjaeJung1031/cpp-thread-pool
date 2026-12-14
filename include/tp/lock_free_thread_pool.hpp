#pragma once

#include <atomic>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#include "mpmc_queue.hpp"

namespace tp {

/// Thread pool backed by the lock-free MpmcQueue.
///
/// Compared with ThreadPool (one mutex-protected queue), producers and consumers
/// never take a lock. Idle workers spin briefly, then sleep with C++20
/// std::atomic::wait, and producers only issue a wake-up when someone is asleep.
///
/// The queue is bounded: if it is full, submit() yields until a slot frees up
/// (backpressure) instead of allocating.
class LockFreeThreadPool {
public:
  explicit LockFreeThreadPool(std::size_t thread_count = default_thread_count(),
                              std::size_t queue_capacity = 4096)
      : queue_(queue_capacity) {
    if (thread_count == 0) thread_count = 1;
    workers_.reserve(thread_count);
    for (std::size_t i = 0; i < thread_count; ++i) {
      workers_.emplace_back([this](std::stop_token st) { worker_loop(st); });
    }
  }

  LockFreeThreadPool(const LockFreeThreadPool&) = delete;
  LockFreeThreadPool& operator=(const LockFreeThreadPool&) = delete;

  ~LockFreeThreadPool() {
    for (auto& w : workers_) w.request_stop();
    wake_all();
    workers_.clear();  // join before the queue is destroyed
  }

  template <class F, class... Args>
    requires std::invocable<F, Args...>
  [[nodiscard]] auto submit(F&& f, Args&&... args)
      -> std::future<std::invoke_result_t<F, Args...>> {
    using R = std::invoke_result_t<F, Args...>;
    auto task = std::make_shared<std::packaged_task<R()>>(
        [fn = std::forward<F>(f), ... a = std::forward<Args>(args)]() mutable -> R {
          return std::invoke(std::move(fn), std::move(a)...);
        });
    std::future<R> result = task->get_future();
    Task wrapped = [task = std::move(task)] { (*task)(); };
    while (!queue_.try_push(std::move(wrapped))) {
      std::this_thread::yield();  // full: wait for a consumer
    }
    // Dekker-style handshake with worker_loop (see the comment there): bump the
    // epoch, then check for sleepers. Both sides use seq_cst on purpose.
    epoch_.fetch_add(1, std::memory_order_seq_cst);
    if (sleepers_.load(std::memory_order_seq_cst) > 0) {
      epoch_.notify_one();
    }
    return result;
  }

  [[nodiscard]] std::size_t size() const noexcept { return workers_.size(); }

  [[nodiscard]] static std::size_t default_thread_count() noexcept {
    const unsigned n = std::thread::hardware_concurrency();
    return n == 0 ? 1 : n;
  }

private:
  using Task = std::function<void()>;
  static constexpr int kSpinTries = 64;

  void wake_all() {
    epoch_.fetch_add(1, std::memory_order_seq_cst);
    epoch_.notify_all();
  }

  void worker_loop(std::stop_token st) {
    Task task;
    while (true) {
      // Fast path: grab work without touching any shared counter.
      if (queue_.try_pop(task)) {
        task();
        continue;
      }
      // Spin briefly: if a task arrives within a few hundred ns, we avoid a
      // sleep/wake round trip through the kernel.
      bool got = false;
      for (int i = 0; i < kSpinTries && !got; ++i) {
        std::this_thread::yield();
        got = queue_.try_pop(task);
      }
      if (got) {
        task();
        continue;
      }
      if (st.stop_requested()) {
        return;  // stop requested and the queue is empty: drained
      }
      // Slow path: announce that we are going to sleep, then re-check.
      //   worker:   sleepers++ ; e = epoch ; try_pop ; wait(e)
      //   producer: push ; epoch++ ; if (sleepers) notify
      // With seq_cst on all four operations, either the producer sees our
      // sleepers++ and notifies, or our epoch load sees its epoch++ (and
      // therefore its push), so a wake-up can't be lost.
      sleepers_.fetch_add(1, std::memory_order_seq_cst);
      const std::uint32_t e = epoch_.load(std::memory_order_seq_cst);
      if (queue_.try_pop(task)) {
        sleepers_.fetch_sub(1, std::memory_order_relaxed);
        task();
        continue;
      }
      if (!st.stop_requested()) {
        epoch_.wait(e, std::memory_order_seq_cst);
      }
      sleepers_.fetch_sub(1, std::memory_order_relaxed);
    }
  }

  MpmcQueue<Task> queue_;
  alignas(kCacheLine) std::atomic<std::uint32_t> epoch_{0};
  alignas(kCacheLine) std::atomic<int> sleepers_{0};
  std::vector<std::jthread> workers_;  // last: joined before the rest is destroyed
};

}  // namespace tp
