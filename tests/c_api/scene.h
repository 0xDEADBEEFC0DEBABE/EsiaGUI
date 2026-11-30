/* Esia - the C API test scene (scene.c). */
#ifndef ESIA_TESTS_C_API_SCENE_H
#define ESIA_TESTS_C_API_SCENE_H
#include "esia/c/esia.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct esia_c_test_assets
{
    esia_font font;      /* DroidSans 16 */
    esia_font small;     /* DroidSans 12, Noto Sans SC as its fallback */
    esia_texture_id image;
    esia_svg* svg;
    esia_svg_atlas* atlas;
} esia_c_test_assets;

const char* esia_c_test_svg(void);
/* The 320 x 240 scene at frame `frame` (some of it moves with the frame). */
void esia_c_test_scene(esia_painter* p, const esia_c_test_assets* a, int frame);
/* What drawing thread `k` (0 or 1) draws through a draw queue - Dear ImGui's helpers and the painter - into its batch
 * (the caller commits). */
void esia_c_test_queue(esia_draw_queue* q, int k);

#ifdef __cplusplus
}
#endif

#endif
