// Esia - P/Invoke declarations of the C API (include/esia/c/esia.h), one for one. The library is "esia": esia.dll,
// libesia.so, libesia.dylib - next to the application or on the library search path. Everything is blittable: no
// marshaling work, strings go as UTF-8 pointers and lengths.
using System;
using System.Runtime.InteropServices;

namespace Esia
{
    internal static unsafe class Native
    {
        internal const string Lib = "esia";
        private const CallingConvention Cc = CallingConvention.Cdecl;

        // library
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern uint esia_api_version();
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern IntPtr esia_version_string();
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern IntPtr esia_last_error();
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_clear_error();
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern Color esia_hex(uint rgb, float alpha);

        // textures
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern IntPtr esia_textures_create();
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_textures_destroy(IntPtr textures);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern ulong esia_texture_create(IntPtr textures, int format, int width, int height, void* pixels, int rowPitch);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern int esia_texture_update(IntPtr textures, ulong texture, int x, int y, int width, int height, void* pixels, int rowPitch);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_texture_destroy(IntPtr textures, ulong texture);

        // text
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_text_desc_init(out NativeTextDesc desc);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern IntPtr esia_text_create(IntPtr textures, NativeTextDesc* desc);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_text_destroy(IntPtr text);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern uint esia_text_add_font_file(IntPtr text, byte* path, int faceIndex);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern uint esia_text_add_font_memory(IntPtr text, void* data, UIntPtr size, int faceIndex);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern uint esia_text_add_system_font(IntPtr text, byte* family, int weight, int italic);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_text_add_fallback(IntPtr text, uint font);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern int esia_text_add_default_fallbacks(IntPtr text, uint* first);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern int esia_text_set_rendering(IntPtr text, byte* spec);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_text_new_frame(IntPtr text, float pixelsPerUnit, double time);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_text_measure(IntPtr text, Font font, byte* str, int len, float wrapWidth, uint flags, TextMetrics* outMetrics);

        // draw lists
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern IntPtr esia_draw_list_create();
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_draw_list_destroy(IntPtr list);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_draw_list_reset(IntPtr list, Rect clip);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_draw_list_counts_get(IntPtr list, DrawListCounts* outCounts);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern ulong esia_draw_list_hash(IntPtr list);

        // paints, glass, styles
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern Paint esia_paint_solid(Color c);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern Paint esia_paint_linear(Color from, Color to, float angleDeg);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern Paint esia_paint_radial(Color inner, Color outer, Vec2 center, float radius);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern Paint esia_paint_conic(Color from, Color to, float startDeg, Vec2 center);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern Paint esia_paint_conic_loop(Color a, Color b, float startDeg, Vec2 center);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern Paint esia_paint_spectrum(float alpha, float from, float to, float angleDeg);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_glass_init(out GlassMaterial glass);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_style_init(out Style style);

        // painter
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_painter_env_init(out PainterEnv env);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern IntPtr esia_painter_create(IntPtr list, PainterEnv* env);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_painter_reset(IntPtr painter, IntPtr list, PainterEnv* env);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_painter_destroy(IntPtr painter);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_painter_rect(IntPtr p, Rect r, Style* s);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_painter_fill_round(IntPtr p, Rect r, float radius, Color color, float smoothing);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_painter_capsule(IntPtr p, Rect r, Style* s);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_painter_circle(IntPtr p, Vec2 center, float radius, Style* s);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_painter_arc(IntPtr p, Vec2 center, float radius, float thickness, float start, float sweep, Style* s);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_painter_ring(IntPtr p, Vec2 center, float radius, float thickness, Style* s);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_painter_line(IntPtr p, Vec2 a, Vec2 b, float thickness, Style* s);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_painter_line_color(IntPtr p, Vec2 a, Vec2 b, float thickness, Color color);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_painter_merge(IntPtr p, Rect a, Rect b, float radius, float smoothness, Style* s);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_painter_image(IntPtr p, ulong texture, Rect r, float radius, Color tint, Vec2 uv0, Vec2 uv1);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_painter_polygon(IntPtr p, Vec2* points, int count, Style* s);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_painter_parallelogram(IntPtr p, Rect r, float skewDeg, Style* s);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_painter_regular_polygon(IntPtr p, Vec2 center, float radius, int sides, float rotationDeg, Style* s);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_painter_star(IntPtr p, Vec2 center, float outerRadius, float innerRadius, int points, float rotationDeg, Style* s);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_painter_fill_rect(IntPtr p, Rect r, Color color, float rounding);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_painter_hline(IntPtr p, float x0, float x1, float y, Color color, float thickness);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_painter_polyline(IntPtr p, Vec2* points, int count, float thickness, Style* s, uint flags);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_painter_polyline_color(IntPtr p, Vec2* points, int count, float thickness, Color color, uint flags);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_painter_polylines(IntPtr p, Vec2* points, int* strokeStart, int strokes, float thickness, Style* s, uint flags);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_painter_area(IntPtr p, Vec2* points, int count, float baseline, Style* s, uint flags);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_painter_sector(IntPtr p, Vec2 center, float innerRadius, float outerRadius, float start, float sweep, Color color, float inset);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_painter_sector_styled(IntPtr p, Vec2 center, float innerRadius, float outerRadius, float start, float sweep, Style* s, float inset);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_painter_text(IntPtr p, Vec2 pos, Font font, Color color, byte* str, int len, float wrapWidth, uint flags, Vec2* outSize);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_painter_text_styled(IntPtr p, Vec2 pos, Font font, Style* s, byte* str, int len, float wrapWidth, uint flags, Vec2* outSize);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_painter_text_box(IntPtr p, Rect r, Vec2 align, Font font, Color color, byte* str, int len, uint flags, Vec2* outSize);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_painter_text_box_styled(IntPtr p, Rect r, Vec2 align, Font font, Style* s, byte* str, int len, uint flags, Vec2* outSize);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern Vec2 esia_painter_measure_text(IntPtr p, Font font, byte* str, int len, float wrapWidth);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_painter_icon(IntPtr p, Vec2 center, Font font, uint codepoint, Color color);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_painter_set_text_outline(IntPtr p, float width, Color color);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern float esia_painter_snap_to_pixel(IntPtr p, float v);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_painter_push_mask(IntPtr p, Rect r, float radius);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_painter_pop_mask(IntPtr p);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_painter_push_clip(IntPtr p, Rect r, int intersect);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_painter_pop_clip(IntPtr p);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_painter_push_scale(IntPtr p, Vec2 origin, float scale);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_painter_pop_scale(IntPtr p);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern Vec2 esia_painter_scaled(IntPtr p, Vec2 point);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern float esia_painter_scale_factor(IntPtr p);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_painter_set_alpha(IntPtr p, float alpha);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern float esia_painter_alpha(IntPtr p);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_painter_begin_glow_layer(IntPtr p, Color tint, float radius, float intensity, float contentOpacity);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_painter_end_glow_layer(IntPtr p);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_painter_begin_blur_layer(IntPtr p, float radius, float opacity);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_painter_end_blur_layer(IntPtr p);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_painter_begin_edge_fade(IntPtr p, Rect region, float top, float bottom);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_painter_end_edge_fade(IntPtr p);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_painter_light_streak(IntPtr p, Rect r, float intensity, float thickness, float speed, float smile, float open, float time);

        // SVG
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern IntPtr esia_svg_parse(byte* str, int len);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern IntPtr esia_svg_load(byte* path);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_svg_destroy(IntPtr svg);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern Vec2 esia_svg_size(IntPtr svg);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern int esia_svg_monochrome(IntPtr svg);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern IntPtr esia_svg_atlas_create(IntPtr textures, int pageSize, int maxPages);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_svg_atlas_destroy(IntPtr atlas);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_svg_atlas_begin_frame(IntPtr atlas);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_painter_svg(IntPtr p, IntPtr atlas, IntPtr svg, Rect r, Color color, int mask);

        // devices
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern IntPtr esia_backend_name(int index);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_headless_desc_init(out HeadlessDesc desc);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern IntPtr esia_device_create_headless(byte* backend, HeadlessDesc* desc, uint* target);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern IntPtr esia_device_create_d3d11(IntPtr device, IntPtr immediateContext, uint flags);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern IntPtr esia_device_create_d3d12(IntPtr device, IntPtr queue, int framesInFlight, uint flags);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern IntPtr esia_device_create_opengl(IntPtr getProcAddress, uint flags);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_vulkan_desc_init(out VulkanDesc desc);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern IntPtr esia_device_create_vulkan(VulkanDesc* desc);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern IntPtr esia_device_create_metal(IntPtr device, IntPtr commandQueue);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_device_destroy(IntPtr device);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern IntPtr esia_device_backend(IntPtr device);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern IntPtr esia_device_adapter(IntPtr device);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern uint esia_d3d11_wrap_render_target(IntPtr device, IntPtr rtv);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern uint esia_d3d12_wrap_render_target(IntPtr device, IntPtr resource, ulong rtvDescriptor, uint dxgiFormat, uint state);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern uint esia_opengl_wrap_framebuffer(IntPtr device, uint fbo, int width, int height, int format, uint colorTexture, int samples);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern uint esia_vulkan_wrap_image(IntPtr device, ulong image, ulong view, uint vkFormat, int width, int height, int samples,
                                                           uint layoutOnEntry, uint layoutOnExit, uint usage);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern uint esia_metal_wrap_texture(IntPtr device, IntPtr texture);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern uint esia_device_create_target(IntPtr device, int width, int height, int format, int sampleable);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_device_destroy_target(IntPtr device, uint target);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern int esia_device_read_pixels(IntPtr device, uint target, int x, int y, int width, int height, void* rgba, UIntPtr capacity);

        // renderer
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_render_params_init(out RenderParams p);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern IntPtr esia_renderer_create(IntPtr device);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_renderer_destroy(IntPtr renderer);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern int esia_renderer_render(IntPtr renderer, NativeFrame* frame, IntPtr textures, uint target, RenderParams* p);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_renderer_stats(IntPtr renderer, RenderStats* outStats);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_renderer_release_surfaces(IntPtr renderer);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_renderer_set_effect_source(IntPtr renderer, uint id, byte* name, byte* hlsl);

        // drawing from any thread
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_draw_queue_desc_init(out NativeDrawQueueDesc desc);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern IntPtr esia_draw_queue_create(NativeDrawQueueDesc* desc);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_draw_queue_destroy(IntPtr queue);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern IntPtr esia_draw_queue_painter(IntPtr queue);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_draw_queue_commit(IntPtr queue);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_draw_queue_discard(IntPtr queue);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_draw_queue_clear(IntPtr queue);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_draw_queue_set_order(IntPtr queue, int order);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_draw_queue_release_thread(IntPtr queue);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_draw_queue_set_frame(IntPtr queue, Rect clip, float pixelsPerUnit, double time);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_draw_queue_add_line(IntPtr q, Vec2 a, Vec2 b, uint col, float thickness);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_draw_queue_add_rect(IntPtr q, Vec2 min, Vec2 max, uint col, float rounding, int flags, float thickness);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_draw_queue_add_rect_filled(IntPtr q, Vec2 min, Vec2 max, uint col, float rounding, int flags);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_draw_queue_add_circle(IntPtr q, Vec2 center, float radius, uint col, int segments, float thickness);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_draw_queue_add_circle_filled(IntPtr q, Vec2 center, float radius, uint col, int segments);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_draw_queue_add_triangle(IntPtr q, Vec2 a, Vec2 b, Vec2 c, uint col, float thickness);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_draw_queue_add_triangle_filled(IntPtr q, Vec2 a, Vec2 b, Vec2 c, uint col);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_draw_queue_add_polyline(IntPtr q, Vec2* points, int count, uint col, int flags, float thickness);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_draw_queue_add_text(IntPtr q, Vec2 pos, uint col, byte* str, int len);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern void esia_draw_queue_add_text_font(IntPtr q, Font font, Vec2 pos, uint col, byte* str, int len);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern int esia_renderer_render_queue(IntPtr renderer, NativeFrame* frame, IntPtr queue, IntPtr textures, uint target, RenderParams* p);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern int esia_draw_queue_threads(IntPtr queue);

        // Win32 window surface
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern IntPtr esia_win32_surface_create(IntPtr hwnd, NativeSurfaceDesc* desc);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern void esia_win32_surface_destroy(IntPtr surface);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern IntPtr esia_win32_surface_device(IntPtr surface);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)]
        internal static extern uint esia_win32_surface_begin(IntPtr surface, Color* clear, int* width, int* height);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern int esia_win32_surface_present(IntPtr surface, int vsync);
        [DllImport(Lib, CallingConvention = Cc, ExactSpelling = true)] internal static extern float esia_win32_dpi_scale(IntPtr hwnd);

        internal static string? Utf8(IntPtr s) => s == IntPtr.Zero ? null : Marshal.PtrToStringUTF8(s);
        internal static string LastError() => Utf8(esia_last_error()) ?? "";
    }
}
