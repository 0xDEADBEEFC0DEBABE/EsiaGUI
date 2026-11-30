// Esia - the C API (include/esia/c/esia.h) against the C++ API: the scene of scene.c drawn through the C API (the
// shared library) and again through the C++ Painter (CppScene, Esia's static libraries in this test) must give the
// same draw lists byte for byte (DrawList::ContentHash) and, rendered on every backend this machine runs, the same
// pixels; so must drawing from other threads through the C API's draw queue and through esia::DrawQueue. Plus the
// API's own rules: errors, versioned structs, NULL handles.
#include "esia_test.hpp"
#include "scene.h"

#include "esia/core/draw_list.hpp"
#include "esia/core/texture.hpp"
#include "esia/render/draw_queue.hpp"
#include "esia/render/painter.hpp"
#include "esia/render/renderer.hpp"
#include "esia/rhi/backend_registry.hpp"
#include "esia/svg/svg.hpp"
#include "esia/text/freetype.hpp"

#include <algorithm>
#include <atomic>
#include <cinttypes>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace esia;

namespace
{
    const std::string kFonts = ESIA_TEST_FONT_DIR;

    std::vector<std::uint8_t> Checker()
    {
        std::vector<std::uint8_t> px(4 * 4 * 4);
        for (int y = 0; y < 4; ++y)
            for (int x = 0; x < 4; ++x)
            {
                std::uint8_t* p = &px[(std::size_t)(y * 4 + x) * 4];
                const bool on = ((x + y) & 1) != 0;
                p[0] = on ? 255 : 30;
                p[1] = on ? 200 : 60;
                p[2] = on ? 40 : 160;
                p[3] = 255;
            }
        return px;
    }

    // ---------------------------------------------------------------- the scene through the C API
    struct CSide
    {
        esia_textures* textures = nullptr;
        esia_text* text = nullptr;
        esia_c_test_assets assets{};
        esia_draw_list* list = nullptr;
        esia_painter* painter = nullptr;

        bool Init()
        {
            textures = esia_textures_create();
            text = esia_text_create(textures, nullptr);
            if (!text)
                return false;
            const esia_font_id droid = esia_text_add_font_file(text, (kFonts + "/DroidSans.ttf").c_str(), 0);
            const esia_font_id cjk = esia_text_add_font_file(text, (kFonts + "/NotoSansSC-Subset.otf").c_str(), 0);
            esia_text_add_fallback(text, cjk);
            assets.font = {droid, 16.0f};
            assets.small = {droid, 12.0f};
            const std::vector<std::uint8_t> px = Checker();
            assets.image = esia_texture_create(textures, ESIA_TEXTURE_RGBA8, 4, 4, px.data(), 0);
            assets.svg = esia_svg_parse(esia_c_test_svg(), -1);
            assets.atlas = esia_svg_atlas_create(textures, 0, 0);
            list = esia_draw_list_create();
            painter = esia_painter_create(nullptr, nullptr);
            return droid && cjk && assets.image && assets.svg && assets.atlas && list && painter;
        }

        void Draw(int frame)
        {
            esia_text_new_frame(text, 1.0f, frame / 60.0);
            esia_svg_atlas_begin_frame(assets.atlas);
            esia_draw_list_reset(list, esia_rect_xywh(0, 0, 320, 240));
            esia_painter_env env;
            esia_painter_env_init(&env);
            env.text = text;
            esia_painter_reset(painter, list, &env);
            esia_c_test_scene(painter, &assets, frame);
            esia_painter_reset(painter, nullptr, nullptr);
        }

        ~CSide()
        {
            esia_painter_destroy(painter);
            esia_draw_list_destroy(list);
            esia_svg_atlas_destroy(assets.atlas);
            esia_svg_destroy(assets.svg);
            esia_text_destroy(text);
            esia_textures_destroy(textures);
        }
    };

    // ---------------------------------------------------------------- the scene through the C++ API
    struct CppAssets
    {
        text::FontRef font, small;
        TextureId image = 0;
        svg::Document svg;
        svg::Atlas* atlas = nullptr;
    };

    Rect Xywh(float x, float y, float w, float h) { return Rect::FromSize(Vec2(x, y), Vec2(w, h)); }

    // scene.c, through the C++ Painter
    void CppScene(Painter& p, const CppAssets& a, int frame)
    {
        const float t = (float)frame / 60.0f;
        p.Rect(Xywh(0, 0, 320, 240), Style().Fill(Paint::Linear(Color::Hex(0x1E3A8A, 1.0f), Color::Hex(0x9D174D, 1.0f), 35.0f)));
        p.Rect(Xywh(16, 16, 130, 84), Style()
                                          .Radius(14.0f)
                                          .Fill(Color(0.95f, 0.95f, 0.97f, 1.0f))
                                          .Stroke(1.5f, Color(0, 0, 0, 0.25f), 0.0f)
                                          .Shadow(Color(0, 0, 0, 0.35f), 12.0f, Vec2(0, 4), 0.0f));
        GlassMaterial g;
        g.blur = 6.0f;
        g.tint = Color(1, 1, 1, 0.2f);
        p.Rect(Xywh(164 + 4.0f * t, 16, 140, 84), Style().Radius(20.0f).Glass(g));

        p.Circle(Vec2(40, 130), 14.0f, Style().Fill(Color::Hex(0x34C759, 1.0f)).Glow(Color::Hex(0x34C759, 1.0f), 10.0f, 0.8f));
        const Style orange = Style().Fill(Color::Hex(0xFF9F0A, 1.0f));
        p.Capsule(Xywh(64, 120, 60, 20), orange);
        p.Arc(Vec2(150, 130), 12.0f, 4.0f, 0.0f, 4.0f, orange);
        p.Ring(Vec2(185, 130), 12.0f, 3.0f, orange);
        p.Star(Vec2(220, 130), 13.0f, 6.0f, 5, 0.0f, orange);
        p.RegularPolygon(Vec2(255, 130), 12.0f, 6, 0.0f, orange);
        const Vec2 tri[3] = {Vec2(276, 118), Vec2(304, 124), Vec2(290, 144)};
        p.Polygon(tri, 3, orange);
        p.Line(Vec2(16, 160), Vec2(120, 170), 3.0f, orange);
        p.Line(Vec2(16, 172), Vec2(120, 182), 2.0f, Color(1, 1, 1, 0.8f));
        p.FillRect(Xywh(130, 158, 30, 12), Color(0.2f, 0.6f, 1.0f, 1.0f), 0.0f);
        p.FillRound(Xywh(166, 158, 30, 12), 6.0f, Color(1.0f, 0.3f, 0.3f, 1.0f), -1.0f);
        p.HLine(130, 196, 176.0f, Color(1, 1, 1, 0.5f), 1.0f);

        const Vec2 pts[6] = {Vec2(204, 182), Vec2(220, 160 + 6.0f * t), Vec2(236, 176), Vec2(252, 158), Vec2(268, 170), Vec2(300, 162)};
        p.Polyline(pts, 6, 2.0f, Color(1, 0.85f, 0.2f, 1.0f), 0);
        p.Polyline(pts, 6, 1.5f, Style().Fill(Color(0.4f, 0.8f, 1.0f, 1.0f)), PolylineFlags_Smooth);
        p.Area(pts, 6, 190.0f, Style().Fill(Paint::Linear(Color(0.4f, 0.8f, 1.0f, 0.5f), Color(0.4f, 0.8f, 1.0f, 0.0f), 90.0f)), 0);
        p.Sector(Vec2(40, 210), 8.0f, 18.0f, 0.0f, 2.5f, Color::Hex(0xBF5AF2, 1.0f), 1.0f);
        const int starts[3] = {0, 3, 6};
        p.Polylines(pts, starts, 2, 2.5f, Style().Fill(Color(1, 1, 1, 0.9f)), 0);

        const Vec2 size = p.Text(Vec2(28, 28), a.font, Color(0.1f, 0.1f, 0.12f, 1.0f), "Esia C API", 0.0f, 0);
        p.Text(Vec2(28, 28 + size.y), a.small, Color(0.3f, 0.3f, 0.35f, 1.0f), "Hello, \xE6\xB6\xB2\xE6\x80\x81\xE7\x8E\xBB\xE7\x92\x83", 0.0f, 0);
        p.TextBox(Xywh(164, 16, 140, 84), Vec2(0.5f, 0.5f), a.font, Color(1, 1, 1, 1), "Glass and a long title", text::TextFlags_Ellipsis);
        p.Text(Vec2(70, 196), a.font, Style().Fill(Color(1, 1, 1, 1)).Stroke(1.0f, Color(0, 0, 0, 0.6f), 1.0f), "Styled", 0.0f, 0);
        p.SetTextOutline(text::TextOutline{1.0f, Color(0, 0, 0, 0.8f)});
        p.Text(Vec2(150, 196), a.small, Color(1, 1, 1, 1), "outlined", 0.0f, text::TextFlags_PixelSnap);
        p.SetTextOutline(text::TextOutline{0.0f, Color(0, 0, 0, 1)});

        p.Image(a.image, Xywh(232, 192, 32, 32), 8.0f, Color(1, 1, 1, 1), Vec2(0, 0), Vec2(1, 1));
        svg::Draw(p, *a.atlas, a.svg, Xywh(272, 192, 32, 32), Color::Hex(0xFFD60A, 1.0f), false);

        p.PushClip(Xywh(16, 104, 60, 10), true);
        p.FillRect(Xywh(0, 100, 320, 20), Color(1, 1, 1, 0.3f), 0.0f);
        p.PopClip();
        p.PushMask(Xywh(84, 104, 60, 10), 5.0f);
        p.Rect(Xywh(80, 100, 70, 20), Style().Fill(Color(1, 1, 0, 0.6f)));
        p.PopMask();
        p.PushScale(Vec2(180, 110), 1.0f + 0.1f * t);
        p.Rect(Xywh(160, 104, 40, 12), Style().Radius(4.0f).Fill(Color(0, 1, 1, 0.7f)));
        p.PopScale();
        p.BeginBlurLayer(2.0f + t, 0.9f);
        p.Circle(Vec2(232, 110), 6.0f, Style().Fill(Color(1, 0.4f, 0.7f, 1.0f)));
        p.EndBlurLayer();
        p.BeginGlowLayer(Color(0.3f, 0.6f, 1.0f, 0.5f), 8.0f, 1.0f, 1.0f);
        p.Line(Vec2(250, 110), Vec2(300, 110), 2.0f, Color(0.6f, 0.8f, 1.0f, 1.0f));
        p.EndGlowLayer();
    }

    struct CppSide
    {
        TextureRegistry textures;
        std::unique_ptr<text::TextSystem> text;
        CppAssets assets;
        std::unique_ptr<svg::Atlas> atlas;
        DrawList list;

        bool Init()
        {
            text = text::CreateFreeTypeTextSystem(textures);
            if (!text)
                return false;
            const text::FontId droid = text->AddFontFile((kFonts + "/DroidSans.ttf").c_str());
            const text::FontId cjk = text->AddFontFile((kFonts + "/NotoSansSC-Subset.otf").c_str());
            text->AddFallback(cjk);
            assets.font = {droid, 16.0f};
            assets.small = {droid, 12.0f};
            const std::vector<std::uint8_t> px = Checker();
            TextureInfo info;
            info.format = TextureFormat::RGBA8;
            info.width = info.height = 4;
            assets.image = textures.Create(info, px.data());
            assets.svg = svg::Document::Parse(esia_c_test_svg());
            atlas = std::make_unique<svg::Atlas>(textures, 1024, 4);
            assets.atlas = atlas.get();
            return droid && cjk && assets.image && !assets.svg.Empty();
        }

        void Draw(int frame)
        {
            text->NewFrame({1.0f, frame / 60.0});
            atlas->BeginFrame();
            list.Reset(Rect(0, 0, 320, 240));
            PainterEnv env;
            env.text = text.get();
            Painter p(list, env);
            CppScene(p, assets, frame);
        }
    };

    std::uint64_t PixelHash(const std::vector<std::uint8_t>& px)
    {
        std::uint64_t h = 14695981039346656037ull;
        for (std::uint8_t b : px)
            h = (h ^ b) * 1099511628211ull;
        return h;
    }
}

ESIA_TEST(CApi, Library)
{
    ESIA_CHECK(esia_api_version() == (uint32_t)ESIA_API_VERSION);
    ESIA_CHECK(std::strlen(esia_version_string()) > 0);
    bool null = false;
    for (int32_t i = 0; esia_backend_name(i); ++i)
        null = null || std::strcmp(esia_backend_name(i), "null") == 0;
    ESIA_CHECK(null);
    ESIA_CHECK(esia_backend_name(-1) == nullptr);

    // failures say why, per thread; NULL handles are ignored
    esia_clear_error();
    ESIA_CHECK(std::strcmp(esia_last_error(), "") == 0);
    esia_textures* textures = esia_textures_create();
    esia_text* text = esia_text_create(textures, nullptr);
    ESIA_CHECK(text != nullptr);
    ESIA_CHECK(esia_text_add_font_file(text, "no such font.ttf", 0) == 0);
    ESIA_CHECK(std::strlen(esia_last_error()) > 0);
    ESIA_CHECK(esia_text_set_rendering(text, "no-such-setting") == ESIA_FALSE);
    ESIA_CHECK(esia_text_set_rendering(text, "light") == ESIA_TRUE);
    ESIA_CHECK(esia_svg_parse("not svg", -1) == nullptr);
    ESIA_CHECK(esia_device_create_headless("no such backend", nullptr, nullptr) == nullptr);
    // no backend named: the platform's best that runs here (a GPU or a software rasterizer, never the null device)
    esia_target autoTarget = 0;
    if (esia_device* best = esia_device_create_headless(nullptr, nullptr, &autoTarget))
    {
        ESIA_CHECK(std::strcmp(esia_device_backend(best), "null") != 0 && autoTarget != 0);
        std::printf("  auto: %s (%s)\n", esia_device_backend(best), esia_device_adapter(best));
        esia_device_destroy(best);
    }
    ESIA_CHECK(esia_texture_create(textures, 7, 4, 4, nullptr, 0) == 0);
    esia_painter_rect(nullptr, esia_rect_xywh(0, 0, 1, 1), nullptr);
    esia_draw_list_destroy(nullptr);
    esia_device_destroy(nullptr);
    esia_text_destroy(text);
    esia_textures_destroy(textures);
}

ESIA_TEST(CApi, DrawsAsCpp)
{
    CSide c;
    CppSide cpp;
    ESIA_CHECK(c.Init());
    ESIA_CHECK(cpp.Init());
    for (int frame = 0; frame < 3; ++frame)
    {
        c.Draw(frame);
        cpp.Draw(frame);
        esia_draw_list_counts n;
        esia_draw_list_counts_get(c.list, &n);
        ESIA_CHECK(n.vertices == cpp.list.Vertices().size());
        ESIA_CHECK(n.quads == cpp.list.Quads().size());
        ESIA_CHECK(n.fx_instances == cpp.list.FxInstances().size());
        ESIA_CHECK(n.commands == cpp.list.Commands().size());
        ESIA_CHECK(n.layers == cpp.list.Layers().size() && n.layers == 2);
        ESIA_CHECK(n.fx_instances > 20 && n.quads > 20);   // the scene drew shapes and text
        ESIA_CHECK(esia_draw_list_hash(c.list) == cpp.list.ContentHash());
    }
}

ESIA_TEST(CApi, VersionedStructs)
{
    // a caller built against an older header passes a shorter esia_style: the fields after its size take their
    // defaults (here the glass, which the old caller did not know) - the draw of a style without them
    CSide c;
    ESIA_CHECK(c.Init());
    esia_painter_env env;
    esia_painter_env_init(&env);
    auto drawWith = [&](const esia_style& s) {
        esia_draw_list_reset(c.list, esia_rect_xywh(0, 0, 320, 240));
        esia_painter_reset(c.painter, c.list, &env);
        esia_painter_rect(c.painter, esia_rect_xywh(10, 10, 100, 50), &s);
        esia_painter_reset(c.painter, nullptr, nullptr);
        return esia_draw_list_hash(c.list);
    };
    esia_style plain;
    esia_style_init(&plain);
    esia_style_radius(&plain, 8.0f);
    esia_style_fill(&plain, esia_rgba(1, 0, 0, 1));
    esia_style older = plain;
    esia_style_glass(&older, nullptr);
    older.size = (uint32_t)offsetof(esia_style, has_glass);
    ESIA_CHECK(drawWith(older) == drawWith(plain));
    esia_style newer = plain;
    esia_style_glass(&newer, nullptr);
    ESIA_CHECK(drawWith(newer) != drawWith(plain));

    // a desc too (NULL = every default)
    esia_painter_env shortEnv = env;
    shortEnv.alpha = 0.25f;
    shortEnv.size = (uint32_t)offsetof(esia_painter_env, alpha);
    esia_painter_env_init(&env);
    const std::uint64_t defaults = drawWith(plain);
    env = shortEnv;
    ESIA_CHECK(drawWith(plain) == defaults);
}

ESIA_TEST(CApi, RendersAsCpp)
{
    // The C API's device, renderer and readback give the C++ API's pixels: on the backend ESIA_C_API_BACKEND names
    // (ctest: esia_c_api_render_<backend>, one test each, so CI leaves out what its runners cannot run), on none for
    // "none" (esia_c_api_tests), on every one this machine runs when it is not set.
    const char* only = std::getenv("ESIA_C_API_BACKEND");
    rhi::RegisterBuiltinBackends();
    int compared = 0;
    for (int32_t i = 0; const char* name = esia_backend_name(i); ++i)
    {
        if (std::strcmp(name, "null") == 0 || (only && *only && std::strcmp(only, name) != 0))
            continue;
        esia_headless_desc hd;
        esia_headless_desc_init(&hd);
        hd.width = 320;
        hd.height = 240;
        esia_target cTarget = 0;
        esia_device* cDevice = esia_device_create_headless(name, &hd, &cTarget);
        if (!cDevice)
        {
            std::printf("  %s: skipped (%s)\n", name, esia_last_error());
            continue;
        }
        const rhi::BackendInfo* info = rhi::FindBackend(name);
        rhi::HeadlessDesc chd;
        chd.width = 320;
        chd.height = 240;
        std::string error;
        rhi::HeadlessDevice h = info ? info->createHeadless(chd, error) : rhi::HeadlessDevice{};
        ESIA_CHECK(h.device != nullptr);
        if (!h.device)
        {
            esia_device_destroy(cDevice);
            continue;
        }
        CSide c;
        CppSide cpp;
        ESIA_CHECK(c.Init() && cpp.Init());
        esia_renderer* cRenderer = esia_renderer_create(cDevice);
        render::Renderer cppRenderer(*h.device);
        std::vector<std::uint8_t> cPixels((std::size_t)320 * 240 * 4), cppPixels;
        bool same = true;
        for (int frame = 0; frame < 3; ++frame)
        {
            c.Draw(frame);
            cpp.Draw(frame);
            esia_frame f;
            esia_draw_list* lists[1] = {c.list};
            esia_frame_init(&f, lists, 1, 320, 240);
            f.time = frame / 60.0;
            f.delta_time = 1.0f / 60.0f;
            ESIA_CHECK(esia_renderer_render(cRenderer, &f, c.textures, cTarget, nullptr) == ESIA_TRUE);
            DrawData dd;
            dd.lists.push_back(&cpp.list);
            dd.displaySize = Vec2(320, 240);
            dd.time = frame / 60.0;
            dd.deltaTime = 1.0f / 60.0f;
            ESIA_CHECK(cppRenderer.Render(dd, &cpp.textures, h.target));
            if (!h.device->GetCaps().readback)
                continue;
            ESIA_CHECK(esia_device_read_pixels(cDevice, cTarget, 0, 0, 320, 240, cPixels.data(), cPixels.size()) == ESIA_TRUE);
            ESIA_CHECK(h.device->ReadPixels(h.target, rhi::IRect{0, 0, 320, 240}, cppPixels));
            same = same && cPixels == cppPixels;
            if (frame == 2)
                std::printf("  %s (%s): pixels %s, hash %016" PRIx64 "\n", name, esia_device_adapter(cDevice),
                            cPixels == cppPixels ? "equal" : "DIFFER", PixelHash(cPixels));
        }
        esia_render_stats stats;
        esia_renderer_stats(cRenderer, &stats);
        ESIA_CHECK(stats.blur_layers + stats.direct_blur_layers == 1 && stats.glow_layers == 1);
        ESIA_CHECK(same);
        ++compared;
        esia_renderer_destroy(cRenderer);
        esia_device_destroy(cDevice);
    }
    std::printf("  %d backends compared\n", compared);
}

namespace
{
    // scene.c's esia_c_test_queue, through the C++ DrawQueue
    void QueueDrawingCpp(DrawQueue& q, int k)
    {
        q.SetOrder(k);
        const float y = 12.0f + 112.0f * (float)k;
        q.AddRectFilled(Vec2(10, y), Vec2(150, y + 96), 0xFF3A2A1Eu, 12.0f, 0);
        q.AddRect(Vec2(10, y), Vec2(150, y + 96), 0x80FFFFFFu, 12.0f, 0, 1.5f);
        q.AddCircleFilled(Vec2(36, y + 30), 14.0f, 0xFF59C734u, 0);
        q.AddCircle(Vec2(36, y + 70), 12.0f, 0xFF0A9FFFu, 0, 2.0f);
        q.AddLine(Vec2(60, y + 80), Vec2(140, y + 88), 0xFF0A9FFFu, 2.0f);
        const Vec2 pts[4] = {Vec2(170, y + 10), Vec2(200, y + 60), Vec2(230, y + 20), Vec2(300, y + 70)};
        q.AddPolyline(pts, 4, 0xFF0AD6FFu, 0, 2.0f);
        q.AddTriangle(Vec2(170, y + 90), Vec2(200, y + 90), Vec2(185, y + 70), 0xFFFFFFFFu, 1.0f);
        q.AddTriangleFilled(Vec2(250, y + 90), Vec2(300, y + 90), Vec2(275, y + 60), 0xFFF25ABFu);
        char label[48];
        std::snprintf(label, sizeof label, "thread %d \xE6\xB6\xB2\xE6\x80\x81", k);
        q.AddText(Vec2(60, y + 22), 0xFFFFFFFFu, label);
        q.Paint().Rect(Xywh(60, y + 50, 70, 14), Style().Radius(6.0f).Fill(Color(0.2f, 0.6f, 1.0f, 0.8f)));
    }
}

ESIA_TEST(CApi, RendersAsCppDrawQueue)
{
    // Two threads draw through the C API's draw queue, two through esia::DrawQueue; the render thread renders what they
    // published over a background: the same pixels - on the backend ESIA_C_API_BACKEND names, as RendersAsCpp (with
    // "none": the queues are drawn through and composed on the null device, nothing compared).
    const char* only = std::getenv("ESIA_C_API_BACKEND");
    const bool none = only && std::strcmp(only, "none") == 0;
    rhi::RegisterBuiltinBackends();
    for (int32_t i = 0; const char* name = esia_backend_name(i); ++i)
    {
        const bool isNull = std::strcmp(name, "null") == 0;
        if (none ? !isNull : (isNull || (only && *only && std::strcmp(only, name) != 0)))
            continue;
        esia_headless_desc hd;
        esia_headless_desc_init(&hd);
        hd.width = 320;
        hd.height = 240;
        esia_target cTarget = 0;
        esia_device* cDevice = esia_device_create_headless(name, &hd, &cTarget);
        if (!cDevice)
        {
            std::printf("  %s: skipped (%s)\n", name, esia_last_error());
            continue;
        }
        const rhi::BackendInfo* info = rhi::FindBackend(name);
        rhi::HeadlessDesc chd;
        chd.width = 320;
        chd.height = 240;
        std::string error;
        rhi::HeadlessDevice h = info ? info->createHeadless(chd, error) : rhi::HeadlessDevice{};
        ESIA_CHECK(h.device != nullptr);
        if (!h.device)
        {
            esia_device_destroy(cDevice);
            continue;
        }
        CSide c;
        CppSide cpp;
        ESIA_CHECK(c.Init() && cpp.Init());
        esia_renderer* cRenderer = esia_renderer_create(cDevice);
        render::Renderer cppRenderer(*h.device);

        esia_draw_queue_desc qd;
        esia_draw_queue_desc_init(&qd);
        qd.text = c.text;
        qd.font = c.assets.font;
        esia_draw_queue* cq = esia_draw_queue_create(&qd);
        ESIA_CHECK(cq != nullptr);
        DrawQueueDesc cppDesc;
        cppDesc.text = cpp.text.get();
        cppDesc.font = cpp.assets.font;
        auto cppq = std::make_unique<DrawQueue>(cppDesc);

        // The threads draw before the render thread's first frame (a queue's first frame has no bounds), and stay until
        // their drawing was rendered (a queue drops the threads that ended).
        std::atomic<bool> cRendered{false}, cppRendered{false};
        std::atomic<int> drawn{0};
        std::vector<std::thread> threads;
        for (int k = 0; k < 2; ++k)
        {
            threads.emplace_back([&, k] {
                esia_draw_queue_commit(cq);   // (before drawing: this thread's batches end at its commits only)
                esia_c_test_queue(cq, k);
                esia_draw_queue_commit(cq);
                ++drawn;
                while (!cRendered.load())
                    std::this_thread::yield();
            });
            threads.emplace_back([&, k] {
                cppq->Commit();
                QueueDrawingCpp(*cppq, k);
                cppq->Commit();
                ++drawn;
                while (!cppRendered.load())
                    std::this_thread::yield();
            });
        }
        while (drawn.load() < 4)
            std::this_thread::yield();

        // a background on each side, the queue's drawing over it
        esia_draw_list_reset(c.list, esia_rect_xywh(0, 0, 320, 240));
        esia_painter_reset(c.painter, c.list, nullptr);
        esia_painter_fill_rect(c.painter, esia_rect_xywh(0, 0, 320, 240), esia_rgba(0.08f, 0.08f, 0.1f, 1.0f), 0.0f);
        esia_painter_reset(c.painter, nullptr, nullptr);
        esia_frame f;
        esia_draw_list* lists[1] = {c.list};
        esia_frame_init(&f, lists, 1, 320, 240);
        ESIA_CHECK(esia_renderer_render_queue(cRenderer, &f, cq, c.textures, cTarget, nullptr) == ESIA_TRUE);
        ESIA_CHECK(esia_draw_queue_threads(cq) == 2);
        cRendered = true;

        cpp.list.Reset(Rect(0, 0, 320, 240));
        Painter(cpp.list).FillRect(Rect(0, 0, 320, 240), Color(0.08f, 0.08f, 0.1f, 1.0f), 0.0f);
        DrawData dd;
        dd.lists.push_back(&cpp.list);
        dd.displaySize = Vec2(320, 240);
        cppq->Compose(dd);
        ESIA_CHECK(dd.lists.size() == 3 && cppq->Threads() == 2);
        ESIA_CHECK(cppRenderer.Render(dd, &cpp.textures, h.target));
        cppRendered = true;
        for (std::thread& t : threads)
            t.join();

        if (!none && h.device->GetCaps().readback)
        {
            std::vector<std::uint8_t> cPixels((std::size_t)320 * 240 * 4), cppPixels;
            ESIA_CHECK(esia_device_read_pixels(cDevice, cTarget, 0, 0, 320, 240, cPixels.data(), cPixels.size()) == ESIA_TRUE);
            ESIA_CHECK(h.device->ReadPixels(h.target, rhi::IRect{0, 0, 320, 240}, cppPixels));
            ESIA_CHECK(cPixels == cppPixels);
            if (cPixels.size() == cppPixels.size() && cPixels != cppPixels)
            {
                std::size_t n = 0, first = 0;
                int most = 0;
                for (std::size_t b = 0; b < cPixels.size(); ++b)
                    if (const int d = std::abs((int)cPixels[b] - (int)cppPixels[b]); d > 0)
                    {
                        first = n++ == 0 ? b : first;
                        most = std::max(most, d);
                    }
                std::printf("  %s: %zu bytes differ, at most by %d, the first at pixel (%zu, %zu)\n", name, n, most, (first / 4) % 320, (first / 4) / 320);
            }
            // and both threads' drawing shows - drawn before the first frame - over the background (20, 20, 26): inside
            // each thread's filled card (30, 42, 58), clear of what is drawn on it
            for (const int y : {100, 212})
            {
                const std::uint8_t* px = &cPixels[((std::size_t)y * 320 + 20) * 4];
                ESIA_CHECK(px[0] >= 26 && px[0] <= 34 && px[1] >= 38 && px[1] <= 46 && px[2] >= 54 && px[2] <= 62);
            }
            std::printf("  %s (%s): draw queue pixels %s, hash %016" PRIx64 "\n", name, esia_device_adapter(cDevice),
                        cPixels == cppPixels ? "equal" : "DIFFER", PixelHash(cPixels));
        }
        // the queues before their text systems, the renderers before their devices
        esia_draw_queue_destroy(cq);
        cppq.reset();
        esia_renderer_destroy(cRenderer);
        esia_device_destroy(cDevice);
    }
}

ESIA_TEST(CApi, QueuePainterServesEveryThread)
{
    // One handle, taken once, for every thread and every batch: each call through it draws into the calling thread's
    // batch (a thread that published draws on with it, never through a Painter its publish destroyed); destroying it
    // does nothing, resetting it is refused; short-lived threads use it too.
    rhi::RegisterBuiltinBackends();
    esia_headless_desc hd;
    esia_headless_desc_init(&hd);
    hd.width = 64;
    hd.height = 64;
    esia_target target = 0;
    esia_device* device = esia_device_create_headless("null", &hd, &target);
    ESIA_CHECK(device != nullptr);
    if (!device)
        return;
    esia_textures* textures = esia_textures_create();
    esia_renderer* renderer = esia_renderer_create(device);
    esia_draw_list* background = esia_draw_list_create();
    esia_draw_list_reset(background, esia_rect_xywh(0, 0, 64, 64));
    esia_draw_queue_desc qd;
    esia_draw_queue_desc_init(&qd);
    esia_draw_queue* q = esia_draw_queue_create(&qd);   // shapes only
    esia_painter* p = esia_draw_queue_painter(q);
    ESIA_CHECK(p != nullptr && esia_draw_queue_painter(q) == p);
    esia_painter_destroy(p);   // the queue's: nothing happens
    esia_painter_reset(p, background, nullptr);
    ESIA_CHECK(std::strlen(esia_last_error()) > 0);   // refused

    auto render = [&] {
        esia_frame f;
        esia_draw_list* lists[1] = {background};
        esia_frame_init(&f, lists, 1, 64, 64);
        return esia_renderer_render_queue(renderer, &f, q, textures, target, nullptr) == ESIA_TRUE;
    };
    constexpr int kThreads = 4, kBatches = 30;
    std::atomic<int> done{0};
    std::atomic<bool> looked{false};
    std::vector<std::thread> threads;
    for (int k = 0; k < kThreads; ++k)
        threads.emplace_back([&, k] {
            esia_style s;
            esia_style_init(&s);
            esia_style_fill(&s, esia_rgba(1, 1, 1, 1));
            esia_draw_queue_commit(q);
            for (int b = 0; b < kBatches; ++b)
            {
                for (int i = 0; i <= k; ++i)
                    esia_painter_rect(p, esia_rect_xywh(8.0f * (float)i, 8.0f * (float)k, 6, 6), &s);
                esia_draw_queue_commit(q);
            }
            ++done;
            while (!looked.load())
                std::this_thread::yield();   // (running until composed: an ended thread's drawing goes)
        });
    int frames = 0;
    while (done.load() < kThreads)
    {
        ESIA_CHECK(render());
        ++frames;
    }
    ESIA_CHECK(render());
    ESIA_CHECK(esia_draw_queue_threads(q) == kThreads);
    looked = true;
    for (std::thread& t : threads)
        t.join();
    // threads that come and go, each drawing once through the same handle
    for (int round = 0; round < 8; ++round)
    {
        std::vector<std::thread> wave;
        for (int k = 0; k < 8; ++k)
            wave.emplace_back([&] {
                esia_style s;
                esia_style_init(&s);
                esia_style_fill(&s, esia_rgba(0, 1, 0, 1));
                esia_painter_rect(p, esia_rect_xywh(1, 1, 4, 4), &s);
                esia_draw_queue_commit(q);
            });
        for (std::thread& t : wave)
            t.join();
        ESIA_CHECK(render());
    }
    std::printf("  %d frames while %d threads drew %d batches each through one handle\n", frames, kThreads, kBatches);
    esia_draw_queue_destroy(q);
    esia_draw_list_destroy(background);
    esia_renderer_destroy(renderer);
    esia_textures_destroy(textures);
    esia_device_destroy(device);
}
