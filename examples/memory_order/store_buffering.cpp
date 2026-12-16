// Store buffering litmus test.
//
// Thread A: x = 1; r1 = y;      Thread B: y = 1; r2 = x;
//
// Can both threads read 0? With release stores and acquire loads, yes: each
// store can still be sitting in its core's store buffer when the other core's
// load runs. With seq_cst there is one global order of all four operations, so
// at least one load must see the other thread's store.
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <thread>

namespace {

template <std::memory_order Store, std::memory_order Load>
long count_both_zero(long rounds) {
  std::atomic<int> x{0};
  std::atomic<int> y{0};
  std::atomic<long> round{0};
  std::atomic<int> done{0};
  int r1 = 0;
  int r2 = 0;

  auto side = [&](std::atomic<int>& mine, std::atomic<int>& theirs, int& out) {
    for (long i = 1; i <= rounds; ++i) {
      while (round.load(std::memory_order_acquire) != i) {
      }
      mine.store(1, Store);
      out = theirs.load(Load);
      done.fetch_add(1, std::memory_order_acq_rel);
    }
  };
  std::thread a(side, std::ref(x), std::ref(y), std::ref(r1));
  std::thread b(side, std::ref(y), std::ref(x), std::ref(r2));

  long both_zero = 0;
  for (long i = 1; i <= rounds; ++i) {
    x.store(0, std::memory_order_relaxed);
    y.store(0, std::memory_order_relaxed);
    done.store(0, std::memory_order_relaxed);
    round.store(i, std::memory_order_release);  // start round i
    while (done.load(std::memory_order_acquire) != 2) {
    }
    if (r1 == 0 && r2 == 0) ++both_zero;
  }
  a.join();
  b.join();
  return both_zero;
}

}  // namespace

int main(int argc, char** argv) {
  const long rounds = argc > 1 ? std::atol(argv[1]) : 1'000'000;
  const long ra = count_both_zero<std::memory_order_release, std::memory_order_acquire>(rounds);
  const long sc = count_both_zero<std::memory_order_seq_cst, std::memory_order_seq_cst>(rounds);
  std::printf("rounds:          %ld\n", rounds);
  std::printf("release/acquire: both read 0 in %ld rounds\n", ra);
  std::printf("seq_cst:         both read 0 in %ld rounds\n", sc);
  return sc == 0 ? 0 : 1;  // seq_cst must never allow it
}
