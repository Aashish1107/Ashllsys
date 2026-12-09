#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>
#include "mutex_queue.h"
#include "spsc_queue.h"

template <class Queue>
bool check_order(Queue& q, std::uint64_t n) {
    std::thread producer([&] {
        for (std::uint64_t i = 0; i < n; ++i)
            while (!q.try_push(i)) {}   // full: spin until the consumer catches up
    });

    std::uint64_t mismatches = 0;
    for (std::uint64_t expected = 0; expected < n; ++expected) {
        std::uint64_t v;
        while (!q.try_pop(v)) {}        // empty: spin until the producer pushes
        if (v != expected) ++mismatches;
    }
    producer.join();

    std::uint64_t extra;
    return mismatches == 0 && !q.try_pop(extra);   // nothing left over
}

template <class Queue>
bool bench(const char* name, Queue& q, std::uint64_t n){
    constexpr int RUNS = 5;
    std::vector<double> rates;
    for (int i = 0; i < RUNS; ++i) {
        auto t0 = std::chrono::steady_clock::now();
        if (!check_order(q, n)) { std::printf("%s: FAIL\n", name); return false; }
        auto t1 = std::chrono::steady_clock::now();
        rates.push_back(n / std::chrono::duration<double, std::micro>(t1 - t0).count());
    }
    std::sort(rates.begin(), rates.end());
    std::printf("%-11s median %7.1f M msg/s  (min %.1f, max %.1f)\n",
                name, rates[RUNS / 2], rates.front(), rates.back());
    return true;
}

int main(int argc, char** argv) {
    const std::uint64_t n = argc>1 ? std::strtoull(argv[1], nullptr, 10) :100'000'000;
    MutexQueue<std::uint64_t> mq(1024);
    spscQueue<std::uint64_t, 64> sq64;
    spscQueue<std::uint64_t, 1024> sq1k;
    spscQueue<std::uint64_t, 65536> sq64k;
    spscQueuePadded<std::uint64_t, 1024> pq1k;
    spscQueuePadded<std::uint64_t, 65536> pq64k;
    spscQueueFast<std::uint64_t, 1024> fq1k;
    spscQueueFast<std::uint64_t, 65536> fq64k;
    const bool ok = bench("mutex 1024", mq, n) &&
                         bench("spsc 64", sq64, n) &&
                         bench("spsc 1k", sq1k, n) &&
                         bench("padded 1k", pq1k, n) &&
                         bench("fast 1k", fq1k, n) &&
                         bench("spsc 64k", sq64k, n) &&
                         bench("padded 64k", pq64k, n) &&
                         bench("fast 64k", fq64k, n);
    return ok ? 0 : 1 ;
}