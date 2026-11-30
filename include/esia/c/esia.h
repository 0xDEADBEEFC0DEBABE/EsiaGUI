/* Esia - the C API: Esia's render class through a stable C ABI (C99), for C and every language that calls C - C#,
 * Rust, Python, Go, Zig, Java (docs/C_API.md). One shared library, esia.dll / libesia.so / libesia.dylib (CMake target
 * esia_c, option ESIA_C_API), with every backend and the FreeType text system of the build inside it. C# bindings:
 * bindings/csharp.
 *
 *   esia_textures* textures = esia_textures_create();
 *   esia_text* text = esia_text_create(textures, NULL);
 *   esia_font font = {esia_text_add_system_font(text, "system-ui", 400, ESIA_FALSE), 15.0f};
 *   esia_device* device = esia_device_create_d3d11(d3dDevice, immediateContext, 0);
 *   esia_renderer* renderer = esia_renderer_create(device);
 *   esia_draw_list* list = esia_draw_list_create();
 *   // every frame
 *   esia_text_new_frame(text, 1.0f, seconds);
 *   esia_draw_list_reset(list, esia_rect_xywh(0, 0, width, height));
 *   esia_painter* p = esia_painter_create(list, &env);              (esia_painter_env_init, env.text = text)
 *   esia_style s; esia_style_init(&s); esia_style_radius(&s, 18); esia_style_fill(&s, esia_rgba(0, 0.48f, 1, 1));
 *   esia_painter_rect(p, esia_rect_xywh(40, 40, 240, 120), &s);
 *   esia_painter_text(p, esia_vec2_xy(60, 60), font, esia_rgba(1, 1, 1, 1), "Hello", -1, 0, 0, NULL);
 *   esia_painter_destroy(p);
 *   esia_frame frame; esia_frame_init(&frame, &list, 1, width, height);  frame.time = seconds;
 *   esia_renderer_render(renderer, &frame, textures, esia_d3d11_wrap_render_target(device, backBufferRtv), NULL);
 *
 * Conventions
 *   - Every name starts with esia_ / ESIA_. Objects are opaque pointers made by esia_<object>_create* and released by
 *     esia_<object>_destroy, which ignores NULL. An object is released after everything made from it (a renderer
 *     before its device, a text system before its texture registry).
 *   - Fixed-size types only: esia_bool is int32_t (0 false, anything else true), enums travel as int32_t, ids are
 *     uint32_t / uint64_t, sizes size_t.
 *   - Strings are UTF-8: a pointer and a length in bytes; a negative length reads up to the terminating NUL. Paths too.
 *   - Geometry is in UI units, y down (one unit = one pixel at scale 1); rectangles are min / max corners. Colors are
 *     straight-alpha sRGB floats 0..1. Angles are radians unless a name says degrees.
 *   - Structs that may grow start with `size`: fill them with esia_<struct>_init, which sets it and every default.
 *     A library newer than the caller reads only the fields the caller knew, the rest at their defaults.
 *   - A function that fails returns NULL / 0 / ESIA_FALSE and records why, readable with esia_last_error() on the same
 *     thread until its next failing call there. No call ever lets a C++ exception out.
 *   - The draws are the C++ API's: the same draw lists and the same pixels (tests/c_api checks it byte for byte).
 *
 * Threads
 *   - esia_textures: any thread; a texture created or updated shows from the next frame that renders it.
 *   - esia_svg documents: any thread (immutable).
 *   - esia_text and esia_svg_atlas: one thread, the one that draws text / SVG with them.
 *   - esia_draw_list and esia_painter: one thread at a time per object. Several lists may be recorded on several
 *     threads at once; text, SVG and flat drawing (esia_painter_env::flat, whose shapes are tiles of the text's
 *     pages) only on their text system's / atlas's thread.
 *   - esia_device, esia_renderer and esia_win32_surface: the thread that owns the device (where the host renders).
 *   - esia_last_error: per thread.
 */
#ifndef ESIA_C_ESIA_H
#define ESIA_C_ESIA_H

#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32)
#  if defined(ESIA_C_BUILD)
#    define ESIA_C_API __declspec(dllexport)
#  else
#    define ESIA_C_API __declspec(dllimport)
#  endif
#elif defined(__GNUC__) || defined(__clang__)
#  define ESIA_C_API __attribute__((visibility("default")))
#else
#  define ESIA_C_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* The C API's version: a new function or struct field raises the minor part, a change that breaks callers the major
 * part. esia_api_version() is the library's. */
#define ESIA_API_VERSION_MAJOR 1
#define ESIA_API_VERSION_MINOR 1   /* 1.1: the draw queue */
#define ESIA_API_VERSION ((ESIA_API_VERSION_MAJOR << 16) | ESIA_API_VERSION_MINOR)

typedef int32_t esia_bool;
#define ESIA_FALSE 0
#define ESIA_TRUE 1

typedef uint64_t esia_texture_id; /* a texture of an esia_textures registry (images, glyph pages); 0 = none */
typedef uint32_t esia_font_id;    /* a font of an esia_text; 0 = none */
typedef uint32_t esia_target;     /* a render target of an esia_device; 0 = none */
typedef uint32_t esia_effect_id;  /* a user effect (esia_renderer_set_effect_source); 0 = the built-in shader */

typedef struct esia_vec2 { float x, y; } esia_vec2;
typedef struct esia_rect { float x0, y0, x1, y1; } esia_rect; /* min inclusive, max exclusive */
typedef struct esia_color { float r, g, b, a; } esia_color;   /* straight-alpha sRGB, 0..1 */
typedef struct esia_font { esia_font_id id; float size; } esia_font; /* size: UI units (em) */

typedef struct esia_textures esia_textures;
typedef struct esia_text esia_text;
typedef struct esia_draw_list esia_draw_list;
typedef struct esia_painter esia_painter;
typedef struct esia_device esia_device;
typedef struct esia_renderer esia_renderer;
typedef struct esia_svg esia_svg;
typedef struct esia_svg_atlas esia_svg_atlas;
typedef struct esia_win32_surface esia_win32_surface;

/* ------------------------------------------------------------------------------------------------------- library */

ESIA_C_API uint32_t esia_api_version(void);      /* ESIA_API_VERSION the library was built as */
ESIA_C_API const char* esia_version_string(void); /* Esia's version, "0.1.0" */
/* Why the last call that failed on this thread failed ("" when none has). Valid until the next failing call here. */
ESIA_C_API const char* esia_last_error(void);
ESIA_C_API void esia_clear_error(void);

/* Small constructors (also convenient to bind) */
ESIA_C_API esia_vec2 esia_vec2_xy(float x, float y);
ESIA_C_API esia_rect esia_rect_xywh(float x, float y, float width, float height);
ESIA_C_API esia_color esia_rgba(float r, float g, float b, float a);
ESIA_C_API esia_color esia_hex(uint32_t rgb, float alpha); /* esia_hex(0x007AFF, 1) */

/* ------------------------------------------------------------------------------------------------------ textures */

typedef enum esia_texture_format
{
    ESIA_TEXTURE_RGBA8 = 0,  /* straight-alpha sRGB color, 4 bytes a pixel (images) */
    ESIA_TEXTURE_ALPHA8 = 1  /* coverage, 1 byte a pixel */
} esia_texture_format;

ESIA_C_API esia_textures* esia_textures_create(void);
ESIA_C_API void esia_textures_destroy(esia_textures* textures);
/* `pixels` NULL: zeroed. `row_pitch` 0: tightly packed rows. */
ESIA_C_API esia_texture_id esia_texture_create(esia_textures* textures, int32_t format, int32_t width, int32_t height,
                                               const void* pixels, int32_t row_pitch);
/* Copies a rectangle of new pixels; ESIA_FALSE for an unknown texture or a rectangle outside it. */
ESIA_C_API esia_bool esia_texture_update(esia_textures* textures, esia_texture_id texture, int32_t x, int32_t y, int32_t width,
                                         int32_t height, const void* pixels, int32_t row_pitch);
ESIA_C_API void esia_texture_destroy(esia_textures* textures, esia_texture_id texture);

/* ---------------------------------------------------------------------------------------------------------- text */

/* esia_text_measure / esia_painter_text flags */
#define ESIA_TEXT_ELLIPSIS 1u     /* trim with "..." when wider than the wrap width (one line) */
#define ESIA_TEXT_ALIGN_CENTER 2u /* alignment of wrapped lines */
#define ESIA_TEXT_ALIGN_RIGHT 4u
#define ESIA_TEXT_PIXEL_SNAP 8u   /* the origin on the nearest pixel: labels that move every frame reuse their glyphs */

typedef struct esia_text_desc
{
    uint32_t size;
    int32_t atlas_page_size;            /* 2048 */
    int32_t atlas_max_pages;            /* 4: before the glyph atlas starts over */
    int32_t field_threads;              /* -1: distance fields made by one worker per processor but one; 0: none */
    const char* rendering;              /* NULL: the design's outlines; else as esia_text_set_rendering */
    const char* field_cache_directory;  /* NULL: none */
} esia_text_desc;

typedef struct esia_text_metrics
{
    esia_vec2 size;  /* the laid-out box */
    float baseline;  /* the first baseline, from the top */
    int32_t lines;
} esia_text_metrics;

ESIA_C_API void esia_text_desc_init(esia_text_desc* desc);
/* The FreeType + HarfBuzz text system; it keeps its glyph pages in `textures`, which must outlive it. */
ESIA_C_API esia_text* esia_text_create(esia_textures* textures, const esia_text_desc* desc);
ESIA_C_API void esia_text_destroy(esia_text* text);
ESIA_C_API esia_font_id esia_text_add_font_file(esia_text* text, const char* path, int32_t face_index);
/* The bytes are copied: the caller's buffer may go away after the call. */
ESIA_C_API esia_font_id esia_text_add_font_memory(esia_text* text, const void* data, size_t size, int32_t face_index);
/* An installed family ("Segoe UI", "Microsoft YaHei", "system-ui": the platform's UI font) at the face closest to
 * `weight` (100..900, 400 regular, 700 bold); 0 when the family is not installed. */
ESIA_C_API esia_font_id esia_text_add_system_font(esia_text* text, const char* family, int32_t weight, esia_bool italic);
/* Characters a font lacks come from its fallbacks, in the order they were added. */
ESIA_C_API void esia_text_add_fallback(esia_text* text, esia_font_id font);
/* The platform's fallback chain (Latin, Chinese, Japanese, Korean, symbols, emoji) added as fallbacks, in order; the
 * number added. `first` (may be NULL) receives the first, which also serves as a primary font (0 when none). */
ESIA_C_API int32_t esia_text_add_default_fallbacks(esia_text* text, esia_font_id* first);
/* How glyphs become pixels: comma-separated presets and settings - design | light | crisp | cleartype | native,
 * hinting=none|light|full|auto, subpixel=none|rgb|bgr, distance-field=<pixels per em>, smooth-motion[=0|1] ... */
ESIA_C_API esia_bool esia_text_set_rendering(esia_text* text, const char* spec);
/* Once per frame before drawing text: render-target pixels per UI unit, and the frame clock in seconds (< 0: none). */
ESIA_C_API void esia_text_new_frame(esia_text* text, float pixels_per_unit, double time);
ESIA_C_API void esia_text_measure(esia_text* text, esia_font font, const char* str, int32_t len, float wrap_width, uint32_t flags,
                                  esia_text_metrics* out);

/* ---------------------------------------------------------------------------------------------------- draw lists */

typedef struct esia_draw_list_counts
{
    uint32_t vertices, indices, quads, fx_instances, commands, layers;
} esia_draw_list_counts;

ESIA_C_API esia_draw_list* esia_draw_list_create(void);
ESIA_C_API void esia_draw_list_destroy(esia_draw_list* list);
/* Clears the list and starts over with `clip` as its outermost clip rectangle (usually the whole target). */
ESIA_C_API void esia_draw_list_reset(esia_draw_list* list, esia_rect clip);
ESIA_C_API void esia_draw_list_counts_get(const esia_draw_list* list, esia_draw_list_counts* out);
/* A 64-bit hash of everything the list holds: the same draws give the same hash (frame-change checks, tests). */
ESIA_C_API uint64_t esia_draw_list_hash(const esia_draw_list* list);

/* ------------------------------------------------------------------------------------------------ paints, styles */

typedef enum esia_paint_kind
{
    ESIA_PAINT_SOLID = 0,
    ESIA_PAINT_LINEAR = 1,
    ESIA_PAINT_RADIAL = 2,
    ESIA_PAINT_CONIC = 3,
    ESIA_PAINT_SPECTRUM = 4
} esia_paint_kind;

typedef struct esia_paint
{
    int32_t kind;      /* esia_paint_kind */
    esia_color a, b;
    float angle;       /* linear: direction; conic: start angle (radians) */
    esia_vec2 center;  /* radial / conic center (0..1 of the bounds); spectrum: from / to */
    float radius;      /* radial: fraction of the longest side */
    esia_bool loop;    /* conic: a -> b -> back to a */
} esia_paint;

ESIA_C_API esia_paint esia_paint_solid(esia_color c);
/* angle_deg: 0 = left to right, 90 = top to bottom */
ESIA_C_API esia_paint esia_paint_linear(esia_color from, esia_color to, float angle_deg);
ESIA_C_API esia_paint esia_paint_radial(esia_color inner, esia_color outer, esia_vec2 center, float radius);
ESIA_C_API esia_paint esia_paint_conic(esia_color from, esia_color to, float start_deg, esia_vec2 center);
ESIA_C_API esia_paint esia_paint_conic_loop(esia_color a, esia_color b, float start_deg, esia_vec2 center);
ESIA_C_API esia_paint esia_paint_spectrum(float alpha, float from, float to, float angle_deg);

/* Liquid glass (distances in UI units at scale 1, times esia_painter_env::metrics_scale). */
typedef struct esia_glass
{
    float blur;        /* 2: frost, the backdrop's blur radius (0 = clear) */
    float refraction;  /* 8: lensing at the rim */
    float bezel;       /* 40: radius of the curved edge */
    float dispersion;  /* 0.35: chromatic separation in the lensing band (0..1) */
    float saturation;  /* 1.3 */
    float brightness;  /* 0.03 */
    float specular;    /* 0.85: rim highlight */
    float light_angle; /* -2.2: light direction (radians; from the top left) */
    float noise;       /* 0.012: film grain */
    float legibility;  /* 0: 0..1, the backdrop's brightness pulled toward the tint's */
    float magnify;     /* 0: loupe */
    esia_color tint;   /* (1, 1, 1, 0.18): rgb tint, a = amount */
    esia_color rim;    /* (1, 1, 1, 0.35): hairline rim */
} esia_glass;

ESIA_C_API void esia_glass_init(esia_glass* glass);

/* A shape's material (esia::Style). esia_style_init sets the defaults: nothing drawn until a fill, stroke, shadow,
 * glow or glass is set. */
typedef struct esia_style
{
    uint32_t size;
    esia_bool has_fill;
    esia_paint fill;
    float radii[4];             /* top-left, top-right, bottom-right, bottom-left */
    float smoothing;            /* -1: the painter's corner smoothing */
    float stroke_width;
    esia_color stroke_color;
    float stroke_align;         /* 0 inside, 0.5 centered, 1 outside */
    float stroke_fade_to;       /* 1: alpha multiplier at the far end of the fade */
    float stroke_fade_angle;    /* pi / 2 */
    esia_color shadow_color;
    float shadow_blur;
    float shadow_spread;
    esia_vec2 shadow_offset;
    esia_bool shadow_inset;
    esia_color glow_color;
    esia_bool contain_glow;     /* true */
    float glow_radius;
    float glow_intensity;
    float inner_glow_radius;
    float inner_glow_intensity;
    esia_bool has_glass;
    esia_glass glass;
    uint32_t reserved0;         /* 0: keeps `image` on an 8-byte boundary on every ABI (bindings mirror this layout) */
    esia_texture_id image;      /* 0: none */
    esia_vec2 uv0, uv1;         /* (0, 0), (1, 1) */
    float opacity;              /* 1 */
    float shimmer;
    float shimmer_speed;        /* 0.55 */
    float noise;                /* -1: the glass default */
    esia_effect_id effect;
    float custom[4];
    float weight;               /* text drawn with this style: UI units every glyph grows by */
    esia_vec2 motion;           /* motion blur: how far it moves while the frame is shown */
    float legible;              /* text: a halo where the backdrop is too close to the fill (0..1) */
    float legible_radius;
} esia_style;

ESIA_C_API void esia_style_init(esia_style* style);
/* The fluent setters of esia::Style (each returns `style`). */
ESIA_C_API esia_style* esia_style_fill(esia_style* style, esia_color c);
ESIA_C_API esia_style* esia_style_fill_paint(esia_style* style, const esia_paint* paint);
ESIA_C_API esia_style* esia_style_radius(esia_style* style, float r);
ESIA_C_API esia_style* esia_style_radii(esia_style* style, float tl, float tr, float br, float bl);
ESIA_C_API esia_style* esia_style_stroke(esia_style* style, float width, esia_color c, float align);
ESIA_C_API esia_style* esia_style_shadow(esia_style* style, esia_color c, float blur, esia_vec2 offset, float spread);
ESIA_C_API esia_style* esia_style_inner_shadow(esia_style* style, esia_color c, float blur, esia_vec2 offset, float spread);
ESIA_C_API esia_style* esia_style_glow(esia_style* style, esia_color c, float radius, float intensity);
ESIA_C_API esia_style* esia_style_inner_glow(esia_style* style, float radius, float intensity);
ESIA_C_API esia_style* esia_style_glass(esia_style* style, const esia_glass* glass);
ESIA_C_API esia_style* esia_style_image(esia_style* style, esia_texture_id texture, esia_vec2 uv_min, esia_vec2 uv_max);
ESIA_C_API esia_style* esia_style_opacity(esia_style* style, float opacity);

/* ------------------------------------------------------------------------------------------------------- painter */

typedef struct esia_painter_env
{
    uint32_t size;
    float metrics_scale;     /* 1: DPI x user scale (glass distances are multiplied by it) */
    float corner_smoothing;  /* 0.6: continuous corners (0 circular, 1 squircle) */
    float pixel_scale;       /* 1: render-target pixels per UI unit */
    float alpha;             /* 1: the opacity every shape and text starts from */
    esia_text* text;         /* NULL: no text */
    esia_bool flat;          /* flat drawing: no shadows, glows or glass (glass a solid surface) */
    esia_color flat_surface; /* (0.11, 0.11, 0.12, 1) */
    esia_bool quad_shapes;   /* true: plain shapes as quads drawn with the text */
    float text_outline_width;      /* 0: none; an outline under every text */
    esia_color text_outline_color; /* black */
} esia_painter_env;

#define ESIA_POLYLINE_SMOOTH 1u /* a smooth curve through the points (monotone when x keeps increasing) */

ESIA_C_API void esia_painter_env_init(esia_painter_env* env);
/* A painter drawing into `list` (`env` NULL: the defaults). Cheap: one per frame, or reset it on the next list. */
ESIA_C_API esia_painter* esia_painter_create(esia_draw_list* list, const esia_painter_env* env);
ESIA_C_API void esia_painter_reset(esia_painter* painter, esia_draw_list* list, const esia_painter_env* env);
ESIA_C_API void esia_painter_destroy(esia_painter* painter);

/* shapes */
ESIA_C_API void esia_painter_rect(esia_painter* p, esia_rect r, const esia_style* s);
ESIA_C_API void esia_painter_fill_round(esia_painter* p, esia_rect r, float radius, esia_color color, float smoothing);
ESIA_C_API void esia_painter_capsule(esia_painter* p, esia_rect r, const esia_style* s);
ESIA_C_API void esia_painter_circle(esia_painter* p, esia_vec2 center, float radius, const esia_style* s);
ESIA_C_API void esia_painter_arc(esia_painter* p, esia_vec2 center, float radius, float thickness, float start, float sweep,
                                 const esia_style* s);
ESIA_C_API void esia_painter_ring(esia_painter* p, esia_vec2 center, float radius, float thickness, const esia_style* s);
ESIA_C_API void esia_painter_line(esia_painter* p, esia_vec2 a, esia_vec2 b, float thickness, const esia_style* s);
ESIA_C_API void esia_painter_line_color(esia_painter* p, esia_vec2 a, esia_vec2 b, float thickness, esia_color color);
ESIA_C_API void esia_painter_merge(esia_painter* p, esia_rect a, esia_rect b, float radius, float smoothness, const esia_style* s);
ESIA_C_API void esia_painter_image(esia_painter* p, esia_texture_id texture, esia_rect r, float radius, esia_color tint, esia_vec2 uv0,
                                   esia_vec2 uv1);
ESIA_C_API void esia_painter_polygon(esia_painter* p, const esia_vec2* points, int32_t count, const esia_style* s);
ESIA_C_API void esia_painter_parallelogram(esia_painter* p, esia_rect r, float skew_deg, const esia_style* s);
ESIA_C_API void esia_painter_regular_polygon(esia_painter* p, esia_vec2 center, float radius, int32_t sides, float rotation_deg,
                                             const esia_style* s);
ESIA_C_API void esia_painter_star(esia_painter* p, esia_vec2 center, float outer_radius, float inner_radius, int32_t points,
                                  float rotation_deg, const esia_style* s);
/* cheap primitives */
ESIA_C_API void esia_painter_fill_rect(esia_painter* p, esia_rect r, esia_color color, float rounding);
ESIA_C_API void esia_painter_hline(esia_painter* p, float x0, float x1, float y, esia_color color, float thickness);
ESIA_C_API void esia_painter_polyline(esia_painter* p, const esia_vec2* points, int32_t count, float thickness, const esia_style* s,
                                      uint32_t flags);
ESIA_C_API void esia_painter_polyline_color(esia_painter* p, const esia_vec2* points, int32_t count, float thickness,
                                            esia_color color, uint32_t flags);
/* Several open strokes as one shape (one glass, one shadow where they cross): `stroke_start` has `strokes` + 1 entries,
 * stroke k is points[stroke_start[k]] .. points[stroke_start[k + 1] - 1] (one point: a dot). */
ESIA_C_API void esia_painter_polylines(esia_painter* p, const esia_vec2* points, const int32_t* stroke_start, int32_t strokes,
                                       float thickness, const esia_style* s, uint32_t flags);
ESIA_C_API void esia_painter_area(esia_painter* p, const esia_vec2* points, int32_t count, float baseline, const esia_style* s,
                                  uint32_t flags);
ESIA_C_API void esia_painter_sector(esia_painter* p, esia_vec2 center, float inner_radius, float outer_radius, float start,
                                    float sweep, esia_color color, float inset);
ESIA_C_API void esia_painter_sector_styled(esia_painter* p, esia_vec2 center, float inner_radius, float outer_radius, float start,
                                           float sweep, const esia_style* s, float inset);
/* text: `pos` = the box's top-left; `out_size` (may be NULL) receives its size */
ESIA_C_API void esia_painter_text(esia_painter* p, esia_vec2 pos, esia_font font, esia_color color, const char* str, int32_t len,
                                  float wrap_width, uint32_t flags, esia_vec2* out_size);
/* text with a material: every glyph a distance-field shape with the style's fill, stroke, shadow, glows, glass ... */
ESIA_C_API void esia_painter_text_styled(esia_painter* p, esia_vec2 pos, esia_font font, const esia_style* s, const char* str,
                                         int32_t len, float wrap_width, uint32_t flags, esia_vec2* out_size);
/* text laid out inside `r`: align (0, 0) top-left, (0.5, 0.5) centered; ESIA_TEXT_ELLIPSIS trims to the width */
ESIA_C_API void esia_painter_text_box(esia_painter* p, esia_rect r, esia_vec2 align, esia_font font, esia_color color, const char* str,
                                      int32_t len, uint32_t flags, esia_vec2* out_size);
ESIA_C_API void esia_painter_text_box_styled(esia_painter* p, esia_rect r, esia_vec2 align, esia_font font, const esia_style* s,
                                             const char* str, int32_t len, uint32_t flags, esia_vec2* out_size);
ESIA_C_API esia_vec2 esia_painter_measure_text(esia_painter* p, esia_font font, const char* str, int32_t len, float wrap_width);
/* one glyph of an icon font optically centered on `center` (font.size = em) */
ESIA_C_API void esia_painter_icon(esia_painter* p, esia_vec2 center, esia_font font, uint32_t codepoint, esia_color color);
ESIA_C_API void esia_painter_set_text_outline(esia_painter* p, float width, esia_color color);
ESIA_C_API float esia_painter_snap_to_pixel(const esia_painter* p, float v);
/* state */
ESIA_C_API void esia_painter_push_mask(esia_painter* p, esia_rect r, float radius); /* rounded mask, depth 8 */
ESIA_C_API void esia_painter_pop_mask(esia_painter* p);
ESIA_C_API void esia_painter_push_clip(esia_painter* p, esia_rect r, esia_bool intersect);
ESIA_C_API void esia_painter_pop_clip(esia_painter* p);
ESIA_C_API void esia_painter_push_scale(esia_painter* p, esia_vec2 origin, float scale); /* depth 8 */
ESIA_C_API void esia_painter_pop_scale(esia_painter* p);
ESIA_C_API esia_vec2 esia_painter_scaled(const esia_painter* p, esia_vec2 point);
ESIA_C_API float esia_painter_scale_factor(const esia_painter* p);
ESIA_C_API void esia_painter_set_alpha(esia_painter* p, float alpha);
ESIA_C_API float esia_painter_alpha(const esia_painter* p);
/* layers: a GPU bloom halo on what is drawn between begin and end; a CSS filter: blur() + opacity on a group (layers do
 * not nest: one begun inside another draws into the outer one); edges fading toward the top / bottom of a region */
ESIA_C_API void esia_painter_begin_glow_layer(esia_painter* p, esia_color tint, float radius, float intensity, float content_opacity);
ESIA_C_API void esia_painter_end_glow_layer(esia_painter* p);
ESIA_C_API void esia_painter_begin_blur_layer(esia_painter* p, float radius, float opacity);
ESIA_C_API void esia_painter_end_blur_layer(esia_painter* p);
ESIA_C_API void esia_painter_begin_edge_fade(esia_painter* p, esia_rect region, float top, float bottom);
ESIA_C_API void esia_painter_end_edge_fade(esia_painter* p);
/* the Siri-orb light streak across `r` (time < 0: the frame clock) */
ESIA_C_API void esia_painter_light_streak(esia_painter* p, esia_rect r, float intensity, float thickness, float speed, float smile,
                                          float open, float time);

/* ----------------------------------------------------------------------------------------------------------- SVG */

/* NULL (esia_last_error says why) when the text is not SVG. */
ESIA_C_API esia_svg* esia_svg_parse(const char* str, int32_t len);
ESIA_C_API esia_svg* esia_svg_load(const char* path);
ESIA_C_API void esia_svg_destroy(esia_svg* svg);
ESIA_C_API esia_vec2 esia_svg_size(const esia_svg* svg); /* the size the file asks for, pixels */
ESIA_C_API esia_bool esia_svg_monochrome(const esia_svg* svg); /* every paint currentColor: drawn in any color */
/* The rasterized SVGs of one thread, in pages of `textures` (page_size 1024, max_pages 4 when <= 0). */
ESIA_C_API esia_svg_atlas* esia_svg_atlas_create(esia_textures* textures, int32_t page_size, int32_t max_pages);
ESIA_C_API void esia_svg_atlas_destroy(esia_svg_atlas* atlas);
ESIA_C_API void esia_svg_atlas_begin_frame(esia_svg_atlas* atlas); /* once per frame, before drawing */
/* `svg` rasterized at the size it is drawn, in `r`; `color` = currentColor (its alpha fades the whole drawing); `mask`:
 * drawn as a mask in `color` */
ESIA_C_API void esia_painter_svg(esia_painter* p, esia_svg_atlas* atlas, const esia_svg* svg, esia_rect r, esia_color color,
                                 esia_bool mask);

/* ------------------------------------------------------------------------------------------------------- devices */

typedef enum esia_format
{
    ESIA_FORMAT_UNKNOWN = 0,
    ESIA_FORMAT_RGBA8_UNORM = 1,
    ESIA_FORMAT_RGBA8_SRGB = 2,
    ESIA_FORMAT_BGRA8_UNORM = 3,
    ESIA_FORMAT_BGRA8_SRGB = 4,
    ESIA_FORMAT_RGB10A2_UNORM = 5,
    ESIA_FORMAT_RGBA16_FLOAT = 6
} esia_format;

/* The backends in this library: "null", "d3d9", "d3d10", "d3d11", "d3d12", "opengl", "gles", "vulkan", "metal"; NULL
 * past the end. "null" draws nothing (it records). */
ESIA_C_API const char* esia_backend_name(int32_t index);

typedef struct esia_headless_desc
{
    uint32_t size;
    int32_t width, height;   /* 256 x 256 */
    int32_t format;          /* ESIA_FORMAT_RGBA8_UNORM */
    esia_bool sampleable;    /* true: glass reads the target without a copy */
    int32_t samples;         /* 1 */
} esia_headless_desc;

ESIA_C_API void esia_headless_desc_init(esia_headless_desc* desc);
/* An offscreen device of `backend` with a target of the desc's size and format (`target`, owned by the device; `desc`
 * NULL: 256 x 256 RGBA8). `backend` NULL, "" or "auto": the first of the platform's preferred backends that runs on this
 * machine - Windows d3d11, d3d12, vulkan, opengl, d3d10, d3d9; Apple metal, vulkan, opengl; elsewhere vulkan, opengl,
 * gles. NULL when the machine cannot run it (no driver, no GPU). */
ESIA_C_API esia_device* esia_device_create_headless(const char* backend, const esia_headless_desc* desc, esia_target* target);

/* Host devices: Esia draws with the host's device into the host's targets. */
#define ESIA_DEVICE_DEBUG 1u          /* forward the D3D debug layer's messages (the host enabled the layer) / GL KHR_debug */
#define ESIA_DEVICE_NO_STATE_RESTORE 2u /* D3D11 / GL: the host's state is not saved and put back around a frame */
#define ESIA_DEVICE_OWNS_CONTEXT 4u   /* D3D11: the immediate context is Esia's alone (no state saved or cleared) */
#define ESIA_DEVICE_GLES 8u           /* OpenGL: an OpenGL ES 3.0 context (else GL 3.3 core) */

/* ID3D11Device*, its immediate ID3D11DeviceContext* */
ESIA_C_API esia_device* esia_device_create_d3d11(void* device, void* immediate_context, uint32_t flags);
/* ID3D12Device*, ID3D12CommandQueue* (direct). Every frame: esia_render_params::native_context = the host's
 * ID3D12GraphicsCommandList*, host_frame its frame number, native_fence / native_fence_value its ID3D12Fence* and the
 * value signalled after that list (or 0: slots recycled frames_in_flight frames later). */
ESIA_C_API esia_device* esia_device_create_d3d12(void* device, void* queue, int32_t frames_in_flight, uint32_t flags);
/* On the host's current context. `get_proc_address` NULL: the platform's (WGL / EGL / GLX). */
ESIA_C_API esia_device* esia_device_create_opengl(void* (*get_proc_address)(const char* name), uint32_t flags);

typedef struct esia_vulkan_desc
{
    uint32_t size;
    void* get_instance_proc_addr;   /* PFN_vkGetInstanceProcAddr; NULL: the system loader */
    void* instance;                 /* VkInstance */
    void* physical_device;          /* VkPhysicalDevice */
    void* device;                   /* VkDevice */
    uint32_t queue_family;          /* a graphics queue family */
    void* queue;                    /* VkQueue of that family */
    uint32_t api_version;           /* the version `device` was created with (>= 1.1); 0 = 1.1 */
    int32_t frames_in_flight;       /* 2 */
    esia_bool dual_src_blend;       /* the device has dualSrcBlend: sub-pixel text */
    esia_bool dynamic_rendering;    /* Vulkan 1.3 dynamicRendering or VK_KHR_dynamic_rendering enabled; else render passes */
    esia_bool debug_utils;          /* VK_EXT_debug_utils on the instance */
} esia_vulkan_desc;

ESIA_C_API void esia_vulkan_desc_init(esia_vulkan_desc* desc);
/* Every frame: esia_render_params::native_context = the host's VkCommandBuffer (recording, outside a render pass),
 * host_frame its frame number. */
ESIA_C_API esia_device* esia_device_create_vulkan(const esia_vulkan_desc* desc);
/* id<MTLDevice>, id<MTLCommandQueue> (NULL: the device's own); native_context = the host's id<MTLCommandBuffer> */
ESIA_C_API esia_device* esia_device_create_metal(void* device, void* command_queue);
ESIA_C_API void esia_device_destroy(esia_device* device);
ESIA_C_API const char* esia_device_backend(const esia_device* device); /* "d3d11" ... */
ESIA_C_API const char* esia_device_adapter(const esia_device* device); /* the GPU, as the driver names it ("" if unknown) */

/* Targets. A wrapped host target holds a reference to the host's object: esia_device_destroy_target before the host
 * resizes or releases it (IDXGISwapChain::ResizeBuffers). Wrapping the same object again returns the same target. */
ESIA_C_API esia_target esia_d3d11_wrap_render_target(esia_device* device, void* render_target_view);
/* ID3D12Resource*, the D3D12_CPU_DESCRIPTOR_HANDLE of its RTV (.ptr), its DXGI_FORMAT, the D3D12_RESOURCE_STATES it is in
 * whenever no frame records */
ESIA_C_API esia_target esia_d3d12_wrap_render_target(esia_device* device, void* resource, uint64_t rtv_descriptor, uint32_t dxgi_format,
                                                     uint32_t state);
/* fbo 0 = the default framebuffer; color_texture: the GL texture attached to it, if any (glass then reads it directly) */
ESIA_C_API esia_target esia_opengl_wrap_framebuffer(esia_device* device, uint32_t fbo, int32_t width, int32_t height, int32_t format,
                                                    uint32_t color_texture, int32_t samples);
/* VkImage, VkImageView, VkFormat, size, samples, VkImageLayout on entry and on exit, VkImageUsageFlags */
ESIA_C_API esia_target esia_vulkan_wrap_image(esia_device* device, uint64_t image, uint64_t view, uint32_t vk_format, int32_t width,
                                              int32_t height, int32_t samples, uint32_t layout_on_entry, uint32_t layout_on_exit,
                                              uint32_t usage);
/* id<MTLTexture> */
ESIA_C_API esia_target esia_metal_wrap_texture(esia_device* device, void* texture);
/* An offscreen render target of the device (sampleable: also a texture glass can read directly). */
ESIA_C_API esia_target esia_device_create_target(esia_device* device, int32_t width, int32_t height, int32_t format,
                                                 esia_bool sampleable);
ESIA_C_API void esia_device_destroy_target(esia_device* device, esia_target target);
/* The target's pixels as RGBA8 rows (top row first), width * height * 4 bytes into `rgba` (`capacity` bytes); waits
 * for the GPU. ESIA_FALSE when the device cannot read back or the buffer is too small. */
ESIA_C_API esia_bool esia_device_read_pixels(esia_device* device, esia_target target, int32_t x, int32_t y, int32_t width,
                                             int32_t height, void* rgba, size_t capacity);

/* ------------------------------------------------------------------------------------------------------ renderer */

/* One frame: draw lists back to front, and the target's extent in UI units. */
typedef struct esia_frame
{
    esia_draw_list* const* lists;
    int32_t list_count;
    esia_vec2 display_pos;        /* UI-unit origin of the target: (0, 0) */
    esia_vec2 display_size;       /* UI units */
    esia_vec2 framebuffer_scale;  /* render-target pixels per UI unit: (1, 1) */
    double time;                  /* the shader clock, seconds */
    float delta_time;
} esia_frame;

ESIA_C_API void esia_frame_init(esia_frame* frame, esia_draw_list* const* lists, int32_t list_count, float width, float height);

typedef enum esia_hdr_encoding
{
    ESIA_HDR_NONE = 0,   /* SDR */
    ESIA_HDR_SCRGB = 1,  /* linear BT.709, 1.0 = 80 nits: an RGBA16_FLOAT target */
    ESIA_HDR_PQ2020 = 2  /* SMPTE ST 2084, BT.2020 primaries: an RGB10A2 target (HDR10) */
} esia_hdr_encoding;

typedef struct esia_render_params
{
    uint32_t size;
    void* native_context;          /* the host's recording context (D3D12 command list, VkCommandBuffer, MTLCommandBuffer) */
    uint64_t host_frame;           /* the host's frame number (D3D12 / Vulkan host lists) */
    void* native_fence;            /* D3D12: the ID3D12Fence the host signals after the list */
    uint64_t native_fence_value;
    float text_gamma;              /* 1.8 */
    float text_grayscale_contrast; /* 0.5 */
    float text_cleartype_contrast; /* 0.5 */
    float text_cleartype_level;    /* 1 */
    esia_bool subpixel_text;       /* true: an opaque target (sub-pixel pages with per-channel alpha) */
    int32_t max_backdrop_captures; /* 64 */
    esia_bool target_static;       /* the host gives the target the same content before every frame: glass reuses captures */
    int32_t backdrop_reuse_frames; /* 0; a live background: captures serve this many frames */
    esia_bool light_enabled;       /* one light for every glass rim and shadow */
    esia_vec2 light_position;      /* UI units (height 0: the direction towards it) */
    float light_height;            /* UI units above the screen; 0: directional */
    int32_t hdr_encoding;          /* esia_hdr_encoding */
    float hdr_paper_white_nits;    /* 203 */
    esia_bool profile;             /* true: GPU time per category */
} esia_render_params;

typedef struct esia_render_stats
{
    int32_t draw_calls, passes, fx_instances, fx_batches;
    int32_t backdrop_captures, direct_captures, reused_captures, restored_captures;
    int32_t glow_layers, blur_layers, direct_blur_layers;
    int32_t vertices, indices, quads;
    esia_bool over_budget;
    esia_bool gpu_valid;
    uint64_t gpu_frame;            /* the frame the GPU times belong to (a few frames old) */
    float gpu_total_ms;
    float gpu_category_ms[5];      /* capture, layer, fx, fx with glass, geometry */
} esia_render_stats;

ESIA_C_API void esia_render_params_init(esia_render_params* params);
ESIA_C_API esia_renderer* esia_renderer_create(esia_device* device);
ESIA_C_API void esia_renderer_destroy(esia_renderer* renderer);
/* Draws `frame` into `target` (`textures` may be NULL when nothing uses one; `params` NULL: the defaults). ESIA_FALSE
 * when the device refused the frame. */
ESIA_C_API esia_bool esia_renderer_render(esia_renderer* renderer, const esia_frame* frame, esia_textures* textures, esia_target target,
                                          const esia_render_params* params);
ESIA_C_API void esia_renderer_stats(const esia_renderer* renderer, esia_render_stats* out);
/* Releases the size-dependent surfaces (backdrop copy, pyramid, layers); they come back when needed. */
ESIA_C_API void esia_renderer_release_surfaces(esia_renderer* renderer);
/* A user effect: HLSL defining `float4 WgtEffect(WgtFx fx)` (docs/REWRITE.md); shapes use it with esia_style::effect. */
ESIA_C_API void esia_renderer_set_effect_source(esia_renderer* renderer, esia_effect_id id, const char* name, const char* hlsl);

/* ------------------------------------------------------------------------------- drawing from any thread */

/* Drawing published from any thread to the thread that renders (esia/render/draw_queue.hpp): one object for every
 * thread. A thread just draws - its batch begins with its first call and is published when its next burst of drawing
 * begins after a pause; esia_draw_queue_commit publishes it at once (the lowest latency) and from then on that thread's
 * batches end only at its commits (a thread that draws only now and then commits: its last drawing would wait for its
 * next). The render thread draws every thread's latest whole batch (never half of one) until a newer one comes; its
 * own drawing shows in the same frame. Text needs the FreeType text system (any thread). */
typedef struct esia_draw_queue esia_draw_queue;

typedef struct esia_draw_queue_desc
{
    uint32_t size;
    esia_text* text;        /* NULL: shapes only */
    esia_font font;         /* esia_draw_queue_add_text's */
    double max_age;         /* > 0: a thread's drawing older than this many seconds is not drawn */
    esia_painter_env env;   /* what every thread's painter draws with (its `text`: the queue's) */
} esia_draw_queue_desc;

ESIA_C_API void esia_draw_queue_desc_init(esia_draw_queue_desc* desc);
ESIA_C_API esia_draw_queue* esia_draw_queue_create(const esia_draw_queue_desc* desc);
/* after every thread stopped drawing through it and the last render using it returned */
ESIA_C_API void esia_draw_queue_destroy(esia_draw_queue* queue);
/* the queue's painter (the whole Painter API): each call through it draws into the calling thread's batch. One handle for
 * every thread, good as long as the queue (keep it); the queue's, not the caller's to destroy or reset. Then publishing: */
ESIA_C_API esia_painter* esia_draw_queue_painter(esia_draw_queue* queue);
ESIA_C_API void esia_draw_queue_commit(esia_draw_queue* queue);
ESIA_C_API void esia_draw_queue_discard(esia_draw_queue* queue);         /* drops the batch being drawn */
ESIA_C_API void esia_draw_queue_clear(esia_draw_queue* queue);           /* this thread's drawing goes */
ESIA_C_API void esia_draw_queue_set_order(esia_draw_queue* queue, int32_t order);   /* its place (ascending; 0, first come) */
ESIA_C_API void esia_draw_queue_release_thread(esia_draw_queue* queue);  /* forgets this thread (ended threads go anyway) */
/* What threads draw for - the target in UI units, its pixels per unit, the clock (seconds; < 0: none) - from now on,
 * instead of each render's frame (the default; before the first render: no bounds, one pixel per unit). */
ESIA_C_API void esia_draw_queue_set_frame(esia_draw_queue* queue, esia_rect clip, float pixels_per_unit, double time);
/* Dear ImGui's ImDrawList on the calling thread's list: colors 0xAABBGGRR (IM_COL32), the same arguments; `segments`
 * is ignored (exact shapes); flags: ImDrawFlags (rounded corners; 1 = a closed polyline) */
ESIA_C_API void esia_draw_queue_add_line(esia_draw_queue* q, esia_vec2 a, esia_vec2 b, uint32_t col, float thickness);
ESIA_C_API void esia_draw_queue_add_rect(esia_draw_queue* q, esia_vec2 min, esia_vec2 max, uint32_t col, float rounding, int32_t flags,
                                         float thickness);
ESIA_C_API void esia_draw_queue_add_rect_filled(esia_draw_queue* q, esia_vec2 min, esia_vec2 max, uint32_t col, float rounding, int32_t flags);
ESIA_C_API void esia_draw_queue_add_circle(esia_draw_queue* q, esia_vec2 center, float radius, uint32_t col, int32_t segments, float thickness);
ESIA_C_API void esia_draw_queue_add_circle_filled(esia_draw_queue* q, esia_vec2 center, float radius, uint32_t col, int32_t segments);
ESIA_C_API void esia_draw_queue_add_triangle(esia_draw_queue* q, esia_vec2 a, esia_vec2 b, esia_vec2 c, uint32_t col, float thickness);
ESIA_C_API void esia_draw_queue_add_triangle_filled(esia_draw_queue* q, esia_vec2 a, esia_vec2 b, esia_vec2 c, uint32_t col);
ESIA_C_API void esia_draw_queue_add_polyline(esia_draw_queue* q, const esia_vec2* points, int32_t count, uint32_t col, int32_t flags,
                                             float thickness);
ESIA_C_API void esia_draw_queue_add_text(esia_draw_queue* q, esia_vec2 pos, uint32_t col, const char* str, int32_t len);
ESIA_C_API void esia_draw_queue_add_text_font(esia_draw_queue* q, esia_font font, esia_vec2 pos, uint32_t col, const char* str, int32_t len);
/* The render thread: `frame`'s lists and, above them, every thread's latest drawing (`frame` may have no lists). */
ESIA_C_API esia_bool esia_renderer_render_queue(esia_renderer* renderer, const esia_frame* frame, esia_draw_queue* queue, esia_textures* textures,
                                               esia_target target, const esia_render_params* params);
ESIA_C_API int32_t esia_draw_queue_threads(const esia_draw_queue* queue);   /* threads with drawing up */

/* ----------------------------------------------------------------------------------------- Win32 window surface */

/* A Direct3D 11 device and a flip-model swap chain for a window (Windows only; elsewhere create returns NULL): the
 * quickest way to draw into a WinForms / WPF (HwndHost) / Win32 window. The surface owns its esia_device (destroy the
 * renderer first, then the surface). */
typedef struct esia_win32_surface_desc
{
    uint32_t size;
    esia_bool debug;         /* the D3D11 debug layer (Graphics Tools installed) */
    esia_bool low_power;     /* the power-saving GPU instead of the high-performance one */
} esia_win32_surface_desc;

ESIA_C_API void esia_win32_surface_desc_init(esia_win32_surface_desc* desc);
ESIA_C_API esia_win32_surface* esia_win32_surface_create(void* hwnd, const esia_win32_surface_desc* desc);
ESIA_C_API void esia_win32_surface_destroy(esia_win32_surface* surface);
ESIA_C_API esia_device* esia_win32_surface_device(esia_win32_surface* surface);
/* Starts a frame: follows the window's client size (resizing the buffers), waits until a buffer is free, clears it to
 * `clear` (NULL: not cleared - its content is undefined) and returns it as the target; its size in pixels goes to
 * `width` / `height`. 0 when the window has no area (minimized): skip the frame. */
ESIA_C_API esia_target esia_win32_surface_begin(esia_win32_surface* surface, const esia_color* clear, int32_t* width, int32_t* height);
ESIA_C_API esia_bool esia_win32_surface_present(esia_win32_surface* surface, esia_bool vsync);
/* The window's DPI scale (its DPI / 96; 1 where it cannot be read). */
ESIA_C_API float esia_win32_dpi_scale(void* hwnd);

#ifdef __cplusplus
}
#endif

#endif
