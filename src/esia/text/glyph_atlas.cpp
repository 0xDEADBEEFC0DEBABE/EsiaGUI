// Esia - glyph atlas (include/esia/text/glyph_atlas.hpp).
#include "esia/text/glyph_atlas.hpp"
#include "esia/core/draw_list.hpp"
#include <algorithm>
#include <cstring>
#include <mutex>

namespace esia::text
{
    // What the generations share with their atlas: the lock, and whether the atlas is still there. A generation pinned
    // by a lease or another thread's batch may outlive its atlas (a text system destroyed while a thread still holds
    // its last frame): it then frees itself when its last pin goes.
    struct GlyphAtlas::Shared
    {
        std::mutex mutex;
        TextureRegistry* textures = nullptr;
        bool alive = true;
        std::vector<Generation*> frozen;   // switched away from, still pinned (each leaves with its last pin)
        // the next BeginFrame starts over: the last frame needed overflow pages, or StartOver asked (set and read
        // without the lock too: BeginFrame's check, KeepPin)
        std::atomic<bool> overflow{false};
        std::atomic<bool> startOver{false};
    };

    struct GlyphAtlas::Generation final : PinOwner
    {
        struct Page
        {
            TextureId texture = 0;
            int shelfX = 0, shelfY = 0, shelfH = 0;
        };

        std::shared_ptr<Shared> shared;
        std::vector<Page> pages;
        std::unordered_map<std::uint64_t, GlyphSlot, IntHash> glyphs;
        int pins = 0;                      // under shared->mutex
        std::atomic<bool> frozen{false};   // switched away from: nothing goes in any more, it goes with its last pin
        TextureFormat format = TextureFormat::Alpha8;
        std::uint32_t flags = TextureFlags_None;

        void DestroyPages()
        {
            if (shared->textures)
                for (const Page& p : pages)
                    shared->textures->Destroy(p.texture);
            pages.clear();
        }

        // A thread's pin stays into its next batch while this is the current generation and nothing will start it over
        // at that batch's start (then the pin goes, and the start-over is done in place when nothing else pins it)
        bool KeepPin(void*) override
        {
            return !frozen.load(std::memory_order_acquire) && !shared->overflow.load(std::memory_order_relaxed) &&
                   !shared->startOver.load(std::memory_order_relaxed);
        }

        void Repin(void*) override
        {
            std::lock_guard<std::mutex> lock(shared->mutex);
            ++pins;
        }

        void Unpin(void*) override
        {
            std::unique_lock<std::mutex> lock(shared->mutex);
            if (--pins > 0 || !frozen.load(std::memory_order_relaxed))
                return;
            // the last pin of a frozen generation (or of one whose atlas is gone): its pages and slots go
            if (shared->alive)
            {
                DestroyPages();
                auto& list = shared->frozen;
                list.erase(std::remove(list.begin(), list.end(), this), list.end());
            }
            const std::shared_ptr<Shared> keep = shared;   // the lock outlives this
            lock.unlock();
            delete this;
        }
    };

    namespace
    {
        constexpr std::uint32_t Kind(TextureFormat format, std::uint32_t flags) { return (std::uint32_t)format | (flags << 8); }
    }

    // (not make_shared: its control block compares type_info, which MinGW's libstdc++ then defines twice)
    GlyphAtlas::GlyphAtlas(TextureRegistry& textures, const GlyphAtlasDesc& desc)
        : textures_(textures), desc_(desc), shared_(new Shared()), kind_(Kind(desc.format, desc.flags))
    {
        shared_->textures = &textures_;
        current_ = new Generation();
        current_->shared = shared_;
        current_->format = desc.format;
        current_->flags = desc.flags;
    }

    GlyphAtlas::~GlyphAtlas()
    {
        std::lock_guard<std::mutex> lock(shared_->mutex);
        // every page goes now (the registry outlives the atlas); generations still pinned free themselves when unpinned
        std::vector<Generation*> all = shared_->frozen;
        all.push_back(current_);
        for (Generation* g : all)
        {
            g->DestroyPages();
            g->glyphs.clear();
            g->frozen.store(true, std::memory_order_release);
            if (g->pins == 0)
                delete g;
        }
        shared_->frozen.clear();
        current_ = nullptr;
        shared_->alive = false;
        shared_->textures = nullptr;
    }

    bool GlyphAtlas::Lcd() const
    {
        const std::uint32_t k = kind_.load(std::memory_order_relaxed);
        return (TextureFormat)(k & 0xFFu) == TextureFormat::RGBA8 && ((k >> 8) & TextureFlags_LcdCoverage) != 0;
    }

    bool GlyphAtlas::DistanceField() const
    {
        const std::uint32_t k = kind_.load(std::memory_order_relaxed);
        return (TextureFormat)(k & 0xFFu) == TextureFormat::RGBA8 && ((k >> 8) & TextureFlags_DistanceField) != 0;
    }

    void GlyphAtlas::Switch(TextureFormat format, std::uint32_t flags)
    {
        // Nothing pins the current generation (one thread: always): it starts over in place, as the atlas always did.
        // Else it is frozen with its pages and a new one starts on new pages.
        Generation& g = *current_;
        if (g.pins == 0)
        {
            g.glyphs.clear();
            if (format != g.format || flags != g.flags)
                g.DestroyPages();   // pages of another kind
            else
            {
                // the pages beyond maxPages were the last frame's overflow; the others are refilled from the top
                for (std::size_t i = (std::size_t)desc_.maxPages; i < g.pages.size(); ++i)
                    textures_.Destroy(g.pages[i].texture);
                if (g.pages.size() > (std::size_t)desc_.maxPages)
                    g.pages.resize((std::size_t)desc_.maxPages);
                for (Generation::Page& p : g.pages)
                    p.shelfX = p.shelfY = p.shelfH = 0;
            }
        }
        else
        {
            g.frozen.store(true, std::memory_order_release);
            shared_->frozen.push_back(&g);
            current_ = new Generation();
            current_->shared = shared_;
        }
        current_->format = format;
        current_->flags = flags;
        desc_.format = format;
        desc_.flags = flags;
        kind_.store(Kind(format, flags), std::memory_order_relaxed);
        shared_->overflow.store(false, std::memory_order_relaxed);
        resets_.fetch_add(1, std::memory_order_release);
    }

    void GlyphAtlas::StartOver() { shared_->startOver.store(true, std::memory_order_relaxed); }

    void GlyphAtlas::Reformat(TextureFormat format, std::uint32_t flags)
    {
        std::lock_guard<std::mutex> lock(shared_->mutex);
        if (format == desc_.format && flags == desc_.flags)
            return;
        Switch(format, flags);
    }

    void GlyphAtlas::BeginFrame()
    {
        // most frames: nothing to start over, no lock (read again under it)
        Shared& s = *shared_;
        if (!s.overflow.load(std::memory_order_relaxed) && !s.startOver.load(std::memory_order_relaxed))
            return;
        std::lock_guard<std::mutex> lock(s.mutex);
        const bool startOver = s.startOver.exchange(false, std::memory_order_relaxed);
        if (!s.overflow.load(std::memory_order_relaxed) && !startOver)
            return;
        Switch(desc_.format, desc_.flags);
    }

    void GlyphAtlas::Pin(Generation& g) const { g.pins += PinInThreadBatch(&g, nullptr); }

    const GlyphSlot* GlyphAtlas::Find(std::uint64_t key) const
    {
        std::lock_guard<std::mutex> lock(shared_->mutex);
        Generation& g = *current_;
        const auto it = g.glyphs.find(key);
        if (it == g.glyphs.end())
            return nullptr;
        Pin(g);
        return &it->second;
    }

    bool GlyphAtlas::Pack(Generation& g, int w, int h, int& page, int& x, int& y)
    {
        if (w > desc_.pageSize || h > desc_.pageSize)
            return false;
        for (int i = 0; i < (int)g.pages.size(); ++i)
        {
            Generation::Page& p = g.pages[i];
            if (p.shelfX + w > desc_.pageSize)
            {
                p.shelfY += p.shelfH;   // the shelf is full: open the next one below it
                p.shelfX = 0;
                p.shelfH = 0;
            }
            if (p.shelfY + h <= desc_.pageSize)
            {
                page = i;
                x = p.shelfX;
                y = p.shelfY;
                p.shelfX += w;
                p.shelfH = std::max(p.shelfH, h);
                return true;
            }
        }
        TextureInfo info;
        info.format = g.format;
        info.width = info.height = desc_.pageSize;
        info.flags = g.flags;
        Generation::Page p;
        p.texture = textures_.Create(info);
        if (!p.texture)
            return false;
        if ((int)g.pages.size() >= desc_.maxPages)
            shared_->overflow.store(true, std::memory_order_relaxed);   // keep this frame's glyphs intact; start over at the next BeginFrame
        p.shelfX = w;
        p.shelfH = h;
        g.pages.push_back(p);
        page = (int)g.pages.size() - 1;
        x = y = 0;
        return true;
    }

    const GlyphSlot* GlyphAtlas::Add(std::uint64_t key, const GlyphBitmap& bitmap, const Rect& ink)
    {
        std::lock_guard<std::mutex> lock(shared_->mutex);
        Generation& g = *current_;
        if (const auto it = g.glyphs.find(key); it != g.glyphs.end())
        {
            Pin(g);   // another thread added it since this one missed it
            return &it->second;
        }
        GlyphSlot slot;
        slot.left = bitmap.left;
        slot.top = bitmap.top;
        slot.width = bitmap.width;
        slot.height = bitmap.height;
        slot.ink = ink;
        const bool lcd = g.format == TextureFormat::RGBA8 && (g.flags & TextureFlags_LcdCoverage) != 0;
        const bool sdf = g.format == TextureFormat::RGBA8 && (g.flags & TextureFlags_DistanceField) != 0;
        slot.color = g.format == TextureFormat::RGBA8 && !lcd && !sdf;
        if (bitmap.width > 0 && bitmap.height > 0)
        {
            const std::size_t bpp = (std::size_t)BytesPerPixel(g.format);
            // what each page takes: its own kind, and sub-pixel pages 8-bit coverage too (as gray)
            const bool gray = lcd && bitmap.channels == 1;
            const std::size_t in = gray ? 1 : bpp;
            if (bitmap.lcd != (lcd && !gray) || bitmap.sdf != sdf || (std::size_t)bitmap.channels != in ||
                bitmap.pixels.size() < (std::size_t)bitmap.width * bitmap.height * in)
                return nullptr;   // a coverage bitmap for a color atlas, a sub-pixel one for a grayscale atlas ...
            const int cw = bitmap.width + desc_.padding, ch = bitmap.height + desc_.padding;
            int page = 0, x = 0, y = 0;
            if (!Pack(g, cw, ch, page, x, y))
                return nullptr;
            // the whole cell goes up, padding cleared: after a restart the texels next to a glyph may hold an old one
            cell_.assign((std::size_t)cw * ch * bpp, 0);
            for (int row = 0; row < bitmap.height; ++row)
            {
                std::uint8_t* dst = cell_.data() + (std::size_t)row * cw * bpp;
                const std::uint8_t* src = bitmap.pixels.data() + (std::size_t)row * bitmap.width * in;
                if (gray)
                    for (int col = 0; col < bitmap.width; ++col)
                        std::memset(dst + (std::size_t)col * 4, src[col], 4);   // R = G = B = A: gray in a sub-pixel page
                else
                    std::memcpy(dst, src, (std::size_t)bitmap.width * bpp);
            }
            slot.page = g.pages[page].texture;
            textures_.Update(slot.page, x, y, cw, ch, cell_.data());
            const float inv = 1.0f / (float)desc_.pageSize;
            slot.uv0 = Vec2((float)x * inv, (float)y * inv);
            slot.uv1 = Vec2((float)(x + bitmap.width) * inv, (float)(y + bitmap.height) * inv);
            QuadInstance::PackUv(slot.uv0, slot.uv1, slot.quadUv);
        }
        Pin(g);
        return &g.glyphs.insert_or_assign(key, slot).first->second;
    }

    bool GlyphAtlas::PinIfCurrent(int generation, const void*& held) const
    {
        // The generation the caller noted, pinned by this thread and still current (a pinned generation is frozen, never
        // started over in place, so Resets() still being `generation` means it is the current one): nothing to do.
        if (held && ThreadBatchHolds(static_cast<const Generation*>(held), nullptr) && resets_.load(std::memory_order_acquire) == generation)
            return true;
        std::lock_guard<std::mutex> lock(shared_->mutex);
        if (resets_.load(std::memory_order_relaxed) != generation)
            return false;
        Pin(*current_);
        held = current_;
        return true;
    }

    std::size_t GlyphAtlas::GlyphCount() const
    {
        std::lock_guard<std::mutex> lock(shared_->mutex);
        return current_->glyphs.size();
    }

    int GlyphAtlas::PageCount() const
    {
        std::lock_guard<std::mutex> lock(shared_->mutex);
        return (int)current_->pages.size();
    }

    int GlyphAtlas::LiveGenerations() const
    {
        std::lock_guard<std::mutex> lock(shared_->mutex);
        return 1 + (int)shared_->frozen.size();
    }
}
