// Esia - the C API (include/esia/c/esia.h): the library, textures, text, draw lists, styles, the Painter, SVG and the
// renderer. Devices: esia_c_devices.cpp; drawing from any thread: esia_c_queue.cpp; the Win32 window surface:
// esia_c_win32.cpp.
#include "esia_c_internal.hpp"

#include "esia/text/system_fonts.hpp"
#if ESIA_C_HAS_FREETYPE
#include "esia/text/freetype.hpp"
#endif

#include <algorithm>
#include <cstring>

namespace esia::c
{
    namespace
    {
        thread_local std::string t_error;
    }

    void SetError(std::string message) { t_error = std::move(message); }
    void ClearError() { t_error.clear(); }
}

using namespace esia;
using esia::c::SetError;
using esia::c::ToColor;
using esia::c::ToFont;
using esia::c::ToRect;
using esia::c::ToVec2;
using esia::c::View;

namespace
{
    // A caller's versioned struct (its first field is `size`) as this library's: the fields it knew, the defaults after.
    template <class T>
    const T& Versioned(const T* in, T& scratch, void (*init)(T*))
    {
        if (in && in->size >= sizeof(T))
            return *in;
        init(&scratch);
        if (in && in->size > sizeof(std::uint32_t))
            std::memcpy(reinterpret_cast<unsigned char*>(&scratch) + sizeof(std::uint32_t),
                        reinterpret_cast<const unsigned char*>(in) + sizeof(std::uint32_t), in->size - sizeof(std::uint32_t));
        return scratch;
    }

    Paint ToPaint(const esia_paint& p)
    {
        Paint q;
        q.kind = (p.kind >= ESIA_PAINT_SOLID && p.kind <= ESIA_PAINT_SPECTRUM) ? (fx::PaintKind)p.kind : fx::PaintKind::Solid;
        q.a = ToColor(p.a);
        q.b = ToColor(p.b);
        q.angle = p.angle;
        q.center = ToVec2(p.center);
        q.radius = p.radius;
        q.loop = p.loop != 0;
        return q;
    }

    esia_paint FromPaint(const Paint& p)
    {
        esia_paint q;
        q.kind = (std::int32_t)p.kind;
        q.a = esia::c::FromColor(p.a);
        q.b = esia::c::FromColor(p.b);
        q.angle = p.angle;
        q.center = esia::c::FromVec2(p.center);
        q.radius = p.radius;
        q.loop = p.loop ? ESIA_TRUE : ESIA_FALSE;
        return q;
    }

    GlassMaterial ToGlass(const esia_glass& g)
    {
        GlassMaterial m;
        m.blur = g.blur;
        m.refraction = g.refraction;
        m.bezel = g.bezel;
        m.dispersion = g.dispersion;
        m.saturation = g.saturation;
        m.brightness = g.brightness;
        m.specular = g.specular;
        m.lightAngle = g.light_angle;
        m.noise = g.noise;
        m.legibility = g.legibility;
        m.magnify = g.magnify;
        m.tint = ToColor(g.tint);
        m.rim = ToColor(g.rim);
        return m;
    }

    void ToStyle(const esia_style* in, Style& s)
    {
        esia_style scratch;
        const esia_style& c = Versioned(in, scratch, &esia_style_init);
        s.hasFill = c.has_fill != 0;
        s.fill = ToPaint(c.fill);
        for (int i = 0; i < 4; ++i)
            s.radii[i] = c.radii[i];
        s.smoothing = c.smoothing;
        s.strokeWidth = c.stroke_width;
        s.strokeColor = ToColor(c.stroke_color);
        s.strokeAlign = c.stroke_align;
        s.strokeFadeTo = c.stroke_fade_to;
        s.strokeFadeAngle = c.stroke_fade_angle;
        s.shadowColor = ToColor(c.shadow_color);
        s.shadowBlur = c.shadow_blur;
        s.shadowSpread = c.shadow_spread;
        s.shadowOffset = ToVec2(c.shadow_offset);
        s.shadowInset = c.shadow_inset != 0;
        s.glowColor = ToColor(c.glow_color);
        s.containGlow = c.contain_glow != 0;
        s.glowRadius = c.glow_radius;
        s.glowIntensity = c.glow_intensity;
        s.innerGlowRadius = c.inner_glow_radius;
        s.innerGlowIntensity = c.inner_glow_intensity;
        s.hasGlass = c.has_glass != 0;
        s.glass = ToGlass(c.glass);
        s.image = c.image;
        s.uv0 = ToVec2(c.uv0);
        s.uv1 = ToVec2(c.uv1);
        s.opacity = c.opacity;
        s.shimmer = c.shimmer;
        s.shimmerSpeed = c.shimmer_speed;
        s.noise = c.noise;
        s.effect = c.effect;
        for (int i = 0; i < 4; ++i)
            s.custom[i] = c.custom[i];
        s.weight = c.weight;
        s.motion = ToVec2(c.motion);
        s.legible = c.legible;
        s.legibleRadius = c.legible_radius;
    }

    PainterEnv ToEnv(const esia_painter_env* in)
    {
        esia_painter_env scratch;
        const esia_painter_env& e = Versioned(in, scratch, &esia_painter_env_init);
        PainterEnv env;
        env.metricsScale = e.metrics_scale;
        env.cornerSmoothing = e.corner_smoothing;
        env.pixelScale = e.pixel_scale;
        env.alpha = e.alpha;
        env.text = e.text ? e.text->system.get() : nullptr;
        env.flat = e.flat != 0;
        env.flatSurface = ToColor(e.flat_surface);
        env.quadShapes = e.quad_shapes != 0;
        env.textOutline.width = e.text_outline_width;
        env.textOutline.color = ToColor(e.text_outline_color);
        return env;
    }

    // a painter's C++ object, or null (no painter, or one never reset onto a list); a queue's: the calling thread's (its
    // batch begun if none is open)
    Painter* P(esia_painter* p) { return !p ? nullptr : p->queue ? &p->queue->Paint() : p->painter ? &*p->painter : nullptr; }
    const Painter* P(const esia_painter* p) { return !p ? nullptr : p->queue ? &p->queue->Paint() : p->painter ? &*p->painter : nullptr; }

    void Out(esia_vec2* out, Vec2 v)
    {
        if (out)
            *out = esia::c::FromVec2(v);
    }
}

PainterEnv esia::c::ToPainterEnv(const esia_painter_env* env) { return ToEnv(env); }

// ------------------------------------------------------------------------------------------------------- library

extern "C" {

ESIA_C_API uint32_t esia_api_version(void) { return ESIA_API_VERSION; }
ESIA_C_API const char* esia_version_string(void) { return ESIA_C_VERSION_STRING; }
ESIA_C_API const char* esia_last_error(void) { return esia::c::t_error.c_str(); }
ESIA_C_API void esia_clear_error(void) { esia::c::ClearError(); }

ESIA_C_API esia_vec2 esia_vec2_xy(float x, float y) { return {x, y}; }
ESIA_C_API esia_rect esia_rect_xywh(float x, float y, float width, float height) { return {x, y, x + width, y + height}; }
ESIA_C_API esia_color esia_rgba(float r, float g, float b, float a) { return {r, g, b, a}; }
ESIA_C_API esia_color esia_hex(uint32_t rgb, float alpha) { return esia::c::FromColor(Color::Hex(rgb, alpha)); }

// ------------------------------------------------------------------------------------------------------ textures

ESIA_C_API esia_textures* esia_textures_create(void)
{
    ESIA_C_GUARD_BEGIN
    return new esia_textures();
    ESIA_C_GUARD_END(nullptr)
}

ESIA_C_API void esia_textures_destroy(esia_textures* textures) { delete textures; }

ESIA_C_API esia_texture_id esia_texture_create(esia_textures* textures, int32_t format, int32_t width, int32_t height, const void* pixels,
                                               int32_t row_pitch)
{
    if (!textures || width <= 0 || height <= 0 || (format != ESIA_TEXTURE_RGBA8 && format != ESIA_TEXTURE_ALPHA8))
    {
        SetError("esia_texture_create: no registry, an empty size or an unknown format");
        return 0;
    }
    ESIA_C_GUARD_BEGIN
    TextureInfo info;
    info.format = format == ESIA_TEXTURE_ALPHA8 ? TextureFormat::Alpha8 : TextureFormat::RGBA8;
    info.width = width;
    info.height = height;
    return textures->registry.Create(info, pixels, row_pitch);
    ESIA_C_GUARD_END(0)
}

ESIA_C_API esia_bool esia_texture_update(esia_textures* textures, esia_texture_id texture, int32_t x, int32_t y, int32_t width,
                                         int32_t height, const void* pixels, int32_t row_pitch)
{
    if (!textures || !pixels)
    {
        SetError("esia_texture_update: no registry or no pixels");
        return ESIA_FALSE;
    }
    ESIA_C_GUARD_BEGIN
    if (!textures->registry.Update(texture, x, y, width, height, pixels, row_pitch))
    {
        SetError("esia_texture_update: an unknown texture or a rectangle outside it");
        return ESIA_FALSE;
    }
    return ESIA_TRUE;
    ESIA_C_GUARD_END(ESIA_FALSE)
}

ESIA_C_API void esia_texture_destroy(esia_textures* textures, esia_texture_id texture)
{
    if (!textures)
        return;
    ESIA_C_GUARD_BEGIN
    textures->registry.Destroy(texture);
    ESIA_C_GUARD_END_VOID
}

// ---------------------------------------------------------------------------------------------------------- text

ESIA_C_API void esia_text_desc_init(esia_text_desc* desc)
{
    if (!desc)
        return;
    *desc = {};
    desc->size = sizeof(esia_text_desc);
    desc->atlas_page_size = 2048;
    desc->atlas_max_pages = 4;
    desc->field_threads = -1;
}

ESIA_C_API esia_text* esia_text_create(esia_textures* textures, const esia_text_desc* desc)
{
    if (!textures)
    {
        SetError("esia_text_create: no texture registry");
        return nullptr;
    }
#if ESIA_C_HAS_FREETYPE
    ESIA_C_GUARD_BEGIN
    esia_text_desc scratch;
    const esia_text_desc& d = Versioned(desc, scratch, &esia_text_desc_init);
    text::FreeTypeDesc ft;
    if (d.atlas_page_size > 0)
        ft.atlasPageSize = d.atlas_page_size;
    if (d.atlas_max_pages > 0)
        ft.atlasMaxPages = d.atlas_max_pages;
    ft.fieldThreads = d.field_threads;
    if (d.field_cache_directory)
        ft.fieldCacheDirectory = d.field_cache_directory;
    if (d.rendering && *d.rendering)
    {
        std::string error;
        if (!text::ParseTextRendering(d.rendering, ft.rendering, &error))
        {
            SetError("esia_text_create: rendering: " + error);
            return nullptr;
        }
    }
    auto t = std::make_unique<esia_text>();
    t->system = text::CreateFreeTypeTextSystem(textures->registry, ft);
    if (!t->system)
    {
        SetError("esia_text_create: FreeType did not start");
        return nullptr;
    }
    return t.release();
    ESIA_C_GUARD_END(nullptr)
#else
    (void)desc;
    SetError("esia_text_create: this library was built without the FreeType text system (ESIA_TEXT_FREETYPE)");
    return nullptr;
#endif
}

ESIA_C_API void esia_text_destroy(esia_text* text) { delete text; }

ESIA_C_API esia_font_id esia_text_add_font_file(esia_text* text, const char* path, int32_t face_index)
{
    if (!text || !path)
    {
        SetError("esia_text_add_font_file: no text system or no path");
        return 0;
    }
    ESIA_C_GUARD_BEGIN
    const text::FontId id = text->system->AddFontFile(path, face_index);
    if (!id)
        SetError(std::string("esia_text_add_font_file: cannot load ") + path);
    return id;
    ESIA_C_GUARD_END(0)
}

ESIA_C_API esia_font_id esia_text_add_font_memory(esia_text* text, const void* data, size_t size, int32_t face_index)
{
    if (!text || !data || !size)
    {
        SetError("esia_text_add_font_memory: no text system or no data");
        return 0;
    }
    ESIA_C_GUARD_BEGIN
    std::unique_ptr<unsigned char[]> copy(new unsigned char[size]);
    std::memcpy(copy.get(), data, size);
    const text::FontId id = text->system->AddFontMemory(copy.get(), size, face_index);
    if (!id)
    {
        SetError("esia_text_add_font_memory: not a font FreeType reads");
        return 0;
    }
    text->fontData.push_back(std::move(copy));
    return id;
    ESIA_C_GUARD_END(0)
}

ESIA_C_API esia_font_id esia_text_add_system_font(esia_text* text, const char* family, int32_t weight, esia_bool italic)
{
    if (!text || !family)
    {
        SetError("esia_text_add_system_font: no text system or no family");
        return 0;
    }
    ESIA_C_GUARD_BEGIN
    const auto found = text::FindSystemFont(family, weight > 0 ? weight : 400, italic ? text::FontStyle::Italic : text::FontStyle::Upright);
    if (!found)
    {
        SetError(std::string("esia_text_add_system_font: no installed family ") + family);
        return 0;
    }
    const text::FontId id = text::AddSystemFont(*text->system, *found);
    if (!id)
        SetError("esia_text_add_system_font: cannot load " + found->path);
    return id;
    ESIA_C_GUARD_END(0)
}

ESIA_C_API void esia_text_add_fallback(esia_text* text, esia_font_id font)
{
    if (!text || !font)
        return;
    ESIA_C_GUARD_BEGIN
    text->system->AddFallback(font);
    ESIA_C_GUARD_END_VOID
}

ESIA_C_API int32_t esia_text_add_default_fallbacks(esia_text* text, esia_font_id* first)
{
    if (first)
        *first = 0;
    if (!text)
    {
        SetError("esia_text_add_default_fallbacks: no text system");
        return 0;
    }
    ESIA_C_GUARD_BEGIN
    const std::vector<text::FontId> ids = text::AddFallbackFonts(*text->system, text::FindDefaultFallbackFonts());
    if (first && !ids.empty())
        *first = ids.front();
    if (ids.empty())
        SetError("esia_text_add_default_fallbacks: none of the platform's fallback fonts is installed");
    return (int32_t)ids.size();
    ESIA_C_GUARD_END(0)
}

ESIA_C_API esia_bool esia_text_set_rendering(esia_text* text, const char* spec)
{
    if (!text || !spec)
    {
        SetError("esia_text_set_rendering: no text system or no spec");
        return ESIA_FALSE;
    }
    ESIA_C_GUARD_BEGIN
    text::TextRendering r;
    std::string error;
    if (!text::ParseTextRendering(spec, r, &error))
    {
        SetError("esia_text_set_rendering: " + error);
        return ESIA_FALSE;
    }
    text->system->SetRendering(r);
    return ESIA_TRUE;
    ESIA_C_GUARD_END(ESIA_FALSE)
}

ESIA_C_API void esia_text_new_frame(esia_text* text, float pixels_per_unit, double time)
{
    if (!text)
        return;
    ESIA_C_GUARD_BEGIN
    text->system->NewFrame({pixels_per_unit > 0.0f ? pixels_per_unit : 1.0f, time});
    ESIA_C_GUARD_END_VOID
}

ESIA_C_API void esia_text_measure(esia_text* text, esia_font font, const char* str, int32_t len, float wrap_width, uint32_t flags,
                                  esia_text_metrics* out)
{
    if (!out)
        return;
    *out = {};
    if (!text)
        return;
    ESIA_C_GUARD_BEGIN
    const text::TextMetrics m = text->system->Measure(ToFont(font), View(str, len), wrap_width, flags);
    out->size = esia::c::FromVec2(m.size);
    out->baseline = m.baseline;
    out->lines = m.lines;
    ESIA_C_GUARD_END_VOID
}

// ---------------------------------------------------------------------------------------------------- draw lists

ESIA_C_API esia_draw_list* esia_draw_list_create(void)
{
    ESIA_C_GUARD_BEGIN
    auto* l = new esia_draw_list();
    l->list.Reset(Rect(0, 0, 0, 0));
    return l;
    ESIA_C_GUARD_END(nullptr)
}

ESIA_C_API void esia_draw_list_destroy(esia_draw_list* list) { delete list; }

ESIA_C_API void esia_draw_list_reset(esia_draw_list* list, esia_rect clip)
{
    if (!list)
        return;
    ESIA_C_GUARD_BEGIN
    list->list.Reset(ToRect(clip));
    ESIA_C_GUARD_END_VOID
}

ESIA_C_API void esia_draw_list_counts_get(const esia_draw_list* list, esia_draw_list_counts* out)
{
    if (!out)
        return;
    *out = {};
    if (!list)
        return;
    const DrawList& l = list->list;
    out->vertices = (uint32_t)l.Vertices().size();
    out->indices = (uint32_t)l.Indices().size();
    out->quads = (uint32_t)l.Quads().size();
    out->fx_instances = (uint32_t)l.FxInstances().size();
    out->commands = (uint32_t)l.Commands().size();
    out->layers = (uint32_t)l.Layers().size();
}

ESIA_C_API uint64_t esia_draw_list_hash(const esia_draw_list* list) { return list ? list->list.ContentHash() : 0; }

// ------------------------------------------------------------------------------------------------ paints, styles

ESIA_C_API esia_paint esia_paint_solid(esia_color c) { return FromPaint(Paint::Solid(ToColor(c))); }
ESIA_C_API esia_paint esia_paint_linear(esia_color from, esia_color to, float angle_deg)
{
    return FromPaint(Paint::Linear(ToColor(from), ToColor(to), angle_deg));
}
ESIA_C_API esia_paint esia_paint_radial(esia_color inner, esia_color outer, esia_vec2 center, float radius)
{
    return FromPaint(Paint::Radial(ToColor(inner), ToColor(outer), ToVec2(center), radius));
}
ESIA_C_API esia_paint esia_paint_conic(esia_color from, esia_color to, float start_deg, esia_vec2 center)
{
    return FromPaint(Paint::Conic(ToColor(from), ToColor(to), start_deg, ToVec2(center)));
}
ESIA_C_API esia_paint esia_paint_conic_loop(esia_color a, esia_color b, float start_deg, esia_vec2 center)
{
    return FromPaint(Paint::ConicLoop(ToColor(a), ToColor(b), start_deg, ToVec2(center)));
}
ESIA_C_API esia_paint esia_paint_spectrum(float alpha, float from, float to, float angle_deg)
{
    return FromPaint(Paint::Spectrum(alpha, from, to, angle_deg));
}

ESIA_C_API void esia_glass_init(esia_glass* glass)
{
    if (!glass)
        return;
    const GlassMaterial m;
    glass->blur = m.blur;
    glass->refraction = m.refraction;
    glass->bezel = m.bezel;
    glass->dispersion = m.dispersion;
    glass->saturation = m.saturation;
    glass->brightness = m.brightness;
    glass->specular = m.specular;
    glass->light_angle = m.lightAngle;
    glass->noise = m.noise;
    glass->legibility = m.legibility;
    glass->magnify = m.magnify;
    glass->tint = esia::c::FromColor(m.tint);
    glass->rim = esia::c::FromColor(m.rim);
}

ESIA_C_API void esia_style_init(esia_style* style)
{
    if (!style)
        return;
    const Style s;
    *style = {};
    style->size = sizeof(esia_style);
    style->has_fill = s.hasFill ? ESIA_TRUE : ESIA_FALSE;
    style->fill = FromPaint(s.fill);
    for (int i = 0; i < 4; ++i)
        style->radii[i] = s.radii[i];
    style->smoothing = s.smoothing;
    style->stroke_width = s.strokeWidth;
    style->stroke_color = esia::c::FromColor(s.strokeColor);
    style->stroke_align = s.strokeAlign;
    style->stroke_fade_to = s.strokeFadeTo;
    style->stroke_fade_angle = s.strokeFadeAngle;
    style->shadow_color = esia::c::FromColor(s.shadowColor);
    style->shadow_blur = s.shadowBlur;
    style->shadow_spread = s.shadowSpread;
    style->shadow_offset = esia::c::FromVec2(s.shadowOffset);
    style->shadow_inset = s.shadowInset ? ESIA_TRUE : ESIA_FALSE;
    style->glow_color = esia::c::FromColor(s.glowColor);
    style->contain_glow = s.containGlow ? ESIA_TRUE : ESIA_FALSE;
    style->glow_radius = s.glowRadius;
    style->glow_intensity = s.glowIntensity;
    style->inner_glow_radius = s.innerGlowRadius;
    style->inner_glow_intensity = s.innerGlowIntensity;
    style->has_glass = s.hasGlass ? ESIA_TRUE : ESIA_FALSE;
    esia_glass_init(&style->glass);
    style->image = s.image;
    style->uv0 = esia::c::FromVec2(s.uv0);
    style->uv1 = esia::c::FromVec2(s.uv1);
    style->opacity = s.opacity;
    style->shimmer = s.shimmer;
    style->shimmer_speed = s.shimmerSpeed;
    style->noise = s.noise;
    style->effect = s.effect;
    for (int i = 0; i < 4; ++i)
        style->custom[i] = s.custom[i];
    style->weight = s.weight;
    style->motion = esia::c::FromVec2(s.motion);
    style->legible = s.legible;
    style->legible_radius = s.legibleRadius;
}

ESIA_C_API esia_style* esia_style_fill(esia_style* style, esia_color c)
{
    if (style)
    {
        style->has_fill = ESIA_TRUE;
        style->fill = esia_paint_solid(c);
    }
    return style;
}

ESIA_C_API esia_style* esia_style_fill_paint(esia_style* style, const esia_paint* paint)
{
    if (style && paint)
    {
        style->has_fill = ESIA_TRUE;
        style->fill = *paint;
    }
    return style;
}

ESIA_C_API esia_style* esia_style_radius(esia_style* style, float r)
{
    if (style)
        style->radii[0] = style->radii[1] = style->radii[2] = style->radii[3] = r;
    return style;
}

ESIA_C_API esia_style* esia_style_radii(esia_style* style, float tl, float tr, float br, float bl)
{
    if (style)
    {
        style->radii[0] = tl;
        style->radii[1] = tr;
        style->radii[2] = br;
        style->radii[3] = bl;
    }
    return style;
}

ESIA_C_API esia_style* esia_style_stroke(esia_style* style, float width, esia_color c, float align)
{
    if (style)
    {
        style->stroke_width = width;
        style->stroke_color = c;
        style->stroke_align = align;
    }
    return style;
}

ESIA_C_API esia_style* esia_style_shadow(esia_style* style, esia_color c, float blur, esia_vec2 offset, float spread)
{
    if (style)
    {
        style->shadow_color = c;
        style->shadow_blur = blur;
        style->shadow_offset = offset;
        style->shadow_spread = spread;
        style->shadow_inset = ESIA_FALSE;
    }
    return style;
}

ESIA_C_API esia_style* esia_style_inner_shadow(esia_style* style, esia_color c, float blur, esia_vec2 offset, float spread)
{
    if (style)
    {
        esia_style_shadow(style, c, blur, offset, spread);
        style->shadow_inset = ESIA_TRUE;
    }
    return style;
}

ESIA_C_API esia_style* esia_style_glow(esia_style* style, esia_color c, float radius, float intensity)
{
    if (style)
    {
        style->glow_color = c;
        style->glow_radius = radius;
        style->glow_intensity = intensity;
    }
    return style;
}

ESIA_C_API esia_style* esia_style_inner_glow(esia_style* style, float radius, float intensity)
{
    if (style)
    {
        style->inner_glow_radius = radius;
        style->inner_glow_intensity = intensity;
    }
    return style;
}

ESIA_C_API esia_style* esia_style_glass(esia_style* style, const esia_glass* glass)
{
    if (style)
    {
        style->has_glass = ESIA_TRUE;
        if (glass)
            style->glass = *glass;
        else
            esia_glass_init(&style->glass);
    }
    return style;
}

ESIA_C_API esia_style* esia_style_image(esia_style* style, esia_texture_id texture, esia_vec2 uv_min, esia_vec2 uv_max)
{
    if (style)
    {
        style->image = texture;
        style->uv0 = uv_min;
        style->uv1 = uv_max;
        if (!style->has_fill)
            esia_style_fill(style, esia_rgba(1, 1, 1, 1));
    }
    return style;
}

ESIA_C_API esia_style* esia_style_opacity(esia_style* style, float opacity)
{
    if (style)
        style->opacity = opacity;
    return style;
}

// ------------------------------------------------------------------------------------------------------- painter

ESIA_C_API void esia_painter_env_init(esia_painter_env* env)
{
    if (!env)
        return;
    const PainterEnv e;
    *env = {};
    env->size = sizeof(esia_painter_env);
    env->metrics_scale = e.metricsScale;
    env->corner_smoothing = e.cornerSmoothing;
    env->pixel_scale = e.pixelScale;
    env->alpha = e.alpha;
    env->text = nullptr;
    env->flat = e.flat ? ESIA_TRUE : ESIA_FALSE;
    env->flat_surface = esia::c::FromColor(e.flatSurface);
    env->quad_shapes = e.quadShapes ? ESIA_TRUE : ESIA_FALSE;
    env->text_outline_width = e.textOutline.width;
    env->text_outline_color = esia::c::FromColor(e.textOutline.color);
}

ESIA_C_API esia_painter* esia_painter_create(esia_draw_list* list, const esia_painter_env* env)
{
    ESIA_C_GUARD_BEGIN
    auto p = std::make_unique<esia_painter>();
    if (list)
        p->painter.emplace(list->list, ToEnv(env));
    return p.release();
    ESIA_C_GUARD_END(nullptr)
}

ESIA_C_API void esia_painter_reset(esia_painter* painter, esia_draw_list* list, const esia_painter_env* env)
{
    if (!painter)
        return;
    if (painter->queue)
    {
        SetError("esia_painter_reset: a queue's painter draws into the calling thread's batch of it");
        return;
    }
    ESIA_C_GUARD_BEGIN
    painter->painter.reset();
    if (list)
        painter->painter.emplace(list->list, ToEnv(env));
    ESIA_C_GUARD_END_VOID
}

ESIA_C_API void esia_painter_destroy(esia_painter* painter)
{
    if (painter && !painter->queue)   // (a queue's painter is the queue's: nothing to do)
        delete painter;
}

#define ESIA_C_STYLE(var, in)                                                                                                     \
    Style var;                                                                                                                    \
    ToStyle(in, var)

ESIA_C_API void esia_painter_rect(esia_painter* p, esia_rect r, const esia_style* s)
{
    if (Painter* q = P(p))
    {
        ESIA_C_GUARD_BEGIN
        ESIA_C_STYLE(st, s);
        q->Rect(ToRect(r), st);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_fill_round(esia_painter* p, esia_rect r, float radius, esia_color color, float smoothing)
{
    if (Painter* q = P(p))
    {
        ESIA_C_GUARD_BEGIN
        q->FillRound(ToRect(r), radius, ToColor(color), smoothing);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_capsule(esia_painter* p, esia_rect r, const esia_style* s)
{
    if (Painter* q = P(p))
    {
        ESIA_C_GUARD_BEGIN
        ESIA_C_STYLE(st, s);
        q->Capsule(ToRect(r), st);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_circle(esia_painter* p, esia_vec2 center, float radius, const esia_style* s)
{
    if (Painter* q = P(p))
    {
        ESIA_C_GUARD_BEGIN
        ESIA_C_STYLE(st, s);
        q->Circle(ToVec2(center), radius, st);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_arc(esia_painter* p, esia_vec2 center, float radius, float thickness, float start, float sweep,
                                 const esia_style* s)
{
    if (Painter* q = P(p))
    {
        ESIA_C_GUARD_BEGIN
        ESIA_C_STYLE(st, s);
        q->Arc(ToVec2(center), radius, thickness, start, sweep, st);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_ring(esia_painter* p, esia_vec2 center, float radius, float thickness, const esia_style* s)
{
    if (Painter* q = P(p))
    {
        ESIA_C_GUARD_BEGIN
        ESIA_C_STYLE(st, s);
        q->Ring(ToVec2(center), radius, thickness, st);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_line(esia_painter* p, esia_vec2 a, esia_vec2 b, float thickness, const esia_style* s)
{
    if (Painter* q = P(p))
    {
        ESIA_C_GUARD_BEGIN
        ESIA_C_STYLE(st, s);
        q->Line(ToVec2(a), ToVec2(b), thickness, st);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_line_color(esia_painter* p, esia_vec2 a, esia_vec2 b, float thickness, esia_color color)
{
    if (Painter* q = P(p))
    {
        ESIA_C_GUARD_BEGIN
        q->Line(ToVec2(a), ToVec2(b), thickness, ToColor(color));
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_merge(esia_painter* p, esia_rect a, esia_rect b, float radius, float smoothness, const esia_style* s)
{
    if (Painter* q = P(p))
    {
        ESIA_C_GUARD_BEGIN
        ESIA_C_STYLE(st, s);
        q->Merge(ToRect(a), ToRect(b), radius, smoothness, st);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_image(esia_painter* p, esia_texture_id texture, esia_rect r, float radius, esia_color tint, esia_vec2 uv0,
                                   esia_vec2 uv1)
{
    if (Painter* q = P(p))
    {
        ESIA_C_GUARD_BEGIN
        q->Image(texture, ToRect(r), radius, ToColor(tint), ToVec2(uv0), ToVec2(uv1));
        ESIA_C_GUARD_END_VOID
    }
}

static_assert(sizeof(esia_vec2) == sizeof(Vec2) && alignof(esia_vec2) == alignof(Vec2), "esia_vec2 arrays are passed as Vec2 arrays");

ESIA_C_API void esia_painter_polygon(esia_painter* p, const esia_vec2* points, int32_t count, const esia_style* s)
{
    if (Painter* q = P(p); q && points && count > 0)
    {
        ESIA_C_GUARD_BEGIN
        ESIA_C_STYLE(st, s);
        q->Polygon(reinterpret_cast<const Vec2*>(points), count, st);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_parallelogram(esia_painter* p, esia_rect r, float skew_deg, const esia_style* s)
{
    if (Painter* q = P(p))
    {
        ESIA_C_GUARD_BEGIN
        ESIA_C_STYLE(st, s);
        q->Parallelogram(ToRect(r), skew_deg, st);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_regular_polygon(esia_painter* p, esia_vec2 center, float radius, int32_t sides, float rotation_deg,
                                             const esia_style* s)
{
    if (Painter* q = P(p))
    {
        ESIA_C_GUARD_BEGIN
        ESIA_C_STYLE(st, s);
        q->RegularPolygon(ToVec2(center), radius, sides, rotation_deg, st);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_star(esia_painter* p, esia_vec2 center, float outer_radius, float inner_radius, int32_t points,
                                  float rotation_deg, const esia_style* s)
{
    if (Painter* q = P(p))
    {
        ESIA_C_GUARD_BEGIN
        ESIA_C_STYLE(st, s);
        q->Star(ToVec2(center), outer_radius, inner_radius, points, rotation_deg, st);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_fill_rect(esia_painter* p, esia_rect r, esia_color color, float rounding)
{
    if (Painter* q = P(p))
    {
        ESIA_C_GUARD_BEGIN
        q->FillRect(ToRect(r), ToColor(color), rounding);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_hline(esia_painter* p, float x0, float x1, float y, esia_color color, float thickness)
{
    if (Painter* q = P(p))
    {
        ESIA_C_GUARD_BEGIN
        q->HLine(x0, x1, y, ToColor(color), thickness);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_polyline(esia_painter* p, const esia_vec2* points, int32_t count, float thickness, const esia_style* s,
                                      uint32_t flags)
{
    if (Painter* q = P(p); q && points && count > 0)
    {
        ESIA_C_GUARD_BEGIN
        ESIA_C_STYLE(st, s);
        q->Polyline(reinterpret_cast<const Vec2*>(points), count, thickness, st, flags);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_polyline_color(esia_painter* p, const esia_vec2* points, int32_t count, float thickness,
                                            esia_color color, uint32_t flags)
{
    if (Painter* q = P(p); q && points && count > 0)
    {
        ESIA_C_GUARD_BEGIN
        q->Polyline(reinterpret_cast<const Vec2*>(points), count, thickness, ToColor(color), flags);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_polylines(esia_painter* p, const esia_vec2* points, const int32_t* stroke_start, int32_t strokes,
                                       float thickness, const esia_style* s, uint32_t flags)
{
    if (Painter* q = P(p); q && points && stroke_start && strokes > 0)
    {
        ESIA_C_GUARD_BEGIN
        static_assert(sizeof(int) == sizeof(int32_t), "stroke starts are passed as int");
        ESIA_C_STYLE(st, s);
        q->Polylines(reinterpret_cast<const Vec2*>(points), reinterpret_cast<const int*>(stroke_start), strokes, thickness, st, flags);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_area(esia_painter* p, const esia_vec2* points, int32_t count, float baseline, const esia_style* s,
                                  uint32_t flags)
{
    if (Painter* q = P(p); q && points && count > 0)
    {
        ESIA_C_GUARD_BEGIN
        ESIA_C_STYLE(st, s);
        q->Area(reinterpret_cast<const Vec2*>(points), count, baseline, st, flags);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_sector(esia_painter* p, esia_vec2 center, float inner_radius, float outer_radius, float start,
                                    float sweep, esia_color color, float inset)
{
    if (Painter* q = P(p))
    {
        ESIA_C_GUARD_BEGIN
        q->Sector(ToVec2(center), inner_radius, outer_radius, start, sweep, ToColor(color), inset);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_sector_styled(esia_painter* p, esia_vec2 center, float inner_radius, float outer_radius, float start,
                                           float sweep, const esia_style* s, float inset)
{
    if (Painter* q = P(p))
    {
        ESIA_C_GUARD_BEGIN
        ESIA_C_STYLE(st, s);
        q->Sector(ToVec2(center), inner_radius, outer_radius, start, sweep, st, inset);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_text(esia_painter* p, esia_vec2 pos, esia_font font, esia_color color, const char* str, int32_t len,
                                  float wrap_width, uint32_t flags, esia_vec2* out_size)
{
    Out(out_size, Vec2(0, 0));
    if (Painter* q = P(p); q && str)
    {
        ESIA_C_GUARD_BEGIN
        Out(out_size, q->Text(ToVec2(pos), ToFont(font), ToColor(color), View(str, len), wrap_width, flags));
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_text_styled(esia_painter* p, esia_vec2 pos, esia_font font, const esia_style* s, const char* str,
                                         int32_t len, float wrap_width, uint32_t flags, esia_vec2* out_size)
{
    Out(out_size, Vec2(0, 0));
    if (Painter* q = P(p); q && str)
    {
        ESIA_C_GUARD_BEGIN
        ESIA_C_STYLE(st, s);
        Out(out_size, q->Text(ToVec2(pos), ToFont(font), st, View(str, len), wrap_width, flags));
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_text_box(esia_painter* p, esia_rect r, esia_vec2 align, esia_font font, esia_color color, const char* str,
                                      int32_t len, uint32_t flags, esia_vec2* out_size)
{
    Out(out_size, Vec2(0, 0));
    if (Painter* q = P(p); q && str)
    {
        ESIA_C_GUARD_BEGIN
        Out(out_size, q->TextBox(ToRect(r), ToVec2(align), ToFont(font), ToColor(color), View(str, len), flags));
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_text_box_styled(esia_painter* p, esia_rect r, esia_vec2 align, esia_font font, const esia_style* s,
                                             const char* str, int32_t len, uint32_t flags, esia_vec2* out_size)
{
    Out(out_size, Vec2(0, 0));
    if (Painter* q = P(p); q && str)
    {
        ESIA_C_GUARD_BEGIN
        ESIA_C_STYLE(st, s);
        Out(out_size, q->TextBox(ToRect(r), ToVec2(align), ToFont(font), st, View(str, len), flags));
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API esia_vec2 esia_painter_measure_text(esia_painter* p, esia_font font, const char* str, int32_t len, float wrap_width)
{
    if (Painter* q = P(p); q && str)
    {
        ESIA_C_GUARD_BEGIN
        return esia::c::FromVec2(q->MeasureText(ToFont(font), View(str, len), wrap_width));
        ESIA_C_GUARD_END(esia_vec2{})
    }
    return {0, 0};
}

ESIA_C_API void esia_painter_icon(esia_painter* p, esia_vec2 center, esia_font font, uint32_t codepoint, esia_color color)
{
    if (Painter* q = P(p))
    {
        ESIA_C_GUARD_BEGIN
        q->Icon(ToVec2(center), ToFont(font), (char32_t)codepoint, ToColor(color));
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_set_text_outline(esia_painter* p, float width, esia_color color)
{
    if (Painter* q = P(p))
        q->SetTextOutline(text::TextOutline{width, ToColor(color)});
}

ESIA_C_API float esia_painter_snap_to_pixel(const esia_painter* p, float v)
{
    const Painter* q = P(p);
    return q ? q->SnapToPixel(v) : v;
}

ESIA_C_API void esia_painter_push_mask(esia_painter* p, esia_rect r, float radius)
{
    if (Painter* q = P(p))
        q->PushMask(ToRect(r), radius);
}

ESIA_C_API void esia_painter_pop_mask(esia_painter* p)
{
    if (Painter* q = P(p))
        q->PopMask();
}

ESIA_C_API void esia_painter_push_clip(esia_painter* p, esia_rect r, esia_bool intersect)
{
    if (Painter* q = P(p))
    {
        ESIA_C_GUARD_BEGIN
        q->PushClip(ToRect(r), intersect != 0);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_pop_clip(esia_painter* p)
{
    if (Painter* q = P(p))
    {
        ESIA_C_GUARD_BEGIN
        q->PopClip();
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_push_scale(esia_painter* p, esia_vec2 origin, float scale)
{
    if (Painter* q = P(p))
        q->PushScale(ToVec2(origin), scale);
}

ESIA_C_API void esia_painter_pop_scale(esia_painter* p)
{
    if (Painter* q = P(p))
    {
        ESIA_C_GUARD_BEGIN
        q->PopScale();
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API esia_vec2 esia_painter_scaled(const esia_painter* p, esia_vec2 point)
{
    const Painter* q = P(p);
    return q ? esia::c::FromVec2(q->Scaled(ToVec2(point))) : point;
}

ESIA_C_API float esia_painter_scale_factor(const esia_painter* p)
{
    const Painter* q = P(p);
    return q ? q->ScaleFactor() : 1.0f;
}

ESIA_C_API void esia_painter_set_alpha(esia_painter* p, float alpha)
{
    if (Painter* q = P(p))
        q->SetAlpha(alpha);
}

ESIA_C_API float esia_painter_alpha(const esia_painter* p)
{
    const Painter* q = P(p);
    return q ? q->Alpha() : 1.0f;
}

ESIA_C_API void esia_painter_begin_glow_layer(esia_painter* p, esia_color tint, float radius, float intensity, float content_opacity)
{
    if (Painter* q = P(p))
    {
        ESIA_C_GUARD_BEGIN
        q->BeginGlowLayer(ToColor(tint), radius, intensity, content_opacity);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_end_glow_layer(esia_painter* p)
{
    if (Painter* q = P(p))
    {
        ESIA_C_GUARD_BEGIN
        q->EndGlowLayer();
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_begin_blur_layer(esia_painter* p, float radius, float opacity)
{
    if (Painter* q = P(p))
    {
        ESIA_C_GUARD_BEGIN
        q->BeginBlurLayer(radius, opacity);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_end_blur_layer(esia_painter* p)
{
    if (Painter* q = P(p))
    {
        ESIA_C_GUARD_BEGIN
        q->EndBlurLayer();
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_begin_edge_fade(esia_painter* p, esia_rect region, float top, float bottom)
{
    if (Painter* q = P(p))
    {
        ESIA_C_GUARD_BEGIN
        q->BeginEdgeFade(ToRect(region), top, bottom);
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_end_edge_fade(esia_painter* p)
{
    if (Painter* q = P(p))
    {
        ESIA_C_GUARD_BEGIN
        q->EndEdgeFade();
        ESIA_C_GUARD_END_VOID
    }
}

ESIA_C_API void esia_painter_light_streak(esia_painter* p, esia_rect r, float intensity, float thickness, float speed, float smile,
                                          float open, float time)
{
    if (Painter* q = P(p))
    {
        ESIA_C_GUARD_BEGIN
        q->LightStreak(ToRect(r), intensity, thickness, speed, smile, open, time);
        ESIA_C_GUARD_END_VOID
    }
}

// ----------------------------------------------------------------------------------------------------------- SVG

ESIA_C_API esia_svg* esia_svg_parse(const char* str, int32_t len)
{
    if (!str)
    {
        SetError("esia_svg_parse: no text");
        return nullptr;
    }
    ESIA_C_GUARD_BEGIN
    std::string error;
    svg::Document doc = svg::Document::Parse(View(str, len), &error);
    if (doc.Empty())
    {
        SetError("esia_svg_parse: " + (error.empty() ? std::string("not SVG") : error));
        return nullptr;
    }
    auto* s = new esia_svg();
    s->document = std::move(doc);
    return s;
    ESIA_C_GUARD_END(nullptr)
}

ESIA_C_API esia_svg* esia_svg_load(const char* path)
{
    if (!path)
    {
        SetError("esia_svg_load: no path");
        return nullptr;
    }
    ESIA_C_GUARD_BEGIN
    std::string error;
    svg::Document doc = svg::Document::Load(path, &error);
    if (doc.Empty())
    {
        SetError(std::string("esia_svg_load: ") + path + ": " + (error.empty() ? std::string("not SVG") : error));
        return nullptr;
    }
    auto* s = new esia_svg();
    s->document = std::move(doc);
    return s;
    ESIA_C_GUARD_END(nullptr)
}

ESIA_C_API void esia_svg_destroy(esia_svg* svg) { delete svg; }

ESIA_C_API esia_vec2 esia_svg_size(const esia_svg* svg) { return svg ? esia::c::FromVec2(svg->document.Size()) : esia_vec2{0, 0}; }

ESIA_C_API esia_bool esia_svg_monochrome(const esia_svg* svg) { return svg && svg->document.Monochrome() ? ESIA_TRUE : ESIA_FALSE; }

ESIA_C_API esia_svg_atlas* esia_svg_atlas_create(esia_textures* textures, int32_t page_size, int32_t max_pages)
{
    if (!textures)
    {
        SetError("esia_svg_atlas_create: no texture registry");
        return nullptr;
    }
    ESIA_C_GUARD_BEGIN
    return new esia_svg_atlas(textures->registry, page_size > 0 ? page_size : 1024, max_pages > 0 ? max_pages : 4);
    ESIA_C_GUARD_END(nullptr)
}

ESIA_C_API void esia_svg_atlas_destroy(esia_svg_atlas* atlas) { delete atlas; }

ESIA_C_API void esia_svg_atlas_begin_frame(esia_svg_atlas* atlas)
{
    if (!atlas)
        return;
    ESIA_C_GUARD_BEGIN
    atlas->atlas.BeginFrame();
    ESIA_C_GUARD_END_VOID
}

ESIA_C_API void esia_painter_svg(esia_painter* p, esia_svg_atlas* atlas, const esia_svg* svg, esia_rect r, esia_color color,
                                 esia_bool mask)
{
    if (Painter* q = P(p); q && atlas && svg)
    {
        ESIA_C_GUARD_BEGIN
        svg::Draw(*q, atlas->atlas, svg->document, ToRect(r), ToColor(color), mask != 0);
        ESIA_C_GUARD_END_VOID
    }
}

// ------------------------------------------------------------------------------------------------------ renderer

ESIA_C_API void esia_frame_init(esia_frame* frame, esia_draw_list* const* lists, int32_t list_count, float width, float height)
{
    if (!frame)
        return;
    *frame = {};
    frame->lists = lists;
    frame->list_count = list_count;
    frame->display_size = {width, height};
    frame->framebuffer_scale = {1, 1};
}

ESIA_C_API void esia_render_params_init(esia_render_params* params)
{
    if (!params)
        return;
    const render::RenderParams r;
    *params = {};
    params->size = sizeof(esia_render_params);
    params->text_gamma = r.text.gamma;
    params->text_grayscale_contrast = r.text.grayscaleContrast;
    params->text_cleartype_contrast = r.text.clearTypeContrast;
    params->text_cleartype_level = r.text.clearTypeLevel;
    params->subpixel_text = r.subpixelText ? ESIA_TRUE : ESIA_FALSE;
    params->max_backdrop_captures = r.maxBackdropCaptures;
    params->target_static = r.targetStatic ? ESIA_TRUE : ESIA_FALSE;
    params->backdrop_reuse_frames = r.backdropReuseFrames;
    params->light_enabled = r.light.enabled ? ESIA_TRUE : ESIA_FALSE;
    params->light_position = esia::c::FromVec2(r.light.position);
    params->light_height = r.light.height;
    params->hdr_encoding = (int32_t)r.hdr.encoding;
    params->hdr_paper_white_nits = r.hdr.paperWhiteNits;
    params->profile = r.profile ? ESIA_TRUE : ESIA_FALSE;
}

ESIA_C_API esia_renderer* esia_renderer_create(esia_device* device)
{
    if (!device || !device->device)
    {
        SetError("esia_renderer_create: no device");
        return nullptr;
    }
    ESIA_C_GUARD_BEGIN
    return new esia_renderer(*device->device);
    ESIA_C_GUARD_END(nullptr)
}

ESIA_C_API void esia_renderer_destroy(esia_renderer* renderer) { delete renderer; }

} // extern "C"

namespace
{
    esia_bool RenderFrame(esia_renderer* renderer, const esia_frame* frame, esia_draw_queue* queue, esia_textures* textures, esia_target target,
                          const esia_render_params* params);
}

extern "C" {

ESIA_C_API esia_bool esia_renderer_render(esia_renderer* renderer, const esia_frame* frame, esia_textures* textures, esia_target target,
                                          const esia_render_params* params)
{
    return RenderFrame(renderer, frame, nullptr, textures, target, params);
}

ESIA_C_API esia_bool esia_renderer_render_queue(esia_renderer* renderer, const esia_frame* frame, esia_draw_queue* queue, esia_textures* textures,
                                               esia_target target, const esia_render_params* params)
{
    return RenderFrame(renderer, frame, queue, textures, target, params);
}

} // extern "C"

namespace
{
esia_bool RenderFrame(esia_renderer* renderer, const esia_frame* frame, esia_draw_queue* queue, esia_textures* textures, esia_target target,
                      const esia_render_params* params)
{
    if (!renderer || !frame || frame->list_count < 0 || (frame->list_count > 0 && !frame->lists))
    {
        SetError("esia_renderer_render: no renderer or no frame");
        return ESIA_FALSE;
    }
    ESIA_C_GUARD_BEGIN
    DrawData& dd = renderer->data;
    dd.lists.clear();
    for (int32_t i = 0; i < frame->list_count; ++i)
        if (frame->lists[i])
            dd.lists.push_back(&frame->lists[i]->list);
    dd.displayPos = ToVec2(frame->display_pos);
    dd.displaySize = ToVec2(frame->display_size);
    dd.framebufferScale = (frame->framebuffer_scale.x > 0.0f && frame->framebuffer_scale.y > 0.0f) ? ToVec2(frame->framebuffer_scale)
                                                                                                     : Vec2(1, 1);
    dd.time = frame->time;
    dd.deltaTime = frame->delta_time;
    if (queue)
        queue->queue.Compose(dd);   // every thread's latest drawing, above the frame's lists

    esia_render_params scratch;
    const esia_render_params& c = Versioned(params, scratch, &esia_render_params_init);
    render::RenderParams rp;
    rp.frame.nativeContext = c.native_context;
    rp.frame.hostFrame = c.host_frame;
    rp.frame.nativeFence = c.native_fence;
    rp.frame.nativeFenceValue = c.native_fence_value;
    rp.text.gamma = c.text_gamma;
    rp.text.grayscaleContrast = c.text_grayscale_contrast;
    rp.text.clearTypeContrast = c.text_cleartype_contrast;
    rp.text.clearTypeLevel = c.text_cleartype_level;
    rp.subpixelText = c.subpixel_text != 0;
    rp.maxBackdropCaptures = c.max_backdrop_captures;
    rp.targetStatic = c.target_static != 0;
    rp.backdropReuseFrames = c.backdrop_reuse_frames;
    rp.light.enabled = c.light_enabled != 0;
    rp.light.position = ToVec2(c.light_position);
    rp.light.height = c.light_height;
    rp.hdr.encoding = (c.hdr_encoding == ESIA_HDR_SCRGB)    ? render::HdrEncoding::ScRgb
                      : (c.hdr_encoding == ESIA_HDR_PQ2020) ? render::HdrEncoding::Pq2020
                                                            : render::HdrEncoding::None;
    rp.hdr.paperWhiteNits = c.hdr_paper_white_nits;
    rp.profile = c.profile != 0;

    rhi::Texture t;
    t.id = target;
    if (!renderer->renderer.Render(dd, textures ? &textures->registry : nullptr, t, rp))
    {
        SetError("esia_renderer_render: the device refused the frame");
        return ESIA_FALSE;
    }
    return ESIA_TRUE;
    ESIA_C_GUARD_END(ESIA_FALSE)
}
}

extern "C" {

ESIA_C_API void esia_renderer_stats(const esia_renderer* renderer, esia_render_stats* out)
{
    if (!out)
        return;
    *out = {};
    if (!renderer)
        return;
    const render::RenderStats& s = renderer->renderer.Stats();
    out->draw_calls = s.drawCalls;
    out->passes = s.passes;
    out->fx_instances = s.fxInstances;
    out->fx_batches = s.fxBatches;
    out->backdrop_captures = s.backdropCaptures;
    out->direct_captures = s.directCaptures;
    out->reused_captures = s.reusedCaptures;
    out->restored_captures = s.restoredCaptures;
    out->glow_layers = s.glowLayers;
    out->blur_layers = s.blurLayers;
    out->direct_blur_layers = s.directBlurLayers;
    out->vertices = s.vertices;
    out->indices = s.indices;
    out->quads = s.quads;
    out->over_budget = s.overBudget ? ESIA_TRUE : ESIA_FALSE;
    out->gpu_valid = s.gpu.valid ? ESIA_TRUE : ESIA_FALSE;
    out->gpu_frame = s.gpu.frame;
    out->gpu_total_ms = s.gpu.totalMs;
    static_assert((int)rhi::ProfileCategory::Count == 5, "esia_render_stats::gpu_category_ms has five categories");
    for (int i = 0; i < 5; ++i)
        out->gpu_category_ms[i] = s.gpu.categoryMs[i];
}

ESIA_C_API void esia_renderer_release_surfaces(esia_renderer* renderer)
{
    if (!renderer)
        return;
    ESIA_C_GUARD_BEGIN
    renderer->renderer.ReleaseSurfaces();
    ESIA_C_GUARD_END_VOID
}

ESIA_C_API void esia_renderer_set_effect_source(esia_renderer* renderer, esia_effect_id id, const char* name, const char* hlsl)
{
    if (!renderer || !hlsl)
        return;
    ESIA_C_GUARD_BEGIN
    renderer->renderer.SetEffectSource(id, name ? name : "", hlsl);
    ESIA_C_GUARD_END_VOID
}

} // extern "C"
