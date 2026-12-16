// Message passing: a producer fills plain data, then raises an atomic flag.
//
// Built twice: message_passing (release/acquire, correct) and
// message_passing_relaxed (relaxed, a data race). Run both under
// ThreadSanitizer (-DTP_SANITIZER=thread) to see the difference.
#include <atomic>
#include <cstdio>
#include <thread>

#ifdef TP_RELAXED_FLAG
constexpr auto kPublish = std::memory_order_relaxed;
constexpr auto kObserve = std::memory_order_relaxed;
#else
constexpr auto kPublish = std::memory_order_release;
constexpr auto kObserve = std::memory_order_acquire;
#endif

namespace {
int payload = 0;  // plain, non-atomic data
std::atomic<bool> ready{false};
}  // namespace

int main() {
  std::thread producer([] {
    payload = 42;                    // (1) write the data
    ready.store(true, kPublish);     // (2) publish it
  });
  std::thread consumer([] {
    while (!ready.load(kObserve)) {  // (3) wait for the flag
    }
    std::printf("payload = %d\n", payload);  // (4) read the data
  });
  producer.join();
  consumer.join();
}
