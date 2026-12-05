# Drawing from any thread

Any thread can draw with Esia - shapes, text, glass, glows, SVG - and the thread that renders draws it in its next
frame. A simulation thread reads its own state and draws labels and markers for it; worker tasks draw their part of a
scene; a render hook draws text of its own. Nothing else has to be set up:

```cpp
esia::DrawQueue g_draw({&text, font});                      // one object for every thread

// any thread, any time
g_draw.AddRectFilled({10, 10}, {200, 40}, esia::Col32(30, 30, 40, 220), 8.0f);   // IM_COL32 colors
g_draw.AddText({18, 18}, esia::Col32(255, 255, 255), "Speed 120");
g_draw.Paint().Rect(r, esia::Style().Radius(12).Glass(glass));   // the whole Painter API too

// the render thread, every frame
esia::DrawData dd = ctx.GetDrawData();                      // or a DrawData of its own (no lists: fine)
g_draw.Compose(dd);                                         // every thread's latest drawing, above dd's lists
renderer.Render(dd, &textures, target);
```

The same from C (`esia_draw_queue_*`, `esia_renderer_render_queue`) and C# (`DrawQueue`, `Renderer.Render(queue, ...)`):
[C_API.md](C_API.md).

## 1. What happens by itself

| | By itself | To take it over |
| --- | --- | --- |
| A thread's batch | begins with its first call | `Commit()` publishes it at once - the lowest latency: call it where a tick's drawing ends. From then on that thread's batches end only at its commits (a `Commit()` before the thread draws only sets that) |
| Publishing | when the thread's next burst of drawing begins after a pause - a quarter of the thread's tick, measured from the end of its last call. The queue learns the thread's rhythm (the median of its last ticks: one long tick, a hitch, does not change it): a thread that draws every tick shows each tick's drawing from its next tick on. A guess: a thread stalled longer than that in the middle of its drawing (a busy machine) publishes that tick in two parts, and one whose pause comes much shorter than its rhythm joins two ticks; one that has not paused for a quarter of a second publishes what it drew and learns its rhythm again | `Commit()` - exact: a tick is never split. A thread that draws only once, or now and then, commits, or its last drawing waits for its next; `Discard()` drops the batch being drawn; `Clear()` takes the thread's drawing down |
| What is drawn | each thread's latest *whole* batch, never half of one, until a newer one comes: a thread that stops drawing leaves its last drawing up | `DrawQueueDesc::maxAge`: drawing older than that is not drawn; `Clear()` |
| The render thread's own drawing | drawn in the same frame (Dear ImGui's background-list case) | - |
| Order between threads | the order they first drew in | `SetOrder(n)` (ascending; the default 0, then first come) |
| Above or below the frame's lists | above | `Compose(dd, DrawQueue::Place::Below)` |
| Size, pixel density, clock | the DrawData that `Compose` composes into (before the first one: no bounds, one pixel per unit) | `SetFrame(frame)` |
| Threads that end | dropped (at most a second later), their pins and per-thread text state reclaimed | `ReleaseThread()` drops the calling one at once; `TextSystem::ReleaseThread()` frees its text state |

`AddLine`, `AddRect`, `AddRectFilled`, `AddCircle`, `AddCircleFilled`, `AddTriangle`, `AddTriangleFilled`,
`AddPolyline` and `AddText` are Dear ImGui's `ImDrawList` calls with the same arguments and colors (`0xAABBGGRR`,
`IM_COL32`; `esia::Col32`). `segments` is ignored: Esia's shapes are exact. `Paint()` is a `Painter` over the calling
thread's list, valid until its batch is published; `List()` is the list itself.

## 2. Rules

* **One `DrawQueue` for every thread**: each thread draws into lists of its own, never another's, so threads never wait
  on each other while they draw. A thread may draw into several queues too (overlays of their own): each list keeps
  what it draws from, and the thread gets one batch a burst, not one per queue.
* **The render thread** calls `Compose` before every `Render` that should show the threads' drawing, in the order
  Compose, Render, Compose ... The lists `Compose` adds stay valid until the next `Compose`.
* **Lifetime**: destroy the queue after every thread stopped drawing through it and the last `Render` using its lists
  returned, and before the text system it draws text with.
* **Text** from any thread needs the FreeType text system (`text::CreateFreeTypeTextSystem`). Other `TextSystem`
  implementations belong to one thread.
* **SVG**: one `svg::Atlas` per drawing thread, its `BeginFrame` once per tick of that thread. `svg::Document` is
  immutable and shared.
* **A `Painter` that draws text belongs to the batch it was created in** (or its thread's later `NewFrame`s). A queue's
  `Paint()` is. A program that hands lists between threads by hand (below) creates its painters after
  `BeginThreadBatch`.

Programs that hand lists between threads themselves use `BeginThreadBatch` / `EndThreadBatch` (`esia/core/lease.hpp`)
around a thread's drawing: `EndThreadBatch` returns a `Lease`, released by whoever rendered the lists (after the
`Render` returned).

## 3. How it works

### 3.1 Text: per-thread state over shared fonts and pages

`CreateFreeTypeTextSystem` returns a dispatcher (`ThreadedTextSystem`) over:

* **`SharedText`**: FreeType, the faces (an append-only list: a `FontId` stays valid, nothing moves), the files, the
  fallbacks, the rendering asked for, and the three glyph atlases (grayscale or sub-pixel, color, distance fields).
  FreeType is entered under one recursive lock - only on glyph misses, font loads and bitmap-font layouts.
* **a `FreeTypeTextSystem` per thread**: layouts with their placed quads, the smooth-motion history, the draw memo, front
  caches of the atlases, HarfBuzz buffers and scratch. A thread gets one at its first call, found again through a few
  thread-local entries (one compare); a `Painter` finds it once, at its creation (`TextSystem::ThreadSystem`). The slot
  of a thread that ended goes to the next new thread.

Each thread sees exactly the calls a single thread would have made, in the same order, so it lays out and draws
exactly what one thread draws (`Threads.TextFromManyThreadsDrawsAsOneThread`: four threads, the pixels of one).

A rendering change (`SetRendering`) is taken by each thread at its next batch start, the first one applying it to the
library and the atlases. A thread behind it until then rasterizes what it adds to the shared atlases with the rendering
they hold, not its own - a key never keeps an old rendering's glyph for everyone
(`Threads.AThreadBehindTheRenderingRasterizesTheNewOne`) - and a change taken after a newer one was applied never
replaces it (each carries its serial).

### 3.2 Glyph pages: generations and pins

A glyph atlas's pages filled from empty are a *generation*. With one thread an atlas starts over in place when it is
full - the next frame rewinds its pages - which is safe only because the frame that drew from them was rendered first.
With threads a list drawn on one thread may be rendered on another later, so:

* A lookup made inside a thread's *batch* **pins** the generation it returns slots from; so does the batch start for the
  generations whose placed glyphs a thread draws again without a lookup.
* A start-over finds the current generation pinned or not. Not pinned - always the case with one thread - it rewinds in
  place exactly as before. Pinned, it is **frozen** (nothing goes in any more) and a new generation starts on new pages;
  the frozen one goes with its last pin.
* A batch ends at its thread's next batch start (`NewFrame`: the frame contract, the lists it drew were rendered) and
  its pins are released - or it is handed over (`EndThreadBatch`) and its pins go with the lists as a `Lease`, released
  after the `Render` that drew them last.
* A list drawn beside others on its thread - a queue's list, next to the render thread's own frame or another queue's
  list - has pins of its own, a `PinCollector`: opened with the list, it takes a pin of everything the thread's batch
  holds and of everything the thread pins until the list is published, and goes with the list as its `Lease`. A list
  that stays up keeps its pages whatever begins or ends its thread's batch meanwhile (the render thread's next frames,
  another queue's bursts).
* **No lock in a steady frame**: a thread's pins of current generations stay from one of its batches to the next while
  nothing starts the atlas over (`PinOwner::KeepPin`); a start-over pending at a batch start releases them first, so
  with one thread it still happens in place.
* A thread that ends with its batch open leaks nothing: its pins are released by the next batch start on any thread
  once it has ended (Windows: a handle of the thread; elsewhere a pthread key, deleted when the library goes).

### 3.3 DrawQueue: a triple buffer per thread

Each drawing thread has three lists: being drawn, published (not taken yet), and taken by the render thread (drawn every
frame until a newer one is taken). Publishing swaps the first two, `Compose` the last two, each under the thread's own
small lock - twice a frame at most, uncontended. A list's lease (its `PinCollector`'s pins) goes with it and is
released by the `Compose` after the last `Render` that drew it.

A thread that draws through queues only gets its batches - its text system's `NewFrame`, with the queue's density and
clock - from them: one a burst, begun where the first of its lists opens since the last (several queues: still one). A
thread with frames of its own (the render thread) draws in those. Each thread finds its producer in a queue through a
few thread-local entries, and by its thread token beyond them (a thread drawing into more than four queues).

## 4. Cost and verification

* **One thread costs what it did**: rcbench (`labels`, `movinglabels`, `text`, `widgets` and the other text-heavy
  scenes; 7 alternated rounds of 600 frames, Direct3D 11) within the spread of the runs of the build without threads.
* **The same pixels**: the 45 conformance scenes, 3 frames each, byte for byte the same as before on Direct3D 9, 10, 11,
  12, OpenGL, OpenGL ES and Vulkan.
* `esia_thread_tests` (`tests/threads`): atlas start-overs with and without pins, kept pins, pins of threads that ended,
  generations that outlive their atlas, pin collectors (and one closed from another thread), four threads drawing text
  (the pixels of one), the queue handing over whole batches only while three threads draw (two committing, one by its
  pauses), text stress while the atlas starts over every few frames, one thread drawing into six queues, lists that
  stay up while the atlas starts over again and again (the render thread's own drawing; a label in a second queue on
  one thread): the same pixels.
* Randomized stress (`tests/threads/test_thread_stress.cpp`; `ESIA_STRESS_SECONDS` each, 1 by default, and
  `ESIA_STRESS_SEED`): a small atlas hammered by threads that keep, end and hand over batches and open pin collectors
  while it starts over and changes kind - every glyph a lease or a collector holds checked, texel by texel, against a
  copy of every upload; threads that come and go by the ten thousand; the text system's every call from many threads
  while the rendering, the fonts and the fallbacks change; the queue under producers of every kind (committing,
  automatic, discarding, clearing, releasing themselves, reordering, drawing into eight queues, ending mid-batch); SVG
  from every thread; a queue destroyed while its threads run on; five lists that stay up, rendered alone again and
  again while all of that goes on - their pixels never change.
* `esia_c_api_render_<backend>`: two threads through the C API's queue and two through `esia::DrawQueue`, the same
  pixels on every backend; `CApi.QueuePainterServesEveryThread`: one queue painter handle for every thread and batch;
  `esia_csharp_check`: the C# bindings' queue against C.
* The Threads workflow (`.github/workflows/threads.yml`): these tests under ThreadSanitizer, and under AddressSanitizer
  + UBSan, on Linux, for pull requests that touch the engine and by hand. Mesa's software drivers (lavapipe, llvmpipe)
  and the LLVM they compile shaders with are not built with them, and their worker threads hand work over through
  futexes ThreadSanitizer does not see: reports with a frame in them are suppressed (`tests/esia_test.cpp`). Locally also pinned to one CPU (`taskset -c 0`:
  preemption anywhere) and three instances at once - the two ways that found a race the plain runs did not.

## 5. Not done

* **Frames in flight for the `Context`** (the UI thread building frame N + 1 while the render thread renders N): the
  `Context` stays on one thread; a queue covers drawing from the others.
* **One worker pool** for distance fields and large SVG drawings (the field maker keeps its own workers).
* **Several threads appending to one list**: not a goal - one list per thread, composed in a fixed order, does the same
  without a lock per call and without shapes trading places between frames.
