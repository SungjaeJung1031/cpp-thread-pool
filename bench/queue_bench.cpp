// Queue-only microbenchmark: every thread does push + pop pairs on one shared queue.
// Isolates the cost of the queue itself from thread wake-ups and task allocation.
#include <tp/mpmc_queue.hpp>

#include <benchmark/benchmark.h>

#include <memory>
#include <mutex>
#include <queue>

namespace {

class MutexQueue {
 public:
  explicit MutexQueue(std::size_t) {}
  bool try_push(int v) {
    std::lock_guard lock(m_);
    q_.push(v);
    return true;
  }
  bool try_pop(int& v) {
    std::lock_guard lock(m_);
    if (q_.empty()) return false;
    v = q_.front();
    q_.pop();
    return true;
  }

 private:
  std::mutex m_;
  std::queue<int> q_;
};

template <class Q>
void BM_PushPop(benchmark::State& state) {
  static std::unique_ptr<Q> queue;
  if (state.thread_index() == 0) queue = std::make_unique<Q>(1024);
  // Google Benchmark starts all threads' timed loops together after setup.
  int v = 0;
  for (auto _ : state) {
    while (!queue->try_push(1)) {
    }
    while (!queue->try_pop(v)) {
    }
    benchmark::DoNotOptimize(v);
  }
  state.SetItemsProcessed(state.iterations());
  if (state.thread_index() == 0) {
    // other threads may still be finishing; leaking a queue in a benchmark is fine
    (void)queue.release();
  }
}

#define TP_THREADS ->ThreadRange(1, 8)->UseRealTime()
BENCHMARK(BM_PushPop<MutexQueue>)->Name("Queue/Mutex") TP_THREADS;
BENCHMARK(BM_PushPop<tp::MpmcQueue<int, true>>)->Name("Queue/LockFree_Padded") TP_THREADS;
BENCHMARK(BM_PushPop<tp::MpmcQueue<int, false>>)->Name("Queue/LockFree_Unpadded") TP_THREADS;

}  // namespace
