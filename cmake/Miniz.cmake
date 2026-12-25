# miniz, which reads the .zip files of texture packs (MIT licence), at a fixed release and checked by its SHA-256
include(FetchContent)

function(add_miniz target)
    FetchContent_Declare(miniz
        URL https://github.com/richgel999/miniz/releases/download/3.1.0/miniz-3.1.0.zip
        URL_HASH SHA256=f9d3e769ec5fd5583955a3c22eea457fe806be0d507805966d1a5b0410c77dda
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(miniz)
    add_library(miniz STATIC ${miniz_SOURCE_DIR}/miniz.c)
    target_include_directories(miniz SYSTEM PUBLIC ${miniz_SOURCE_DIR})
    target_link_libraries(${target} PRIVATE miniz)
endfunction()
