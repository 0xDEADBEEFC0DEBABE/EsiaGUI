// Esia - drawing from any thread under stress (docs/THREADING.md): randomized schedules of every path that crosses
// threads, for the races and lifetimes the step-by-step tests (test_threads.cpp) cannot schedule:
//   * a small glyph atlas hammered while it starts over and changes kind, its texels checked against a copy of every
//     upload (what a renderer sees) for as long as a lease or a pin collector holds them;
//   * thread batches, leases and pin collectors while threads come and go;
//   * the text system's every call from many threads at once, while the rendering, the fonts and the fallbacks change;
//   * the DrawQueue under producers of every kind, and a queue destroyed while its threads run on;
//   * lists that stay up, whose pixels must not change while all of that goes on (a GPU device: skipped without one).
// Run under ThreadSanitizer, AddressSanitizer and UBSan as well (docs/CI.md).
//
// ESIA_STRESS_SECONDS: how long each test runs (default 1); ESIA_STRESS_SEED: the seed of its random choices (default
// from the clock, printed: the choices are replayed by it, the threads' schedule is not).
#include "esia_test.hpp"

#include "esia/core/lease.hpp"
#include "esia/core/texture.hpp"
#include "esia/render/draw_queue.hpp"
#include "esia/render/renderer.hpp"
#include "esia/rhi/backend_registry.hpp"
#include "esia/svg/svg.hpp"
#include "esia/text/freetype.hpp"
#include "esia/text/glyph_atlas.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

using namespace esia;

#define ESIA_STRESS_STR2(x) #x
#define ESIA_STRESS_STR(x) ESIA_STRESS_STR2(x)
// a check on any thread (ESIA_CHECK is the main thread's): counted, reported by the test on the main thread
#define STRESS_CHECK(failures, cond)                                            \
    do                                                                          \
    {                                                                           \
        if (!(cond))                                                            \
            (failures).Add("line " ESIA_STRESS_STR(__LINE__) ": " #cond);       \
    } while (0)

namespace
{
    const std::string kFonts = ESIA_TEST_FONT_DIR;
    using Clock = std::chrono::steady_clock;

    double Seconds()
    {
        const char* s = std::getenv("ESIA_STRESS_SECONDS");
        const double v = s ? std::atof(s) : 0.0;
        return v > 0.0 ? v : 1.0;
    }

    std::uint64_t Seed()
    {
        static const std::uint64_t seed = [] {
            const char* s = std::getenv("ESIA_STRESS_SEED");
            const std::uint64_t v = s && *s ? std::strtoull(s, nullptr, 10) : (std::uint64_t)Clock::now().time_since_epoch().count();
            std::printf("  ESIA_STRESS_SEED=%llu ESIA_STRESS_SECONDS=%g\n", (unsigned long long)v, Seconds());
            return v;
        }();
        return seed;
    }

    // xorshift64: one per thread
    struct Rng
    {
        std::uint64_t s;
        explicit Rng(std::uint64_t seed) : s(seed * 0x9E3779B97F4A7C15ull | 1u) {}
        std::uint32_t Next()
        {
            s ^= s << 13;
            s ^= s >> 7;
            s ^= s << 17;
            return (std::uint32_t)(s >> 32);
        }
        int Below(int n) { return n > 0 ? (int)(Next() % (std::uint32_t)n) : 0; }
        bool Chance(int percent) { return Below(100) < percent; }
        float Range(float a, float b) { return a + (b - a) * (float)(Next() & 0xFFFFFFu) / 16777216.0f; }
    };

    struct Deadline
    {
        Clock::time_point end;
        explicit Deadline(double seconds) : end(Clock::now() + std::chrono::microseconds((long long)(seconds * 1e6))) {}
        bool Passed() const { return Clock::now() >= end; }
    };

    struct Failures
    {
        std::atomic<int> count{0};
        std::mutex mutex;
        std::vector<std::string> first;

        void Add(const std::string& what)
        {
            if (++count <= 8)
            {
                std::lock_guard<std::mutex> lock(mutex);
                first.push_back(what);
            }
        }

        // (the main thread, once the others joined)
        bool None()
        {
            for (const std::string& s : first)
                std::printf("  failed: %s\n", s.c_str());
            if (count.load() > 8)
                std::printf("  ... %d failures in all\n", count.load());
            return count.load() == 0;
        }
    };

    std::string Words(Rng& rng)
    {
        static const char* const kWords[] = {"Esia", "liquid", "glass", "HP", "120", "km/h", "Speed", "\xE6\xB6\xB2\xE6\x80\x81",
                                             "The quick brown fox", "jumps", "over", "-42.5", "%", "Wg", "fi", "AVA", "\xE6\xB6\xB2"};
        std::string s;
        for (int i = 0, n = 1 + rng.Below(4); i < n; ++i)
        {
            if (i)
                s += ' ';
            s += kWords[rng.Below((int)(sizeof kWords / sizeof kWords[0]))];
            if (rng.Chance(30))
                s += std::to_string(rng.Below(100000));
        }
        return s;
    }

    text::TextRendering SomeRendering(Rng& rng)
    {
        static const char* const kSpecs[] = {"design", "light", "crisp", "cleartype", "cleartype,subpixel=bgr,lcd-filter=light",
                                             "light,distance-field=24", "hinting=auto,stem-darkening=1", "hinting=full,interpreter=35"};
        text::TextRendering r;
        (void)text::ParseTextRendering(kSpecs[rng.Below((int)(sizeof kSpecs / sizeof kSpecs[0]))], r);
        return r;
    }

    // A text system on small pages (its atlases start over every few frames) with Latin, a second Latin and a Chinese
    // face (the fallback)
    struct SmallText
    {
        TextureRegistry textures;
        std::unique_ptr<text::TextSystem> system;
        text::FontId fonts[3] = {};

        SmallText()
        {
            text::FreeTypeDesc desc;
            desc.atlasPageSize = 256;
            desc.atlasMaxPages = 1;
            desc.fieldThreads = 2;
            system = text::CreateFreeTypeTextSystem(textures, desc);
            if (!system)
                return;
            fonts[0] = system->AddFontFile((kFonts + "/DroidSans.ttf").c_str());
            fonts[1] = system->AddFontFile((kFonts + "/Karla-Regular.ttf").c_str());
            fonts[2] = system->AddFontFile((kFonts + "/NotoSansSC-Subset.otf").c_str());
            system->AddFallback(fonts[2]);
        }
        bool Ok() const { return system && fonts[0] && fonts[1] && fonts[2]; }
        text::FontRef Font(Rng& rng) { return text::FontRef{fonts[rng.Below(3)], rng.Range(6.0f, 64.0f)}; }
    };

    // Some text in a list of the calling thread's frame: every kind of text call
    void SomeText(Painter& p, text::TextSystem& ts, SmallText& t, Rng& rng, Failures& failures, int count)
    {
        for (int i = 0; i < count; ++i)
        {
            const text::FontRef font = t.Font(rng);
            const std::string s = Words(rng);
            const Vec2 at(rng.Range(0.0f, 600.0f), rng.Range(0.0f, 440.0f));
            const Color c(rng.Range(0.0f, 1.0f), rng.Range(0.0f, 1.0f), rng.Range(0.0f, 1.0f), 1.0f);
            switch (rng.Below(8))
            {
            case 0:
                p.Text(at, font, c, s);
                break;
            case 1:
                p.Text(at, font, c, s, rng.Range(16.0f, 300.0f));   // wrapped
                break;
            case 2:
                p.Text(at, font, Style().Fill(c).Stroke(rng.Range(0.5f, 2.0f), Color(0, 0, 0, 1), 1.0f), s);   // distance fields
                break;
            case 3:
                p.Icon(at, font, rng.Chance(50) ? (char32_t)('A' + rng.Below(26)) : U'\x6DB2', c);
                break;
            case 4:
            {
                const Vec2 size = p.MeasureText(font, s, rng.Range(0.0f, 200.0f));
                STRESS_CHECK(failures, size.x >= 0.0f && size.y > 0.0f);
                break;
            }
            case 5:
            {
                std::vector<text::CaretStop> stops;
                ts.CaretStops(font, s, stops);
                for (std::size_t k = 1; k < stops.size(); ++k)
                    STRESS_CHECK(failures, stops[k].offset >= stops[k - 1].offset);
                STRESS_CHECK(failures, stops.empty() || stops.back().offset <= s.size());
                break;
            }
            case 6:
                p.TextBox(esia::Rect(at, at + Vec2(rng.Range(10.0f, 200.0f), 30.0f)), Vec2(0.5f, 0.5f), font, c, s, text::TextFlags_Ellipsis);
                break;
            default:
                p.Rect(esia::Rect(at, at + Vec2(rng.Range(4.0f, 120.0f), rng.Range(4.0f, 60.0f))), Style().Radius(rng.Range(0.0f, 16.0f)).Fill(c));
                break;
            }
        }
    }

    // ------------------------------------------------------------------ the atlas's texels, as a renderer sees them
    // A copy of a registry's textures made from its changes in their order - what a renderer uploads
    struct Mirror
    {
        struct Texture
        {
            TextureInfo info;
            std::vector<std::uint8_t> pixels;
        };
        std::unordered_map<TextureId, Texture> live;
        std::vector<TextureChange> changes;
        int unknown = 0;   // updates of textures it never saw created: none

        void Apply(TextureRegistry& registry)
        {
            registry.TakeChanges(changes);
            for (TextureChange& c : changes)
            {
                if (c.kind == TextureChange::Kind::Create)
                {
                    Texture& t = live[c.id];
                    t.info = c.info;
                    const std::size_t size = (std::size_t)c.info.width * (std::size_t)c.info.height * (std::size_t)BytesPerPixel(c.info.format);
                    if (c.pixels.size() == size)
                        t.pixels = std::move(c.pixels);
                    else
                        t.pixels.assign(size, 0);
                }
                else if (c.kind == TextureChange::Kind::Update)
                {
                    const auto it = live.find(c.id);
                    if (it == live.end())
                    {
                        ++unknown;
                        continue;
                    }
                    Texture& t = it->second;
                    const std::size_t bpp = (std::size_t)BytesPerPixel(t.info.format), row = (std::size_t)c.width * bpp;
                    for (int y = 0; y < c.height; ++y)
                    {
                        std::uint8_t* dst = t.pixels.data() + ((std::size_t)(c.y + y) * (std::size_t)t.info.width + (std::size_t)c.x) * bpp;
                        if (c.pixels.empty())
                            std::memset(dst, 0, row);
                        else
                            std::memcpy(dst, c.pixels.data() + row * (std::size_t)y, row);
                    }
                }
                else
                    live.erase(c.id);
            }
            changes.clear();
        }
    };

    // the atlas test's glyphs: key k is a square of side Side(k) filled with Value(k)
    int Side(std::uint64_t k) { return 3 + (int)(k % 11u); }
    std::uint8_t Value(std::uint64_t k) { return (std::uint8_t)(1u + (k * 37u) % 254u); }
    text::GlyphBitmap Glyph(std::uint64_t k)
    {
        text::GlyphBitmap b;
        b.width = b.height = Side(k);
        b.channels = 1;
        b.pixels.assign((std::size_t)b.width * (std::size_t)b.height, Value(k));
        return b;
    }

    struct Quad
    {
        std::uint64_t key;
        TextureId page;
        Vec2 uv0;
        int width, height;
    };

    // Whether the copy shows the glyph where a quad samples it: every texel of its rectangle its value (every channel of
    // a sub-pixel page: gray stored as R = G = B = A)
    bool Shows(const Mirror& m, const Quad& q, int pageSize)
    {
        const auto it = m.live.find(q.page);
        if (it == m.live.end())
            return false;   // the page went
        const Mirror::Texture& t = it->second;
        const int bpp = BytesPerPixel(t.info.format);
        const int x0 = (int)std::lround(q.uv0.x * (float)pageSize), y0 = (int)std::lround(q.uv0.y * (float)pageSize);
        if (x0 < 0 || y0 < 0 || x0 + q.width > t.info.width || y0 + q.height > t.info.height)
            return false;
        for (int y = 0; y < q.height; ++y)
            for (int x = 0; x < q.width; ++x)
                for (int c = 0; c < bpp; ++c)
                    if (t.pixels[((std::size_t)(y0 + y) * (std::size_t)t.info.width + (std::size_t)(x0 + x)) * (std::size_t)bpp + (std::size_t)c] != Value(q.key))
                        return false;
        return true;
    }

    // ------------------------------------------------------------------ rendering
    bool GpuDevice(rhi::HeadlessDevice& out, int w, int h)
    {
        rhi::RegisterBuiltinBackends();
        for (const char* name : {"d3d11", "metal", "vulkan", "opengl", "d3d12"})
            if (const rhi::BackendInfo* info = rhi::FindBackend(name))
            {
                rhi::HeadlessDesc hd;
                hd.width = w;
                hd.height = h;
                std::string error;
                out = info->createHeadless(hd, error);
                if (out.device && out.device->GetCaps().readback)
                    return true;
            }
        return false;
    }

    rhi::HeadlessDevice NullDevice()
    {
        rhi::RegisterBuiltinBackends();
        std::string error;
        return rhi::FindBackend("null")->createHeadless(rhi::HeadlessDesc{}, error);
    }

    std::vector<std::uint8_t> RenderAlone(render::Renderer& r, rhi::HeadlessDevice& h, TextureRegistry& textures, const DrawList& list, int w, int hgt)
    {
        DrawList background;
        background.Reset(esia::Rect(0, 0, (float)w, (float)hgt));
        Painter(background).FillRect(esia::Rect(0, 0, (float)w, (float)hgt), Color(0, 0, 0, 1));
        DrawData dd;
        dd.lists.push_back(&background);
        dd.lists.push_back(&list);
        dd.displaySize = Vec2((float)w, (float)hgt);
        std::vector<std::uint8_t> px;
        if (!r.Render(dd, &textures, h.target) || !h.device->ReadPixels(h.target, rhi::IRect{0, 0, w, hgt}, px))
            px.clear();
        return px;
    }
}

ESIA_TEST(ThreadStress, AtlasUnderEveryThread)
{
    // Threads add and find glyphs in one small atlas inside batches they keep or end, hand over with a lease, or draw in
    // with a pin collector open across batches; another switches its pages between grayscale and sub-pixel and reads
    // its counts; all of them start it over. What a lease or a collector holds must show its glyphs - in a copy of every
    // upload - until the render thread lets it go, and once everything is let go only the current generation is left.
    const std::uint64_t seed = Seed();
    TextureRegistry textures;
    text::GlyphAtlasDesc d;
    d.pageSize = 128;
    d.maxPages = 2;
    text::GlyphAtlas atlas(textures, d);
    constexpr int kKeys = 600, kThreads = 6;
    struct Handed
    {
        std::vector<Quad> quads;
        Lease lease;
    };
    std::mutex mutex;
    std::vector<Handed> handed;
    Failures failures;
    std::atomic<bool> stop{false};
    std::vector<std::thread> threads;
    for (int k = 0; k < kThreads; ++k)
        threads.emplace_back([&, k] {
            Rng rng(seed + 101u * (std::uint64_t)k);
            PinCollector collector;
            std::vector<Quad> collected;
            while (!stop.load(std::memory_order_relaxed))
            {
                BeginThreadBatch(rng.Chance(70));   // its current pins kept, as NewFrame keeps them
                atlas.BeginFrame();                 // ... and the start-over a batch start does
                std::vector<Quad> quads;
                for (int i = 0, n = 1 + rng.Below(48); i < n; ++i)
                {
                    const std::uint64_t key = (std::uint64_t)rng.Below(kKeys);
                    const text::GlyphSlot* s = rng.Chance(50) ? atlas.Find(key) : nullptr;
                    if (!s)
                        s = atlas.Add(key, Glyph(key), esia::Rect());
                    if (!s)
                        continue;
                    STRESS_CHECK(failures, s->width == Side(key) && s->height == Side(key) && s->page != 0);
                    const Quad q{key, s->page, s->uv0, s->width, s->height};
                    quads.push_back(q);
                    if (collector.IsOpen())
                        collected.push_back(q);
                }
                // a collector open across batches: what its list drew stays, whatever the batches do
                if (!collector.IsOpen() && rng.Chance(15))
                    collector.Open();
                else if (collector.IsOpen() && rng.Chance(25))
                {
                    Lease lease = collector.Close();
                    std::lock_guard<std::mutex> lock(mutex);
                    handed.push_back(Handed{std::move(collected), std::move(lease)});
                    collected.clear();
                }
                if (rng.Chance(50))
                {
                    Lease lease = EndThreadBatch();   // handed over: let go after the render thread looked
                    std::lock_guard<std::mutex> lock(mutex);
                    handed.push_back(Handed{std::move(quads), std::move(lease)});
                }
                if (rng.Chance(4))
                    atlas.StartOver();
                if (rng.Chance(10))
                    std::this_thread::yield();
            }
            if (collector.IsOpen())
            {
                Lease lease = collector.Close();
                std::lock_guard<std::mutex> lock(mutex);
                handed.push_back(Handed{std::move(collected), std::move(lease)});
            }
            if (rng.Chance(50))
                EndThreadBatch().Release();   // else it ends with its batch open: swept
        });
    threads.emplace_back([&] {
        // a rendering change switches the pages' kind; counts read meanwhile
        Rng rng(seed + 7777u);
        bool lcd = false;
        while (!stop.load(std::memory_order_relaxed))
        {
            std::this_thread::sleep_for(std::chrono::microseconds(200 + rng.Below(5000)));
            if (rng.Chance(40))
            {
                lcd = !lcd;
                atlas.Reformat(lcd ? TextureFormat::RGBA8 : TextureFormat::Alpha8, lcd ? TextureFlags_LcdCoverage : TextureFlags_None);
            }
            STRESS_CHECK(failures, atlas.LiveGenerations() >= 1 && atlas.PageCount() >= 0);
            (void)atlas.GlyphCount();
            (void)atlas.Lcd();
            if (rng.Chance(30))
                atlas.BeginFrame();
        }
    });
    Mirror mirror;
    int lists = 0, quads = 0;
    auto look = [&](std::vector<Handed>& take) {
        mirror.Apply(textures);   // (after taking them: their uploads were queued before they were handed)
        for (Handed& h : take)
        {
            for (const Quad& q : h.quads)
            {
                if (!Shows(mirror, q, d.pageSize))
                {
                    failures.Add("a held glyph's texels changed or its page went: key " + std::to_string(q.key));
                    break;
                }
                ++quads;
            }
            ++lists;
            h.lease.Release();   // rendered
        }
        take.clear();
    };
    const Deadline deadline(Seconds());
    while (!deadline.Passed())
    {
        std::vector<Handed> take;
        {
            std::lock_guard<std::mutex> lock(mutex);
            take.swap(handed);
        }
        if (take.empty())
            std::this_thread::yield();
        look(take);
    }
    stop = true;
    for (std::thread& t : threads)
        t.join();
    look(handed);
    SweepEndedThreads();   // the threads that ended with their batch open
    mirror.Apply(textures);
    std::printf("  %d lists, %d glyphs checked; %d generation(s), %d page(s), %d texture(s) left\n", lists, quads, atlas.LiveGenerations(),
                atlas.PageCount(), (int)textures.Count());
    ESIA_CHECK(failures.None());
    ESIA_CHECK(lists > 0 && quads > 0 && mirror.unknown == 0);
    ESIA_CHECK(atlas.LiveGenerations() == 1);                            // every frozen one went with its last pin
    ESIA_CHECK(textures.Count() == (std::size_t)atlas.PageCount());     // ... and its pages with it
}

ESIA_TEST(ThreadStress, ThreadsComeAndGo)
{
    // Waves of short-lived threads pin glyphs, open pin collectors, hand leases over or end with their batch open; the
    // main thread meanwhile sweeps the threads that ended, closes the collectors of threads done with them (running on,
    // ending or ended), lets the leases go and starts the atlas over. Tokens are never reused, a thread that ended is not
    // alive, and once everything is let go only the current generation is left.
    const std::uint64_t seed = Seed();
    TextureRegistry textures;
    text::GlyphAtlasDesc d;
    d.pageSize = 128;
    d.maxPages = 2;
    text::GlyphAtlas atlas(textures, d);
    struct Job
    {
        std::thread thread;
        PinCollector collector;           // opened by the thread (or not), closed by the main thread
        std::atomic<bool> done{false};    // the thread uses it no more
        std::uint64_t token = 0;          // (read after the join)
    };
    std::mutex mutex;
    std::vector<Lease> leases;
    std::vector<std::uint64_t> tokens;
    Rng rng(seed);
    int spawned = 0, notEnded = 0;
    const Deadline deadline(Seconds());
    while (!deadline.Passed())
    {
        std::vector<std::unique_ptr<Job>> wave;
        for (int i = 0, n = 4 + rng.Below(12); i < n; ++i)
        {
            wave.push_back(std::make_unique<Job>());
            Job* job = wave.back().get();
            const std::uint64_t s = seed + 7919u * (std::uint64_t)++spawned;
            job->thread = std::thread([&, job, s] {
                Rng r(s);
                job->token = CurrentThreadToken();
                BeginThreadBatch(r.Chance(50));
                for (int g = 0, m = 1 + r.Below(24); g < m; ++g)
                {
                    const std::uint64_t key = (std::uint64_t)r.Below(400);
                    if (!atlas.Find(key))
                        atlas.Add(key, Glyph(key), esia::Rect());
                    if (g == m / 2 && r.Chance(50))
                        job->collector.Open();
                }
                if (r.Chance(40))
                {
                    Lease lease = EndThreadBatch();
                    std::lock_guard<std::mutex> lock(mutex);
                    leases.push_back(std::move(lease));
                }
                if (r.Chance(30))
                    atlas.BeginFrame();
                job->done.store(true);
                // and it ends: with its batch open (swept) or not, its collector open (closed by the main thread) or not
            });
        }
        for (int round = 0; round < 3; ++round)
        {
            if (rng.Chance(50))
                SweepEndedThreads();
            for (std::unique_ptr<Job>& job : wave)
                if (job->done.load() && rng.Chance(50))
                    job->collector.Close().Release();
            std::vector<Lease> take;
            {
                std::lock_guard<std::mutex> lock(mutex);
                take.swap(leases);
            }
            take.clear();   // let go
            atlas.BeginFrame();
            ESIA_CHECK(ThreadAlive(CurrentThreadToken()));
            std::this_thread::yield();
        }
        for (std::unique_ptr<Job>& job : wave)
        {
            job->thread.join();
            tokens.push_back(job->token);
            notEnded += ThreadAlive(job->token) ? 1 : 0;
            job->collector.Close().Release();
        }
    }
    {
        std::lock_guard<std::mutex> lock(mutex);
        leases.clear();
    }
    SweepEndedThreads();
    std::sort(tokens.begin(), tokens.end());
    std::printf("  %d threads; %d generation(s), %d texture(s) left\n", spawned, atlas.LiveGenerations(), (int)textures.Count());
    ESIA_CHECK(spawned > 0 && notEnded == 0);
    ESIA_CHECK(std::adjacent_find(tokens.begin(), tokens.end()) == tokens.end());   // never reused
    ESIA_CHECK(atlas.LiveGenerations() == 1);
    ESIA_CHECK(textures.Count() == (std::size_t)atlas.PageCount());
}

ESIA_TEST(ThreadStress, TextSystemEveryCallAtOnce)
{
    // Threads draw text every way the text system has - plain, wrapped, outlined, with a material (distance fields),
    // icons, boxes, measured, caret stops, flat shapes (tiles) - at random sizes and densities, hand their lists over or
    // keep the frame contract, let their per-thread state go, end and are replaced; another thread changes the
    // rendering, adds fonts and fallbacks. The render thread renders what it is handed and draws its own. Small pages:
    // the atlases start over all the time. Once all is quiet no generation is left behind.
    const std::uint64_t seed = Seed();
    SmallText t;
    ESIA_CHECK(t.Ok());
    if (!t.Ok())
        return;
    text::TextSystem& ts = *t.system;
    rhi::HeadlessDevice device = NullDevice();
    render::Renderer renderer(*device.device);
    struct Handed
    {
        std::unique_ptr<DrawList> list;
        Lease lease;
    };
    std::mutex mutex;
    std::vector<Handed> handed;
    Failures failures;
    std::atomic<bool> stop{false};
    std::atomic<int> frames{0};
    struct Worker
    {
        std::thread thread;
        std::atomic<bool> done{false};
    };
    auto spawn = [&](std::uint64_t s) {
        auto w = std::make_unique<Worker>();
        Worker* self = w.get();
        w->thread = std::thread([&, self, s] {
            Rng rng(s);
            const int life = 5 + rng.Below(120);   // frames, then it ends (another takes its place)
            for (int f = 0; f < life && !stop.load(std::memory_order_relaxed); ++f)
            {
                static const float kDensity[] = {1.0f, 1.25f, 1.5f, 2.0f};
                ts.NewFrame({kDensity[rng.Below(4)], rng.Chance(50) ? (double)f / 60.0 : -1.0});
                auto list = std::make_unique<DrawList>();
                list->Reset(esia::Rect(0, 0, 640, 480));
                {
                    PainterEnv env;
                    env.text = &ts;
                    env.flat = rng.Chance(30);
                    env.quadShapes = rng.Chance(80);
                    Painter p(*list, env);
                    if (rng.Chance(25))
                        p.SetTextOutline(text::TextOutline{rng.Range(0.5f, 3.0f), Color(0, 0, 0, 1)});
                    SomeText(p, ts, t, rng, failures, 1 + rng.Below(14));
                }
                if (rng.Chance(50))
                {
                    Lease lease = EndThreadBatch();   // handed over
                    std::lock_guard<std::mutex> lock(mutex);
                    handed.push_back(Handed{std::move(list), std::move(lease)});
                }
                if (rng.Chance(3))
                    ts.ReleaseThread();
                ++frames;
            }
            self->done = true;
        });
        return w;
    };
    std::vector<std::unique_ptr<Worker>> workers;
    std::uint64_t next = 0;
    for (int k = 0; k < 5; ++k)
        workers.push_back(spawn(seed + ++next * 104729u));
    std::thread chaos([&] {
        Rng rng(seed + 99991u);
        int added = 0;
        while (!stop.load(std::memory_order_relaxed))
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(2 + rng.Below(25)));
            switch (rng.Below(4))
            {
            case 0:
                ts.SetRendering(SomeRendering(rng));
                break;
            case 1:
                if (added < 24)
                {
                    const text::FontId id = ts.AddFontFile((kFonts + (rng.Chance(50) ? "/Karla-Regular.ttf" : "/DroidSans.ttf")).c_str());
                    STRESS_CHECK(failures, id != 0);
                    if (id && rng.Chance(50))
                        ts.AddFallback(id);
                    ++added;
                }
                break;
            case 2:
                (void)ts.Rendering();
                break;
            default:
            {
                ts.NewFrame({1.0f, -1.0});
                DrawList l;
                l.Reset(esia::Rect(0, 0, 640, 480));
                PainterEnv env;
                env.text = &ts;
                Painter p(l, env);
                SomeText(p, ts, t, rng, failures, 3);
                break;
            }
            }
        }
    });
    Rng rng(seed);
    int rendered = 0, renderFailures = 0;
    auto render = [&](std::vector<Handed>& take) {
        for (Handed& h : take)
        {
            DrawData dd;
            dd.lists.push_back(h.list.get());
            dd.displaySize = Vec2(640, 480);
            renderFailures += renderer.Render(dd, &t.textures, device.target) ? 0 : 1;
            h.lease.Release();
            ++rendered;
        }
        take.clear();
    };
    const Deadline deadline(Seconds());
    while (!deadline.Passed())
    {
        for (std::unique_ptr<Worker>& w : workers)
            if (w->done.load())
            {
                w->thread.join();
                w = spawn(seed + ++next * 104729u);
            }
        std::vector<Handed> take;
        {
            std::lock_guard<std::mutex> lock(mutex);
            take.swap(handed);
        }
        render(take);
        // the render thread's own frame and text
        ts.NewFrame({1.0f, -1.0});
        DrawList own;
        own.Reset(esia::Rect(0, 0, 640, 480));
        {
            PainterEnv env;
            env.text = &ts;
            Painter p(own, env);
            SomeText(p, ts, t, rng, failures, 4);
        }
        DrawData dd;
        dd.lists.push_back(&own);
        dd.displaySize = Vec2(640, 480);
        renderFailures += renderer.Render(dd, &t.textures, device.target) ? 0 : 1;
    }
    stop = true;
    for (std::unique_ptr<Worker>& w : workers)
        w->thread.join();
    chaos.join();
    render(handed);
    // quiet: the threads that ended swept, a few frames of the render thread's own - every frozen generation gone
    SweepEndedThreads();
    for (int i = 0; i < 3; ++i)
        ts.NewFrame({1.0f, -1.0});
    std::printf("  %d frames drawn on threads, %d lists rendered, %d worker threads in all; %d texture(s) left\n", frames.load(), rendered,
                (int)next, (int)t.textures.Count());
    ESIA_CHECK(failures.None());
    ESIA_CHECK(frames.load() > 0 && rendered > 0 && renderFailures == 0);
    ESIA_CHECK(t.textures.Count() <= 8);   // the three atlases' current pages: no generation left behind
}

ESIA_TEST(ThreadStress, DrawQueueChaos)
{
    // Producers of every kind draw through the queues while the render thread composes them, renders, draws its own
    // through them and changes a queue's frame: committing, automatic, discarding, clearing, releasing themselves,
    // changing their order, drawing into eight queues at once, ending in the middle of a batch (replaced), text-heavy;
    // one queue takes old drawings down (maxAge), one is composed below. Every list a committing producer publishes is
    // whole.
    const std::uint64_t seed = Seed();
    SmallText t;
    ESIA_CHECK(t.Ok());
    if (!t.Ok())
        return;
    text::TextSystem* ts = t.system.get();
    const text::FontRef font{t.fonts[0], 13.0f};
    rhi::HeadlessDevice device = NullDevice();
    render::Renderer renderer(*device.device);
    DrawQueue a({ts, font}), b({ts, font});
    DrawQueueDesc agedDesc{ts, font};
    agedDesc.maxAge = 0.02;
    DrawQueue aged(agedDesc);
    std::vector<std::unique_ptr<DrawQueue>> more;
    for (int q = 0; q < 6; ++q)
        more.push_back(std::make_unique<DrawQueue>(DrawQueueDesc{ts, font}));
    enum Kind
    {
        Committer,
        Automatic,
        Discarder,
        Clearer,
        Releaser,
        Orderer,
        Wide,
        Quitter,
        TextHeavy,
        kKinds
    };
    constexpr int kProducers = 14, kRects = 12;
    auto row = [](int id) { return (float)id * 16.0f; };
    Failures failures;
    std::atomic<bool> stop{false};
    struct Producer
    {
        std::thread thread;
        std::atomic<bool> done{false};
    };
    auto spawn = [&](int id, std::uint64_t s) {
        auto p = std::make_unique<Producer>();
        Producer* self = p.get();
        p->thread = std::thread([&, self, id, s] {
            Rng rng(s);
            const Kind kind = (Kind)(id % kKinds);
            const bool commits = kind == Committer || kind == Discarder || kind == Clearer || kind == Orderer || kind == Wide || kind == TextHeavy;
            if (commits)
                a.Commit();
            for (int tick = 0; !stop.load(std::memory_order_relaxed); ++tick)
            {
                if (kind == Orderer)
                {
                    a.SetOrder(rng.Below(5) - 2);
                    STRESS_CHECK(failures, a.Threads() >= 0);   // (any thread may ask)
                    if (rng.Chance(5))
                        b.SetFrame(DrawQueueFrame{esia::Rect(0, 0, 640, 480), 1.0f, -1.0});
                }
                // the rows first (the render thread knows a list by its first quad), then text below them
                for (int i = 0; i < kRects; ++i)
                {
                    const Vec2 at((float)i * 12.0f, row(id));
                    a.AddRectFilled(at, at + Vec2(10, 10), Col32(255, (std::uint8_t)(id * 16), 60));
                }
                for (int i = 0, n = kind == TextHeavy ? 12 : rng.Below(3); i < n; ++i)
                    a.AddText(text::FontRef{font.id, rng.Range(8.0f, kind == TextHeavy ? 64.0f : 20.0f)}, Vec2(rng.Range(0.0f, 500.0f), 320.0f + rng.Range(0.0f, 100.0f)),
                              Col32(255, 255, 255), Words(rng));
                if (kind == TextHeavy && rng.Chance(30))
                    a.Paint().Text(Vec2(10, 400), text::FontRef{font.id, rng.Range(20.0f, 60.0f)}, Style().Fill(Color(1, 1, 1, 1)).Stroke(1.0f, Color(0, 0, 0, 1), 1.0f), Words(rng));
                if (kind == Wide)
                {
                    b.AddText(Vec2(4, 300), Col32(200, 200, 255), Words(rng));
                    b.Commit();
                    aged.AddRectFilled(Vec2(0, 0), Vec2(5, 5), Col32(255, 0, 0));
                    aged.Commit();
                    for (std::unique_ptr<DrawQueue>& q : more)
                    {
                        q->AddText(Vec2(4, 4), Col32(255, 255, 255), Words(rng));
                        q->Commit();
                    }
                }
                if (kind == Quitter && tick > 2 + rng.Below(20))
                    break;   // in the middle of a batch: the thread ends, its producer is dropped
                if (kind == Discarder && rng.Chance(30))
                    a.Discard();
                else if (kind == Clearer && rng.Chance(20))
                    a.Clear();
                else if (kind == Releaser && rng.Chance(10))
                    a.ReleaseThread();   // dropped; its next call makes it a new producer
                else if (commits)
                    a.Commit();
                if (kind == Automatic || kind == Releaser || kind == Quitter)
                    std::this_thread::sleep_for(std::chrono::microseconds(500 + rng.Below(6000)));
                else if (rng.Chance(30))
                    std::this_thread::sleep_for(std::chrono::microseconds(rng.Below(2000)));
            }
            self->done = true;
        });
        return p;
    };
    std::vector<std::unique_ptr<Producer>> producers;
    std::uint64_t next = 0;
    for (int id = 0; id < kProducers; ++id)
        producers.push_back(spawn(id, seed + ++next * 15485863u));
    Rng rng(seed);
    int frames = 0, checked = 0, broken = 0, renderFailures = 0;
    const Deadline deadline(Seconds());
    while (!deadline.Passed())
    {
        for (int id = 0; id < kProducers; ++id)
            if (producers[(std::size_t)id]->done.load())
            {
                producers[(std::size_t)id]->thread.join();
                producers[(std::size_t)id] = spawn(id, seed + ++next * 15485863u);
            }
        ts->NewFrame({1.0f, -1.0});   // the render thread's own frame
        if (rng.Chance(30))
            a.AddText(Vec2(4, 460), Col32(255, 255, 0), Words(rng));   // ... and its own drawing through the queue
        if (rng.Chance(5))
            a.SetFrame(DrawQueueFrame{esia::Rect(0, 0, 640, 480), rng.Chance(50) ? 1.0f : 1.5f, -1.0});
        DrawData mine;
        mine.displaySize = Vec2(640, 480);
        a.Compose(mine);
        for (const DrawList* l : mine.lists)
        {
            if (l->Quads().empty())
                continue;
            const int id = (int)std::lround(l->Quads()[0].rect[1] / 16.0f);
            if (id < 0 || id >= kProducers || std::fabs(l->Quads()[0].rect[1] - row(id)) > 0.25f || (Kind)(id % kKinds) != Committer)
                continue;
            int rects = 0;
            for (const QuadInstance& q : l->Quads())
                rects += std::fabs(q.rect[1] - row(id)) < 0.25f ? 1 : 0;
            broken += rects == kRects ? 0 : 1;   // whole, never a part of a batch
            ++checked;
        }
        DrawData dd;
        dd.displaySize = Vec2(640, 480);
        b.Compose(dd, DrawQueue::Place::Below);
        aged.Compose(dd);
        for (std::unique_ptr<DrawQueue>& q : more)
            q->Compose(dd);
        dd.lists.insert(dd.lists.end(), mine.lists.begin(), mine.lists.end());
        renderFailures += renderer.Render(dd, &t.textures, device.target) ? 0 : 1;
        ++frames;
        if (rng.Chance(20))
            std::this_thread::sleep_for(std::chrono::microseconds(rng.Below(3000)));
    }
    stop = true;
    for (std::unique_ptr<Producer>& p : producers)
        p->thread.join();
    DrawData last;
    a.Compose(last);
    std::printf("  %d frames, %d committed lists checked, %d producers in all\n", frames, checked, (int)next);
    ESIA_CHECK(failures.None());
    ESIA_CHECK(frames > 0 && checked > 0 && broken == 0 && renderFailures == 0);
}

ESIA_TEST(ThreadStress, SvgFromEveryThread)
{
    // Threads draw two shared documents - immutable, rasterized from any thread - through SVG atlases of their own
    // (small pages: drawings in textures of their own, start-overs) into a queue at ever other sizes, the monochrome one
    // as icons in the text's pages too; the render thread composes and renders. Once the queue is gone, no texture of a
    // drawing is left behind.
    const std::uint64_t seed = Seed();
    SmallText t;
    ESIA_CHECK(t.Ok());
    if (!t.Ok())
        return;
    text::TextSystem* ts = t.system.get();
    rhi::HeadlessDevice device = NullDevice();
    render::Renderer renderer(*device.device);
    const svg::Document colored = svg::Document::Parse("<svg xmlns='http://www.w3.org/2000/svg' width='100' height='100'>"
                                                       "<rect width='100' height='100' rx='12' fill='#204080'/><circle cx='50' cy='50' r='30' fill='#ff8000'/></svg>");
    const svg::Document icon = svg::Document::Parse("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'>"
                                                    "<path d='M12 2l3 7h7l-5.5 4 2 7-6.5-4.5L5.5 20l2-7L2 9h7z' fill='currentColor'/></svg>");
    ESIA_CHECK(!colored.Empty() && !icon.Empty() && icon.Monochrome());
    const std::size_t texturesBefore = t.textures.Count();
    {
        DrawQueue queue({ts, text::FontRef{t.fonts[0], 13.0f}});
        std::atomic<bool> stop{false};
        std::atomic<int> drawn{0};
        std::vector<std::thread> threads;
        for (int k = 0; k < 4; ++k)
            threads.emplace_back([&, s = seed + 271u * (std::uint64_t)k] {
                Rng rng(s);
                svg::Atlas atlas(t.textures, 64, 2);
                queue.Commit();
                while (!stop.load(std::memory_order_relaxed))
                {
                    atlas.BeginFrame();
                    for (int i = 0, n = 1 + rng.Below(6); i < n; ++i)
                    {
                        const float size = rng.Chance(20) ? rng.Range(70.0f, 160.0f) : rng.Range(8.0f, 48.0f);
                        const Vec2 at(rng.Range(0.0f, 400.0f), rng.Range(0.0f, 300.0f));
                        svg::Draw(queue.Paint(), atlas, rng.Chance(50) ? colored : icon, esia::Rect(at, at + Vec2(size, size)),
                                  Color(rng.Range(0.0f, 1.0f), rng.Range(0.0f, 1.0f), rng.Range(0.0f, 1.0f), 1.0f));
                    }
                    queue.Commit();
                    ++drawn;
                    if (rng.Chance(30))
                        std::this_thread::sleep_for(std::chrono::microseconds(rng.Below(3000)));
                }
                // the atlas goes here, its textures with the lists that still hold them
            });
        int frames = 0;
        const Deadline deadline(Seconds());
        while (!deadline.Passed())
        {
            ts->NewFrame({1.0f, -1.0});
            DrawData dd;
            dd.displaySize = Vec2(640, 480);
            queue.Compose(dd);
            ESIA_CHECK(renderer.Render(dd, &t.textures, device.target));
            ++frames;
        }
        stop = true;
        for (std::thread& th : threads)
            th.join();
        DrawData dd;
        dd.displaySize = Vec2(640, 480);
        queue.Compose(dd);
        ESIA_CHECK(renderer.Render(dd, &t.textures, device.target));
        std::printf("  %d frames, %d batches drawn\n", frames, drawn.load());
        ESIA_CHECK(frames > 0 && drawn.load() > 0);
    }   // the queue goes: its lists' pins with it
    SweepEndedThreads();
    for (int i = 0; i < 3; ++i)
        ts->NewFrame({1.0f, -1.0});
    std::printf("  %d texture(s) left (%d before)\n", (int)t.textures.Count(), (int)texturesBefore);
    ESIA_CHECK(t.textures.Count() <= texturesBefore + 4);   // the text's current pages: no SVG texture or page left behind
}

ESIA_TEST(ThreadStress, QueueGoesWhileItsThreadsRunOn)
{
    // Threads draw through a queue - the automatic ones leave their last batch open (published only at their next call)
    // - then draw no more through it and go on with frames and text of their own; the queue is destroyed meanwhile, the
    // pins of its open lists closed from the render thread while their threads pin on, the atlases starting over under
    // them. Again and again, with a new queue.
    const std::uint64_t seed = Seed();
    SmallText t;
    ESIA_CHECK(t.Ok());
    if (!t.Ok())
        return;
    text::TextSystem* ts = t.system.get();
    rhi::HeadlessDevice device = NullDevice();
    render::Renderer renderer(*device.device);
    Failures failures;
    Rng rng(seed);
    int rounds = 0;
    const Deadline deadline(Seconds());
    while (!deadline.Passed())
    {
        auto queue = std::make_unique<DrawQueue>(DrawQueueDesc{ts, text::FontRef{t.fonts[0], 13.0f}});
        std::atomic<int> through{0};
        std::atomic<bool> stop{false};
        std::vector<std::thread> threads;
        for (int k = 0; k < 4; ++k)
            threads.emplace_back([&, k, s = seed + 31u * (std::uint64_t)rounds + (std::uint64_t)k] {
                Rng r(s);
                const bool commits = k % 2 == 1;
                if (commits)
                    queue->Commit();
                for (int tick = 0, n = 1 + r.Below(6); tick < n; ++tick)
                {
                    queue->AddText(t.Font(r), Vec2(r.Range(0.0f, 300.0f), r.Range(0.0f, 200.0f)), Col32(255, 255, 255), Words(r));
                    queue->AddRectFilled(Vec2(0, 0), Vec2(8, 8), Col32(255, 0, 0));
                    if (commits)
                        queue->Commit();
                    else
                        std::this_thread::sleep_for(std::chrono::microseconds(300 + r.Below(1500)));
                }
                ++through;   // done with the queue: it may go now
                while (!stop.load(std::memory_order_relaxed))
                {
                    ts->NewFrame({1.0f, -1.0});
                    DrawList l;
                    l.Reset(esia::Rect(0, 0, 640, 480));
                    PainterEnv env;
                    env.text = ts;
                    Painter p(l, env);
                    SomeText(p, *ts, t, r, failures, 4);
                }
            });
        while (through.load() < 4)
        {
            DrawData dd;
            dd.displaySize = Vec2(640, 480);
            queue->Compose(dd);
            if (!renderer.Render(dd, &t.textures, device.target))
                failures.Add("render");
            std::this_thread::yield();
        }
        if (rng.Chance(50))
        {
            DrawData dd;
            dd.displaySize = Vec2(640, 480);
            queue->Compose(dd);
            if (!renderer.Render(dd, &t.textures, device.target))
                failures.Add("render");
        }
        queue.reset();   // the pins of its open lists closed from here, while their threads draw on
        std::this_thread::sleep_for(std::chrono::microseconds(500 + rng.Below(5000)));
        stop = true;
        for (std::thread& th : threads)
            th.join();
        ++rounds;
    }
    SweepEndedThreads();
    for (int i = 0; i < 3; ++i)
        ts->NewFrame({1.0f, -1.0});
    std::printf("  %d queues; %d texture(s) left\n", rounds, (int)t.textures.Count());
    ESIA_CHECK(failures.None());
    ESIA_CHECK(rounds > 0);
    ESIA_CHECK(t.textures.Count() <= 8);
}

ESIA_TEST(ThreadStress, ListsUpKeepTheirPixels)
{
    // Lists that stay up - the render thread's own drawing through a queue, a committed producer's last list, an
    // automatic producer's first burst, a label in a second queue of a thread that keeps drawing ever new glyphs into its
    // first, a list handed over with its lease - are rendered alone again and again while threads fill the atlases (small
    // pages: they start over all the time), the rendering changes and fonts are added. Their pixels never change.
    constexpr int kW = 200, kH = 40;
    rhi::HeadlessDevice device;
    if (!GpuDevice(device, kW, kH))
    {
        std::printf("  skipped: no GPU device here\n");
        return;
    }
    const std::uint64_t seed = Seed();
    SmallText t;
    ESIA_CHECK(t.Ok());
    if (!t.Ok())
        return;
    text::TextSystem* ts = t.system.get();
    const text::FontRef font{t.fonts[0], 14.0f};
    render::Renderer renderer(*device.device);
    DrawQueue own({ts, font}), committed({ts, font}), automatic({ts, font}), labels({ts, font}), churn({ts, font});
    Failures failures;
    std::atomic<int> ready{0};
    std::atomic<bool> stop{false};
    // 1. the render thread's own drawing through a queue
    ts->NewFrame({1.0f, -1.0});
    own.AddText(Vec2(4, 8), Col32(255, 255, 255), "own \xE6\xB6\xB2\xE6\x80\x81 1");
    std::vector<std::thread> threads;
    // 2. a committed label
    threads.emplace_back([&] {
        committed.Commit();
        committed.AddText(Vec2(4, 8), Col32(255, 220, 200), "committed 2 Wg");
        committed.Commit();
        ++ready;
        while (!stop.load())
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
    });
    // 3. an automatic producer's first burst: published by its next one, which stays open
    threads.emplace_back([&] {
        automatic.AddText(Vec2(4, 8), Col32(200, 255, 220), "automatic 3 fi");
        std::this_thread::sleep_for(std::chrono::milliseconds(60));
        automatic.AddText(Vec2(4, 8), Col32(200, 255, 220), "never shown \xE6\xB6\xB2 9");
        ++ready;
        while (!stop.load())
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
    });
    // 4. a label in a second queue; the first gets ever new glyphs every tick
    threads.emplace_back([&, s = seed + 5u] {
        Rng rng(s);
        churn.Commit();
        labels.Commit();
        labels.AddText(Vec2(4, 8), Col32(220, 220, 255), "label 4 \xE6\xB6\xB2 AVA");
        labels.Commit();
        ++ready;
        while (!stop.load(std::memory_order_relaxed))
        {
            for (int i = 0; i < 24; ++i)
                churn.AddText(text::FontRef{font.id, rng.Range(8.0f, 64.0f)}, Vec2(rng.Range(0.0f, 150.0f), rng.Range(0.0f, 30.0f)), Col32(255, 255, 255),
                              Words(rng));
            churn.Commit();
        }
    });
    // 5. a list handed over with its lease
    DrawList handedList;
    Lease handedLease;
    std::thread([&] {
        ts->NewFrame({1.0f, -1.0});
        handedList.Reset(esia::Rect(0, 0, (float)kW, (float)kH));
        PainterEnv env;
        env.text = ts;
        Painter p(handedList, env);
        p.Text(Vec2(4, 8), font, Color(1, 1, 1, 1), "handed 5 \xE6\xB6\xB2");
        handedLease = EndThreadBatch();
    }).join();
    while (ready.load() < 3)
        std::this_thread::yield();
    const char* const kNames[5] = {"own", "committed", "automatic", "label", "handed"};
    DrawQueue* const kQueues[4] = {&own, &committed, &automatic, &labels};
    const DrawList* lists[5] = {};
    for (int i = 0; i < 4; ++i)
    {
        DrawData dd;
        dd.displaySize = Vec2((float)kW, (float)kH);
        kQueues[i]->Compose(dd);
        ESIA_CHECK(dd.lists.size() == 1);
        lists[i] = dd.lists.size() == 1 ? dd.lists[0] : nullptr;
    }
    lists[4] = &handedList;
    std::vector<std::uint8_t> reference[5];
    for (int i = 0; i < 5; ++i)
        if (lists[i])
            reference[i] = RenderAlone(renderer, device, t.textures, *lists[i], kW, kH);
    // on top: other threads' own frames with ever new glyphs, the rendering changing, fonts added
    threads.emplace_back([&, s = seed + 9u] {
        Rng rng(s);
        int added = 0;
        while (!stop.load(std::memory_order_relaxed))
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1 + rng.Below(15)));
            if (rng.Chance(25))
                ts->SetRendering(SomeRendering(rng));
            if (rng.Chance(10) && added < 8)
            {
                if (const text::FontId id = ts->AddFontFile((kFonts + "/Karla-Regular.ttf").c_str()))
                    ts->AddFallback(id);
                ++added;
            }
            ts->NewFrame({1.0f, -1.0});
            DrawList l;
            l.Reset(esia::Rect(0, 0, 640, 480));
            PainterEnv env;
            env.text = ts;
            Painter p(l, env);
            SomeText(p, *ts, t, rng, failures, 6);
        }
    });
    Rng rng(seed);
    int checks = 0;
    const Deadline deadline(Seconds());
    while (!deadline.Passed())
    {
        // the render thread's frame: its own text, every queue composed and rendered
        ts->NewFrame({1.0f, -1.0});
        DrawList mine;
        mine.Reset(esia::Rect(0, 0, (float)kW, (float)kH));
        {
            PainterEnv env;
            env.text = ts;
            Painter p(mine, env);
            p.Text(Vec2(rng.Range(0.0f, 100.0f), 10), text::FontRef{font.id, rng.Range(8.0f, 48.0f)}, Color(1, 1, 1, 1), Words(rng));
        }
        DrawData dd;
        dd.displaySize = Vec2((float)kW, (float)kH);
        const DrawList* now[5] = {};
        for (int i = 0; i < 4; ++i)
        {
            DrawData one;
            one.displaySize = dd.displaySize;
            kQueues[i]->Compose(one);
            now[i] = one.lists.size() == 1 ? one.lists[0] : nullptr;
            dd.lists.insert(dd.lists.end(), one.lists.begin(), one.lists.end());
        }
        now[4] = &handedList;
        churn.Compose(dd);
        dd.lists.push_back(&mine);
        if (!renderer.Render(dd, &t.textures, device.target))
            failures.Add("render");
        // each list that stays up, alone: its first pixels
        for (int i = 0; i < 5; ++i)
        {
            if (!now[i] || now[i] != lists[i])
            {
                failures.Add(std::string(kNames[i]) + ": another list is up");
                continue;
            }
            const std::vector<std::uint8_t> px = RenderAlone(renderer, device, t.textures, *now[i], kW, kH);
            if (px.empty() || px != reference[i])
            {
                int differ = 0;
                for (std::size_t k = 0; k < px.size() && k < reference[i].size(); ++k)
                    differ += px[k] != reference[i][k] ? 1 : 0;
                failures.Add(std::string(kNames[i]) + ": " + std::to_string(differ) + " bytes changed");
            }
        }
        ++checks;
    }
    stop = true;
    for (std::thread& th : threads)
        th.join();
    handedLease.Release();
    std::printf("  %d checks of 5 lists\n", checks);
    ESIA_CHECK(failures.None());
    ESIA_CHECK(checks > 0);
}
