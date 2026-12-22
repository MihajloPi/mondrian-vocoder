// Single-producer single-consumer ring of floats, lock-free. One side is an
// audio callback, the other the worker thread; neither ever waits.
#ifndef MONDRIAN_APP_SRC_RING_H_
#define MONDRIAN_APP_SRC_RING_H_
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstring>
#include <vector>

class Ring {
 public:
  explicit Ring(size_t capacity_pow2)
      : buf_(capacity_pow2), mask_(capacity_pow2 - 1) {}

  size_t Capacity() const { return buf_.size(); }
  size_t Size() const {
    return w_.load(std::memory_order_acquire) -
           r_.load(std::memory_order_acquire);
  }

  // Producer. Returns how many were stored; the rest are dropped.
  size_t Push(const float* x, size_t n) {
    size_t w = w_.load(std::memory_order_relaxed),
           r = r_.load(std::memory_order_acquire);
    n = std::min(n, buf_.size() - (w - r));
    size_t at = w & mask_, first = std::min(n, buf_.size() - at);
    std::memcpy(&buf_[at], x, first * sizeof(float));
    std::memcpy(&buf_[0], x + first, (n - first) * sizeof(float));
    w_.store(w + n, std::memory_order_release);
    return n;
  }

  // Consumer. x may be null to discard.
  size_t Pop(float* x, size_t n) {
    size_t r = r_.load(std::memory_order_relaxed),
           w = w_.load(std::memory_order_acquire);
    n = std::min(n, w - r);
    if (x) {
      size_t at = r & mask_, first = std::min(n, buf_.size() - at);
      std::memcpy(x, &buf_[at], first * sizeof(float));
      std::memcpy(x + first, &buf_[0], (n - first) * sizeof(float));
    }
    r_.store(r + n, std::memory_order_release);
    return n;
  }

  // Consumer: forget everything queued.
  void Clear() {
    r_.store(w_.load(std::memory_order_acquire), std::memory_order_release);
  }

 private:
  std::vector<float> buf_;
  size_t mask_;
  alignas(64) std::atomic<size_t> w_{0};
  alignas(64) std::atomic<size_t> r_{0};
};

#endif  // MONDRIAN_APP_SRC_RING_H_
