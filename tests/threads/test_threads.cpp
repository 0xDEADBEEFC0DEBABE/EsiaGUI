// Esia - drawing from any thread (docs/THREADING.md): thread batches and leases, atlas generations, text from several
// threads at once (the same pixels as from one), the DrawQueue's hand-over of whole batches, threads that end with their
// batch open. Under ThreadSanitizer these are the races they look for.
#include "esia_test.hpp"

#include "esia/core/lease.hpp"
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
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace esia;

namespace
{
    const std::string kFonts = ESIA_TEST_FONT_DIR;

    text::GlyphBitmap Square(int n, std::uint8_t v)
    {
        text::GlyphBitmap b;
        b.width = b.height = n;
        b.channels = 1;
        b.pixels.assign((std::size_t)n * (std::size_t)n, v);
        return b;
    }

    struct Text
    {
        TextureRegistry textures;
        std::unique_ptr<text::TextSystem> system;
        text::FontRef font{0, 14.0f};

        explicit Text(const text::FreeTypeDesc& desc = {})
        {
            system = text::CreateFreeTypeTextSystem(textures, desc);
            if (!system)
                return;
            font.id = system->AddFontFile((kFonts + "/DroidSans.ttf").c_str());
            if (const text::FontId cjk = system->AddFontFile((kFonts + "/NotoSansSC-Subset.otf").c_str()))
                system->AddFallback(cjk);
        }
    };

    // the platform's first headless GPU device (none: the pixel tests are skipped)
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

    // what thread `k` draws: labels with a number that changes per frame, and Chinese from the fallback face
    void Labels(Painter& p, text::FontRef font, int k, int frame)
    {
        for (int i = 0; i < 24; ++i)
        {
            char buf[64];
            std::snprintf(buf, sizeof buf, "T%d \xE6\xB6\xB2\xE6\x80\x81 %d", k, (i * 7 + frame * 3) % 1000);
            p.Text(Vec2(3.0f + (float)(i % 3) * 104.25f, 3.0f + (float)(i / 3) * 29.5f), font, Color(1, 1, 1, 1), buf);
        }
    }

    std::vector<std::uint8_t> RenderAlone(render::Renderer& r, rhi::HeadlessDevice& h, TextureRegistry& textures, const DrawList& list, int w, int hgt)
    {
        // an opaque background first: the target keeps what was rendered into it before
        DrawList background;
        background.Reset(Rect(0, 0, (float)w, (float)hgt));
        Painter(background).FillRect(Rect(0, 0, (float)w, (float)hgt), Color(0, 0, 0, 1));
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

ESIA_TEST(Threads, AtlasStartsOverInPlaceWithoutPins)
{
    // one thread, no batch: the atlas behaves as it always did - the first page kept and rewound
    TextureRegistry textures;
    text::GlyphAtlasDesc d;
    d.pageSize = 64;
    d.maxPages = 1;
    text::GlyphAtlas atlas(textures, d);
    const text::GlyphSlot* a = atlas.Add(1, Square(30, 200), Rect());
    ESIA_CHECK(a && a->page);
    const TextureId first = a->page;
    for (int i = 2; i < 10; ++i)
        atlas.Add((std::uint64_t)i, Square(30, 100), Rect());
    ESIA_CHECK(atlas.PageCount() > 1);
    atlas.BeginFrame();
    ESIA_CHECK(atlas.Resets() == 1 && atlas.LiveGenerations() == 1 && atlas.PageCount() == 1 && atlas.GlyphCount() == 0);
    const text::GlyphSlot* b = atlas.Add(1, Square(30, 200), Rect());
    ESIA_CHECK(b && b->page == first);   // the same page, refilled from the top
}

ESIA_TEST(Threads, PinnedGenerationOutlivesAStartOver)
{
    TextureRegistry textures;
    text::GlyphAtlasDesc d;
    d.pageSize = 64;
    d.maxPages = 1;
    text::GlyphAtlas atlas(textures, d);
    BeginThreadBatch();
    const text::GlyphSlot* a = atlas.Add(1, Square(30, 200), Rect());
    ESIA_CHECK(a && a->page);
    const TextureId page = a->page;
    Lease lease = EndThreadBatch();   // a list drawn with it, handed to another thread
    ESIA_CHECK(lease.Count() == 1);
    BeginThreadBatch();
    for (int i = 2; i < 10; ++i)
        atlas.Add((std::uint64_t)i, Square(30, 100), Rect());   // overflow: start over at the next batch start
    EndThreadBatch().Release();
    atlas.BeginFrame();
    ESIA_CHECK(atlas.LiveGenerations() == 2);   // the pinned one frozen, a new one on new pages
    TextureInfo info;
    ESIA_CHECK(a->page == page && textures.Info(page, info));
    const text::GlyphSlot* b = atlas.Add(1, Square(30, 200), Rect());
    ESIA_CHECK(b && b->page != page);
    lease.Release();   // that list was rendered
    ESIA_CHECK(atlas.LiveGenerations() == 1);
    ESIA_CHECK(!textures.Info(page, info));   // the frozen generation's pages went with its last pin
}

ESIA_TEST(Threads, PinsStayUntilTheAtlasStartsOver)
{
    // A thread's pin of the current generation stays from one of its batches to the next (no lock a frame). A start-over
    // after its batch start finds it pinned (frozen, new pages); one pending at its batch start releases it first, and
    // the atlas starts over in place as with one thread.
    TextureRegistry textures;
    text::GlyphAtlasDesc d;
    d.pageSize = 64;
    d.maxPages = 1;
    text::GlyphAtlas atlas(textures, d);
    BeginThreadBatch();
    ESIA_CHECK(atlas.Add(1, Square(30, 200), Rect()) != nullptr);
    const void* held = nullptr;
    ESIA_CHECK(atlas.PinIfCurrent(0, held) && held != nullptr);
    BeginThreadBatch();   // kept: held without the lock
    const void* again = held;
    ESIA_CHECK(atlas.PinIfCurrent(0, again) && again == held);
    for (int i = 2; i < 10; ++i)
        atlas.Add((std::uint64_t)i, Square(30, 100), Rect());   // overflow inside the batch
    atlas.BeginFrame();
    ESIA_CHECK(atlas.Resets() == 1 && atlas.LiveGenerations() == 2);   // the kept pin froze it
    ESIA_CHECK(!atlas.PinIfCurrent(0, held));
    BeginThreadBatch();   // a frozen generation's pin does not stay
    ESIA_CHECK(atlas.LiveGenerations() == 1);

    const text::GlyphSlot* a = atlas.Add(1, Square(30, 200), Rect());
    ESIA_CHECK(a && a->page);
    const TextureId page = a->page;
    for (int i = 2; i < 10; ++i)
        atlas.Add((std::uint64_t)i, Square(30, 100), Rect());   // overflow: pending at the next batch start
    BeginThreadBatch();
    atlas.BeginFrame();
    ESIA_CHECK(atlas.Resets() == 2 && atlas.LiveGenerations() == 1);   // in place
    const text::GlyphSlot* b = atlas.Add(1, Square(30, 200), Rect());
    ESIA_CHECK(b && b->page == page);
    EndThreadBatch().Release();
}

ESIA_TEST(Threads, EndedThreadsReleaseTheirPins)
{
    TextureRegistry textures;
    text::GlyphAtlasDesc d;
    d.pageSize = 64;
    d.maxPages = 1;
    text::GlyphAtlas atlas(textures, d);
    std::thread drawer([&] {
        BeginThreadBatch();
        atlas.Add(1, Square(30, 200), Rect());   // and the thread ends with its batch open
    });
    drawer.join();
    for (int i = 2; i < 10; ++i)
        atlas.Add((std::uint64_t)i, Square(30, 100), Rect());
    atlas.BeginFrame();
    ESIA_CHECK(atlas.LiveGenerations() == 2);   // pinned by the ended thread
    SweepEndedThreads();
    ESIA_CHECK(atlas.LiveGenerations() == 1);
}

ESIA_TEST(Threads, AtlasOutlivedByAPin)
{
    // a generation pinned past its atlas's end frees itself with its last pin (a text system destroyed while another
    // thread still holds its last frame)
    Lease lease;
    {
        TextureRegistry textures;
        text::GlyphAtlas atlas(textures, text::GlyphAtlasDesc{});
        BeginThreadBatch();
        atlas.Add(1, Square(8, 255), Rect());
        lease = EndThreadBatch();
    }
    ESIA_CHECK(lease.Count() == 1);
    lease.Release();   // (ASan / page heap: no use after free)
}

ESIA_TEST(Threads, PinCollectorKeepsWhatItsThreadPinned)
{
    // A list drawn beside others on a thread (a queue's) keeps the generations it draws from, whatever the thread's batch
    // does meanwhile.
    TextureRegistry textures;
    text::GlyphAtlasDesc d;
    d.pageSize = 64;
    d.maxPages = 1;
    text::GlyphAtlas atlas(textures, d);
    BeginThreadBatch();
    const text::GlyphSlot* a = atlas.Add(1, Square(30, 200), Rect());   // pinned in the batch before the list opens
    ESIA_CHECK(a && a->page);
    const TextureId page = a->page;
    PinCollector list;
    list.Open();   // a pin of what the batch holds
    ESIA_CHECK(list.IsOpen());
    BeginThreadBatch(false);   // the thread's own frame begins again: the batch lets its pins go
    for (int i = 2; i < 10; ++i)
        atlas.Add((std::uint64_t)i, Square(30, 100), Rect());   // overflow
    atlas.BeginFrame();
    ESIA_CHECK(atlas.Resets() == 1 && atlas.LiveGenerations() == 2);   // the list's pin froze it
    const text::GlyphSlot* b = atlas.Add(1, Square(30, 200), Rect());   // the new generation: pinned in both
    ESIA_CHECK(b && b->page != page);
    EndThreadBatch().Release();
    Lease lease = list.Close();
    ESIA_CHECK(lease.Count() == 2 && !list.IsOpen());
    TextureInfo info;
    ESIA_CHECK(textures.Info(page, info));
    lease.Release();   // the list was rendered
    ESIA_CHECK(atlas.LiveGenerations() == 1 && !textures.Info(page, info));
}

ESIA_TEST(Threads, PinCollectorClosedFromAnotherThread)
{
    // a queue destroyed while a thread that drew into it runs on: its list's pins are taken from another thread, and the
    // thread pins nothing into it afterwards
    TextureRegistry textures;
    text::GlyphAtlas atlas(textures, text::GlyphAtlasDesc{});
    PinCollector list;
    std::atomic<int> step{0};
    std::thread drawer([&] {
        BeginThreadBatch();
        atlas.Add(1, Square(8, 255), Rect());
        list.Open();
        step = 1;
        while (step.load() != 2)
            std::this_thread::yield();
        atlas.Add(2, Square(8, 255), Rect());
        EndThreadBatch().Release();
    });
    while (step.load() != 1)
        std::this_thread::yield();
    Lease lease = list.Close();
    step = 2;
    drawer.join();
    ESIA_CHECK(lease.Count() == 1 && !list.IsOpen());
    lease.Release();
}

ESIA_TEST(Threads, TextFromManyThreadsDrawsAsOneThread)
{
    constexpr int kThreads = 4, kW = 320, kH = 240;
    rhi::HeadlessDevice device;
    if (!GpuDevice(device, kW, kH))
    {
        std::printf("  skipped: no GPU device here\n");
        return;
    }
    // one thread draws every thread's list, one after the other
    std::vector<std::vector<std::uint8_t>> reference(kThreads);
    {
        Text t;
        ESIA_CHECK(t.font.id != 0);
        render::Renderer renderer(*device.device);
        t.system->NewFrame({1.0f, 0.0});
        PainterEnv env;
        env.text = t.system.get();
        DrawList lists[kThreads];
        for (int k = 0; k < kThreads; ++k)
        {
            lists[k].Reset(Rect(0, 0, kW, kH));
            Painter p(lists[k], env);
            Labels(p, t.font, k, 0);
        }
        for (int k = 0; k < kThreads; ++k)
            reference[k] = RenderAlone(renderer, device, t.textures, lists[k], kW, kH);
    }
    // ... and four threads at once, each its own, into one fresh text system: the glyphs go into the shared atlas in
    // another order, the pixels must not change
    for (int round = 0; round < 3; ++round)
    {
        Text t;
        render::Renderer renderer(*device.device);
        DrawList lists[kThreads];
        Lease leases[kThreads];
        std::vector<std::thread> threads;
        std::atomic<int> go{0};
        for (int k = 0; k < kThreads; ++k)
            threads.emplace_back([&, k] {
                ++go;
                while (go.load() < kThreads)
                    std::this_thread::yield();   // all at once
                t.system->NewFrame({1.0f, 0.0});
                lists[k].Reset(Rect(0, 0, kW, kH));
                PainterEnv env;
                env.text = t.system.get();
                Painter p(lists[k], env);
                Labels(p, t.font, k, 0);
                leases[k] = EndThreadBatch();   // handed over to this thread
            });
        for (std::thread& th : threads)
            th.join();
        for (int k = 0; k < kThreads; ++k)
        {
            const std::vector<std::uint8_t> px = RenderAlone(renderer, device, t.textures, lists[k], kW, kH);
            int maxDelta = 0, differ = 0;
            for (std::size_t i = 0; i < px.size() && i < reference[k].size(); ++i)
            {
                const int dlt = std::abs((int)px[i] - (int)reference[k][i]);
                maxDelta = std::max(maxDelta, dlt);
                differ += dlt != 0;
            }
            if (differ != 0)
                std::printf("  round %d, thread %d: %d bytes differ, max delta %d\n", round, k, differ, maxDelta);
            ESIA_CHECK(!px.empty() && px == reference[k]);
            leases[k].Release();
        }
    }
}

ESIA_TEST(Threads, AThreadBehindTheRenderingRasterizesTheNewOne)
{
    // Another thread changed the rendering and took it first (the atlas started over in the new kind); this one has not
    // started a batch since. The glyphs it misses now go into the atlas every thread draws from: they must be the new
    // rendering's, the pixels one thread with the new rendering draws - not this thread's old one, kept for everyone.
    constexpr int kW = 240, kH = 40;
    rhi::HeadlessDevice device;
    if (!GpuDevice(device, kW, kH))
    {
        std::printf("  skipped: no GPU device here\n");
        return;
    }
    const char* const kText = "Hamburgefonstiv 0123";
    struct Case
    {
        const char* name;
        text::TextRendering before, after;
    };
    const Case cases[] = {{"design -> cleartype", text::TextRendering::Design(), text::TextRendering::ClearType()},
                          {"cleartype -> crisp", text::TextRendering::ClearType(), text::TextRendering::Crisp()},
                          {"design -> crisp", text::TextRendering::Design(), text::TextRendering::Crisp()}};
    for (const Case& c : cases)
    {
        // one thread with the new rendering from the start
        std::vector<std::uint8_t> reference;
        {
            text::FreeTypeDesc desc;
            desc.rendering = c.after;
            Text t(desc);
            render::Renderer renderer(*device.device);
            t.system->NewFrame({1.0f, 0.0});
            DrawList list;
            list.Reset(Rect(0, 0, kW, kH));
            PainterEnv env;
            env.text = t.system.get();
            Painter(list, env).Text(Vec2(4, 8), text::FontRef{t.font.id, 13.0f}, Color(1, 1, 1, 1), kText);
            reference = RenderAlone(renderer, device, t.textures, list, kW, kH);
        }
        // two threads: this one changes the rendering and takes it; the other draws before its next batch start, then
        // after it (from the atlas: what it rasterized before)
        text::FreeTypeDesc desc;
        desc.rendering = c.before;
        Text t(desc);
        render::Renderer renderer(*device.device);
        std::atomic<int> step{0};
        DrawList late;
        Lease lateLease;
        std::thread behind([&] {
            t.system->NewFrame({1.0f, 0.0});   // its batch, with the old rendering
            step = 1;
            while (step.load() != 2)
                std::this_thread::yield();
            PainterEnv env;
            env.text = t.system.get();
            {
                DrawList scratch;
                scratch.Reset(Rect(0, 0, kW, kH));
                Painter(scratch, env).Text(Vec2(4, 8), text::FontRef{t.font.id, 13.0f}, Color(1, 1, 1, 1), kText);   // missed: rasterized now
            }
            t.system->NewFrame({1.0f, 0.0});   // it takes the new rendering
            late.Reset(Rect(0, 0, kW, kH));
            Painter(late, env).Text(Vec2(4, 8), text::FontRef{t.font.id, 13.0f}, Color(1, 1, 1, 1), kText);
            lateLease = EndThreadBatch();
        });
        while (step.load() != 1)
            std::this_thread::yield();
        t.system->SetRendering(c.after);
        t.system->NewFrame({1.0f, 0.0});   // this thread takes it first
        step = 2;
        behind.join();
        const std::vector<std::uint8_t> px = RenderAlone(renderer, device, t.textures, late, kW, kH);
        int differ = 0;
        for (std::size_t i = 0; i < px.size() && i < reference.size(); ++i)
            differ += px[i] != reference[i];
        std::printf("  %s: %d bytes differ\n", c.name, differ);
        ESIA_CHECK(!reference.empty() && px == reference);
        lateLease.Release();
    }
}

ESIA_TEST(Threads, LargeSvgOfAQueueStaysWhileItsListIsUp)
{
    // A drawing larger than an SVG atlas's page gets a texture of its own, let go when the frame before did not draw it.
    // A thread drew one through a queue; frames later it draws something else, not published yet - its list with the
    // drawing is still the one up, and its texture must stay until that list is replaced.
    constexpr int kW = 120, kH = 120;
    rhi::HeadlessDevice device;
    if (!GpuDevice(device, kW, kH))
    {
        std::printf("  skipped: no GPU device here\n");
        return;
    }
    const svg::Document doc = svg::Document::Parse("<svg xmlns='http://www.w3.org/2000/svg' width='100' height='100'>"
                                                   "<rect width='100' height='100' fill='#204080'/><circle cx='50' cy='50' r='30' fill='#ff8000'/></svg>");
    ESIA_CHECK(!doc.Empty());
    TextureRegistry textures;
    render::Renderer renderer(*device.device);
    svg::Atlas atlas(textures, 64, 2);   // pages of 64 pixels: the 100 x 100 drawing gets a texture of its own
    DrawQueue queue(DrawQueueDesc{});
    std::atomic<int> step{0};
    std::thread drawer([&] {
        queue.Commit();
        atlas.BeginFrame();   // its frame 1: the drawing
        svg::Draw(queue.Paint(), atlas, doc, Rect(10, 10, 110, 110), Color::White());
        queue.Commit();
        step = 1;
        while (step.load() != 2)
            std::this_thread::yield();
        atlas.BeginFrame();   // frame 2: something else, not published yet
        queue.AddRectFilled(Vec2(0, 0), Vec2(4, 4), Col32(255, 0, 0));
        atlas.BeginFrame();   // frame 3: the drawing was not drawn in frame 2 - the atlas lets it go
        step = 3;
        while (step.load() != 4)
            std::this_thread::yield();
        queue.Commit();
        step = 5;
        while (step.load() != 6)
            std::this_thread::yield();
    });
    auto composed = [&]() -> const DrawList* {
        DrawData dd;
        dd.displaySize = Vec2(kW, kH);
        queue.Compose(dd);
        return dd.lists.size() == 1 ? dd.lists[0] : nullptr;
    };
    while (step.load() != 1)
        std::this_thread::yield();
    const DrawList* first = composed();
    ESIA_CHECK(first != nullptr);
    const std::vector<std::uint8_t> before = first ? RenderAlone(renderer, device, textures, *first, kW, kH) : std::vector<std::uint8_t>{};
    step = 2;
    while (step.load() != 3)
        std::this_thread::yield();
    const DrawList* still = composed();   // nothing newer published: the same list
    ESIA_CHECK(still == first);
    if (still)
    {
        const std::vector<std::uint8_t> after = RenderAlone(renderer, device, textures, *still, kW, kH);
        int differ = 0;
        for (std::size_t i = 0; i < after.size() && i < before.size(); ++i)
            differ += after[i] != before[i];
        std::printf("  %d bytes differ\n", differ);
        ESIA_CHECK(!before.empty() && after == before);
    }
    step = 4;
    while (step.load() != 5)
        std::this_thread::yield();
    (void)composed();   // the next list: the first one's texture goes with it
    step = 6;
    drawer.join();
}

ESIA_TEST(Threads, QueueDrawsOnAfterTheThreadReleasedItsText)
{
    // A pool's thread lets its text state go (TextSystem::ReleaseThread) between two tasks that draw through a queue in
    // one batch: the second draws with the thread's new text state, never through the Painter of the one released.
    Text t;
    rhi::RegisterBuiltinBackends();
    std::string error;
    rhi::HeadlessDevice device = rhi::FindBackend("null")->createHeadless(rhi::HeadlessDesc{}, error);
    render::Renderer renderer(*device.device);
    DrawQueue queue({t.system.get(), t.font});
    std::atomic<bool> drawn{false}, looked{false};
    std::thread pool([&] {
        queue.Commit();
        queue.AddText(Vec2(4, 4), Col32(255, 255, 255), "first task");
        queue.Paint().Text(Vec2(4, 24), t.font, Color(1, 1, 1, 1), "first task, painter");
        t.system->ReleaseThread();   // the task is done: its text state goes
        queue.AddText(Vec2(4, 44), Col32(255, 255, 255), "second task \xE6\xB6\xB2");
        queue.Paint().Text(Vec2(4, 64), t.font, Color(1, 1, 1, 1), "second task, painter");
        queue.Commit();
        drawn = true;
        while (!looked.load())
            std::this_thread::yield();
    });
    while (!drawn.load())
        std::this_thread::yield();
    DrawData dd;
    dd.displaySize = Vec2(320, 240);
    queue.Compose(dd);
    ESIA_CHECK(dd.lists.size() == 1);
    if (dd.lists.size() == 1)
    {
        float lowest = 0.0f;
        for (const QuadInstance& q : dd.lists[0]->Quads())
            lowest = std::max(lowest, q.rect[1]);
        ESIA_CHECK(lowest > 60.0f);   // the second task's text is in the batch
    }
    ESIA_CHECK(renderer.Render(dd, &t.textures, device.target));
    looked = true;
    pool.join();
}

ESIA_TEST(Threads, DrawQueueHandsOverWholeBatches)
{
    constexpr int kShapes = 24;
    Text t;
    rhi::RegisterBuiltinBackends();
    const rhi::BackendInfo* null = rhi::FindBackend("null");
    ESIA_CHECK(null != nullptr);
    std::string error;
    rhi::HeadlessDevice device = null->createHeadless(rhi::HeadlessDesc{}, error);
    render::Renderer renderer(*device.device);
    DrawQueue queue({t.system.get(), t.font});
    std::atomic<bool> stop{false};
    std::atomic<int> batches{0};
    std::vector<std::thread> producers;
    // Two threads that publish each tick themselves (committing before they draw: whole batches from the first on), one
    // that relies on the pauses between its bursts - which a stall in the middle of a burst (a busy machine) splits.
    for (int k = 0; k < 3; ++k)
        producers.emplace_back([&, k] {
            if (k < 2)
                queue.Commit();
            while (!stop.load())
            {
                for (int i = 0; i < kShapes; ++i)
                    queue.AddRectFilled(Vec2((float)i * 10.0f, (float)k * 20.0f), Vec2((float)i * 10.0f + 8.0f, (float)k * 20.0f + 8.0f), Col32(255, 80, 60));
                if (k < 2)
                    queue.Commit();
                ++batches;
                std::this_thread::sleep_for(std::chrono::milliseconds(k < 2 ? 1 : 6));
            }
        });
    int composed = 0, automatic = 0, wholeAutomatic = 0;
    for (int frame = 0; frame < 400; ++frame)
    {
        DrawData dd;
        dd.displaySize = Vec2(320, 240);
        queue.Compose(dd);
        for (const DrawList* l : dd.lists)
        {
            // whose: the threads' rows are 20 apart
            const std::size_t n = l->Quads().size();
            const int k = n ? (int)std::lround(l->Quads()[0].rect[1] / 20.0f) : -1;
            if (k == 2)
            {
                // the automatic mode finds the thread's ticks by its pauses: on a busy machine a stall in a burst splits
                // it, a pause shorter than the thread's rhythm joins two
                ++automatic;
                wholeAutomatic += n == (std::size_t)kShapes;
            }
            else
                ESIA_CHECK(n == (std::size_t)kShapes);   // committed: a whole batch, never half of one
            ++composed;
        }
        ESIA_CHECK(renderer.Render(dd, &t.textures, device.target));
        std::this_thread::sleep_for(std::chrono::microseconds(500));
    }
    stop = true;
    for (std::thread& th : producers)
        th.join();
    ESIA_CHECK(batches.load() > 30 && composed > 300);
    std::printf("  the automatic thread: %d of %d lists drawn were one whole burst\n", wholeAutomatic, automatic);
    ESIA_CHECK(automatic > 0 && wholeAutomatic > 0);

    // the render thread's own drawing shows in the frame it composes
    queue.AddText(Vec2(4, 200), 0xFFFFFFFFu, "render thread");
    DrawData dd;
    dd.displaySize = Vec2(320, 240);
    queue.Compose(dd);
    bool own = false;
    for (const DrawList* l : dd.lists)
        own = own || (!l->Quads().empty() && l->Quads()[0].rect[1] > 150.0f);   // (its text at y 200)
    ESIA_CHECK(own);
    ESIA_CHECK(renderer.Render(dd, &t.textures, device.target));
    // the producers ended: dropped at the next sweep (once a second), their drawing with them
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    DrawData last;
    last.displaySize = Vec2(320, 240);
    queue.Compose(last);
    ESIA_CHECK(queue.Threads() == 1);   // the render thread's own
}

ESIA_TEST(Threads, TextStressWhileTheAtlasStartsOver)
{
    // small pages: the atlas starts over every few frames while threads draw ever new sizes and numbers
    text::FreeTypeDesc desc;
    desc.atlasPageSize = 256;
    desc.atlasMaxPages = 1;
    Text t(desc);
    rhi::RegisterBuiltinBackends();
    std::string error;
    rhi::HeadlessDevice device = rhi::FindBackend("null")->createHeadless(rhi::HeadlessDesc{}, error);
    render::Renderer renderer(*device.device);
    DrawQueue queue({t.system.get(), t.font});
    std::atomic<bool> stop{false};
    std::vector<std::thread> producers;
    for (int k = 0; k < 4; ++k)
        producers.emplace_back([&, k] {
            for (int b = 0; !stop.load(); ++b)
            {
                for (int i = 0; i < 12; ++i)
                {
                    char buf[48];
                    std::snprintf(buf, sizeof buf, "%d.%d \xE6\xB6\xB2", b, i * 37 + k);
                    queue.AddText(text::FontRef{t.font.id, 9.0f + (float)((b + i + k) % 23)}, Vec2((float)(i * 25), (float)(k * 40)), 0xFFFFFFFFu, buf);
                }
                queue.Commit();
            }
        });
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(1500);
    int frames = 0;
    while (std::chrono::steady_clock::now() < until)
    {
        DrawData dd;
        dd.displaySize = Vec2(320, 240);
        queue.Compose(dd);
        ESIA_CHECK(renderer.Render(dd, &t.textures, device.target));
        ++frames;
    }
    stop = true;
    for (std::thread& th : producers)
        th.join();
    std::printf("  %d frames composed while 4 threads drew\n", frames);
    ESIA_CHECK(frames > 10);
}

ESIA_TEST(Threads, OneThreadDrawsIntoManyQueues)
{
    // more queues than a thread keeps at hand (four): each finds the thread's producer again, never makes another
    constexpr int kQueues = 6, kTicks = 10;
    Text t;
    rhi::RegisterBuiltinBackends();
    std::string error;
    rhi::HeadlessDevice device = rhi::FindBackend("null")->createHeadless(rhi::HeadlessDesc{}, error);
    render::Renderer renderer(*device.device);
    std::vector<std::unique_ptr<DrawQueue>> queues;
    for (int q = 0; q < kQueues; ++q)
        queues.push_back(std::make_unique<DrawQueue>(DrawQueueDesc{t.system.get(), t.font}));
    std::atomic<bool> drawn{false}, done{false};
    std::thread drawer([&] {
        for (int tick = 0; tick < kTicks; ++tick)
            for (int q = 0; q < kQueues; ++q)
            {
                const Vec2 at((float)tick * 10.0f, (float)q * 10.0f);
                queues[q]->AddRectFilled(at, at + Vec2(8, 8), Col32(255, 255, 255));
                queues[q]->AddText(Vec2(200.0f, (float)q * 10.0f), Col32(255, 255, 255), "tick");
                queues[q]->Commit();
            }
        drawn = true;
        while (!done.load())
            std::this_thread::yield();   // (running while the render thread looks: an ended thread's drawing goes)
    });
    while (!drawn.load())
        std::this_thread::yield();
    for (int q = 0; q < kQueues; ++q)
    {
        DrawData dd;
        dd.displaySize = Vec2(320, 240);
        queues[q]->Compose(dd);
        std::printf("  queue %d: %d list(s), %d thread(s)\n", q, (int)dd.lists.size(), queues[q]->Threads());
        ESIA_CHECK(dd.lists.size() == 1 && queues[q]->Threads() == 1);   // the one thread's latest
        if (!dd.lists.empty() && !dd.lists[0]->Quads().empty())
            ESIA_CHECK(std::fabs(dd.lists[0]->Quads()[0].rect[0] - (float)(kTicks - 1) * 10.0f) < 1.0f);
        ESIA_CHECK(renderer.Render(dd, &t.textures, device.target));
    }
    done = true;
    drawer.join();
}

namespace
{
    // ever new glyphs in many sizes from the calling thread's own frame: a small atlas fills up and starts over
    void FillAtlas(text::TextSystem& text, text::FontRef font, int frame)
    {
        text.NewFrame({1.0f, 0.0});
        DrawList scratch;
        scratch.Reset(Rect(0, 0, 320, 240));
        PainterEnv env;
        env.text = &text;
        Painter p(scratch, env);
        for (int i = 0; i < 40; ++i)
        {
            char buf[32];
            std::snprintf(buf, sizeof buf, "%d", frame * 1000 + i * 37);
            p.Text(Vec2(0.0f, (float)i), text::FontRef{font.id, 10.0f + (float)((frame * 7 + i) % 30)}, Color(1, 1, 1, 1), buf);
        }
    }

    const char* const kLabel = "Esia \xE6\xB6\xB2\xE6\x80\x81 label";
}

ESIA_TEST(Threads, QueueDrawingOfTheRenderThreadKeepsItsGlyphs)
{
    // The render thread draws a label through the queue once. It stays up while the render thread's own frames fill the
    // atlas (small pages) and start it over again and again: its glyphs stay where its list draws them from.
    constexpr int kW = 240, kH = 48;
    rhi::HeadlessDevice device;
    if (!GpuDevice(device, kW, kH))
    {
        std::printf("  skipped: no GPU device here\n");
        return;
    }
    text::FreeTypeDesc desc;
    desc.atlasPageSize = 256;
    desc.atlasMaxPages = 1;
    Text t(desc);
    render::Renderer renderer(*device.device);
    DrawQueue queue({t.system.get(), t.font});
    t.system->NewFrame({1.0f, 0.0});
    queue.AddText(Vec2(4, 8), Col32(255, 255, 255), kLabel);
    DrawData first;
    first.displaySize = Vec2(kW, kH);
    queue.Compose(first);
    ESIA_CHECK(first.lists.size() == 1);
    if (first.lists.size() != 1)
        return;
    const std::vector<std::uint8_t> before = RenderAlone(renderer, device, t.textures, *first.lists[0], kW, kH);
    for (int frame = 1; frame <= 30; ++frame)
    {
        FillAtlas(*t.system, t.font, frame);
        DrawData dd;
        dd.displaySize = Vec2(kW, kH);
        queue.Compose(dd);   // the label: still the queue's latest
        ESIA_CHECK(dd.lists.size() == 1);
    }
    DrawData last;
    last.displaySize = Vec2(kW, kH);
    queue.Compose(last);
    ESIA_CHECK(last.lists.size() == 1);
    if (last.lists.size() != 1)
        return;
    const std::vector<std::uint8_t> after = RenderAlone(renderer, device, t.textures, *last.lists[0], kW, kH);
    int differ = 0;
    for (std::size_t i = 0; i < after.size() && i < before.size(); ++i)
        differ += after[i] != before[i];
    std::printf("  %d bytes differ\n", differ);
    ESIA_CHECK(!before.empty() && after == before);
}

ESIA_TEST(Threads, ListsOfTwoQueuesOnOneThreadKeepTheirGlyphs)
{
    // A thread draws a label into one queue once, and ever new glyphs into another every tick (small pages: the atlas
    // starts over again and again). The label's list, drawn in the same batches as the other queue's, keeps its glyphs.
    constexpr int kW = 240, kH = 48, kTicks = 30;
    rhi::HeadlessDevice device;
    if (!GpuDevice(device, kW, kH))
    {
        std::printf("  skipped: no GPU device here\n");
        return;
    }
    text::FreeTypeDesc desc;
    desc.atlasPageSize = 256;
    desc.atlasMaxPages = 1;
    Text t(desc);
    render::Renderer renderer(*device.device);
    DrawQueue ticks({t.system.get(), t.font}), labels({t.system.get(), t.font});
    std::atomic<int> drawn{0}, composed{0};
    std::atomic<bool> done{false};
    std::thread drawer([&] {
        ticks.Commit();
        labels.Commit();
        for (int tick = 0; tick < kTicks; ++tick)
        {
            for (int i = 0; i < 40; ++i)
            {
                char buf[32];
                std::snprintf(buf, sizeof buf, "%d", tick * 1000 + i * 37);
                ticks.AddText(text::FontRef{t.font.id, 10.0f + (float)((tick * 7 + i) % 30)}, Vec2(0.0f, (float)i), Col32(255, 255, 255), buf);
                if (tick == 0 && i == 20)
                    labels.AddText(Vec2(4, 8), Col32(255, 255, 255), kLabel);   // in the middle of the other's batch
            }
            if (tick == 0)
                labels.Commit();
            ticks.Commit();
            drawn = tick + 1;
            while (composed.load() < tick + 1)
                std::this_thread::yield();   // the render thread took it, and let the tick before go
        }
        while (!done.load())
            std::this_thread::yield();   // (running while the render thread looks: an ended thread's drawing goes)
    });
    std::vector<std::uint8_t> before;
    for (int tick = 0; tick < kTicks; ++tick)
    {
        while (drawn.load() < tick + 1)
            std::this_thread::yield();
        DrawData frame;
        frame.displaySize = Vec2(kW, kH);
        ticks.Compose(frame);
        ESIA_CHECK(renderer.Render(frame, &t.textures, device.target));
        DrawData label;
        label.displaySize = Vec2(kW, kH);
        labels.Compose(label);
        ESIA_CHECK(label.lists.size() == 1);
        if (tick == 0 && label.lists.size() == 1)
            before = RenderAlone(renderer, device, t.textures, *label.lists[0], kW, kH);
        composed = tick + 1;
    }
    DrawData label;
    label.displaySize = Vec2(kW, kH);
    labels.Compose(label);
    ESIA_CHECK(label.lists.size() == 1);
    if (label.lists.size() == 1)
    {
        const std::vector<std::uint8_t> after = RenderAlone(renderer, device, t.textures, *label.lists[0], kW, kH);
        int differ = 0;
        for (std::size_t i = 0; i < after.size() && i < before.size(); ++i)
            differ += after[i] != before[i];
        std::printf("  %d bytes differ\n", differ);
        ESIA_CHECK(!before.empty() && after == before);
    }
    done = true;
    drawer.join();
}
