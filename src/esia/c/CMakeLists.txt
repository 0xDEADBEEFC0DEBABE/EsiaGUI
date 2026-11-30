# esia_c: the C API (include/esia/c/esia.h) as one shared library - esia.dll / libesia.so / libesia.dylib - with the
# renderer, every backend of the build, the FreeType text system and SVG inside it: what C, C# (bindings/csharp) and
# other languages load. Only the esia_* functions are exported.
add_library(esia_c SHARED esia_c.cpp esia_c_devices.cpp esia_c_queue.cpp esia_c_win32.cpp esia_c_internal.hpp ${ESIA_ROOT}/include/esia/c/esia.h)
set_target_properties(esia_c PROPERTIES
    OUTPUT_NAME esia
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON)
target_include_directories(esia_c PUBLIC ${ESIA_ROOT}/include)
target_link_libraries(esia_c PRIVATE esia_render esia_text esia_svg esia_backends)
if(TARGET esia_text_ft)
    target_link_libraries(esia_c PRIVATE esia_text_ft)
endif()
target_compile_definitions(esia_c PRIVATE
    ESIA_C_BUILD
    ESIA_C_VERSION_STRING="${Esia_VERSION}"
    ESIA_C_HAS_FREETYPE=$<TARGET_EXISTS:esia_text_ft>
    ESIA_C_HAS_D3D11=$<TARGET_EXISTS:esia_rhi_d3d11>
    ESIA_C_HAS_D3D12=$<TARGET_EXISTS:esia_rhi_d3d12>
    ESIA_C_HAS_OPENGL=$<TARGET_EXISTS:esia_rhi_opengl>
    ESIA_C_HAS_VULKAN=$<TARGET_EXISTS:esia_rhi_vulkan>
    ESIA_C_HAS_METAL=$<AND:$<BOOL:${APPLE}>,$<TARGET_EXISTS:esia_rhi_metal>>)
if(WIN32)
    target_link_libraries(esia_c PRIVATE d3d11 dxgi)   # the window surface (esia_c_win32.cpp)
elseif(APPLE)
    target_link_options(esia_c PRIVATE "LINKER:-exported_symbol,_esia_*")
else()
    # the static libraries' symbols stay inside: a program that links Esia's C++ libraries too keeps its own copy
    target_link_options(esia_c PRIVATE "LINKER:--exclude-libs,ALL")
endif()
esia_target_defaults(esia_c)
add_library(esia::c ALIAS esia_c)

# A shared library takes position-independent code from every static library linked into it.
get_property(_esia_c_backends GLOBAL PROPERTY ESIA_BACKEND_TARGETS)
foreach(_t esia_core esia_rhi esia_shaders esia_render esia_text esia_text_ft esia_svg esia_backends esia_rhi_d3d_common
           esia_rhi_metal_core esia_freetype esia_harfbuzz ${_esia_c_backends})
    if(TARGET ${_t})
        get_target_property(_type ${_t} TYPE)
        if(_type STREQUAL "STATIC_LIBRARY")
            set_property(TARGET ${_t} PROPERTY POSITION_INDEPENDENT_CODE ON)
        endif()
    endif()
endforeach()
