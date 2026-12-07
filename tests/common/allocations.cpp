// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/allocations.h"

#include <gsl/gsl>
#include <algorithm>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdlib>
#include <limits>
#include <memory>
#include <new>

namespace qiqi::test::allocations {
namespace {
constinit std::atomic<uint64_t> count{0};
constinit std::atomic<uint64_t> bytes{0};
constinit std::atomic<uint64_t> live{0};
constinit std::atomic<uint64_t> peak{0};
constinit std::atomic<uint64_t> failures{0};
thread_local bool recording = false;
}

bool Instrumented() noexcept {
#ifdef QIQI_BENCHMARK_TRACK_ALLOCATIONS
    return true;
#else
    return false;
#endif
}

bool SetRecording(bool enabled) noexcept {
    const bool previous = recording;
    recording = enabled && Instrumented();
    return previous;
}

void ResetPeak() noexcept {
    peak.store(live.load(std::memory_order_relaxed), std::memory_order_relaxed);
}

Snapshot Read() noexcept {
    return {count.load(std::memory_order_relaxed), bytes.load(std::memory_order_relaxed),
        live.load(std::memory_order_relaxed), peak.load(std::memory_order_relaxed),
        failures.load(std::memory_order_relaxed)};
}

#ifdef QIQI_BENCHMARK_TRACK_ALLOCATIONS
namespace {
struct Header {
    void* base;
    size_t size;
    bool counted;
};
}

// Only this benchmark's replacement-allocation ABI owns raw storage and header arithmetic.
#pragma warning(push)
#pragma warning(disable : 26400 26401 26408 26409 26481)
void* Allocate(size_t size, size_t alignment) {
    alignment = std::max(alignment, alignof(Header));
    const size_t storage_size = std::max(size, size_t{1});
    constexpr size_t maximum = (std::numeric_limits<size_t>::max)();
    if (!std::has_single_bit(alignment) || alignment > maximum - sizeof(Header) ||
        storage_size > maximum - sizeof(Header) - (alignment - 1)) {
        failures.fetch_add(1, std::memory_order_relaxed);
        throw std::bad_alloc{};
    }
    const size_t total = storage_size + sizeof(Header) + alignment - 1;
    for (;;) {
        if (void* base = std::malloc(total)) {
            void* aligned = static_cast<std::byte*>(base) + sizeof(Header);
            size_t available = total - sizeof(Header);
            if (!std::align(alignment, storage_size, aligned, available)) {
                std::free(base);
                failures.fetch_add(1, std::memory_order_relaxed);
                throw std::bad_alloc{};
            }
            auto* header = static_cast<Header*>(aligned) - 1;
            std::construct_at(header, Header{base, size, recording});
            if (header->counted) {
                count.fetch_add(1, std::memory_order_relaxed);
                const auto requested = gsl::narrow_cast<uint64_t>(size);
                bytes.fetch_add(requested, std::memory_order_relaxed);
                const uint64_t current = live.fetch_add(requested, std::memory_order_relaxed) + requested;
                auto previous = peak.load(std::memory_order_relaxed);
                while (previous < current &&
                    !peak.compare_exchange_weak(previous, current, std::memory_order_relaxed)) {}
            }
            return aligned;
        }
        failures.fetch_add(1, std::memory_order_relaxed);
        const auto handler = std::get_new_handler();
        if (!handler) throw std::bad_alloc{};
        handler();
    }
}

void Release(void* pointer) noexcept {
    if (!pointer) return;
    const auto* header = static_cast<const Header*>(pointer) - 1;
    if (header->counted) live.fetch_sub(gsl::narrow_cast<uint64_t>(header->size), std::memory_order_relaxed);
    std::free(header->base);
}
#pragma warning(pop)
#endif
} // namespace qiqi::test::allocations

#ifdef QIQI_BENCHMARK_TRACK_ALLOCATIONS
#pragma warning(push)
#pragma warning(disable : 26408 26409) // Standard replacement new/delete signatures cannot return smart pointers.
void* operator new(size_t size) { return qiqi::test::allocations::Allocate(size, alignof(std::max_align_t)); }
void* operator new[](size_t size) { return ::operator new(size); }
void* operator new(size_t size, std::align_val_t alignment) {
    return qiqi::test::allocations::Allocate(size, gsl::narrow_cast<size_t>(alignment));
}
void* operator new[](size_t size, std::align_val_t alignment) { return ::operator new(size, alignment); }
void operator delete(void* pointer) noexcept { qiqi::test::allocations::Release(pointer); }
void operator delete[](void* pointer) noexcept { ::operator delete(pointer); }
void operator delete(void* pointer, size_t) noexcept { ::operator delete(pointer); }
void operator delete[](void* pointer, size_t) noexcept { ::operator delete(pointer); }
void operator delete(void* pointer, std::align_val_t) noexcept { ::operator delete(pointer); }
void operator delete[](void* pointer, std::align_val_t) noexcept { ::operator delete(pointer); }
void operator delete(void* pointer, size_t, std::align_val_t) noexcept { ::operator delete(pointer); }
void operator delete[](void* pointer, size_t, std::align_val_t) noexcept { ::operator delete(pointer); }

// The nothrow allocation contract returns null for allocation/new-handler exceptions.
void* operator new(size_t size, const std::nothrow_t&) noexcept {
    try { return ::operator new(size); } catch (...) { return nullptr; }
}
void* operator new[](size_t size, const std::nothrow_t&) noexcept {
    try { return ::operator new[](size); } catch (...) { return nullptr; }
}
void* operator new(size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept {
    try { return ::operator new(size, alignment); } catch (...) { return nullptr; }
}
void* operator new[](size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept {
    try { return ::operator new[](size, alignment); } catch (...) { return nullptr; }
}
void operator delete(void* pointer, const std::nothrow_t&) noexcept { ::operator delete(pointer); }
void operator delete[](void* pointer, const std::nothrow_t&) noexcept { ::operator delete(pointer); }
void operator delete(void* pointer, std::align_val_t, const std::nothrow_t&) noexcept { ::operator delete(pointer); }
void operator delete[](void* pointer, std::align_val_t, const std::nothrow_t&) noexcept { ::operator delete(pointer); }
#pragma warning(pop)
#endif
