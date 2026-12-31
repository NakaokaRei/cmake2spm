add_library(Lib2 STATIC lib2.c)
target_include_directories(Lib2 PUBLIC include)
target_link_libraries(Lib2 PRIVATE Lib1)
