add_library(Lib3 STATIC lib3.c)
target_include_directories(Lib3 PUBLIC include)
target_link_libraries(Lib3 PRIVATE Lib2)
