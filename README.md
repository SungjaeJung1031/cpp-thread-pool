# cpp-thread-pool

[![CI](https://github.com/SungjaeJung1031/cpp-thread-pool/actions/workflows/ci.yml/badge.svg)](https://github.com/SungjaeJung1031/cpp-thread-pool/actions/workflows/ci.yml)

A C++20 thread pool built step by step, from a simple mutex-based baseline to a lock-free,
work-stealing, NUMA-aware scheduler. Every step is tested under ThreadSanitizer and
AddressSanitizer and measured with Google Benchmark.

Design notes and results are written up on my blog:
[C++20 thread pool](https://sungjaejung1031.github.io/blog/cpp-topics/thread-pool/).

## Usage

```cpp
#include <tp/lock_free_thread_pool.hpp>    // or <tp/thread_pool.hpp> for the mutex baseline

tp::LockFreeThreadPool pool;               // one worker per hardware thread
auto sum = pool.submit([](int a, int b) { return a + b; }, 2, 3);
std::cout << sum.get() << '\n';            // 5; exceptions are rethrown by get()
```

Header-only. Link the `tp::tp` CMake target, or add `include/` to your include path.

## Build, test, benchmark

Requires CMake 3.20+ and a C++20 compiler (GCC 11+, Clang 14+). GoogleTest and Google Benchmark
are fetched automatically.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
./build/bench/tp_bench
./build/examples/store_buffering

# With a sanitizer (address or thread)
cmake -S . -B build-tsan -DCMAKE_BUILD_TYPE=Debug -DTP_SANITIZER=thread -DTP_BUILD_BENCHMARKS=OFF
```

CI builds with GCC and Clang in Release, ASan, and TSan configurations on every push.

## Roadmap

- [x] **v0.1 Baseline**: single shared queue, `std::mutex` + `std::condition_variable_any`,
      `std::jthread` / `std::stop_token` shutdown that drains queued work
- [x] **v0.2 Lock-free**: bounded MPMC queue (Vyukov), cache-line padded indices,
      spin-then-sleep workers with `std::atomic::wait`, wake-ups only when a worker sleeps
- [x] **Memory ordering examples** (`examples/memory_order/`): a store buffering litmus test
      (release/acquire vs `seq_cst`) and a message passing example that ThreadSanitizer flags when
      the flag is `relaxed`. Write-up: [part 3](https://sungjaejung1031.github.io/blog/cpp-topics/thread-pool/memory-ordering)
- [ ] Per-worker deques with work stealing
- [ ] NUMA-aware scheduling: thread pinning, first-touch allocation, node-local stealing
- [ ] Allocation-free task storage (replace `std::function` + `shared_ptr<packaged_task>`)

## Results

1,000 tasks per batch, each running `N` iterations of a xorshift loop. Wall-clock time per batch
(median of 3). Measured on a 4-vCPU cloud VM (GCC 13, `-O3`); numbers are only meant for comparing
designs.

| Work per task (N) | Serial | Mutex pool (v0.1) | Lock-free pool (v0.2) | `std::async` |
|---:|---:|---:|---:|---:|
| 0 | 0.2 µs | 16,165 µs | 783 µs | 42,470 µs |
| 100 | 178 µs | 14,253 µs | 802 µs | 40,507 µs |
| 10,000 | 21,233 µs | 6,627 µs | 6,422 µs | 48,464 µs |

- For small tasks the lock-free pool is about **20x faster**. With spinning disabled it is only
  about 2.4x faster (6,753 µs), so most of the gain comes from avoiding sleep/wake round trips
  through the kernel, not from removing the lock. The trade-off is CPU burned while spinning.
- For large tasks both pools are equal: the work dominates and workers never go to sleep.

Queue-only microbenchmark (each thread does push + pop on one shared queue, ns per pair):

| Threads | Mutex queue | Lock-free, padded | Lock-free, unpadded |
|---:|---:|---:|---:|
| 1 | 44 | 16 | 18 |
| 2 | 541 | 343 | 361 |
| 4 | 584 | 995 | 1,195 |
| 8 | 986 | 3,126 | 4,220 |

Lock-free is not automatically faster. Under heavy contention on 4 cores, CAS retries and cache
line ping-pong make it slower than a mutex, which parks waiting threads instead. Padding the indices
onto separate cache lines helps by 15 to 25% at 4 and 8 threads. Details:
[part 2 of the blog series](https://sungjaejung1031.github.io/blog/cpp-topics/thread-pool/lock-free-queue).

## License

MIT
