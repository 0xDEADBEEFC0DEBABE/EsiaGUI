/* Esia - the C API test scene, in C99: what test_c_api.cpp draws again through the C++ Painter (CppScene) and
 * bindings/csharp's check (tests/csharp/EsiaCheck) through C#. The three must give the same draw lists, byte for byte;
 * change all three together. */
#include "esia/c/esia.h"
#include "scene.h"

#include <stdio.h>

static const char* const kSvg =
    "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'>"
    "<path d='M12 2 L22 12 L12 22 L2 12 Z' fill='currentColor'/></svg>";

const char* esia_c_test_svg(void) { return kSvg; }

void esia_c_test_scene(esia_painter* p, const esia_c_test_assets* a, int frame)
{
    const float t = (float)frame / 60.0f;
    esia_style s;
    esia_glass g;
    esia_paint paint;
    esia_vec2 pts[6];
    esia_vec2 size;
    int32_t starts[3];

    /* background */
    esia_style_init(&s);
    paint = esia_paint_linear(esia_hex(0x1E3A8A, 1.0f), esia_hex(0x9D174D, 1.0f), 35.0f);
    esia_style_fill_paint(&s, &paint);
    esia_painter_rect(p, esia_rect_xywh(0, 0, 320, 240), &s);

    /* a card: fill, radius, stroke, shadow */
    esia_style_init(&s);
    esia_style_radius(&s, 14.0f);
    esia_style_fill(&s, esia_rgba(0.95f, 0.95f, 0.97f, 1.0f));
    esia_style_stroke(&s, 1.5f, esia_rgba(0, 0, 0, 0.25f), 0.0f);
    esia_style_shadow(&s, esia_rgba(0, 0, 0, 0.35f), 12.0f, esia_vec2_xy(0, 4), 0.0f);
    esia_painter_rect(p, esia_rect_xywh(16, 16, 130, 84), &s);

    /* glass over the background */
    esia_style_init(&s);
    esia_glass_init(&g);
    g.blur = 6.0f;
    g.tint = esia_rgba(1, 1, 1, 0.2f);
    esia_style_radius(&s, 20.0f);
    esia_style_glass(&s, &g);
    esia_painter_rect(p, esia_rect_xywh(164 + 4.0f * t, 16, 140, 84), &s);

    /* shapes */
    esia_style_init(&s);
    esia_style_fill(&s, esia_hex(0x34C759, 1.0f));
    esia_style_glow(&s, esia_hex(0x34C759, 1.0f), 10.0f, 0.8f);
    esia_painter_circle(p, esia_vec2_xy(40, 130), 14.0f, &s);
    esia_style_init(&s);
    esia_style_fill(&s, esia_hex(0xFF9F0A, 1.0f));
    esia_painter_capsule(p, esia_rect_xywh(64, 120, 60, 20), &s);
    esia_painter_arc(p, esia_vec2_xy(150, 130), 12.0f, 4.0f, 0.0f, 4.0f, &s);
    esia_painter_ring(p, esia_vec2_xy(185, 130), 12.0f, 3.0f, &s);
    esia_painter_star(p, esia_vec2_xy(220, 130), 13.0f, 6.0f, 5, 0.0f, &s);
    esia_painter_regular_polygon(p, esia_vec2_xy(255, 130), 12.0f, 6, 0.0f, &s);
    pts[0] = esia_vec2_xy(276, 118);
    pts[1] = esia_vec2_xy(304, 124);
    pts[2] = esia_vec2_xy(290, 144);
    esia_painter_polygon(p, pts, 3, &s);
    esia_painter_line(p, esia_vec2_xy(16, 160), esia_vec2_xy(120, 170), 3.0f, &s);
    esia_painter_line_color(p, esia_vec2_xy(16, 172), esia_vec2_xy(120, 182), 2.0f, esia_rgba(1, 1, 1, 0.8f));
    esia_painter_fill_rect(p, esia_rect_xywh(130, 158, 30, 12), esia_rgba(0.2f, 0.6f, 1.0f, 1.0f), 0.0f);
    esia_painter_fill_round(p, esia_rect_xywh(166, 158, 30, 12), 6.0f, esia_rgba(1.0f, 0.3f, 0.3f, 1.0f), -1.0f);
    esia_painter_hline(p, 130, 196, 176.0f, esia_rgba(1, 1, 1, 0.5f), 1.0f);

    /* polylines, an area, a sector */
    pts[0] = esia_vec2_xy(204, 182);
    pts[1] = esia_vec2_xy(220, 160 + 6.0f * t);
    pts[2] = esia_vec2_xy(236, 176);
    pts[3] = esia_vec2_xy(252, 158);
    pts[4] = esia_vec2_xy(268, 170);
    pts[5] = esia_vec2_xy(300, 162);
    esia_painter_polyline_color(p, pts, 6, 2.0f, esia_rgba(1, 0.85f, 0.2f, 1.0f), 0);
    esia_style_init(&s);
    esia_style_fill(&s, esia_rgba(0.4f, 0.8f, 1.0f, 1.0f));
    esia_painter_polyline(p, pts, 6, 1.5f, &s, ESIA_POLYLINE_SMOOTH);
    paint = esia_paint_linear(esia_rgba(0.4f, 0.8f, 1.0f, 0.5f), esia_rgba(0.4f, 0.8f, 1.0f, 0.0f), 90.0f);
    esia_style_init(&s);
    esia_style_fill_paint(&s, &paint);
    esia_painter_area(p, pts, 6, 190.0f, &s, 0);
    esia_painter_sector(p, esia_vec2_xy(40, 210), 8.0f, 18.0f, 0.0f, 2.5f, esia_hex(0xBF5AF2, 1.0f), 1.0f);
    starts[0] = 0;
    starts[1] = 3;
    starts[2] = 6;
    esia_style_init(&s);
    esia_style_fill(&s, esia_rgba(1, 1, 1, 0.9f));
    esia_painter_polylines(p, pts, starts, 2, 2.5f, &s, 0);

    /* text */
    esia_painter_text(p, esia_vec2_xy(28, 28), a->font, esia_rgba(0.1f, 0.1f, 0.12f, 1.0f), "Esia C API", -1, 0.0f, 0, &size);
    esia_painter_text(p, esia_vec2_xy(28, 28 + size.y), a->small, esia_rgba(0.3f, 0.3f, 0.35f, 1.0f), "Hello, 液态玻璃", -1, 0.0f, 0, 0);
    esia_painter_text_box(p, esia_rect_xywh(164, 16, 140, 84), esia_vec2_xy(0.5f, 0.5f), a->font, esia_rgba(1, 1, 1, 1),
                          "Glass and a long title", -1, ESIA_TEXT_ELLIPSIS, 0);
    esia_style_init(&s);
    esia_style_fill(&s, esia_rgba(1, 1, 1, 1));
    esia_style_stroke(&s, 1.0f, esia_rgba(0, 0, 0, 0.6f), 1.0f);
    esia_painter_text_styled(p, esia_vec2_xy(70, 196), a->font, &s, "Styled", -1, 0.0f, 0, 0);
    esia_painter_set_text_outline(p, 1.0f, esia_rgba(0, 0, 0, 0.8f));
    esia_painter_text(p, esia_vec2_xy(150, 196), a->small, esia_rgba(1, 1, 1, 1), "outlined", -1, 0.0f, ESIA_TEXT_PIXEL_SNAP, 0);
    esia_painter_set_text_outline(p, 0.0f, esia_rgba(0, 0, 0, 1));

    /* an image, the SVG */
    esia_painter_image(p, a->image, esia_rect_xywh(232, 192, 32, 32), 8.0f, esia_rgba(1, 1, 1, 1), esia_vec2_xy(0, 0), esia_vec2_xy(1, 1));
    if (a->svg && a->atlas)
        esia_painter_svg(p, a->atlas, a->svg, esia_rect_xywh(272, 192, 32, 32), esia_hex(0xFFD60A, 1.0f), ESIA_FALSE);

    /* state: clip, mask, scale; layers */
    esia_painter_push_clip(p, esia_rect_xywh(16, 104, 60, 10), ESIA_TRUE);
    esia_painter_fill_rect(p, esia_rect_xywh(0, 100, 320, 20), esia_rgba(1, 1, 1, 0.3f), 0.0f);
    esia_painter_pop_clip(p);
    esia_painter_push_mask(p, esia_rect_xywh(84, 104, 60, 10), 5.0f);
    esia_style_init(&s);
    esia_style_fill(&s, esia_rgba(1, 1, 0, 0.6f));
    esia_painter_rect(p, esia_rect_xywh(80, 100, 70, 20), &s);
    esia_painter_pop_mask(p);
    esia_painter_push_scale(p, esia_vec2_xy(180, 110), 1.0f + 0.1f * t);
    esia_style_init(&s);
    esia_style_radius(&s, 4.0f);
    esia_style_fill(&s, esia_rgba(0, 1, 1, 0.7f));
    esia_painter_rect(p, esia_rect_xywh(160, 104, 40, 12), &s);
    esia_painter_pop_scale(p);
    esia_painter_begin_blur_layer(p, 2.0f + t, 0.9f);
    esia_style_init(&s);
    esia_style_fill(&s, esia_rgba(1, 0.4f, 0.7f, 1.0f));
    esia_painter_circle(p, esia_vec2_xy(232, 110), 6.0f, &s);
    esia_painter_end_blur_layer(p);
    esia_painter_begin_glow_layer(p, esia_rgba(0.3f, 0.6f, 1.0f, 0.5f), 8.0f, 1.0f, 1.0f);
    esia_painter_line_color(p, esia_vec2_xy(250, 110), esia_vec2_xy(300, 110), 2.0f, esia_rgba(0.6f, 0.8f, 1.0f, 1.0f));
    esia_painter_end_glow_layer(p);
}

void esia_c_test_queue(esia_draw_queue* q, int k)
{
    const float y = 12.0f + 112.0f * (float)k;
    esia_vec2 pts[4];
    char label[48];
    esia_painter* p;
    esia_style s;
    esia_draw_queue_set_order(q, k); /* (threads that start together: their order fixed) */
    esia_draw_queue_add_rect_filled(q, esia_vec2_xy(10, y), esia_vec2_xy(150, y + 96), 0xFF3A2A1Eu, 12.0f, 0);
    esia_draw_queue_add_rect(q, esia_vec2_xy(10, y), esia_vec2_xy(150, y + 96), 0x80FFFFFFu, 12.0f, 0, 1.5f);
    esia_draw_queue_add_circle_filled(q, esia_vec2_xy(36, y + 30), 14.0f, 0xFF59C734u, 0);
    esia_draw_queue_add_circle(q, esia_vec2_xy(36, y + 70), 12.0f, 0xFF0A9FFFu, 0, 2.0f);
    esia_draw_queue_add_line(q, esia_vec2_xy(60, y + 80), esia_vec2_xy(140, y + 88), 0xFF0A9FFFu, 2.0f);
    pts[0] = esia_vec2_xy(170, y + 10);
    pts[1] = esia_vec2_xy(200, y + 60);
    pts[2] = esia_vec2_xy(230, y + 20);
    pts[3] = esia_vec2_xy(300, y + 70);
    esia_draw_queue_add_polyline(q, pts, 4, 0xFF0AD6FFu, 0, 2.0f);
    esia_draw_queue_add_triangle(q, esia_vec2_xy(170, y + 90), esia_vec2_xy(200, y + 90), esia_vec2_xy(185, y + 70), 0xFFFFFFFFu, 1.0f);
    esia_draw_queue_add_triangle_filled(q, esia_vec2_xy(250, y + 90), esia_vec2_xy(300, y + 90), esia_vec2_xy(275, y + 60), 0xFFF25ABFu);
    snprintf(label, sizeof label, "thread %d \xE6\xB6\xB2\xE6\x80\x81", k);
    esia_draw_queue_add_text(q, esia_vec2_xy(60, y + 22), 0xFFFFFFFFu, label, -1);
    p = esia_draw_queue_painter(q);
    esia_style_init(&s);
    esia_style_radius(&s, 6.0f);
    esia_style_fill(&s, esia_rgba(0.2f, 0.6f, 1.0f, 0.8f));
    esia_painter_rect(p, esia_rect_xywh(60, y + 50, 70, 14), &s);
}
