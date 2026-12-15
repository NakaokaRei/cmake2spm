include(FetchContent)
FetchContent_Declare(leaf
    URL https://codeload.github.com/DaveGamble/cJSON/tar.gz/refs/tags/v1.7.19
    URL_HASH SHA256=7fa616e3046edfa7a28a32d5f9eacfd23f92900fe1f8ccd988c1662f30454562)
FetchContent_MakeAvailable(leaf)
add_library(Twin STATIC twin.c)
target_link_libraries(Twin PRIVATE cjson)
