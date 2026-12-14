#include <tp/lock_free_thread_pool.hpp>
#include <tp/thread_pool.hpp>

#include <benchmark/benchmark.h>

#include <cstdint>
#include <future>
#include <vector>

namespace {

// Simulated work: a short dependent arithmetic loop the compiler can't remove.
std::uint64_t spin(std::int64_t iterations) {
  std::uint64_t x = 0x9E3779B97F4A7C15ull;
  for (std::int64_t i = 0; i < iterations; ++i) {
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
  }
  return x;
}

constexpr int kTasks = 1'000;

// range(0) = work per task (loop iterations), 0 = pure scheduling overhead
template <class Pool>
void BM_Pool(benchmark::State& state) {
  Pool pool;
  const auto work = state.range(0);
  std::vector<std::future<std::uint64_t>> futures;
  futures.reserve(kTasks);
  for (auto _ : state) {
    futures.clear();
    for (int i = 0; i < kTasks; ++i) {
      futures.push_back(pool.submit(spin, work));
    }
    for (auto& f : futures) benchmark::DoNotOptimize(f.get());
  }
  state.SetItemsProcessed(state.iterations() * kTasks);
}

void BM_StdAsync(benchmark::State& state) {
  const auto work = state.range(0);
  std::vector<std::future<std::uint64_t>> futures;
  futures.reserve(kTasks);
  for (auto _ : state) {
    futures.clear();
    for (int i = 0; i < kTasks; ++i) {
      futures.push_back(std::async(std::launch::async, spin, work));
    }
    for (auto& f : futures) benchmark::DoNotOptimize(f.get());
  }
  state.SetItemsProcessed(state.iterations() * kTasks);
}

void BM_Serial(benchmark::State& state) {
  const auto work = state.range(0);
  for (auto _ : state) {
    for (int i = 0; i < kTasks; ++i) benchmark::DoNotOptimize(spin(work));
  }
  state.SetItemsProcessed(state.iterations() * kTasks);
}

#define TP_WORK_SIZES ->Arg(0)->Arg(100)->Arg(10'000)->UseRealTime()->Unit(benchmark::kMicrosecond)
BENCHMARK(BM_Serial) TP_WORK_SIZES;
BENCHMARK(BM_Pool<tp::ThreadPool>)->Name("BM_MutexPool") TP_WORK_SIZES;
BENCHMARK(BM_Pool<tp::LockFreeThreadPool>)->Name("BM_LockFreePool") TP_WORK_SIZES;
BENCHMARK(BM_StdAsync) TP_WORK_SIZES;

}  // namespace
