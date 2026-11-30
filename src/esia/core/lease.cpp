// Esia - thread batches and leases (include/esia/core/lease.hpp).
//
// Each thread that opens a batch gets a record: its pins, the PinCollectors open on it (taken out by its own thread, or
// by another under the registry's lock) and whether it still runs. The thread-local pointer to it is trivially
// destructible - nothing of Esia's runs at thread exit through C++ - and the records live in a registry, so that the
// pins of a thread that ended with its batch open are released by the next thread that starts a batch (the sweep), and
// text systems can tell their per-thread state of an ended thread (ThreadAlive) and reuse it.
//   * Windows: a SYNCHRONIZE handle of the thread, signaled once it has ended.
//   * Elsewhere: a pthread key whose destructor marks the record (the key is deleted when the library goes, so an
//     unloaded library leaves no destructor behind).
#include "esia/core/lease.hpp"
#include <algorithm>
#include <cstddef>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <mutex>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <pthread.h>
#endif

namespace esia
{
    namespace batch_state
    {
        thread_local bool open = false;
        thread_local std::uint64_t epoch = 1;
    }

    namespace
    {
        struct ThreadRecord
        {
            std::uint64_t token = 0;
            std::atomic<bool> exited{false};
            bool open = false;   // (the owning thread's)
            std::vector<Lease::Pin> pins;
            // the PinCollectors open on the thread: what it pins goes into them too. Its own thread adds and reads them;
            // another may take one out (Close), under the lock.
            std::mutex collectorsMutex;
            std::vector<PinCollector*> collectors;
            std::atomic<int> collectorCount{0};   // (read without the lock at every pin)
#if defined(_WIN32)
            HANDLE handle = nullptr;
#endif
        };

        bool Holds(const std::vector<Lease::Pin>& pins, const PinOwner* owner, const void* item)
        {
            for (const Lease::Pin& p : pins)
                if (p.owner == owner && p.item == item)
                    return true;
            return false;
        }

        thread_local ThreadRecord* tRecord = nullptr;

        struct Registry
        {
            std::mutex mutex;
            std::vector<ThreadRecord*> records;
            std::uint64_t nextToken = 1;
            std::atomic<std::int64_t> lastSweep{0};
#if !defined(_WIN32)
            pthread_key_t key{};
            bool keyMade = false;
#endif
        };

#if !defined(_WIN32)
        void OnThreadExit(void* record)
        {
            if (record)
                static_cast<ThreadRecord*>(record)->exited.store(true, std::memory_order_release);
        }

        // deletes the key when the library goes: threads ending later call nothing of an unloaded library
        struct KeyOwner
        {
            Registry* r = nullptr;
            ~KeyOwner()
            {
                if (r && r->keyMade)
                {
                    pthread_key_delete(r->key);
                    r->keyMade = false;
                }
            }
        };
#endif

        Registry& Reg()
        {
            // never destroyed: threads may still end after static destructors ran
            static Registry* const r = [] {
                auto* reg = new Registry();
#if !defined(_WIN32)
                reg->keyMade = pthread_key_create(&reg->key, &OnThreadExit) == 0;
#endif
                return reg;
            }();
#if !defined(_WIN32)
            static KeyOwner owner{r};
#endif
            return *r;
        }

        void ReleasePins(const Lease::Pin* pins, std::size_t n)
        {
            for (std::size_t i = 0; i < n; ++i)
                if (pins[i].owner)
                    pins[i].owner->Unpin(pins[i].item);
        }

        bool Ended(ThreadRecord& r)
        {
#if defined(_WIN32)
            return r.handle && WaitForSingleObject(r.handle, 0) == WAIT_OBJECT_0;
#else
            return r.exited.load(std::memory_order_acquire);
#endif
        }

        // The records of threads that ended: their pins go (what they drew can no longer be waiting for a Render that
        // needs it - their batch never ended), the records too.
        void SweepNow()
        {
            Registry& reg = Reg();
            std::vector<ThreadRecord*> ended;
            {
                std::lock_guard<std::mutex> lock(reg.mutex);
                for (ThreadRecord* r : reg.records)
                    if (r != tRecord && Ended(*r))
                        ended.push_back(r);
                for (ThreadRecord* r : ended)
                    reg.records.erase(std::find(reg.records.begin(), reg.records.end(), r));
            }
            for (ThreadRecord* r : ended)
            {
                ReleasePins(r->pins.data(), r->pins.size());
#if defined(_WIN32)
                CloseHandle(r->handle);
#endif
                delete r;
            }
        }

        // ... at most twice a second, from batch starts
        void Sweep()
        {
            thread_local unsigned calls = 0;
            if ((++calls & 63u) != 1u)
                return;   // (a thread's first batch start, then every 64th: a clock read is not free)
            Registry& reg = Reg();
            const std::int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
            std::int64_t last = reg.lastSweep.load(std::memory_order_relaxed);
            if (now - last < 500 || !reg.lastSweep.compare_exchange_strong(last, now, std::memory_order_relaxed))
                return;
            SweepNow();
        }

        ThreadRecord& Record()
        {
            if (tRecord)
                return *tRecord;
            Registry& reg = Reg();
            auto* r = new ThreadRecord();
#if defined(_WIN32)
            r->handle = OpenThread(SYNCHRONIZE, FALSE, GetCurrentThreadId());
#else
            if (reg.keyMade)
                pthread_setspecific(reg.key, r);
#endif
            {
                std::lock_guard<std::mutex> lock(reg.mutex);
                r->token = reg.nextToken++;
                reg.records.push_back(r);
            }
            tRecord = r;
            return *r;
        }
    }

    // Lease's and PinCollector's private storage
    struct ThreadBatchAccess
    {
        static std::vector<Lease::Pin>& Pins(Lease& l) { return l.pins_; }
        static std::vector<Lease::Pin>& Pins(PinCollector& c) { return c.pins_; }
    };

    namespace
    {
        void Remove(ThreadRecord& r, PinCollector* c)
        {
            std::lock_guard<std::mutex> lock(r.collectorsMutex);
            const auto it = std::find(r.collectors.begin(), r.collectors.end(), c);
            if (it != r.collectors.end())
            {
                r.collectors.erase(it);
                r.collectorCount.fetch_sub(1, std::memory_order_relaxed);
            }
        }
    }

    Lease& Lease::operator=(Lease&& o) noexcept
    {
        if (this != &o)
        {
            Release();
            pins_ = static_cast<std::vector<Pin>&&>(o.pins_);
            o.pins_.clear();
        }
        return *this;
    }

    void Lease::Release()
    {
        if (pins_.empty())
            return;
        std::vector<Pin> pins = static_cast<std::vector<Pin>&&>(pins_);
        pins_.clear();
        ReleasePins(pins.data(), pins.size());
    }

    void Lease::Merge(Lease&& other)
    {
        if (&other == this)
            return;
        pins_.insert(pins_.end(), other.pins_.begin(), other.pins_.end());
        other.pins_.clear();
    }

    void BeginThreadBatch(bool keep)
    {
        ThreadRecord& r = Record();
        if (r.open && !r.pins.empty())
        {
            // The previous batch's lists were rendered (the frame contract): its pins go, but for those their owners
            // keep (an atlas generation still current: most frames release nothing and pin nothing again)
            std::size_t kept = 0;
            for (std::size_t i = 0; i < r.pins.size(); ++i)
                if (keep && r.pins[i].owner && r.pins[i].owner->KeepPin(r.pins[i].item))
                    std::swap(r.pins[kept++], r.pins[i]);
            if (kept < r.pins.size())
            {
                std::vector<Lease::Pin> go(r.pins.begin() + (std::ptrdiff_t)kept, r.pins.end());
                r.pins.resize(kept);
                ReleasePins(go.data(), go.size());
            }
        }
        r.open = true;
        batch_state::open = true;
        ++batch_state::epoch;
        Sweep();
    }

    Lease EndThreadBatch()
    {
        Lease l;
        ThreadRecord* r = tRecord;
        if (!r)
            return l;
        if (r->open && !r->pins.empty())
            ThreadBatchAccess::Pins(l).swap(r->pins);
        r->open = false;
        batch_state::open = false;
        ++batch_state::epoch;
        return l;
    }

    int PinInThreadBatch(PinOwner* owner, void* item)
    {
        ThreadRecord* r = tRecord;
        if (!r)
            return 0;
        int n = 0;
        if (r->open && !Holds(r->pins, owner, item))
        {
            r->pins.push_back(Lease::Pin{owner, item});
            n = 1;
        }
        // (a collector holds everything the batch holds - it took a pin of it when it opened, and is given what is pinned
        // since - so where the batch holds this already, so do they; they are asked anyway: a batch is not always open)
        if (r->collectorCount.load(std::memory_order_relaxed) > 0)
        {
            std::lock_guard<std::mutex> lock(r->collectorsMutex);
            for (PinCollector* c : r->collectors)
            {
                std::vector<Lease::Pin>& pins = ThreadBatchAccess::Pins(*c);
                if (!Holds(pins, owner, item))
                {
                    pins.push_back(Lease::Pin{owner, item});
                    ++n;
                }
            }
        }
        return n;
    }

    bool ThreadBatchHolds(const PinOwner* owner, const void* item)
    {
        const ThreadRecord* r = tRecord;
        return r && r->open && Holds(r->pins, owner, item);
    }

    void PinCollector::Open()
    {
        Close().Release();
        ThreadRecord& r = Record();
        // a pin of everything the thread's batch holds: what the list draws again without a lookup comes from there
        if (r.open)
            for (const Lease::Pin& p : r.pins)
                if (p.owner)
                {
                    p.owner->Repin(p.item);
                    pins_.push_back(p);
                }
        thread_ = r.token;
        std::lock_guard<std::mutex> lock(r.collectorsMutex);
        r.collectors.push_back(this);
        r.collectorCount.fetch_add(1, std::memory_order_relaxed);
    }

    Lease PinCollector::Close()
    {
        Lease l;
        if (thread_ == 0)
            return l;
        if (tRecord && tRecord->token == thread_)
            Remove(*tRecord, this);
        else
        {
            // from another thread: out of its thread's record, while the registry keeps that from being swept (a thread
            // that ended and was swept has none any more)
            Registry& reg = Reg();
            std::lock_guard<std::mutex> lock(reg.mutex);
            for (ThreadRecord* r : reg.records)
                if (r->token == thread_)
                {
                    Remove(*r, this);
                    break;
                }
        }
        thread_ = 0;
        ThreadBatchAccess::Pins(l).swap(pins_);
        return l;
    }

    std::uint64_t CurrentThreadToken() { return Record().token; }

    void SweepEndedThreads() { SweepNow(); }

    bool ThreadAlive(std::uint64_t token)
    {
        if (tRecord && tRecord->token == token)
            return true;
        Registry& reg = Reg();
        std::lock_guard<std::mutex> lock(reg.mutex);
        for (ThreadRecord* r : reg.records)
            if (r->token == token)
                return !Ended(*r);
        return false;   // swept: it ended
    }
}
