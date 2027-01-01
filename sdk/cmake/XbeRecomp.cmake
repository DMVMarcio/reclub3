# Original Xbox static recompilation: xbe_recomp, the host runtime and add_xbe_image()
include_guard(GLOBAL)

get_filename_component(XBE_SDK_DIR ${CMAKE_CURRENT_LIST_DIR}/.. ABSOLUTE)
# build scripts find the SDK's xdk folder and THIRD_PARTY.txt through this
file(TO_NATIVE_PATH "${XBE_SDK_DIR}" XBE_SDK_DIR_NATIVE)
file(WRITE ${CMAKE_BINARY_DIR}/sdk_dir.txt "${XBE_SDK_DIR_NATIVE}\n")

include(FetchContent)
set(ZYDIS_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(ZYDIS_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(ZYDIS_BUILD_DOXYGEN OFF CACHE BOOL "" FORCE)
FetchContent_Declare(zydis GIT_REPOSITORY https://github.com/zyantific/zydis.git GIT_TAG v4.1.1 GIT_SHALLOW TRUE)
FetchContent_Declare(tomlplusplus GIT_REPOSITORY https://github.com/marzer/tomlplusplus.git GIT_TAG v3.4.0 GIT_SHALLOW TRUE)
FetchContent_Declare(imgui GIT_REPOSITORY https://github.com/ocornut/imgui.git GIT_TAG v1.91.0 GIT_SHALLOW TRUE)
# SDL3 for controllers, static so it links into the exe
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
if(WIN32)
    set(SDL_RENDER OFF CACHE BOOL "" FORCE)
endif()
set(SDL_GPU OFF CACHE BOOL "" FORCE)
set(SDL_CAMERA OFF CACHE BOOL "" FORCE)
# guest threads read the pads, which SDL's debug-only main thread checks reject
set(SDL_ASSERTIONS release CACHE STRING "" FORCE)
FetchContent_Declare(SDL3 GIT_REPOSITORY https://github.com/libsdl-org/SDL.git GIT_TAG release-3.4.16 GIT_SHALLOW TRUE)
# the Vulkan renderer loads vulkan-1.dll at run time: the headers alone
FetchContent_Declare(vulkan_headers GIT_REPOSITORY https://github.com/KhronosGroup/Vulkan-Headers.git GIT_TAG v1.4.304
    GIT_SHALLOW TRUE)
# DXC as Microsoft releases it: SPIR-V for Vulkan, which the Windows SDK's build leaves out
if(WIN32)
    set(dxc_file dxc_2025_07_14.zip)
    set(dxc_hash 9ad895a6b039e3a8f8c22a1009f866800b840a74b50db9218d13319e215ea8a4)
else()
    set(dxc_file linux_dxc_2025_07_14.x86_64.tar.gz)
    set(dxc_hash f2213da1fc99dc8778c8823078e16ba97c7f80f86a1d4520ab1adf4b462bc48c)
endif()
FetchContent_Declare(dxc
    URL https://github.com/microsoft/DirectXShaderCompiler/releases/download/v1.8.2505.1/${dxc_file}
    URL_HASH SHA256=${dxc_hash}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
# texture packs' images into blocks
FetchContent_Declare(stb_dxt
    URL https://raw.githubusercontent.com/nothings/stb/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_dxt.h
    URL_HASH SHA256=8f1a6cc3af7057679a36d32915aff15894521170bcdf95f47c101fdbb1f90500
    DOWNLOAD_NO_EXTRACT TRUE)
# and back out of them
FetchContent_Declare(bcdec
    URL https://raw.githubusercontent.com/iOrange/bcdec/80859ed3b7afb1c527a2a99d70c61457bea72d0c/bcdec.h
    URL_HASH SHA256=134520764d96f70a27db814173616c89ad85db95fbd3328417c7a8c77e7ca189
    DOWNLOAD_NO_EXTRACT TRUE)
FetchContent_MakeAvailable(zydis tomlplusplus imgui SDL3 vulkan_headers dxc stb_dxt bcdec)
# the shader compiler the Vulkan renderer runs, dxcompiler.dll and dxil.dll: the release's unless XBE_DXC_DIR says
if(NOT XBE_DXC_DIR)
    set(XBE_DXC_DIR ${dxc_SOURCE_DIR}/bin/x64)
    if(NOT WIN32)
        set(XBE_DXC_DIR ${dxc_SOURCE_DIR}/lib)
    endif()
endif()

# What the game needs to build its code on the player's PC (runtime/app/game_code.cpp), beside the executables: the
# recompiler, clang and lld from the toolchain building this, the game's configs, the XDK layouts they include and the
# headers the generated code includes
set(XBE_COMPILER_DIR ${CMAKE_BINARY_DIR}/compiler)
get_filename_component(XBE_LLVM_BIN ${CMAKE_CXX_COMPILER} DIRECTORY)
file(GLOB XBE_GAME_CONFIGS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/config/*.toml)
set(XBE_COMPILER_HEADERS ${XBE_SDK_DIR}/runtime/cpu/x86_ops.h ${XBE_SDK_DIR}/runtime/cpu/x86_context.h)
file(GLOB XBE_FREESTANDING_HEADERS CONFIGURE_DEPENDS ${XBE_SDK_DIR}/runtime/cpu/freestanding/*)
file(GLOB XBE_LAYOUTS CONFIGURE_DEPENDS ${XBE_SDK_DIR}/xdk/*/layout.toml)
set(XBE_COPY_LAYOUTS)
foreach(layout ${XBE_LAYOUTS})
    get_filename_component(build_dir ${layout} DIRECTORY)
    get_filename_component(build ${build_dir} NAME)
    list(APPEND XBE_COPY_LAYOUTS COMMAND ${CMAKE_COMMAND} -E make_directory ${XBE_COMPILER_DIR}/xdk/${build}
         COMMAND ${CMAKE_COMMAND} -E copy_if_different ${layout} ${XBE_COMPILER_DIR}/xdk/${build})
endforeach()
if(WIN32)
add_custom_target(compiler_files ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory ${XBE_COMPILER_DIR}/config ${XBE_COMPILER_DIR}/include/cpu
            ${XBE_COMPILER_DIR}/include/freestanding
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${XBE_LLVM_BIN}/clang.exe ${XBE_LLVM_BIN}/lld-link.exe
            ${XBE_SDK_DIR}/tools/LLVM-LICENSE.txt ${XBE_COMPILER_DIR}
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${XBE_GAME_CONFIGS} ${XBE_COMPILER_DIR}/config
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${XBE_COMPILER_HEADERS} ${XBE_COMPILER_DIR}/include/cpu
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${XBE_FREESTANDING_HEADERS} ${XBE_COMPILER_DIR}/include/freestanding
    ${XBE_COPY_LAYOUTS}
    VERBATIM)
endif()

# x86 to C++ recompiler
file(GLOB XBE_RECOMP_SOURCES CONFIGURE_DEPENDS ${XBE_SDK_DIR}/tools/recomp/*.cpp)
add_executable(xbe_recomp ${XBE_RECOMP_SOURCES})
set_target_properties(xbe_recomp PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${XBE_COMPILER_DIR})
target_include_directories(xbe_recomp PRIVATE ${XBE_SDK_DIR}/runtime ${XBE_SDK_DIR}/tools/recomp)
target_compile_definitions(xbe_recomp PRIVATE _CRT_SECURE_NO_WARNINGS)
target_link_libraries(xbe_recomp PRIVATE Zydis tomlplusplus::tomlplusplus)

# XDK signature scanner that writes a new title's config
add_executable(xbe_symbols ${XBE_SDK_DIR}/tools/symbols/main.cpp)
target_include_directories(xbe_symbols PRIVATE ${XBE_SDK_DIR}/runtime)
target_compile_definitions(xbe_symbols PRIVATE _CRT_SECURE_NO_WARNINGS)
target_link_libraries(xbe_symbols PRIVATE Zydis tomlplusplus::tomlplusplus)

set(XBE_IMGUI_SOURCES
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_dx12.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_vulkan.cpp)

file(GLOB XBE_RUNTIME_SOURCES CONFIGURE_DEPENDS ${XBE_SDK_DIR}/runtime/*/*.cpp)
if(WIN32)
    list(FILTER XBE_RUNTIME_SOURCES EXCLUDE REGEX "/runtime/linux/")
else()
    # Vulkan alone; runtime/linux gives what the rest asks of Windows, under the same names
    list(FILTER XBE_RUNTIME_SOURCES EXCLUDE REGEX "/gpu/(d3d1[12][^/]*|frame_pacer\\.cpp|texture_pool\\.cpp)$|/audio/xaudio2\\.cpp$|/app/(splash|system_info)\\.cpp$")
    list(FILTER XBE_IMGUI_SOURCES EXCLUDE REGEX "/imgui_impl_(win32|dx1[12])\\.cpp$")
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:SHELL:-include\ ${XBE_SDK_DIR}/runtime/linux/crt.h>)
    FetchContent_Declare(stb_image_write
        URL https://raw.githubusercontent.com/nothings/stb/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_image_write.h
        URL_HASH SHA256=5d89edc8bffd848f3e138b2a1dbec67aadbed591894bde16ade7c83dc233af9b
        DOWNLOAD_NO_EXTRACT TRUE)
    FetchContent_Declare(stb_image_read
        URL https://raw.githubusercontent.com/nothings/stb/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_image.h
        URL_HASH SHA256=dfc2aadda6295f67f677587773f25e5bf8c8ad427ed0db7c518525c91e72e020
        DOWNLOAD_NO_EXTRACT TRUE)
    FetchContent_MakeAvailable(stb_image_write stb_image_read)
    set_source_files_properties(${XBE_SDK_DIR}/runtime/linux/pictures.cpp PROPERTIES INCLUDE_DIRECTORIES
        "${stb_image_read_SOURCE_DIR};${stb_image_write_SOURCE_DIR};${bcdec_SOURCE_DIR}" COMPILE_OPTIONS "-w")
    set(XBE_LINUX_INCLUDES ${XBE_SDK_DIR}/runtime/linux/include ${dxc_SOURCE_DIR}/include ${dxc_SOURCE_DIR}/include/dxc)
endif()
# SDL's headers go to the input code alone (it is linked LINK_ONLY)
set_source_files_properties(${XBE_SDK_DIR}/runtime/core/input.cpp PROPERTIES INCLUDE_DIRECTORIES "${sdl3_SOURCE_DIR}/include")
set_source_files_properties(${XBE_SDK_DIR}/runtime/gpu/pack_memory.cpp PROPERTIES INCLUDE_DIRECTORIES "${stb_dxt_SOURCE_DIR}")
set_source_files_properties(${XBE_SDK_DIR}/runtime/gpu/pack_alpha.cpp PROPERTIES INCLUDE_DIRECTORIES "${bcdec_SOURCE_DIR}")
# a library for what only some games use, the rest never link it
list(FILTER XBE_RUNTIME_SOURCES EXCLUDE REGEX "/app/(panel|focus_pause)\\.cpp$")
add_library(xbe_optional STATIC ${XBE_SDK_DIR}/runtime/app/panel.cpp ${XBE_SDK_DIR}/runtime/app/focus_pause.cpp)
target_include_directories(xbe_optional PRIVATE ${XBE_SDK_DIR}/runtime)
target_include_directories(xbe_optional SYSTEM PRIVATE ${imgui_SOURCE_DIR} ${XBE_LINUX_INCLUDES})
target_compile_options(xbe_optional PRIVATE -fno-strict-aliasing)
target_compile_definitions(xbe_optional PRIVATE UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)

# The folder a config's [xbe] path keeps the game in: assets, or another when one repository holds two games.
function(xbe_assets_dir out config)
    set(dir assets)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/config/${config})
        file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/config/${config} line REGEX "^path *=" LIMIT_COUNT 1)
        if(line MATCHES "\"([^/\"]+)/")
            set(dir ${CMAKE_MATCH_1})
        endif()
    endif()
    set(${out} ${CMAKE_CURRENT_SOURCE_DIR}/${dir} PARENT_SCOPE)
endfunction()

if(NOT WIN32)
    include(${CMAKE_CURRENT_LIST_DIR}/XbeLinux.cmake)
    return()
endif()

# One executable per recompiled image: the SDK runtime, XBE_HOST_SOURCES shared by every image of the game, and
# src/<game_dir> hooks only this image has. The image's code goes to <target>.dll beside it, which the executable delay
# loads: built here from config/<config> (partitions as that config sets them, library = "<target>.dll"), while a
# release leaves it out and the executable builds it from the player's xbe (runtime/app/game_code.cpp, which compiles
# with the same flags). Expects <xbe> in the folder of the config's [xbe] path and its out = "generated/<game_dir>".
# At run time the game may be a disc image instead.
function(add_xbe_image target xbe config partitions game_dir)
    set(GEN ${CMAKE_CURRENT_SOURCE_DIR}/generated/${game_dir})
    xbe_assets_dir(assets ${config})
    set(GEN_SOURCES ${GEN}/x86_func_mapping.cpp)
    math(EXPR last "${partitions} - 1")
    foreach(i RANGE ${last})
        list(APPEND GEN_SOURCES ${GEN}/x86_recomp.${i}.cpp)
    endforeach()
    file(GLOB configs CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/config/*.toml ${XBE_SDK_DIR}/xdk/*/*.toml)
    add_custom_command(
        OUTPUT ${GEN}/codegen.stamp
        BYPRODUCTS ${GEN_SOURCES} ${GEN}/x86_recomp_shared.h ${GEN}/image_symbols.h ${GEN}/hook_exports.h
                   ${GEN}/exports.def ${GEN}/imports.def ${GEN}/code.lib
        COMMAND xbe_recomp config/${config} --xdk ${XBE_SDK_DIR}/xdk
        COMMAND ${XBE_LLVM_BIN}/lld-link.exe /lib /machine:x64 /def:${GEN}/imports.def /out:${GEN}/code.lib
        COMMAND ${CMAKE_COMMAND} -E touch ${GEN}/codegen.stamp
        DEPENDS xbe_recomp ${configs} ${assets}/${xbe}
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        COMMENT "Recompiling ${xbe}"
        VERBATIM)
    add_custom_target(recompile_${target} DEPENDS ${GEN}/codegen.stamp)
    file(GLOB GAME_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/${game_dir}/*.cpp)
    # the xbe's SHA-1: the executable checks the game it finds is the release it was made from
    set(xbe_file ${assets}/${xbe})
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${xbe_file})
    file(SHA1 ${xbe_file} xbe_sha1)
    set(XBE_HASH ${CMAKE_CURRENT_BINARY_DIR}/${target}_xbe.cpp)
    file(CONFIGURE OUTPUT ${XBE_HASH} CONTENT "extern const char kImageSha1[] = \"${xbe_sha1}\";\n")
    add_executable(${target} WIN32 ${XBE_RUNTIME_SOURCES} ${XBE_HOST_SOURCES} ${GAME_SOURCES} ${XBE_IMGUI_SOURCES} ${XBE_HASH})
    add_dependencies(${target} recompile_${target} compiler_files)
    # the import library of what the executable exports to its DLL goes to the compiler folder
    set_target_properties(${target} PROPERTIES ENABLE_EXPORTS ON ARCHIVE_OUTPUT_DIRECTORY ${XBE_COMPILER_DIR})
    target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${XBE_SDK_DIR}/runtime ${GEN})
    target_include_directories(${target} SYSTEM PRIVATE ${imgui_SOURCE_DIR})
    target_compile_options(${target} PRIVATE -fno-strict-aliasing)
    target_compile_definitions(${target} PRIVATE UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS IMGUI_IMPL_VULKAN_NO_PROTOTYPES)
    target_link_libraries(${target} PRIVATE xbe_optional tomlplusplus::tomlplusplus Vulkan::Headers $<LINK_ONLY:SDL3::SDL3-static> d3d11 d3d12 dxgi dxguid d3dcompiler xaudio2 ole32 windowscodecs dbghelp winmm dwmapi ws2_32)
    target_link_libraries(${target} PRIVATE ${GEN}/code.lib delayimp)
    target_link_options(${target} PRIVATE -fuse-ld=lld -g -Wl,/delayload:${target}.dll)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${XBE_DXC_DIR}/dxcompiler.dll ${XBE_DXC_DIR}/dxil.dll
                $<TARGET_FILE_DIR:${target}>)

    # without a C runtime: the executable passes on what the code calls
    add_library(${target}_code SHARED ${GEN_SOURCES})
    set_target_properties(${target}_code PROPERTIES OUTPUT_NAME ${target} CXX_EXTENSIONS OFF)
    set_source_files_properties(${GEN_SOURCES} PROPERTIES GENERATED TRUE)
    add_dependencies(${target}_code recompile_${target})
    target_include_directories(${target}_code PRIVATE ${XBE_SDK_DIR}/runtime ${GEN})
    target_include_directories(${target}_code SYSTEM PRIVATE ${XBE_SDK_DIR}/runtime/cpu/freestanding)
    target_compile_definitions(${target}_code PRIVATE X86_GAME_CODE)
    target_compile_options(${target}_code PRIVATE -fms-compatibility-version=19.40 -O2 -fno-strict-aliasing -nostdinc
        -nostdinc++ -w)
    target_link_libraries(${target}_code PRIVATE ${target})
    target_link_options(${target}_code PRIVATE -fuse-ld=lld -Wl,/noentry,/nodefaultlib,/opt:noicf
        -Wl,/def:${GEN}/exports.def)
    # a stamp from an earlier build on the executable's first start would outrank this DLL
    add_custom_command(TARGET ${target}_code POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E rm -f $<TARGET_FILE_DIR:${target}_code>/${target}_built.txt)
endfunction()
