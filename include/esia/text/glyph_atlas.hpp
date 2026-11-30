// Esia - glyph atlas: rasterized glyphs packed into Alpha8 coverage pages the TextureRegistry owns, cached under a
// key the text system chooses. An atlas of RGBA8 pages holds color glyphs (emoji) the same way, and one of RGBA8
// sub-pixel pages (TextureFlags_LcdCoverage) LCD glyphs - with grayscale coverage beside them as R = G = B = A, so
// shapes and outlines stay in the same page and draw call as the text.
//
// Shelf packing into square pages. When `maxPages` pages are full, the frame still gets overflow pages - a glyph drawn
// earlier in the frame is never overwritten while the frame is being built - and the next BeginFrame starts over: the
// pages beyond `maxPages` go away, the others are rewound and the cache is cleared, so glyphs are rasterized again as
// they are drawn. A long session with ever new sizes stays within bounded memory.
//
// Threading: any thread (one lock; lookups happen only where a text's placed glyphs are not reused). One filling of the
// pages is a *generation*. A lookup made inside a thread batch (esia/core/lease.hpp) pins the generation it returns
// slots from, so that its pages are neither rewound nor destroyed while lists drawn from them may still be rendered.
// BeginFrame, on the thread whose batch starts, starts over in place when nothing pins the current generation - always
// the case with one thread, which keeps exactly the behaviour above - and otherwise freezes it and starts a new one on
// new pages; a frozen generation goes when its last pin does. A thread's pin of the current generation stays from one
// of its batches to the next while nothing starts the atlas over (PinOwner::KeepPin): no lock in a frame that adds no
// glyph.
#pragma once
#include "esia/core/lease.hpp"
#include "esia/core/texture.hpp"
#include "esia/text/glyph_raster.hpp"
#include <atomic>
#include <memory>
#include <unordered_map>

namespace esia::text
{
    struct GlyphSlot
    {
        TextureId page = 0;   // 0 = no ink, nothing to draw
        Vec2 uv0, uv1;
        int left = 0, top = 0, width = 0, height = 0;   // the bitmap, in pixels from the integer pen position
        Rect ink;             // outline bounds in pixels from the pen position (optical centering of icons)
        bool color = false;   // an RGBA8 color page: the glyph has its own colors (drawn white, with the text's alpha)
        float quadUv[2] = {0.0f, 0.0f};   // uv0 / uv1 as a QuadInstance carries them (QuadInstance::PackUv), packed once
    };

    struct GlyphAtlasDesc
    {
        int pageSize = 2048;
        int maxPages = 4;   // before the atlas starts over
        int padding = 1;    // empty texels right of and below every glyph
        TextureFormat format = TextureFormat::Alpha8;   // RGBA8: color glyphs (GlyphBitmap::channels 4)
        std::uint32_t flags = TextureFlags_None;        // with RGBA8: TextureFlags_LcdCoverage (sub-pixel pages) or
                                                        // TextureFlags_DistanceField (MTSDF pages)
    };

    class ESIA_API GlyphAtlas
    {
    public:
        explicit GlyphAtlas(TextureRegistry& textures, const GlyphAtlasDesc& desc = {});
        ~GlyphAtlas();   // destroys its pages (generations still pinned elsewhere free themselves when unpinned)
        GlyphAtlas(const GlyphAtlas&) = delete;
        GlyphAtlas& operator=(const GlyphAtlas&) = delete;

        // At the calling thread's batch start, before drawing: starts over if the last frame needed overflow pages or
        // StartOver asked for it.
        void BeginFrame();
        // Every glyph goes at the next BeginFrame (what is cached was rasterized another way): the pages are refilled.
        void StartOver();
        // Pages of another kind from now on (grayscale <-> sub-pixel): the pages and every glyph go at once (pinned
        // pages: when unpinned).
        void Reformat(TextureFormat format, std::uint32_t flags);
        bool Lcd() const;
        bool DistanceField() const;

        // A slot stays valid while its generation is current and, inside a batch, while the batch or its lease pins it.
        const GlyphSlot* Find(std::uint64_t key) const;
        // Packs `bitmap` into a page and caches it under `key`. Null when it cannot fit into an empty page (a glyph
        // larger than the page) or is of another kind (a color glyph for a coverage atlas ...); sub-pixel pages take
        // 8-bit coverage too, as gray. A glyph another thread added meanwhile under the same key is returned instead.
        const GlyphSlot* Add(std::uint64_t key, const GlyphBitmap& bitmap, const Rect& ink);

        // Pins the current generation in the calling thread's batch when it is still `generation` (Resets()): what a
        // thread keeps of the slots it found (a front cache) is then valid for its batch. False: it is not any more.
        // `held`: the caller's note of the generation it pinned (null at first, and again whenever Resets() changes) -
        // a pin the thread holds already (kept from its last batch) is found through it without the lock.
        bool PinIfCurrent(int generation, const void*& held) const;

        std::size_t GlyphCount() const;
        int PageCount() const;
        int Resets() const { return resets_.load(std::memory_order_acquire); }   // how many times the atlas started over
        int LiveGenerations() const;   // the current one and the frozen ones still pinned (diagnostics, tests)

    private:
        struct Shared;
        struct Generation;

        bool Pack(Generation& g, int w, int h, int& page, int& x, int& y);
        void Pin(Generation& g) const;
        void Switch(TextureFormat format, std::uint32_t flags);   // under the lock

        TextureRegistry& textures_;
        GlyphAtlasDesc desc_;
        std::shared_ptr<Shared> shared_;   // the lock and what generations need of the atlas (they may outlive it)
        Generation* current_ = nullptr;
        std::vector<std::uint8_t> cell_;   // upload scratch: the glyph with its padding cleared
        std::atomic<int> resets_{0};
        std::atomic<std::uint32_t> kind_;  // the current generation's format (low byte) and flags (above)
    };
}
