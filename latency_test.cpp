#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <pthread.h>
#include <sched.h>
#include <thread>
#include "histogram.h"
#include "mutex_queue.h"
#include "spsc_queue.h"
#include "tsc.h"

// Pin the calling thread to one CPU; false if Linux refuses.
static bool pin_to_cpu(int cpu) {
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(cpu, &set);
    return pthread_setaffinity_np(pthread_self(), sizeof(set), &set) == 0;
}

// Ping-pong: this thread sends i on `to`, the echo thread sends it straight back on `back`.
// One message in flight at a time, so it measures transfer time, not time waiting in line.
// Both timestamps come from this thread's core, so cross-core clock differences don't matter.
template <class Queue>
bool ping_pong(const char* name, Queue& to, Queue& back, int cpu_a, int cpu_b, double ns_per_tick) {
    constexpr std::uint64_t N = 1'000'000, WARMUP = 10'000;
    if (!pin_to_cpu(cpu_a)) { std::printf("can't pin to CPU %d\n", cpu_a); return false; }

    bool echo_pinned = false;
    std::thread echo([&] {
        echo_pinned = pin_to_cpu(cpu_b);
        std::uint64_t v;
        for (std::uint64_t i = 0; i < WARMUP + N; ++i) {
            while (!to.try_pop(v)) {}
            while (!back.try_push(v)) {}
        }
    });

    Histogram h(N);
    std::uint64_t v;
    for (std::uint64_t i = 0; i < WARMUP + N; ++i) {
        const auto t0 = rdtsc();
        while (!to.try_push(i)) {}
        while (!back.try_pop(v)) {}
        const auto t1 = rdtsc();
        if (i >= WARMUP) h.record(t1 - t0);
    }
    echo.join();
    if (!echo_pinned) { std::printf("can't pin to CPU %d\n", cpu_b); return false; }

    h.print(name, ns_per_tick / 2);   // round trip in ticks -> one-way in ns
    return true;
}

int main(int argc, char** argv) {
    // Which CPUs the two threads run on, e.g. `./build/latency_test 0 8`
    const int cpu_a = argc > 1 ? std::atoi(argv[1]) : 0;
    const int cpu_b = argc > 2 ? std::atoi(argv[2]) : 1;
    const int ncpu = static_cast<int>(std::thread::hardware_concurrency());
    if (cpu_a == cpu_b || cpu_a < 0 || cpu_b < 0 || cpu_a >= ncpu || cpu_b >= ncpu) {
        std::printf("need two different CPUs in 0..%d\n", ncpu - 1);
        return 1;
    }

    const double ns_per_tick = calibrate_ns_per_tick();
    std::printf("CPU %d <-> CPU %d, one-way latency (round trip / 2), ns\n", cpu_a, cpu_b);

    spscQueue<std::uint64_t, 1024> s_to, s_back;
    spscQueuePadded<std::uint64_t, 1024> p_to, p_back;
    spscQueueFast<std::uint64_t, 1024> f_to, f_back;
    MutexQueue<std::uint64_t> m_to(1024), m_back(1024);
    const bool ok = ping_pong("spsc", s_to, s_back, cpu_a, cpu_b, ns_per_tick)
                 && ping_pong("padded", p_to, p_back, cpu_a, cpu_b, ns_per_tick)
                 && ping_pong("fast", f_to, f_back, cpu_a, cpu_b, ns_per_tick)
                 && ping_pong("mutex", m_to, m_back, cpu_a, cpu_b, ns_per_tick);
    return ok ? 0 : 1;
}
