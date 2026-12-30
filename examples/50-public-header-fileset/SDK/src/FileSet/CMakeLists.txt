add_library(FileSetSDK STATIC value.cpp)
set_target_properties(FileSetSDK PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
set(FILESET_VALUE 40)
configure_file(Config.h.in Config.h @ONLY)
target_sources(FileSetSDK PUBLIC
    FILE_SET public_headers TYPE HEADERS
    BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/.." "${CMAKE_CURRENT_BINARY_DIR}/.."
    FILES API.hpp "${CMAKE_CURRENT_BINARY_DIR}/Config.h")
install(TARGETS FileSetSDK ARCHIVE DESTINATION lib
    FILE_SET public_headers DESTINATION include)
