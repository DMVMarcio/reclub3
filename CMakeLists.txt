# Midnight Club 3: DUB Edition Remix (original Xbox), statically recompiled

cmake_minimum_required(VERSION 3.25)
project(reclub3 LANGUAGES C CXX)
if(NOT WIN32)
    enable_language(ASM)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# the SDK: sdk/ here, two folders up inside the SDK's templates, a checkout beside this repository, else downloaded
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/sdk/cmake/XbeRecomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/sdk)
elseif(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/XbeRecomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/../..)
elseif(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../XboxXBE-Recomp/cmake/XbeRecomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/../XboxXBE-Recomp)
else()
    include(FetchContent)
    FetchContent_Declare(xbe_sdk GIT_REPOSITORY https://github.com/TGP482/XboxXBE-Recomp.git GIT_TAG main)
    FetchContent_MakeAvailable(xbe_sdk)
    set(SDK ${xbe_sdk_SOURCE_DIR})
endif()
include(${SDK}/cmake/XbeRecomp.cmake)

file(GLOB XBE_HOST_SOURCES CONFIGURE_DEPENDS src/*/*.cpp src/*/*/*.cpp)
list(FILTER XBE_HOST_SOURCES EXCLUDE REGEX "/src/(game|upscale/fsr3)/")
# what one system alone has stands in folders of its name; Linux has no Direct3D
if(WIN32)
    list(FILTER XBE_HOST_SOURCES EXCLUDE REGEX "/src/[a-z]+/linux/")
else()
    list(FILTER XBE_HOST_SOURCES EXCLUDE REGEX "/src/([a-z]+/windows/|raytracing/d3d12_card)")
endif()

# partitions as xbe_symbols wrote them into config/game.toml
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS config/game.toml)
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/config/game.toml)
    file(STRINGS config/game.toml GAME_PARTITIONS REGEX "^partitions *=")
    string(REGEX MATCH "[0-9]+" GAME_PARTITIONS "${GAME_PARTITIONS}")
endif()
# no config yet: build.bat writes it with xbe_symbols, the change reconfigures
if(NOT GAME_PARTITIONS)
    set(GAME_PARTITIONS 8)
endif()

# target name = GAME_EXE in build.bat, xbe = GAME_XBE
add_xbe_image(ReClub3 default.xbe game.toml ${GAME_PARTITIONS} game)
if(WIN32)
    target_sources(ReClub3 PRIVATE src/reclub3.rc)
    target_link_options(ReClub3 PRIVATE "LINKER:/MANIFESTINPUT:${CMAKE_CURRENT_SOURCE_DIR}/src/reclub3.manifest")
    # only the name of the symbols goes in the executable, not the folder of whoever built it
    target_link_options(ReClub3 PRIVATE "LINKER:/PDBALTPATH:%_PDB%")
endif()
if(NOT WIN32)
    configure_file(src/reclub3.png ${CMAKE_BINARY_DIR}/lib/icon.png COPYONLY)
endif()
include(cmake/Miniz.cmake)
add_miniz(ReClub3)
include(cmake/AudioDecoders.cmake)
add_audio_decoders(src/common/music/song_file.cpp)
# the textures of mods for the PS2 version are packed as the discs' are
set_source_files_properties(src/common/ps2/blocks.cpp PROPERTIES INCLUDE_DIRECTORIES "${stb_dxt_SOURCE_DIR}")
include(cmake/Modding.cmake)
add_modding(ReClub3)
if(WIN32)
    include(cmake/Upscalers.cmake)
    add_upscalers(ReClub3)
endif()
# the letters of the launcher and the overlay go into the executable
set_source_files_properties(src/menu/fonts.cpp PROPERTIES COMPILE_DEFINITIONS
    MC3_FONTS="${CMAKE_CURRENT_SOURCE_DIR}/src/menu/fonts/")

# The executable takes a DLL older than itself for out of date and builds the game's code again at its start. A build
# here that relinks the executable alone leaves the DLL as it is, still current: give it the newer time.
add_custom_target(code_is_current ALL COMMAND ${CMAKE_COMMAND} -E touch $<TARGET_FILE:ReClub3_code>)
add_dependencies(code_is_current ReClub3 ReClub3_code)
