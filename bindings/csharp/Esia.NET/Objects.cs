// Esia - the C API's objects in C#: thin IDisposable wrappers over the native handles.
//
// No finalizers: a device, a renderer and a window surface must be released on the thread that owns the device, and a
// text system on the thread that draws text - never on the finalizer's thread. Dispose them (in reverse order of
// creation: a renderer before its device, a text system before its texture registry), or `using` them.
//
// Threads (as the C API's): TextureRegistry and SvgDocument on any thread; TextSystem and SvgAtlas on the thread that
// draws text / SVG with them; a DrawList and a Painter on one thread at a time; Device, Renderer and Win32Surface on the
// device's thread.
using System;
using System.Buffers;
using System.Collections.Generic;
using System.Text;

namespace Esia
{
    public sealed class EsiaException : Exception
    {
        public EsiaException(string message) : base(message) { }
    }

    /// <summary>The native library: its version, its backends and its last error on this thread.</summary>
    public static class Library
    {
        /// <summary>The C API version of the loaded library: (major &lt;&lt; 16) | minor.</summary>
        public static uint ApiVersion => Native.esia_api_version();
        /// <summary>The C API version these bindings were written for.</summary>
        public const uint BindingsApiVersion = (1u << 16) | 1u;
        public static string Version => Native.Utf8(Native.esia_version_string()) ?? "";
        public static string LastError => Native.LastError();

        /// <summary>The backends in the library: "null", "d3d11", "d3d12", "opengl", "vulkan", "metal" ...</summary>
        public static IReadOnlyList<string> Backends
        {
            get
            {
                var all = new List<string>();
                for (int i = 0; ; ++i)
                {
                    string? name = Native.Utf8(Native.esia_backend_name(i));
                    if (name == null)
                        return all;
                    all.Add(name);
                }
            }
        }

        internal static EsiaException Fail(string what) => new EsiaException($"{what}: {Native.LastError()}");
    }

    /// <summary>A string as UTF-8 for one native call: on the stack when it is short, else in a pooled array.</summary>
    internal ref struct Utf8
    {
        private byte[]? _rented;
        public Span<byte> Bytes;   // the text and a terminating NUL
        public int Length;         // without the NUL

        public Utf8(string? s, Span<byte> stack)
        {
            s ??= "";
            int max = Encoding.UTF8.GetMaxByteCount(s.Length) + 1;
            _rented = null;
            Span<byte> buf = max <= stack.Length ? stack : (_rented = ArrayPool<byte>.Shared.Rent(max));
            Length = Encoding.UTF8.GetBytes(s.AsSpan(), buf);
            buf[Length] = 0;
            Bytes = buf;
        }

        public void Dispose()
        {
            if (_rented != null)
                ArrayPool<byte>.Shared.Return(_rented);
            _rented = null;
        }
    }

    // ------------------------------------------------------------------------------------------------------- textures

    /// <summary>Where textures are created and updated (images, glyph pages): any thread, shown from the next frame.</summary>
    public sealed unsafe class TextureRegistry : IDisposable
    {
        public IntPtr Handle { get; private set; }

        public TextureRegistry()
        {
            Handle = Native.esia_textures_create();
            if (Handle == IntPtr.Zero)
                throw Library.Fail("esia_textures_create");
        }

        private static int Needed(TextureFormat format, int width, int height, int rowPitch)
        {
            int bpp = format == TextureFormat.Alpha8 ? 1 : 4;
            return rowPitch > 0 ? rowPitch * (height - 1) + width * bpp : width * height * bpp;
        }

        /// <summary>A texture with these pixels (straight-alpha sRGB RGBA8 rows, or Alpha8 coverage); empty: zeroed.</summary>
        public ulong Create(TextureFormat format, int width, int height, ReadOnlySpan<byte> pixels, int rowPitch = 0)
        {
            if (!pixels.IsEmpty && pixels.Length < Needed(format, width, height, rowPitch))
                throw new ArgumentException("fewer pixels than the texture's size", nameof(pixels));
            fixed (byte* p = pixels)
            {
                ulong id = Native.esia_texture_create(Handle, (int)format, width, height, pixels.IsEmpty ? null : p, rowPitch);
                if (id == 0)
                    throw Library.Fail("esia_texture_create");
                return id;
            }
        }

        public ulong CreateRgba8(int width, int height, ReadOnlySpan<byte> pixels, int rowPitch = 0) =>
            Create(TextureFormat.Rgba8, width, height, pixels, rowPitch);

        public void Update(ulong texture, int x, int y, int width, int height, ReadOnlySpan<byte> pixels, int rowPitch = 0)
        {
            fixed (byte* p = pixels)
                if (Native.esia_texture_update(Handle, texture, x, y, width, height, p, rowPitch) == 0)
                    throw Library.Fail("esia_texture_update");
        }

        public void Destroy(ulong texture) => Native.esia_texture_destroy(Handle, texture);

        public void Dispose()
        {
            if (Handle != IntPtr.Zero)
                Native.esia_textures_destroy(Handle);
            Handle = IntPtr.Zero;
        }
    }

    // ----------------------------------------------------------------------------------------------------------- text

    /// <summary>The FreeType + HarfBuzz text system: fonts, shaping, glyph pages in a <see cref="TextureRegistry"/>.</summary>
    public sealed unsafe class TextSystem : IDisposable
    {
        public IntPtr Handle { get; private set; }

        /// <summary>
        /// A text system keeping its glyph pages in `textures`. `rendering`: how glyphs become pixels (see
        /// <see cref="SetRendering"/>; null: the design's outlines); `fieldThreads`: workers making distance fields (-1: one
        /// per processor but one).
        /// </summary>
        public TextSystem(TextureRegistry textures, string? rendering = null, int atlasPageSize = 2048, int atlasMaxPages = 4,
                          int fieldThreads = -1, string? fieldCacheDirectory = null)
        {
            Native.esia_text_desc_init(out NativeTextDesc d);
            d.AtlasPageSize = atlasPageSize;
            d.AtlasMaxPages = atlasMaxPages;
            d.FieldThreads = fieldThreads;
            IntPtr r = rendering != null ? System.Runtime.InteropServices.Marshal.StringToCoTaskMemUTF8(rendering) : IntPtr.Zero;
            IntPtr c = fieldCacheDirectory != null ? System.Runtime.InteropServices.Marshal.StringToCoTaskMemUTF8(fieldCacheDirectory) : IntPtr.Zero;
            try
            {
                d.Rendering = r;
                d.FieldCacheDirectory = c;
                Handle = Native.esia_text_create(textures.Handle, &d);
            }
            finally
            {
                System.Runtime.InteropServices.Marshal.FreeCoTaskMem(r);
                System.Runtime.InteropServices.Marshal.FreeCoTaskMem(c);
            }
            if (Handle == IntPtr.Zero)
                throw Library.Fail("esia_text_create");
        }

        public uint AddFontFile(string path, int faceIndex = 0)
        {
            Span<byte> stack = stackalloc byte[512];
            using var u = new Utf8(path, stack);
            fixed (byte* p = u.Bytes)
            {
                uint id = Native.esia_text_add_font_file(Handle, p, faceIndex);
                if (id == 0)
                    throw Library.Fail("esia_text_add_font_file");
                return id;
            }
        }

        /// <summary>A font from memory (the bytes are copied).</summary>
        public uint AddFontMemory(ReadOnlySpan<byte> data, int faceIndex = 0)
        {
            fixed (byte* p = data)
            {
                uint id = Native.esia_text_add_font_memory(Handle, p, (UIntPtr)data.Length, faceIndex);
                if (id == 0)
                    throw Library.Fail("esia_text_add_font_memory");
                return id;
            }
        }

        /// <summary>An installed family ("Segoe UI", "Microsoft YaHei", "system-ui"); 0 when it is not installed.</summary>
        public uint AddSystemFont(string family, int weight = 400, bool italic = false)
        {
            Span<byte> stack = stackalloc byte[256];
            using var u = new Utf8(family, stack);
            fixed (byte* p = u.Bytes)
                return Native.esia_text_add_system_font(Handle, p, weight, italic ? 1 : 0);
        }

        public void AddFallback(uint font) => Native.esia_text_add_fallback(Handle, font);

        /// <summary>The platform's fallback chain (Latin, CJK, symbols, emoji) as fallbacks; how many were added.</summary>
        public int AddDefaultFallbacks(out uint first)
        {
            uint f = 0;
            int n = Native.esia_text_add_default_fallbacks(Handle, &f);
            first = f;
            return n;
        }

        /// <summary>design | light | crisp | cleartype | native, and settings: "hinting=full,subpixel=rgb" ...</summary>
        public void SetRendering(string spec)
        {
            Span<byte> stack = stackalloc byte[256];
            using var u = new Utf8(spec, stack);
            fixed (byte* p = u.Bytes)
                if (Native.esia_text_set_rendering(Handle, p) == 0)
                    throw Library.Fail("esia_text_set_rendering");
        }

        /// <summary>Once per frame before drawing text: render-target pixels per UI unit, the frame clock (seconds).</summary>
        public void NewFrame(float pixelsPerUnit, double time) => Native.esia_text_new_frame(Handle, pixelsPerUnit, time);

        public TextMetrics Measure(Font font, string text, float wrapWidth = 0, TextFlags flags = TextFlags.None)
        {
            Span<byte> stack = stackalloc byte[512];
            using var u = new Utf8(text, stack);
            TextMetrics m;
            fixed (byte* p = u.Bytes)
                Native.esia_text_measure(Handle, font, p, u.Length, wrapWidth, (uint)flags, &m);
            return m;
        }

        public void Dispose()
        {
            if (Handle != IntPtr.Zero)
                Native.esia_text_destroy(Handle);
            Handle = IntPtr.Zero;
        }
    }

    // ----------------------------------------------------------------------------------------------------- draw lists

    /// <summary>What a frame draws: recorded by a <see cref="Painter"/>, drawn by a <see cref="Renderer"/>.</summary>
    public sealed unsafe class DrawList : IDisposable
    {
        public IntPtr Handle { get; private set; }

        public DrawList()
        {
            Handle = Native.esia_draw_list_create();
            if (Handle == IntPtr.Zero)
                throw Library.Fail("esia_draw_list_create");
        }

        /// <summary>Clears the list; `clip` is its outermost clip rectangle (usually the whole target).</summary>
        public void Reset(Rect clip) => Native.esia_draw_list_reset(Handle, clip);

        /// <summary>A hash of everything the list holds: the same draws give the same hash.</summary>
        public ulong Hash => Native.esia_draw_list_hash(Handle);

        public DrawListCounts Counts
        {
            get
            {
                DrawListCounts c;
                Native.esia_draw_list_counts_get(Handle, &c);
                return c;
            }
        }

        public void Dispose()
        {
            if (Handle != IntPtr.Zero)
                Native.esia_draw_list_destroy(Handle);
            Handle = IntPtr.Zero;
        }
    }

    // -------------------------------------------------------------------------------------------------------- painter

    /// <summary>
    /// Esia's render class: signed-distance-field shapes with rich materials (gradients, strokes, shadows, glows, liquid
    /// glass), text, images and SVG, recorded into a <see cref="DrawList"/>.
    /// </summary>
    public sealed unsafe class Painter : IDisposable
    {
        public IntPtr Handle { get; private set; }
        private readonly bool _owned = true;

        /// <summary>A painter not drawing anywhere yet: <see cref="Reset"/> puts it on a list.</summary>
        public Painter()
        {
            Handle = Native.esia_painter_create(IntPtr.Zero, null);
            if (Handle == IntPtr.Zero)
                throw Library.Fail("esia_painter_create");
        }

        // a painter someone else owns (a draw queue thread's): Dispose only forgets it
        internal Painter(IntPtr borrowed)
        {
            Handle = borrowed;
            _owned = false;
        }

        public Painter(DrawList list, in PainterEnv env) : this() => Reset(list, env);

        /// <summary>Draws into `list` from now on, with a fresh state (no clip, mask or scale pushed).</summary>
        public void Reset(DrawList list, in PainterEnv env)
        {
            fixed (PainterEnv* e = &env)
                Native.esia_painter_reset(Handle, list.Handle, e);
        }

        /// <summary>Stops drawing into the list (until the next <see cref="Reset"/>).</summary>
        public void End() => Native.esia_painter_reset(Handle, IntPtr.Zero, null);

        // ---- shapes
        public void Rect(Rect r, in Style s) { fixed (Style* p = &s) Native.esia_painter_rect(Handle, r, p); }
        public void FillRound(Rect r, float radius, Color color, float smoothing = -1.0f) => Native.esia_painter_fill_round(Handle, r, radius, color, smoothing);
        public void Capsule(Rect r, in Style s) { fixed (Style* p = &s) Native.esia_painter_capsule(Handle, r, p); }
        public void Circle(Vec2 center, float radius, in Style s) { fixed (Style* p = &s) Native.esia_painter_circle(Handle, center, radius, p); }
        /// <summary>An arc along a circle (centerline) with round caps; radians, clockwise, 0 = +x.</summary>
        public void Arc(Vec2 center, float radius, float thickness, float start, float sweep, in Style s)
        {
            fixed (Style* p = &s)
                Native.esia_painter_arc(Handle, center, radius, thickness, start, sweep, p);
        }
        public void Ring(Vec2 center, float radius, float thickness, in Style s) { fixed (Style* p = &s) Native.esia_painter_ring(Handle, center, radius, thickness, p); }
        public void Line(Vec2 a, Vec2 b, float thickness, in Style s) { fixed (Style* p = &s) Native.esia_painter_line(Handle, a, b, thickness, p); }
        public void Line(Vec2 a, Vec2 b, float thickness, Color color) => Native.esia_painter_line_color(Handle, a, b, thickness, color);
        /// <summary>Liquid union of two rounded rects (metaball / morph effects).</summary>
        public void Merge(Rect a, Rect b, float radius, float smoothness, in Style s) { fixed (Style* p = &s) Native.esia_painter_merge(Handle, a, b, radius, smoothness, p); }
        public void Image(ulong texture, Rect r, float radius = 0) => Image(texture, r, radius, Color.White, new Vec2(0, 0), new Vec2(1, 1));
        public void Image(ulong texture, Rect r, float radius, Color tint, Vec2 uv0, Vec2 uv1) => Native.esia_painter_image(Handle, texture, r, radius, tint, uv0, uv1);
        public void Polygon(ReadOnlySpan<Vec2> points, in Style s)
        {
            fixed (Vec2* pts = points)
            fixed (Style* p = &s)
                Native.esia_painter_polygon(Handle, pts, points.Length, p);
        }
        /// <summary>`r` slanted as CSS skewX(skewDeg) around its center.</summary>
        public void Parallelogram(Rect r, float skewDeg, in Style s) { fixed (Style* p = &s) Native.esia_painter_parallelogram(Handle, r, skewDeg, p); }
        public void RegularPolygon(Vec2 center, float radius, int sides, float rotationDeg, in Style s)
        {
            fixed (Style* p = &s)
                Native.esia_painter_regular_polygon(Handle, center, radius, sides, rotationDeg, p);
        }
        public void Star(Vec2 center, float outerRadius, float innerRadius, int points, float rotationDeg, in Style s)
        {
            fixed (Style* p = &s)
                Native.esia_painter_star(Handle, center, outerRadius, innerRadius, points, rotationDeg, p);
        }

        // ---- cheap primitives
        public void FillRect(Rect r, Color color, float rounding = 0) => Native.esia_painter_fill_rect(Handle, r, color, rounding);
        public void HLine(float x0, float x1, float y, Color color, float thickness = 1) => Native.esia_painter_hline(Handle, x0, x1, y, color, thickness);
        public void Polyline(ReadOnlySpan<Vec2> points, float thickness, Color color, PolylineFlags flags = PolylineFlags.None)
        {
            fixed (Vec2* pts = points)
                Native.esia_painter_polyline_color(Handle, pts, points.Length, thickness, color, (uint)flags);
        }
        public void Polyline(ReadOnlySpan<Vec2> points, float thickness, in Style s, PolylineFlags flags = PolylineFlags.None)
        {
            fixed (Vec2* pts = points)
            fixed (Style* p = &s)
                Native.esia_painter_polyline(Handle, pts, points.Length, thickness, p, (uint)flags);
        }
        /// <summary>Open strokes as one shape: stroke k is points[strokeStart[k]] .. points[strokeStart[k + 1] - 1].</summary>
        public void Polylines(ReadOnlySpan<Vec2> points, ReadOnlySpan<int> strokeStart, float thickness, in Style s, PolylineFlags flags = PolylineFlags.None)
        {
            if (strokeStart.Length < 2)
                return;
            fixed (Vec2* pts = points)
            fixed (int* st = strokeStart)
            fixed (Style* p = &s)
                Native.esia_painter_polylines(Handle, pts, st, strokeStart.Length - 1, thickness, p, (uint)flags);
        }
        /// <summary>Fills between the path and the line y = baseline (area charts).</summary>
        public void Area(ReadOnlySpan<Vec2> points, float baseline, in Style s, PolylineFlags flags = PolylineFlags.None)
        {
            fixed (Vec2* pts = points)
            fixed (Style* p = &s)
                Native.esia_painter_area(Handle, pts, points.Length, baseline, p, (uint)flags);
        }
        public void Sector(Vec2 center, float innerRadius, float outerRadius, float start, float sweep, Color color, float inset = 0) =>
            Native.esia_painter_sector(Handle, center, innerRadius, outerRadius, start, sweep, color, inset);
        public void Sector(Vec2 center, float innerRadius, float outerRadius, float start, float sweep, in Style s, float inset = 0)
        {
            fixed (Style* p = &s)
                Native.esia_painter_sector_styled(Handle, center, innerRadius, outerRadius, start, sweep, p, inset);
        }

        // ---- text
        /// <summary>`pos` = the text box's top-left; returns its size.</summary>
        public Vec2 Text(Vec2 pos, Font font, Color color, string text, float wrapWidth = 0, TextFlags flags = TextFlags.None)
        {
            Span<byte> stack = stackalloc byte[512];
            using var u = new Utf8(text, stack);
            Vec2 size;
            fixed (byte* p = u.Bytes)
                Native.esia_painter_text(Handle, pos, font, color, p, u.Length, wrapWidth, (uint)flags, &size);
            return size;
        }
        /// <summary>UTF-8 text ("label"u8): no conversion at all.</summary>
        public Vec2 Text(Vec2 pos, Font font, Color color, ReadOnlySpan<byte> utf8, float wrapWidth = 0, TextFlags flags = TextFlags.None)
        {
            Vec2 size;
            fixed (byte* p = utf8)
                Native.esia_painter_text(Handle, pos, font, color, p, utf8.Length, wrapWidth, (uint)flags, &size);
            return size;
        }
        /// <summary>Text with a material: every glyph a distance-field shape with the style's fill, stroke, shadow, glows, glass.</summary>
        public Vec2 Text(Vec2 pos, Font font, in Style s, string text, float wrapWidth = 0, TextFlags flags = TextFlags.None)
        {
            Span<byte> stack = stackalloc byte[512];
            using var u = new Utf8(text, stack);
            Vec2 size;
            fixed (byte* p = u.Bytes)
            fixed (Style* st = &s)
                Native.esia_painter_text_styled(Handle, pos, font, st, p, u.Length, wrapWidth, (uint)flags, &size);
            return size;
        }
        /// <summary>Text laid out inside `r`: align (0, 0) top-left, (0.5, 0.5) centered.</summary>
        public Vec2 TextBox(Rect r, Vec2 align, Font font, Color color, string text, TextFlags flags = TextFlags.None)
        {
            Span<byte> stack = stackalloc byte[512];
            using var u = new Utf8(text, stack);
            Vec2 size;
            fixed (byte* p = u.Bytes)
                Native.esia_painter_text_box(Handle, r, align, font, color, p, u.Length, (uint)flags, &size);
            return size;
        }
        public Vec2 TextBox(Rect r, Vec2 align, Font font, in Style s, string text, TextFlags flags = TextFlags.None)
        {
            Span<byte> stack = stackalloc byte[512];
            using var u = new Utf8(text, stack);
            Vec2 size;
            fixed (byte* p = u.Bytes)
            fixed (Style* st = &s)
                Native.esia_painter_text_box_styled(Handle, r, align, font, st, p, u.Length, (uint)flags, &size);
            return size;
        }
        public Vec2 MeasureText(Font font, string text, float wrapWidth = 0)
        {
            Span<byte> stack = stackalloc byte[512];
            using var u = new Utf8(text, stack);
            fixed (byte* p = u.Bytes)
                return Native.esia_painter_measure_text(Handle, font, p, u.Length, wrapWidth);
        }
        /// <summary>One glyph of an icon font, optically centered on `center` (font.Size = em).</summary>
        public void Icon(Vec2 center, Font font, uint codepoint, Color color) => Native.esia_painter_icon(Handle, center, font, codepoint, color);
        /// <summary>An outline `width` UI units wide under every text this painter draws (0: none).</summary>
        public void SetTextOutline(float width, Color color) => Native.esia_painter_set_text_outline(Handle, width, color);
        public float SnapToPixel(float v) => Native.esia_painter_snap_to_pixel(Handle, v);

        // ---- SVG
        /// <summary>`svg` rasterized at the size it is drawn; `color` = currentColor (its alpha fades the whole drawing).</summary>
        public void Svg(SvgAtlas atlas, SvgDocument svg, Rect r, Color color, bool mask = false) =>
            Native.esia_painter_svg(Handle, atlas.Handle, svg.Handle, r, color, mask ? 1 : 0);

        // ---- state (push / pop, or the scopes below: using (painter.Clip(r)) { ... })
        public void PushMask(Rect r, float radius) => Native.esia_painter_push_mask(Handle, r, radius);
        public void PopMask() => Native.esia_painter_pop_mask(Handle);
        public void PushClip(Rect r, bool intersect = true) => Native.esia_painter_push_clip(Handle, r, intersect ? 1 : 0);
        public void PopClip() => Native.esia_painter_pop_clip(Handle);
        public void PushScale(Vec2 origin, float scale) => Native.esia_painter_push_scale(Handle, origin, scale);
        public void PopScale() => Native.esia_painter_pop_scale(Handle);
        public Vec2 Scaled(Vec2 point) => Native.esia_painter_scaled(Handle, point);
        public float ScaleFactor => Native.esia_painter_scale_factor(Handle);
        public float Alpha
        {
            get => Native.esia_painter_alpha(Handle);
            set => Native.esia_painter_set_alpha(Handle, value);
        }

        // ---- layers
        public void BeginGlowLayer(Color tint, float radius, float intensity = 1, float contentOpacity = 1) =>
            Native.esia_painter_begin_glow_layer(Handle, tint, radius, intensity, contentOpacity);
        public void EndGlowLayer() => Native.esia_painter_end_glow_layer(Handle);
        /// <summary>CSS filter: blur(radius) and opacity on everything drawn until <see cref="EndBlurLayer"/>.</summary>
        public void BeginBlurLayer(float radius, float opacity = 1) => Native.esia_painter_begin_blur_layer(Handle, radius, opacity);
        public void EndBlurLayer() => Native.esia_painter_end_blur_layer(Handle);
        public void BeginEdgeFade(Rect region, float top, float bottom) => Native.esia_painter_begin_edge_fade(Handle, region, top, bottom);
        public void EndEdgeFade() => Native.esia_painter_end_edge_fade(Handle);
        public void LightStreak(Rect r, float intensity, float thickness, float speed = 1, float smile = 0, float open = 0.30f, float time = -1) =>
            Native.esia_painter_light_streak(Handle, r, intensity, thickness, speed, smile, open, time);

        public Scope Clip(Rect r, bool intersect = true) { PushClip(r, intersect); return new Scope(this, ScopeKind.Clip); }
        public Scope Mask(Rect r, float radius) { PushMask(r, radius); return new Scope(this, ScopeKind.Mask); }
        public Scope Scale(Vec2 origin, float scale) { PushScale(origin, scale); return new Scope(this, ScopeKind.Scale); }
        public Scope BlurLayer(float radius, float opacity = 1) { BeginBlurLayer(radius, opacity); return new Scope(this, ScopeKind.Blur); }
        public Scope GlowLayer(Color tint, float radius, float intensity = 1, float contentOpacity = 1)
        {
            BeginGlowLayer(tint, radius, intensity, contentOpacity);
            return new Scope(this, ScopeKind.Glow);
        }
        public Scope EdgeFade(Rect region, float top, float bottom) { BeginEdgeFade(region, top, bottom); return new Scope(this, ScopeKind.Fade); }

        public enum ScopeKind { Clip, Mask, Scale, Blur, Glow, Fade }

        /// <summary>Pops what it pushed when disposed.</summary>
        public readonly struct Scope : IDisposable
        {
            private readonly Painter _p;
            private readonly ScopeKind _kind;
            internal Scope(Painter p, ScopeKind kind) { _p = p; _kind = kind; }
            public void Dispose()
            {
                switch (_kind)
                {
                    case ScopeKind.Clip: _p.PopClip(); break;
                    case ScopeKind.Mask: _p.PopMask(); break;
                    case ScopeKind.Scale: _p.PopScale(); break;
                    case ScopeKind.Blur: _p.EndBlurLayer(); break;
                    case ScopeKind.Glow: _p.EndGlowLayer(); break;
                    case ScopeKind.Fade: _p.EndEdgeFade(); break;
                }
            }
        }

        public void Dispose()
        {
            if (Handle != IntPtr.Zero && _owned)
                Native.esia_painter_destroy(Handle);
            Handle = IntPtr.Zero;
        }
    }

    // ---------------------------------------------------------------------------------------- drawing from any thread

    /// <summary>
    /// Drawing published from any thread to the thread that renders: one object for every thread. A thread just draws -
    /// its batch begins with its first call and is published when its next burst of drawing begins after a pause;
    /// <see cref="Commit"/> publishes it at once (the lowest latency), and from then on that thread's batches end only at
    /// its commits; a thread that draws only now and then commits (its last drawing would wait for its next). The render
    /// thread draws every thread's latest whole batch until a newer one comes
    /// (<see cref="Renderer.Render(DrawQueue, in FrameInfo, TextureRegistry?, uint)"/>); its own drawing shows in the
    /// same frame. Colors are Dear ImGui's (0xAABBGGRR, <see cref="Col32"/>).
    /// </summary>
    public sealed unsafe class DrawQueue : IDisposable
    {
        public IntPtr Handle { get; private set; }

        public DrawQueue(TextSystem? text, Font font, double maxAge = 0) : this(text, font, PainterEnv.Default, maxAge) { }

        /// <param name="text">the text system threads draw text with (null: shapes only)</param>
        /// <param name="font">AddText's font</param>
        /// <param name="env">what every thread's painter draws with (its text: the queue's)</param>
        /// <param name="maxAge">&gt; 0: a thread's drawing older than this many seconds is not drawn</param>
        public DrawQueue(TextSystem? text, Font font, in PainterEnv env, double maxAge = 0)
        {
            Native.esia_draw_queue_desc_init(out NativeDrawQueueDesc d);
            d.Text = text?.Handle ?? IntPtr.Zero;
            d.Font = font;
            d.MaxAge = maxAge;
            d.Env = env;
            Handle = Native.esia_draw_queue_create(&d);
            if (Handle == IntPtr.Zero)
                throw Library.Fail("esia_draw_queue_create");
        }

        public static uint Col32(int r, int g, int b, int a = 255) => (uint)r | ((uint)g << 8) | ((uint)b << 16) | ((uint)a << 24);

        /// <summary>The queue's painter - the whole Painter API: each call through it draws into the calling thread's batch.
        /// Good on every thread for as long as the queue (it may be kept); disposing it lets go of nothing.</summary>
        public Painter Paint() => new Painter(Native.esia_draw_queue_painter(Handle));
        public void Commit() => Native.esia_draw_queue_commit(Handle);
        /// <summary>Drops the batch being drawn.</summary>
        public void Discard() => Native.esia_draw_queue_discard(Handle);
        /// <summary>The calling thread's drawing goes.</summary>
        public void Clear() => Native.esia_draw_queue_clear(Handle);
        /// <summary>The calling thread's place among the others (ascending; default 0, then first come).</summary>
        public void SetOrder(int order) => Native.esia_draw_queue_set_order(Handle, order);
        /// <summary>Forgets the calling thread (threads that end go by themselves).</summary>
        public void ReleaseThread() => Native.esia_draw_queue_release_thread(Handle);
        /// <summary>What threads draw for from now on, instead of each render's frame.</summary>
        public void SetFrame(Rect clip, float pixelsPerUnit = 1.0f, double time = -1.0) => Native.esia_draw_queue_set_frame(Handle, clip, pixelsPerUnit, time);
        /// <summary>Threads with drawing up.</summary>
        public int Threads => Native.esia_draw_queue_threads(Handle);

        // ---- Dear ImGui's ImDrawList, on the calling thread's list (`segments` is ignored: the shapes are exact)
        public void AddLine(Vec2 a, Vec2 b, uint col, float thickness = 1.0f) => Native.esia_draw_queue_add_line(Handle, a, b, col, thickness);
        public void AddRect(Vec2 min, Vec2 max, uint col, float rounding = 0.0f, int flags = 0, float thickness = 1.0f) =>
            Native.esia_draw_queue_add_rect(Handle, min, max, col, rounding, flags, thickness);
        public void AddRectFilled(Vec2 min, Vec2 max, uint col, float rounding = 0.0f, int flags = 0) =>
            Native.esia_draw_queue_add_rect_filled(Handle, min, max, col, rounding, flags);
        public void AddCircle(Vec2 center, float radius, uint col, int segments = 0, float thickness = 1.0f) =>
            Native.esia_draw_queue_add_circle(Handle, center, radius, col, segments, thickness);
        public void AddCircleFilled(Vec2 center, float radius, uint col, int segments = 0) =>
            Native.esia_draw_queue_add_circle_filled(Handle, center, radius, col, segments);
        public void AddTriangle(Vec2 a, Vec2 b, Vec2 c, uint col, float thickness = 1.0f) => Native.esia_draw_queue_add_triangle(Handle, a, b, c, col, thickness);
        public void AddTriangleFilled(Vec2 a, Vec2 b, Vec2 c, uint col) => Native.esia_draw_queue_add_triangle_filled(Handle, a, b, c, col);
        /// <summary>flags: 1 = closed</summary>
        public void AddPolyline(ReadOnlySpan<Vec2> points, uint col, int flags = 0, float thickness = 1.0f)
        {
            fixed (Vec2* p = points)
                Native.esia_draw_queue_add_polyline(Handle, p, points.Length, col, flags, thickness);
        }
        public void AddText(Vec2 pos, uint col, string text)
        {
            Span<byte> stack = stackalloc byte[512];
            using var u = new Utf8(text, stack);
            fixed (byte* p = u.Bytes)
                Native.esia_draw_queue_add_text(Handle, pos, col, p, u.Length);
        }
        public void AddText(Font font, Vec2 pos, uint col, string text)
        {
            Span<byte> stack = stackalloc byte[512];
            using var u = new Utf8(text, stack);
            fixed (byte* p = u.Bytes)
                Native.esia_draw_queue_add_text_font(Handle, font, pos, col, p, u.Length);
        }
        /// <summary>UTF-8 text ("label"u8): no conversion at all.</summary>
        public void AddText(Vec2 pos, uint col, ReadOnlySpan<byte> utf8)
        {
            fixed (byte* p = utf8)
                Native.esia_draw_queue_add_text(Handle, pos, col, p, utf8.Length);
        }

        /// <summary>After every thread stopped drawing through it and the last render using it returned.</summary>
        public void Dispose()
        {
            if (Handle != IntPtr.Zero)
                Native.esia_draw_queue_destroy(Handle);
            Handle = IntPtr.Zero;
        }
    }

    // ------------------------------------------------------------------------------------------------------------ SVG

    /// <summary>A parsed SVG file: immutable, usable from any thread.</summary>
    public sealed unsafe class SvgDocument : IDisposable
    {
        public IntPtr Handle { get; private set; }
        private SvgDocument(IntPtr h) => Handle = h;

        public static SvgDocument Parse(string svgText)
        {
            Span<byte> stack = stackalloc byte[1024];
            using var u = new Utf8(svgText, stack);
            fixed (byte* p = u.Bytes)
            {
                IntPtr h = Native.esia_svg_parse(p, u.Length);
                if (h == IntPtr.Zero)
                    throw Library.Fail("esia_svg_parse");
                return new SvgDocument(h);
            }
        }

        public static SvgDocument Load(string path)
        {
            Span<byte> stack = stackalloc byte[512];
            using var u = new Utf8(path, stack);
            fixed (byte* p = u.Bytes)
            {
                IntPtr h = Native.esia_svg_load(p);
                if (h == IntPtr.Zero)
                    throw Library.Fail("esia_svg_load");
                return new SvgDocument(h);
            }
        }

        /// <summary>The size the file asks for, pixels.</summary>
        public Vec2 Size => Native.esia_svg_size(Handle);
        /// <summary>Every paint is currentColor: drawn in any color.</summary>
        public bool Monochrome => Native.esia_svg_monochrome(Handle) != 0;

        public void Dispose()
        {
            if (Handle != IntPtr.Zero)
                Native.esia_svg_destroy(Handle);
            Handle = IntPtr.Zero;
        }
    }

    /// <summary>The rasterized SVGs of one thread. <see cref="BeginFrame"/> once per frame, before drawing.</summary>
    public sealed class SvgAtlas : IDisposable
    {
        public IntPtr Handle { get; private set; }

        public SvgAtlas(TextureRegistry textures, int pageSize = 0, int maxPages = 0)
        {
            Handle = Native.esia_svg_atlas_create(textures.Handle, pageSize, maxPages);
            if (Handle == IntPtr.Zero)
                throw Library.Fail("esia_svg_atlas_create");
        }

        public void BeginFrame() => Native.esia_svg_atlas_begin_frame(Handle);

        public void Dispose()
        {
            if (Handle != IntPtr.Zero)
                Native.esia_svg_atlas_destroy(Handle);
            Handle = IntPtr.Zero;
        }
    }

    // -------------------------------------------------------------------------------------------------------- devices

    /// <summary>A GPU device Esia draws with: headless (offscreen), or the host's own (Direct3D 11 / 12, OpenGL, Vulkan, Metal).</summary>
    public sealed unsafe class Device : IDisposable
    {
        public IntPtr Handle { get; private set; }
        private readonly bool _owns;

        internal Device(IntPtr handle, bool owns)
        {
            Handle = handle;
            _owns = owns;
        }

        private static Device Make(IntPtr h, string what) => h != IntPtr.Zero ? new Device(h, true) : throw Library.Fail(what);

        /// <summary>An offscreen device of the platform's best backend that runs on this machine, with a target of the desc's size.</summary>
        public static Device CreateHeadless(in HeadlessDesc desc, out uint target) => CreateHeadless(null, desc, out target);

        /// <summary>An offscreen device of `backend` ("d3d11", "vulkan", "opengl" ...; null or "auto": the best that runs here).</summary>
        public static Device CreateHeadless(string? backend, in HeadlessDesc desc, out uint target)
        {
            Span<byte> stack = stackalloc byte[64];
            using var u = new Utf8(backend, stack);
            uint t = 0;
            IntPtr h;
            fixed (byte* p = u.Bytes)
            fixed (HeadlessDesc* d = &desc)
                h = Native.esia_device_create_headless(p, d, &t);
            target = t;
            return Make(h, "esia_device_create_headless");
        }

        /// <summary>The host's ID3D11Device and its immediate ID3D11DeviceContext (Vortice / SharpDX / Silk.NET: their NativePointer).</summary>
        public static Device CreateD3D11(IntPtr device, IntPtr immediateContext, DeviceFlags flags = DeviceFlags.None) =>
            Make(Native.esia_device_create_d3d11(device, immediateContext, (uint)flags), "esia_device_create_d3d11");

        /// <summary>The host's ID3D12Device and direct ID3D12CommandQueue; every frame <see cref="RenderParams.NativeContext"/> = its command list.</summary>
        public static Device CreateD3D12(IntPtr device, IntPtr queue, int framesInFlight = 2, DeviceFlags flags = DeviceFlags.None) =>
            Make(Native.esia_device_create_d3d12(device, queue, framesInFlight, (uint)flags), "esia_device_create_d3d12");

        /// <summary>On the current OpenGL context; getProcAddress zero: the platform's lookup.</summary>
        public static Device CreateOpenGL(IntPtr getProcAddress = default, DeviceFlags flags = DeviceFlags.None) =>
            Make(Native.esia_device_create_opengl(getProcAddress, (uint)flags), "esia_device_create_opengl");

        public static Device CreateVulkan(in VulkanDesc desc)
        {
            fixed (VulkanDesc* d = &desc)
                return Make(Native.esia_device_create_vulkan(d), "esia_device_create_vulkan");
        }

        public static Device CreateMetal(IntPtr device, IntPtr commandQueue = default) =>
            Make(Native.esia_device_create_metal(device, commandQueue), "esia_device_create_metal");

        public string Backend => Native.Utf8(Native.esia_device_backend(Handle)) ?? "";
        public string Adapter => Native.Utf8(Native.esia_device_adapter(Handle)) ?? "";

        private static uint Target(uint t, string what) => t != 0 ? t : throw Library.Fail(what);

        /// <summary>A host render target view (ID3D11RenderTargetView*). Destroy the target before the host resizes the buffer.</summary>
        public uint WrapD3D11RenderTarget(IntPtr rtv) => Target(Native.esia_d3d11_wrap_render_target(Handle, rtv), "esia_d3d11_wrap_render_target");
        public uint WrapD3D12RenderTarget(IntPtr resource, ulong rtvDescriptor, uint dxgiFormat, uint state) =>
            Target(Native.esia_d3d12_wrap_render_target(Handle, resource, rtvDescriptor, dxgiFormat, state), "esia_d3d12_wrap_render_target");
        public uint WrapOpenGLFramebuffer(uint fbo, int width, int height, Format format, uint colorTexture = 0, int samples = 1) =>
            Target(Native.esia_opengl_wrap_framebuffer(Handle, fbo, width, height, (int)format, colorTexture, samples), "esia_opengl_wrap_framebuffer");
        public uint WrapVulkanImage(ulong image, ulong view, uint vkFormat, int width, int height, int samples, uint layoutOnEntry, uint layoutOnExit,
                                    uint usage) =>
            Target(Native.esia_vulkan_wrap_image(Handle, image, view, vkFormat, width, height, samples, layoutOnEntry, layoutOnExit, usage),
                   "esia_vulkan_wrap_image");
        public uint WrapMetalTexture(IntPtr texture) => Target(Native.esia_metal_wrap_texture(Handle, texture), "esia_metal_wrap_texture");

        /// <summary>An offscreen render target (sampleable: glass reads it without a copy).</summary>
        public uint CreateTarget(int width, int height, Format format = Format.Rgba8Unorm, bool sampleable = true) =>
            Target(Native.esia_device_create_target(Handle, width, height, (int)format, sampleable ? 1 : 0), "esia_device_create_target");
        public void DestroyTarget(uint target) => Native.esia_device_destroy_target(Handle, target);

        /// <summary>The target's pixels as RGBA8 rows, top row first (waits for the GPU).</summary>
        public void ReadPixels(uint target, int x, int y, int width, int height, Span<byte> rgba)
        {
            fixed (byte* p = rgba)
                if (Native.esia_device_read_pixels(Handle, target, x, y, width, height, p, (UIntPtr)rgba.Length) == 0)
                    throw Library.Fail("esia_device_read_pixels");
        }

        public byte[] ReadPixels(uint target, int width, int height)
        {
            var px = new byte[width * height * 4];
            ReadPixels(target, 0, 0, width, height, px);
            return px;
        }

        public void Dispose()
        {
            if (Handle != IntPtr.Zero && _owns)
                Native.esia_device_destroy(Handle);
            Handle = IntPtr.Zero;
        }
    }

    // ------------------------------------------------------------------------------------------------------- renderer

    /// <summary>A frame's extent: the target in UI units, its pixels per unit, the clock.</summary>
    public struct FrameInfo
    {
        public Vec2 DisplayPos;
        public Vec2 DisplaySize;        // UI units
        public Vec2 FramebufferScale;   // render-target pixels per UI unit
        public double Time;             // the shader clock, seconds
        public float DeltaTime;

        public FrameInfo(float width, float height, double time = 0, float deltaTime = 0, float scale = 1)
        {
            DisplayPos = default;
            DisplaySize = new Vec2(width, height);
            FramebufferScale = new Vec2(scale, scale);
            Time = time;
            DeltaTime = deltaTime;
        }
    }

    /// <summary>Draws draw lists through a <see cref="Device"/> into its targets.</summary>
    public sealed unsafe class Renderer : IDisposable
    {
        public IntPtr Handle { get; private set; }

        public Renderer(Device device)
        {
            Handle = Native.esia_renderer_create(device.Handle);
            if (Handle == IntPtr.Zero)
                throw Library.Fail("esia_renderer_create");
        }

        public void Render(DrawList list, in FrameInfo frame, TextureRegistry? textures, uint target) =>
            Render(list, frame, textures, target, RenderParams.Default);

        public void Render(DrawList list, in FrameInfo frame, TextureRegistry? textures, uint target, in RenderParams parameters)
        {
            IntPtr l = list.Handle;
            Submit(&l, 1, frame, textures, target, parameters);
        }

        /// <summary>Several lists, back to front.</summary>
        public void Render(ReadOnlySpan<DrawList> lists, in FrameInfo frame, TextureRegistry? textures, uint target, in RenderParams parameters) =>
            Render(lists, null, frame, textures, target, parameters);

        /// <summary>Every thread's latest drawing through `queue` (the render thread's own too).</summary>
        public void Render(DrawQueue queue, in FrameInfo frame, TextureRegistry? textures, uint target) =>
            Render(ReadOnlySpan<DrawList>.Empty, queue, frame, textures, target, RenderParams.Default);

        /// <summary>`lists`, back to front, and above them every thread's latest drawing through `queue`.</summary>
        public void Render(ReadOnlySpan<DrawList> lists, DrawQueue? queue, in FrameInfo frame, TextureRegistry? textures, uint target, in RenderParams parameters)
        {
            IntPtr* l = stackalloc IntPtr[lists.Length > 0 ? lists.Length : 1];
            for (int i = 0; i < lists.Length; ++i)
                l[i] = lists[i].Handle;
            Submit(l, lists.Length, frame, textures, target, parameters, queue);
        }

        private void Submit(IntPtr* lists, int count, in FrameInfo frame, TextureRegistry? textures, uint target, in RenderParams parameters,
                            DrawQueue? queue = null)
        {
            NativeFrame f;
            f.Lists = lists;
            f.ListCount = count;
            f.DisplayPos = frame.DisplayPos;
            f.DisplaySize = frame.DisplaySize;
            f.FramebufferScale = frame.FramebufferScale.X > 0 ? frame.FramebufferScale : new Vec2(1, 1);
            f.Time = frame.Time;
            f.DeltaTime = frame.DeltaTime;
            fixed (RenderParams* p = &parameters)
            {
                if (queue != null)
                {
                    if (Native.esia_renderer_render_queue(Handle, &f, queue.Handle, textures?.Handle ?? IntPtr.Zero, target, p) == 0)
                        throw Library.Fail("esia_renderer_render_queue");
                }
                else if (Native.esia_renderer_render(Handle, &f, textures?.Handle ?? IntPtr.Zero, target, p) == 0)
                    throw Library.Fail("esia_renderer_render");
            }
        }

        public RenderStats Stats
        {
            get
            {
                RenderStats s;
                Native.esia_renderer_stats(Handle, &s);
                return s;
            }
        }

        /// <summary>Releases the size-dependent surfaces (backdrop copy, pyramid, layers).</summary>
        public void ReleaseSurfaces() => Native.esia_renderer_release_surfaces(Handle);

        /// <summary>A user effect: HLSL defining `float4 WgtEffect(WgtFx fx)`; shapes use it with Style.Effect(id).</summary>
        public void SetEffectSource(uint id, string name, string hlsl)
        {
            Span<byte> a = stackalloc byte[128];
            Span<byte> b = stackalloc byte[2048];
            using var n = new Utf8(name, a);
            using var h = new Utf8(hlsl, b);
            fixed (byte* pn = n.Bytes)
            fixed (byte* ph = h.Bytes)
                Native.esia_renderer_set_effect_source(Handle, id, pn, ph);
        }

        public void Dispose()
        {
            if (Handle != IntPtr.Zero)
                Native.esia_renderer_destroy(Handle);
            Handle = IntPtr.Zero;
        }
    }

    // ------------------------------------------------------------------------------------------- Win32 window surface

    /// <summary>
    /// A Direct3D 11 device and a flip-model swap chain for a window (Windows): WinForms (Control.Handle), WPF (an HwndHost),
    /// Win32. Every frame: <see cref="Begin"/>, draw, render into the target it returns, <see cref="Present"/>.
    /// Dispose the renderer first, then the surface (it owns its device).
    /// </summary>
    public sealed unsafe class Win32Surface : IDisposable
    {
        public IntPtr Handle { get; private set; }
        public Device Device { get; }

        public Win32Surface(IntPtr hwnd, bool debug = false, bool lowPower = false)
        {
            NativeSurfaceDesc d;
            d.StructSize = (uint)sizeof(NativeSurfaceDesc);
            d.Debug = debug ? 1 : 0;
            d.LowPower = lowPower ? 1 : 0;
            Handle = Native.esia_win32_surface_create(hwnd, &d);
            if (Handle == IntPtr.Zero)
                throw Library.Fail("esia_win32_surface_create");
            Device = new Device(Native.esia_win32_surface_device(Handle), owns: false);
        }

        /// <summary>Starts a frame: follows the window's size, waits for a free buffer, clears it; 0 when the window has no area.</summary>
        public uint Begin(Color? clear, out int width, out int height)
        {
            int w = 0, h = 0;
            Color c = clear ?? default;
            uint t = Native.esia_win32_surface_begin(Handle, clear.HasValue ? &c : null, &w, &h);
            width = w;
            height = h;
            return t;
        }

        public bool Present(bool vsync = true) => Native.esia_win32_surface_present(Handle, vsync ? 1 : 0) != 0;

        /// <summary>The window's DPI scale (DPI / 96).</summary>
        public static float DpiScale(IntPtr hwnd) => Native.esia_win32_dpi_scale(hwnd);

        public void Dispose()
        {
            Device.Dispose();   // not owned: only forgets the handle
            if (Handle != IntPtr.Zero)
                Native.esia_win32_surface_destroy(Handle);
            Handle = IntPtr.Zero;
        }
    }
}
