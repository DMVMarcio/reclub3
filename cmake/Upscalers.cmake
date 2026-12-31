# AMD FSR 3.1 and NVIDIA DLSS, from their publishers' own repositories, each file at a fixed release and checked by its
# SHA-256. They stay in the build folder: neither is part of this repository, and NVIDIA's licence does not let its
# library be handed out by itself. Without them the port builds as well, with FSR 1 alone.
option(MC3_WITH_FSR3 "Download AMD FSR 3.1 for the Direct3D 12 renderer" ON)
option(MC3_WITH_DLSS "Download NVIDIA DLSS for the Direct3D 12 renderer (its own licence applies)" ON)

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

function(add_upscalers target)
    if(MC3_WITH_FSR3)
        fetch_files(ok https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/v1.1.4 ${UPSCALERS}/fsr3
            PrebuiltSignedDLL/amd_fidelityfx_dx12.dll 12a5081257ec95b0b53ad51b4a87fb3c03f97fe0bbb59f9496968f8d50ef93a6
            ffx-api/include/ffx_api/ffx_api.h 408b4203545e8299ed188fbb1d9ddfe0932b73ea6e8b14fe10edcf1f45771561
            ffx-api/include/ffx_api/ffx_api_loader.h 7be51b7bf1e640b84c0c7f22a9db50a6816debce3755b51224e56c89501659c3
            ffx-api/include/ffx_api/ffx_api_types.h dee2782813d22047c068e0fb27d1347324f8ce79d280a4672848b3b294cb12fe
            ffx-api/include/ffx_api/ffx_upscale.h 1155bcdcea9c10e6a95507bc9422ca062a853ac84250f0b09a637a66836b3ac1
            ffx-api/include/ffx_api/ffx_framegeneration.h 344936dccf49267d4421d1d74dc6db617d0a83c5a9f5991841325e812a38f127
            ffx-api/include/ffx_api/dx12/ffx_api_dx12.h 215804fba316acb81d2c463b6bbce36c53cc63465c15b8c9858554c8111fae24)
        if(ok)
            target_compile_definitions(${target} PRIVATE MC3_FSR3)
            target_include_directories(${target} SYSTEM PRIVATE ${UPSCALERS}/fsr3/ffx-api/include)
            add_custom_command(TARGET ${target} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
                ${UPSCALERS}/fsr3/PrebuiltSignedDLL/amd_fidelityfx_dx12.dll $<TARGET_FILE_DIR:${target}>)
        endif()
    endif()
    if(MC3_WITH_DLSS)
        fetch_files(ok https://github.com/NVIDIA/DLSS/raw/v310.9.16 ${UPSCALERS}/dlss
            LICENSE.txt d4216e39ebef5f9b50a6712ebb37beeb5379862a67733a9999c651f21592aaf0
            include/nvsdk_ngx.h dc38e7467cf415379c9d12ae1b6e4a494c453ed92720fb53e92aecb523e7b848
            include/nvsdk_ngx_defs.h ea23f33497cd274860d1c25a97644fce807dcb0037c594547203343103fad03e
            include/nvsdk_ngx_helpers.h 5bcbadfe7478b802cf6d3aca4dc5ddd7d0889b99726e69c63f9e9bd555f44471
            include/nvsdk_ngx_helpers_cuda.h f2851a76107bdf4fbcb7b261f3c35573c312d8ecb4bc18fb02d9e2cec7705042
            include/nvsdk_ngx_helpers_d3d.h ec75224f36ed6580baaf250fa83620405ad81a1d98c2c436654a0c9cf6a6b8ba
            include/nvsdk_ngx_loader.h abdf5f66a692620538357d29fdf78e3e2a677ee8140b7a638962ecb766585e75
            include/nvsdk_ngx_params.h 943bc8cc5cdae03b6303016fbad3183636f2335ae27a2d18776798c3b4efabbc
            lib/Windows_x86_64/x64/nvsdk_ngx_d.lib bc43df9ec032004fde681d3e3afd01cde239e03a0125b822e88674c84287f99c
            lib/Windows_x86_64/rel/nvngx_dlss.dll d00b5b0ab29c3ca101b70c3a5ecb3a01b7ef33766a3383a28a18623083e6123e)
        if(ok)
            # the launcher's download is this same file (src/launcher/download.cpp)
            target_compile_definitions(${target} PRIVATE MC3_DLSS
                MC3_DLSS_HOST="github.com" MC3_DLSS_PATH="/NVIDIA/DLSS/raw/v310.9.16/lib/Windows_x86_64/rel/nvngx_dlss.dll"
                MC3_DLSS_SHA256="d00b5b0ab29c3ca101b70c3a5ecb3a01b7ef33766a3383a28a18623083e6123e"
                MC3_DLSS_LICENSE="https://github.com/NVIDIA/DLSS/blob/v310.9.16/LICENSE.txt")
            target_link_libraries(${target} PRIVATE winhttp bcrypt)
            target_include_directories(${target} SYSTEM PRIVATE ${UPSCALERS}/dlss/include)
            target_link_libraries(${target} PRIVATE ${UPSCALERS}/dlss/lib/Windows_x86_64/x64/nvsdk_ngx_d.lib)
            add_custom_command(TARGET ${target} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
                ${UPSCALERS}/dlss/lib/Windows_x86_64/rel/nvngx_dlss.dll $<TARGET_FILE_DIR:${target}>)
        endif()
    endif()
endfunction()
