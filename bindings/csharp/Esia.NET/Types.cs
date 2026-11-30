// Esia - the C API's value types (include/esia/c/esia.h) in C#: the same fields in the same order, blittable, so that
// they pass to the native library as they are. Paints, glass and styles are made by the native library's own
// constructors (the same floats the C++ API computes).
using System;
using System.Runtime.InteropServices;

namespace Esia
{
    [StructLayout(LayoutKind.Sequential)]
    public struct Vec2 : IEquatable<Vec2>
    {
        public float X, Y;
        public Vec2(float x, float y) { X = x; Y = y; }
        public static Vec2 operator +(Vec2 a, Vec2 b) => new Vec2(a.X + b.X, a.Y + b.Y);
        public static Vec2 operator -(Vec2 a, Vec2 b) => new Vec2(a.X - b.X, a.Y - b.Y);
        public static Vec2 operator *(Vec2 a, float k) => new Vec2(a.X * k, a.Y * k);
        public bool Equals(Vec2 o) => X == o.X && Y == o.Y;
        public override bool Equals(object? o) => o is Vec2 v && Equals(v);
        public override int GetHashCode() => HashCode.Combine(X, Y);
        public override string ToString() => $"({X}, {Y})";
    }

    /// <summary>An axis-aligned rectangle in UI units, y down: min inclusive, max exclusive.</summary>
    [StructLayout(LayoutKind.Sequential)]
    public struct Rect : IEquatable<Rect>
    {
        public float X0, Y0, X1, Y1;
        public Rect(float x0, float y0, float x1, float y1) { X0 = x0; Y0 = y0; X1 = x1; Y1 = y1; }
        /// <summary>The rectangle at (x, y) of that size (esia_rect_xywh: max = min + size).</summary>
        public static Rect Xywh(float x, float y, float width, float height) => new Rect(x, y, x + width, y + height);
        public float Width => X1 - X0;
        public float Height => Y1 - Y0;
        public Vec2 Center => new Vec2((X0 + X1) * 0.5f, (Y0 + Y1) * 0.5f);
        public bool Equals(Rect o) => X0 == o.X0 && Y0 == o.Y0 && X1 == o.X1 && Y1 == o.Y1;
        public override bool Equals(object? o) => o is Rect r && Equals(r);
        public override int GetHashCode() => HashCode.Combine(X0, Y0, X1, Y1);
        public override string ToString() => $"({X0}, {Y0}) - ({X1}, {Y1})";
    }

    /// <summary>A straight-alpha sRGB color, components 0..1.</summary>
    [StructLayout(LayoutKind.Sequential)]
    public struct Color : IEquatable<Color>
    {
        public float R, G, B, A;
        public Color(float r, float g, float b, float a = 1.0f) { R = r; G = g; B = b; A = a; }
        /// <summary>Color.Hex(0x007AFF) or Color.Hex(0x007AFF, 0.5f).</summary>
        public static Color Hex(uint rgb, float alpha = 1.0f) => Native.esia_hex(rgb, alpha);
        public static Color Rgba8(int r, int g, int b, int a = 255) => new Color(r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f);
        public static Color White => new Color(1, 1, 1, 1);
        public static Color Black => new Color(0, 0, 0, 1);
        public static Color Clear => new Color(0, 0, 0, 0);
        public Color WithAlpha(float a) => new Color(R, G, B, a);
        public bool Equals(Color o) => R == o.R && G == o.G && B == o.B && A == o.A;
        public override bool Equals(object? o) => o is Color c && Equals(c);
        public override int GetHashCode() => HashCode.Combine(R, G, B, A);
    }

    /// <summary>A font of a <see cref="TextSystem"/> at a size in UI units (em).</summary>
    [StructLayout(LayoutKind.Sequential)]
    public struct Font
    {
        public uint Id;
        public float Size;
        public Font(uint id, float size) { Id = id; Size = size; }
        public Font WithSize(float size) => new Font(Id, size);
        public bool IsValid => Id != 0;
    }

    [Flags]
    public enum TextFlags : uint
    {
        None = 0,
        Ellipsis = 1,     // trim with "..." when wider than the wrap width (one line)
        AlignCenter = 2,  // alignment of wrapped lines
        AlignRight = 4,
        PixelSnap = 8,    // the origin on the nearest pixel: labels that move every frame reuse their glyphs
    }

    [Flags]
    public enum PolylineFlags : uint
    {
        None = 0,
        Smooth = 1,       // a smooth curve through the points (monotone when x keeps increasing)
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct TextMetrics
    {
        public Vec2 Size;      // the laid-out box
        public float Baseline; // the first baseline, from the top
        public int Lines;
    }

    public enum PaintKind : int { Solid = 0, Linear = 1, Radial = 2, Conic = 3, Spectrum = 4 }

    [StructLayout(LayoutKind.Sequential)]
    public struct Paint
    {
        public PaintKind Kind;
        public Color A, B;
        public float Angle;     // linear: direction; conic: start angle (radians)
        public Vec2 Center;     // radial / conic center (0..1 of the bounds); spectrum: from / to
        public float Radius;    // radial: fraction of the longest side
        public int Loop;        // conic: a -> b -> back to a (0 / 1)

        public static Paint Solid(Color c) => Native.esia_paint_solid(c);
        /// <summary>angleDeg: 0 = left to right, 90 = top to bottom.</summary>
        public static Paint Linear(Color from, Color to, float angleDeg = 90.0f) => Native.esia_paint_linear(from, to, angleDeg);
        public static Paint Radial(Color inner, Color outer) => Native.esia_paint_radial(inner, outer, new Vec2(0.5f, 0.5f), 0.5f);
        public static Paint Radial(Color inner, Color outer, Vec2 center, float radius) => Native.esia_paint_radial(inner, outer, center, radius);
        public static Paint Conic(Color from, Color to, float startDeg = -90.0f) => Native.esia_paint_conic(from, to, startDeg, new Vec2(0.5f, 0.5f));
        public static Paint Conic(Color from, Color to, float startDeg, Vec2 center) => Native.esia_paint_conic(from, to, startDeg, center);
        public static Paint ConicLoop(Color a, Color b, float startDeg = -90.0f) => Native.esia_paint_conic_loop(a, b, startDeg, new Vec2(0.5f, 0.5f));
        public static Paint Spectrum(float alpha = 1.0f, float from = 0.0f, float to = 1.0f, float angleDeg = 0.0f) =>
            Native.esia_paint_spectrum(alpha, from, to, angleDeg);
    }

    /// <summary>Liquid glass. Distances in UI units at scale 1 (times <see cref="PainterEnv.MetricsScale"/>).</summary>
    [StructLayout(LayoutKind.Sequential)]
    public struct GlassMaterial
    {
        public float Blur;        // frost: the backdrop's blur radius (0 = clear)
        public float Refraction;  // lensing at the rim
        public float Bezel;       // radius of the curved edge
        public float Dispersion;  // chromatic separation in the lensing band (0..1)
        public float Saturation;
        public float Brightness;
        public float Specular;    // rim highlight
        public float LightAngle;  // light direction (radians; from the top left)
        public float Noise;       // film grain
        public float Legibility;  // 0..1: the backdrop's brightness pulled toward the tint's
        public float Magnify;     // loupe
        public Color Tint;        // rgb tint, a = amount
        public Color Rim;         // hairline rim

        private static readonly GlassMaterial s_default = MakeDefault();
        private static GlassMaterial MakeDefault() { Native.esia_glass_init(out GlassMaterial g); return g; }
        /// <summary>The defaults: blur 2, refraction 8, bezel 40 ... (esia::GlassMaterial).</summary>
        public static GlassMaterial Default => s_default;
    }

    /// <summary>
    /// A shape's material (esia::Style): a fill, corner radii, a stroke, a shadow, glows, glass, an image. Start from
    /// <see cref="Default"/> (nothing drawn) and chain the setters, or keep one in a field and change it.
    /// </summary>
    [StructLayout(LayoutKind.Sequential)]
    public struct Style
    {
        public uint StructSize;
        public int HasFill;
        public Paint FillPaint;
        public float RadiusTopLeft, RadiusTopRight, RadiusBottomRight, RadiusBottomLeft;
        public float CornerSmoothing;       // -1: the painter's
        public float StrokeWidth;
        public Color StrokeColor;
        public float StrokeAlign;           // 0 inside, 0.5 centered, 1 outside
        public float StrokeFadeTo;
        public float StrokeFadeAngle;
        public Color ShadowColor;
        public float ShadowBlur;
        public float ShadowSpread;
        public Vec2 ShadowOffset;
        public int ShadowInset;
        public Color GlowColor;
        public int ContainGlowFlag;
        public float GlowRadius;
        public float GlowIntensity;
        public float InnerGlowRadius;
        public float InnerGlowIntensity;
        public int HasGlass;
        public GlassMaterial GlassMaterial;
        public uint Reserved0;
        public ulong ImageTexture;
        public Vec2 Uv0, Uv1;
        public float OpacityValue;
        public float ShimmerIntensity;
        public float ShimmerSpeed;
        public float NoiseAmount;           // -1: the glass default
        public uint EffectId;
        public float Custom0, Custom1, Custom2, Custom3;
        public float WeightUnits;           // text: UI units every glyph grows by
        public Vec2 Motion;                 // motion blur: how far it moves while the frame is shown
        public float LegibleStrength;
        public float LegibleRadius;

        private static readonly Style s_default = MakeDefault();
        private static Style MakeDefault() { Native.esia_style_init(out Style s); return s; }
        /// <summary>The defaults (esia_style_init): nothing is drawn until a fill, stroke, shadow, glow or glass is set.</summary>
        public static Style Default => s_default;

        public Style Fill(Color c) { var s = this; s.HasFill = 1; s.FillPaint = Paint.Solid(c); return s; }
        public Style Fill(Paint p) { var s = this; s.HasFill = 1; s.FillPaint = p; return s; }
        public Style Radius(float r) { var s = this; s.RadiusTopLeft = s.RadiusTopRight = s.RadiusBottomRight = s.RadiusBottomLeft = r; return s; }
        public Style Radius(float tl, float tr, float br, float bl)
        {
            var s = this;
            s.RadiusTopLeft = tl; s.RadiusTopRight = tr; s.RadiusBottomRight = br; s.RadiusBottomLeft = bl;
            return s;
        }
        public Style Smoothing(float smoothing) { var s = this; s.CornerSmoothing = smoothing; return s; }
        public Style Stroke(float width, Color c, float align = 0.0f) { var s = this; s.StrokeWidth = width; s.StrokeColor = c; s.StrokeAlign = align; return s; }
        public Style Shadow(Color c, float blur, Vec2 offset = default, float spread = 0.0f)
        {
            var s = this;
            s.ShadowColor = c; s.ShadowBlur = blur; s.ShadowOffset = offset; s.ShadowSpread = spread; s.ShadowInset = 0;
            return s;
        }
        public Style InnerShadow(Color c, float blur, Vec2 offset = default, float spread = 0.0f)
        {
            var s = Shadow(c, blur, offset, spread);
            s.ShadowInset = 1;
            return s;
        }
        public Style Glow(Color c, float radius, float intensity = 1.0f) { var s = this; s.GlowColor = c; s.GlowRadius = radius; s.GlowIntensity = intensity; return s; }
        public Style InnerGlow(float radius, float intensity = 1.0f) { var s = this; s.InnerGlowRadius = radius; s.InnerGlowIntensity = intensity; return s; }
        /// <summary>false: the glow may spill over neighbouring items.</summary>
        public Style ContainGlow(bool contain) { var s = this; s.ContainGlowFlag = contain ? 1 : 0; return s; }
        public Style Glass(GlassMaterial m) { var s = this; s.HasGlass = 1; s.GlassMaterial = m; return s; }
        public Style Glass() => Glass(GlassMaterial.Default);
        public Style Image(ulong texture) => Image(texture, new Vec2(0, 0), new Vec2(1, 1));
        public Style Image(ulong texture, Vec2 uvMin, Vec2 uvMax)
        {
            var s = this;
            s.ImageTexture = texture; s.Uv0 = uvMin; s.Uv1 = uvMax;
            return s.HasFill != 0 ? s : s.Fill(Color.White);
        }
        public Style Opacity(float o) { var s = this; s.OpacityValue = o; return s; }
        public Style Shimmer(float intensity, float speed = 0.55f) { var s = this; s.ShimmerIntensity = intensity; s.ShimmerSpeed = speed; return s; }
        public Style Noise(float n) { var s = this; s.NoiseAmount = n; return s; }
        public Style Effect(uint id, float p0 = 0, float p1 = 0, float p2 = 0, float p3 = 0)
        {
            var s = this;
            s.EffectId = id; s.Custom0 = p0; s.Custom1 = p1; s.Custom2 = p2; s.Custom3 = p3;
            return s;
        }
        public Style Weight(float units) { var s = this; s.WeightUnits = units; return s; }
        public Style MotionBlur(Vec2 displacement) { var s = this; s.Motion = displacement; return s; }
        public Style Legible(float strength = 1.0f, float radius = 0.0f) { var s = this; s.LegibleStrength = strength; s.LegibleRadius = radius; return s; }
    }

    /// <summary>What a <see cref="Painter"/> needs from the design system and the frame.</summary>
    [StructLayout(LayoutKind.Sequential)]
    public struct PainterEnv
    {
        public uint StructSize;
        public float MetricsScale;     // DPI x user scale (glass distances are multiplied by it)
        public float CornerSmoothing;  // continuous corners (0 circular, 1 squircle)
        public float PixelScale;       // render-target pixels per UI unit
        public float Alpha;            // the opacity every shape and text starts from
        public IntPtr TextHandle;      // the esia_text (TextSystem.Handle); zero: no text
        public int Flat;               // flat drawing: no shadows, glows or glass
        public Color FlatSurface;
        public int QuadShapes;         // plain shapes as quads drawn with the text
        public float TextOutlineWidth; // an outline under every text (0: none)
        public Color TextOutlineColor;

        private static readonly PainterEnv s_default = MakeDefault();
        private static PainterEnv MakeDefault() { Native.esia_painter_env_init(out PainterEnv e); return e; }
        public static PainterEnv Default => s_default;

        /// <summary>The defaults with this text system.</summary>
        public static PainterEnv With(TextSystem? text, float scale = 1.0f)
        {
            var e = s_default;
            e.TextHandle = text?.Handle ?? IntPtr.Zero;
            e.MetricsScale = scale;
            e.PixelScale = scale;
            return e;
        }
    }

    public enum Format : int
    {
        Unknown = 0, Rgba8Unorm = 1, Rgba8Srgb = 2, Bgra8Unorm = 3, Bgra8Srgb = 4, Rgb10A2Unorm = 5, Rgba16Float = 6,
    }

    public enum TextureFormat : int { Rgba8 = 0, Alpha8 = 1 }

    public enum HdrEncoding : int { None = 0, ScRgb = 1, Pq2020 = 2 }

    [Flags]
    public enum DeviceFlags : uint
    {
        None = 0,
        Debug = 1,              // forward the debug layer's messages (the host enabled the layer) / GL KHR_debug
        NoStateRestore = 2,     // D3D11 / GL: the host's state is not saved and put back around a frame
        OwnsContext = 4,        // D3D11: the immediate context is Esia's alone
        Gles = 8,               // OpenGL: an OpenGL ES 3.0 context
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct HeadlessDesc
    {
        public uint StructSize;
        public int Width, Height;
        public Format Format;
        public int Sampleable;
        public int Samples;

        public static HeadlessDesc Make(int width, int height, Format format = Format.Rgba8Unorm)
        {
            Native.esia_headless_desc_init(out HeadlessDesc d);
            d.Width = width;
            d.Height = height;
            d.Format = format;
            return d;
        }
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct VulkanDesc
    {
        public uint StructSize;
        public IntPtr GetInstanceProcAddr; // PFN_vkGetInstanceProcAddr; zero: the system loader
        public IntPtr Instance;            // VkInstance
        public IntPtr PhysicalDevice;      // VkPhysicalDevice
        public IntPtr Device;              // VkDevice
        public uint QueueFamily;           // a graphics queue family
        public IntPtr Queue;               // VkQueue of that family
        public uint ApiVersion;            // the version the device was created with (>= 1.1); 0 = 1.1
        public int FramesInFlight;
        public int DualSrcBlend;
        public int DynamicRendering;
        public int DebugUtils;

        public static VulkanDesc Default { get { Native.esia_vulkan_desc_init(out VulkanDesc d); return d; } }
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct RenderParams
    {
        public uint StructSize;
        public IntPtr NativeContext;         // the host's D3D12 command list / VkCommandBuffer / MTLCommandBuffer
        public ulong HostFrame;
        public IntPtr NativeFence;           // D3D12: the ID3D12Fence the host signals after the list
        public ulong NativeFenceValue;
        public float TextGamma;
        public float TextGrayscaleContrast;
        public float TextClearTypeContrast;
        public float TextClearTypeLevel;
        public int SubpixelText;             // an opaque target: sub-pixel pages with per-channel alpha
        public int MaxBackdropCaptures;
        public int TargetStatic;             // the host gives the target the same content before every frame
        public int BackdropReuseFrames;      // a live background: captures serve this many frames
        public int LightEnabled;             // one light for every glass rim and shadow
        public Vec2 LightPosition;
        public float LightHeight;
        public HdrEncoding Hdr;
        public float HdrPaperWhiteNits;
        public int Profile;                  // GPU time per category

        private static readonly RenderParams s_default = MakeDefault();
        private static RenderParams MakeDefault() { Native.esia_render_params_init(out RenderParams p); return p; }
        public static RenderParams Default => s_default;
    }

    [StructLayout(LayoutKind.Sequential)]
    public unsafe struct RenderStats
    {
        public int DrawCalls, Passes, FxInstances, FxBatches;
        public int BackdropCaptures, DirectCaptures, ReusedCaptures, RestoredCaptures;
        public int GlowLayers, BlurLayers, DirectBlurLayers;
        public int Vertices, Indices, Quads;
        public int OverBudget;
        public int GpuValid;
        public ulong GpuFrame;
        public float GpuTotalMs;
        public fixed float GpuCategoryMs[5]; // capture, layer, fx, fx with glass, geometry
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct DrawListCounts
    {
        public uint Vertices, Indices, Quads, FxInstances, Commands, Layers;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct NativeFrame
    {
        public IntPtr* Lists;
        public int ListCount;
        public Vec2 DisplayPos;
        public Vec2 DisplaySize;
        public Vec2 FramebufferScale;
        public double Time;
        public float DeltaTime;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct NativeDrawQueueDesc
    {
        public uint StructSize;
        public IntPtr Text;
        public Font Font;
        public double MaxAge;
        public PainterEnv Env;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct NativeTextDesc
    {
        public uint StructSize;
        public int AtlasPageSize;
        public int AtlasMaxPages;
        public int FieldThreads;
        public IntPtr Rendering;
        public IntPtr FieldCacheDirectory;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct NativeSurfaceDesc
    {
        public uint StructSize;
        public int Debug;
        public int LowPower;
    }
}
