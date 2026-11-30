// Esia - the C API's objects and the helpers its translation units share (include/esia/c/esia.h).
#pragma once
#include "esia/c/esia.h"

#include "esia/core/draw_list.hpp"
#include "esia/render/draw_queue.hpp"
#include "esia/core/texture.hpp"
#include "esia/render/painter.hpp"
#include "esia/render/renderer.hpp"
#include "esia/rhi/rhi.hpp"
#include "esia/svg/svg.hpp"
#include "esia/text/text.hpp"

#include <memory>
#include <mutex>
#include <new>
#include <unordered_map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct esia_textures
{
    esia::TextureRegistry registry;
};

struct esia_text
{
    std::unique_ptr<esia::text::TextSystem> system;
    std::vector<std::unique_ptr<unsigned char[]>> fontData;   // esia_text_add_font_memory's copies, alive as long as the system
};

struct esia_draw_list
{
    esia::DrawList list;
};

struct esia_painter
{
    std::optional<esia::Painter> painter;
    // a queue's painter (esia_draw_queue_painter): every call draws into the calling thread's batch of it, so the handle
    // stays good on every thread for as long as the queue - never a Painter its thread's last publish destroyed
    esia::DrawQueue* queue = nullptr;
};

struct esia_draw_queue
{
    explicit esia_draw_queue(const esia::DrawQueueDesc& d) : queue(d) { painter.queue = &queue; }
    esia::DrawQueue queue;
    esia_painter painter;   // the one handle for every thread
};

struct esia_device
{
    std::unique_ptr<esia::rhi::Device> device;
    std::string backend;
    std::string adapter;
};

struct esia_renderer
{
    explicit esia_renderer(esia::rhi::Device& d) : renderer(d) {}
    esia::render::Renderer renderer;
    esia::DrawData data;   // reused every frame (no allocation once its list vector has grown)
};

struct esia_svg
{
    esia::svg::Document document;
};

struct esia_svg_atlas
{
    esia_svg_atlas(esia::TextureRegistry& textures, int pageSize, int maxPages) : atlas(textures, pageSize, maxPages) {}
    esia::svg::Atlas atlas;
};

namespace esia::c
{
    // this thread's esia_last_error
    void SetError(std::string message);
    void ClearError();

    inline std::string_view View(const char* s, std::int32_t len)
    {
        if (!s)
            return {};
        return len < 0 ? std::string_view(s) : std::string_view(s, (std::size_t)len);
    }

    inline Vec2 ToVec2(esia_vec2 v) { return {v.x, v.y}; }
    inline esia_vec2 FromVec2(Vec2 v) { return {v.x, v.y}; }
    inline Rect ToRect(esia_rect r) { return Rect(r.x0, r.y0, r.x1, r.y1); }
    inline Color ToColor(esia_color c) { return Color(c.r, c.g, c.b, c.a); }
    inline esia_color FromColor(Color c) { return {c.r, c.g, c.b, c.a}; }
    inline text::FontRef ToFont(esia_font f) { return {f.id, f.size}; }

    rhi::Format ToFormat(std::int32_t format);   // Unknown for a value the API does not have
    PainterEnv ToPainterEnv(const esia_painter_env* env);   // (null, or an older caller's shorter struct: the defaults)
}

// Every entry point catches what C++ may throw (allocation failures): nothing crosses the C boundary.
#define ESIA_C_GUARD_BEGIN try {
#define ESIA_C_GUARD_END(failure)                                                                                                 \
    }                                                                                                                             \
    catch (const std::bad_alloc&)                                                                                                 \
    {                                                                                                                             \
        esia::c::SetError("out of memory");                                                                                       \
        return failure;                                                                                                           \
    }                                                                                                                             \
    catch (...)                                                                                                                   \
    {                                                                                                                             \
        esia::c::SetError("unexpected exception");                                                                                \
        return failure;                                                                                                           \
    }
#define ESIA_C_GUARD_END_VOID                                                                                                     \
    }                                                                                                                             \
    catch (const std::bad_alloc&)                                                                                                 \
    {                                                                                                                             \
        esia::c::SetError("out of memory");                                                                                       \
    }                                                                                                                             \
    catch (...)                                                                                                                   \
    {                                                                                                                             \
        esia::c::SetError("unexpected exception");                                                                                \
    }
