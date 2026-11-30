/* Esia - prints the draw-list hash of the C API test scene (scene.c) at frames 0, 1 and 2: a C program on the shared
 * library, and the reference bindings/csharp's check (tests/csharp/EsiaCheck) must print the same lines. With --queue
 * also the pixel hash of scene.c's draw queue drawing (esia_c_test_queue), rendered on the platform's best device.
 *
 *   esia_c_api_hashes <font directory> [--queue]                          (tests/fonts) */
#include "esia/c/esia.h"
#include "scene.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static void Join(char* out, size_t size, const char* dir, const char* name)
{
    snprintf(out, size, "%s/%s", dir, name);
}

/* both threads' drawing of esia_c_test_queue from this one, over a background: the pixels' FNV-1a hash */
static int QueueHash(esia_textures* textures, esia_text* text, esia_font font)
{
    static unsigned char px[320 * 240 * 4];
    esia_headless_desc hd;
    esia_target target = 0;
    esia_device* device;
    esia_renderer* renderer;
    esia_draw_queue_desc qd;
    esia_draw_queue* queue;
    esia_draw_list* background;
    esia_painter* painter;
    esia_frame frame;
    uint64_t h = 14695981039346656037ull;
    size_t i;
    int ok;

    esia_headless_desc_init(&hd);
    hd.width = 320;
    hd.height = 240;
    device = esia_device_create_headless(NULL, &hd, &target);
    if (!device)
    {
        printf("queue no device\n");
        return 1;
    }
    renderer = esia_renderer_create(device);
    esia_draw_queue_desc_init(&qd);
    qd.text = text;
    qd.font = font;
    queue = esia_draw_queue_create(&qd);
    esia_draw_queue_commit(queue); /* before drawing: this thread's batches end at its commits only */
    esia_c_test_queue(queue, 0);
    esia_c_test_queue(queue, 1);
    esia_draw_queue_commit(queue);
    background = esia_draw_list_create();
    esia_draw_list_reset(background, esia_rect_xywh(0, 0, 320, 240));
    painter = esia_painter_create(background, NULL);
    esia_painter_fill_rect(painter, esia_rect_xywh(0, 0, 320, 240), esia_rgba(0.08f, 0.08f, 0.1f, 1.0f), 0.0f);
    esia_painter_destroy(painter);
    esia_frame_init(&frame, &background, 1, 320, 240);
    ok = esia_renderer_render_queue(renderer, &frame, queue, textures, target, NULL) &&
         esia_device_read_pixels(device, target, 0, 0, 320, 240, px, sizeof px);
    if (ok)
    {
        for (i = 0; i < sizeof px; ++i)
            h = (h ^ px[i]) * 1099511628211ull;
        printf("queue %016" PRIx64 "\n", h);
    }
    else
        fprintf(stderr, "esia_c_api_hashes: %s\n", esia_last_error());
    esia_draw_queue_destroy(queue);
    esia_draw_list_destroy(background);
    esia_renderer_destroy(renderer);
    esia_device_destroy(device);
    return ok;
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
    if (argc > 2 && strcmp(argv[2], "--queue") == 0 && !QueueHash(textures, text, assets.font))
        return 1;

    esia_painter_destroy(painter);
    esia_draw_list_destroy(list);
    esia_svg_atlas_destroy(assets.atlas);
    esia_svg_destroy(assets.svg);
    esia_text_destroy(text);
    esia_textures_destroy(textures);
    return 0;
}
