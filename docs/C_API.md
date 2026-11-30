# Esia's C API and C# bindings

`include/esia/c/esia.h` is Esia's render class - devices, the renderer, text, textures, draw lists, the Painter and SVG -
behind a C ABI (C99), for C and every language that calls C: C#, Rust, Python, Go, Zig, Java. It is one shared library
with every backend of the build, the FreeType + HarfBuzz text system and SVG inside:

| System | Library | Built by |
| --- | --- | --- |
| Windows | `esia.dll` (+ `esia.lib` to link from C) | CMake target `esia_c`, option `ESIA_C_API` |
| Linux, Android | `libesia.so` | |
| macOS | `libesia.dylib` | |

`ESIA_C_API` is on when Esia is the top-level project (off on iOS, where an app links Esia statically), so every
preset builds it next to the static libraries; only the `esia_*` functions are exported. The C# bindings are
`bindings/csharp/Esia.NET` (assembly `Esia.NET.dll`, netstandard2.1: .NET Core 3+, .NET 5+, Mono, Unity).

The draws are the C++ API's, not a copy of them: the same draw lists, byte for byte, and the same pixels
(`tests/c_api`, below).

## Conventions

* **Objects** are opaque pointers made by `esia_<object>_create*` and released by `esia_<object>_destroy`, which ignores
  `NULL`. Release an object after everything made from it: a renderer before its device, a text system before its
  texture registry.
* **Fixed-size types only**: `esia_bool` is `int32_t`, enums travel as `int32_t`, ids are `uint32_t` / `uint64_t`. Every
  struct is plain data with the platform's natural alignment, so a binding mirrors it field for field.
* **Strings** are UTF-8, a pointer and a length in bytes; a negative length reads up to the NUL. Paths too.
* **Units**: geometry in UI units, y down (one unit is one pixel at scale 1); rectangles are min / max corners
  (`esia_rect_xywh` makes one from a position and a size). Colors are straight-alpha sRGB floats. Angles are radians
  unless a name says degrees.
* **Structs that may grow** start with `size`: fill them with their `esia_<struct>_init`, which sets it and every
  default. A library newer than the caller reads only the fields the caller knew and takes the defaults for the rest,
  so an application built against an older header keeps working with a newer library.
* **Errors**: a function that fails returns `NULL` / `0` / `ESIA_FALSE` and records why, readable with
  `esia_last_error()` on the same thread. No call lets a C++ exception out.
* **Versions**: `esia_api_version()` is the library's `ESIA_API_VERSION` - `(major << 16) | minor`. A new function or
  field raises the minor part; a change that breaks callers would raise the major part.

## Threads

The C API has the C++ API's rules:

| Object | Thread |
| --- | --- |
| `esia_textures` | any; a texture created or updated shows from the next frame that renders it |
| `esia_svg` (a parsed document) | any (immutable) |
| `esia_text` | any (each thread lays out and draws with state of its own: [THREADING.md](THREADING.md)) |
| `esia_svg_atlas` | the one thread that draws SVG with it (one per drawing thread) |
| `esia_draw_list`, `esia_painter` | one thread at a time per object: several lists may be recorded on several threads at once |
| `esia_draw_queue` | any: each thread draws into lists of its own (below) |
| `esia_device`, `esia_renderer`, `esia_win32_surface` | the thread that owns the device (where the host renders) |
| `esia_last_error` | per thread |

## Drawing from any thread

One `esia_draw_queue` for every thread ([THREADING.md](THREADING.md)): any thread draws - Dear ImGui's `ImDrawList`
calls with its colors (`0xAABBGGRR`), or the whole Painter API through `esia_draw_queue_painter` - and the render thread
draws every thread's latest whole batch over its frame:

```c
esia_draw_queue_desc qd;
esia_draw_queue_desc_init(&qd);
qd.text = text;                          /* NULL: shapes only */
qd.font = font;                          /* esia_draw_queue_add_text's */
esia_draw_queue* queue = esia_draw_queue_create(&qd);

/* any thread, any time */
esia_draw_queue_add_rect_filled(queue, esia_vec2_xy(10, 10), esia_vec2_xy(200, 40), 0xDC281E1Eu, 8.0f, 0);
esia_draw_queue_add_text(queue, esia_vec2_xy(18, 18), 0xFFFFFFFFu, "Speed 120", -1);
esia_draw_queue_commit(queue);           /* optional: publishes at once (else at the thread's next burst) */

/* the render thread, every frame: its lists (any number, none too) and every thread's drawing above them */
esia_renderer_render_queue(renderer, &frame, queue, textures, target, NULL);

/* at the end: after every thread stopped drawing and the last render returned, before the text system */
esia_draw_queue_destroy(queue);
```

`esia_draw_queue_set_order` (the calling thread's place), `esia_draw_queue_discard`, `esia_draw_queue_clear`,
`esia_draw_queue_release_thread`, `esia_draw_queue_set_frame` and `max_age` take over what is automatic. The painter
`esia_draw_queue_painter` returns is the queue's: each call through it draws into the calling thread's batch, so one
handle serves every thread for as long as the queue (keep it); destroying it does nothing, resetting it is refused.

## A frame

```c
#include "esia/c/esia.h"

esia_textures* textures = esia_textures_create();
esia_text* text = esia_text_create(textures, NULL);                       /* FreeType + HarfBuzz */
esia_font body = {esia_text_add_system_font(text, "system-ui", 400, ESIA_FALSE), 15.0f};
esia_text_add_default_fallbacks(text, NULL);                              /* CJK, symbols, emoji */
esia_draw_list* list = esia_draw_list_create();
esia_painter* painter = esia_painter_create(NULL, NULL);
esia_device* device = esia_device_create_d3d11(d3dDevice, immediateContext, 0);   /* or another backend */
esia_renderer* renderer = esia_renderer_create(device);

/* every frame */
esia_text_new_frame(text, 1.0f, seconds);
esia_draw_list_reset(list, esia_rect_xywh(0, 0, width, height));
esia_painter_env env;
esia_painter_env_init(&env);
env.text = text;
esia_painter_reset(painter, list, &env);

esia_style card;
esia_style_init(&card);
esia_glass glass;
esia_glass_init(&glass);
esia_style_radius(&card, 24);
esia_style_glass(&card, &glass);
esia_style_shadow(&card, esia_rgba(0, 0, 0, 0.3f), 30, esia_vec2_xy(0, 12), 0);
esia_painter_rect(painter, esia_rect_xywh(40, 40, 320, 180), &card);
esia_painter_text(painter, esia_vec2_xy(64, 64), body, esia_rgba(1, 1, 1, 1), "Hello", -1, 0, 0, NULL);
esia_painter_reset(painter, NULL, NULL);

esia_frame frame;
esia_frame_init(&frame, &list, 1, width, height);
frame.time = seconds;
esia_renderer_render(renderer, &frame, textures, esia_d3d11_wrap_render_target(device, backBufferRtv), NULL);
```

`tests/c_api/scene.c` draws most of the Painter: every shape, paths, text with and without a material, an image, an
SVG, clips, masks, scales, a blur layer and a glow layer.

## Devices and targets

| Host | Device | Target | Every frame |
| --- | --- | --- | --- |
| none (offscreen) | `esia_device_create_headless(NULL, ...)`: the platform's best backend that runs here; or one by name, any of `esia_backend_name(i)` | its own, or `esia_device_create_target` | `esia_device_read_pixels` reads it back |
| a window (Windows) | `esia_win32_surface_create(hwnd, ...)`: a Direct3D 11 device and a flip-model swap chain | `esia_win32_surface_begin` | `esia_win32_surface_present` |
| Direct3D 11 | `esia_device_create_d3d11(device, immediateContext, flags)` | `esia_d3d11_wrap_render_target(rtv)` | the host's state is saved and put back (`ESIA_DEVICE_NO_STATE_RESTORE`, `ESIA_DEVICE_OWNS_CONTEXT` to skip it) |
| Direct3D 12 | `esia_device_create_d3d12(device, queue, framesInFlight, flags)` | `esia_d3d12_wrap_render_target(resource, rtv.ptr, format, state)` | `esia_render_params::native_context` = the command list, `host_frame`, and the fence and value the host signals after it |
| OpenGL / ES | `esia_device_create_opengl(getProcAddress, flags)` on the current context | `esia_opengl_wrap_framebuffer(fbo, ...)` | |
| Vulkan | `esia_device_create_vulkan(&desc)` | `esia_vulkan_wrap_image(image, view, ...)` | `native_context` = the command buffer (recording, outside a render pass), `host_frame` |
| Metal | `esia_device_create_metal(device, queue)` | `esia_metal_wrap_texture(texture)` | `native_context` = the command buffer |

A wrapped host target holds a reference to the host's object: `esia_device_destroy_target` it before the host resizes
or releases it (`IDXGISwapChain::ResizeBuffers`). Wrapping the same object again returns the same target. The
backends' own documents say more: `src/esia/rhi/<name>/include/esia/rhi/<name>.hpp`.

## C#

```xml
<ProjectReference Include="path/to/Esia/bindings/csharp/Esia.NET/Esia.NET.csproj" />
```

and `esia.dll` (`libesia.so`, `libesia.dylib`) next to the application or on the library search path -
`examples/csharp/HelloEsia` copies the one of an Esia build (`-p:EsiaNativeDir=<build>/bin`).

```csharp
using Esia;

using var surface = new Win32Surface(form.Handle);          // a Direct3D 11 device and swap chain for the window
using var renderer = new Renderer(surface.Device);
using var textures = new TextureRegistry();
using var text = new TextSystem(textures, "native");
var body = new Font(text.AddSystemFont("Segoe UI"), 15.5f);
text.AddDefaultFallbacks(out _);
using var list = new DrawList();
using var painter = new Painter();

// every frame
uint target = surface.Begin(new Color(0.05f, 0.05f, 0.07f), out int pw, out int ph);
float scale = Win32Surface.DpiScale(form.Handle), w = pw / scale, h = ph / scale;
text.NewFrame(scale, seconds);
list.Reset(Rect.Xywh(0, 0, w, h));
painter.Reset(list, PainterEnv.With(text, scale));
painter.Rect(Rect.Xywh(40, 40, 320, 180), Style.Default.Radius(24).Glass().Shadow(new Color(0, 0, 0, 0.3f), 30, new Vec2(0, 12)));
painter.Text(new Vec2(64, 64), body, Color.White, "Hello");
using (painter.BlurLayer(radius: 4))
    painter.Circle(new Vec2(300, 120), 20, Style.Default.Fill(Color.Hex(0x0A84FF)));
painter.End();
renderer.Render(list, new FrameInfo(w, h, seconds, dt, scale), textures, target);
surface.Present(vsync: true);
```

* **The same names as C++**: `Style.Default.Radius(18).Fill(...).Glass(...)`, `Paint.Linear(...)`, `GlassMaterial.Default`,
  `painter.Polyline(points, ...)` with spans. Push / pop pairs are also scopes: `using (painter.Clip(r))`,
  `painter.Mask`, `painter.Scale`, `painter.BlurLayer`, `painter.GlowLayer`, `painter.EdgeFade`.
* **No marshaling work**: every struct is blittable and passes as it is; strings become UTF-8 on the stack (a pooled
  array past 512 bytes), and `painter.Text(pos, font, color, "label"u8)` takes UTF-8 directly. `Style` is a 352-byte
  struct: keep the ones a frame uses in fields rather than building them per shape in hot loops.
* **Dispose, no finalizers**: a device, a renderer and a window surface must go on the thread that owns the device, a
  text system on the thread that draws text - never on the finalizer's thread. Dispose them in reverse order of
  creation (`using`), the renderer before the surface (the surface owns its device).
* **Host devices**: `Device.CreateD3D11(device.NativePointer, context.NativePointer)` from Vortice.Windows, SharpDX or
  Silk.NET; `Device.CreateD3D12`, `CreateOpenGL`, `CreateVulkan`, `CreateMetal` as in C.
* Errors throw `EsiaException` with the library's message; `Library.ApiVersion` is the native library's C API version
  (`Library.BindingsApiVersion`: the one the bindings were written for).
* `DrawQueue`: drawing from any thread (`queue.AddText(pos, DrawQueue.Col32(255, 255, 255), "...")`,
  `queue.Paint()`), `Renderer.Render(queue, frame, textures, target)` on the render thread.

`examples/csharp/HelloEsia` is a WinForms window drawn every frame through `Win32Surface`: glass over moving light, a
live chart, a progress ring, buttons that light up under the mouse (`--screenshot <png>` writes its back buffer).

## Tests

* `esia_c_api_tests` (`tests/c_api/test_c_api.cpp`): the scene of `tests/c_api/scene.c` (C99, through the shared
  library) and the same scene through the C++ Painter (Esia's static libraries in the test) give the same draw lists
  byte for byte on three frames (`DrawList::ContentHash`). Also: errors and `NULL` handles, structs from an older
  header (a shorter `size`), the automatic backend.
* `esia_c_api_render_<backend>`: the same pixels, rendered through the C API and through the C++ API on that backend's
  headless device and read back (one test per backend, so that CI leaves out what a runner cannot run; the test
  executable without `ESIA_C_API_BACKEND` compares every backend the machine runs).
  The same test runs `CApi.RendersAsCppDrawQueue`: two threads through the C API's queue and two through
  `esia::DrawQueue` (scene.c's `esia_c_test_queue`), the same pixels.
* `esia_c_api_hashes` (`tests/c_api/hashes.c`): a C program on the library printing the scene's hashes (`--queue`: and
  the pixel hash of the queue's drawing, rendered on the platform's best device).
* `esia_csharp_check` (CMake option `ESIA_DOTNET_TESTS`, needs the dotnet SDK): `tests/csharp/EsiaCheck` draws the scene
  and the queue's drawing through the C# bindings and must print the same lines - every struct, enum and call of the
  bindings reaches the library as the C scene's do.

Change `scene.c`, `CppScene` / `QueueDrawingCpp` in `test_c_api.cpp` and `tests/csharp/EsiaCheck/Program.cs`
together.

## Not yet

* The UI core (`esia::Context`: windows, ids, input, layout) and EsiaGUI's widgets: the C API is the render class.
* A NuGet package with the native libraries of every platform (the bindings are a project to reference for now).
* HDR and the D3D12 swap chain in `esia_win32_surface` (a host can do both with its own device today).
