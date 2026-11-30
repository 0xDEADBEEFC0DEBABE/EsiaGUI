// Esia - the C API test scene (tests/c_api/scene.c) drawn through the C# bindings. It prints the draw-list hash of
// frames 0, 1 and 2 as esia_c_api_hashes does: the same lines prove that every struct, enum and call of the bindings
// reaches the library as the C scene's do. Change scene.c, test_c_api.cpp's CppScene and this file together.
// --queue: scene.c's draw queue drawing too (esia_c_test_queue), rendered on the platform's best device, its pixel hash.
//
//   EsiaCheck <font directory> [--queue] [--png <file> --backend <name>]   (a picture of frame 2, rendered headless)
using System;
using System.IO;
using Esia;

internal static class Program
{
    private const string Svg =
        "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'>" +
        "<path d='M12 2 L22 12 L12 22 L2 12 Z' fill='currentColor'/></svg>";

    private static Rect R(float x, float y, float w, float h) => Rect.Xywh(x, y, w, h);
    private static Vec2 V(float x, float y) => new Vec2(x, y);

    private sealed class Assets
    {
        public Font Font, Small;
        public ulong Image;
        public SvgDocument? Svg;
        public SvgAtlas? Atlas;
    }

    // scene.c, through C#
    private static void Scene(Painter p, Assets a, int frame)
    {
        float t = frame / 60.0f;
        p.Rect(R(0, 0, 320, 240), Style.Default.Fill(Paint.Linear(Color.Hex(0x1E3A8A, 1.0f), Color.Hex(0x9D174D, 1.0f), 35.0f)));
        p.Rect(R(16, 16, 130, 84), Style.Default.Radius(14.0f).Fill(new Color(0.95f, 0.95f, 0.97f, 1.0f))
                                        .Stroke(1.5f, new Color(0, 0, 0, 0.25f), 0.0f).Shadow(new Color(0, 0, 0, 0.35f), 12.0f, V(0, 4), 0.0f));
        GlassMaterial g = GlassMaterial.Default;
        g.Blur = 6.0f;
        g.Tint = new Color(1, 1, 1, 0.2f);
        p.Rect(R(164 + 4.0f * t, 16, 140, 84), Style.Default.Radius(20.0f).Glass(g));

        p.Circle(V(40, 130), 14.0f, Style.Default.Fill(Color.Hex(0x34C759, 1.0f)).Glow(Color.Hex(0x34C759, 1.0f), 10.0f, 0.8f));
        Style orange = Style.Default.Fill(Color.Hex(0xFF9F0A, 1.0f));
        p.Capsule(R(64, 120, 60, 20), orange);
        p.Arc(V(150, 130), 12.0f, 4.0f, 0.0f, 4.0f, orange);
        p.Ring(V(185, 130), 12.0f, 3.0f, orange);
        p.Star(V(220, 130), 13.0f, 6.0f, 5, 0.0f, orange);
        p.RegularPolygon(V(255, 130), 12.0f, 6, 0.0f, orange);
        p.Polygon(stackalloc Vec2[] { V(276, 118), V(304, 124), V(290, 144) }, orange);
        p.Line(V(16, 160), V(120, 170), 3.0f, orange);
        p.Line(V(16, 172), V(120, 182), 2.0f, new Color(1, 1, 1, 0.8f));
        p.FillRect(R(130, 158, 30, 12), new Color(0.2f, 0.6f, 1.0f, 1.0f), 0.0f);
        p.FillRound(R(166, 158, 30, 12), 6.0f, new Color(1.0f, 0.3f, 0.3f, 1.0f), -1.0f);
        p.HLine(130, 196, 176.0f, new Color(1, 1, 1, 0.5f), 1.0f);

        Span<Vec2> pts = stackalloc Vec2[] { V(204, 182), V(220, 160 + 6.0f * t), V(236, 176), V(252, 158), V(268, 170), V(300, 162) };
        p.Polyline(pts, 2.0f, new Color(1, 0.85f, 0.2f, 1.0f));
        p.Polyline(pts, 1.5f, Style.Default.Fill(new Color(0.4f, 0.8f, 1.0f, 1.0f)), PolylineFlags.Smooth);
        p.Area(pts, 190.0f, Style.Default.Fill(Paint.Linear(new Color(0.4f, 0.8f, 1.0f, 0.5f), new Color(0.4f, 0.8f, 1.0f, 0.0f), 90.0f)));
        p.Sector(V(40, 210), 8.0f, 18.0f, 0.0f, 2.5f, Color.Hex(0xBF5AF2, 1.0f), 1.0f);
        p.Polylines(pts, stackalloc int[] { 0, 3, 6 }, 2.5f, Style.Default.Fill(new Color(1, 1, 1, 0.9f)));

        Vec2 size = p.Text(V(28, 28), a.Font, new Color(0.1f, 0.1f, 0.12f, 1.0f), "Esia C API");
        p.Text(V(28, 28 + size.Y), a.Small, new Color(0.3f, 0.3f, 0.35f, 1.0f), "Hello, 液态玻璃");
        p.TextBox(R(164, 16, 140, 84), V(0.5f, 0.5f), a.Font, new Color(1, 1, 1, 1), "Glass and a long title", TextFlags.Ellipsis);
        p.Text(V(70, 196), a.Font, Style.Default.Fill(new Color(1, 1, 1, 1)).Stroke(1.0f, new Color(0, 0, 0, 0.6f), 1.0f), "Styled");
        p.SetTextOutline(1.0f, new Color(0, 0, 0, 0.8f));
        p.Text(V(150, 196), a.Small, new Color(1, 1, 1, 1), "outlined"u8, 0.0f, TextFlags.PixelSnap);
        p.SetTextOutline(0.0f, new Color(0, 0, 0, 1));

        p.Image(a.Image, R(232, 192, 32, 32), 8.0f, new Color(1, 1, 1, 1), V(0, 0), V(1, 1));
        if (a.Svg != null && a.Atlas != null)
            p.Svg(a.Atlas, a.Svg, R(272, 192, 32, 32), Color.Hex(0xFFD60A, 1.0f));

        using (p.Clip(R(16, 104, 60, 10)))
            p.FillRect(R(0, 100, 320, 20), new Color(1, 1, 1, 0.3f), 0.0f);
        using (p.Mask(R(84, 104, 60, 10), 5.0f))
            p.Rect(R(80, 100, 70, 20), Style.Default.Fill(new Color(1, 1, 0, 0.6f)));
        using (p.Scale(V(180, 110), 1.0f + 0.1f * t))
            p.Rect(R(160, 104, 40, 12), Style.Default.Radius(4.0f).Fill(new Color(0, 1, 1, 0.7f)));
        using (p.BlurLayer(2.0f + t, 0.9f))
            p.Circle(V(232, 110), 6.0f, Style.Default.Fill(new Color(1, 0.4f, 0.7f, 1.0f)));
        using (p.GlowLayer(new Color(0.3f, 0.6f, 1.0f, 0.5f), 8.0f, 1.0f, 1.0f))
            p.Line(V(250, 110), V(300, 110), 2.0f, new Color(0.6f, 0.8f, 1.0f, 1.0f));
    }

    private static byte[] Checker()
    {
        var px = new byte[4 * 4 * 4];
        for (int y = 0; y < 4; ++y)
            for (int x = 0; x < 4; ++x)
            {
                int i = (y * 4 + x) * 4;
                bool on = ((x + y) & 1) != 0;
                px[i] = (byte)(on ? 255 : 30);
                px[i + 1] = (byte)(on ? 200 : 60);
                px[i + 2] = (byte)(on ? 40 : 160);
                px[i + 3] = 255;
            }
        return px;
    }

    // scene.c's esia_c_test_queue, through C#
    private static void QueueDrawing(DrawQueue q, int k)
    {
        float y = 12.0f + 112.0f * k;
        q.SetOrder(k);
        q.AddRectFilled(V(10, y), V(150, y + 96), 0xFF3A2A1Eu, 12.0f, 0);
        q.AddRect(V(10, y), V(150, y + 96), 0x80FFFFFFu, 12.0f, 0, 1.5f);
        q.AddCircleFilled(V(36, y + 30), 14.0f, 0xFF59C734u, 0);
        q.AddCircle(V(36, y + 70), 12.0f, 0xFF0A9FFFu, 0, 2.0f);
        q.AddLine(V(60, y + 80), V(140, y + 88), 0xFF0A9FFFu, 2.0f);
        q.AddPolyline(stackalloc Vec2[] { V(170, y + 10), V(200, y + 60), V(230, y + 20), V(300, y + 70) }, 0xFF0AD6FFu, 0, 2.0f);
        q.AddTriangle(V(170, y + 90), V(200, y + 90), V(185, y + 70), 0xFFFFFFFFu, 1.0f);
        q.AddTriangleFilled(V(250, y + 90), V(300, y + 90), V(275, y + 60), 0xFFF25ABFu);
        q.AddText(V(60, y + 22), 0xFFFFFFFFu, $"thread {k} \u6DB2\u6001");
        using Painter p = q.Paint();
        p.Rect(R(60, y + 50, 70, 14), Style.Default.Radius(6.0f).Fill(new Color(0.2f, 0.6f, 1.0f, 0.8f)));
    }

    // both threads' drawing from this one, over a background, as esia_c_api_hashes --queue: the pixels' FNV-1a hash
    private static void QueueHash(TextureRegistry textures, TextSystem text, Font font)
    {
        Device device;
        uint target;
        try
        {
            device = Device.CreateHeadless(HeadlessDesc.Make(320, 240), out target);
        }
        catch (EsiaException)
        {
            Console.WriteLine("queue no device");
            return;
        }
        using (device)
        using (var renderer = new Renderer(device))
        using (var queue = new DrawQueue(text, font))
        using (var background = new DrawList())
        using (var painter = new Painter())
        {
            queue.Commit();   // before drawing: this thread's batches end at its commits only
            QueueDrawing(queue, 0);
            QueueDrawing(queue, 1);
            queue.Commit();
            background.Reset(R(0, 0, 320, 240));
            painter.Reset(background, PainterEnv.Default);
            painter.FillRect(R(0, 0, 320, 240), new Color(0.08f, 0.08f, 0.1f, 1.0f), 0.0f);
            painter.End();
            renderer.Render(new[] { background }, queue, new FrameInfo(320, 240), textures, target, RenderParams.Default);
            byte[] px = device.ReadPixels(target, 320, 240);
            ulong h = 14695981039346656037ul;
            foreach (byte b in px)
                h = (h ^ b) * 1099511628211ul;
            Console.WriteLine($"queue {h:x16}");
        }
    }

    private static int Main(string[] args)
    {
        string fonts = args.Length > 0 ? args[0] : ".";
        string? png = null, backend = null;   // null: the platform's best backend that runs here
        bool queueHash = false;
        for (int i = 1; i < args.Length; ++i)
        {
            if (args[i] == "--png" && i + 1 < args.Length)
                png = args[++i];
            else if (args[i] == "--backend" && i + 1 < args.Length)
                backend = args[++i];
            else if (args[i] == "--queue")
                queueHash = true;
        }
        if (Library.ApiVersion >> 16 != Library.BindingsApiVersion >> 16)
        {
            Console.Error.WriteLine($"EsiaCheck: the library's C API {Library.ApiVersion >> 16}.x, the bindings' {Library.BindingsApiVersion >> 16}.x");
            return 1;
        }

        using var textures = new TextureRegistry();
        using var text = new TextSystem(textures);
        uint droid = text.AddFontFile(Path.Combine(fonts, "DroidSans.ttf"));
        uint cjk = text.AddFontFile(Path.Combine(fonts, "NotoSansSC-Subset.otf"));
        text.AddFallback(cjk);
        var assets = new Assets { Font = new Font(droid, 16.0f), Small = new Font(droid, 12.0f) };
        assets.Image = textures.CreateRgba8(4, 4, Checker());
        using var svg = SvgDocument.Parse(Svg);
        using var atlas = new SvgAtlas(textures);
        assets.Svg = svg;
        assets.Atlas = atlas;
        using var list = new DrawList();
        using var painter = new Painter();

        for (int frame = 0; frame < 3; ++frame)
        {
            text.NewFrame(1.0f, frame / 60.0);
            atlas.BeginFrame();
            list.Reset(R(0, 0, 320, 240));
            painter.Reset(list, PainterEnv.With(text));
            Scene(painter, assets, frame);
            painter.End();
            Console.WriteLine($"frame {frame} {list.Hash:x16}");
        }
        if (queueHash)
            QueueHash(textures, text, assets.Font);

        if (png != null)
        {
            // frame 2 again, rendered: a look at what the bindings drew
            using var device = Device.CreateHeadless(backend, HeadlessDesc.Make(320, 240), out uint target);
            using var renderer = new Renderer(device);
            renderer.Render(list, new FrameInfo(320, 240, 2 / 60.0, 1 / 60.0f), textures, target);
            byte[] rgba = device.ReadPixels(target, 320, 240);
            WritePng(png, rgba, 320, 240);
            Console.Error.WriteLine($"EsiaCheck: {png}: 320 x 240 from {device.Backend} on {device.Adapter}");
        }
        return 0;
    }

    // RGBA8 rows as a PNG (filter 0, zlib from .NET)
    private static void WritePng(string path, byte[] rgba, int width, int height)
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
        BigEndian(ihdr, 0, (uint)width);
        BigEndian(ihdr, 4, (uint)height);
        ihdr[8] = 8;   // bit depth
        ihdr[9] = 6;   // RGBA
        Chunk(f, "IHDR", ihdr);
        Chunk(f, "IDAT", raw.ToArray());
        Chunk(f, "IEND", Array.Empty<byte>());
    }

    private static void BigEndian(byte[] b, int at, uint v)
    {
        b[at] = (byte)(v >> 24);
        b[at + 1] = (byte)(v >> 16);
        b[at + 2] = (byte)(v >> 8);
        b[at + 3] = (byte)v;
    }

    private static void Chunk(Stream s, string type, byte[] data)
    {
        var head = new byte[8];
        BigEndian(head, 0, (uint)data.Length);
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
        BigEndian(tail, 0, ~crc);
        s.Write(tail);
    }
}
