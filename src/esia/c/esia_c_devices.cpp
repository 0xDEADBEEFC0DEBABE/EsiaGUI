// Esia - the C API's devices and targets (include/esia/c/esia.h): headless devices of every built-in backend and
// the host integrations of Direct3D 11 / 12, OpenGL, Vulkan and Metal.
#include "esia_c_internal.hpp"

#include "esia/rhi/backend_registry.hpp"

#if ESIA_C_HAS_D3D11
#include "esia/rhi/d3d11.hpp"
#endif
#if ESIA_C_HAS_D3D12
#include "esia/rhi/d3d12.hpp"
#endif
#if ESIA_C_HAS_OPENGL
#include "esia/rhi/opengl.hpp"
#endif
#if ESIA_C_HAS_VULKAN
#include "esia/rhi/vulkan.hpp"
#endif
#if ESIA_C_HAS_METAL
#include "esia/rhi/metal.hpp"
#endif

#include <cstring>
#include <type_traits>

using namespace esia;
using esia::c::SetError;

namespace esia::c
{
    rhi::Format ToFormat(std::int32_t format)
    {
        switch (format)
        {
        case ESIA_FORMAT_RGBA8_UNORM: return rhi::Format::RGBA8_UNORM;
        case ESIA_FORMAT_RGBA8_SRGB: return rhi::Format::RGBA8_SRGB;
        case ESIA_FORMAT_BGRA8_UNORM: return rhi::Format::BGRA8_UNORM;
        case ESIA_FORMAT_BGRA8_SRGB: return rhi::Format::BGRA8_SRGB;
        case ESIA_FORMAT_RGB10A2_UNORM: return rhi::Format::RGB10A2_UNORM;
        case ESIA_FORMAT_RGBA16_FLOAT: return rhi::Format::RGBA16_FLOAT;
        default: return rhi::Format::Unknown;
        }
    }
}

namespace
{
    esia_device* Wrap(std::unique_ptr<rhi::Device> device, const char* backend, std::string adapter = {})
    {
        auto d = std::make_unique<esia_device>();
        d->device = std::move(device);
        d->backend = backend;
        d->adapter = std::move(adapter);
        return d.release();
    }

    esia_device* NotBuilt(const char* what)
    {
        SetError(std::string(what) + ": this backend is not in this build of the library");
        return nullptr;
    }

    esia_target Target(rhi::Texture t, const char* what)
    {
        if (!t)
            SetError(std::string(what) + ": the backend refused the target");
        return t.id;
    }

    // A Vulkan handle from the API's integer: a pointer type on 64-bit platforms, uint64_t on 32-bit ones.
    template <class H>
    [[maybe_unused]] H Handle(std::uint64_t v)
    {
        if constexpr (std::is_pointer_v<H>)
            return reinterpret_cast<H>(static_cast<std::uintptr_t>(v));
        else
            return static_cast<H>(v);
    }
}

extern "C" {

ESIA_C_API const char* esia_backend_name(int32_t index)
{
    ESIA_C_GUARD_BEGIN
    rhi::RegisterBuiltinBackends();
    const auto& all = rhi::Backends();
    return index >= 0 && (std::size_t)index < all.size() ? all[(std::size_t)index].name : nullptr;
    ESIA_C_GUARD_END(nullptr)
}

ESIA_C_API void esia_headless_desc_init(esia_headless_desc* desc)
{
    if (!desc)
        return;
    *desc = {};
    desc->size = sizeof(esia_headless_desc);
    desc->width = 256;
    desc->height = 256;
    desc->format = ESIA_FORMAT_RGBA8_UNORM;
    desc->sampleable = ESIA_TRUE;
    desc->samples = 1;
}

ESIA_C_API esia_device* esia_device_create_headless(const char* backend, const esia_headless_desc* desc, esia_target* target)
{
    if (target)
        *target = 0;
    ESIA_C_GUARD_BEGIN
    esia_headless_desc d;
    esia_headless_desc_init(&d);
    if (desc && desc->size > sizeof(std::uint32_t))
        std::memcpy(reinterpret_cast<unsigned char*>(&d) + sizeof(std::uint32_t), reinterpret_cast<const unsigned char*>(desc) + sizeof(std::uint32_t),
                    (desc->size < sizeof d ? desc->size : sizeof d) - sizeof(std::uint32_t));
    rhi::RegisterBuiltinBackends();
    rhi::HeadlessDesc hd;
    hd.width = d.width;
    hd.height = d.height;
    hd.format = esia::c::ToFormat(d.format);
    hd.sampleable = d.sampleable != 0;
    hd.samples = d.samples > 0 ? d.samples : 1;
    if (hd.width <= 0 || hd.height <= 0 || hd.format == rhi::Format::Unknown)
    {
        SetError("esia_device_create_headless: an empty size or an unknown format");
        return nullptr;
    }
    // "auto" (NULL, ""): the first of the platform's preferred backends that runs on this machine
    const bool automatic = !backend || !*backend || std::strcmp(backend, "auto") == 0;
    static const char* const kPreferred[] = {
#if defined(_WIN32)
        "d3d11", "d3d12", "vulkan", "opengl", "d3d10", "d3d9",
#elif defined(__APPLE__)
        "metal", "vulkan", "opengl",
#else
        "vulkan", "opengl", "gles",
#endif
    };
    std::string tried;
    for (std::size_t i = 0; i < (automatic ? sizeof kPreferred / sizeof kPreferred[0] : 1); ++i)
    {
        const char* name = automatic ? kPreferred[i] : backend;
        const rhi::BackendInfo* info = rhi::FindBackend(name);
        if (!info || !info->createHeadless)
        {
            if (!automatic)
            {
                SetError(std::string("esia_device_create_headless: no backend '") + name + "' in this library");
                return nullptr;
            }
            continue;
        }
        std::string error;
        rhi::HeadlessDevice h = info->createHeadless(hd, error);
        if (h.device)
        {
            if (target)
                *target = h.target.id;
            return Wrap(std::move(h.device), info->name, std::move(h.adapter));
        }
        tried += std::string(tried.empty() ? "" : "; ") + name + ": " + (error.empty() ? std::string("not available") : error);
    }
    SetError("esia_device_create_headless: " + (tried.empty() ? std::string("no GPU backend in this library") : tried));
    return nullptr;
    ESIA_C_GUARD_END(nullptr)
}

ESIA_C_API esia_device* esia_device_create_d3d11(void* device, void* immediate_context, uint32_t flags)
{
#if ESIA_C_HAS_D3D11
    if (!device || !immediate_context)
    {
        SetError("esia_device_create_d3d11: no device or no immediate context");
        return nullptr;
    }
    ESIA_C_GUARD_BEGIN
    rhi::d3d11::Desc d;
    d.device = static_cast<ID3D11Device*>(device);
    d.context = static_cast<ID3D11DeviceContext*>(immediate_context);
    d.restoreHostState = (flags & ESIA_DEVICE_NO_STATE_RESTORE) == 0;
    d.ownsContext = (flags & ESIA_DEVICE_OWNS_CONTEXT) != 0;
    d.debug.debugLayer = (flags & ESIA_DEVICE_DEBUG) != 0;
    std::string error;
    std::unique_ptr<rhi::Device> dev = rhi::d3d11::CreateDevice(d, &error);
    if (!dev)
    {
        SetError("esia_device_create_d3d11: " + error);
        return nullptr;
    }
    return Wrap(std::move(dev), "d3d11");
    ESIA_C_GUARD_END(nullptr)
#else
    (void)device, (void)immediate_context, (void)flags;
    return NotBuilt("esia_device_create_d3d11");
#endif
}

ESIA_C_API esia_device* esia_device_create_d3d12(void* device, void* queue, int32_t frames_in_flight, uint32_t flags)
{
#if ESIA_C_HAS_D3D12
    if (!device)
    {
        SetError("esia_device_create_d3d12: no device");
        return nullptr;
    }
    ESIA_C_GUARD_BEGIN
    rhi::d3d12::Desc d;
    d.device = static_cast<ID3D12Device*>(device);
    d.queue = static_cast<ID3D12CommandQueue*>(queue);
    if (frames_in_flight > 0)
        d.framesInFlight = frames_in_flight;
    d.debug.debugLayer = (flags & ESIA_DEVICE_DEBUG) != 0;
    std::string error;
    std::unique_ptr<rhi::Device> dev = rhi::d3d12::CreateDevice(d, &error);
    if (!dev)
    {
        SetError("esia_device_create_d3d12: " + error);
        return nullptr;
    }
    return Wrap(std::move(dev), "d3d12");
    ESIA_C_GUARD_END(nullptr)
#else
    (void)device, (void)queue, (void)frames_in_flight, (void)flags;
    return NotBuilt("esia_device_create_d3d12");
#endif
}

ESIA_C_API esia_device* esia_device_create_opengl(void* (*get_proc_address)(const char* name), uint32_t flags)
{
#if ESIA_C_HAS_OPENGL
    ESIA_C_GUARD_BEGIN
    rhi::opengl::Desc d;
    d.es = (flags & ESIA_DEVICE_GLES) != 0;
    d.getProcAddress = get_proc_address;
    d.debug = (flags & ESIA_DEVICE_DEBUG) != 0;
    d.restoreHostState = (flags & ESIA_DEVICE_NO_STATE_RESTORE) == 0;
    std::string error;
    std::unique_ptr<rhi::Device> dev = rhi::opengl::CreateDevice(d, &error);
    if (!dev)
    {
        SetError("esia_device_create_opengl: " + error);
        return nullptr;
    }
    return Wrap(std::move(dev), d.es ? "gles" : "opengl");
    ESIA_C_GUARD_END(nullptr)
#else
    (void)get_proc_address, (void)flags;
    return NotBuilt("esia_device_create_opengl");
#endif
}

ESIA_C_API void esia_vulkan_desc_init(esia_vulkan_desc* desc)
{
    if (!desc)
        return;
    *desc = {};
    desc->size = sizeof(esia_vulkan_desc);
    desc->frames_in_flight = 2;
}

ESIA_C_API esia_device* esia_device_create_vulkan(const esia_vulkan_desc* desc)
{
#if ESIA_C_HAS_VULKAN
    if (!desc || !desc->device || !desc->physical_device || !desc->instance)
    {
        SetError("esia_device_create_vulkan: no instance, physical device or device");
        return nullptr;
    }
    ESIA_C_GUARD_BEGIN
    esia_vulkan_desc v;
    esia_vulkan_desc_init(&v);
    std::memcpy(reinterpret_cast<unsigned char*>(&v) + sizeof(std::uint32_t), reinterpret_cast<const unsigned char*>(desc) + sizeof(std::uint32_t),
                (desc->size < sizeof v ? desc->size : sizeof v) - sizeof(std::uint32_t));
    rhi::vulkan::Desc d;
    d.getInstanceProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(v.get_instance_proc_addr);
    d.instance = static_cast<VkInstance>(v.instance);
    d.physicalDevice = static_cast<VkPhysicalDevice>(v.physical_device);
    d.device = static_cast<VkDevice>(v.device);
    d.queueFamily = v.queue_family;
    d.queue = static_cast<VkQueue>(v.queue);
    if (v.api_version)
        d.apiVersion = v.api_version;
    if (v.frames_in_flight > 0)
        d.framesInFlight = v.frames_in_flight;
    d.dualSrcBlend = v.dual_src_blend != 0;
    d.dynamicRendering = v.dynamic_rendering != 0;
    d.debugUtils = v.debug_utils != 0;
    std::string error;
    std::unique_ptr<rhi::Device> dev = rhi::vulkan::CreateDevice(d, &error);
    if (!dev)
    {
        SetError("esia_device_create_vulkan: " + error);
        return nullptr;
    }
    return Wrap(std::move(dev), "vulkan");
    ESIA_C_GUARD_END(nullptr)
#else
    (void)desc;
    return NotBuilt("esia_device_create_vulkan");
#endif
}

ESIA_C_API esia_device* esia_device_create_metal(void* device, void* command_queue)
{
#if ESIA_C_HAS_METAL
    if (!device)
    {
        SetError("esia_device_create_metal: no device");
        return nullptr;
    }
    ESIA_C_GUARD_BEGIN
    rhi::metal::Desc d;
    d.device = device;
    d.commandQueue = command_queue;
    std::unique_ptr<rhi::Device> dev = rhi::metal::CreateDevice(d);
    if (!dev)
    {
        SetError("esia_device_create_metal: not a Metal device");
        return nullptr;
    }
    return Wrap(std::move(dev), "metal");
    ESIA_C_GUARD_END(nullptr)
#else
    (void)device, (void)command_queue;
    return NotBuilt("esia_device_create_metal");
#endif
}

ESIA_C_API void esia_device_destroy(esia_device* device) { delete device; }

ESIA_C_API const char* esia_device_backend(const esia_device* device) { return device ? device->backend.c_str() : ""; }

ESIA_C_API const char* esia_device_adapter(const esia_device* device) { return device ? device->adapter.c_str() : ""; }

ESIA_C_API esia_target esia_d3d11_wrap_render_target(esia_device* device, void* render_target_view)
{
#if ESIA_C_HAS_D3D11
    if (!device || !render_target_view || device->backend != "d3d11")
    {
        SetError("esia_d3d11_wrap_render_target: no Direct3D 11 device or no view");
        return 0;
    }
    ESIA_C_GUARD_BEGIN
    return Target(rhi::d3d11::WrapRenderTarget(*device->device, static_cast<ID3D11RenderTargetView*>(render_target_view)),
                  "esia_d3d11_wrap_render_target");
    ESIA_C_GUARD_END(0)
#else
    (void)device, (void)render_target_view;
    NotBuilt("esia_d3d11_wrap_render_target");
    return 0;
#endif
}

ESIA_C_API esia_target esia_d3d12_wrap_render_target(esia_device* device, void* resource, uint64_t rtv_descriptor, uint32_t dxgi_format,
                                                     uint32_t state)
{
#if ESIA_C_HAS_D3D12
    if (!device || !resource || device->backend != "d3d12")
    {
        SetError("esia_d3d12_wrap_render_target: no Direct3D 12 device or no resource");
        return 0;
    }
    ESIA_C_GUARD_BEGIN
    D3D12_CPU_DESCRIPTOR_HANDLE rtv;
    rtv.ptr = (SIZE_T)rtv_descriptor;
    return Target(rhi::d3d12::WrapRenderTarget(*device->device, static_cast<ID3D12Resource*>(resource), rtv, (DXGI_FORMAT)dxgi_format,
                                              (D3D12_RESOURCE_STATES)state),
                  "esia_d3d12_wrap_render_target");
    ESIA_C_GUARD_END(0)
#else
    (void)device, (void)resource, (void)rtv_descriptor, (void)dxgi_format, (void)state;
    NotBuilt("esia_d3d12_wrap_render_target");
    return 0;
#endif
}

ESIA_C_API esia_target esia_opengl_wrap_framebuffer(esia_device* device, uint32_t fbo, int32_t width, int32_t height, int32_t format,
                                                    uint32_t color_texture, int32_t samples)
{
#if ESIA_C_HAS_OPENGL
    if (!device || (device->backend != "opengl" && device->backend != "gles"))
    {
        SetError("esia_opengl_wrap_framebuffer: no OpenGL device");
        return 0;
    }
    ESIA_C_GUARD_BEGIN
    return Target(rhi::opengl::WrapFramebuffer(*device->device, fbo, width, height, esia::c::ToFormat(format), color_texture,
                                               samples > 0 ? samples : 1),
                  "esia_opengl_wrap_framebuffer");
    ESIA_C_GUARD_END(0)
#else
    (void)device, (void)fbo, (void)width, (void)height, (void)format, (void)color_texture, (void)samples;
    NotBuilt("esia_opengl_wrap_framebuffer");
    return 0;
#endif
}

ESIA_C_API esia_target esia_vulkan_wrap_image(esia_device* device, uint64_t image, uint64_t view, uint32_t vk_format, int32_t width,
                                              int32_t height, int32_t samples, uint32_t layout_on_entry, uint32_t layout_on_exit,
                                              uint32_t usage)
{
#if ESIA_C_HAS_VULKAN
    if (!device || !image || !view || device->backend != "vulkan")
    {
        SetError("esia_vulkan_wrap_image: no Vulkan device, image or view");
        return 0;
    }
    ESIA_C_GUARD_BEGIN
    return Target(rhi::vulkan::WrapImage(*device->device, Handle<VkImage>(image), Handle<VkImageView>(view), (VkFormat)vk_format, width,
                                         height, samples > 0 ? samples : 1, (VkImageLayout)layout_on_entry, (VkImageLayout)layout_on_exit,
                                         usage),
                  "esia_vulkan_wrap_image");
    ESIA_C_GUARD_END(0)
#else
    (void)device, (void)image, (void)view, (void)vk_format, (void)width, (void)height, (void)samples, (void)layout_on_entry,
        (void)layout_on_exit, (void)usage;
    NotBuilt("esia_vulkan_wrap_image");
    return 0;
#endif
}

ESIA_C_API esia_target esia_metal_wrap_texture(esia_device* device, void* texture)
{
#if ESIA_C_HAS_METAL
    if (!device || !texture || device->backend != "metal")
    {
        SetError("esia_metal_wrap_texture: no Metal device or no texture");
        return 0;
    }
    ESIA_C_GUARD_BEGIN
    return Target(rhi::metal::WrapTexture(*device->device, texture), "esia_metal_wrap_texture");
    ESIA_C_GUARD_END(0)
#else
    (void)device, (void)texture;
    NotBuilt("esia_metal_wrap_texture");
    return 0;
#endif
}

ESIA_C_API esia_target esia_device_create_target(esia_device* device, int32_t width, int32_t height, int32_t format, esia_bool sampleable)
{
    if (!device || width <= 0 || height <= 0)
    {
        SetError("esia_device_create_target: no device or an empty size");
        return 0;
    }
    ESIA_C_GUARD_BEGIN
    rhi::TextureDesc d;
    d.width = width;
    d.height = height;
    d.format = esia::c::ToFormat(format);
    if (d.format == rhi::Format::Unknown)
    {
        SetError("esia_device_create_target: an unknown format");
        return 0;
    }
    d.usage = rhi::TextureUsage_RenderTarget | rhi::TextureUsage_CopySrc | (sampleable ? (std::uint32_t)rhi::TextureUsage_Sampled : 0u);
    d.debugName = "esia_c target";
    return Target(device->device->CreateTexture(d), "esia_device_create_target");
    ESIA_C_GUARD_END(0)
}

ESIA_C_API void esia_device_destroy_target(esia_device* device, esia_target target)
{
    if (!device || !target)
        return;
    ESIA_C_GUARD_BEGIN
    rhi::Texture t;
    t.id = target;
    device->device->DestroyTexture(t);
    ESIA_C_GUARD_END_VOID
}

ESIA_C_API esia_bool esia_device_read_pixels(esia_device* device, esia_target target, int32_t x, int32_t y, int32_t width,
                                             int32_t height, void* rgba, size_t capacity)
{
    if (!device || !target || !rgba || width <= 0 || height <= 0)
    {
        SetError("esia_device_read_pixels: no device, target or buffer, or an empty rectangle");
        return ESIA_FALSE;
    }
    if (capacity < (size_t)width * (size_t)height * 4u)
    {
        SetError("esia_device_read_pixels: the buffer is smaller than width * height * 4 bytes");
        return ESIA_FALSE;
    }
    ESIA_C_GUARD_BEGIN
    if (!device->device->GetCaps().readback)
    {
        SetError("esia_device_read_pixels: the " + device->backend + " device cannot read back");
        return ESIA_FALSE;
    }
    rhi::Texture t;
    t.id = target;
    std::vector<std::uint8_t> pixels;
    if (!device->device->ReadPixels(t, rhi::IRect{x, y, x + width, y + height}, pixels) ||
        pixels.size() < (size_t)width * (size_t)height * 4u)
    {
        SetError("esia_device_read_pixels: the device could not read the target");
        return ESIA_FALSE;
    }
    std::memcpy(rgba, pixels.data(), (size_t)width * (size_t)height * 4u);
    return ESIA_TRUE;
    ESIA_C_GUARD_END(ESIA_FALSE)
}

} // extern "C"
