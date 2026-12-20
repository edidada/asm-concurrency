#include <atomic>
#include <barrier>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <linux/futex.h>
#include <mutex>
#include <sys/syscall.h>
#include <thread>
#include <unistd.h>

class FutexMutex {
    // 0 unlocked, 1 held, 2 held with possible sleepers
    alignas(4) int state = 0;
    static_assert(sizeof(int) == 4 && std::atomic_ref<int>::required_alignment <= 4);

    void futex(int op, int arg) {
        if (syscall(SYS_futex, &state, op, arg, nullptr, nullptr, 0) >= 0) return;
        if (op == FUTEX_WAIT_PRIVATE && (errno == EINTR || errno == EAGAIN)) return;
        std::perror("futex");
        std::abort();
    }
public:
    FutexMutex() = default;
    FutexMutex(const FutexMutex&) = delete;
    FutexMutex& operator=(const FutexMutex&) = delete;
    std::atomic<int> waits{0};

    void lock() {
        std::atomic_ref<int> word(state);
        int expected = 0;
        if (word.compare_exchange_strong(expected, 1, std::memory_order_acquire)) return;
        while (word.exchange(2, std::memory_order_acquire) != 0) {
            ++waits;
            futex(FUTEX_WAIT_PRIVATE, 2);
        }
    }
    void unlock() {
        if (std::atomic_ref<int>(state).exchange(0, std::memory_order_release) == 2)
            futex(FUTEX_WAKE_PRIVATE, 1);
    }
};

int main() {
    FutexMutex mutex;
    int count = 0;
    mutex.lock();
    auto work = [&] {
        for (int i=0; i<50000; ++i) {
            std::lock_guard hold(mutex);
            ++count;
        }
    };
    std::thread a(work), b(work), c(work), d(work);
    while (mutex.waits.load() < 1) std::this_thread::yield();
    mutex.unlock();
    a.join();
    b.join();
    c.join();
    d.join();
    std::cout << "Futex count=" << count << " wait attempts=" << mutex.waits.load() << '\n';
    return count != 200000;
}
