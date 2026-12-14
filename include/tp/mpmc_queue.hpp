#pragma once

#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <type_traits>
#include <utility>

namespace tp {

inline constexpr std::size_t kCacheLine = 64;

/// Bounded multi-producer multi-consumer lock-free queue.
///
/// The algorithm is Dmitry Vyukov's bounded MPMC queue: a ring buffer where every
/// cell carries a sequence number. The sequence number tells a thread whether the
/// cell is ready to be written (seq == pos) or read (seq == pos + 1) for the lap it
/// is on, so producers and consumers only contend on a single atomic index each and
/// never block each other with a lock.
///
/// PadIndices puts the producer and consumer indices on separate cache lines. It
/// exists as a template parameter only so the benchmark can measure false sharing.
template <class T, bool PadIndices = true>
class MpmcQueue {
  static_assert(std::is_nothrow_move_constructible_v<T>,
                "T must be nothrow move constructible");

public:
  /// capacity is rounded up to a power of two (minimum 2).
  explicit MpmcQueue(std::size_t capacity)
      : mask_(std::bit_ceil(capacity < 2 ? std::size_t{2} : capacity) - 1),
        cells_(std::make_unique<Cell[]>(mask_ + 1)) {
    for (std::size_t i = 0; i <= mask_; ++i) {
      cells_[i].seq.store(i, std::memory_order_relaxed);
    }
  }

  MpmcQueue(const MpmcQueue&) = delete;
  MpmcQueue& operator=(const MpmcQueue&) = delete;

  ~MpmcQueue() {
    // Destroy anything still in the queue. No other thread may use it now.
    while (pop_with([](T&) {})) {
    }
  }

  /// Returns false if the queue is full. On failure, value is not moved from.
  template <class U>
  bool try_push(U&& value) {
    Cell* cell = nullptr;
    std::size_t pos = enqueue_pos_.value.load(std::memory_order_relaxed);
    while (true) {
      cell = &cells_[pos & mask_];
      // acquire: pairs with the consumer's release store that freed this cell
      const std::size_t seq = cell->seq.load(std::memory_order_acquire);
      const auto diff = static_cast<std::intptr_t>(seq) - static_cast<std::intptr_t>(pos);
      if (diff == 0) {
        // The cell is free for this lap. Claim position pos.
        if (enqueue_pos_.value.compare_exchange_weak(pos, pos + 1,
                                                     std::memory_order_relaxed)) {
          break;
        }
        // CAS failure reloaded pos; retry.
      } else if (diff < 0) {
        return false;  // the cell still holds an item from the previous lap: full
      } else {
        pos = enqueue_pos_.value.load(std::memory_order_relaxed);  // another producer won
      }
    }
    std::construct_at(cell->ptr(), std::forward<U>(value));
    // release: publishes the element to the consumer that will see seq == pos + 1
    cell->seq.store(pos + 1, std::memory_order_release);
    return true;
  }

  /// Returns false if the queue is empty.
  bool try_pop(T& out) {
    return pop_with([&out](T& value) { out = std::move(value); });
  }

  [[nodiscard]] std::size_t capacity() const noexcept { return mask_ + 1; }

private:
  struct Cell {
    std::atomic<std::size_t> seq;
    alignas(T) std::byte storage[sizeof(T)];
    T* ptr() noexcept { return std::launder(reinterpret_cast<T*>(storage)); }
  };

  struct alignas(PadIndices ? kCacheLine : alignof(std::atomic<std::size_t>)) Index {
    std::atomic<std::size_t> value{0};
  };

  // Claims the oldest element, hands it to consume, then frees the cell.
  template <class Consume>
  bool pop_with(Consume&& consume) {
    Cell* cell = nullptr;
    std::size_t pos = dequeue_pos_.value.load(std::memory_order_relaxed);
    while (true) {
      cell = &cells_[pos & mask_];
      // acquire: pairs with the producer's release store, so the element is visible
      const std::size_t seq = cell->seq.load(std::memory_order_acquire);
      const auto diff =
          static_cast<std::intptr_t>(seq) - static_cast<std::intptr_t>(pos + 1);
      if (diff == 0) {
        if (dequeue_pos_.value.compare_exchange_weak(pos, pos + 1,
                                                     std::memory_order_relaxed)) {
          break;
        }
      } else if (diff < 0) {
        return false;  // nothing published at this position yet: empty
      } else {
        pos = dequeue_pos_.value.load(std::memory_order_relaxed);
      }
    }
    consume(*cell->ptr());
    std::destroy_at(cell->ptr());
    // release: marks the cell free for the producer one lap ahead
    cell->seq.store(pos + mask_ + 1, std::memory_order_release);
    return true;
  }

  const std::size_t mask_;
  std::unique_ptr<Cell[]> cells_;
  Index enqueue_pos_;
  Index dequeue_pos_;
};

}  // namespace tp
