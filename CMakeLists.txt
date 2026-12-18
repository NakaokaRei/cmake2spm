cmake_minimum_required(VERSION 4.2)
project(cmake2spm LANGUAGES CXX)

if(NOT CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Linux)$")
    message(FATAL_ERROR "cmake2spm currently supports macOS and Linux hosts")
endif()

include(FetchContent)
set(JSON_BuildTests OFF CACHE INTERNAL "")
set(JSON_Install OFF CACHE INTERNAL "")
set(JSON_MultipleHeaders OFF CACHE INTERNAL "")
FetchContent_Declare(nlohmann_json
    URL https://codeload.github.com/nlohmann/json/tar.gz/9cca280a4d0ccf0c08f47a99aa71d1b0e52f8d03
    URL_HASH SHA256=0dbc5e40a01ff142e7e68c03e85247a4dcede2f592d12d3677dee3664d17975a
)
FetchContent_MakeAvailable(nlohmann_json)

add_library(cmake2spm_core STATIC
    src/artifactbundle.cpp
    src/cmake.cpp
    src/compile_settings.cpp
    src/conversion.cpp
    src/discovery.cpp
    src/fetchcontent.cpp
    src/inferred_archive.cpp
    src/files.cpp
    src/manifest.cpp
    src/package_map.cpp
    src/resources.cpp
    src/xcframework.cpp
)
target_include_directories(cmake2spm_core PRIVATE src/include)
set_target_properties(cmake2spm_core PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_link_libraries(cmake2spm_core PRIVATE nlohmann_json::nlohmann_json)

add_executable(cmake2spm src/main.cpp)
target_include_directories(cmake2spm PRIVATE src/include)
set_target_properties(cmake2spm PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_link_libraries(cmake2spm PRIVATE cmake2spm_core)
install(TARGETS cmake2spm RUNTIME DESTINATION bin)

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
