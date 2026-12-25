# The readers of the player's own songs, each a file of its own at a fixed commit, checked by its SHA-256: dr_mp3, dr_wav
# and dr_flac (public domain or MIT-0) and stb_vorbis for .ogg (public domain or MIT)
include(FetchContent)

function(add_audio_decoders source)
    set(DR https://raw.githubusercontent.com/mackron/dr_libs/dfbebc36e7a17a0f9511798c1bd77d96f0e74413)
    set(STB https://raw.githubusercontent.com/nothings/stb/21866938dc8288aec83f31bb02e655a0d3847cd7)
    FetchContent_Declare(dr_mp3 URL ${DR}/dr_mp3.h DOWNLOAD_NO_EXTRACT TRUE
        URL_HASH SHA256=bd539c0cafee96a73b6075607aa3caae375ca1eda7eeb8479b87b33b16212570)
    FetchContent_Declare(dr_wav URL ${DR}/dr_wav.h DOWNLOAD_NO_EXTRACT TRUE
        URL_HASH SHA256=b5e762adf507b1d7ed02bc479475b5520a80522f32fa8e25701c4279e50f5969)
    FetchContent_Declare(dr_flac URL ${DR}/dr_flac.h DOWNLOAD_NO_EXTRACT TRUE
        URL_HASH SHA256=bd569c910a7c465e481fd50af84e2871e81e2154e30ac510d98f953cc0d5a546)
    FetchContent_Declare(stb_vorbis URL ${STB}/stb_vorbis.c DOWNLOAD_NO_EXTRACT TRUE
        URL_HASH SHA256=97a8febc738e6a29fafc8d8bc557c7f17ad3db7ba6544485f59395cc6008b764)
    FetchContent_MakeAvailable(dr_mp3 dr_wav dr_flac stb_vorbis)
    # their warnings are not ours
    set_source_files_properties(${source} PROPERTIES
        INCLUDE_DIRECTORIES "${dr_mp3_SOURCE_DIR};${dr_wav_SOURCE_DIR};${dr_flac_SOURCE_DIR};${stb_vorbis_SOURCE_DIR}"
        COMPILE_OPTIONS "-w")
endfunction()
