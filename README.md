# cpp-thread-pool

[![CI](https://github.com/SungjaeJung1031/cpp-thread-pool/actions/workflows/ci.yml/badge.svg)](https://github.com/SungjaeJung1031/cpp-thread-pool/actions/workflows/ci.yml)

A C++20 thread pool built step by step, from a simple mutex-based baseline to a lock-free,
work-stealing, NUMA-aware scheduler. Every step is tested under ThreadSanitizer and
AddressSanitizer and measured with Google Benchmark.

Design notes and results are written up on my blog:
[C++20 thread pool](https://sungjaejung1031.github.io/blog/cpp20-thread-pool).

## Usage

```cpp
#include <tp/thread_pool.hpp>

tp::ThreadPool pool;                       // one worker per hardware thread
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

# With a sanitizer (address or thread)
cmake -S . -B build-tsan -DCMAKE_BUILD_TYPE=Debug -DTP_SANITIZER=thread -DTP_BUILD_BENCHMARKS=OFF
```

CI builds with GCC and Clang in Release, ASan, and TSan configurations on every push.

## Roadmap

- [x] **v0.1 Baseline**: single shared queue, `std::mutex` + `std::condition_variable_any`,
      `std::jthread` / `std::stop_token` shutdown that drains queued work
- [ ] Lock-free bounded MPMC queue (cache-line padded indices)
- [ ] `std::memory_order` study: where `relaxed` is safe and what stronger orderings cost
- [ ] Per-worker deques with work stealing
- [ ] NUMA-aware scheduling: thread pinning, first-touch allocation, node-local stealing
- [ ] Allocation-free task storage (replace `std::function` + `shared_ptr<packaged_task>`)

## Baseline results

1,000 tasks per iteration, each running `N` iterations of a xorshift loop. Wall-clock time per batch.
Measured on a 4-vCPU cloud VM (GCC 13, `-O3`); numbers are only meant for comparing designs.

| Work per task (N) | Serial | `tp::ThreadPool` (baseline) | `std::async` |
|---:|---:|---:|---:|
| 0 | 0.14 µs | 14,957 µs | 35,430 µs |
| 100 | 141 µs | 13,411 µs | 30,754 µs |
| 10,000 | 15,698 µs | 5,330 µs | 35,796 µs |

The baseline already beats a thread per task (`std::async`) and gives a ~3x speedup on 4 cores
once tasks are large enough. For small tasks, the single mutex-protected queue dominates
(roughly 13–15 µs per task), which is exactly what the next steps are meant to fix.

## License

MIT
