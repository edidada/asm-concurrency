#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdatomic.h>
#include <time.h>
#include <immintrin.h>
#ifdef _WIN32
#include <windows.h>
static CRITICAL_SECTION mutex;
#define enter() EnterCriticalSection(&mutex)
#define leave() LeaveCriticalSection(&mutex)
#else
#include <pthread.h>
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
#define enter() pthread_mutex_lock(&mutex)
#define leave() pthread_mutex_unlock(&mutex)
#endif

enum { N = 100000 };
#define relaxed memory_order_relaxed
static atomic_int arrived, generation;
static atomic_llong value;
static atomic_flag busy = ATOMIC_FLAG_INIT;
static int guarded, result[2], zeros, stride;
static atomic_int words[2];
_Alignas(64) static atomic_llong slots[9];
static void (*task)(int);

// Reusable two-party barrier. The last arrival publishes the next generation.
static void phase(void) {
    int g = atomic_load(&generation);
    if (atomic_fetch_add(&arrived, 1)) {
        atomic_store(&arrived, 0);
        atomic_fetch_add(&generation, 1);
    } else {
        while (atomic_load(&generation) == g) _mm_pause();
    }
}

#ifdef _WIN32
static DWORD WINAPI worker(void *arg) {
#else
static void *worker(void *arg) {
#endif
    (void)arg;
    task(1);
    return 0;
}

static void pair(void (*fn)(int)) {
    task = fn;
#ifdef _WIN32
    HANDLE t = CreateThread(NULL, 0, worker, NULL, 0, NULL);
    if (!t) abort();
    fn(0);
    if (WaitForSingleObject(t, INFINITE) != WAIT_OBJECT_0) abort();
    CloseHandle(t);
#else
    pthread_t t;
    if (pthread_create(&t, NULL, worker, NULL)) abort();
    fn(0);
    if (pthread_join(t, NULL)) abort();
#endif
}

static void counters(int id) {
    (void)id;
    long long old = atomic_load(&value);
    phase();
    atomic_store(&value, old + 1);
}

static void add(int id) {
    (void)id;
    for (int i = 0; i < N; i++) atomic_fetch_add_explicit(&value, 1, relaxed);
}

static void cas(int id) {
    (void)id;
    for (int i = 0; i < N; i++) {
        long long old = atomic_load_explicit(&value, relaxed);
        while (!atomic_compare_exchange_weak_explicit(&value, &old, old+1, relaxed, relaxed)) {}
    }
}

static void spin(int id) {
    (void)id;
    for (int i = 0; i < N; i++) {
        while (atomic_flag_test_and_set_explicit(&busy, memory_order_acquire)) _mm_pause();
        guarded++;
        atomic_flag_clear_explicit(&busy, memory_order_release);
    }
}

static void locked(int id) {
    (void)id;
    for (int i = 0; i < N; i++) {
        enter();
        guarded++;
        leave();
    }
}

static void sharing(int id) {
    for (int i = 0; i < N; i++)
        atomic_fetch_add_explicit(&slots[id*stride], 1, relaxed);
}

static int strong;
static void buffering(int id) {
    for (int i = 0; i < 10000; i++) {
        if (!id) {
            atomic_store(&words[0], 0);
            atomic_store(&words[1], 0);
        }
        phase();
        atomic_store_explicit(&words[id], 1, relaxed);
        if (strong) atomic_thread_fence(memory_order_seq_cst);
        result[id] = atomic_load_explicit(&words[1-id], relaxed);
        phase();
        if (!id && !result[0] && !result[1]) zeros++;
    }
}

static void check(const char *name, long long actual, long long expected) {
    printf("%s = %lld\n", name, actual);
    if (actual != expected) exit(1);
}

int main(void) {
#ifdef _WIN32
    InitializeCriticalSection(&mutex);
#endif
    pair(counters);
    check("lost update", atomic_exchange(&value, 0), 1);
    pair(add);
    check("fetch-add", atomic_exchange(&value, 0), 2*N);
    pair(cas);
    check("CAS", atomic_load(&value), 2*N);
    pair(spin);
    check("spin", guarded, 2*N);
    guarded = 0;
    pair(locked);
    check("mutex", guarded, 2*N);
#ifdef _WIN32
    DeleteCriticalSection(&mutex);
#endif
    for (stride = 1; stride <= 8; stride *= 8) {
        struct timespec a, b;
        atomic_store(&slots[0], 0);
        timespec_get(&a, TIME_UTC);
        pair(sharing);
        timespec_get(&b, TIME_UTC);
        printf("stride %d bytes, %.2f us, ", stride*8,
               (b.tv_sec-a.tv_sec)*1e6 + (b.tv_nsec-a.tv_nsec)/1e3);
        check("sum", atomic_load(&slots[0])+atomic_load(&slots[stride]), 2*N);
    }
    pair(buffering);
    printf("relaxed both zero = %d\n", zeros);
    strong = 1;
    zeros = 0;
    pair(buffering);
    check("SC fence both zero", zeros, 0);
}
