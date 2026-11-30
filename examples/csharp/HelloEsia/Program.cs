// Esia from C#: a WinForms window drawn every frame with Esia's C# bindings - liquid glass over moving light, text,
// a live chart, a progress ring and buttons that light up under the mouse.
//
//   HelloEsia [--x <px> --y <px>] [--no-activate] [--screenshot <file.png> [--frames <n>]]
using System;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Runtime.InteropServices;
using System.Windows.Forms;
using Esia;
using Color = Esia.Color;
using Font = Esia.Font;
using Rect = Esia.Rect;

internal sealed class EsiaForm : Form
{
    private readonly bool _noActivate;
    private readonly string? _screenshot;
    private readonly int _screenshotFrame;
    private Win32Surface? _surface;
    private Renderer? _renderer;
    private TextureRegistry? _textures;
    private TextSystem? _text;
    private DrawList? _list;
    private Painter? _painter;
    private Font _title, _body, _small;
    private readonly Stopwatch _clock = Stopwatch.StartNew();
    private double _last;
    private float _fps;
    private int _frame;
    private Vec2 _mouse = new Vec2(-1000, -1000);
    private readonly Vec2[] _chart = new Vec2[64];
    private static readonly uint[] Hues = { 0x0A84FF, 0xFF375F, 0x30D158, 0xFF9F0A };

    public EsiaForm(bool noActivate, string? screenshot, int screenshotFrame)
    {
        _noActivate = noActivate;
        _screenshot = screenshot;
        _screenshotFrame = screenshotFrame;
        Text = "Esia from C#";
        ClientSize = new Size(960, 600);   // pixels until the window knows its monitor (OnLoad)
        BackColor = System.Drawing.Color.Black;
        SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.UserPaint | ControlStyles.Opaque, true);
    }

    protected override bool ShowWithoutActivation => _noActivate;

    protected override void OnHandleCreated(EventArgs e)
    {
        base.OnHandleCreated(e);
        _surface = new Win32Surface(Handle);
        _renderer = new Renderer(_surface.Device);
        _textures = new TextureRegistry();
        _text = new TextSystem(_textures, "native");
        uint ui = _text.AddSystemFont("Segoe UI", 400);
        uint semibold = _text.AddSystemFont("Segoe UI", 600);
        _text.AddDefaultFallbacks(out uint first);
        if (ui == 0)
            ui = first;
        if (semibold == 0)
            semibold = ui;
        _title = new Font(semibold, 30);
        _body = new Font(ui, 15.5f);
        _small = new Font(ui, 12.5f);
        _list = new DrawList();
        _painter = new Painter();
    }

    protected override void OnLoad(EventArgs e)
    {
        base.OnLoad(e);
        // 960 x 600 UI units on the window's monitor (PerMonitorV2 resizes it when it moves to another DPI)
        float scale = Win32Surface.DpiScale(Handle);
        ClientSize = new Size((int)MathF.Round(960 * scale), (int)MathF.Round(600 * scale));
    }

    protected override void OnMouseMove(MouseEventArgs e)
    {
        base.OnMouseMove(e);
        float scale = Win32Surface.DpiScale(Handle);
        _mouse = new Vec2(e.X / scale, e.Y / scale);
    }

    protected override void OnMouseLeave(EventArgs e)
    {
        base.OnMouseLeave(e);
        _mouse = new Vec2(-1000, -1000);
    }

    protected override void OnFormClosed(FormClosedEventArgs e)
    {
        // reverse order of creation; the renderer before the surface that owns its device
        _painter?.Dispose();
        _list?.Dispose();
        _text?.Dispose();
        _textures?.Dispose();
        _renderer?.Dispose();
        _surface?.Dispose();
        base.OnFormClosed(e);
    }

    public void RenderFrame()
    {
        if (_surface == null || _renderer == null || _text == null || _list == null || _painter == null)
            return;
        uint target = _surface.Begin(new Color(0.05f, 0.05f, 0.07f, 1), out int pw, out int ph);
        if (target == 0)
            return;   // minimized
        double now = _clock.Elapsed.TotalSeconds;
        float dt = (float)(now - _last);
        _last = now;
        _fps = _fps == 0 ? 60 : _fps + (1.0f / Math.Max(dt, 1e-4f) - _fps) * 0.05f;
        float scale = Win32Surface.DpiScale(Handle);
        float w = pw / scale, h = ph / scale;
        float t = (float)now;

        _text.NewFrame(scale, now);
        _list.Reset(Rect.Xywh(0, 0, w, h));
        _painter.Reset(_list, PainterEnv.With(_text, scale));
        Draw(_painter, w, h, t);
        _painter.End();

        var parameters = RenderParams.Default;
        _renderer.Render(_list, new FrameInfo(w, h, now, dt, scale), _textures, target, parameters);
        if (_screenshot != null && ++_frame == _screenshotFrame)
        {
            byte[] rgba = _surface.Device.ReadPixels(target, pw, ph);
            Png.Write(_screenshot, rgba, pw, ph);
            BeginInvoke(new Action(Close));
        }
        _surface.Present(vsync: true);
    }

    private bool Hover(Rect r) => _mouse.X >= r.X0 && _mouse.X < r.X1 && _mouse.Y >= r.Y0 && _mouse.Y < r.Y1;

    private void Draw(Painter p, float w, float h, float t)
    {
        // moving light behind the glass
        p.Rect(Rect.Xywh(0, 0, w, h), Style.Default.Fill(Esia.Paint.Linear(Color.Hex(0x0B1026), Color.Hex(0x1B0B2E), 60)));
        for (int i = 0; i < Hues.Length; ++i)
        {
            float a = t * (0.35f + 0.1f * i) + i * 1.7f;
            var c = new Vec2(w * (0.5f + 0.35f * MathF.Cos(a)), h * (0.5f + 0.32f * MathF.Sin(a * 1.3f)));
            p.Circle(c, 120 + 30 * i, Style.Default.Fill(Esia.Paint.Radial(Color.Hex(Hues[i], 0.9f), Color.Hex(Hues[i], 0.0f))));
        }

        // the card
        var card = Rect.Xywh(w * 0.5f - 300, h * 0.5f - 190, 600, 380);
        var glass = GlassMaterial.Default;
        glass.Blur = 14;
        glass.Tint = new Color(1, 1, 1, 0.10f);
        p.Rect(card, Style.Default.Radius(28).Glass(glass).Shadow(new Color(0, 0, 0, 0.35f), 40, new Vec2(0, 18)));
        p.Text(new Vec2(card.X0 + 32, card.Y0 + 28), _title, Color.White, "Esia from C#");
        p.Text(new Vec2(card.X0 + 32, card.Y0 + 74), _body, new Color(1, 1, 1, 0.72f),
               "Liquid glass, SDF shapes and text through the C API: the same pixels as C++.", 536);

        // a live chart
        var chart = Rect.Xywh(card.X0 + 32, card.Y0 + 128, 360, 140);
        p.Rect(chart, Style.Default.Radius(16).Fill(new Color(0, 0, 0, 0.18f)).Stroke(1, new Color(1, 1, 1, 0.12f)));
        for (int i = 0; i < _chart.Length; ++i)
        {
            float x = i / (float)(_chart.Length - 1);
            float v = 0.5f + 0.28f * MathF.Sin(x * 9 + t * 2.2f) + 0.12f * MathF.Sin(x * 23 - t * 3.1f);
            _chart[i] = new Vec2(chart.X0 + 14 + x * (chart.Width - 28), chart.Y1 - 16 - v * (chart.Height - 32));
        }
        p.Area(_chart, chart.Y1 - 16, Style.Default.Fill(Esia.Paint.Linear(Color.Hex(0x64D2FF, 0.45f), Color.Hex(0x64D2FF, 0.0f), 90)), PolylineFlags.Smooth);
        p.Polyline(_chart, 2.5f, Style.Default.Fill(Color.Hex(0x64D2FF)).Glow(Color.Hex(0x64D2FF), 10, 0.7f), PolylineFlags.Smooth);

        // a progress ring
        var center = new Vec2(card.X1 - 120, card.Y0 + 198);
        float progress = 0.5f + 0.5f * MathF.Sin(t * 0.8f);
        p.Ring(center, 52, 10, Style.Default.Fill(new Color(1, 1, 1, 0.12f)));
        p.Arc(center, 52, 10, -MathF.PI / 2, progress * MathF.PI * 2,
              Style.Default.Fill(Esia.Paint.Conic(Color.Hex(0x30D158), Color.Hex(0x64D2FF))).Glow(Color.Hex(0x30D158), 12, 0.6f));
        p.TextBox(Rect.Xywh(center.X - 50, center.Y - 20, 100, 40), new Vec2(0.5f, 0.5f), _title.WithSize(24), Color.White,
                  $"{(int)(progress * 100)}%");

        // buttons that light up under the mouse
        string[] labels = { "Glass", "Shapes", "Text" };
        for (int i = 0; i < labels.Length; ++i)
        {
            var b = Rect.Xywh(card.X0 + 32 + i * 132, card.Y1 - 72, 120, 44);
            bool hot = Hover(b);
            var style = Style.Default.Radius(22).Glass(GlassMaterial.Default)
                                     .Stroke(1, new Color(1, 1, 1, hot ? 0.45f : 0.18f));
            if (hot)
                style = style.Glow(Color.Hex(0x0A84FF), 16, 0.6f);
            p.Rect(b, style);
            p.TextBox(b, new Vec2(0.5f, 0.5f), _body, Color.White, labels[i]);
        }
        p.Text(new Vec2(card.X1 - 132, card.Y1 - 58), _small, new Color(1, 1, 1, 0.55f), $"{_fps:0} fps  ·  {Library.Version}");
    }
}

internal static class Png
{
    public static void Write(string path, byte[] rgba, int width, int height)
    {
        var raw = new MemoryStream();
        using (var z = new System.IO.Compression.ZLibStream(raw, System.IO.Compression.CompressionLevel.Optimal, leaveOpen: true))
            for (int y = 0; y < height; ++y)
            {
                z.WriteByte(0);
                z.Write(rgba, y * width * 4, width * 4);
            }
        using var f = File.Create(path);
        f.Write(new byte[] { 0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A });
        var ihdr = new byte[13];
        Be(ihdr, 0, (uint)width);
        Be(ihdr, 4, (uint)height);
        ihdr[8] = 8;
        ihdr[9] = 6;
        Chunk(f, "IHDR", ihdr);
        Chunk(f, "IDAT", raw.ToArray());
        Chunk(f, "IEND", Array.Empty<byte>());
    }

    private static void Be(byte[] b, int at, uint v)
    {
        b[at] = (byte)(v >> 24);
        b[at + 1] = (byte)(v >> 16);
        b[at + 2] = (byte)(v >> 8);
        b[at + 3] = (byte)v;
    }

    private static void Chunk(Stream s, string type, byte[] data)
    {
        var head = new byte[8];
        Be(head, 0, (uint)data.Length);
        for (int i = 0; i < 4; ++i)
            head[4 + i] = (byte)type[i];
        s.Write(head);
        s.Write(data);
        uint crc = 0xFFFFFFFFu;
        void Add(byte x)
        {
            crc ^= x;
            for (int k = 0; k < 8; ++k)
                crc = (crc & 1) != 0 ? (crc >> 1) ^ 0xEDB88320u : crc >> 1;
        }
        for (int i = 4; i < 8; ++i)
            Add(head[i]);
        foreach (byte x in data)
            Add(x);
        var tail = new byte[4];
        Be(tail, 0, ~crc);
        s.Write(tail);
    }
}

internal static class Program
{
    [StructLayout(LayoutKind.Sequential)]
    private struct NativeMessage
    {
        public IntPtr Hwnd;
        public uint Message;
        public IntPtr WParam;
        public IntPtr LParam;
        public uint Time;
        public System.Drawing.Point Point;
    }

    [DllImport("user32.dll")]
    private static extern bool PeekMessage(out NativeMessage msg, IntPtr hwnd, uint filterMin, uint filterMax, uint remove);

    private static bool Idle => !PeekMessage(out _, IntPtr.Zero, 0, 0, 0);

    [STAThread]
    private static void Main(string[] args)
    {
        int? x = null, y = null;
        string? screenshot = null;
        int frames = 60;
        bool noActivate = false;
        for (int i = 0; i < args.Length; ++i)
        {
            switch (args[i])
            {
                case "--x" when i + 1 < args.Length: x = int.Parse(args[++i]); break;
                case "--y" when i + 1 < args.Length: y = int.Parse(args[++i]); break;
                case "--screenshot" when i + 1 < args.Length: screenshot = args[++i]; break;
                case "--frames" when i + 1 < args.Length: frames = int.Parse(args[++i]); break;
                case "--no-activate": noActivate = true; break;
            }
        }
        ApplicationConfiguration.Initialize();
        using var form = new EsiaForm(noActivate, screenshot, frames);
        if (x.HasValue && y.HasValue)
        {
            form.StartPosition = FormStartPosition.Manual;
            form.Location = new System.Drawing.Point(x.Value, y.Value);
        }
        // the game loop: draw whenever the message queue is empty
        Application.Idle += (_, _) =>
        {
            while (Idle && !form.IsDisposed)
                form.RenderFrame();
        };
        Application.Run(form);
    }
}
