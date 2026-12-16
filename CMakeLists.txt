# ac6recomp - ReXGlue Recompiled Project
#
# This file is yours to edit. 'rexglue migrate' will NOT overwrite it.
# SDK boilerplate lives in generated/rexglue.cmake.

cmake_minimum_required(VERSION 3.25)
project(ac6recomp LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Compilación libre con llvm-mingw (clang + libc++ + mingw-w64, sin bibliotecas de Microsoft). Solo se activa
# con MINGW: la compilación normal (clang con las bibliotecas de MSVC) no cambia.
if(MINGW)
    set(_ac6_compat "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/rexglue-sdk/include/rex/mingw_compat.h")
    add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include \"${_ac6_compat}\">")
    # clang-cl busca los #include "..." también junto a los archivos que incluyen; en modo GNU, no.
    include_directories(AFTER "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/rexglue-sdk/src/core"
                              "${CMAKE_CURRENT_SOURCE_DIR}/cmake/mingw/include")
    add_compile_definitions(_WIN32_WINNT=0x0A00 WINVER=0x0A00 NTDDI_VERSION=0x0A000000)
    # Bibliotecas precompiladas con MSVC (DLSS, FidelityFX) nombran msvcprt y OLDNAMES: se les dan vacías
    # (lo que usan de ellas está en src/mingw/ac6_msvc_runtime.cpp, que se enlaza en rexglue y en Garuda).
    set(_ac6_stub "${CMAKE_CURRENT_BINARY_DIR}/mingw-stub")
    foreach(_n msvcprt OLDNAMES)
        if(NOT EXISTS "${_ac6_stub}/lib${_n}.a")
            file(MAKE_DIRECTORY "${_ac6_stub}")
            execute_process(COMMAND "${CMAKE_AR}" rc "${_ac6_stub}/lib${_n}.a")
        endif()
    endforeach()
    link_directories("${_ac6_stub}")
    add_library(ac6_msvc_runtime STATIC src/mingw/ac6_msvc_runtime.cpp)
endif()

include(CheckIPOSupported)
check_ipo_supported(RESULT AC6RECOMP_IPO_SUPPORTED OUTPUT AC6RECOMP_IPO_ERROR)

# Keep reconfigure passes pinned to the vendored SDK when the cache is empty.
if(NOT DEFINED REXSDK_DIR OR REXSDK_DIR STREQUAL "")
    set(_ac6_vendored_rexsdk "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/rexglue-sdk")
    if(EXISTS "${_ac6_vendored_rexsdk}/CMakeLists.txt")
        set(REXSDK_DIR "${_ac6_vendored_rexsdk}" CACHE PATH "Path to rexglue-sdk source tree" FORCE)
    endif()
endif()

if(WIN32)
    set(REXGLUE_ICON_PATH "${CMAKE_CURRENT_SOURCE_DIR}/packaging/ac6/garuda.ico")
endif()

# SDK de DLSS y XeSS: carpeta «sdk» junto a Source o en «paquete» (opcionales).
foreach(dir "${CMAKE_CURRENT_SOURCE_DIR}/../sdk" "${CMAKE_CURRENT_SOURCE_DIR}/../paquete/sdk")
    if(WIN32 AND NOT AC6_UPSCALER_SDK_DIR AND EXISTS "${dir}")
        get_filename_component(AC6_UPSCALER_SDK_DIR "${dir}" ABSOLUTE)
    endif()
endforeach()

# Un solo motor: el renderer Vulkan propio (el motor D3D12 se quitó del port el 29/11/2026). La composición Vulkan carga
# las DLL de FidelityFX (amd_fidelityfx_*_vk.dll) al usarlas: el FidelityFX del SDK no se compila.
set(REXGLUE_USE_VULKAN ON CACHE BOOL "" FORCE)
set(REXGLUE_ENABLE_FIDELITYFX OFF CACHE BOOL "" FORCE)
# Cabeceras del SDK de AMD para el presentador (REX_HAS_FIDELITYFX_SDK en rexui).
if(WIN32 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/fidelityfx-sdk/ffx-api/include")
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/fidelityfx-sdk/sdk/include")
    set(REXGLUE_FIDELITYFX_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/fidelityfx-sdk" CACHE INTERNAL "")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/generated/rexglue.cmake")
    include(generated/rexglue.cmake)
else()
    include(cmake/rexglue_bootstrap.cmake)
endif()
if(MINGW AND TARGET rexglue)
    target_link_libraries(rexglue PRIVATE ac6_msvc_runtime)
endif()

# Sources
set(AC6RECOMP_SOURCES
    src/main.cpp
    src/ac6_autotest.cpp
    src/ac6_issue_log.cpp
    src/ac6_media.cpp
    src/ac6_movie_hd.cpp
    src/ac6_session_log.cpp
    src/ac6_optimizations.cpp
    src/ac6_pad_cheats.cpp
    src/ac6_quick.cpp
    src/ac6_ammo.cpp
    src/ac6_credits.cpp
    src/ac6_pac_decode_dump.cpp
    src/ac6_pac_decoder_probe.cpp
    src/ac6_pac_index.cpp
    src/d3d_hooks.cpp
    src/render_hooks.cpp
    src/ac6_cutscene.cpp
    src/ac6_texture_overrides.cpp
    src/ac6_translation.cpp
    src/ac6_aircraft_mods.cpp
    src/ac6_vtol.cpp
    src/ac6_harrier_fx.cpp
    src/ac6_aircraft16.cpp
    src/ac6_menu.cpp
    src/ac6_first_run.cpp
    src/ac6_sysmon.cpp
    src/ac6_d3d_census.cpp
    src/ac6_native_state.cpp
    src/ac6_native_surfaces.cpp
    src/vk/ac6_vk.cpp
    src/vk/ac6_vk_surfaces.cpp
    src/vk/ac6_vk_textures.cpp
    src/vk/ac6_vk_pipelines.cpp
    src/vk/ac6_vk_draw.cpp
    src/vk/ac6_vk_base.cpp
    src/vk/ac6_vk_compose.cpp
    src/vk/ac6_vk_dlss_xess.cpp
    src/vk/ac6_vk_debug.cpp
    src/vk/ac6_vk_present.cpp
    src/vk/ac6_vk_remaster.cpp
    src/vk/ac6_vk_glyphs.cpp
    src/vk/ac6_vk_shaders.cpp
    src/ac6_native_graphics.cpp
    src/ac6_native_graphics_overlay.cpp
    src/ac6_backend_fixes/ac6_backend_capture_bridge.cpp
    src/ac6_backend_fixes/ac6_backend_hooks.cpp
    src/ac6_backend_fixes/ac6_backend_pass_classifier.cpp
    src/ac6_backend_fixes/ac6_cutscene_resync.cpp
    src/ac6_backend_fixes/ac6_effect_mode_fix.cpp
    src/ac6_backend_fixes/ac6_fps_physics_fix.cpp
    src/ac6_backend_fixes/ac6_fullres_effects.cpp
    src/ac6_backend_fixes/ac6_kbm_input.cpp
    src/ac6_backend_fixes/ac6_skip_intro.cpp
    src/ac6_backend_fixes/ac6_crash_guards.cpp
    src/ac6_backend_fixes/ac6_signal_wait_fix.cpp
    src/ac6_backend_fixes/ac6_frame_handoff.cpp
    src/ac6_backend_fixes/ac6_draw_distance.cpp
    src/ac6_backend_fixes/ac6_hangar.cpp
    src/ac6_backend_fixes/ac6_disc_language.cpp
    src/ac6_backend_fixes/ac6_storage_submit_order_fix.cpp
    src/ac6_backend_fixes/ac6_widescreen.cpp
    src/ac6_backend_fixes/ac6_safe_access_mingw.cpp
)

if(WIN32)
    add_executable(ac6recomp WIN32 ${AC6RECOMP_SOURCES})
    set_target_properties(ac6recomp PROPERTIES OUTPUT_NAME Garuda PDB_NAME Garuda)
    target_link_options(ac6recomp PRIVATE "LINKER:/MANIFESTUAC:level='asInvoker'")
else()
    add_executable(ac6recomp ${AC6RECOMP_SOURCES})
endif()

rexglue_setup_target(ac6recomp)

# AC6 Vulkan (documentos/PLAN-VULKAN.md): bibliotecas MIT del renderer propio.
# plume (renderbag): solo la parte Vulkan, con el volk y el VMA que ya compila el SDK.
add_library(ac6_plume STATIC thirdparty/plume/plume_vulkan.cpp)
target_include_directories(ac6_plume PUBLIC thirdparty/plume)
target_compile_definitions(ac6_plume PUBLIC AC6_PLUME_SHARED_LOADERS PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(ac6_plume PUBLIC volk::volk GPUOpen::VulkanMemoryAllocator Vulkan::Headers)
target_compile_options(ac6_plume PRIVATE -w)
# Sin el backend Vulkan de Xenia (por defecto) el SDK ya no compila la implementación de VMA: la pone plume.
if(NOT REXGLUE_XENIA_VULKAN)
    target_compile_definitions(ac6_plume PRIVATE AC6_PLUME_OWN_VMA)
endif()
# XenosRecomp (hedge-dev): el traductor de microcódigo Xenos a HLSL, como biblioteca.
add_library(ac6_xenosrecomp STATIC thirdparty/xenosrecomp/XenosRecomp/shader_recompiler.cpp)
target_include_directories(ac6_xenosrecomp PUBLIC thirdparty/xenosrecomp/XenosRecomp)
target_precompile_headers(ac6_xenosrecomp PRIVATE src/vk/xenos_pch.h)
target_link_libraries(ac6_xenosrecomp PUBLIC fmt::fmt xxhash)
target_compile_options(ac6_xenosrecomp PRIVATE -w -Wno-switch -fms-extensions)
target_link_libraries(ac6recomp PRIVATE ac6_plume ac6_xenosrecomp)
# Paso 10: shader_common.h de XenosRecomp como texto para el traductor dentro del juego, y DXC
# (dxcompiler.dll del SDK de Vulkan, cargada en tiempo de ejecución) con su cabecera del SDK.
file(READ thirdparty/xenosrecomp/XenosRecomp/shader_common.h AC6_XENOS_COMMON)
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/ac6_vk_gen/ac6_xenos_common.inc.tmp
     "R\"AC6XENOS(${AC6_XENOS_COMMON})AC6XENOS\"
")
configure_file(${CMAKE_CURRENT_BINARY_DIR}/ac6_vk_gen/ac6_xenos_common.inc.tmp
               ${CMAKE_CURRENT_BINARY_DIR}/ac6_vk_gen/ac6_xenos_common.inc COPYONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
             thirdparty/xenosrecomp/XenosRecomp/shader_common.h)
target_include_directories(ac6recomp PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/ac6_vk_gen
                           thirdparty/rexglue-sdk/thirdparty/dxc/include)
set_source_files_properties(src/vk/ac6_vk_shaders.cpp PROPERTIES COMPILE_OPTIONS
                            "-fms-extensions;-Wno-switch;-Wno-unused-function")

# E2/E3: FSR 3.1 y su generación de cuadros con backend Vulkan en la composición propia. Cabeceras del SDK 2.4 de
# AMD (cargador amd_fidelityfx_loader_vk.dll, FSR 3.1.6); la DLL 3.1.4 queda de reserva. Se cargan al usarlas.
target_include_directories(ac6recomp PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/ffx-sdk-2.4/Kits/FidelityFX")
if(WIN32 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/fidelityfx-sdk/PrebuiltSignedDLL/amd_fidelityfx_vk.dll")
    add_custom_command(TARGET ac6recomp POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/fidelityfx-sdk/PrebuiltSignedDLL/amd_fidelityfx_vk.dll"
                "$<TARGET_FILE_DIR:ac6recomp>")
endif()

# E4: DLSS (NGX, API Vulkan) y XeSS (API Vulkan de libxess.dll) en la composición Vulkan, si están sus SDK.
if(AC6_UPSCALER_SDK_DIR AND EXISTS "${AC6_UPSCALER_SDK_DIR}/DLSS/lib/Windows_x86_64/x64/nvsdk_ngx_d.lib")
    target_include_directories(ac6recomp PRIVATE "${AC6_UPSCALER_SDK_DIR}/DLSS/include")
    target_link_libraries(ac6recomp PRIVATE "${AC6_UPSCALER_SDK_DIR}/DLSS/lib/Windows_x86_64/x64/nvsdk_ngx_d.lib")
    target_compile_definitions(ac6recomp PRIVATE AC6_VK_DLSS=1)
endif()
if(MINGW)
    # GUID de DXC (src/mingw/ac6_mingw_runtime.cpp).
    target_sources(ac6recomp PRIVATE src/mingw/ac6_mingw_runtime.cpp)
    target_include_directories(ac6recomp PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/rexglue-sdk/thirdparty/dxc/include")
    target_link_libraries(ac6recomp PRIVATE ksuser ac6_msvc_runtime)
    # -static: libc++ y libunwind dentro del exe (sin DLL extra junto a Garuda.exe); el CRT sigue siendo el UCRT de Windows.
    target_link_options(ac6recomp PRIVATE -municode -static)
endif()
if(AC6_UPSCALER_SDK_DIR AND EXISTS "${AC6_UPSCALER_SDK_DIR}/XeSS/inc/xess/xess_vk.h")
    target_include_directories(ac6recomp PRIVATE "${AC6_UPSCALER_SDK_DIR}/XeSS/inc")
    target_compile_definitions(ac6recomp PRIVATE AC6_VK_XESS=1)
endif()

foreach(dll "DLSS/lib/Windows_x86_64/rel/nvngx_dlss.dll" "XeSS/bin/libxess.dll"
        "FSR/amd_fidelityfx_loader_vk.dll" "FSR/amd_fidelityfx_upscaler_vk.dll"
        "FSR/amd_fidelityfx_framegeneration_vk.dll")
    if(AC6_UPSCALER_SDK_DIR AND EXISTS "${AC6_UPSCALER_SDK_DIR}/${dll}")
        add_custom_command(TARGET ac6recomp POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${AC6_UPSCALER_SDK_DIR}/${dll}" "$<TARGET_FILE_DIR:ac6recomp>")
    endif()
endforeach()

# Link libmspack for AC6 PAC LZX decompression in the runtime dump path.
target_link_libraries(ac6recomp PRIVATE mspack)

if(AC6RECOMP_IPO_SUPPORTED)
    set_property(TARGET ac6recomp PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
    set_property(TARGET ac6recomp PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO TRUE)
else()
    message(STATUS "IPO/LTO disabled for ac6recomp: ${AC6RECOMP_IPO_ERROR}")
endif()

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(ac6recomp PRIVATE
        $<$<OR:$<CONFIG:Release>,$<CONFIG:RelWithDebInfo>>:-fomit-frame-pointer>
    )
endif()
