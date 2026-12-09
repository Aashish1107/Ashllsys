#pragma once
#include <atomic>
#include <cstddef>

template<class T, std::size_t Capacity>
class spscQueue{
    static_assert(Capacity>=2 && (Capacity & (Capacity-1))==0, "Capacity must be a power of 2");
    public:
        bool try_push(const T& v){
            const std::size_t w = write.load(std::memory_order_relaxed);
            if(w-read.load(std::memory_order_acquire)==Capacity) return false;
            slots[w & (Capacity-1)] = v;
            write.store(w+1, std::memory_order_release);
            return true;
        }
        bool try_pop(T& out){
            const std::size_t r = read.load(std::memory_order_relaxed);
            if(r==write.load(std::memory_order_acquire)) return false;
            out = slots[r & (Capacity-1)];
            read.store(r+1, std::memory_order_release);
            return true;
        }
    private:
        T slots[Capacity];
        std::atomic<std::size_t> write{0};
        std::atomic<std::size_t> read{0};
};

// Cache line size on this CPU; check with `getconf LEVEL1_DCACHE_LINESIZE`.
inline constexpr std::size_t CACHE_LINE = 64;

// Change 1 only: same logic as spscQueue, but the slots, the producer's
// position and the consumer's position each start on their own cache line.
template<class T, std::size_t Capacity>
class spscQueuePadded{
    static_assert(Capacity>=2 && (Capacity & (Capacity-1))==0, "Capacity must be a power of 2");
    public:
        bool try_push(const T& v){
            const std::size_t w = write.load(std::memory_order_relaxed);
            if(w-read.load(std::memory_order_acquire)==Capacity) return false;
            slots[w & (Capacity-1)] = v;
            write.store(w+1, std::memory_order_release);
            return true;
        }
        bool try_pop(T& out){
            const std::size_t r = read.load(std::memory_order_relaxed);
            if(r==write.load(std::memory_order_acquire)) return false;
            out = slots[r & (Capacity-1)];
            read.store(r+1, std::memory_order_release);
            return true;
        }
    private:
        alignas(CACHE_LINE) T slots[Capacity];
        alignas(CACHE_LINE) std::atomic<std::size_t> write{0};   // producer's line
        alignas(CACHE_LINE) std::atomic<std::size_t> read{0};    // consumer's line
};

// Change 1 + 2: padded, and each side keeps a private copy of the other's
// position, re-reading the real one only when its copy says full / empty.
template<class T, std::size_t Capacity>
class spscQueueFast{
    static_assert(Capacity>=2 && (Capacity & (Capacity-1))==0, "Capacity must be a power of 2");
    public:
        bool try_push(const T& v){
            const std::size_t w = write.load(std::memory_order_relaxed);
            if(w-read_cache==Capacity){                       // looks full: refresh
                read_cache = read.load(std::memory_order_acquire);
                if(w-read_cache==Capacity) return false;
            }
            slots[w & (Capacity-1)] = v;
            write.store(w+1, std::memory_order_release);
            return true;
        }
        bool try_pop(T& out){
            const std::size_t r = read.load(std::memory_order_relaxed);
            if(r==write_cache){                               // looks empty: refresh
                write_cache = write.load(std::memory_order_acquire);
                if(r==write_cache) return false;
            }
            out = slots[r & (Capacity-1)];
            read.store(r+1, std::memory_order_release);
            return true;
        }
    private:
        alignas(CACHE_LINE) T slots[Capacity];
        // Producer's line: only the producer touches these two
        alignas(CACHE_LINE) std::atomic<std::size_t> write{0};
        std::size_t read_cache = 0;     // producer's last-seen value of read
        // Consumer's line: only the consumer touches these two
        alignas(CACHE_LINE) std::atomic<std::size_t> read{0};
        std::size_t write_cache = 0;    // consumer's last-seen value of write
};
