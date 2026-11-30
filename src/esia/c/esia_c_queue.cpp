// Esia - the C API's DrawQueue (include/esia/c/esia.h, "drawing from any thread"): esia::DrawQueue for C.
#include "esia_c_internal.hpp"

#include <cstring>

using namespace esia;
using esia::c::SetError;
using esia::c::ToVec2;
using esia::c::View;

namespace
{
    inline DrawQueue* Q(esia_draw_queue* q) { return q ? &q->queue : nullptr; }
}

extern "C" {

ESIA_C_API void esia_draw_queue_desc_init(esia_draw_queue_desc* desc)
{
    if (!desc)
        return;
    *desc = {};
    desc->size = sizeof(esia_draw_queue_desc);
    desc->font.size = 14.0f;
    esia_painter_env_init(&desc->env);
}

ESIA_C_API esia_draw_queue* esia_draw_queue_create(const esia_draw_queue_desc* desc)
{
    ESIA_C_GUARD_BEGIN
    esia_draw_queue_desc d;
    esia_draw_queue_desc_init(&d);
    if (desc && desc->size > sizeof(std::uint32_t))
        std::memcpy(reinterpret_cast<unsigned char*>(&d) + sizeof(std::uint32_t), reinterpret_cast<const unsigned char*>(desc) + sizeof(std::uint32_t),
                    (desc->size < sizeof d ? desc->size : sizeof d) - sizeof(std::uint32_t));
    DrawQueueDesc q;
    q.text = d.text ? d.text->system.get() : nullptr;
    q.font = text::FontRef{d.font.id, d.font.size};
    q.maxAge = d.max_age;
    q.env = esia::c::ToPainterEnv(&d.env);   // (its text: the queue's, DrawQueue sets it)
    return new esia_draw_queue(q);
    ESIA_C_GUARD_END(nullptr)
}

ESIA_C_API void esia_draw_queue_destroy(esia_draw_queue* queue) { delete queue; }

ESIA_C_API esia_painter* esia_draw_queue_painter(esia_draw_queue* queue)
{
    if (!queue)
    {
        SetError("esia_draw_queue_painter: no queue");
        return nullptr;
    }
    return &queue->painter;   // (every call through it: the calling thread's batch, begun then if none is open)
}

ESIA_C_API void esia_draw_queue_commit(esia_draw_queue* queue)
{
    if (DrawQueue* q = Q(queue))
    {
        ESIA_C_GUARD_BEGIN
        q->Commit();
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_draw_queue_discard(esia_draw_queue* queue)
{
    if (DrawQueue* q = Q(queue))
    {
        ESIA_C_GUARD_BEGIN
        q->Discard();
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_draw_queue_clear(esia_draw_queue* queue)
{
    if (DrawQueue* q = Q(queue))
    {
        ESIA_C_GUARD_BEGIN
        q->Clear();
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_draw_queue_set_order(esia_draw_queue* queue, int32_t order)
{
    if (DrawQueue* q = Q(queue))
    {
        ESIA_C_GUARD_BEGIN
        q->SetOrder(order);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_draw_queue_set_frame(esia_draw_queue* queue, esia_rect clip, float pixels_per_unit, double time)
{
    if (DrawQueue* q = Q(queue))
    {
        ESIA_C_GUARD_BEGIN
        DrawQueueFrame f;
        f.clip = esia::c::ToRect(clip);
        f.pixelsPerUnit = pixels_per_unit > 0.0f ? pixels_per_unit : 1.0f;
        f.time = time;
        q->SetFrame(f);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_draw_queue_release_thread(esia_draw_queue* queue)
{
    if (!queue)
        return;
    ESIA_C_GUARD_BEGIN
    queue->queue.ReleaseThread();
    ESIA_C_GUARD_END_VOID
}

ESIA_C_API void esia_draw_queue_add_line(esia_draw_queue* q, esia_vec2 a, esia_vec2 b, uint32_t col, float thickness)
{
    if (DrawQueue* d = Q(q))
    {
        ESIA_C_GUARD_BEGIN
        d->AddLine(ToVec2(a), ToVec2(b), col, thickness);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_draw_queue_add_rect(esia_draw_queue* q, esia_vec2 min, esia_vec2 max, uint32_t col, float rounding, int32_t flags, float thickness)
{
    if (DrawQueue* d = Q(q))
    {
        ESIA_C_GUARD_BEGIN
        d->AddRect(ToVec2(min), ToVec2(max), col, rounding, flags, thickness);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_draw_queue_add_rect_filled(esia_draw_queue* q, esia_vec2 min, esia_vec2 max, uint32_t col, float rounding, int32_t flags)
{
    if (DrawQueue* d = Q(q))
    {
        ESIA_C_GUARD_BEGIN
        d->AddRectFilled(ToVec2(min), ToVec2(max), col, rounding, flags);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_draw_queue_add_circle(esia_draw_queue* q, esia_vec2 center, float radius, uint32_t col, int32_t segments, float thickness)
{
    if (DrawQueue* d = Q(q))
    {
        ESIA_C_GUARD_BEGIN
        d->AddCircle(ToVec2(center), radius, col, segments, thickness);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_draw_queue_add_circle_filled(esia_draw_queue* q, esia_vec2 center, float radius, uint32_t col, int32_t segments)
{
    if (DrawQueue* d = Q(q))
    {
        ESIA_C_GUARD_BEGIN
        d->AddCircleFilled(ToVec2(center), radius, col, segments);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_draw_queue_add_triangle(esia_draw_queue* q, esia_vec2 a, esia_vec2 b, esia_vec2 c, uint32_t col, float thickness)
{
    if (DrawQueue* d = Q(q))
    {
        ESIA_C_GUARD_BEGIN
        d->AddTriangle(ToVec2(a), ToVec2(b), ToVec2(c), col, thickness);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_draw_queue_add_triangle_filled(esia_draw_queue* q, esia_vec2 a, esia_vec2 b, esia_vec2 c, uint32_t col)
{
    if (DrawQueue* d = Q(q))
    {
        ESIA_C_GUARD_BEGIN
        d->AddTriangleFilled(ToVec2(a), ToVec2(b), ToVec2(c), col);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_draw_queue_add_polyline(esia_draw_queue* q, const esia_vec2* points, int32_t count, uint32_t col, int32_t flags, float thickness)
{
    if (DrawQueue* d = Q(q); d && points && count > 1)
    {
        ESIA_C_GUARD_BEGIN
        static_assert(sizeof(esia_vec2) == sizeof(Vec2), "esia_vec2 arrays are passed as Vec2 arrays");
        d->AddPolyline(reinterpret_cast<const Vec2*>(points), count, col, flags, thickness);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_draw_queue_add_text(esia_draw_queue* q, esia_vec2 pos, uint32_t col, const char* str, int32_t len)
{
    if (DrawQueue* d = Q(q); d && str)
    {
        ESIA_C_GUARD_BEGIN
        d->AddText(ToVec2(pos), col, View(str, len));
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_draw_queue_add_text_font(esia_draw_queue* q, esia_font font, esia_vec2 pos, uint32_t col, const char* str, int32_t len)
{
    if (DrawQueue* d = Q(q); d && str)
    {
        ESIA_C_GUARD_BEGIN
        d->AddText(text::FontRef{font.id, font.size}, ToVec2(pos), col, View(str, len));
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API int32_t esia_draw_queue_threads(const esia_draw_queue* queue) { return queue ? queue->queue.Threads() : 0; }

} // extern "C"
