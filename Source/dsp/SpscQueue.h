#pragma once
#include <array>
#include <atomic>
#include <cstddef>

namespace gtm {
// One producer and one consumer. Indices are released only after the
// corresponding slot has been written/read. No heap work or locks.
template<class T, size_t Capacity>
class SpscQueue {
public:
    bool push(const T& value) noexcept {
        const auto w=write_.load(std::memory_order_relaxed);
        const auto next=(w+1)%Capacity;
        if(next==read_.load(std::memory_order_acquire)) return false;
        data_[w]=value;
        write_.store(next,std::memory_order_release);
        return true;
    }
    bool pop(T& value) noexcept {
        const auto r=read_.load(std::memory_order_relaxed);
        if(r==write_.load(std::memory_order_acquire)) return false;
        value=data_[r];
        read_.store((r+1)%Capacity,std::memory_order_release);
        return true;
    }
    // Only while both producer and consumer are stopped.
    void clear() noexcept { read_=0; write_=0; }
private:
    std::array<T,Capacity> data_{};
    alignas(64) std::atomic<size_t> read_{0};
    alignas(64) std::atomic<size_t> write_{0};
};
}
