add_library(Lib1 STATIC lib1.c)
target_include_directories(Lib1 PUBLIC include)
target_link_libraries(Lib1 PRIVATE xxHash::xxhash)
