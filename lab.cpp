#include <atomic>
#include <barrier>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <mutex>
#include <thread>
#include <immintrin.h>

#if !defined(__x86_64__) && !defined(_M_X64)
#error Requires x86-64
#endif
using Word = std::uint64_t;
extern "C" void locked_add(Word*);
extern "C" Word ticket(Word*);
extern "C" Word cas_increment(Word*);
extern "C" void full_fence();
constexpr auto relaxed = std::memory_order_relaxed;
constexpr int n = 100000;

template<class F> void pair_run(F run) {
    std::thread a(run, 0), b(run, 1);
    a.join();
    b.join();
}

struct Spin {
    std::atomic_flag busy = ATOMIC_FLAG_INIT;
    void lock() {
        while (busy.test_and_set(std::memory_order_acquire)) _mm_pause();
    }
    void unlock() { busy.clear(std::memory_order_release); }
};

template<int Alignment> Word sharing() {
    struct alignas(Alignment) Slot { std::atomic<Word> value{0}; };
    alignas(64) Slot slots[2];
    auto start = std::chrono::steady_clock::now();
    pair_run([&](int id) {
        for (int i=0; i<n; ++i) slots[id].value.fetch_add(1, relaxed);
    });
    auto elapsed = std::chrono::steady_clock::now() - start;
    std::cout << "stride=" << sizeof(Slot) << " bytes, "
              << std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count()
              << " us\n";
    return slots[0].value + slots[1].value;
}

int buffering(bool fence) {
    alignas(64) std::atomic<int> x{0};
    alignas(64) std::atomic<int> y{0};
    std::barrier<> phase(2);
    int result[2]{}, both_zero = 0;
    pair_run([&](int id) {
        for (int i=0; i<10000; ++i) {
            if (!id) { x.store(0, relaxed); y.store(0, relaxed); }
            phase.arrive_and_wait();
            (id ? y : x).store(1, relaxed);
            if (fence) full_fence();
            result[id] = (id ? x : y).load(relaxed);
            phase.arrive_and_wait();
            if (!id && !result[0] && !result[1]) ++both_zero;
        }
    });
    return both_zero;
}

int main() {
    int errors = 0;
    auto check = [&](const char* name, Word got, Word expected) {
        std::cout << name << " = " << got << " expected " << expected << '\n';
        errors += got != expected;
    };
    std::atomic<Word> split{0};
    std::barrier<> loaded(2);
    pair_run([&](int) {
        auto old = split.load(relaxed);
        loaded.arrive_and_wait();
        split.store(old+1, relaxed);
    });
    check("lost update", split, 1);

    alignas(64) Word count = 0;
    check("XADD old", ticket(&count), 0);
    check("CAS old", cas_increment(&count), 1);
    for (int mode=0; mode<3; ++mode) {
        count = 0;
        pair_run([&](int) {
            for (int i=0; i<n; ++i) {
                if (mode==0) locked_add(&count);
                else if (mode==1) ticket(&count);
                else cas_increment(&count);
            }
        });
        check(mode==0 ? "ADD" : mode==1 ? "XADD" : "CAS", count, 2*n);
    }
    auto protected_count = [&](auto& guard, const char* name) {
        count = 0;
        pair_run([&](int) {
            for (int i=0; i<n; ++i) {
                std::lock_guard hold(guard);
                ++count;
            }
        });
        check(name, count, 2*n);
    };
    Spin spin;
    std::mutex mutex;
    protected_count(spin, "spin");
    protected_count(mutex, "mutex");
    check("adjacent", sharing<8>(), 2*n);
    check("padded", sharing<64>(), 2*n);
    std::cout << "relaxed both zero = " << buffering(false) << '\n';
    check("MFENCE both zero", buffering(true), 0);
    return errors ? 1 : 0;
}
