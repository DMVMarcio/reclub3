# The same as the Windows side of XbeRecomp.cmake, which includes this file, for Linux: an ELF executable and, in the
# place of its delay loaded DLL, a shared object that it opens at run time.
#
# The object keeps its calls to itself direct (--dynamic-list binds all but what the list names): only what the
# executable really has, its overrides and the runtime, is looked for there. The other way, the executable calls the
# recompiled bodies through a jump each, filled in by dispatch::Load (runtime/linux/code_imports.cpp).

set(XBE_RPATH "$ORIGIN:$ORIGIN/lib")
# what the executable passes on beside its overrides: runtime, hooks (any function of a guest context), C++'s exceptions
set(XBE_EXPORTS "x86_*" "_Z*x86_*" "_Z*R10X86ContextPh" "_Z*R10X86ContextPhj" "__cxa_*" "_ZSt9terminatev" "__gxx_personality_v0" "_Unwind_*"
    "_ZTI9X86Resume" "_ZTS9X86Resume" "_ZT*N10__cxxabiv1*")

add_custom_target(compiler_files ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory ${XBE_COMPILER_DIR}/config ${XBE_COMPILER_DIR}/include/cpu
            ${XBE_COMPILER_DIR}/include/freestanding
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${XBE_LLVM_BIN}/clang-20 ${XBE_LLVM_BIN}/lld
            ${XBE_SDK_DIR}/tools/LLVM-LICENSE.txt ${XBE_COMPILER_DIR}
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${XBE_GAME_CONFIGS} ${XBE_COMPILER_DIR}/config
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${XBE_COMPILER_HEADERS} ${XBE_COMPILER_DIR}/include/cpu
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${XBE_FREESTANDING_HEADERS} ${XBE_COMPILER_DIR}/include/freestanding
    ${XBE_COPY_LAYOUTS}
    VERBATIM)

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
                   ${GEN}/exports.def ${GEN}/imports.def ${GEN}/imports.S
        COMMAND xbe_recomp config/${config} --xdk ${XBE_SDK_DIR}/xdk
        COMMAND awk -f ${XBE_SDK_DIR}/cmake/linux_imports.awk ${GEN}/imports.def > ${GEN}/imports.S
        COMMAND ${CMAKE_COMMAND} -E touch ${GEN}/codegen.stamp
        DEPENDS xbe_recomp ${configs} ${assets}/${xbe} ${XBE_SDK_DIR}/cmake/linux_imports.awk
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        COMMENT "Recompiling ${xbe}"
        VERBATIM)
    add_custom_target(recompile_${target} DEPENDS ${GEN}/codegen.stamp)
    file(GLOB GAME_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/${game_dir}/*.cpp)
    set(xbe_file ${assets}/${xbe})
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${xbe_file})
    file(SHA1 ${xbe_file} xbe_sha1)
    set(XBE_HASH ${CMAKE_CURRENT_BINARY_DIR}/${target}_xbe.cpp)
    file(CONFIGURE OUTPUT ${XBE_HASH} CONTENT "extern const char kImageSha1[] = \"${xbe_sha1}\";\n")

    set_source_files_properties(${GEN}/imports.S PROPERTIES GENERATED TRUE LANGUAGE ASM)
    add_executable(${target} ${XBE_RUNTIME_SOURCES} ${XBE_HOST_SOURCES} ${GAME_SOURCES} ${XBE_IMGUI_SOURCES} ${XBE_HASH}
        ${GEN}/imports.S)
    add_dependencies(${target} recompile_${target} compiler_files)
    target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${XBE_SDK_DIR}/runtime ${GEN})
    target_include_directories(${target} SYSTEM PRIVATE ${XBE_LINUX_INCLUDES} ${imgui_SOURCE_DIR})
    target_compile_options(${target} PRIVATE -fno-strict-aliasing -ffunction-sections -fdata-sections)
    target_compile_definitions(${target} PRIVATE IMGUI_IMPL_VULKAN_NO_PROTOTYPES)
    target_link_libraries(${target} PRIVATE xbe_optional tomlplusplus::tomlplusplus Vulkan::Headers SDL3::SDL3-static
        ${CMAKE_DL_LIBS} pthread)
    list(TRANSFORM XBE_EXPORTS PREPEND "LINKER:--export-dynamic-symbol=" OUTPUT_VARIABLE exports)
    # the overrides by name, from the objects: a pattern would take the jumps of imports.S too, all weak, and keep them
    set(overrides ${CMAKE_CURRENT_BINARY_DIR}/${target}_overrides.list)
    add_custom_command(TARGET ${target} PRE_LINK
        COMMAND sh ${XBE_SDK_DIR}/cmake/linux_exports.sh ${overrides} "^sub_" ${XBE_LLVM_BIN}/llvm-nm --defined-only
                --extern-only --no-weak --format=just-symbols --quiet $<TARGET_OBJECTS:${target}>
        VERBATIM COMMAND_EXPAND_LISTS)
    target_link_options(${target} PRIVATE -fuse-ld=lld -Wl,--gc-sections -Wl,--dynamic-list=${overrides} ${exports}
        -Wl,--version-script=${XBE_SDK_DIR}/cmake/linux_exports.version)
    set_target_properties(${target} PROPERTIES BUILD_RPATH "${XBE_RPATH}" INSTALL_RPATH "${XBE_RPATH}")
    # what of the executable's own the code may find in it, for the link of the code here and on the player's computer
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND sh ${XBE_SDK_DIR}/cmake/linux_exports.sh ${XBE_COMPILER_DIR}/${target}.exports "." ${XBE_LLVM_BIN}/llvm-nm
                -D --defined-only --format=just-symbols $<TARGET_FILE:${target}>
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${XBE_DXC_DIR}/libdxcompiler.so $<TARGET_FILE_DIR:${target}>/lib/libdxcompiler.so
        BYPRODUCTS ${XBE_COMPILER_DIR}/${target}.exports
        VERBATIM)

    add_library(${target}_code SHARED ${GEN_SOURCES})
    set_target_properties(${target}_code PROPERTIES OUTPUT_NAME ${target} PREFIX "" CXX_EXTENSIONS OFF
        LINK_DEPENDS ${XBE_COMPILER_DIR}/${target}.exports)
    set_source_files_properties(${GEN_SOURCES} PROPERTIES GENERATED TRUE)
    add_dependencies(${target}_code recompile_${target} ${target})
    target_include_directories(${target}_code PRIVATE ${XBE_SDK_DIR}/runtime ${GEN})
    target_include_directories(${target}_code SYSTEM PRIVATE ${XBE_SDK_DIR}/runtime/cpu/freestanding)
    target_compile_definitions(${target}_code PRIVATE X86_GAME_CODE)
    target_compile_options(${target}_code PRIVATE -O2 -fno-strict-aliasing -nostdinc -nostdinc++ -w)
    target_link_options(${target}_code PRIVATE -fuse-ld=lld -nostdlib -Wl,--dynamic-list=${XBE_COMPILER_DIR}/${target}.exports
        -Wl,--unresolved-symbols=ignore-all -Wl,--build-id=none)
    add_custom_command(TARGET ${target}_code POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E rm -f $<TARGET_FILE_DIR:${target}_code>/${target}_built.txt)
endfunction()
