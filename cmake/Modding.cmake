# What mods are made with: Lua 5.4 for their scripts, cgltf for their models and stb_image for the pictures of these (all MIT
# or public domain), each at a fixed release and checked by its SHA-256
include(FetchContent)

function(add_modding target)
    FetchContent_Declare(lua
        URL https://www.lua.org/ftp/lua-5.4.7.tar.gz
        URL_HASH SHA256=9fbf5e28ef86c69858f6d3d34eccc32e911c1a28b4120ff3e84aaa70cfbf1e30
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_Declare(cgltf URL https://raw.githubusercontent.com/jkuhlmann/cgltf/v1.15/cgltf.h
        DOWNLOAD_NO_EXTRACT TRUE
        URL_HASH SHA256=e378a21c084bf1f288bb799de827bb26906efb024255f1ecf1705ea13f11c6ec)
    FetchContent_Declare(stb_image
        URL https://raw.githubusercontent.com/nothings/stb/21866938dc8288aec83f31bb02e655a0d3847cd7/stb_image.h
        DOWNLOAD_NO_EXTRACT TRUE
        URL_HASH SHA256=dfc2aadda6295f67f677587773f25e5bf8c8ad427ed0db7c518525c91e72e020)
    FetchContent_MakeAvailable(lua cgltf stb_image)
    # Only what scripts may have: no files, no processes, no libraries of others (io, os, package, debug). Built as C++, whose
    # exceptions carry Lua's errors through our functions and close what these hold open
    set(names lapi lcode lctype ldebug ldo ldump lfunc lgc llex lmem lobject lopcodes lparser lstate lstring ltable ltm
        lundump lvm lzio lauxlib lbaselib lcorolib lmathlib lstrlib ltablib lutf8lib)
    list(TRANSFORM names REPLACE "(.+)" "${lua_SOURCE_DIR}/src/\\1.c" OUTPUT_VARIABLE sources)
    set_source_files_properties(${sources} PROPERTIES LANGUAGE CXX)
    add_library(lua STATIC ${sources})
    target_include_directories(lua SYSTEM PUBLIC ${lua_SOURCE_DIR}/src)
    target_compile_options(lua PRIVATE -w)
    target_link_libraries(${target} PRIVATE lua)
    set_source_files_properties(src/modding/model.cpp PROPERTIES INCLUDE_DIRECTORIES
        "${cgltf_SOURCE_DIR};${stb_image_SOURCE_DIR}")
    set_source_files_properties(src/modding/model_libraries.cpp PROPERTIES INCLUDE_DIRECTORIES
        "${cgltf_SOURCE_DIR};${stb_image_SOURCE_DIR}" COMPILE_OPTIONS "-w")
endfunction()
