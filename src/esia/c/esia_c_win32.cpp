// Esia - the C API's Win32 window surface (include/esia/c/esia.h): a Direct3D 11 device on the high-performance (or
// power-saving) adapter and a flip-model swap chain for a window - buffers that are render targets and shader inputs
// (glass reads the back buffer without a copy), a frame latency of one with its waitable object, tearing when the
// display path allows it and vsync is off. Elsewhere than Windows every function fails.
#include "esia_c_internal.hpp"

#if defined(_WIN32) && ESIA_C_HAS_D3D11
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_6.h>

#include "esia/rhi/d3d11.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace
{
    template <class T>
    void Release(T*& p)
    {
        if (p)
        {
            p->Release();
            p = nullptr;
        }
    }

    std::string Hr(const char* what, HRESULT hr)
    {
        char buf[96];
        std::snprintf(buf, sizeof buf, "%s failed (HRESULT 0x%08lX)", what, (unsigned long)hr);
        return buf;
    }
}

struct esia_win32_surface
{
    HWND hwnd = nullptr;
    IDXGIFactory2* factory = nullptr;
    ID3D11Device* d3d = nullptr;
    ID3D11DeviceContext* context = nullptr;
    IDXGISwapChain1* swap = nullptr;
    ID3D11RenderTargetView* rtv = nullptr;
    HANDLE frameReady = nullptr;   // the frame latency waitable object (null: not waited for)
    int missedWaits = 0;           // waits in a row that ended at the time limit with the window on the screen
    UINT swapFlags = 0;
    bool tearing = false;
    int width = 0, height = 0;
    esia_target target = 0;
    esia_device* device = nullptr;   // owned

    ~esia_win32_surface()
    {
        ReleaseTarget();
        delete device;   // before the D3D objects it refers to
        if (frameReady)
            CloseHandle(frameReady);
        Release(swap);
        Release(context);
        Release(d3d);
        Release(factory);
    }

    void ReleaseTarget()
    {
        if (target && device)
            device->device->DestroyTexture(esia::rhi::Texture{target});
        target = 0;
        Release(rtv);
    }

    bool MakeView(std::string& error)
    {
        ID3D11Texture2D* buffer = nullptr;
        HRESULT hr = swap->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&buffer));
        if (FAILED(hr))
        {
            error = Hr("IDXGISwapChain::GetBuffer", hr);
            return false;
        }
        hr = d3d->CreateRenderTargetView(buffer, nullptr, &rtv);
        buffer->Release();
        if (FAILED(hr))
        {
            error = Hr("ID3D11Device::CreateRenderTargetView", hr);
            return false;
        }
        return true;
    }
};

extern "C" {

ESIA_C_API void esia_win32_surface_desc_init(esia_win32_surface_desc* desc)
{
    if (!desc)
        return;
    *desc = {};
    desc->size = sizeof(esia_win32_surface_desc);
}

ESIA_C_API esia_win32_surface* esia_win32_surface_create(void* hwnd, const esia_win32_surface_desc* desc)
{
    using esia::c::SetError;
    if (!hwnd || !IsWindow(static_cast<HWND>(hwnd)))
    {
        SetError("esia_win32_surface_create: not a window");
        return nullptr;
    }
    ESIA_C_GUARD_BEGIN
    esia_win32_surface_desc d;
    esia_win32_surface_desc_init(&d);
    if (desc && desc->size > sizeof(std::uint32_t))
        std::memcpy(reinterpret_cast<unsigned char*>(&d) + sizeof(std::uint32_t), reinterpret_cast<const unsigned char*>(desc) + sizeof(std::uint32_t),
                    (desc->size < sizeof d ? desc->size : sizeof d) - sizeof(std::uint32_t));

    auto s = std::make_unique<esia_win32_surface>();
    s->hwnd = static_cast<HWND>(hwnd);
    HRESULT hr = CreateDXGIFactory1(__uuidof(IDXGIFactory2), reinterpret_cast<void**>(&s->factory));
    if (FAILED(hr))
    {
        SetError(Hr("esia_win32_surface_create: CreateDXGIFactory1", hr));
        return nullptr;
    }
    // the adapter: by GPU preference where DXGI 1.6 has it, else the first one
    IDXGIAdapter1* adapter = nullptr;
    IDXGIFactory6* f6 = nullptr;
    if (SUCCEEDED(s->factory->QueryInterface(__uuidof(IDXGIFactory6), reinterpret_cast<void**>(&f6))))
    {
        f6->EnumAdapterByGpuPreference(0, d.low_power ? DXGI_GPU_PREFERENCE_MINIMUM_POWER : DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                                       __uuidof(IDXGIAdapter1), reinterpret_cast<void**>(&adapter));
        BOOL tearing = FALSE;
        if (SUCCEEDED(f6->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearing, sizeof tearing)))
            s->tearing = tearing != FALSE;
        f6->Release();
    }
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    if (d.debug)
        flags |= D3D11_CREATE_DEVICE_DEBUG;
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
    hr = D3D11CreateDevice(adapter, adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels, 2, D3D11_SDK_VERSION,
                           &s->d3d, nullptr, &s->context);
    if (FAILED(hr) && d.debug)   // no Graphics Tools: without the layer
        hr = D3D11CreateDevice(adapter, adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE, nullptr, flags & ~D3D11_CREATE_DEVICE_DEBUG,
                               levels, 2, D3D11_SDK_VERSION, &s->d3d, nullptr, &s->context);
    std::string adapterName;
    if (adapter)
    {
        DXGI_ADAPTER_DESC1 ad;
        if (SUCCEEDED(adapter->GetDesc1(&ad)))
        {
            char name[256];
            const int n = WideCharToMultiByte(CP_UTF8, 0, ad.Description, -1, name, sizeof name, nullptr, nullptr);
            if (n > 0)
                adapterName.assign(name, (std::size_t)n - 1);
        }
        adapter->Release();
    }
    if (FAILED(hr))
    {
        SetError(Hr("esia_win32_surface_create: D3D11CreateDevice", hr));
        return nullptr;
    }

    RECT rc{};
    GetClientRect(s->hwnd, &rc);
    s->width = (std::max)(1, (int)(rc.right - rc.left));
    s->height = (std::max)(1, (int)(rc.bottom - rc.top));
    DXGI_SWAP_CHAIN_DESC1 sd{};
    sd.Width = (UINT)s->width;
    sd.Height = (UINT)s->height;
    sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT | DXGI_USAGE_SHADER_INPUT;
    sd.BufferCount = 2;
    sd.Scaling = DXGI_SCALING_NONE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    sd.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT | (s->tearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0u);
    s->swapFlags = sd.Flags;
    hr = s->factory->CreateSwapChainForHwnd(s->d3d, s->hwnd, &sd, nullptr, nullptr, &s->swap);
    if (FAILED(hr))   // Windows before 8.1: no waitable object
    {
        sd.Flags &= ~(UINT)DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
        s->swapFlags = sd.Flags;
        hr = s->factory->CreateSwapChainForHwnd(s->d3d, s->hwnd, &sd, nullptr, nullptr, &s->swap);
    }
    if (FAILED(hr))
    {
        SetError(Hr("esia_win32_surface_create: CreateSwapChainForHwnd", hr));
        return nullptr;
    }
    s->factory->MakeWindowAssociation(s->hwnd, DXGI_MWA_NO_ALT_ENTER);
    if (s->swapFlags & DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT)
    {
        IDXGISwapChain2* s2 = nullptr;
        if (SUCCEEDED(s->swap->QueryInterface(__uuidof(IDXGISwapChain2), reinterpret_cast<void**>(&s2))))
        {
            s2->SetMaximumFrameLatency(1);
            s->frameReady = s2->GetFrameLatencyWaitableObject();
            s2->Release();
        }
    }
    std::string error;
    if (!s->MakeView(error))
    {
        SetError("esia_win32_surface_create: " + error);
        return nullptr;
    }

    esia::rhi::d3d11::Desc dd;
    dd.device = s->d3d;
    dd.context = s->context;
    dd.ownsContext = true;   // the surface's own context: nothing to save or put back
    dd.debug.debugLayer = d.debug != 0;
    std::unique_ptr<esia::rhi::Device> dev = esia::rhi::d3d11::CreateDevice(dd, &error);
    if (!dev)
    {
        SetError("esia_win32_surface_create: " + error);
        return nullptr;
    }
    s->device = new esia_device();
    s->device->device = std::move(dev);
    s->device->backend = "d3d11";
    s->device->adapter = std::move(adapterName);
    return s.release();
    ESIA_C_GUARD_END(nullptr)
}

ESIA_C_API void esia_win32_surface_destroy(esia_win32_surface* surface) { delete surface; }

ESIA_C_API esia_device* esia_win32_surface_device(esia_win32_surface* surface) { return surface ? surface->device : nullptr; }

ESIA_C_API esia_target esia_win32_surface_begin(esia_win32_surface* surface, const esia_color* clear, int32_t* width, int32_t* height)
{
    using esia::c::SetError;
    if (width)
        *width = 0;
    if (height)
        *height = 0;
    if (!surface)
        return 0;
    ESIA_C_GUARD_BEGIN
    esia_win32_surface& s = *surface;
    RECT rc{};
    GetClientRect(s.hwnd, &rc);
    const int w = (int)(rc.right - rc.left), h = (int)(rc.bottom - rc.top);
    if (w <= 0 || h <= 0 || IsIconic(s.hwnd))
        return 0;
    if (w != s.width || h != s.height || !s.rtv)
    {
        s.ReleaseTarget();   // every reference to the buffers goes before ResizeBuffers
        const HRESULT hr = s.swap->ResizeBuffers(0, (UINT)w, (UINT)h, DXGI_FORMAT_UNKNOWN, s.swapFlags);
        if (FAILED(hr))
        {
            SetError(Hr("esia_win32_surface_begin: IDXGISwapChain::ResizeBuffers", hr));
            return 0;
        }
        s.width = w;
        s.height = h;
        std::string error;
        if (!s.MakeView(error))
        {
            SetError("esia_win32_surface_begin: " + error);
            return 0;
        }
    }
    if (s.frameReady)
    {
        // a quarter of a second at most: a window the compositor holds back (minimized, hidden, on a monitor going to
        // sleep) must not stop the caller's loop. Where the object is never signalled (one frame a second was
        // reported on a GeForce 9600 GT with its last driver under Windows 10 and in a VMware guest), three such waits in
        // a row with the window on the screen and it is not waited for again - the GPU waits for the buffer instead.
        if (WaitForSingleObjectEx(s.frameReady, 250, TRUE) != WAIT_TIMEOUT)
            s.missedWaits = 0;
        else if (!IsIconic(s.hwnd) && IsWindowVisible(s.hwnd) && ++s.missedWaits >= 3)
        {
            CloseHandle(s.frameReady);
            s.frameReady = nullptr;
        }
    }
    if (clear)
    {
        const float c[4] = {clear->r, clear->g, clear->b, clear->a};
        s.context->ClearRenderTargetView(s.rtv, c);
    }
    if (!s.target)
    {
        s.target = esia::rhi::d3d11::WrapRenderTarget(*s.device->device, s.rtv).id;
        if (!s.target)
        {
            SetError("esia_win32_surface_begin: the back buffer cannot be a target");
            return 0;
        }
    }
    if (width)
        *width = w;
    if (height)
        *height = h;
    return s.target;
    ESIA_C_GUARD_END(0)
}

ESIA_C_API esia_bool esia_win32_surface_present(esia_win32_surface* surface, esia_bool vsync)
{
    if (!surface || !surface->swap)
        return ESIA_FALSE;
    const UINT flags = (!vsync && surface->tearing) ? DXGI_PRESENT_ALLOW_TEARING : 0u;
    const HRESULT hr = surface->swap->Present(vsync ? 1u : 0u, flags);
    if (FAILED(hr))
    {
        esia::c::SetError(Hr("esia_win32_surface_present: IDXGISwapChain::Present", hr));
        return ESIA_FALSE;
    }
    return ESIA_TRUE;
}

ESIA_C_API float esia_win32_dpi_scale(void* hwnd)
{
    // GetDpiForWindow: Windows 10 1607 and later (looked up, so that the library still loads before)
    using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
    static const GetDpiForWindowFn getDpi = reinterpret_cast<GetDpiForWindowFn>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow")));
    if (!hwnd || !getDpi)
        return 1.0f;
    const UINT dpi = getDpi(static_cast<HWND>(hwnd));
    return dpi ? (float)dpi / 96.0f : 1.0f;
}

} // extern "C"

#else // not Windows, or no Direct3D 11 in this build

extern "C" {

ESIA_C_API void esia_win32_surface_desc_init(esia_win32_surface_desc* desc)
{
    if (desc)
    {
        *desc = {};
        desc->size = sizeof(esia_win32_surface_desc);
    }
}

ESIA_C_API esia_win32_surface* esia_win32_surface_create(void* hwnd, const esia_win32_surface_desc* desc)
{
    (void)hwnd, (void)desc;
    esia::c::SetError("esia_win32_surface_create: Windows with the Direct3D 11 backend only");
    return nullptr;
}

ESIA_C_API void esia_win32_surface_destroy(esia_win32_surface* surface) { (void)surface; }
ESIA_C_API esia_device* esia_win32_surface_device(esia_win32_surface* surface)
{
    (void)surface;
    return nullptr;
}
ESIA_C_API esia_target esia_win32_surface_begin(esia_win32_surface* surface, const esia_color* clear, int32_t* width, int32_t* height)
{
    (void)surface, (void)clear;
    if (width)
        *width = 0;
    if (height)
        *height = 0;
    return 0;
}
ESIA_C_API esia_bool esia_win32_surface_present(esia_win32_surface* surface, esia_bool vsync)
{
    (void)surface, (void)vsync;
    return ESIA_FALSE;
}
ESIA_C_API float esia_win32_dpi_scale(void* hwnd)
{
    (void)hwnd;
    return 1.0f;
}

} // extern "C"

#endif
