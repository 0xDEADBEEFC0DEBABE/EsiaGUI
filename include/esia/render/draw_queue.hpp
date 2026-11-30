// Esia - DrawQueue: drawing published from any thread to the thread that renders.
//
//   esia::DrawQueue g_render({&text, font});                 // one object for every thread
//   // any thread (a simulation thread, worker tasks, the render thread itself):
//   g_render.AddRect(min, max, IM_COL32(255, 69, 58, 255), 0.0f, 0, 1.5f);
//   g_render.AddText(pos, 0xFFFFFFFF, "HP 120");
//   // the render thread (a Present hook), every frame:
//   esia::DrawData dd = ctx.GetDrawData();                   // or DrawData of its own
//   g_render.Compose(dd);                                    // every thread's latest drawing, above (or below) dd's lists
//   renderer.Render(dd, &textures, target);
//
// Nothing else has to be called. Each thread draws into a list of its own, never another's, so threads never wait on
// each other while they draw, and the render thread always draws each thread's latest *complete* batch - never half of
// one - and keeps drawing it until a newer one comes (a thread that stops drawing leaves its last drawing up: Clear
// takes it down). Text, glass, glows and SVG work from every thread (the FreeType text system: text.hpp).
//
// What is automatic, and how to take it over:
//   * a thread's batch begins with its first call; it is published when the thread's next burst of drawing begins
//     after a pause (the queue learns the thread's rhythm). Commit() publishes it at once instead - the lowest latency:
//     call it where a tick's drawing ends - and from then on that thread's batches end only at its Commits. A thread
//     that draws only once, or now and then, commits: its last drawing would wait for its next;
//   * the render thread's own drawing (a Present hook calling AddText) is drawn in the same frame, like Dear ImGui's
//     background list;
//   * the frame's size, pixel density and clock come from the DrawData Compose composes into (SetFrame overrides it);
//   * threads draw in the order they first drew (SetOrder changes a thread's place); a thread that ended is dropped
//     (ReleaseThread drops the calling one at once); DrawQueueDesc::maxAge takes held drawings down after a while;
//   * a thread may draw into several queues: each list keeps the glyph pages it draws from for as long as it is up.
//
// Lifetime: the lists Compose adds stay valid until the next Compose. Destroy the queue after every thread stopped
// drawing through it and the last Render using its lists returned, and before the text system and atlases it uses.
#pragma once
#include "esia/core/draw_list.hpp"
#include "esia/render/painter.hpp"
#include <cstdint>
#include <memory>
#include <string_view>

namespace esia
{
    struct DrawQueueDesc
    {
        text::TextSystem* text = nullptr;   // the text system threads draw text with (null: shapes only)
        text::FontRef font;                 // AddText's font (the ImDrawList helpers)
        PainterEnv env;                     // what every thread's Painter draws with (env.text: `text`)
        double maxAge = 0.0;                // > 0: a thread's drawing older than this many seconds is not drawn
    };

    // What threads draw for: set from the DrawData Compose composes into, or by SetFrame (before the first Compose: no
    // bounds, one pixel per unit).
    struct DrawQueueFrame
    {
        Rect clip{0, 0, 0, 0};         // the lists' outermost clip (UI units)
        float pixelsPerUnit = 1.0f;    // RasterParams::pixelsPerUnit, PainterEnv::pixelScale
        double time = -1.0;            // RasterParams::time
    };

    // ImDrawList's colors: 0xAABBGGRR (IM_COL32(r, g, b, a) = r | g << 8 | b << 16 | a << 24).
    constexpr std::uint32_t Col32(int r, int g, int b, int a = 255)
    {
        return (std::uint32_t)r | ((std::uint32_t)g << 8) | ((std::uint32_t)b << 16) | ((std::uint32_t)a << 24);
    }

    class ESIA_API DrawQueue
    {
    public:
        explicit DrawQueue(const DrawQueueDesc& desc = {});
        ~DrawQueue();
        DrawQueue(const DrawQueue&) = delete;
        DrawQueue& operator=(const DrawQueue&) = delete;

        // ---- any thread: its own drawing
        DrawList& List();      // the calling thread's list (its batch begins here if none is open)
        Painter& Paint();      // a Painter over it, with DrawQueueDesc::env
        void Commit();         // publishes the calling thread's batch now; its batches end only here from then on (a
                               // Commit before drawing only sets that)
        void Discard();        // drops the batch being drawn (nothing published)
        void Clear();          // publishes nothing: the calling thread's drawing goes
        void SetOrder(int order);   // the calling thread's place among the others (ascending; default 0, then first come)
        void ReleaseThread();       // forgets the calling thread (its drawing goes)

        // ---- the render thread
        void SetFrame(const DrawQueueFrame& frame);
        enum class Place : std::uint8_t
        {
            Above,   // over the lists already in `dd` (an overlay over the UI)
            Below,   // under them
        };
        // Adds every thread's latest published list to dd.lists (by order). The calling thread's own batch is committed
        // first: it is drawn this frame. Lists no longer drawn are let go (their glyph pages unpinned).
        void Compose(DrawData& dd, Place place = Place::Above);
        int Threads() const;   // threads with drawing up (diagnostics)

        // ---- Dear ImGui's ImDrawList, on the calling thread's list: same names, arguments and colors (0xAABBGGRR; Color
        // too). `segments` is ignored: Esia's shapes are exact. Rectangles, circles and lines batch with the text.
        void AddLine(Vec2 a, Vec2 b, std::uint32_t col, float thickness = 1.0f);
        void AddRect(Vec2 min, Vec2 max, std::uint32_t col, float rounding = 0.0f, int flags = 0, float thickness = 1.0f);
        void AddRectFilled(Vec2 min, Vec2 max, std::uint32_t col, float rounding = 0.0f, int flags = 0);
        void AddCircle(Vec2 center, float radius, std::uint32_t col, int segments = 0, float thickness = 1.0f);
        void AddCircleFilled(Vec2 center, float radius, std::uint32_t col, int segments = 0);
        void AddTriangle(Vec2 a, Vec2 b, Vec2 c, std::uint32_t col, float thickness = 1.0f);
        void AddTriangleFilled(Vec2 a, Vec2 b, Vec2 c, std::uint32_t col);
        void AddPolyline(const Vec2* points, int count, std::uint32_t col, int flags = 0, float thickness = 1.0f);
        void AddText(Vec2 pos, std::uint32_t col, std::string_view text);
        void AddText(text::FontRef font, Vec2 pos, std::uint32_t col, std::string_view text);
        void AddText(text::FontRef font, float size, Vec2 pos, std::uint32_t col, std::string_view text);   // ImGui's order
        void AddLine(Vec2 a, Vec2 b, Color col, float thickness = 1.0f) { AddLine(a, b, col.ToRgba8(), thickness); }
        void AddRect(Vec2 min, Vec2 max, Color col, float rounding = 0.0f, int flags = 0, float thickness = 1.0f)
        {
            AddRect(min, max, col.ToRgba8(), rounding, flags, thickness);
        }
        void AddRectFilled(Vec2 min, Vec2 max, Color col, float rounding = 0.0f, int flags = 0) { AddRectFilled(min, max, col.ToRgba8(), rounding, flags); }
        void AddCircle(Vec2 center, float radius, Color col, int segments = 0, float thickness = 1.0f)
        {
            AddCircle(center, radius, col.ToRgba8(), segments, thickness);
        }
        void AddCircleFilled(Vec2 center, float radius, Color col, int segments = 0) { AddCircleFilled(center, radius, col.ToRgba8(), segments); }
        void AddText(Vec2 pos, Color col, std::string_view text) { AddText(pos, col.ToRgba8(), text); }

        struct Producer;   // (one per drawing thread)

    private:
        Producer& Me();     // the calling thread's (registered on its first call)
        Producer& Mine();   // ... its batch begun
        void Done();        // an ImDrawList call ended: the automatic mode's pauses count from there

        struct Impl;
        std::unique_ptr<Impl> impl_;
    };
}
