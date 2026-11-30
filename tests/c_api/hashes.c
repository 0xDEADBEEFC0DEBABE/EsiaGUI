/* Esia - prints the draw-list hash of the C API test scene (scene.c) at frames 0, 1 and 2: a C program on the shared
 * library, and the reference bindings/csharp's check (tests/csharp/EsiaCheck) must print the same lines.
 *
 *   esia_c_api_hashes <font directory>                                    (tests/fonts) */
#include "esia/c/esia.h"
#include "scene.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static void Join(char* out, size_t size, const char* dir, const char* name)
{
    snprintf(out, size, "%s/%s", dir, name);
}

int main(int argc, char** argv)
{
    const char* fonts = argc > 1 ? argv[1] : ".";
    char path[1024];
    unsigned char px[4 * 4 * 4];
    esia_textures* textures = esia_textures_create();
    esia_text* text = esia_text_create(textures, NULL);
    esia_c_test_assets assets;
    esia_draw_list* list;
    esia_painter* painter;
    esia_font_id droid, cjk;
    int x, y, frame;

    if (!text)
    {
        fprintf(stderr, "esia_c_api_hashes: %s\n", esia_last_error());
        return 1;
    }
    Join(path, sizeof path, fonts, "DroidSans.ttf");
    droid = esia_text_add_font_file(text, path, 0);
    Join(path, sizeof path, fonts, "NotoSansSC-Subset.otf");
    cjk = esia_text_add_font_file(text, path, 0);
    if (!droid || !cjk)
    {
        fprintf(stderr, "esia_c_api_hashes: %s\n", esia_last_error());
        return 1;
    }
    esia_text_add_fallback(text, cjk);
    memset(&assets, 0, sizeof assets);
    assets.font.id = droid;
    assets.font.size = 16.0f;
    assets.small.id = droid;
    assets.small.size = 12.0f;
    for (y = 0; y < 4; ++y)
        for (x = 0; x < 4; ++x)
        {
            unsigned char* p = &px[(y * 4 + x) * 4];
            const int on = ((x + y) & 1) != 0;
            p[0] = (unsigned char)(on ? 255 : 30);
            p[1] = (unsigned char)(on ? 200 : 60);
            p[2] = (unsigned char)(on ? 40 : 160);
            p[3] = 255;
        }
    assets.image = esia_texture_create(textures, ESIA_TEXTURE_RGBA8, 4, 4, px, 0);
    assets.svg = esia_svg_parse(esia_c_test_svg(), -1);
    assets.atlas = esia_svg_atlas_create(textures, 0, 0);
    list = esia_draw_list_create();
    painter = esia_painter_create(NULL, NULL);

    for (frame = 0; frame < 3; ++frame)
    {
        esia_painter_env env;
        esia_text_new_frame(text, 1.0f, frame / 60.0);
        esia_svg_atlas_begin_frame(assets.atlas);
        esia_draw_list_reset(list, esia_rect_xywh(0, 0, 320, 240));
        esia_painter_env_init(&env);
        env.text = text;
        esia_painter_reset(painter, list, &env);
        esia_c_test_scene(painter, &assets, frame);
        esia_painter_reset(painter, NULL, NULL);
        printf("frame %d %016" PRIx64 "\n", frame, esia_draw_list_hash(list));
    }

    esia_painter_destroy(painter);
    esia_draw_list_destroy(list);
    esia_svg_atlas_destroy(assets.atlas);
    esia_svg_destroy(assets.svg);
    esia_text_destroy(text);
    esia_textures_destroy(textures);
    return 0;
}
