#pragma once

#include <condition_variable>
#include <cstddef>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <queue>
#include <stop_token>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace tp {

/// Baseline thread pool: a single shared FIFO queue protected by a mutex.
///
/// - Workers are std::jthread; shutdown uses std::stop_token.
/// - Tasks already queued when the pool is destroyed are still executed.
/// - Exceptions thrown by a task are delivered through its std::future.
class ThreadPool {
public:
  explicit ThreadPool(std::size_t thread_count = default_thread_count()) {
    if (thread_count == 0) {
      thread_count = 1;
    }
    workers_.reserve(thread_count);
    for (std::size_t i = 0; i < thread_count; ++i) {
      workers_.emplace_back([this](std::stop_token st) { worker_loop(st); });
    }
  }

  ThreadPool(const ThreadPool&) = delete;
  ThreadPool& operator=(const ThreadPool&) = delete;
  ThreadPool(ThreadPool&&) = delete;
  ThreadPool& operator=(ThreadPool&&) = delete;

  // std::jthread requests stop and joins in its destructor; workers_ is
  // declared last so it is destroyed before the queue and the mutex.
  ~ThreadPool() = default;

  /// Schedules f(args...) and returns a future for its result.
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
    {
      std::lock_guard lock(mutex_);
      tasks_.emplace([task = std::move(task)] { (*task)(); });
    }
    cv_.notify_one();
    return result;
  }

  [[nodiscard]] std::size_t size() const noexcept { return workers_.size(); }

  [[nodiscard]] static std::size_t default_thread_count() noexcept {
    const unsigned n = std::thread::hardware_concurrency();
    return n == 0 ? 1 : n;
  }

private:
  void worker_loop(std::stop_token st) {
    while (true) {
      std::function<void()> task;
      {
        std::unique_lock lock(mutex_);
        // Returns false only when stop was requested and the queue is empty,
        // so queued work is drained before the worker exits.
        if (!cv_.wait(lock, st, [this] { return !tasks_.empty(); })) {
          return;
        }
        task = std::move(tasks_.front());
        tasks_.pop();
      }
      task();
    }
  }

  std::mutex mutex_;
  std::condition_variable_any cv_;
  std::queue<std::function<void()>> tasks_;
  std::vector<std::jthread> workers_;  // must stay last
};

}  // namespace tp
