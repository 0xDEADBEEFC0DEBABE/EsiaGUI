// Esia - thread batches and leases: how drawing done on one thread keeps the atlas pages it used alive until the lists
// that use them have been rendered on another.
//
// A *batch* is what one thread draws between two batch starts. While a batch is open on a thread, every glyph atlas
// lookup made there pins the atlas generation it returns slots from (text::GlyphAtlas), and the text system pins the
// generations it reuses placed glyphs of, so those pages are neither rewound nor destroyed. Where the batch ends, its pins are either released - the lists it drew have been rendered: the
// frame contract every single-thread program keeps (NewFrame, draw, Render, NewFrame) - or handed over as a *Lease*,
// which the thread that renders those lists releases afterwards.
//
// A list drawn on a thread beside others - a DrawQueue's, next to the thread's own frame or other queues' lists - has
// pins of its own: a *PinCollector*, open while it is drawn, takes a pin of everything the thread's batch holds and of
// everything the thread pins, whatever begins or ends that batch meanwhile.
//
// Nothing here has to be called by hand in the usual cases:
//   * a TextSystem's NewFrame on a thread is that thread's batch start (it ends the thread's previous batch, releasing
//     its pins: the previous frame was rendered - but for the pins of what is still current, an atlas generation
//     nothing starts over, which stay rather than go and come back every frame);
//   * a DrawQueue begins the batches of threads that draw through queues only, and hands each list over with its own
//     pins (a PinCollector's).
// BeginThreadBatch / EndThreadBatch are for programs that hand lists between threads themselves.
//
// A thread that ends with its batch open (a pool thread that drew and went away) loses nothing and leaks nothing: its
// pins are released by the next batch start on any thread once it has ended (at most twice a second).
#pragma once
#include "esia/base/config.hpp"
#include <cstdint>
#include <vector>

namespace esia
{
    // Something that can be pinned (an atlas generation): Unpin is called once per pin, from any thread.
    class PinOwner
    {
    public:
        virtual void Unpin(void* item) = 0;
        // One more pin of `item`, which the caller holds a pin of (a PinCollector's of what a batch holds): Unpin is
        // called once more.
        virtual void Repin(void* item) = 0;
        // Whether the calling thread's pin of `item` may stay into its next batch (BeginThreadBatch): true for what that
        // thread will most likely pin again at once - an atlas's current generation while nothing starts it over.
        virtual bool KeepPin(void* item)
        {
            (void)item;
            return false;
        }

    protected:
        ~PinOwner() = default;
    };

    // The pins of an ended batch: move-only, released once (Release, or the destructor), from any thread.
    class ESIA_API Lease
    {
    public:
        Lease() = default;
        Lease(Lease&& o) noexcept : pins_(static_cast<std::vector<Pin>&&>(o.pins_)) { o.pins_.clear(); }
        Lease& operator=(Lease&& o) noexcept;
        Lease(const Lease&) = delete;
        Lease& operator=(const Lease&) = delete;
        ~Lease() { Release(); }

        void Release();
        bool Empty() const { return pins_.empty(); }
        std::size_t Count() const { return pins_.size(); }
        // Takes `other`'s pins too (a list drawn over two batches).
        void Merge(Lease&& other);

        struct Pin
        {
            PinOwner* owner = nullptr;
            void* item = nullptr;
        };

    private:
        friend struct ThreadBatchAccess;
        std::vector<Pin> pins_;
    };

    // Begins a batch on the calling thread. A batch already open there ends first and its pins are released, but for
    // those their owners keep (PinOwner::KeepPin), which stay pinned in the new batch; `keep` false releases them all.
    ESIA_API void BeginThreadBatch(bool keep = true);
    // Ends the calling thread's batch: its pins as a lease (empty when no batch was open). Until the next
    // BeginThreadBatch, lookups on this thread pin nothing - as in a program that never begins batches.
    ESIA_API Lease EndThreadBatch();
    namespace batch_state
    {
        extern thread_local bool open;              // (lease.cpp keeps them: read inline on every text call)
        extern thread_local std::uint64_t epoch;    // changes at every batch start and end of the thread
    }
    inline bool InThreadBatch() { return batch_state::open; }
    // Names the calling thread's current batch: what was pinned in a batch with another epoch is not pinned now.
    inline std::uint64_t ThreadBatchEpoch() { return batch_state::epoch; }

    // For pinnable objects (text::GlyphAtlas): pins `item` of `owner` in the calling thread's batch, once per batch, and
    // in each PinCollector open on the thread that does not hold it yet - how many pins that took (the owner counts
    // them: 0 when all of them hold it already, or nothing is open).
    ESIA_API int PinInThreadBatch(PinOwner* owner, void* item);
    // Whether the calling thread's open batch holds a pin of `item` of `owner` (pinned in it, or kept from the last).
    ESIA_API bool ThreadBatchHolds(const PinOwner* owner, const void* item);

    // The pins of one list drawn on a thread beside others (a DrawQueue's: next to the thread's own frame, other queues'
    // lists). Opened on a thread with its batch open, it takes a pin of everything that batch holds - what the list may
    // draw again without a lookup - and of everything the thread pins until it is closed: so the list keeps what it drew
    // from, whatever begins or ends the thread's batch meanwhile.
    class ESIA_API PinCollector
    {
    public:
        PinCollector() = default;
        ~PinCollector() { Close().Release(); }
        PinCollector(const PinCollector&) = delete;
        PinCollector& operator=(const PinCollector&) = delete;

        // On the calling thread (closed first if it was open).
        void Open();
        // Its pins, and it collects no more. On the thread it is open on, or on any thread once that one draws no more
        // with it (it ended, or the queue it draws for is being destroyed).
        Lease Close();
        bool IsOpen() const { return thread_ != 0; }

    private:
        friend struct ThreadBatchAccess;
        std::vector<Lease::Pin> pins_;
        std::uint64_t thread_ = 0;   // CurrentThreadToken of the thread it is open on; 0: closed
    };

    // A token naming the calling thread, never reused; and whether the thread a token names still runs (per-thread state
    // of a thread that ended can be reused: the text system's).
    ESIA_API std::uint64_t CurrentThreadToken();
    ESIA_API bool ThreadAlive(std::uint64_t token);
    // Releases the pins of the threads that ended with their batch open, now (batch starts do it by themselves, at most
    // twice a second): a host that wants it at a time of its choosing, tests.
    ESIA_API void SweepEndedThreads();
}
