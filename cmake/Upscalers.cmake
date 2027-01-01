# AMD FSR 3.1 and NVIDIA DLSS, from their publishers' own repositories, each file at a fixed release and checked by its
# SHA-256. They stay in the build folder: neither is part of this repository, and NVIDIA's licence does not let its
# library be handed out by itself. Without them the port builds as well, with FSR 1 alone.
option(MC3_WITH_FSR3 "AMD FSR 3.1" ON)
option(MC3_WITH_DLSS "Download NVIDIA DLSS (its own licence applies)" ON)

set(UPSCALERS ${CMAKE_BINARY_DIR}/upscalers)

# files: name in the repository and hash, in turns. Sets `ok` when all of them are there
function(fetch_files ok base folder)
    set(${ok} TRUE PARENT_SCOPE)
    list(LENGTH ARGN n)
    math(EXPR last "${n} - 1")
    foreach(i RANGE 0 ${last} 2)
        math(EXPR j "${i} + 1")
        list(GET ARGN ${i} name)
        list(GET ARGN ${j} hash)
        set(to ${folder}/${name})
        if(EXISTS ${to})
            file(SHA256 ${to} got)
            if(got STREQUAL hash)
                continue()
            endif()
        endif()
        message(STATUS "Downloading ${name}")
        file(DOWNLOAD ${base}/${name} ${to} STATUS status TLS_VERIFY ON)
        set(got "")
        if(EXISTS ${to})
            file(SHA256 ${to} got)
        endif()
        if(NOT got STREQUAL hash)
            file(REMOVE ${to})
            message(WARNING "${name} could not be downloaded, or is not the one expected (${status}): built without it")
            set(${ok} FALSE PARENT_SCOPE)
            return()
        endif()
    endforeach()
endfunction()

# one pass of FSR 3's shaders, as a header of its own among those of `library`
function(add_fsr3_shader library pass name)
    set(shaders ${CMAKE_BINARY_DIR}/${library}/fsr3_shaders)
    set(dxc ${XBE_DXC_DIR}/dxc.exe)
    if(NOT WIN32)
        set(dxc ${CMAKE_COMMAND} -E env LD_LIBRARY_PATH=${XBE_DXC_DIR} ${XBE_DXC_DIR}/../bin/dxc)
    endif()
    add_custom_command(OUTPUT ${shaders}/${name}.h DEPENDS ${pass} ${FSR3_SHARED}
        COMMAND ${dxc} -nologo -T cs_6_2 -E CS -Wno-for-redefinition -Wno-ambig-lit-shift
            -Wno-ignored-attributes
            -DFFX_GPU=1 -DFFX_HLSL=1 -DFFX_HLSL_SM=62 ${ARGN} -Vn ${name} -Fh ${shaders}/${name}.h ${pass}
        COMMENT "Compiling ${name}" VERBATIM)
    set_property(TARGET ${library} APPEND PROPERTY SOURCES ${shaders}/${name}.h)
    set_property(TARGET ${library} APPEND_STRING PROPERTY FSR3_ALL "#include \"${name}.h\"\n")
endfunction()

# FSR 3 from AMD's source in third_party/fidelityfx, for one renderer, `dx12` or `vk`: its frame generation, as the
# library AMD signs makes one picture for each frame, always halfway, and on Vulkan, for which there is none for every
# system, its enlarging too. The shaders are compiled here, by the DXC the SDK brings
function(add_fsr3 target renderer)
    set(ffx ${CMAKE_CURRENT_SOURCE_DIR}/third_party/fidelityfx)
    set(library fsr3_${renderer})
    file(GLOB_RECURSE FSR3_SHARED CONFIGURE_DEPENDS ${ffx}/api/internal/gpu/*.h ${ffx}/framegeneration/fsr3/include/gpu/*.h
        ${ffx}/upscalers/fsr3/include/gpu/*.h)
    file(GLOB sources CONFIGURE_DEPENDS ${ffx}/api/internal/*.cpp ${ffx}/backend/${renderer}/*.cpp
        ${ffx}/framegeneration/fsr3/internal/*.cpp)
    set(ours src/upscale/fsr3/frames.cpp src/upscale/fsr3/providers.cpp src/upscale/fsr3/shader_blobs.cpp
        src/upscale/fsr3/reflect_${renderer}.cpp)
    if(renderer STREQUAL vk)
        file(GLOB upscaler CONFIGURE_DEPENDS ${ffx}/upscalers/fsr3/internal/*.cpp)
        list(APPEND ours src/upscale/fsr3/upscaler.cpp ${upscaler})
    endif()
    add_library(${library} STATIC ${sources} ${ours})
    target_include_directories(${library} PRIVATE ${ffx} src/upscale/fsr3 ${CMAKE_BINARY_DIR}/${library} src
        ${XBE_SDK_DIR}/runtime ${imgui_SOURCE_DIR})
    target_compile_definitions(${library} PRIVATE FFX_FRAMEGENERATION NOMINMAX UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
    # ffx_message.cpp uses FFX_UNUSED without including the header that defines it
    target_compile_options(${library} PRIVATE -w "SHELL:-include ${ffx}/api/internal/ffx_util.h")
    set(code)
    if(renderer STREQUAL vk)
        target_compile_definitions(${library} PRIVATE FFX_BACKEND_VK FFX_UPSCALER VK_NO_PROTOTYPES)
        target_compile_options(${library} PRIVATE "SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/src/upscale/fsr3/vulkan_build.h")
        target_link_libraries(${library} PRIVATE Vulkan::Headers miniz)
        # where AMD's backend expects samplers; the other kinds anywhere, as long as they keep apart
        set(code -spirv -fspv-target-env=vulkan1.2 -fvk-t-shift 0 0 -fvk-u-shift 128 0 -fvk-b-shift 256 0
            -fvk-s-shift 320 0)
    else()
        target_compile_definitions(${library} PRIVATE FFX_BACKEND_DX12)
    endif()
    if(NOT WIN32)
        target_include_directories(${library} SYSTEM PRIVATE ${XBE_LINUX_INCLUDES})
        target_compile_options(${library} PRIVATE -fms-extensions)
    endif()
    file(GLOB passes CONFIGURE_DEPENDS ${ffx}/framegeneration/fsr3/internal/shaders/ffx_*.hlsl)
    foreach(pass ${passes})
        get_filename_component(name ${pass} NAME_WE)
        add_fsr3_shader(${library} ${pass} ${name} ${code} -I ${ffx}/framegeneration/fsr3/include/gpu -DFFX_HALF=0
            -DFFX_FRAMEINTERPOLATION_OPTION_UPSAMPLE_SAMPLERS_USE_DATA_HALF=0
            -DFFX_FRAMEINTERPOLATION_OPTION_ACCUMULATE_SAMPLERS_USE_DATA_HALF=0
            -DFFX_FRAMEINTERPOLATION_OPTION_REPROJECT_SAMPLERS_USE_DATA_HALF=1
            -DFFX_FRAMEINTERPOLATION_OPTION_POSTPROCESSLOCKSTATUS_SAMPLERS_USE_DATA_HALF=0
            -DFFX_FRAMEINTERPOLATION_OPTION_UPSAMPLE_USE_LANCZOS_TYPE=2
            -DFFX_FRAMEINTERPOLATION_OPTION_LOW_RES_MOTION_VECTORS=1
            -DFFX_FRAMEINTERPOLATION_OPTION_JITTER_MOTION_VECTORS=0
            -DFFX_FRAMEINTERPOLATION_OPTION_INVERTED_DEPTH=1
            -DFFX_OPTICALFLOW_OPTION_HDR_COLOR_INPUT=0)
    endforeach()
    if(renderer STREQUAL vk)
        set(how ${code} -I ${ffx}/upscalers/fsr3/include/gpu
            -DFFX_FSR3UPSCALER_OPTION_UPSAMPLE_SAMPLERS_USE_DATA_HALF=0
            -DFFX_FSR3UPSCALER_OPTION_ACCUMULATE_SAMPLERS_USE_DATA_HALF=0
            -DFFX_FSR3UPSCALER_OPTION_REPROJECT_SAMPLERS_USE_DATA_HALF=1
            -DFFX_FSR3UPSCALER_OPTION_POSTPROCESSLOCKSTATUS_SAMPLERS_USE_DATA_HALF=0
            -DFFX_FSR3UPSCALER_OPTION_UPSAMPLE_USE_LANCZOS_TYPE=2
            -DFFX_FSR3UPSCALER_OPTION_REPROJECT_USE_LANCZOS_TYPE=1
            -DFFX_FSR3UPSCALER_OPTION_HDR_COLOR_INPUT=0
            -DFFX_FSR3UPSCALER_OPTION_LOW_RESOLUTION_MOTION_VECTORS=1
            -DFFX_FSR3UPSCALER_OPTION_JITTERED_MOTION_VECTORS=0
            -DFFX_FSR3UPSCALER_OPTION_INVERTED_DEPTH=1)
        file(GLOB passes CONFIGURE_DEPENDS ${ffx}/upscalers/fsr3/internal/shaders/ffx_*.hlsl)
        foreach(pass ${passes})
            get_filename_component(name ${pass} NAME_WE)
            set(plain -DFFX_HALF=0)
            set(half -DFFX_HALF=1 -enable-16bit-types)
            add_fsr3_shader(${library} ${pass} ${name} ${how} ${plain} -DFFX_FSR3UPSCALER_OPTION_APPLY_SHARPENING=0)
            add_fsr3_shader(${library} ${pass} ${name}_16bit ${how} ${half}
                -DFFX_FSR3UPSCALER_OPTION_APPLY_SHARPENING=0)
            if(name MATCHES accumulate)
                string(REPLACE accumulate accumulate_sharpen sharper ${name})
                add_fsr3_shader(${library} ${pass} ${sharper} ${how} ${plain}
                    -DFFX_FSR3UPSCALER_OPTION_APPLY_SHARPENING=1)
                add_fsr3_shader(${library} ${pass} ${sharper}_16bit ${how} ${half}
                    -DFFX_FSR3UPSCALER_OPTION_APPLY_SHARPENING=1)
            endif()
        endforeach()
    endif()
    get_target_property(all ${library} FSR3_ALL)
    file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/${library}/fsr3_shaders/all.h CONTENT "#pragma once\n${all}" @ONLY)
    target_link_libraries(${target} PRIVATE ${library})
endfunction()

function(add_upscalers target)
    if(MC3_WITH_FSR3)
        target_compile_definitions(${target} PRIVATE MC3_FSR3_VULKAN)
        add_fsr3(${target} vk)
    endif()
    if(MC3_WITH_FSR3 AND WIN32)
        fetch_files(ok https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/v1.1.4 ${UPSCALERS}/fsr3
            PrebuiltSignedDLL/amd_fidelityfx_dx12.dll 12a5081257ec95b0b53ad51b4a87fb3c03f97fe0bbb59f9496968f8d50ef93a6
            ffx-api/include/ffx_api/ffx_api.h 408b4203545e8299ed188fbb1d9ddfe0932b73ea6e8b14fe10edcf1f45771561
            ffx-api/include/ffx_api/ffx_api_loader.h 7be51b7bf1e640b84c0c7f22a9db50a6816debce3755b51224e56c89501659c3
            ffx-api/include/ffx_api/ffx_api_types.h dee2782813d22047c068e0fb27d1347324f8ce79d280a4672848b3b294cb12fe
            ffx-api/include/ffx_api/ffx_upscale.h 1155bcdcea9c10e6a95507bc9422ca062a853ac84250f0b09a637a66836b3ac1
            ffx-api/include/ffx_api/dx12/ffx_api_dx12.h 215804fba316acb81d2c463b6bbce36c53cc63465c15b8c9858554c8111fae24)
        if(ok)
            target_compile_definitions(${target} PRIVATE MC3_FSR3)
            target_include_directories(${target} SYSTEM PRIVATE ${UPSCALERS}/fsr3/ffx-api/include)
            add_fsr3(${target} dx12)
            add_custom_command(TARGET ${target} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
                ${UPSCALERS}/fsr3/PrebuiltSignedDLL/amd_fidelityfx_dx12.dll $<TARGET_FILE_DIR:${target}>)
        endif()
    endif()
    if(MC3_WITH_DLSS)
        set(of_system lib/Linux_x86_64/libnvsdk_ngx.a d3c50bb0d9624fc35e502a8e929b8fc1e2b505017ebdb84c0d5b627e11a235df)
        if(WIN32)
            set(of_system
                lib/Windows_x86_64/x64/nvsdk_ngx_d.lib bc43df9ec032004fde681d3e3afd01cde239e03a0125b822e88674c84287f99c
                lib/Windows_x86_64/rel/nvngx_dlss.dll d00b5b0ab29c3ca101b70c3a5ecb3a01b7ef33766a3383a28a18623083e6123e)
        endif()
        fetch_files(ok https://github.com/NVIDIA/DLSS/raw/v310.9.16 ${UPSCALERS}/dlss
            LICENSE.txt d4216e39ebef5f9b50a6712ebb37beeb5379862a67733a9999c651f21592aaf0
            include/nvsdk_ngx.h dc38e7467cf415379c9d12ae1b6e4a494c453ed92720fb53e92aecb523e7b848
            include/nvsdk_ngx_vk.h 2d364ce7132881eb669e9498fd570d74cba563b1fbebc82c235f8e1ad2dd8b6d
            include/nvsdk_ngx_defs_vk.h 0a24d0861ace7d6b9362a67b7f08bea1b33ea123c5ce730b19133de8a891d031
            include/nvsdk_ngx_helpers_vk.h c192bff72138f12f770db48e12c1d8f712dfc81ea0e8e055ebb27d8dd1b31623
            include/nvsdk_ngx_defs_dlssg.h c29765ab9e0125f9d724ae9811cc2abe03738d17486ec8eee80d78a1504549e1
            include/nvsdk_ngx_params_dlssg.h c24fa5aa68ffa2808c828b75cfa32843f1606f80a145f84055ac450d7e6c74ad
            include/nvsdk_ngx_helpers_dlssg_vk.h b371d90b9f4372b9a415e68a0afbdc2f31b7b552e219a9637d848749bc965316
            include/nvsdk_ngx_defs.h ea23f33497cd274860d1c25a97644fce807dcb0037c594547203343103fad03e
            include/nvsdk_ngx_helpers.h 5bcbadfe7478b802cf6d3aca4dc5ddd7d0889b99726e69c63f9e9bd555f44471
            include/nvsdk_ngx_helpers_cuda.h f2851a76107bdf4fbcb7b261f3c35573c312d8ecb4bc18fb02d9e2cec7705042
            include/nvsdk_ngx_helpers_d3d.h ec75224f36ed6580baaf250fa83620405ad81a1d98c2c436654a0c9cf6a6b8ba
            include/nvsdk_ngx_loader.h abdf5f66a692620538357d29fdf78e3e2a677ee8140b7a638962ecb766585e75
            include/nvsdk_ngx_params.h 943bc8cc5cdae03b6303016fbad3183636f2335ae27a2d18776798c3b4efabbc
            ${of_system})
        if(ok AND NOT WIN32)
            # NVIDIA's part wants GNU's C++ library: on its own, opened by src/upscale/linux/ngx_library.cpp. The player's
            # launcher gets the libraries behind it (src/launcher/linux/dlss_files.cpp)
            target_compile_definitions(${target} PRIVATE MC3_DLSS)
            target_include_directories(${target} SYSTEM PRIVATE ${UPSCALERS}/dlss/include)
            file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/ngx/none.cpp CONTENT "")
            file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/ngx/exports CONTENT "{ global: NVSDK_NGX_*; local: *; };\n")
            add_library(ReClub3-ngx SHARED ${CMAKE_BINARY_DIR}/ngx/none.cpp)
            set(ngx ${UPSCALERS}/dlss/lib/Linux_x86_64/libnvsdk_ngx.a)
            target_link_options(ReClub3-ngx PRIVATE -stdlib=libstdc++ -fuse-ld=lld -Wl,-z,defs -s
                -Wl,--version-script=${CMAKE_BINARY_DIR}/ngx/exports -Wl,--whole-archive ${ngx} -Wl,--no-whole-archive)
            target_link_libraries(ReClub3-ngx PRIVATE ${CMAKE_DL_LIBS})
            set_target_properties(ReClub3-ngx PROPERTIES LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
            add_dependencies(${target} ReClub3-ngx)
        elseif(ok)
            # the launcher's download is this same file (src/launcher/windows/dlss_files.cpp)
            target_compile_definitions(${target} PRIVATE MC3_DLSS
                MC3_DLSS_HOST="github.com" MC3_DLSS_PATH="/NVIDIA/DLSS/raw/v310.9.16/lib/Windows_x86_64/rel/nvngx_dlss.dll"
                MC3_DLSS_SHA256="d00b5b0ab29c3ca101b70c3a5ecb3a01b7ef33766a3383a28a18623083e6123e")
            target_link_libraries(${target} PRIVATE winhttp bcrypt)
            target_include_directories(${target} SYSTEM PRIVATE ${UPSCALERS}/dlss/include)
            target_link_libraries(${target} PRIVATE ${UPSCALERS}/dlss/lib/Windows_x86_64/x64/nvsdk_ngx_d.lib)
            add_custom_command(TARGET ${target} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
                ${UPSCALERS}/dlss/lib/Windows_x86_64/rel/nvngx_dlss.dll $<TARGET_FILE_DIR:${target}>)
        endif()
        # with Direct3D 12 DLSS's frame generation comes through NVIDIA's Streamline: the headers alone, the player's launcher gets the
        # libraries (src/launcher/windows/dlss_files.cpp)
        set(frames FALSE)
        if(WIN32)
        fetch_files(frames https://raw.githubusercontent.com/NVIDIA-RTX/Streamline/v2.14.16 ${UPSCALERS}/streamline
            include/sl.h e1e81a7428d15b30db37587e9469bd68a56d630d820a4accec0aee3b17e157dd
            include/sl_appidentity.h 1337385ac9867d66fa6beb34c750e79aaf25a74a156a47e83f24937299dade87
            include/sl_consts.h 17de74afda2cb96204ff380464bed926f660d92015fe0304dff4e329509c88b9
            include/sl_core_api.h 328dc3a2c1dee579c200ca97e2d5b1ec38c893be4ba2745ef5ad506af7172e81
            include/sl_core_types.h f420cb052ce14489fc9fa0d933c3ed81a010deb01fa13b1aa8d45da1c5ba3234
            include/sl_device_wrappers.h af7741305b1a468c3a83efaa2005ecd53d2ffd7aadb8ec6868c9dcb4a8a8e3a1
            include/sl_dlss_g.h 1fc18cbe004e280df1f787276d08a1b28b8a8c4c65856fbaa659f56dff6a915d
            include/sl_pcl.h f43c5135fc8d5349ccd345e424f8cf1f61953a9f17e9897204b0741a3ab7b0fb
            include/sl_reflex.h 3b623a1189e04a686384d224a58c4ad9974c4e6e3204077676f6ec529475164c
            include/sl_result.h 2a0f6c12863bdc00b38910a5ec85d1f083c5671ee817a920afe626ac2a9100f7
            include/sl_security.h a36b1c20394402bee7ce738089a5a1305ff6e9dd9dd517566154ce834f7c32b4
            include/sl_struct.h 28deda67ea1a74371dd4f33ff4842b7db03b2db007001da6db06f6982297928d
            include/sl_version.h 2a43f565b45a07d4a4259dc61038ec93a7fb8ce7cb3509ea1fbeeb217f9a1ce8)
        endif()
        if(ok AND frames)
            target_compile_definitions(${target} PRIVATE MC3_DLSS_FRAMES)
            target_include_directories(${target} SYSTEM PRIVATE ${UPSCALERS}/streamline/include)
        endif()
    endif()
endfunction()
