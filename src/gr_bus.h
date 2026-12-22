// gr_bus.h - the audio path from "Grit In" (an insert effect on any track) into Grit (the instrument).
// SPDX-License-Identifier: MIT
//
// Why a bus: the MPC gives an instrument plugin no audio input ("Instrument channels: 0 inputs (or 2, silenced)",
// SDK docs/host-contract.md). Both plugins run inside the MPC's one process but are separate libraries, so a small
// shared-memory file (/dev/shm, else /tmp) carries one stereo stream between them as a lock-free single-writer ring.
// The file is opened and mapped in the constructor, never in process(); process() only does relaxed atomic loads and
// stores. If mapping fails the bus is a private block and the instrument simply hears silence.
//
// File access follows the DualBank lesson (2026-11-19): no fstat() (its arm32 struct layout did not match and left
// the file empty, and touching a mapping past the end of its file is a SIGBUS that takes the MPC down). The size is
// set with ftruncate and checked with lseek.
#pragma once
#include <atomic>
#include <cstdint>
#include <cstring>
#include <new>

#if defined(__linux__) || defined(__APPLE__)
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#define GRIT_HAS_MMAP 1
#else
#define GRIT_HAS_MMAP 0
#endif

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace gr {

constexpr uint32_t kBusRing = 16384;             // frames (372 ms at 44.1 kHz), power of two
constexpr uint32_t kBusMask = kBusRing - 1;
constexpr uint32_t kBusMagic = 0x47524954u;      // "GRIT"
constexpr uint32_t kBusVersion = 1;

struct BusShared
{
    std::atomic<uint32_t> magic;
    std::atomic<uint32_t> version;
    std::atomic<uint32_t> nextId;
    std::atomic<uint32_t> writerId;              // the Grit In instance that wrote last
    std::atomic<uint64_t> written;               // frames ever written (stored after the samples)
    std::atomic<float> l[kBusRing];
    std::atomic<float> r[kBusRing];
};

static_assert(std::atomic<float>::is_always_lock_free, "atomic<float> must be lock free for the bus");
static_assert(std::atomic<uint64_t>::is_always_lock_free, "64-bit counter must be lock free");

class Bus
{
public:
    Bus() { open(); }
    ~Bus() { close(); }
    Bus(const Bus&) = delete;
    Bus& operator=(const Bus&) = delete;
    bool shared() const { return shared_; }
    BusShared* bus() const { return bus_; }
    uint32_t newId() { return bus_ ? bus_->nextId.fetch_add(1, std::memory_order_relaxed) + 1u : 1u; }

private:
    void open()
    {
#if GRIT_HAS_MMAP
        const char* paths[] = {"/dev/shm/grit-inbus-v1", "/tmp/grit-inbus-v1"};
        for (const char* p : paths)
        {
            int fd = ::open(p, O_RDWR | O_CREAT | O_CLOEXEC, 0666);
            if (fd < 0) continue;
            (void)::fchmod(fd, 0666);
            const int tr = ::ftruncate(fd, (off_t)sizeof(BusShared));
            (void)tr;
            const off_t end = ::lseek(fd, 0, SEEK_END);
            if (end < 0 || (size_t)end < sizeof(BusShared)) { ::close(fd); continue; }
            void* m = ::mmap(nullptr, sizeof(BusShared), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
            ::close(fd);
            if (m == MAP_FAILED) continue;
            BusShared* b = static_cast<BusShared*>(m);
            uint32_t expect = 0;
            if (b->magic.compare_exchange_strong(expect, kBusMagic) || expect == kBusMagic)
            {
                uint32_t v = 0;
                if (b->version.compare_exchange_strong(v, kBusVersion) || v == kBusVersion)
                {
                    bus_ = b; mapped_ = m; shared_ = true;
                    return;
                }
            }
            ::munmap(m, sizeof(BusShared));
        }
#elif defined(_WIN32)
        // Desktop hosts: a named, zero-filled mapping that every DLL of this logon session can open.
        // It lives as long as one plugin holds it.
        HANDLE h = ::CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, (DWORD)sizeof(BusShared),
                                        "Local\\grit-inbus-v1");
        if (h)
        {
            void* m = ::MapViewOfFile(h, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(BusShared));
            if (m)
            {
                BusShared* b = static_cast<BusShared*>(m);
                uint32_t expect = 0;
                if (b->magic.compare_exchange_strong(expect, kBusMagic) || expect == kBusMagic)
                {
                    uint32_t v = 0;
                    if (b->version.compare_exchange_strong(v, kBusVersion) || v == kBusVersion)
                    {
                        bus_ = b; mapped_ = m; handle_ = h; shared_ = true;
                        return;
                    }
                }
                ::UnmapViewOfFile(m);
            }
            ::CloseHandle(h);
        }
#endif
        bus_ = &localBus();
        shared_ = false;
    }
    void close()
    {
#if GRIT_HAS_MMAP
        if (mapped_) ::munmap(mapped_, sizeof(BusShared));
#elif defined(_WIN32)
        if (mapped_) ::UnmapViewOfFile(mapped_);
        if (handle_) ::CloseHandle(handle_);
        handle_ = nullptr;
#endif
        mapped_ = nullptr; bus_ = nullptr;
    }
    static BusShared& localBus()
    {
        static BusShared* b = [] {                                  // never destroyed (no static destructor at dlclose)
            void* p = ::operator new(sizeof(BusShared));
            std::memset(p, 0, sizeof(BusShared));
            return static_cast<BusShared*>(p);
        }();
        return *b;
    }
    BusShared* bus_ = nullptr;
    void* mapped_ = nullptr;
#if defined(_WIN32)
    HANDLE handle_ = nullptr;
#endif
    bool shared_ = false;
};

struct BusWriter
{
    uint32_t id = 1;
    void write(BusShared* b, const float* l, const float* r, int n)
    {
        if (!b || n <= 0) return;
        b->writerId.store(id, std::memory_order_relaxed);
        const uint64_t w = b->written.load(std::memory_order_relaxed);
        for (int i = 0; i < n; ++i)
        {
            const uint32_t k = (uint32_t)(w + (uint64_t)i) & kBusMask;
            b->l[k].store(l[i], std::memory_order_relaxed);
            b->r[k].store(r[i], std::memory_order_relaxed);
        }
        b->written.store(w + (uint64_t)n, std::memory_order_release);
    }
};

// Follows the writer about one block behind; silence while nothing is being written.
struct BusReader
{
    uint64_t rp = 0, lastW = 0;
    int idleBlocks = 100000;
    bool synced = false;
    bool active() const { return idleBlocks < 64; }

    void read(BusShared* b, float* l, float* r, int n)
    {
        if (!b || n <= 0) { clear(l, r, n); return; }
        const uint64_t w = b->written.load(std::memory_order_acquire);
        if (w != lastW) { idleBlocks = 0; lastW = w; }
        else if (idleBlocks < 1000000) ++idleBlocks;
        if (!synced || w < rp)
        {
            clear(l, r, n);
            if (idleBlocks == 0) { rp = w; synced = true; }
            return;
        }
        if (w - rp > (uint64_t)n * 5 || w - rp > (uint64_t)(kBusRing / 2)) rp = w - (uint64_t)n;
        const uint64_t avail = w - rp;
        const int take = avail >= (uint64_t)n ? n : (int)avail;
        for (int i = 0; i < take; ++i)
        {
            const uint32_t k = (uint32_t)(rp + (uint64_t)i) & kBusMask;
            l[i] = b->l[k].load(std::memory_order_relaxed);
            r[i] = b->r[k].load(std::memory_order_relaxed);
        }
        for (int i = take; i < n; ++i) l[i] = r[i] = 0.0f;
        rp += (uint64_t)take;
        if (idleBlocks > 8) synced = false;
    }
    static void clear(float* l, float* r, int n) { for (int i = 0; i < n; ++i) l[i] = r[i] = 0.0f; }
};

} // namespace gr
